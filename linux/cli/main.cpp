#include "platform.hpp"
#include <keypass/client.hpp>

#include <cstdlib>
#include <iostream>
#include <string_view>

namespace
{
void help()
{
    std::cout
        << "Usage: keypass [--socket PATH] COMMAND\n"
        << "  local | remote | toggle | status | devices | doctor | reload\n"
        << "  config show | config validate [FILE]\n"
        << "  pico status | pico version\n"
        << "  serial list | serial status | serial discover | serial inspect\n"
        << "  serial enroll LINK CONFIG --yes\n"
        << "  shortcut local|remote|toggle CHORD\n";
}

void enroll(std::string_view link, const std::string &config);
} // namespace

void writeEnrollment(std::string_view link, const std::string &config);

namespace
{
void enroll(std::string_view link, const std::string &config)
{
    writeEnrollment(link, config);
    std::cout
        << "Adapter enrolled. Run keypass reload, then keypass pico status.\n";
}
} // namespace

int main(int argc, char **argv)
{
    std::string socket = "/run/keypass/control.sock";
    if (const auto *override = std::getenv("KEYPASS_SOCKET"))
    {
        socket = override;
    }
    int start = 1;
    if (argc >= 3 && std::string_view(argv[1]) == "--socket")
    {
        socket = argv[2];
        start = 3;
    }
    if (argc == start || std::string_view(argv[start]) == "--help")
    {
        help();
        return argc == start ? 2 : 0;
    }
    try
    {
        const std::string_view group(argv[start]);
        if (argc == start + 3 && group == "config" &&
            std::string_view(argv[start + 1]) == "validate")
        {
            keypass::host::loadConfig(argv[start + 2]);
            std::cout << "configuration valid\n";
            return 0;
        }
        if (argc >= start + 2 && group == "serial" &&
            std::string_view(argv[start + 1]) == "enroll")
        {
            if (argc != start + 5 ||
                std::string_view(argv[start + 4]) != "--yes")
            {
                help();
                return 2;
            }
            enroll(argv[start + 2], argv[start + 3]);
            return 0;
        }
        std::string command;
        for (int i = start; i < argc; ++i)
        {
            if (!command.empty())
            {
                command += ' ';
            }
            command += argv[i];
        }
        std::cout << keypass::Client(socket).request(command) << '\n';
    }
    catch (const std::exception &error)
    {
        std::cerr << "keypass: " << error.what() << '\n';
        return 1;
    }
}
