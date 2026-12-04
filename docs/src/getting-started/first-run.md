# First run

Keep SSH or a keyboard outside the selection available. Configure a narrow udev
rule for each chosen keyboard and adapter using the
[device-selection guide](../user-guide/device-selection.md) and
[UART enrollment guide](uart-setup.md). The installed udev defaults grant
access to `uinput` and leave physical device grants to your rules.

Create a control group membership for the account that will operate KeyPass,
then start a fresh login to pick it up.

```bash
sudo usermod -aG keypass "$USER"
sudo systemctl start keypass.service
sudo journalctl -u keypass.service -b --no-pager
```

List input interfaces and choose the exact Kinesis keyboard event link and
separate keypad event link. Create one `[[keyboards]]` entry per chosen
interface. Leave storage interfaces, hubs, and extra consumer-control event
nodes out of the configuration. Enroll the serial adapter once.

```bash
keypass devices
keypass serial list
keypass config validate /etc/keypass/keypass.toml
keypass reload
keypass status
keypass pico status
```

Check both keyboards locally before entering REMOTE. Verify the Pico is ready,
focus a dedicated test field on the destination, and run `keypass remote`.
Test left Ctrl + left Alt + F12 to return to LOCAL. Enable the service at boot
with `sudo systemctl enable keypass.service` after verifying access and recovery.
