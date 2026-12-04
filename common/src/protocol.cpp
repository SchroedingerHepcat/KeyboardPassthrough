#include <keypass/protocol.hpp>

#include <algorithm>

namespace keypass::wire
{
namespace
{
constexpr std::uint8_t sync[] = {0x4b, 0xa7};
constexpr std::size_t header = 6;

std::uint16_t crc(std::span<const std::uint8_t> bytes)
{
    std::uint16_t value = 0xffff;
    for (auto byte : bytes)
    {
        value ^= static_cast<std::uint16_t>(byte) << 8;
        for (int bit = 0; bit < 8; ++bit)
        {
            value = static_cast<std::uint16_t>(
                (value & 0x8000) ? (value << 1) ^ 0x1021 : value << 1);
        }
    }
    return value;
}
} // namespace

Encoded encode(const Frame &frame)
{
    Encoded result;
    if (frame.size > maxPayload)
    {
        return result;
    }
    result.bytes = {sync[0],        sync[1],
                    frame.revision, static_cast<std::uint8_t>(frame.type),
                    frame.sequence, frame.size};
    std::copy_n(frame.payload.begin(), frame.size,
                result.bytes.begin() + header);
    const auto end = header + frame.size;
    const auto check = crc(std::span(result.bytes).subspan(2, end - 2));
    result.bytes[end] = static_cast<std::uint8_t>(check);
    result.bytes[end + 1] = static_cast<std::uint8_t>(check >> 8);
    result.size = end + 2;
    return result;
}

std::optional<Frame> Decoder::push(std::uint8_t byte)
{
    bytes_[used_++] = byte;
    while (used_ > 0)
    {
        if (bytes_[0] == sync[0])
        {
            if (used_ == 1 || (bytes_[1] == sync[1] && used_ < header))
            {
                return {};
            }
            if (bytes_[1] == sync[1] && bytes_[5] <= maxPayload)
            {
                const auto end = header + bytes_[5];
                if (used_ < end + 2)
                {
                    return {};
                }
                const auto check = crc(std::span(bytes_).subspan(2, end - 2));
                if (check == (bytes_[end] | (bytes_[end + 1] << 8)))
                {
                    Frame result{static_cast<Type>(bytes_[3]),
                                 bytes_[4],
                                 bytes_[5],
                                 {},
                                 bytes_[2]};
                    std::copy_n(bytes_.begin() + header, result.size,
                                result.payload.begin());
                    std::move(bytes_.begin() + end + 2, bytes_.begin() + used_,
                              bytes_.begin());
                    used_ -= end + 2;
                    return result;
                }
            }
            ++errors_;
        }
        // A corrupt length may have pulled the next frame into this buffer.
        // Slide one byte and check again instead of throwing it away.
        std::move(bytes_.begin() + 1, bytes_.begin() + used_, bytes_.begin());
        --used_;
    }
    return {};
}
} // namespace keypass::wire
