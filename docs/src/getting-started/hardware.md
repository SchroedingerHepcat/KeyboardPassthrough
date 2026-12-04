# Pico, USB and UART

Use the original RP2040 Raspberry Pi Pico, a USB data cable, and an adapter
that uses **3.3 V UART logic**. True RS-232 voltage is incompatible. Check the
adapter's datasheet and pin labeling, including any selectable logic voltage.

| Adapter signal | Pico connection with firmware defaults |
| --- | --- |
| TX | GP1 / UART0 RX, physical pin 2 |
| RX | GP0 / UART0 TX, physical pin 1 |
| GND | GND, for example physical pin 3 |

Cross TX and RX and connect ground. Power the Pico from the destination's native
USB connection. Leave the adapter's power wire disconnected with this topology.
The default UART is 115200 baud, 8 data bits, no parity, one stop bit, no flow
control. Set the same baud on both sides if changing it.

## Build and flash

Install the standard ARM bare-metal GCC toolchain with newlib and C++ libraries.
The build uses Pico SDK 2.1.1 and its pinned TinyUSB revision.

```bash
git clone --branch 2.1.1 --depth 1 https://github.com/raspberrypi/pico-sdk.git
git -C pico-sdk submodule update --init --depth 1 lib/tinyusb
export PICO_SDK_PATH="$PWD/pico-sdk"
bash scripts/build-pico.sh -DKEYPASS_USB_DEVELOPMENT=ON
```

The SDK uses picotool to produce the UF2. Flash using the RP2040 BOOTSEL volume.
Disconnect the Pico, hold BOOTSEL while reconnecting its USB cable, then release
the button. Pass the exact mounted `RPI-RP2` volume to the flashing script.

```bash
bash scripts/flash-pico.sh build/pico/keypass-pico.uf2 /path/to/RPI-RP2 --yes
```

The Pico reboots after the firmware copy. Unplug it from the flashing machine
and connect it to the destination machine for use. Use the development option with TinyUSB
vendor ID `0xcafe` and KeyPass bench PID `0x4b50` for isolated testing. If
another test device already uses that pair, choose a different PID in your
setup with `-DKEYPASS_USB_DEVELOPMENT_PID=0xNNNN`. For production, pass the project’s
assigned IDs as `-DKEYPASS_USB_VID` and `-DKEYPASS_USB_PID`. Use hexadecimal
values with four digits after `0x` and set `-DKEYPASS_USB_DEVELOPMENT=OFF`.
