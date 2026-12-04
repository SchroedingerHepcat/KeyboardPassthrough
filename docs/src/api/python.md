# Python extension

The package installs a pybind11 extension for the distribution's Python ABI.
Use the system interpreter and the same Unix group membership as the CLI.

```python
import keypass

client = keypass.Client()
print(client.status())
print(client.serial_devices())
client.local()
```

`status` and `serial_status` return dictionaries. `devices` and
`serial_devices` return lists. The extension also exposes `remote`, `toggle`,
`firmware_version`, `config`, `reload`, and `set_shortcut`.
IPC or daemon errors appear as `keypass.ControlError`.
