#pragma once

#include <keypass/protocol.hpp>

namespace keypass::wire
{
inline constexpr std::uint32_t timeoutMs = 600;

class Endpoint
{
  public:
    std::optional<Frame> receive(const Frame &frame, std::uint32_t now,
                                 bool mounted);
    void tick(std::uint32_t now, bool mounted);
    std::optional<Report> nextReport() const;
    void reportSubmitted();
    void reset();

  private:
    bool enqueue(const Report &report);
    std::array<Report, 32> queue_{};
    std::size_t head_{};
    std::size_t count_{};
    std::uint32_t last_{};
    std::uint8_t expected_{};
    bool active_{};
};
} // namespace keypass::wire
