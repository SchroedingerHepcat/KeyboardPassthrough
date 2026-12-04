#include "platform.hpp"

#include <algorithm>
#include <cerrno>
#include <cstring>
#include <fstream>
#include <iomanip>
#include <libevdev/libevdev.h>
#include <libudev.h>
#include <memory>
#include <sstream>
#include <system_error>
#include <unistd.h>

#if __has_include(<toml++/toml.hpp>)
#include <toml++/toml.hpp>
#else
#include <toml++/toml.h>
#endif

namespace keypass::host
{
Fd::~Fd() { reset(); }
Fd::Fd(Fd &&other) noexcept : fd_(other.fd_) { other.fd_ = -1; }
Fd &Fd::operator=(Fd &&other) noexcept
{
    if (this != &other)
    {
        reset(other.fd_);
        other.fd_ = -1;
    }
    return *this;
}
void Fd::reset(int fd)
{
    if (fd_ >= 0)
    {
        close(fd_);
    }
    fd_ = fd;
}

std::runtime_error systemError(std::string_view operation)
{
    const int error = errno;
    return std::runtime_error(std::string(operation) + ": " +
                              std::generic_category().message(error));
}

bool Selector::empty() const
{
    return link.empty() && vendor.empty() && product.empty() &&
           serial.empty() && serialFull.empty() && interface.empty() &&
           physicalPath.empty() && port.empty();
}

bool Selector::matches(const Device &device) const
{
    const auto equal = [](const auto &value, const auto &actual)
    { return value.empty() || value == actual; };
    return !empty() &&
           (link.empty() ||
            std::ranges::find(device.links, link) != device.links.end()) &&
           equal(vendor, device.vendor) && equal(product, device.product) &&
           equal(serial, device.serial) &&
           equal(serialFull, device.serialFull) &&
           equal(interface, device.interface) &&
           equal(physicalPath, device.physicalPath) && equal(port, device.port);
}

// Multiple matches invalidate enrollment for this scan. Using the first
// match would let enumeration order choose a different physical device.
Resolution resolve(const Selector &selector, const std::vector<Device> &devices)
{
    Resolution result;
    for (const auto &device : devices)
    {
        if (selector.matches(device))
        {
            if (result.device)
            {
                return {nullptr, true};
            }
            result.device = &device;
        }
    }
    return result;
}

namespace
{
bool isModifier(unsigned key)
{
    const auto usage = hidUsage(key);
    return usage >= 0xe0 && usage <= 0xe7;
}

std::string readString(const toml::table &table, std::string_view name)
{
    const auto node = table[name];
    if (!node)
    {
        return {};
    }
    const auto value = node.value<std::string>();
    if (!value || value->empty() ||
        value->find_first_of("\r\n\0", 0, 3) != std::string::npos)
    {
        throw std::runtime_error(std::string(name) +
                                 " must be a nonempty string");
    }
    return *value;
}

void allowed(const toml::table &table,
             std::initializer_list<std::string_view> names)
{
    for (const auto &[key, value] : table)
    {
        if (std::ranges::find(names, key.str()) == names.end())
        {
            throw std::runtime_error("unknown configuration field: " +
                                     std::string(key.str()));
        }
    }
}

Selector parseSelector(const toml::table &table)
{
    allowed(table, {"link", "vendor", "product", "serial", "id_serial",
                    "interface", "path", "port", "baud"});
    return {readString(table, "link"),      readString(table, "vendor"),
            readString(table, "product"),   readString(table, "serial"),
            readString(table, "id_serial"), readString(table, "interface"),
            readString(table, "path"),      readString(table, "port")};
}

std::string stringOrEmpty(const char *value) { return value ? value : ""; }
} // namespace

Shortcut parseShortcut(std::string_view text, Action action)
{
    std::vector<unsigned> keys;
    while (!text.empty())
    {
        const auto separator = text.find('+');
        const std::string name(text.substr(0, separator));
        const int code = libevdev_event_code_from_name(EV_KEY, name.c_str());
        if (code <= 0 || code >= BTN_MISC ||
            std::ranges::find(keys, code) != keys.end())
        {
            throw std::runtime_error("invalid shortcut key: " + name);
        }
        keys.push_back(static_cast<unsigned>(code));
        if (separator == std::string_view::npos)
        {
            break;
        }
        text.remove_prefix(separator + 1);
        if (text.empty())
        {
            throw std::runtime_error("shortcut ends in '+'");
        }
    }
    if (keys.size() < 2 || isModifier(keys.back()))
    {
        throw std::runtime_error(
            "shortcut needs modifier keys and a final trigger");
    }
    Shortcut shortcut{keys.back(), {}, action};
    keys.pop_back();
    for (auto key : keys)
    {
        if (!isModifier(key))
        {
            throw std::runtime_error(
                "shortcut prefix must contain only modifiers");
        }
        shortcut.modifiers.set(key);
    }
    return shortcut;
}

Config loadConfig(const std::string &path, bool missingAllowed)
{
    Config result;
    std::ifstream file(path);
    if (!file && (!missingAllowed || errno != ENOENT))
    {
        throw systemError("open " + path);
    }
    if (file)
    {
        std::ostringstream source;
        source << file.rdbuf();
        result.source = source.str();
    }
    const auto table = toml::parse(result.source);
    allowed(table, {"keyboards", "serial", "shortcuts"});
    if (table.contains("keyboards"))
    {
        const auto *keyboards = table["keyboards"].as_array();
        if (!keyboards)
        {
            throw std::runtime_error("keyboards must be an array of tables");
        }
        for (const auto &node : *keyboards)
        {
            const auto *keyboard = node.as_table();
            if (!keyboard || keyboard->contains("baud"))
            {
                throw std::runtime_error("invalid keyboard selector");
            }
            auto selector = parseSelector(*keyboard);
            if ((!selector.link.empty() &&
                 !selector.link.starts_with("/dev/input/by-id/") &&
                 !selector.link.starts_with("/dev/input/by-path/")) ||
                (selector.link.empty() && selector.physicalPath.empty() &&
                 (selector.serial.empty() || selector.vendor.empty() ||
                  selector.product.empty() || selector.interface.empty())))
            {
                throw std::runtime_error(
                    "keyboard requires a stable interface identity");
            }
            result.keyboards.push_back(std::move(selector));
        }
    }
    if (table.contains("serial"))
    {
        const auto *serial = table["serial"].as_table();
        if (!serial)
        {
            throw std::runtime_error("serial must be a table");
        }
        result.serial = parseSelector(*serial);
        const auto baud = (*serial)["baud"].value<std::int64_t>();
        if (serial->contains("baud"))
        {
            if (!baud || *baud <= 0 || *baud > 1000000 ||
                !validBaud(static_cast<unsigned>(*baud)))
            {
                throw std::runtime_error("unsupported serial baud rate");
            }
            result.baud = static_cast<unsigned>(*baud);
        }
        const auto &selector = result.serial;
        if ((!selector.link.empty() &&
             !selector.link.starts_with("/dev/serial/by-id/") &&
             !selector.link.starts_with("/dev/serial/by-path/") &&
             !selector.link.starts_with("/dev/keypass-")) ||
            (!selector.empty() && selector.link.empty() &&
             selector.physicalPath.empty() &&
             (selector.vendor.empty() || selector.product.empty() ||
              selector.serial.empty())))
        {
            throw std::runtime_error(
                "serial requires by-id, by-path, an enrolled alias, or a "
                "unique hardware identity");
        }
    }
    if (table.contains("shortcuts") && !table["shortcuts"].is_table())
    {
        throw std::runtime_error("shortcuts must be a table");
    }
    const auto *shortcutTable = table["shortcuts"].as_table();
    if (shortcutTable)
    {
        allowed(*shortcutTable, {"local", "remote", "toggle"});
    }
    for (const auto &[name, value, action] :
         {std::tuple{"local", "KEY_LEFTCTRL+KEY_LEFTALT+KEY_F12",
                     Action::Local},
          std::tuple{"remote", "", Action::Remote},
          std::tuple{"toggle", "KEY_LEFTCTRL+KEY_LEFTALT+KEY_F11",
                     Action::Toggle}})
    {
        const auto setting =
            shortcutTable ? readString(*shortcutTable, name) : "";
        const auto text = setting.empty() ? std::string(value) : setting;
        if (!text.empty())
        {
            const auto shortcut = parseShortcut(text, action);
            for (const auto &existing : result.shortcuts)
            {
                if (existing.trigger == shortcut.trigger &&
                    existing.modifiers == shortcut.modifiers)
                {
                    throw std::runtime_error("conflicting shortcuts");
                }
            }
            result.shortcuts.push_back(shortcut);
        }
    }
    return result;
}

std::string quote(std::string_view value)
{
    std::ostringstream out;
    out << '"';
    for (unsigned char ch : value)
    {
        if (ch == '"' || ch == '\\')
        {
            out << '\\' << ch;
        }
        else if (ch < 0x20)
        {
            out << "\\u00" << std::hex << std::setfill('0') << std::setw(2)
                << static_cast<unsigned>(ch);
        }
        else
        {
            out << ch;
        }
    }
    out << '"';
    return out.str();
}

std::string deviceList(const std::vector<Device> &devices)
{
    std::string json = "[";
    for (const auto &device : devices)
    {
        if (json.size() > 1)
        {
            json += ',';
        }
        json += "{\"node\":" + quote(device.node) +
                ",\"vendor\":" + quote(device.vendor) +
                ",\"product\":" + quote(device.product) +
                ",\"serial\":" + quote(device.serial) +
                ",\"id_serial\":" + quote(device.serialFull) +
                ",\"interface\":" + quote(device.interface) +
                ",\"path\":" + quote(device.physicalPath) +
                ",\"port\":" + quote(device.port) +
                ",\"event_capabilities\":" + quote(device.eventCapabilities) +
                ",\"key_capabilities\":" + quote(device.keyCapabilities) +
                ",\"links\":[";
        bool first = true;
        for (const auto &link : device.links)
        {
            if (!first)
            {
                json += ',';
            }
            first = false;
            json += quote(link);
        }
        json += "]}";
    }
    return json + ']';
}

std::vector<Device> enumerate(void *context, std::string_view subsystem)
{
    std::unique_ptr<udev_enumerate, decltype(&udev_enumerate_unref)> scan(
        udev_enumerate_new(static_cast<udev *>(context)), udev_enumerate_unref);
    if (!scan ||
        udev_enumerate_add_match_subsystem(scan.get(), subsystem.data()) < 0 ||
        udev_enumerate_scan_devices(scan.get()) < 0)
    {
        throw std::runtime_error("udev enumeration failed");
    }
    std::vector<Device> result;
    udev_list_entry *entry;
    udev_list_entry_foreach(entry, udev_enumerate_get_list_entry(scan.get()))
    {
        std::unique_ptr<udev_device, decltype(&udev_device_unref)> dev(
            udev_device_new_from_syspath(static_cast<udev *>(context),
                                         udev_list_entry_get_name(entry)),
            udev_device_unref);
        if (!dev)
        {
            continue;
        }
        const auto prop = [&](const char *name)
        {
            return stringOrEmpty(
                udev_device_get_property_value(dev.get(), name));
        };
        const auto node = stringOrEmpty(udev_device_get_devnode(dev.get()));
        const auto sysPath = stringOrEmpty(udev_device_get_syspath(dev.get()));
        if (subsystem == "input" &&
            (!node.starts_with("/dev/input/event") ||
             sysPath.starts_with("/sys/devices/virtual/input/") ||
             (prop("ID_INPUT_KEYBOARD") != "1" && prop("ID_INPUT_KEY") != "1")))
        {
            // Test devices can be opted in by an explicit udev fixture
            // property.
            if (!node.starts_with("/dev/input/event") ||
                prop("KEYPASS_TEST_KEYBOARD") != "1")
            {
                continue;
            }
        }
        if (subsystem == "tty" && (node.empty() || prop("ID_BUS") != "usb"))
        {
            continue;
        }
        std::string port;
        if (auto *parent = udev_device_get_parent_with_subsystem_devtype(
                dev.get(), "usb-serial", nullptr))
        {
            port = stringOrEmpty(
                udev_device_get_sysattr_value(parent, "port_number"));
        }
        Device device{node,
                      sysPath,
                      prop("ID_VENDOR_ID"),
                      prop("ID_MODEL_ID"),
                      prop("ID_SERIAL_SHORT"),
                      prop("ID_SERIAL"),
                      prop("ID_USB_INTERFACE_NUM"),
                      prop("ID_PATH"),
                      port,
                      {},
                      udev_device_get_devnum(dev.get()),
                      {},
                      {}};
        if (subsystem == "input")
        {
            if (auto *parent = udev_device_get_parent_with_subsystem_devtype(
                    dev.get(), "input", nullptr))
            {
                device.eventCapabilities = stringOrEmpty(
                    udev_device_get_sysattr_value(parent, "capabilities/ev"));
                device.keyCapabilities = stringOrEmpty(
                    udev_device_get_sysattr_value(parent, "capabilities/key"));
            }
        }
        udev_list_entry *link;
        udev_list_entry_foreach(link,
                                udev_device_get_devlinks_list_entry(dev.get()))
        {
            device.links.push_back(udev_list_entry_get_name(link));
        }
        result.push_back(std::move(device));
    }
    std::ranges::sort(result, {}, &Device::node);
    return result;
}
} // namespace keypass::host
