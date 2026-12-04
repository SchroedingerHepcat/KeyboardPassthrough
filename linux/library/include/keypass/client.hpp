#pragma once

#include <keypass/mode.hpp>

#include <stdexcept>
#include <string>
#include <string_view>

namespace keypass
{

class ControlError : public std::runtime_error
{
  public:
    using std::runtime_error::runtime_error;
};

struct Status
{
    Mode mode;
    std::string json;
};

// Synchronous client for a running daemon. Each call opens its own Unix
// socket connection. Transport and daemon errors surface as ControlError.
class Client
{
  public:
    explicit Client(std::string socket = "/run/keypass/control.sock");

    void setMode(Mode mode) const;
    void toggle() const;
    Status getStatus() const;
    std::string devices() const;
    std::string serialDevices() const;
    std::string serialStatus() const;
    std::string firmwareVersion() const;
    std::string config() const;
    void reload() const;
    void setShortcut(std::string_view operation, std::string_view chord) const;
    // Pass the bare command here. request() adds the protocol prefix and
    // returns the successful response payload without its status prefix.
    std::string request(std::string_view command) const;

  private:
    std::string socket_;
};
} // namespace keypass
