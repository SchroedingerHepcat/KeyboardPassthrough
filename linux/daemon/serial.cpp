#include "serial.hpp"

#include <algorithm>
#include <cerrno>
#include <fcntl.h>
#include <poll.h>
#include <sys/ioctl.h>
#include <sys/stat.h>
#include <termios.h>
#include <unistd.h>

namespace keypass::host
{
using namespace std::chrono_literals;
namespace
{
speed_t speed(unsigned baud)
{
    switch (baud)
    {
    case 57600:
        return B57600;
    case 115200:
        return B115200;
    case 230400:
        return B230400;
    case 460800:
        return B460800;
    case 921600:
        return B921600;
    default:
        return 0;
    }
}
} // namespace

bool validBaud(unsigned baud) { return speed(baud) != 0; }

void Serial::close(std::string reason, Clock::time_point now)
{
    if (port_)
    {
        ioctl(port_.get(), TIOCNXCL);
    }
    port_.reset();
    ready_ = false;
    firmware_.clear();
    count_ = head_ = offset_ = 0;
    reply_.reset();
    decoder_ = {};
    error_ = std::move(reason);
    retry_ = now + backoff_;
    backoff_ = std::min(backoff_ * 2, 2s + 0ms);
}

void Serial::refresh(const Resolution &resolution, unsigned baud,
                     Clock::time_point now)
{
    baud_ = baud;
    if (!resolution.device)
    {
        const auto reason = resolution.ambiguous ? "ambiguous adapter identity"
                                                 : "adapter unavailable";
        if (port_)
        {
            close(reason, now);
        }
        else
        {
            error_ = reason;
        }
        device_ = {};
        return;
    }
    if (device_.sysPath != resolution.device->sysPath ||
        device_.node != resolution.device->node)
    {
        if (port_)
        {
            close("adapter changed", now);
        }
        backoff_ = 100ms;
        retry_ = now;
    }
    device_ = *resolution.device;
    if (port_ || now < retry_)
    {
        return;
    }
    try
    {
        Fd fd(open(device_.node.c_str(),
                   O_RDWR | O_NOCTTY | O_NONBLOCK | O_CLOEXEC | O_NOFOLLOW));
        if (!fd)
        {
            throw systemError("open serial adapter");
        }
        struct stat opened{};
        if (fstat(fd.get(), &opened) < 0 || !S_ISCHR(opened.st_mode) ||
            (device_.number != 0 && opened.st_rdev != device_.number))
        {
            throw std::runtime_error(
                "serial device number changed during open");
        }
        for (const auto &link : device_.links)
        {
            // A vanished or reassigned devlink is grounds to re-resolve.
            struct stat linked{};
            if (stat(link.c_str(), &linked) < 0 ||
                opened.st_rdev != linked.st_rdev)
            {
                throw std::runtime_error("serial identity changed during open");
            }
        }
        if (ioctl(fd.get(), TIOCEXCL) < 0)
        {
            throw systemError("lock serial adapter");
        }
        port_ = std::move(fd);
        termios options{};
        if (tcgetattr(port_.get(), &options) < 0)
        {
            throw systemError("read serial settings");
        }
        cfmakeraw(&options);
        options.c_cflag |= CLOCAL | CREAD;
        options.c_cflag &= ~(CRTSCTS | CSTOPB | PARENB);
        if (cfsetispeed(&options, speed(baud)) < 0 ||
            cfsetospeed(&options, speed(baud)) < 0 ||
            tcsetattr(port_.get(), TCSANOW, &options) < 0 ||
            tcflush(port_.get(), TCIOFLUSH) < 0)
        {
            throw systemError("configure serial adapter");
        }
        wire::Frame hello{wire::Type::Hello, 0, 4, {'K', 'P', 'A', 'S'}};
        sequence_ = 0;
        enqueue(hello);
        reply_ = wire::Type::Identity;
        replySequence_ = 0;
        deadline_ = now + 450ms;
        error_ = "waiting for Pico identity";
    }
    catch (const std::exception &failure)
    {
        close(failure.what(), now);
    }
}

bool Serial::enqueue(wire::Frame frame)
{
    if (!port_ || count_ == tx_.size())
    {
        return false;
    }
    frame.sequence = sequence_++;
    tx_[(head_ + count_) % tx_.size()] = wire::encode(frame);
    ++count_;
    return true;
}

bool Serial::submit(const wire::Report &report)
{
    if (!ready_)
    {
        return false;
    }
    wire::Frame frame{wire::Type::State, 0,
                      static_cast<std::uint8_t>(report.size())};
    std::ranges::copy(report, frame.payload.begin());
    return enqueue(frame);
}

bool Serial::release() { return ready_ && enqueue({wire::Type::Release}); }

void Serial::finishRemote()
{
    if (!ready_)
    {
        return;
    }
    const auto deadline = Clock::now() + 150ms;
    if (!release())
    {
        close("serial release queue full", Clock::now());
        return;
    }

    // Finish any outstanding heartbeat before assigning the reply slot.
    // A Ping behind Release confirms the Pico processed both in UART order.
    waitForReply(deadline);
    if (ready_ && Clock::now() < deadline)
    {
        replySequence_ = sequence_;
        if (enqueue({wire::Type::Ping}))
        {
            reply_ = wire::Type::Status;
            deadline_ = deadline;
            waitForReply(deadline);
            return;
        }
    }
    if (ready_)
    {
        close("could not confirm Pico key release", Clock::now());
    }
}

void Serial::waitForReply(Clock::time_point deadline)
{
    while (ready_ && reply_)
    {
        const auto remaining = deadline - Clock::now();
        if (remaining <= Clock::duration::zero())
        {
            close("Pico key release confirmation timed out", Clock::now());
            return;
        }
        pollfd watched{fd(), events(), 0};
        const int result = poll(
            &watched, 1,
            std::chrono::ceil<std::chrono::milliseconds>(remaining).count());
        if (result < 0)
        {
            if (errno == EINTR)
            {
                continue;
            }
            close("poll failed during Pico key release", Clock::now());
            return;
        }
        service(watched.revents, Clock::now());
    }
}

short Serial::events() const
{
    return static_cast<short>(POLLIN | (count_ ? POLLOUT : 0));
}

void Serial::service(short events, Clock::time_point now)
{
    if (!port_)
    {
        return;
    }
    if (events & (POLLERR | POLLHUP | POLLNVAL))
    {
        close("serial adapter disconnected", now);
        return;
    }
    if (events & POLLIN)
    {
        read(now);
    }
    if (port_ && reply_ && now >= deadline_)
    {
        close("Pico reply timed out", now);
    }
    // Only the handshake and heartbeat expect replies. HID reports share
    // their sequence space but flow without a round trip per key event.
    if (ready_ && !reply_ && now >= heartbeat_)
    {
        replySequence_ = sequence_;
        if (!enqueue({wire::Type::Ping}))
        {
            close("serial queue full", now);
            return;
        }
        reply_ = wire::Type::Status;
        deadline_ = now + 350ms;
    }
    if (port_ && count_)
    {
        write(now);
    }
}

void Serial::read(Clock::time_point now)
{
    std::array<std::uint8_t, 256> buffer{};
    for (unsigned batch = 0; batch < 4 && port_; ++batch)
    {
        const auto size = ::read(port_.get(), buffer.data(), buffer.size());
        if (size <= 0)
        {
            if (size < 0 && errno != EAGAIN && errno != EWOULDBLOCK &&
                errno != EINTR)
            {
                close("serial read failed", now);
            }
            return;
        }
        for (int i = 0; i < size && port_; ++i)
        {
            const auto before = decoder_.errors();
            const auto frame = decoder_.push(buffer[i]);
            if (decoder_.errors() != before && ready_)
            {
                close("corrupted Pico reply", now);
            }
            else if (frame)
            {
                receive(*frame, now);
            }
        }
    }
}

void Serial::write(Clock::time_point now)
{
    for (unsigned burst = 0; burst < 8 && count_; ++burst)
    {
        const auto &frame = tx_[head_];
        const auto sent = ::write(port_.get(), frame.bytes.data() + offset_,
                                  frame.size - offset_);
        if (sent <= 0)
        {
            if (sent < 0 && errno != EAGAIN && errno != EWOULDBLOCK &&
                errno != EINTR)
            {
                close("serial write failed", now);
            }
            return;
        }
        offset_ += sent;
        if (offset_ == frame.size)
        {
            offset_ = 0;
            --count_;
            head_ = (head_ + 1) % tx_.size();
        }
    }
}

void Serial::receive(const wire::Frame &frame, Clock::time_point now)
{
    if (frame.revision != wire::version)
    {
        close("incompatible Pico protocol version", now);
        return;
    }
    if (frame.type == wire::Type::Error || !reply_ || *reply_ != frame.type ||
        frame.sequence != replySequence_)
    {
        close("unexpected Pico protocol message", now);
        return;
    }
    if (frame.type == wire::Type::Identity)
    {
        if (frame.size != 8 ||
            !std::ranges::equal(wire::identity,
                                std::span(frame.payload).first(4)))
        {
            close("Pico identity mismatch", now);
            return;
        }
        if ((frame.payload[7] & wire::usbReady) == 0)
        {
            close("Pico USB HID is unavailable", now);
            return;
        }
        firmware_ = std::to_string(frame.payload[4]) + '.' +
                    std::to_string(frame.payload[5]) + '.' +
                    std::to_string(frame.payload[6]);
    }
    else if (frame.size != 1 || (frame.payload[0] & wire::usbReady) == 0)
    {
        close("Pico USB HID lost readiness", now);
        return;
    }
    error_.clear();
    backoff_ = 100ms;
    ready_ = true;
    heartbeat_ = now + 100ms;
    reply_.reset();
}

std::string Serial::status() const
{
    return "{\"ready\":" + std::string(ready_ ? "true" : "false") +
           ",\"open\":" + (port_ ? "true" : "false") +
           ",\"firmware\":" + quote(firmware_) + ",\"protocol\":" +
           (ready_ ? std::to_string(wire::version) : "null") +
           ",\"baud\":" + std::to_string(baud_) +
           ",\"error\":" + quote(error_) + ",\"resolved\":" +
           (device_.node.empty() ? "[]" : deviceList({device_})) + '}';
}
} // namespace keypass::host
