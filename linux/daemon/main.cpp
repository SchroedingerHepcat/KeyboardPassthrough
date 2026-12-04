#include "discovery.hpp"
#include "input_order.hpp"
#include "platform.hpp"
#include "serial.hpp"

#include <algorithm>
#include <cerrno>
#include <csignal>
#include <cstring>
#include <fcntl.h>
#include <iostream>
#include <libevdev/libevdev-uinput.h>
#include <libevdev/libevdev.h>
#include <libudev.h>
#include <memory>
#include <nlohmann/json.hpp>
#include <poll.h>
#include <sys/signalfd.h>
#include <sys/socket.h>
#include <sys/stat.h>
#include <sys/un.h>
#include <systemd/sd-daemon.h>
#include <time.h>
#include <tuple>
#include <unistd.h>

namespace
{
using namespace keypass;
using namespace keypass::host;
using namespace std::chrono_literals;

constexpr auto name = "KeyPass Virtual Keyboard";
constexpr std::size_t maxClients = 16;
class OutputFailure : public std::runtime_error
{
  public:
    using std::runtime_error::runtime_error;
};

std::chrono::nanoseconds bootTime()
{
    timespec now{};
    if (clock_gettime(CLOCK_BOOTTIME, &now) < 0)
    {
        throw systemError("clock_gettime(CLOCK_BOOTTIME)");
    }
    return std::chrono::seconds(now.tv_sec) +
           std::chrono::nanoseconds(now.tv_nsec);
}

bool keyboardCode(unsigned code)
{
    return code != 0 &&
           ((code < BTN_MISC) || (code >= KEY_OK && code < BTN_DPAD_UP) ||
            (code >= KEY_ALS_TOGGLE && code < BTN_TRIGGER_HAPPY));
}

using Evdev = std::unique_ptr<libevdev, decltype(&libevdev_free)>;
using Uinput =
    std::unique_ptr<libevdev_uinput, decltype(&libevdev_uinput_destroy)>;

struct Grab
{
    Device identity;
    Fd fd;
    Evdev evdev{nullptr, libevdev_free};
    Keys pressed;
    std::optional<input_event> next;
    bool drained{};
    bool interrupted{};
};

Fd signalFd()
{
    sigset_t set;
    sigemptyset(&set);
    sigaddset(&set, SIGTERM);
    sigaddset(&set, SIGINT);
    sigaddset(&set, SIGHUP);
    if (sigprocmask(SIG_BLOCK, &set, nullptr) < 0)
    {
        throw systemError("block daemon signals");
    }
    Fd fd(signalfd(-1, &set, SFD_CLOEXEC | SFD_NONBLOCK));
    if (!fd)
    {
        throw systemError("signalfd");
    }
    return fd;
}

class Listener
{
  public:
    explicit Listener(const std::string &path) : path_(path)
    {
        sockaddr_un address{};
        address.sun_family = AF_UNIX;
        if (path.empty() || path.size() >= sizeof(address.sun_path))
        {
            throw std::runtime_error("invalid IPC socket path");
        }
        std::memcpy(address.sun_path, path.c_str(), path.size() + 1);
        fd_.reset(
            socket(AF_UNIX, SOCK_SEQPACKET | SOCK_NONBLOCK | SOCK_CLOEXEC, 0));
        if (!fd_)
        {
            throw systemError("create IPC socket");
        }
        const auto previous = umask(0117);
        const auto rc = bind(fd_.get(), reinterpret_cast<sockaddr *>(&address),
                             sizeof(address));
        umask(previous);
        if (rc < 0)
        {
            throw systemError("bind " + path);
        }
        if (listen(fd_.get(), maxClients) < 0)
        {
            unlink(path_.c_str());
            throw systemError("listen on IPC socket");
        }
    }
    ~Listener() { unlink(path_.c_str()); }
    int fd() const { return fd_.get(); }

  private:
    std::string path_;
    Fd fd_;
};

struct Peer
{
    Fd fd;
    Clock::time_point timeout;
    std::optional<std::string> releaseReply;
};

class Daemon
{
  public:
    Daemon(std::string config, const std::string &socket)
        : configPath_(std::move(config)),
          config_(loadConfig(configPath_, true)), signals_(signalFd()),
          listener_(socket)
    {
        if (!udev_)
        {
            throw std::runtime_error("initializing udev");
        }
        monitor_.reset(udev_monitor_new_from_netlink(udev_.get(), "udev"));
        if (!monitor_ ||
            udev_monitor_filter_add_match_subsystem_devtype(
                monitor_.get(), "input", nullptr) < 0 ||
            udev_monitor_filter_add_match_subsystem_devtype(
                monitor_.get(), "tty", nullptr) < 0 ||
            udev_monitor_enable_receiving(monitor_.get()) < 0)
        {
            throw std::runtime_error(
                "initializing the input and tty udev monitor");
        }
    }

    void run();

  private:
    using Dev = std::unique_ptr<udev_device, decltype(&udev_device_unref)>;
    void refresh(Inventory inventory);
    void createOutput();
    void openInput(const Device &device);
    void drop(std::size_t i);
    bool readInput(Grab &grab, unsigned &budget);
    void route(Grab &grab, const input_event &event);
    void processInputs(const std::vector<pollfd> &watched);
    void emit(unsigned key, int value);
    void switchMode(Mode target);
    void reload();
    void applyReload();
    std::string command(std::string_view request);
    int poll(pollfd *fds, nfds_t count, int timeout) const;
    void acceptPeer();
    void serve(Peer &peer);
    Json status() const;
    Json serialStatus() const;

    std::string configPath_;
    Config config_;
    std::optional<Config> nextConfig_;
    Fd signals_;
    Listener listener_;
    std::unique_ptr<udev, decltype(&udev_unref)> udev_{udev_new(), udev_unref};
    std::unique_ptr<udev_monitor, decltype(&udev_monitor_unref)> monitor_{
        nullptr, udev_monitor_unref};
    Discovery discovery_;
    std::vector<Device> inputs_, adapters_;
    Uinput output_{nullptr, libevdev_uinput_destroy};
    std::vector<Grab> grabs_;
    std::vector<Peer> peers_;
    Router router_;
    Serial serial_;
    Mode mode_ = Mode::Local;
    wire::Report previous_{};
    std::string inputError_;
    bool dirty_ = true;
    bool stopping_ = false;
#ifdef KEYPASS_TIMING
    std::uint64_t localSamples_{}, localSumNs_{}, localMaxNs_{};
#endif
};

void Daemon::createOutput()
{
    Evdev device(libevdev_new(), libevdev_free);
    if (!device)
    {
        throw std::runtime_error("allocating virtual keyboard");
    }
    libevdev_set_name(device.get(), name);
    libevdev_set_id_bustype(device.get(), BUS_VIRTUAL);
    for (unsigned key = 1; key < keyCount; ++key)
    {
        if (keyboardCode(key) &&
            libevdev_enable_event_code(device.get(), EV_KEY, key, nullptr) < 0)
        {
            throw std::runtime_error("enabling virtual keyboard key");
        }
    }
    libevdev_uinput *output = nullptr;
    const int result = libevdev_uinput_create_from_device(
        device.get(), LIBEVDEV_UINPUT_OPEN_MANAGED, &output);
    if (result < 0)
    {
        errno = -result;
        throw systemError("create /dev/uinput keyboard");
    }
    output_.reset(output);
}

void Daemon::openInput(const Device &device)
{
    Fd fd(open(device.node.c_str(),
               O_RDONLY | O_CLOEXEC | O_NONBLOCK | O_NOFOLLOW));
    if (!fd)
    {
        throw systemError("open selected input interface " + device.node);
    }
    libevdev *raw = nullptr;
    const int opened = libevdev_new_from_fd(fd.get(), &raw);
    if (opened < 0)
    {
        errno = -opened;
        throw systemError("inspect selected evdev interface");
    }
    Evdev dev(raw, libevdev_free);
    // Hotplug can reuse an event node between discovery and open.
    // Confirm the identity of the actual descriptor before grabbing it.
    struct stat info{};
    if (fstat(fd.get(), &info) != 0 || !S_ISCHR(info.st_mode))
    {
        throw std::runtime_error("selected input endpoint disappeared");
    }
    Dev current(udev_device_new_from_devnum(udev_.get(), 'c', info.st_rdev),
                udev_device_unref);
    if (!current || !udev_device_get_syspath(current.get()) ||
        device.sysPath != udev_device_get_syspath(current.get()) ||
        (libevdev_get_name(raw) &&
         std::string_view(libevdev_get_name(raw)) == name))
    {
        throw std::runtime_error("selected input endpoint identity changed");
    }
    if ((!libevdev_has_event_code(raw, EV_KEY, KEY_A) &&
         !libevdev_has_event_code(raw, EV_KEY, KEY_KP1) &&
         !libevdev_has_event_code(raw, EV_KEY, KEY_1)) ||
        libevdev_has_event_code(raw, EV_REL, REL_X) ||
        libevdev_has_event_code(raw, EV_ABS, ABS_X))
    {
        throw std::runtime_error(
            "selected interface is not a keyboard-only interface");
    }
    for (unsigned key = 1; key < keyCount; ++key)
    {
        if (libevdev_get_event_value(raw, EV_KEY, key) != 0)
        {
            throw std::runtime_error(
                "waiting for the selected keyboard's keys to be released");
        }
    }
    // processInputs compares timestamps across keyboards to preserve chord
    // order, so every grabbed device must use the same clock.
    if (libevdev_set_clock_id(raw, CLOCK_MONOTONIC) < 0)
    {
        throw std::runtime_error("cannot select a monotonic input event clock");
    }
    const auto result = libevdev_grab(raw, LIBEVDEV_GRAB);
    if (result < 0)
    {
        errno = -result;
        throw systemError("grab selected keyboard");
    }
    grabs_.push_back({device, std::move(fd), std::move(dev), {}, {}});
}

void Daemon::emit(unsigned key, int value)
{
    if (!output_ ||
        libevdev_uinput_write_event(output_.get(), EV_KEY, key, value) < 0 ||
        libevdev_uinput_write_event(output_.get(), EV_SYN, SYN_REPORT, 0) < 0)
    {
        // Unwinding closes each evdev fd before destroying the virtual device.
        throw OutputFailure(
            "virtual keyboard write failed; releasing all grabs");
    }
}

void Daemon::switchMode(Mode target)
{
    if (target == mode_)
    {
        return;
    }
    if (target == Mode::Remote)
    {
        if (serial_.releaseDeadline() || nextConfig_ || stopping_)
        {
            throw std::runtime_error("remote handoff or shutdown in progress");
        }
        if (!serial_.ready() || grabs_.empty() ||
            grabs_.size() != config_.keyboards.size() || !inputError_.empty())
        {
            throw std::runtime_error(
                "remote requires a ready Pico and all selected keyboards");
        }
        for (unsigned key = 0; key < keyCount; ++key)
        {
            if (router_.delivered()[key])
            {
                emit(key, 0);
            }
        }
    }
    if (target == Mode::Local)
    {
        serial_.finishRemote(Clock::now());
    }
    else if (!serial_.release() && serial_.ready())
    {
        serial_.close("serial release queue full", Clock::now());
    }
    router_.quarantineHeld();
    previous_ = {};
    mode_ = serial_.ready() ? target : Mode::Local;
}

void Daemon::drop(std::size_t i)
{
    if (mode_ == Mode::Remote)
    {
        switchMode(Mode::Local);
    }
    for (unsigned key = 0; key < keyCount; ++key)
    {
        if (router_.remove(grabs_[i].pressed, key))
        {
            emit(key, 0);
        }
    }
    grabs_.erase(grabs_.begin() + i);
}

void Daemon::refresh(Inventory inventory)
{
    inputs_ = std::move(inventory.inputs);
    adapters_ = std::move(inventory.adapters);
    std::vector<const Device *> desired;
    inputError_.clear();
    for (const auto &selector : config_.keyboards)
    {
        const auto match = resolve(selector, inputs_);
        if (match.device &&
            std::ranges::find(desired, match.device) == desired.end())
        {
            desired.push_back(match.device);
        }
        else
        {
            inputError_ = match.ambiguous || match.device
                              ? "ambiguous or overlapping keyboard selectors"
                              : "selected keyboard unavailable";
        }
    }
    for (std::size_t i = grabs_.size(); i > 0; --i)
    {
        const auto &identity = grabs_[i - 1].identity;
        if (std::ranges::none_of(desired,
                                 [&](const auto *dev)
                                 {
                                     return dev->sysPath == identity.sysPath &&
                                            dev->node == identity.node;
                                 }))
        {
            drop(i - 1);
        }
    }
    for (const auto *device : desired)
    {
        if (std::ranges::any_of(
                grabs_, [&](const auto &grab)
                { return grab.identity.sysPath == device->sysPath; }))
        {
            continue;
        }
        try
        {
            if (!output_)
            {
                createOutput();
            }
            openInput(*device);
        }
        catch (const std::exception &error)
        {
            inputError_ = error.what();
        }
    }
}

bool Daemon::readInput(Grab &grab, unsigned &budget)
{
    while (!grab.drained && budget != 0)
    {
        --budget;
        input_event event{};
        const auto result = libevdev_next_event(
            grab.evdev.get(), LIBEVDEV_READ_FLAG_NORMAL, &event);
        if (result == -EINTR)
        {
            continue;
        }
        if (result == -EAGAIN)
        {
            grab.drained = true;
            return true;
        }
        if (result != LIBEVDEV_READ_STATUS_SUCCESS)
        {
            // SYN_DROPPED invalidates this stream until the next open.
            grab.drained = grab.interrupted = true;
            inputError_ = "selected keyboard event stream interrupted";
            switchMode(Mode::Local);
            dirty_ = true;
            return true;
        }
        if (event.type == EV_KEY && keyboardCode(event.code))
        {
            grab.next = event;
            return true;
        }
    }
    return grab.drained;
}

void Daemon::route(Grab &grab, const input_event &event)
{
    const auto decision =
        router_.event(grab.pressed, event.code, event.value, config_.shortcuts);
    if (decision.action)
    {
        const auto action = *decision.action;
        const auto target =
            action == Action::Local ||
                    (action == Action::Toggle && mode_ == Mode::Remote)
                ? Mode::Local
                : Mode::Remote;
        if (target == Mode::Local ||
            (!serial_.releaseDeadline() && !nextConfig_ && !stopping_ &&
             serial_.ready() && inputError_.empty() && !grabs_.empty() &&
             grabs_.size() == config_.keyboards.size()))
        {
            switchMode(target);
        }
    }
    if (!decision.forward)
    {
        return;
    }
    if (mode_ == Mode::Local)
    {
        emit(event.code, event.value);
#ifdef KEYPASS_TIMING
        timespec now{};
        if (clock_gettime(CLOCK_MONOTONIC, &now) == 0)
        {
            const auto elapsed =
                (now.tv_sec - event.time.tv_sec) * 1'000'000'000LL +
                now.tv_nsec - event.time.tv_usec * 1'000LL;
            if (elapsed >= 0)
            {
                ++localSamples_;
                localSumNs_ += elapsed;
                localMaxNs_ =
                    std::max(localMaxNs_, static_cast<std::uint64_t>(elapsed));
            }
        }
#endif
    }
    else if (event.value != 2)
    {
        const auto report = router_.report();
        if (report != previous_ && !serial_.submit(report))
        {
            serial_.close("serial state queue full", Clock::now());
            switchMode(Mode::Local);
        }
        previous_ = report;
    }
}

void Daemon::processInputs(const std::vector<pollfd> &watched)
{
    for (std::size_t i = 0; i < grabs_.size(); ++i)
    {
        auto &grab = grabs_[i];
        grab.interrupted =
            watched[i + 5].revents & (POLLERR | POLLHUP | POLLNVAL);
        grab.drained = grab.interrupted;
        if (grab.interrupted)
        {
            grab.next.reset();
            inputError_ = "selected keyboard event stream interrupted";
            switchMode(Mode::Local);
            dirty_ = true;
        }
    }
    unsigned budget = 64;
    while (auto *grab = nextInput(grabs_, [&](Grab &source)
                                  { return readInput(source, budget); }))
    {
        const auto event = *grab->next;
        grab->next.reset();
        route(*grab, event);
    }
    for (std::size_t i = grabs_.size(); i > 0; --i)
    {
        if (grabs_[i - 1].interrupted)
        {
            drop(i - 1);
        }
    }
}

void Daemon::reload()
{
    if (nextConfig_)
    {
        throw std::runtime_error("configuration reload already pending");
    }
    nextConfig_ = loadConfig(configPath_);
    switchMode(Mode::Local);
    if (!serial_.releaseDeadline())
    {
        applyReload();
    }
}

void Daemon::applyReload()
{
    while (!grabs_.empty())
    {
        drop(grabs_.size() - 1);
    }
    serial_.close("configuration reloaded", Clock::now());
    config_ = std::move(*nextConfig_);
    nextConfig_.reset();
    dirty_ = true;
}

Json Daemon::status() const
{
    Json result = {{"mode", mode_ == Mode::Local ? "LOCAL" : "REMOTE"},
                   {"keyboards", grabs_.size()},
                   {"configured", config_.keyboards.size()},
                   {"input_error", inputError_},
                   {"serial", serialStatus()}};
#ifdef KEYPASS_TIMING
    result["local_samples"] = localSamples_;
    result["local_mean_ns"] = localSamples_ ? localSumNs_ / localSamples_ : 0;
    result["local_max_ns"] = localMaxNs_;
#endif
    return result;
}

Json Daemon::serialStatus() const
{
    const auto &s = config_.serial;
    auto state = serial_.status();
    state["configured"] = {
        {"link", s.link},           {"path", s.physicalPath},
        {"serial", s.serial},       {"id_serial", s.serialFull},
        {"vendor", s.vendor},       {"product", s.product},
        {"interface", s.interface}, {"port", s.port}};
    return state;
}

std::string Daemon::command(std::string_view request)
{
    if (request == "local" || request == "remote" || request == "toggle")
    {
        switchMode(request == "local" ||
                           (request == "toggle" && mode_ == Mode::Remote)
                       ? Mode::Local
                       : Mode::Remote);
        if (request == "remote" && mode_ != Mode::Remote)
        {
            throw std::runtime_error("Pico could not enter remote mode");
        }
        return status().dump(-1, ' ', false, Json::error_handler_t::replace);
    }
    if (request == "status" || request == "doctor")
    {
        return status().dump(-1, ' ', false, Json::error_handler_t::replace);
    }
    if (request == "devices")
    {
        return deviceList(inputs_).dump(-1, ' ', false,
                                        Json::error_handler_t::replace);
    }
    if (request == "serial list" || request == "serial discover")
    {
        return deviceList(adapters_).dump(-1, ' ', false,
                                          Json::error_handler_t::replace);
    }
    if (request == "serial status" || request == "serial inspect" ||
        request == "pico status")
    {
        return serialStatus().dump(-1, ' ', false,
                                   Json::error_handler_t::replace);
    }
    if (request == "pico version")
    {
        if (!serial_.ready())
        {
            throw std::runtime_error("Pico is unavailable");
        }
        return serial_.version();
    }
    if (request == "config show")
    {
        return config_.source;
    }
    if (request == "config validate")
    {
        loadConfig(configPath_);
        return "configuration valid";
    }
    if (request == "reload")
    {
        reload();
        return "configuration reloaded";
    }
    constexpr std::string_view set = "shortcut ";
    if (request.starts_with(set))
    {
        const auto args = request.substr(set.size());
        const auto sep = args.find(' ');
        const auto kind = args.substr(0, sep);
        if (sep == std::string_view::npos ||
            (kind != "local" && kind != "remote" && kind != "toggle"))
        {
            throw std::runtime_error(
                "expected shortcut local|remote|toggle KEY_...");
        }
        const auto action = kind == "local"    ? Action::Local
                            : kind == "remote" ? Action::Remote
                                               : Action::Toggle;
        auto shortcut = parseShortcut(args.substr(sep + 1), action);
        auto next = config_.shortcuts;
        std::erase_if(next, [&](auto item) { return item.action == action; });
        for (const auto &existing : next)
        {
            if (existing.trigger == shortcut.trigger &&
                existing.modifiers == shortcut.modifiers)
            {
                throw std::runtime_error("conflicting shortcuts");
            }
        }
        next.push_back(shortcut);
        config_.shortcuts = std::move(next);
        return "runtime shortcut updated";
    }
    throw std::runtime_error("unknown control command");
}

void Daemon::acceptPeer()
{
    Fd fd(accept4(listener_.fd(), nullptr, nullptr,
                  SOCK_NONBLOCK | SOCK_CLOEXEC));
    if (!fd || peers_.size() == maxClients)
    {
        return;
    }
    ucred peer{};
    socklen_t size = sizeof(peer);
    if (getsockopt(fd.get(), SOL_SOCKET, SO_PEERCRED, &peer, &size) == 0 &&
        size == sizeof(peer) && peer.pid > 0 &&
        peer.uid != static_cast<uid_t>(-1))
    {
        // Socket mode and parent directory govern group access, including
        // supplementary groups. SO_PEERCRED requires a valid Linux peer.
        peers_.push_back({std::move(fd), Clock::now() + 1s, {}});
    }
}

void Daemon::serve(Peer &peer)
{
    std::array<char, 1024> request{};
    const auto size =
        recv(peer.fd.get(), request.data(), request.size(), MSG_TRUNC);
    if (size <= 0)
    {
        return;
    }
    std::string response;
    try
    {
        const std::string_view message(
            request.data(), std::min<std::size_t>(size, request.size()));
        if (size >= static_cast<ssize_t>(request.size()) ||
            !message.starts_with("KP1 ") ||
            message.find_first_of("\r\n\0", 0, 3) != std::string_view::npos)
        {
            throw std::runtime_error("invalid IPC request or protocol version");
        }
        const auto request = message.substr(4);
        response = "OK " + command(request);
        if (serial_.releaseDeadline())
        {
            if (request == "reload")
            {
                peer.releaseReply = std::move(response);
                return;
            }
            if (request == "local" || request == "toggle")
            {
                // Build a fresh status once the UART fence resolves.
                peer.releaseReply.emplace();
                return;
            }
        }
        if (response.size() > 65535)
        {
            throw std::runtime_error("control response exceeds size limit");
        }
    }
    catch (const OutputFailure &)
    {
        throw;
    }
    catch (const std::exception &error)
    {
        response = std::string("ERR ") + error.what();
    }
    send(peer.fd.get(), response.data(), response.size(), MSG_NOSIGNAL);
}

int Daemon::poll(pollfd *fds, nfds_t count, int timeout) const
{
    if (const auto deadline = serial_.releaseDeadline())
    {
        const auto remaining = std::chrono::ceil<std::chrono::milliseconds>(
            *deadline - Clock::now());
        timeout = std::min(timeout,
                           static_cast<int>(std::max(0ms, remaining).count()));
    }
    return ::poll(fds, count, timeout);
}

void Daemon::run()
{
    sd_notify(0, "READY=1");
    auto last = Clock::now();
    auto lastBoot = bootTime();
    auto scan = last + 1s;
    while (true)
    {
        if (stopping_ && !serial_.releaseDeadline())
        {
            return;
        }
        const auto now = Clock::now();
        const auto boot = bootTime();
        // The boot clock includes suspend time. Its drift relative to the
        // monotonic clock invalidates a pre-suspend remote session.
        if (now - last > 500ms || boot - lastBoot - (now - last) > 100ms)
        {
            switchMode(Mode::Local);
            serial_.close("event loop interrupted", now);
            dirty_ = true;
        }
        last = now;
        lastBoot = boot;
        if (dirty_ || now >= scan)
        {
            discovery_.request();
            dirty_ = false;
            scan = now + 1s;
        }
        serial_.refresh(resolve(config_.serial, adapters_), config_.baud, now);
        if (!serial_.ready())
        {
            switchMode(Mode::Local);
        }
        std::vector<pollfd> watched{
            {signals_.get(), POLLIN, 0},
            {listener_.fd(), POLLIN, 0},
            {udev_monitor_get_fd(monitor_.get()), POLLIN, 0},
            {serial_.fd(), serial_.events(), 0},
            {discovery_.fd(), POLLIN, 0}};
        for (const auto &grab : grabs_)
        {
            watched.push_back({grab.fd.get(), POLLIN, 0});
        }
        const auto firstPeer = watched.size();
        for (const auto &peer : peers_)
        {
            watched.push_back(
                {peer.fd.get(),
                 static_cast<short>(peer.releaseReply ? 0 : POLLIN), 0});
        }
        // libevdev can still hold unread events after the kernel fd drains.
        const bool pending = std::ranges::any_of(
            grabs_,
            [](const Grab &grab)
            {
                return grab.next ||
                       libevdev_has_event_pending(grab.evdev.get()) > 0;
            });
        if (poll(watched.data(), watched.size(), pending ? 0 : 50) < 0)
        {
            if (errno == EINTR)
            {
                continue;
            }
            throw systemError("poll");
        }
        const auto polled = Clock::now();
        if (bootTime() - lastBoot - (polled - last) > 100ms)
        {
            switchMode(Mode::Local);
            serial_.close("system resumed from suspend", polled);
            dirty_ = true;
            continue;
        }
        serial_.service(watched[3].revents, polled);
        if (!serial_.ready())
        {
            switchMode(Mode::Local);
        }
        if (watched[0].revents & POLLIN)
        {
            signalfd_siginfo signal{};
            if (::read(signals_.get(), &signal, sizeof(signal)) ==
                sizeof(signal))
            {
                if (signal.ssi_signo != SIGHUP)
                {
                    stopping_ = true;
                    switchMode(Mode::Local);
                    continue;
                }
                try
                {
                    reload();
                }
                catch (const OutputFailure &)
                {
                    throw;
                }
                catch (const std::exception &error)
                {
                    std::cerr << error.what() << '\n';
                }
                continue;
            }
        }
        if (watched[2].revents & POLLIN)
        {
            for (unsigned i = 0; i < 64; ++i)
            {
                Dev event(udev_monitor_receive_device(monitor_.get()),
                          udev_device_unref);
                if (!event)
                {
                    break;
                }
                dirty_ = true;
            }
        }
        processInputs(watched);
        if (watched[4].revents & POLLIN)
        {
            if (auto inventory = discovery_.take())
            {
                refresh(std::move(*inventory));
                serial_.refresh(resolve(config_.serial, adapters_),
                                config_.baud, polled);
                if (!serial_.ready())
                {
                    switchMode(Mode::Local);
                }
            }
        }
        if (nextConfig_ && !serial_.releaseDeadline())
        {
            applyReload();
        }
        for (std::size_t i = peers_.size(); i > 0; --i)
        {
            const auto events = watched[firstPeer + i - 1].revents;
            auto &peer = peers_[i - 1];
            if (peer.releaseReply && !serial_.releaseDeadline() && !events)
            {
                const auto response =
                    peer.releaseReply->empty()
                        ? "OK " + status().dump(-1, ' ', false,
                                                Json::error_handler_t::replace)
                        : *peer.releaseReply;
                send(peer.fd.get(), response.data(), response.size(),
                     MSG_NOSIGNAL);
                peers_.erase(peers_.begin() + i - 1);
                continue;
            }
            if (events & POLLIN)
            {
                serve(peer);
            }
            if ((events && (!peer.releaseReply || (events & ~POLLIN))) ||
                polled >= peer.timeout)
            {
                peers_.erase(peers_.begin() + i - 1);
            }
        }
        if (watched[1].revents & POLLIN)
        {
            acceptPeer();
        }
        sd_notify(0, "WATCHDOG=1");
    }
}
} // namespace

int main(int argc, char **argv)
{
    if (argc > 3)
    {
        std::cerr << "usage: keypassd [CONFIG [SOCKET]]\n";
        return 2;
    }
    try
    {
        Daemon daemon(argc > 1 ? argv[1] : "/etc/keypass/keypass.toml",
                      argc > 2 ? argv[2] : "/run/keypass/control.sock");
        daemon.run();
    }
    catch (const std::exception &error)
    {
        std::cerr << "keypassd: " << error.what() << '\n';
        return 1;
    }
}
