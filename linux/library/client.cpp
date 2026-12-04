#include <keypass/client.hpp>

#include <array>
#include <cerrno>
#include <cstring>
#include <nlohmann/json.hpp>
#include <poll.h>
#include <sys/socket.h>
#include <sys/un.h>
#include <unistd.h>

namespace keypass
{
namespace
{
struct Socket
{
    int fd;
    ~Socket()
    {
        if (fd >= 0)
            close(fd);
    }
};

[[noreturn]] void failure(const char *operation)
{
    const int error = errno;
    throw ControlError(std::string(operation) + ": " + std::strerror(error));
}
} // namespace

Client::Client(std::string socket) : socket_(std::move(socket)) {}

std::string Client::request(std::string_view command) const
{
    sockaddr_un address{};
    address.sun_family = AF_UNIX;
    if (socket_.empty() || socket_.size() >= sizeof(address.sun_path))
    {
        throw ControlError("invalid control socket path");
    }
    if (command.empty() || command.size() >= 1020 ||
        command.find_first_of("\n\r\0", 0, 3) != std::string_view::npos)
    {
        throw ControlError("invalid control command");
    }
    std::memcpy(address.sun_path, socket_.c_str(), socket_.size() + 1);
    Socket fd{
        socket(AF_UNIX, SOCK_SEQPACKET | SOCK_NONBLOCK | SOCK_CLOEXEC, 0)};
    if (fd.fd < 0)
    {
        failure("create control socket");
    }
    if (connect(fd.fd, reinterpret_cast<sockaddr *>(&address),
                sizeof(address)) < 0)
    {
        failure("connect to KeyPass");
    }
    const auto message = "KP1 " + std::string(command);
    if (send(fd.fd, message.data(), message.size(), MSG_NOSIGNAL) !=
        static_cast<ssize_t>(message.size()))
    {
        failure("send control request");
    }
    pollfd ready{fd.fd, POLLIN, 0};
    const auto result = poll(&ready, 1, 2000);
    if (result < 0)
    {
        failure("wait for KeyPass");
    }
    if (result == 0)
    {
        throw ControlError("KeyPass control request timed out");
    }
    std::array<char, 65536> buffer{};
    const auto size = recv(fd.fd, buffer.data(), buffer.size(), MSG_TRUNC);
    if (size < 0)
    {
        failure("receive control reply");
    }
    if (size < 3 || size >= static_cast<ssize_t>(buffer.size()))
    {
        throw ControlError("invalid control reply size");
    }
    const std::string_view reply(buffer.data(), size);
    if (reply.starts_with("ERR "))
    {
        throw ControlError(std::string(reply.substr(4)));
    }
    if (!reply.starts_with("OK "))
    {
        throw ControlError("invalid KeyPass control reply");
    }
    return std::string(reply.substr(3));
}

void Client::setMode(Mode mode) const
{
    request(mode == Mode::Local ? "local" : "remote");
}
void Client::toggle() const { request("toggle"); }
Status Client::getStatus() const
{
    auto json = request("status");
    try
    {
        const auto payload = nlohmann::json::parse(json);
        const auto mode = payload.at("mode").get<std::string>();
        if (mode == "LOCAL" || mode == "REMOTE")
        {
            return {mode == "LOCAL" ? Mode::Local : Mode::Remote,
                    std::move(json)};
        }
    }
    catch (const nlohmann::json::exception &)
    {
        throw ControlError("invalid JSON status response or missing mode");
    }
    throw ControlError("invalid mode in status response");
}
std::string Client::devices() const { return request("devices"); }
std::string Client::serialDevices() const { return request("serial list"); }
std::string Client::serialStatus() const { return request("serial status"); }
std::string Client::firmwareVersion() const { return request("pico version"); }
std::string Client::config() const { return request("config show"); }
void Client::reload() const { request("reload"); }
void Client::setShortcut(std::string_view operation,
                         std::string_view chord) const
{
    request("shortcut " + std::string(operation) + ' ' + std::string(chord));
}
} // namespace keypass
