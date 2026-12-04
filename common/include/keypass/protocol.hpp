#pragma once

#include <array>
#include <cstddef>
#include <cstdint>
#include <optional>
#include <span>

namespace keypass::wire
{
inline constexpr std::uint8_t version = 1;
inline constexpr std::array<std::uint8_t, 4> identity{'K', 'P', 'A', 'S'};
inline constexpr std::uint8_t usbReady = 1;
inline constexpr std::size_t maxPayload = 16;
inline constexpr std::size_t maxFrame = maxPayload + 8;

enum class Type : std::uint8_t
{
    Hello = 1,
    Identity,
    Ping,
    Status,
    State,
    Release,
    Error
};

struct Frame
{
    Type type{};
    std::uint8_t sequence{};
    std::uint8_t size{};
    std::array<std::uint8_t, maxPayload> payload{};
    std::uint8_t revision = version;
};

struct Encoded
{
    std::array<std::uint8_t, maxFrame> bytes{};
    std::size_t size{};
};

// Only the first Encoded::size bytes go on the wire. A zero size signals
// a payload that exceeds the protocol limit.
Encoded encode(const Frame &frame);

class Decoder
{
  public:
    // Feed one byte at a time. After a rejected candidate, decoding can
    // continue from the next sync marker without reopening the UART.
    std::optional<Frame> push(std::uint8_t byte);
    std::size_t errors() const { return errors_; }

  private:
    std::array<std::uint8_t, maxFrame> bytes_{};
    std::size_t used_{};
    std::size_t errors_{};
};

using Report = std::array<std::uint8_t, 8>;
} // namespace keypass::wire
