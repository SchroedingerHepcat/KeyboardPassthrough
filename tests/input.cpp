#include "platform.hpp"

#include <keypass/client.hpp>
#include <keypass/endpoint.hpp>

#include <atomic>
#include <chrono>
#include <csignal>
#include <cstdlib>
#include <fcntl.h>
#include <filesystem>
#include <fstream>
#include <future>
#include <gtest/gtest.h>
#include <libevdev/libevdev-uinput.h>
#include <libevdev/libevdev.h>
#include <memory>
#include <mutex>
#include <nlohmann/json.hpp>
#include <pty.h>
#include <sys/ioctl.h>
#include <sys/wait.h>
#include <thread>
#include <unistd.h>

namespace
{
using keypass::Client;
using keypass::host::Fd;
using namespace std::chrono_literals;

class Keyboard
{
  public:
    explicit Keyboard(const std::string &name)
    {
        std::unique_ptr<libevdev, decltype(&libevdev_free)> device(
            libevdev_new(), libevdev_free);
        if (!device)
        {
            throw std::runtime_error("allocate fixture keyboard");
        }
        libevdev_set_name(device.get(), name.c_str());
        libevdev_set_id_bustype(device.get(), BUS_VIRTUAL);
        for (auto key :
             {KEY_A, KEY_B, KEY_C, KEY_LEFTCTRL, KEY_LEFTALT, KEY_F11, KEY_F12})
        {
            libevdev_enable_event_code(device.get(), EV_KEY, key, nullptr);
        }
        libevdev_uinput *raw = nullptr;
        if (libevdev_uinput_create_from_device(
                device.get(), LIBEVDEV_UINPUT_OPEN_MANAGED, &raw) < 0)
        {
            throw std::runtime_error("create fixture keyboard");
        }
        device_.reset(raw);
    }

    void send(unsigned key, int value)
    {
        ASSERT_EQ(
            libevdev_uinput_write_event(device_.get(), EV_KEY, key, value), 0);
        ASSERT_EQ(
            libevdev_uinput_write_event(device_.get(), EV_SYN, SYN_REPORT, 0),
            0);
    }

  private:
    std::unique_ptr<libevdev_uinput, decltype(&libevdev_uinput_destroy)>
        device_{nullptr, libevdev_uinput_destroy};
};

bool until(const auto &predicate, std::chrono::milliseconds time = 2s)
{
    const auto end = std::chrono::steady_clock::now() + time;
    do
    {
        if (predicate())
        {
            return true;
        }
        std::this_thread::sleep_for(10ms);
    } while (std::chrono::steady_clock::now() < end);
    return false;
}

Fd virtualOutput()
{
    for (const auto &entry :
         std::filesystem::directory_iterator("/sys/class/input"))
    {
        const auto file = entry.path().filename().string();
        if (!file.starts_with("event"))
        {
            continue;
        }
        std::ifstream name(entry.path() / "device/name");
        std::string line;
        if (std::getline(name, line) && line == "KeyPass Virtual Keyboard")
        {
            return Fd(
                open(("/dev/input/" + file).c_str(), O_RDONLY | O_NONBLOCK));
        }
    }
    return Fd{};
}

bool grabPossible(const std::string &link)
{
    Fd fd(open(link.c_str(), O_RDONLY | O_NONBLOCK));
    if (!fd || ioctl(fd.get(), EVIOCGRAB, 1) < 0)
    {
        return false;
    }
    ioctl(fd.get(), EVIOCGRAB, 0);
    return true;
}

bool readKey(const Fd &fd, unsigned key, int value)
{
    input_event event{};
    while (read(fd.get(), &event, sizeof(event)) == sizeof(event))
    {
        if (event.type == EV_KEY && event.code == key && event.value == value)
        {
            return true;
        }
    }
    return false;
}

struct Process
{
    ~Process() { stop(SIGTERM); }
    void stop(int signal)
    {
        if (pid > 0)
        {
            kill(pid, signal);
            waitpid(pid, nullptr, 0);
            pid = -1;
        }
    }
    pid_t pid = -1;
};

std::string require(const char *name)
{
    const auto *value = std::getenv(name);
    if (!value)
    {
        throw std::runtime_error(std::string("missing ") + name);
    }
    return value;
}

class SimulatedPico
{
  public:
    explicit SimulatedPico(const std::filesystem::path &link)
    {
        char node[128]{};
        int master, slave;
        if (openpty(&master, &slave, node, nullptr, nullptr) != 0)
        {
            throw keypass::host::systemError("open Pico PTY");
        }
        master_.reset(master);
        Fd setup(slave);
        if (fcntl(master_.get(), F_SETFL, O_NONBLOCK) != 0)
        {
            throw keypass::host::systemError("set Pico PTY nonblocking");
        }
        std::filesystem::create_symlink(node, link);
        worker_ = std::jthread([this](std::stop_token stop) { run(stop); });
    }

    void pauseReplies() { pauseReplies_ = true; }
    void disconnect() { connected_ = false; }
    unsigned releases() const { return releases_; }
    void acceptUsb(bool ready) { acceptingUsb_ = ready; }
    unsigned states() const { return states_; }

    std::vector<keypass::wire::Report> reports()
    {
        std::lock_guard lock(mutex_);
        return reports_;
    }

  private:
    void run(std::stop_token stop)
    {
        using namespace keypass::wire;
        const auto start = std::chrono::steady_clock::now();
        Endpoint endpoint;
        Decoder decoder;
        while (!stop.stop_requested())
        {
            const auto now =
                std::chrono::duration_cast<std::chrono::milliseconds>(
                    std::chrono::steady_clock::now() - start)
                    .count();
            endpoint.tick(now, true);
            if (!connected_)
            {
                master_.reset();
            }
            if (master_)
            {
                std::array<std::uint8_t, 256> bytes{};
                const auto count =
                    read(master_.get(), bytes.data(), bytes.size());
                for (ssize_t i = 0; i < count; ++i)
                {
                    if (const auto frame = decoder.push(bytes[i]))
                    {
                        if (const auto reply =
                                endpoint.receive(*frame, now, true))
                        {
                            if (pauseReplies_)
                            {
                                continue;
                            }
                            const auto packet = encode(*reply);
                            ASSERT_EQ(write(master_.get(), packet.bytes.data(),
                                            packet.size),
                                      static_cast<ssize_t>(packet.size));
                        }
                        else if (frame->type == Type::Release)
                        {
                            ++releases_;
                        }
                        else if (frame->type == Type::State)
                        {
                            ++states_;
                        }
                    }
                }
            }
            while (acceptingUsb_)
            {
                const auto report = endpoint.nextReport();
                if (!report)
                {
                    break;
                }
                std::lock_guard lock(mutex_);
                reports_.push_back(*report);
                endpoint.reportSubmitted();
            }
            std::this_thread::sleep_for(1ms);
        }
    }

    Fd master_;
    std::atomic_bool pauseReplies_{};
    std::atomic_bool connected_{true};
    std::atomic_uint releases_{};
    std::atomic_bool acceptingUsb_{true};
    std::atomic_uint states_{};
    std::mutex mutex_;
    std::vector<keypass::wire::Report> reports_;
    std::jthread worker_;
};

TEST(InputIntegration, GrabsOnlySelectedInterfacesMergesAndReleases)
{
    const auto prefix = require("KEYPASS_TEST_PREFIX");
    const auto directory = require("KEYPASS_TEST_DIR");
    const auto executable = require("KEYPASS_TEST_DAEMON");
    const auto link = [&](const std::string &suffix)
    { return "/dev/input/by-path/" + prefix + '-' + suffix; };
    Keyboard first(prefix + "-first");
    auto second = std::make_unique<Keyboard>(prefix + "-second");
    Keyboard spare(prefix + "-spare");
    ASSERT_TRUE(until(
        [&]
        {
            return grabPossible(link("first")) &&
                   grabPossible(link("second")) && grabPossible(link("spare"));
        }));
    const std::string config = directory + "/keypass.toml";
    const std::string socket = directory + "/control.sock";
    std::ofstream(config) << "[[keyboards]]\nlink = '" << link("first")
                          << "'\n[[keyboards]]\nlink = '" << link("second")
                          << "'\n";
    Process daemon;
    daemon.pid = fork();
    ASSERT_GE(daemon.pid, 0);
    if (daemon.pid == 0)
    {
        execl(executable.c_str(), executable.c_str(), config.c_str(),
              socket.c_str(), nullptr);
        _exit(127);
    }
    Fd output;
    ASSERT_TRUE(until(
        [&]
        {
            output = virtualOutput();
            return bool(output);
        }));
    ASSERT_TRUE(until(
        [&]
        {
            return !grabPossible(link("first")) &&
                   !grabPossible(link("second"));
        }));
    EXPECT_TRUE(grabPossible(link("spare")));
    EXPECT_EQ(Client(socket).getStatus().mode, keypass::Mode::Local);
    first.send(KEY_A, 1);
    ASSERT_TRUE(until([&] { return readKey(output, KEY_A, 1); }));
    second->send(KEY_A, 1);
    second->send(KEY_B, 1);
    ASSERT_TRUE(until([&] { return readKey(output, KEY_B, 1); }));
    first.send(KEY_A, 0);
    EXPECT_FALSE(until([&] { return readKey(output, KEY_A, 0); }, 100ms));
    second.reset();
    ASSERT_TRUE(until([&] { return readKey(output, KEY_A, 0); }));
    spare.send(KEY_B, 1);
    EXPECT_FALSE(until([&] { return readKey(output, KEY_B, 1); }, 100ms));
    second = std::make_unique<Keyboard>(prefix + "-second");
    ASSERT_TRUE(until(
        [&]
        {
            try
            {
                return Client(socket).getStatus().json.find(
                           "\"keyboards\":2") != std::string::npos;
            }
            catch (const std::exception &)
            {
                return false;
            }
        }));
    daemon.stop(SIGKILL);
    ASSERT_TRUE(until(
        [&]
        {
            return grabPossible(link("first")) && grabPossible(link("second"));
        }));
}

TEST(InputIntegration, RoutesRemoteReportsAndRecoversFromDisconnect)
{
    using keypass::Mode;
    using keypass::wire::Report;
    const auto prefix = require("KEYPASS_TEST_PREFIX");
    const auto directory = require("KEYPASS_TEST_DIR");
    const auto executable = require("KEYPASS_TEST_DAEMON");
    const auto link = [&](const std::string &suffix)
    { return "/dev/input/by-path/" + prefix + '-' + suffix; };
    const auto uart = std::filesystem::path(directory) / "pico-uart";
    const auto config = directory + "/remote.toml";
    const auto socket = directory + "/remote.sock";
    Keyboard first(prefix + "-first");
    Keyboard second(prefix + "-second");
    Keyboard spare(prefix + "-spare");
    ASSERT_TRUE(until(
        [&]
        {
            return grabPossible(link("first")) &&
                   grabPossible(link("second")) && grabPossible(link("spare"));
        }));

    std::ofstream(config) << "[serial]\npath = 'keypass-pico-fixture'\n"
                          << "[[keyboards]]\nlink = '" << link("first")
                          << "'\n[[keyboards]]\nlink = '" << link("second")
                          << "'\n";
    Process daemon;
    daemon.pid = fork();
    ASSERT_GE(daemon.pid, 0);
    if (daemon.pid == 0)
    {
        execl(executable.c_str(), executable.c_str(), config.c_str(),
              socket.c_str(), nullptr);
        _exit(127);
    }

    Fd output;
    ASSERT_TRUE(until(
        [&]
        {
            output = virtualOutput();
            return bool(output);
        }));
    const Client client(socket);
    ASSERT_TRUE(until(
        [&]
        {
            return client.getStatus().json.find("\"keyboards\":2") !=
                   std::string::npos;
        }));
    EXPECT_EQ(client.getStatus().mode, Mode::Local);
    EXPECT_THROW(client.setMode(Mode::Remote), keypass::ControlError);

    SimulatedPico pico(uart);
    const auto ready = [&]
    {
        return client.serialStatus().find("\"ready\":true") !=
               std::string::npos;
    };
    const auto lastIs = [](SimulatedPico &simulator, const Report &expected)
    {
        const auto history = simulator.reports();
        return !history.empty() && history.back() == expected;
    };
    ASSERT_TRUE(until(ready, 4s));
    ASSERT_TRUE(until([&] { return lastIs(pico, {}); }));

    first.send(KEY_B, 1);
    ASSERT_TRUE(until([&] { return readKey(output, KEY_B, 1); }));
    first.send(KEY_B, 0);
    ASSERT_TRUE(until([&] { return readKey(output, KEY_B, 0); }));
    EXPECT_EQ(pico.reports(), std::vector<Report>{Report{}});

    client.setMode(Mode::Remote);
    ASSERT_EQ(client.getStatus().mode, Mode::Remote);
    const Report a{0, 0, 4};
    spare.send(KEY_C, 1);
    spare.send(KEY_C, 0);
    first.send(KEY_A, 1);
    ASSERT_TRUE(until([&] { return lastIs(pico, a); }));
    second.send(KEY_A, 1);
    first.send(KEY_A, 0);
    first.send(KEY_LEFTCTRL, 1);
    second.send(KEY_LEFTALT, 1);
    const Report chord{5, 0, 4};
    ASSERT_TRUE(until([&] { return lastIs(pico, chord); }));
    EXPECT_EQ(pico.reports(), (std::vector<Report>{Report{}, Report{}, a,
                                                   Report{1, 0, 4}, chord}));
    EXPECT_FALSE(readKey(output, KEY_A, 1));

    second.send(KEY_F12, 1);
    ASSERT_TRUE(until(
        [&]
        {
            return client.getStatus().mode == Mode::Local && lastIs(pico, {});
        }));
    second.send(KEY_F12, 0);
    second.send(KEY_LEFTALT, 0);
    first.send(KEY_LEFTCTRL, 0);
    EXPECT_EQ(pico.reports(),
              (std::vector<Report>{Report{}, Report{}, a, Report{1, 0, 4},
                                   chord, Report{}}));

    // A is still held on the second keyboard when REMOTE is entered again.
    const auto mark = pico.reports().size();
    client.setMode(Mode::Remote);
    second.send(KEY_A, 0);
    second.send(KEY_B, 1);
    const Report b{0, 0, 5};
    ASSERT_TRUE(until([&] { return lastIs(pico, b); }));
    const auto afterReentry = pico.reports();
    for (std::size_t i = mark; i < afterReentry.size(); ++i)
    {
        EXPECT_TRUE(afterReentry[i] == Report{} || afterReentry[i] == b);
    }

    pico.disconnect();
    std::filesystem::remove(uart);
    ASSERT_TRUE(until(
        [&]
        {
            return client.getStatus().mode == Mode::Local && lastIs(pico, {});
        }));
    EXPECT_FALSE(ready());
    EXPECT_THROW(client.setMode(Mode::Remote), keypass::ControlError);

    second.send(KEY_B, 0);
    first.send(KEY_A, 1);
    ASSERT_TRUE(until([&] { return readKey(output, KEY_A, 1); }));
    first.send(KEY_A, 0);
    ASSERT_TRUE(until([&] { return readKey(output, KEY_A, 0); }));

    SimulatedPico replacement(uart);
    ASSERT_TRUE(until(ready, 4s));
    EXPECT_EQ(client.getStatus().mode, Mode::Local);
    ASSERT_TRUE(until([&] { return lastIs(replacement, {}); }));
    EXPECT_EQ(replacement.reports(), std::vector<Report>{Report{}});
    client.setMode(Mode::Remote);
    ASSERT_TRUE(until([&] { return replacement.reports().size() == 2; }));
    replacement.acceptUsb(false);
    const auto beforeBackpressure = replacement.states();
    first.send(KEY_B, 1);
    first.send(KEY_B, 0);
    ASSERT_TRUE(
        until([&] { return replacement.states() == beforeBackpressure + 2; }));
    EXPECT_EQ(replacement.reports(), (std::vector<Report>{Report{}, Report{}}));
    replacement.acceptUsb(true);
    ASSERT_TRUE(until([&] { return replacement.reports().size() == 4; }));
    EXPECT_EQ(replacement.reports(),
              (std::vector<Report>{Report{}, Report{}, b, Report{}}));

    first.send(KEY_B, 1);
    ASSERT_TRUE(until([&] { return lastIs(replacement, b); }));
    const auto releasesBeforeReload = replacement.releases();
    client.reload();
    EXPECT_EQ(replacement.releases(), releasesBeforeReload + 1);
    EXPECT_EQ(client.getStatus().mode, Mode::Local);
    ASSERT_TRUE(until([&] { return lastIs(replacement, {}); }));
    first.send(KEY_B, 0);
    ASSERT_TRUE(until(
        [&]
        {
            return client.getStatus().json.find("\"keyboards\":2") !=
                   std::string::npos;
        }));
    first.send(KEY_A, 1);
    ASSERT_TRUE(until([&] { return readKey(output, KEY_A, 1); }));
    first.send(KEY_A, 0);
    ASSERT_TRUE(until([&] { return readKey(output, KEY_A, 0); }));
    ASSERT_TRUE(until(ready, 4s));
    client.setMode(Mode::Remote);
    replacement.pauseReplies();
    auto goLocal =
        std::async(std::launch::async, [&] { client.setMode(Mode::Local); });
    ASSERT_TRUE(until(
        [&]
        {
            return keypass::host::Json::parse(client.serialStatus())
                .at("release_pending")
                .get<bool>();
        },
        140ms));
    second.send(KEY_B, 1);
    ASSERT_TRUE(until([&] { return readKey(output, KEY_B, 1); }, 100ms));
    EXPECT_EQ(goLocal.wait_for(0ms), std::future_status::timeout)
        << "LOCAL input must be delivered before UART confirmation times out";
    second.send(KEY_B, 0);
    EXPECT_NO_THROW(goLocal.get());
}
} // namespace
