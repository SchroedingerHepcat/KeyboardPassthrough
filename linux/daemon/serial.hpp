#pragma once

#include "platform.hpp"

#include <chrono>

namespace keypass::host
{
using Clock = std::chrono::steady_clock;

class Serial
{
  public:
    void refresh(const Resolution &resolution, unsigned baud,
                 Clock::time_point now);
    void service(short events, Clock::time_point now);
    void close(std::string reason, Clock::time_point now);
    bool submit(const wire::Report &report);
    bool release();
    // Confirm that the Pico has accepted the release into its HID queue.
    // On failure, close the link and let the Pico watchdog clear the state.
    void finishRemote(Clock::time_point now);
    auto releaseDeadline() const { return releaseDeadline_; }
    bool ready() const { return ready_; }
    int fd() const { return port_.get(); }
    short events() const;
    Json status() const;
    std::string version() const { return firmware_; }

  private:
    bool enqueue(wire::Frame frame);
    void read(Clock::time_point now);
    void write(Clock::time_point now);
    void receive(const wire::Frame &frame, Clock::time_point now);
    Fd port_;
    Device device_;
    std::string error_ = "adapter unavailable";
    std::string firmware_;
    unsigned baud_ = 115200;
    wire::Decoder decoder_;
    std::array<wire::Encoded, 64> tx_{};
    std::size_t head_{}, count_{}, offset_{};
    std::uint8_t sequence_{};
    std::optional<wire::Type> reply_;
    std::optional<Clock::time_point> releaseDeadline_;
    bool releaseProbe_{};
    std::uint8_t replySequence_{};
    Clock::time_point retry_{}, deadline_{}, heartbeat_{};
    std::chrono::milliseconds backoff_{100};
    bool ready_{};
};
} // namespace keypass::host
