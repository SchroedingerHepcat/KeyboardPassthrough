# Testing

Linux build dependencies include a C++20 compiler, CMake 3.22+, Ninja,
pkg-config, libevdev, libudev, libsystemd, toml++, Python development headers,
pybind11, and GoogleTest/GoogleMock. Debian-family package names include
`libevdev-dev`, `libudev-dev`, `libsystemd-dev`, `libtomlplusplus-dev`,
`python3-dev`, `pybind11-dev`, `libgtest-dev`, and `libgmock-dev`.

```bash
bash scripts/run-tests.sh debug
bash scripts/run-tests.sh release
bash scripts/run-tests.sh sanitize
```

Portable suites cover aggregation, shortcut handling, rollover, framing and
firmware session state. Linux suites start the daemon, test IPC and config,
and exercise serial transport against a pseudo-terminal simulator sharing the
firmware endpoint code. The tty metadata tests use synthetic device candidates.

In an isolated Linux VM with active udev and uinput, enable the test devices:

```bash
bash scripts/build-linux.sh debug -DKEYPASS_DEVICE_TESTS=ON
sudo ctest --test-dir build/debug -R host.virtual-input --output-on-failure
```

The script creates and selects named fixture keyboards only. It verifies grabs
and local forwarding, duplicate keys, unplug, reconnect and crash cleanup.
Skipped tests report missing runner capabilities. Hardware checks still require
a real Pico, adapter, keyboards and destination reader.
