# Troubleshooting and emergency recovery

Open an SSH session or use a keyboard left outside KeyPass to stop the daemon.

```bash
sudo systemctl stop keypass.service
sudo systemctl disable keypass.service
```

If the service keeps restarting, use
`sudo systemctl mask --runtime --now keypass.service` to stop it and block
starts until reboot. The service has a two-second stop timeout. Closing the
daemon's event file descriptors releases its kernel grabs. Boot into rescue
mode through the bootloader if no live recovery console is available. Check
device and service errors with `journalctl -u keypass.service -b`.

If an adapter is absent or ambiguous, check `keypass serial list` and
`keypass serial status`. If the tty opens but the Pico is unavailable, check
that both ends use the same baud and crossed 3.3 V logic lines, and that the
destination supplies USB power and has mounted the keyboard.

If Linux suspends or shuts down, the selected keyboards cannot reach the
destination. A powered Pico clears HID state on heartbeat loss. After resume
or the next startup, confirm LOCAL and check readiness before switching again.
