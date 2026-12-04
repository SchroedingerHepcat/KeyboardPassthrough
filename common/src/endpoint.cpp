#include <keypass/endpoint.hpp>

#include <algorithm>

namespace keypass::wire
{
void Endpoint::reset()
{
    active_ = false;
    head_ = 0;
    count_ = 0;
    // USB may still be busy. Keep the empty report queued until it can
    // replace the last report the host saw.
    enqueue({});
}

bool Endpoint::enqueue(const Report &report)
{
    if (count_ == queue_.size())
    {
        return false;
    }
    queue_[(head_ + count_) % queue_.size()] = report;
    ++count_;
    return true;
}

std::optional<Report> Endpoint::nextReport() const
{
    if (count_ == 0)
    {
        return {};
    }
    return queue_[head_];
}

void Endpoint::reportSubmitted()
{
    if (count_ != 0)
    {
        head_ = (head_ + 1) % queue_.size();
        --count_;
    }
}

void Endpoint::tick(std::uint32_t now, bool mounted)
{
    if (active_ && (!mounted || now - last_ >= timeoutMs))
    {
        reset();
    }
}

std::optional<Frame> Endpoint::receive(const Frame &frame, std::uint32_t now,
                                       bool mounted)
{
    tick(now, mounted);
    const auto error = [&](std::uint8_t reason)
    {
        reset();
        return Frame{Type::Error, frame.sequence, 1, {reason}};
    };

    if (frame.revision != version)
    {
        return error(1);
    }
    if (frame.type == Type::Hello && frame.size == identity.size() &&
        std::equal(identity.begin(), identity.end(), frame.payload.begin()))
    {
        reset();
        active_ = mounted;
        expected_ = static_cast<std::uint8_t>(frame.sequence + 1);
        last_ = now;
        return Frame{Type::Identity,
                     frame.sequence,
                     8,
                     {'K', 'P', 'A', 'S', KEYPASS_VERSION_MAJOR,
                      KEYPASS_VERSION_MINOR, KEYPASS_VERSION_PATCH,
                      static_cast<std::uint8_t>(mounted ? usbReady : 0)}};
    }
    if (!active_ || frame.sequence != expected_)
    {
        return error(2);
    }
    ++expected_;
    last_ = now;
    if (frame.type == Type::Ping && frame.size == 0)
    {
        return Frame{Type::Status, frame.sequence, 1, {usbReady}};
    }
    if (frame.type == Type::Release && frame.size == 0)
    {
        if (!enqueue({}))
        {
            return error(3);
        }
        return {};
    }
    if (frame.type == Type::State && frame.size == Report{}.size())
    {
        Report report;
        std::copy_n(frame.payload.begin(), report.size(), report.begin());
        if (report[1] != 0 ||
            std::any_of(report.begin() + 2, report.end(),
                        [](auto usage) { return usage > 0x73; }))
        {
            return error(4);
        }
        if (!enqueue(report))
        {
            return error(3);
        }
        return {};
    }
    return error(4);
}
} // namespace keypass::wire
