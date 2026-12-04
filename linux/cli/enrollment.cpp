#include "platform.hpp"

#include <filesystem>
#include <fstream>
#include <libudev.h>
#include <memory>
#include <sys/stat.h>
#include <unistd.h>

#if __has_include(<toml++/toml.hpp>)
#include <toml++/toml.hpp>
#else
#include <toml++/toml.h>
#endif

void writeEnrollment(std::string_view link, const std::string &path)
{
    using namespace keypass::host;
    if (!link.starts_with("/dev/serial/by-id/") &&
        !link.starts_with("/dev/serial/by-path/") &&
        !link.starts_with("/dev/keypass-"))
    {
        throw std::runtime_error("enroll using a stable device link");
    }
    std::unique_ptr<udev, decltype(&udev_unref)> context(udev_new(),
                                                         udev_unref);
    if (!context)
    {
        throw std::runtime_error("cannot initialize udev");
    }
    const auto devices = enumerate(context.get(), "tty");
    Selector selector;
    selector.link = link;
    const auto resolution = resolve(selector, devices);
    if (!resolution.device)
    {
        throw std::runtime_error(resolution.ambiguous
                                     ? "ambiguous serial link"
                                     : "serial link unavailable");
    }
    const auto &device = *resolution.device;
    if (link.starts_with("/dev/serial/by-id/") && device.serial.empty())
    {
        throw std::runtime_error(
            "adapter has no unique serial; enroll its by-path link");
    }
    struct stat before{};
    if (lstat(path.c_str(), &before) != 0 || !S_ISREG(before.st_mode))
    {
        throw std::runtime_error(
            "enrollment requires a regular configuration file");
    }
    auto config = toml::parse(loadConfig(path).source);
    toml::table replacement;
    replacement.insert("link", std::string(link));
    const auto save = [&](const char *name, const std::string &value)
    {
        if (!value.empty())
        {
            replacement.insert(name, value);
        }
    };
    save("vendor", device.vendor);
    save("product", device.product);
    save("interface", device.interface);
    save("port", device.port);
    if (link.starts_with("/dev/serial/by-id/"))
    {
        save("serial", device.serial);
        save("id_serial", device.serialFull);
    }
    if (link.starts_with("/dev/serial/by-path/"))
    {
        save("path", device.physicalPath);
    }
    if (const auto baud = config["serial"]["baud"].value<std::int64_t>())
    {
        replacement.insert("baud", *baud);
    }
    config.insert_or_assign("serial", std::move(replacement));

    // Stage on the same filesystem so rename publishes the validated
    // config atomically while the daemon can still read the original.
    auto temp = path + ".enroll.XXXXXX";
    Fd file(mkstemp(temp.data()));
    if (!file)
    {
        throw systemError("create enrollment file");
    }
    try
    {
        std::ofstream out(temp);
        out << config << '\n';
        out.close();
        if (!out)
        {
            throw std::runtime_error("write enrollment");
        }
        loadConfig(temp);
        if (fchown(file.get(), before.st_uid, before.st_gid) != 0 ||
            fchmod(file.get(), before.st_mode & 0777) != 0 ||
            fsync(file.get()) != 0)
        {
            throw systemError("preserve enrollment file ownership and mode");
        }
        struct stat current{};
        if (lstat(path.c_str(), &current) != 0 ||
            current.st_dev != before.st_dev ||
            current.st_ino != before.st_ino ||
            current.st_mtim.tv_sec != before.st_mtim.tv_sec ||
            current.st_mtim.tv_nsec != before.st_mtim.tv_nsec)
        {
            throw std::runtime_error("configuration changed during enrollment");
        }
        if (rename(temp.c_str(), path.c_str()) != 0)
        {
            throw systemError("replace configuration atomically");
        }
    }
    catch (...)
    {
        unlink(temp.c_str());
        throw;
    }
}
