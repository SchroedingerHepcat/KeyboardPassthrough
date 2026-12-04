# KeyPass

Route explicitly selected Linux keyboards to the local machine or a second
computer. In LOCAL mode, the service reinjects input through a virtual Linux
keyboard. In REMOTE mode, a Raspberry Pi Pico receives keyboard reports over
UART and presents a standard USB boot keyboard to the destination.

```text
Selected evdev interfaces -> keypassd -> uinput (LOCAL)
                                      -> UART -> Pico -> USB HID (REMOTE)
CLI / C++ / Python ---------> Unix control socket
```

The daemon starts in LOCAL. UART loss returns it to LOCAL and reconnecting
requires a new explicit switch. The Pico releases keys on communication
timeout. Hardware validation and end-to-end latency measurements are pending.

## Installing on Arch or Manjaro

Use a KeyPass package from the [releases page](https://github.com/SchroedingerHepcat/KeyboardPassthrough/releases)
when available. To build from a committed checkout, install the dependencies
and run the package builder.

```bash
bash scripts/install.sh --dependencies
KEYPASS_SOURCE_URL="$PWD" KEYPASS_SOURCE_REF="commit=$(git rev-parse HEAD)" bash scripts/build-package.sh
ls build/packages/
```

Pass the exact resulting package path to `bash scripts/install.sh`. Follow the
[device setup guide](docs/src/getting-started/first-run.md) before enabling the
daemon. Use an original RP2040 Pico and a **3.3 V logic** UART adapter. The
destination is connected to the Pico native USB port.

```bash
keypass status
keypass devices
keypass serial list
keypass pico status
keypass remote
keypass local
```

The default escape shortcut is left Ctrl + left Alt + F12. To recover from SSH or
an unselected keyboard, run `sudo systemctl stop keypass.service`.

## Documentation and development

The configured [GitHub Pages address](https://schroedingerhepcat.github.io/KeyboardPassthrough/)
will serve the full site after the documentation workflow deploys successfully.
Read the [documentation source](docs/src/SUMMARY.md) or build the site locally
with `bash scripts/build-docs.sh`.

Build and test with `bash scripts/run-tests.sh` after installing the
[development prerequisites](docs/src/development/testing.md). The separate
[firmware build](docs/src/getting-started/hardware.md) produces ELF, BIN and UF2.

## License

KeyPass is licensed under the GNU General Public License, version 3 only
(GPL-3.0-only). [Full license text](LICENSE)
