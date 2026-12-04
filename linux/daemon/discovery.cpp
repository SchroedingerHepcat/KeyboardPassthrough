#include "discovery.hpp"

#include <cerrno>
#include <libudev.h>
#include <sys/eventfd.h>
#include <unistd.h>
#include <utility>

namespace keypass::host
{
#ifdef KEYPASS_TEST_PTY_DISCOVERY
void discoverFixturePty(std::vector<Device> &adapters);
#endif

Discovery::Discovery() : signal_(eventfd(0, EFD_NONBLOCK | EFD_CLOEXEC))
{
    if (!signal_)
    {
        throw systemError("create discovery eventfd");
    }
    worker_ = std::jthread([this](std::stop_token stop) { work(stop); });
}

// Reconcile inventories rather than applying individual hotplug events.
// A pending scan can absorb repeated notifications because it reads fresh
// state.
void Discovery::request()
{
    {
        std::lock_guard lock(mutex_);
        requested_ = true;
    }
    ready_.notify_one();
}

std::optional<Inventory> Discovery::take()
{
    std::uint64_t events{};
    if (read(signal_.get(), &events, sizeof(events)) < 0 && errno != EAGAIN &&
        errno != EINTR)
    {
        throw systemError("read discovery eventfd");
    }
    std::lock_guard lock(mutex_);
    if (error_)
    {
        std::rethrow_exception(error_);
    }
    return std::exchange(pending_, {});
}

void Discovery::work(std::stop_token stop)
{
    std::unique_ptr<udev, decltype(&udev_unref)> udev(udev_new(), udev_unref);
    while (!stop.stop_requested())
    {
        {
            std::unique_lock lock(mutex_);
            if (!ready_.wait(lock, stop, [&] { return requested_; }))
            {
                return;
            }
            requested_ = false;
        }
        try
        {
            if (!udev)
            {
                throw std::runtime_error("initialize udev enumeration context");
            }
            Inventory next{enumerate(udev.get(), "input"),
                           enumerate(udev.get(), "tty")};
#ifdef KEYPASS_TEST_PTY_DISCOVERY
            discoverFixturePty(next.adapters);
#endif
            std::lock_guard lock(mutex_);
            pending_ = std::move(next);
        }
        catch (...)
        {
            std::lock_guard lock(mutex_);
            error_ = std::current_exception();
        }
        const std::uint64_t one = 1;
        while (write(signal_.get(), &one, sizeof(one)) < 0 && errno == EINTR)
        {
        }
    }
}
} // namespace keypass::host
