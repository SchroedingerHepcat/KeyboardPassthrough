#include <keypass/endpoint.hpp>
#include <keypass/router.hpp>

#include <gmock/gmock.h>
#include <linux/input-event-codes.h>

using namespace keypass;
using namespace keypass::wire;

TEST(Protocol, MatchesIndependentlyCalculatedVersionOneBytes)
{
    // CRC-16/CCITT-FALSE over header from revision through payload.
    // These vectors fix byte order and field offsets independently of encode().
    constexpr std::array<std::uint8_t, 16> state{
        0x4b, 0xa7, 0x01, 0x05, 0x2a, 0x08, 0x01, 0x00,
        0x04, 0x00, 0x00, 0x00, 0x00, 0x00, 0xc3, 0xcb};
    constexpr std::array<std::uint8_t, 8> release{0x4b, 0xa7, 0x01, 0x06,
                                                  0xff, 0x00, 0x2b, 0x43};

    const auto packed = encode({Type::State, 42, 8, {1, 0, 4}});
    EXPECT_THAT(std::span(packed.bytes).first(packed.size),
                testing::ElementsAreArray(state));
    const auto empty = encode({Type::Release, 255, 0});
    EXPECT_THAT(std::span(empty.bytes).first(empty.size),
                testing::ElementsAreArray(release));

    Decoder decoder;
    for (auto byte : std::span(state).first(state.size() - 1))
    {
        EXPECT_FALSE(decoder.push(byte));
    }
    const auto decoded = decoder.push(state.back());
    ASSERT_TRUE(decoded);
    EXPECT_EQ(decoded->revision, 1);
    EXPECT_EQ(decoded->sequence, 42);
    EXPECT_EQ(decoded->type, Type::State);
    EXPECT_THAT(std::span(decoded->payload).first(decoded->size),
                testing::ElementsAre(1, 0, 4, 0, 0, 0, 0, 0));
    for (auto byte : std::span(release).first(release.size() - 1))
    {
        EXPECT_FALSE(decoder.push(byte));
    }
    const auto decodedRelease = decoder.push(release.back());
    ASSERT_TRUE(decodedRelease);
    EXPECT_EQ(decodedRelease->type, Type::Release);
    EXPECT_EQ(decodedRelease->sequence, 255);
    EXPECT_EQ(decodedRelease->size, 0);
    EXPECT_EQ(decoder.errors(), 0u);
}

TEST(Protocol, RecoversAfterCorruption)
{
    const auto packet = encode({Type::State, 42, 8, {1, 0, 4}});
    auto corrupted = packet;
    corrupted.bytes[8] ^= 0x80;
    Decoder decoder;
    for (std::size_t i = 0; i < corrupted.size; ++i)
    {
        EXPECT_FALSE(decoder.push(corrupted.bytes[i]));
    }
    EXPECT_GE(decoder.errors(), 1u);
    std::optional<Frame> result;
    for (std::size_t i = 0; i < packet.size; ++i)
    {
        result = decoder.push(packet.bytes[i]);
    }
    ASSERT_TRUE(result);
    EXPECT_EQ(result->sequence, 42);
    EXPECT_EQ(result->payload[2], 4);
}

TEST(Endpoint, RetainsPressAndReleaseAndClearsOnTimeout)
{
    Endpoint endpoint;
    const auto hello = endpoint.receive(
        {Type::Hello, 255, 4, {'K', 'P', 'A', 'S'}}, 100, true);
    ASSERT_TRUE(hello);
    EXPECT_EQ(hello->type, Type::Identity);
    endpoint.reportSubmitted();
    EXPECT_FALSE(endpoint.receive({Type::State, 0, 8, {2, 0, 4}}, 101, true));
    EXPECT_FALSE(endpoint.receive({Type::Release, 1, 0}, 102, true));
    const Report press{2, 0, 4};
    EXPECT_EQ(endpoint.nextReport(), press);
    endpoint.reportSubmitted();
    EXPECT_EQ(endpoint.nextReport(), Report{});
    endpoint.reportSubmitted();
    EXPECT_FALSE(endpoint.nextReport());
    endpoint.tick(702, true);
    EXPECT_EQ(endpoint.nextReport(), Report{});
    EXPECT_EQ(endpoint.receive({Type::Ping, 2, 0}, 703, true)->type,
              Type::Error);
}

TEST(Endpoint, RejectsWrongVersionSequenceAndOverflow)
{
    Endpoint endpoint;
    const Frame hello{Type::Hello, 0, 4, {'K', 'P', 'A', 'S'}};
    EXPECT_EQ(endpoint.receive({Type::Ping, 0, 0, {}, 2}, 0, true)->payload[0],
              1);
    endpoint.receive(hello, 0, true);
    EXPECT_EQ(endpoint.receive({Type::Release, 2, 0}, 1, true)->payload[0], 2);
    endpoint.receive(hello, 0, true);
    for (std::uint8_t i = 1; i <= 31; ++i)
    {
        EXPECT_FALSE(endpoint.receive({Type::Release, i, 0}, 1, true));
    }
    EXPECT_EQ(endpoint.receive({Type::Release, 32, 0}, 1, true)->payload[0], 3);
    EXPECT_EQ(endpoint.nextReport(), Report{});
}

TEST(Router, KeepsDuplicateHeldUntilLastRelease)
{
    Router router;
    Keys first;
    Keys second;
    EXPECT_TRUE(router.event(first, KEY_KP1, 1, {}).forward);
    EXPECT_FALSE(router.event(second, KEY_KP1, 1, {}).forward);
    EXPECT_EQ(router.report()[2], 0x59);
    EXPECT_FALSE(router.remove(first, KEY_KP1));
    EXPECT_TRUE(router.event(second, KEY_KP1, 2, {}).forward);
    EXPECT_TRUE(router.remove(second, KEY_KP1));
    EXPECT_EQ(router.report(), Report{});
}

TEST(Router, MatchesAcrossDevicesAndQuarantinesHeldKeys)
{
    Router router;
    Keys first;
    Keys second;
    Keys modifiers;
    modifiers.set(KEY_LEFTCTRL);
    const std::vector<Shortcut> shortcuts{{KEY_F12, modifiers, Action::Local}};
    EXPECT_TRUE(router.event(first, KEY_LEFTCTRL, 1, shortcuts).forward);
    EXPECT_EQ(router.report()[0], 1);
    const auto trigger = router.event(second, KEY_F12, 1, shortcuts);
    EXPECT_EQ(trigger.action, Action::Local);
    EXPECT_FALSE(trigger.forward);
    router.quarantineHeld();
    EXPECT_FALSE(router.remove(second, KEY_F12));
    EXPECT_FALSE(router.remove(first, KEY_LEFTCTRL));
    EXPECT_TRUE(router.event(first, KEY_A, 1, shortcuts).forward);
    EXPECT_EQ(router.report()[2], 4);
}

TEST(Router, ReportsStandardBootRollover)
{
    Router router;
    Keys keys;
    for (const auto key : {KEY_A, KEY_B, KEY_C, KEY_D, KEY_E, KEY_F, KEY_G})
    {
        EXPECT_TRUE(router.event(keys, key, 1, {}).forward);
    }
    EXPECT_THAT(router.report(), testing::ElementsAre(0, 0, 1, 1, 1, 1, 1, 1));
    EXPECT_TRUE(router.remove(keys, KEY_G));
    const auto report = router.report();
    EXPECT_THAT(std::span(report).subspan(2),
                testing::UnorderedElementsAre(4, 5, 6, 7, 8, 9));
}

TEST(Protocol, RefusesOversizedPayloadsAndFindsNextFrame)
{
    EXPECT_EQ(encode({Type::State, 0, maxPayload + 1}).size, 0u);
    Decoder decoder;
    for (const auto byte : {0x4b, 0xa7, 1, 5, 0, 17})
    {
        EXPECT_FALSE(decoder.push(static_cast<std::uint8_t>(byte)));
    }
    EXPECT_GE(decoder.errors(), 1u);
    const auto packet = encode({Type::Ping, 15, 0});
    std::optional<Frame> frame;
    for (auto byte : std::span(packet.bytes).first(packet.size))
    {
        frame = decoder.push(byte);
    }
    ASSERT_TRUE(frame);
    EXPECT_EQ(frame->type, Type::Ping);
    EXPECT_EQ(frame->sequence, 15);
}

TEST(Endpoint, RejectsInvalidReportsAndCommandsAndReleasesOnUnmount)
{
    const Frame hello{Type::Hello, 0, 4, {'K', 'P', 'A', 'S'}};
    Endpoint endpoint;
    for (const Frame &invalid :
         {Frame{Type::State, 1, 8, {0, 1}},
          Frame{Type::State, 1, 8, {0, 0, 0xff}}, Frame{Type::Identity, 1, 0}})
    {
        ASSERT_TRUE(endpoint.receive(hello, 1, true));
        const auto error = endpoint.receive(invalid, 2, true);
        ASSERT_TRUE(error);
        EXPECT_EQ(error->type, Type::Error);
        EXPECT_EQ(error->payload[0], 4);
        EXPECT_EQ(endpoint.nextReport(), Report{});
    }
    ASSERT_TRUE(endpoint.receive(hello, 3, true));
    endpoint.reportSubmitted();
    const Report held{0, 0, 4};
    EXPECT_FALSE(endpoint.receive({Type::State, 1, 8, {0, 0, 4}}, 4, true));
    EXPECT_EQ(endpoint.nextReport(), held);
    endpoint.tick(5, false);
    EXPECT_EQ(endpoint.nextReport(), Report{});
}

TEST(Router, PassesUnmatchedChordsAndIgnoresUnpairedEvents)
{
    Router router;
    Keys device;
    Keys modifiers;
    modifiers.set(KEY_RIGHTALT);
    const std::vector<Shortcut> shortcuts{{KEY_F12, modifiers, Action::Local}};
    const auto trigger = router.event(device, KEY_F12, 1, shortcuts);
    EXPECT_TRUE(trigger.forward);
    EXPECT_FALSE(trigger.action);
    EXPECT_FALSE(router.event(device, KEY_F12, 1, shortcuts).forward);
    EXPECT_TRUE(router.event(device, KEY_F12, 0, shortcuts).forward);
    EXPECT_FALSE(router.event(device, KEY_F12, 0, shortcuts).forward);
    EXPECT_FALSE(router.event(device, KEY_F12, 2, shortcuts).forward);
    EXPECT_FALSE(router.event(device, keyCount, 1, shortcuts).forward);
    EXPECT_EQ(router.report(), Report{});
}

TEST(UsageTranslation, PreservesBootKeyboardUsageOrderAndModifiers)
{
    const auto checkRange = [](std::span<const int> linuxKeys, unsigned first)
    {
        for (std::size_t i = 0; i < linuxKeys.size(); ++i)
        {
            EXPECT_EQ(hidUsage(linuxKeys[i]), first + i) << linuxKeys[i];
        }
    };
    constexpr int digits[]{
        KEY_1,     KEY_2,     KEY_3,         KEY_4,          KEY_5,
        KEY_6,     KEY_7,     KEY_8,         KEY_9,          KEY_0,
        KEY_ENTER, KEY_ESC,   KEY_BACKSPACE, KEY_TAB,        KEY_SPACE,
        KEY_MINUS, KEY_EQUAL, KEY_LEFTBRACE, KEY_RIGHTBRACE, KEY_BACKSLASH};
    checkRange(digits, 0x1e);
    constexpr int punctuation[]{KEY_SEMICOLON, KEY_APOSTROPHE, KEY_GRAVE,
                                KEY_COMMA,     KEY_DOT,        KEY_SLASH,
                                KEY_CAPSLOCK};
    checkRange(punctuation, 0x33);
    constexpr int functions[]{KEY_F1, KEY_F2,  KEY_F3,  KEY_F4,
                              KEY_F5, KEY_F6,  KEY_F7,  KEY_F8,
                              KEY_F9, KEY_F10, KEY_F11, KEY_F12};
    checkRange(functions, 0x3a);
    constexpr int navigation[]{
        KEY_SYSRQ,  KEY_SCROLLLOCK, KEY_PAUSE, KEY_INSERT,   KEY_HOME,
        KEY_PAGEUP, KEY_DELETE,     KEY_END,   KEY_PAGEDOWN, KEY_RIGHT,
        KEY_LEFT,   KEY_DOWN,       KEY_UP};
    checkRange(navigation, 0x46);
    constexpr int keypad[]{
        KEY_NUMLOCK, KEY_KPSLASH, KEY_KPASTERISK, KEY_KPMINUS, KEY_KPPLUS,
        KEY_KPENTER, KEY_KP1,     KEY_KP2,        KEY_KP3,     KEY_KP4,
        KEY_KP5,     KEY_KP6,     KEY_KP7,        KEY_KP8,     KEY_KP9,
        KEY_KP0,     KEY_KPDOT};
    checkRange(keypad, 0x53);
    constexpr int highFunctions[]{KEY_F13, KEY_F14, KEY_F15, KEY_F16,
                                  KEY_F17, KEY_F18, KEY_F19, KEY_F20,
                                  KEY_F21, KEY_F22, KEY_F23, KEY_F24};
    checkRange(highFunctions, 0x68);
    constexpr int modifiers[]{KEY_LEFTCTRL, KEY_LEFTSHIFT, KEY_LEFTALT,
                              KEY_LEFTMETA, KEY_RIGHTCTRL, KEY_RIGHTSHIFT,
                              KEY_RIGHTALT, KEY_RIGHTMETA};
    checkRange(modifiers, 0xe0);
    EXPECT_EQ(hidUsage(KEY_102ND), 0x64);
    EXPECT_EQ(hidUsage(KEY_COMPOSE), 0x65);
    EXPECT_EQ(hidUsage(KEY_KPEQUAL), 0x67);
    EXPECT_EQ(hidUsage(KEY_VOLUMEUP), 0);
}
