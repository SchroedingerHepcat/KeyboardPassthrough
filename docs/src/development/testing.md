# Testing

Linux build dependencies include a C++20 compiler, CMake 3.22+, Ninja,
pkg-config, libevdev, libudev, libsystemd, nlohmann-json, toml++, Python development headers,
pybind11, and GoogleTest/GoogleMock. Debian-family package names include
`libevdev-dev`, `libudev-dev`, `libsystemd-dev`, `libtomlplusplus-dev`, `nlohmann-json3-dev`,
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

Run the virtual keyboard suite in an isolated Linux VM with active udev and
uinput.

```bash
bash scripts/build-linux.sh debug -DKEYPASS_DEVICE_TESTS=ON
sudo ctest --test-dir build/debug -R host.virtual-input --output-on-failure
```

The script creates and selects named fixture keyboards only. It verifies grabs
and local forwarding, duplicate keys, unplug, reconnect and crash cleanup.
Skipped tests report missing runner capabilities. Hardware checks still require
a real Pico, adapter, keyboards and destination reader.

## Hardware validation

Keep SSH or an unselected keyboard available. Check physical evdev selection
and local reinjection for both enrolled keyboards. With a test field focused on
the destination, switch to REMOTE, try a rapid press/release and a modifier chord
across the two keyboards, then use the configured escape chord.

Repeat with a key held while you unplug the adapter and while you disconnect the
Pico's USB cable. Check that the daemon switches to LOCAL and the destination
releases all keys. Reattach the adapter, confirm the stable identity and a new
handshake, and verify the system remains LOCAL until you switch it. Repeat
without hardware at boot and after suspend/resume. Record physical latency
separately using the [performance guide](../reference/performance.md).

## Documentation build

Run `bash scripts/build-docs.sh` to build the site and check internal links.
If mdBook v0.4.52 is already installed, run it directly to generate the site or
serve it on your local development machine.

```bash
mdbook build docs
mdbook serve docs --hostname 127.0.0.1
```

The isolated input suite also drives the daemon from virtual keyboards to the
Pico protocol simulator over a PTY. A test-only daemon executable supplies the
PTY adapter identity. The production executable uses ordinary udev discovery.
The tests check exact HID reports, ignored devices and shortcut triggers,
held keys across mode changes and reload, and LOCAL recovery after transport loss.
