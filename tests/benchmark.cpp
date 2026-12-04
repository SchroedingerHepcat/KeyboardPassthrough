#include <keypass/router.hpp>

#include <algorithm>
#include <chrono>
#include <iostream>
#include <linux/input-event-codes.h>

int main()
{
    using namespace keypass;
    using Clock = std::chrono::steady_clock;
    std::array<long long, 20000> samples{};
    Router router;
    Keys device;
    std::size_t total = 0;
    for (std::size_t i = 0; i < samples.size(); ++i)
    {
        const auto start = Clock::now();
        router.event(device, KEY_A, i % 2 == 0, {});
        const auto report = router.report();
        wire::Frame frame{wire::Type::State, 0, 8};
        std::ranges::copy(report, frame.payload.begin());
        const auto encoded = wire::encode(frame);
        total += encoded.bytes[8];
        samples[i] = std::chrono::duration_cast<std::chrono::nanoseconds>(
                         Clock::now() - start)
                         .count();
    }
    std::ranges::sort(samples);
    std::cout << "Core route + snapshot + CRC, " << samples.size()
              << " samples, median " << samples[samples.size() / 2]
              << " ns, p99 " << samples[samples.size() * 99 / 100]
              << " ns, checksum accumulator " << total << '\n';
}
