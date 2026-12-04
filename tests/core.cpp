#include <keypass/endpoint.hpp>
#include <keypass/router.hpp>

#include <gmock/gmock.h>
#include <linux/input-event-codes.h>

using namespace keypass;
using namespace keypass::wire;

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
