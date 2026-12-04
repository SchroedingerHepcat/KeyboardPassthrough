#pragma once

#include <keypass/mode.hpp>
#include <keypass/protocol.hpp>

#include <array>
#include <bitset>
#include <cstdint>
#include <optional>
#include <vector>

namespace keypass
{

inline constexpr std::size_t keyCount = 768;
using Keys = std::bitset<keyCount>;

enum class Action
{
    Local,
    Remote,
    Toggle
};

struct Shortcut
{
    unsigned trigger{};
    Keys modifiers{};
    Action action{};
};

struct Routing
{
    std::optional<Action> action;
    bool forward{};
};

class Router
{
  public:
    Routing event(Keys &device, unsigned key, int value,
                  const std::vector<Shortcut> &shortcuts);
    bool remove(Keys &device, unsigned key);
    void quarantineHeld();
    const Keys &delivered() const { return delivered_; }
    wire::Report report() const;

  private:
    std::array<unsigned, keyCount> held_{};
    Keys delivered_;
    Keys quarantined_;
};

std::uint8_t hidUsage(unsigned linuxKey);
} // namespace keypass
