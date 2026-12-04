#pragma once

#include <keypass/router.hpp>

#include <nlohmann/json_fwd.hpp>
#include <stdexcept>
#include <string>
#include <string_view>
#include <vector>

namespace keypass::host
{
class Fd
{
  public:
    explicit Fd(int fd = -1) : fd_(fd) {}
    ~Fd();
    Fd(const Fd &) = delete;
    Fd &operator=(const Fd &) = delete;
    Fd(Fd &&other) noexcept;
    Fd &operator=(Fd &&other) noexcept;
    int get() const { return fd_; }
    explicit operator bool() const { return fd_ >= 0; }
    void reset(int fd = -1);

  private:
    int fd_;
};

std::runtime_error systemError(std::string_view operation);

struct Device
{
    std::string node, sysPath, vendor, product, serial, serialFull;
    std::string interface, physicalPath, port;
    std::vector<std::string> links;
    std::uint64_t number{};
    std::string eventCapabilities, keyCapabilities;
};

struct Selector
{
    std::string link, vendor, product, serial, serialFull;
    std::string interface, physicalPath, port;

    bool empty() const;
    bool matches(const Device &device) const;
};

struct Resolution
{
    const Device *device{};
    bool ambiguous{};
    std::string_view enrolledLink{};
};

Resolution resolve(const Selector &selector,
                   const std::vector<Device> &devices);

struct Config
{
    std::vector<Selector> keyboards;
    Selector serial;
    unsigned baud = 115200;
    std::vector<Shortcut> shortcuts;
    std::string source;
};

Config loadConfig(const std::string &path, bool missingAllowed = false);
Shortcut parseShortcut(std::string_view text, Action action);
bool validBaud(unsigned baud);
using Json = nlohmann::ordered_json;
Json deviceList(const std::vector<Device> &devices);
std::vector<Device> enumerate(void *context, std::string_view subsystem);
} // namespace keypass::host
