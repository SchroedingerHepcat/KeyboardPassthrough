#pragma once

#include "platform.hpp"

#include <condition_variable>
#include <exception>
#include <mutex>
#include <thread>

namespace keypass::host
{
struct Inventory
{
    std::vector<Device> inputs, adapters;
};

class Discovery
{
  public:
    Discovery();
    void request();
    std::optional<Inventory> take();
    int fd() const { return signal_.get(); }

  private:
    void work(std::stop_token stop);
    Fd signal_;
    std::mutex mutex_;
    std::condition_variable_any ready_;
    bool requested_{};
    std::optional<Inventory> pending_;
    std::exception_ptr error_;
    std::jthread worker_;
};
} // namespace keypass::host
