#include "input_order.hpp"
#include "platform.hpp"
#include "serial.hpp"

#include <keypass/client.hpp>
#include <keypass/endpoint.hpp>

#include <csignal>
#include <fcntl.h>
#include <filesystem>
#include <fstream>
#include <gtest/gtest.h>
#include <nlohmann/json.hpp>
#include <poll.h>
#include <pty.h>
#include <stdexcept>
#include <sys/socket.h>
#include <sys/un.h>
#include <sys/wait.h>
#include <thread>
#include <unistd.h>

namespace
{
using namespace keypass;
using namespace keypass::host;
using namespace std::chrono_literals;

Device adapter(std::string node, std::string id, std::string path)
{
    Device device;
    device.node = std::move(node);
    device.sysPath = "/sys" + device.node;
    device.vendor = "test-vid";
    device.product = "test-pid";
    device.serial = std::move(id);
    device.physicalPath = std::move(path);
    return device;
}

TEST(InputOrder, LaterTriggerWaitsForEarlierModifierAcrossReadBudget)
{
    struct Stream
    {
        std::optional<input_event> next;
        std::vector<input_event> input;
        std::size_t offset{};
    };
    const auto event = [](long microseconds, unsigned type, unsigned code)
    {
        input_event value{};
        value.input_event_usec = microseconds;
        value.type = type;
        value.code = code;
        return value;
    };
    // The trigger is already visible, but the other stream needs more than
    // one reactor budget to reach its modifier.
    std::array<Stream, 2> streams{
        Stream{{}, {event(90, EV_KEY, KEY_F12)}},
        Stream{{},
               std::vector<input_event>(64, event(10, EV_SYN, SYN_REPORT))}};
    streams[1].input.push_back(event(80, EV_KEY, KEY_LEFTCTRL));

    unsigned budget = 64;
    const auto fill = [&](Stream &stream)
    {
        while (stream.offset != stream.input.size() && budget != 0)
        {
            --budget;
            const auto current = stream.input[stream.offset++];
            if (current.type == EV_KEY)
            {
                stream.next = current;
                return true;
            }
        }
        return stream.offset == stream.input.size();
    };

    EXPECT_EQ(nextInput(streams, fill), nullptr);
    ASSERT_TRUE(streams[0].next);
    budget = 64;
    auto *selected = nextInput(streams, fill);
    ASSERT_EQ(selected, &streams[1]);
    EXPECT_EQ(selected->next->code, KEY_LEFTCTRL);
    selected->next.reset();
    selected = nextInput(streams, fill);
    ASSERT_EQ(selected, &streams[0]);
    EXPECT_EQ(selected->next->code, KEY_F12);
}

TEST(Discovery, TracksHardwareSerialAcrossPortAndNodeChanges)
{
    Selector selector;
    selector.serial = "intended";
    selector.vendor = "test-vid";
    selector.product = "test-pid";
    EXPECT_FALSE(resolve(selector, {}).device);
    std::vector devices{adapter("/dev/ttyUSB0", "other", "port2"),
                        adapter("/dev/ttyUSB1", "intended", "port1")};
    EXPECT_EQ(resolve(selector, devices).device, &devices[1]);
    devices[1] = adapter("/dev/ttyUSB7", "intended", "port3");
    EXPECT_EQ(resolve(selector, devices).device->node, "/dev/ttyUSB7");
    devices.push_back(adapter("/dev/ttyUSB8", "intended", "port4"));
    EXPECT_TRUE(resolve(selector, devices).ambiguous);
    EXPECT_FALSE(resolve(selector, devices).device);
}

TEST(Discovery, RequiresSamePhysicalPortWhenSerialIsMissing)
{
    Selector selector;
    selector.physicalPath = "chosen-port";
    std::vector devices{adapter("/dev/ttyUSB0", "", "chosen-port")};
    EXPECT_TRUE(resolve(selector, devices).device);
    devices[0].node = "/dev/ttyUSB6";
    EXPECT_TRUE(resolve(selector, devices).device);
    devices[0].physicalPath = "different-port";
    EXPECT_FALSE(resolve(selector, devices).device);
    EXPECT_FALSE(resolve({}, devices).device);
}

class SimulatedPico
{
  public:
    SimulatedPico()
    {
        int master, slave;
        if (openpty(&master, &slave, nullptr, nullptr, nullptr) != 0)
        {
            throw systemError("open PTY");
        }
        master_.reset(master);
        Fd endpoint(slave);
        if (fcntl(master_.get(), F_SETFL, O_NONBLOCK) < 0)
        {
            throw systemError("set PTY nonblocking");
        }
        device = adapter(ttyname(endpoint.get()), "test", "test");
    }

    void receive(unsigned now)
    {
        std::array<std::uint8_t, 256> bytes{};
        const auto count = read(master_.get(), bytes.data(), bytes.size());
        for (ssize_t i = 0; i < count; ++i)
        {
            if (const auto frame = decoder_.push(bytes[i]))
            {
                if (auto reply = endpoint.receive(*frame, now, mounted))
                {
                    if (wrongVersion)
                    {
                        ++reply->revision;
                    }
                    const auto packet = wire::encode(*reply);
                    ASSERT_EQ(
                        write(master_.get(), packet.bytes.data(), packet.size),
                        static_cast<ssize_t>(packet.size));
                }
            }
        }
    }

    void disconnect() { master_.reset(); }
    Device device;
    wire::Endpoint endpoint;
    bool mounted = true;
    bool wrongVersion = false;

  private:
    Fd master_;
    wire::Decoder decoder_;
};

void service(Serial &serial, Clock::time_point now)
{
    pollfd watched{serial.fd(), serial.events(), 0};
    ASSERT_GE(poll(&watched, 1, 0), 0);
    serial.service(watched.revents, now);
}

bool eventually(const auto &attempt)
{
    const auto deadline = Clock::now() + 250ms;
    do
    {
        if (attempt())
        {
            return true;
        }
        std::this_thread::sleep_for(1ms);
    } while (Clock::now() < deadline);
    return false;
}

bool receiveReport(SimulatedPico &pico, unsigned now)
{
    return eventually(
        [&]
        {
            pico.receive(now);
            return pico.endpoint.nextReport().has_value();
        });
}

void handshake(Serial &serial, SimulatedPico &pico, Clock::time_point start)
{
    serial.refresh({&pico.device, false}, 115200, start);
    service(serial, start);
    EXPECT_TRUE(eventually(
        [&]
        {
            pico.receive(0);
            service(serial, start + 1ms);
            return serial.ready() || serial.fd() < 0;
        }));
}

TEST(Serial, IgnoresUnrelatedAliasesButRevalidatesTheEnrolledLink)
{
    char directory[] = "/tmp/keypass-alias-XXXXXX";
    ASSERT_NE(mkdtemp(directory), nullptr);
    const auto path = std::filesystem::path(directory);
    struct Cleanup
    {
        std::filesystem::path path;
        ~Cleanup()
        {
            std::error_code error;
            std::filesystem::remove_all(path, error);
        }
    } cleanup{path};

    SimulatedPico pico;
    SimulatedPico other;
    const auto enrolled = (path / "by-path").string();
    const auto unrelated = (path / "by-id").string();
    std::filesystem::create_symlink(pico.device.node, enrolled);
    std::filesystem::create_symlink(other.device.node, unrelated);
    pico.device.links = {enrolled, unrelated};
    Selector selector;
    selector.link = enrolled;
    const std::vector devices{pico.device};
    const auto selection = resolve(selector, devices);
    ASSERT_EQ(selection.device, &devices.front());

    Serial serial;
    const auto start = Clock::now();
    serial.refresh(selection, 115200, start);
    service(serial, start);
    pico.receive(0);
    service(serial, start + 1ms);
    ASSERT_TRUE(serial.ready()) << serial.status();
    serial.close("test reopens adapter", start + 1ms);

    std::filesystem::remove(enrolled);
    std::filesystem::create_symlink(other.device.node, enrolled);
    serial.refresh(selection, 115200, start + 300ms);
    EXPECT_EQ(serial.fd(), -1);
    EXPECT_EQ(serial.status()["error"], "serial identity changed during open");

    std::filesystem::remove(enrolled);
    serial.refresh(selection, 115200, start + 600ms);
    EXPECT_EQ(serial.fd(), -1);
    EXPECT_EQ(serial.status()["error"], "serial identity changed during open");

    selector.link.clear();
    selector.physicalPath = pico.device.physicalPath;
    const auto topology = resolve(selector, devices);
    ASSERT_EQ(topology.device, &devices.front());
    serial.refresh(topology, 115200, start + 1100ms);
    service(serial, start + 1100ms);
    pico.receive(10);
    service(serial, start + 1101ms);
    EXPECT_TRUE(serial.ready()) << serial.status();
}

TEST(Serial, NegotiatesSendsOrderedStatesAndRecoversOnNewEndpoint)
{
    Serial serial;
    auto start = Clock::now();
    serial.refresh({}, 115200, start);
    EXPECT_FALSE(serial.ready());
    SimulatedPico first;
    handshake(serial, first, start);
    ASSERT_TRUE(serial.ready()) << serial.status();
    EXPECT_EQ(serial.version(), KEYPASS_TEST_VERSION);
    first.endpoint.reportSubmitted();
    const wire::Report press{2, 0, 4};
    ASSERT_TRUE(serial.submit(press));
    ASSERT_TRUE(serial.release());
    service(serial, start + 5ms);
    ASSERT_TRUE(receiveReport(first, 5));
    EXPECT_EQ(first.endpoint.nextReport(), press);
    first.endpoint.reportSubmitted();
    ASSERT_TRUE(receiveReport(first, 5));
    EXPECT_EQ(first.endpoint.nextReport(), wire::Report{});
    first.disconnect();
    service(serial, start + 6ms);
    EXPECT_FALSE(serial.ready());
    EXPECT_FALSE(serial.submit(press));

    SimulatedPico second;
    handshake(serial, second, start + 2100ms);
    EXPECT_TRUE(serial.ready()) << serial.status();
    serial.refresh({nullptr, true}, 115200, start + 2102ms);
    EXPECT_FALSE(serial.ready());
    EXPECT_NE(serial.status().dump().find("ambiguous"), std::string::npos);
}

TEST(Serial, RefusesUnreadyWrongVersionAndSilentEndpoints)
{
    const auto start = Clock::now();
    {
        Serial serial;
        SimulatedPico pico;
        pico.mounted = false;
        handshake(serial, pico, start);
        EXPECT_FALSE(serial.ready());
        EXPECT_NE(serial.status().dump().find("USB HID is unavailable"),
                  std::string::npos);
    }
    {
        Serial serial;
        SimulatedPico pico;
        pico.wrongVersion = true;
        handshake(serial, pico, start);
        EXPECT_FALSE(serial.ready());
        EXPECT_NE(serial.status().dump().find("incompatible"),
                  std::string::npos);
    }
    {
        Serial serial;
        SimulatedPico pico;
        serial.refresh({&pico.device, false}, 115200, start);
        service(serial, start);
        service(serial, start + 451ms);
        EXPECT_FALSE(serial.ready());
        EXPECT_NE(serial.status().dump().find("timed out"), std::string::npos);
    }
}

TEST(Serial, MissingHeartbeatClearsReadiness)
{
    Serial serial;
    SimulatedPico pico;
    const auto start = Clock::now();
    handshake(serial, pico, start);
    ASSERT_TRUE(serial.ready()) << serial.status();
    service(serial, start + 102ms);
    pico.receive(102);
    service(serial, start + 103ms);
    EXPECT_TRUE(serial.ready());
    service(serial, start + 205ms);
    service(serial, start + 556ms);
    EXPECT_FALSE(serial.ready());
}

TEST(Serial, ReopensAnAdapterWhenTheSamePicoLaterBecomesReady)
{
    Serial serial;
    SimulatedPico pico;
    pico.mounted = false;
    const auto start = Clock::now();
    handshake(serial, pico, start);
    ASSERT_FALSE(serial.ready());
    pico.mounted = true;
    handshake(serial, pico, start + 500ms);
    EXPECT_TRUE(serial.ready()) << serial.status();
}

TEST(Serial, ConfirmsReleaseBeforeClosingForReload)
{
    Serial serial;
    SimulatedPico pico;
    const auto start = Clock::now();
    handshake(serial, pico, start);
    ASSERT_TRUE(serial.ready()) << serial.status();
    pico.endpoint.reportSubmitted();

    const wire::Report held{2, 0, 4};
    ASSERT_TRUE(serial.submit(held));
    service(serial, start + 5ms);
    ASSERT_TRUE(receiveReport(pico, 5));
    ASSERT_EQ(pico.endpoint.nextReport(), held);
    pico.endpoint.reportSubmitted();

    // Leave a heartbeat in flight before requesting a release.
    service(serial, start + 102ms);
    serial.finishRemote(start + 103ms);
    ASSERT_TRUE(serial.releaseDeadline());
    service(serial, start + 104ms);
    ASSERT_TRUE(receiveReport(pico, 6));
    ASSERT_EQ(pico.endpoint.nextReport(), wire::Report{});
    // Consume the old heartbeat reply before allowing the simulator to
    // respond to the new Ping. It cannot stand in for the release fence.
    EXPECT_TRUE(serial.releaseDeadline());
    ASSERT_TRUE(eventually(
        [&]
        {
            service(serial, start + 105ms);
            const auto stillPending = serial.releaseDeadline().has_value();
            pico.receive(7);
            return !stillPending;
        }));
    EXPECT_TRUE(serial.ready()) << serial.status();
    serial.close("configuration reloaded", start + 107ms);
    EXPECT_EQ(pico.endpoint.nextReport(), wire::Report{});
}

TEST(Serial, BoundedReleaseFallsBackToPicoTimeoutOnSilence)
{
    Serial serial;
    SimulatedPico pico;
    handshake(serial, pico, Clock::now());
    ASSERT_TRUE(serial.ready()) << serial.status();
    pico.endpoint.reportSubmitted();

    const wire::Report held{2, 0, 4};
    ASSERT_TRUE(serial.submit(held));
    service(serial, Clock::now());
    ASSERT_TRUE(receiveReport(pico, 5));
    ASSERT_EQ(pico.endpoint.nextReport(), held);
    pico.endpoint.reportSubmitted();

    const auto start = Clock::now();
    serial.finishRemote(start);
    ASSERT_EQ(serial.releaseDeadline(), start + 150ms);
    service(serial, start + 149ms);
    EXPECT_TRUE(serial.ready());
    service(serial, start + 150ms);
    EXPECT_FALSE(serial.ready());
    EXPECT_EQ(serial.fd(), -1);
    pico.endpoint.tick(5 + wire::timeoutMs, true);
    EXPECT_EQ(pico.endpoint.nextReport(), wire::Report{});
}

class DaemonFixture : public testing::Test
{
  protected:
    void SetUp() override
    {
        char path[] = "/tmp/keypass-test-XXXXXX";
        ASSERT_NE(mkdtemp(path), nullptr);
        directory = path;
        config = directory + "/keypass.toml";
        socket = directory + "/control.sock";
        std::ofstream(config) << "[serial]\nbaud = 115200\n";
        child = fork();
        ASSERT_NE(child, -1);
        if (child == 0)
        {
            execl(KEYPASS_DAEMON, KEYPASS_DAEMON, config.c_str(),
                  socket.c_str(), nullptr);
            _exit(127);
        }
        const auto deadline = Clock::now() + 2s;
        while (Clock::now() < deadline)
        {
            try
            {
                Client(socket).getStatus();
                return;
            }
            catch (const std::exception &)
            {
                std::this_thread::sleep_for(10ms);
            }
        }
        FAIL() << "daemon control socket did not answer";
    }
    void TearDown() override
    {
        if (child > 0)
        {
            kill(child, SIGTERM);
            waitpid(child, nullptr, 0);
        }
        if (!directory.empty())
        {
            std::filesystem::remove_all(directory);
        }
    }

    std::string directory, config, socket;
    pid_t child = -1;
};

TEST_F(DaemonFixture, DefaultsLocalWithoutHardwareAndRejectsRemote)
{
    const Client client(socket);
    EXPECT_EQ(client.getStatus().mode, Mode::Local);
    EXPECT_NE(client.serialStatus().find("\"ready\":false"), std::string::npos);
    EXPECT_THROW(client.setMode(Mode::Remote), ControlError);
    client.setMode(Mode::Local);
    EXPECT_EQ(client.getStatus().mode, Mode::Local);
    EXPECT_TRUE(client.serialDevices().starts_with('['));
    EXPECT_EQ(client.request("config validate"), "configuration valid");
    EXPECT_THROW(client.request("bogus"), ControlError);
}

TEST_F(DaemonFixture, StatusAcceptsJsonWhitespaceAndReorderedFields)
{
    const auto path = directory + "/fake.sock";
    Fd listener(::socket(AF_UNIX, SOCK_SEQPACKET | SOCK_CLOEXEC, 0));
    ASSERT_TRUE(listener);
    sockaddr_un address{};
    address.sun_family = AF_UNIX;
    ASSERT_LT(path.size(), sizeof(address.sun_path));
    std::copy(path.begin(), path.end(), address.sun_path);
    ASSERT_EQ(bind(listener.get(), reinterpret_cast<sockaddr *>(&address),
                   sizeof(address)),
              0);
    ASSERT_EQ(listen(listener.get(), 1), 0);

    std::jthread server(
        [&]
        {
            for (const std::string_view reply :
                 {"OK  {\n \"unrelated\": {\"mode\":\"LOCAL\"},\n \"mode\" : "
                  "\"REMOTE\" } ",
                  "OK {\"mode\":42}", "OK {\"mode\":\"REMOTE\"} malformed"})
            {
                pollfd pending{listener.get(), POLLIN, 0};
                ASSERT_EQ(poll(&pending, 1, 1000), 1);
                Fd peer(accept(listener.get(), nullptr, nullptr));
                ASSERT_TRUE(peer);
                std::array<char, 32> request{};
                ASSERT_EQ(recv(peer.get(), request.data(), request.size(), 0),
                          10);
                ASSERT_EQ(
                    send(peer.get(), reply.data(), reply.size(), MSG_NOSIGNAL),
                    static_cast<ssize_t>(reply.size()));
            }
        });
    const Client client(path);
    EXPECT_EQ(client.getStatus().mode, Mode::Remote);
    EXPECT_THROW(client.getStatus(), ControlError);
    EXPECT_THROW(client.getStatus(), ControlError);
}

TEST(JsonOutput, DeviceLabelsRoundTrip)
{
    auto input = adapter("/dev/example", "quote\" slash\\ line\n", "path");
    input.links.push_back("/dev/alias\\name");
    const auto output = Json::parse(deviceList({input}).dump());
    ASSERT_TRUE(output.is_array());
    ASSERT_EQ(output.size(), 1);
    EXPECT_EQ(output[0]["serial"], input.serial);
    EXPECT_EQ(output[0]["links"], input.links);
}

TEST_F(DaemonFixture, KeepsLastGoodConfigurationWhenReloadFails)
{
    const Client client(socket);
    std::ofstream(config) << "[serial]\nlink = '/dev/ttyUSB0'\n";
    EXPECT_THROW(client.reload(), ControlError);
    EXPECT_NE(client.config().find("115200"), std::string::npos);
    EXPECT_THROW(
        client.setShortcut("remote", "KEY_LEFTCTRL+KEY_LEFTALT+KEY_F12"),
        ControlError);
    EXPECT_NO_THROW(
        client.setShortcut("remote", "KEY_LEFTCTRL+KEY_LEFTALT+KEY_F10"));
    std::ofstream(config) << "[serial]\nbaud = 230400\n";
    EXPECT_NO_THROW(client.reload());
    EXPECT_NE(client.config().find("230400"), std::string::npos);
}
} // namespace
