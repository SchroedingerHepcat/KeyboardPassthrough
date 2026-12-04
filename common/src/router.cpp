#include <keypass/router.hpp>

#include <linux/input-event-codes.h>

namespace keypass
{
Routing Router::event(Keys &device, unsigned key, int value,
                      const std::vector<Shortcut> &shortcuts)
{
    if (key >= keyCount)
    {
        return {};
    }
    if (value == 0)
    {
        return {{}, remove(device, key)};
    }
    if (value == 2)
    {
        return {{}, device[key] && delivered_[key]};
    }
    if (value != 1 || device[key])
    {
        return {};
    }
    device.set(key);
    if (++held_[key] != 1)
    {
        return {};
    }
    for (const auto &shortcut : shortcuts)
    {
        if (shortcut.trigger != key)
        {
            continue;
        }
        bool match = true;
        for (const auto modifier :
             {KEY_LEFTCTRL, KEY_LEFTSHIFT, KEY_LEFTALT, KEY_LEFTMETA,
              KEY_RIGHTCTRL, KEY_RIGHTSHIFT, KEY_RIGHTALT, KEY_RIGHTMETA})
        {
            if (shortcut.modifiers[modifier] != (held_[modifier] != 0))
            {
                match = false;
                break;
            }
        }
        if (match)
        {
            quarantined_.set(key);
            return {shortcut.action, false};
        }
    }
    if (quarantined_[key])
    {
        return {};
    }
    delivered_.set(key);
    return {{}, true};
}

bool Router::remove(Keys &device, unsigned key)
{
    if (key >= keyCount || !device[key])
    {
        return false;
    }
    device.reset(key);
    if (--held_[key] != 0)
    {
        return false;
    }
    quarantined_.reset(key);
    const bool forward = delivered_[key];
    delivered_.reset(key);
    return forward;
}

void Router::quarantineHeld()
{
    delivered_.reset();
    for (std::size_t i = 0; i < held_.size(); ++i)
    {
        quarantined_[i] = held_[i] != 0;
    }
}

wire::Report Router::report() const
{
    wire::Report report{};
    std::size_t slots = 2;
    bool overflow = false;
    for (unsigned i = 0; i < keyCount; ++i)
    {
        if (!delivered_[i])
        {
            continue;
        }
        const auto usage = hidUsage(i);
        if (usage >= 0xe0 && usage <= 0xe7)
        {
            report[0] |= static_cast<std::uint8_t>(1u << (usage - 0xe0));
        }
        else if (usage != 0 && slots < report.size())
        {
            report[slots++] = usage;
        }
        else if (usage != 0)
        {
            overflow = true;
        }
    }
    // Boot keyboards signal ErrorRollOver in every key slot, retaining
    // modifiers. A partial list could look like a real key release.
    if (overflow)
    {
        for (std::size_t i = 2; i < report.size(); ++i)
        {
            report[i] = 1;
        }
    }
    return report;
}

std::uint8_t hidUsage(unsigned key)
{
    constexpr unsigned letters[] = {
        KEY_A, KEY_B, KEY_C, KEY_D, KEY_E, KEY_F, KEY_G, KEY_H, KEY_I,
        KEY_J, KEY_K, KEY_L, KEY_M, KEY_N, KEY_O, KEY_P, KEY_Q, KEY_R,
        KEY_S, KEY_T, KEY_U, KEY_V, KEY_W, KEY_X, KEY_Y, KEY_Z};
    for (unsigned i = 0; i < std::size(letters); ++i)
    {
        if (key == letters[i])
        {
            return static_cast<std::uint8_t>(4 + i);
        }
    }
    if (key >= KEY_1 && key <= KEY_0)
    {
        return static_cast<std::uint8_t>(0x1e + key - KEY_1);
    }
    if (key >= KEY_F1 && key <= KEY_F10)
    {
        return static_cast<std::uint8_t>(0x3a + key - KEY_F1);
    }
    if (key >= KEY_F13 && key <= KEY_F24)
    {
        return static_cast<std::uint8_t>(0x68 + key - KEY_F13);
    }
    switch (key)
    {
    case KEY_ENTER:
        return 0x28;
    case KEY_ESC:
        return 0x29;
    case KEY_BACKSPACE:
        return 0x2a;
    case KEY_TAB:
        return 0x2b;
    case KEY_SPACE:
        return 0x2c;
    case KEY_MINUS:
        return 0x2d;
    case KEY_EQUAL:
        return 0x2e;
    case KEY_LEFTBRACE:
        return 0x2f;
    case KEY_RIGHTBRACE:
        return 0x30;
    case KEY_BACKSLASH:
        return 0x31;
    case KEY_SEMICOLON:
        return 0x33;
    case KEY_APOSTROPHE:
        return 0x34;
    case KEY_GRAVE:
        return 0x35;
    case KEY_COMMA:
        return 0x36;
    case KEY_DOT:
        return 0x37;
    case KEY_SLASH:
        return 0x38;
    case KEY_CAPSLOCK:
        return 0x39;
    case KEY_F11:
        return 0x44;
    case KEY_F12:
        return 0x45;
    case KEY_SYSRQ:
        return 0x46;
    case KEY_SCROLLLOCK:
        return 0x47;
    case KEY_PAUSE:
        return 0x48;
    case KEY_INSERT:
        return 0x49;
    case KEY_HOME:
        return 0x4a;
    case KEY_PAGEUP:
        return 0x4b;
    case KEY_DELETE:
        return 0x4c;
    case KEY_END:
        return 0x4d;
    case KEY_PAGEDOWN:
        return 0x4e;
    case KEY_RIGHT:
        return 0x4f;
    case KEY_LEFT:
        return 0x50;
    case KEY_DOWN:
        return 0x51;
    case KEY_UP:
        return 0x52;
    case KEY_NUMLOCK:
        return 0x53;
    case KEY_KPSLASH:
        return 0x54;
    case KEY_KPASTERISK:
        return 0x55;
    case KEY_KPMINUS:
        return 0x56;
    case KEY_KPPLUS:
        return 0x57;
    case KEY_KPENTER:
        return 0x58;
    case KEY_KP1:
        return 0x59;
    case KEY_KP2:
        return 0x5a;
    case KEY_KP3:
        return 0x5b;
    case KEY_KP4:
        return 0x5c;
    case KEY_KP5:
        return 0x5d;
    case KEY_KP6:
        return 0x5e;
    case KEY_KP7:
        return 0x5f;
    case KEY_KP8:
        return 0x60;
    case KEY_KP9:
        return 0x61;
    case KEY_KP0:
        return 0x62;
    case KEY_KPDOT:
        return 0x63;
    case KEY_102ND:
        return 0x64;
    case KEY_COMPOSE:
        return 0x65;
    case KEY_KPEQUAL:
        return 0x67;
    case KEY_LEFTCTRL:
        return 0xe0;
    case KEY_LEFTSHIFT:
        return 0xe1;
    case KEY_LEFTALT:
        return 0xe2;
    case KEY_LEFTMETA:
        return 0xe3;
    case KEY_RIGHTCTRL:
        return 0xe4;
    case KEY_RIGHTSHIFT:
        return 0xe5;
    case KEY_RIGHTALT:
        return 0xe6;
    case KEY_RIGHTMETA:
        return 0xe7;
    default:
        return 0;
    }
}
} // namespace keypass
