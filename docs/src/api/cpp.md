# C++ client

Install the public header `keypass/client.hpp` and link `libkeypass-client`.
Use the system socket or supply a socket path to the constructor.

```cpp
#include <keypass/client.hpp>
#include <iostream>

int main()
{
    try
    {
        keypass::Client client;
        auto status = client.getStatus();
        std::cout << status.json << '\n';
        client.setMode(keypass::Mode::Local);
    }
    catch (const keypass::ControlError &error)
    {
        std::cerr << error.what() << '\n';
        return 1;
    }
}
```

Use `devices()` and `serialDevices()` for JSON lists. `serialStatus()`
returns serial readiness and adapter data. `firmwareVersion()` returns the
negotiated version. `config()` returns the current source TOML, `reload()`
reloads it, and `setShortcut(operation, chord)` changes an in-memory shortcut.
This initial release uses library SONAME 0 and IPC version 1.
