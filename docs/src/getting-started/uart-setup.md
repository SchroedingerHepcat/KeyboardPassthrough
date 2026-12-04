# UART adapter enrollment

Connect the adapter to the Linux PC. A `/dev/ttyUSB*` or `/dev/ttyACM*` index
depends on enumeration order. Use a `/dev/serial/by-id/` link when it includes
an actual, unique adapter serial and the correct interface or converter port.
Use a `/dev/serial/by-path/` link if the adapter lacks a useful unique serial.

```bash
keypass serial list
ls -l /dev/serial/by-id /dev/serial/by-path
udevadm info --query=property --name="$chosen_link"
```

Set `chosen_link` to the exact stable link from your output before running
`udevadm`. Compare `ID_SERIAL`, `ID_SERIAL_SHORT`, `ID_VENDOR_ID`,
`ID_MODEL_ID`, `ID_USB_INTERFACE_NUM`, and `ID_PATH`. Port numbers identify a
sub-port on adapters with multiple converters.

To grant the device to KeyPass, create a local udev rule under
`/etc/udev/rules.d/71-keypass-local.rules`. This example uses placeholders.
Copy actual values from your hardware. Include interface and port distinctions
when needed. With no unique short serial, match the exact `ID_PATH` instead.

```udev
SUBSYSTEM=="tty", ENV{ID_VENDOR_ID}=="<vendor>", ENV{ID_MODEL_ID}=="<product>", ENV{ID_SERIAL_SHORT}=="<serial>", ENV{ID_USB_INTERFACE_NUM}=="<interface>", GROUP="keypass-devices", MODE="0660", SYMLINK+="keypass-uart"
```

Reload udev rules and reconnect the adapter. The alias `/dev/keypass-uart` can
be enrolled if its rule is sufficiently specific. Keep a known-good backup of
the configuration. The explicit enrollment operation replaces the serial table
atomically and may reformat TOML or discard comments.

```bash
sudo udevadm control --reload
sudo keypass serial enroll "$chosen_link" /etc/keypass/keypass.toml --yes
keypass reload
keypass serial status
keypass pico version
```

Enrollment checks that one adapter matches. The running daemon verifies
communication after reload. If the Pico is off or device permissions
prevent opening, status exposes the failure and LOCAL input remains available.
Physical-path enrollment is tied to the port and topology. Moving a hub or
using a different physical port may require new enrollment. When two adapters
match, disconnect the unintended adapter or choose a more specific identity.
See [UART discovery](../user-guide/uart-discovery.md).
