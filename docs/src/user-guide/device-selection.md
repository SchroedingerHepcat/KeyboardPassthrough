# Device selection

Use `keypass devices` to list keyboard-class event interfaces and identify
stable links, physical topology, USB serial, VID/PID, and interface number.
Run the following commands from an unselected keyboard.

```bash
ls -l /dev/input/by-id /dev/input/by-path
udevadm info --query=property --name="$chosen_keyboard_link"
```

Choose a stable link for the Kinesis keyboard and a separate link for the
Kinesis numeric keypad. Confirm which USB interface supplies keys. Include
only those two event nodes in your configuration. For each chosen event node,
grant access with a local rule that specifies the exact device path.

```udev
SUBSYSTEM=="input", KERNEL=="event*", ENV{ID_INPUT_KEY}=="1", ENV{ID_PATH}=="<exact-event-interface-path>", GROUP="keypass-devices", MODE="0640"
```

Use `ID_INPUT_KEYBOARD` when that is the property present for your interface.
Match additional VID/PID or interface properties if necessary. Verify the
selected node's ownership after reconnecting. Avoid permissions for the
entire `input` group. Capture uses `EVIOCGRAB`, so other Linux applications
receive selected key events through KeyPass's virtual device while it runs.
The daemon cannot grab an interface until it has initialized a virtual keyboard.
