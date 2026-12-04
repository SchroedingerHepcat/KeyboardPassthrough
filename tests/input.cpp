#include "platform.hpp"

#include <keypass/client.hpp>

#include <chrono>
#include <csignal>
#include <cstdlib>
#include <fcntl.h>
#include <filesystem>
#include <fstream>
#include <gtest/gtest.h>
#include <libevdev/libevdev-uinput.h>
#include <libevdev/libevdev.h>
#include <memory>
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
        for (auto key : {KEY_A, KEY_B, KEY_LEFTCTRL, KEY_LEFTALT, KEY_F11})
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

TEST(InputIntegration, GrabsOnlySelectedInterfacesMergesAndReleases)
{
    const auto require = [](const char *name)
    {
        const auto *value = std::getenv(name);
        if (!value)
        {
            throw std::runtime_error(std::string("missing ") + name);
        }
        return std::string(value);
    };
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
} // namespace
