# Configuration reference

| Table | Fields |
| --- | --- |
| `[[keyboards]]` | Stable input `link`, or `path`, or the combination `vendor`, `product`, `serial`, and `interface` |
| `[serial]` | Persistent `link`, or `path`, or unique `vendor`, `product`, and `serial`; optional `id_serial`, `interface` and `port`; integer `baud` |
| `[shortcuts]` | Linux key names joined by plus signs for `local`, `remote`, and `toggle` |

Selectors match all supplied fields. Stable input links are under
`/dev/input/by-id/` and `/dev/input/by-path/`. Stable serial links are
under `/dev/serial/by-id/`, `/dev/serial/by-path/`, or an explicit
`/dev/keypass-*` udev alias. Use exact udev property values. USB vendor and
product identifiers are lowercase hexadecimal strings as reported by udev.

The serial speeds are 57600, 115200 (default), 230400, 460800, and 921600.
Unsupported values and duplicate shortcuts are configuration errors.
