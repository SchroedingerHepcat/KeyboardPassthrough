#include "discovery.hpp"

#include <algorithm>
#include <cstdlib>
#include <filesystem>
#include <sys/stat.h>

namespace keypass::host
{
void discoverFixturePty(std::vector<Device> &adapters)
{
    const auto *directory = std::getenv("KEYPASS_TEST_DIR");
    if (!directory)
    {
        return;
    }

    std::error_code error;
    const auto node = std::filesystem::read_symlink(
        std::filesystem::path(directory) / "pico-uart", error);
    const auto number = node.filename().string();
    struct stat info{};
    if (error || node.parent_path() != "/dev/pts" || number.empty() ||
        !std::ranges::all_of(number,
                             [](char ch) { return ch >= '0' && ch <= '9'; }) ||
        stat(node.c_str(), &info) != 0 || !S_ISCHR(info.st_mode))
    {
        return;
    }

    Device adapter;
    adapter.node = node.string();
    adapter.sysPath = adapter.node;
    adapter.number = info.st_rdev;
    adapter.physicalPath = "keypass-pico-fixture";
    adapters.push_back(std::move(adapter));
}
} // namespace keypass::host
