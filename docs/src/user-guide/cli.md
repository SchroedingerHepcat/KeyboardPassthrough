# CLI reference

```text
keypass local | remote | toggle
keypass status | devices | doctor | reload
keypass config show
keypass config validate [FILE]
keypass pico status | version
keypass serial list | status | discover | inspect
keypass serial enroll LINK CONFIG --yes
keypass shortcut local|remote|toggle CHORD
```

Commands exit 0 on success, 1 on a request or operational failure, and 2 on
local usage errors. Status and device listings are JSON. `pico version`
requires a ready controller. `--socket PATH` before the command or the
`KEYPASS_SOCKET` environment variable selects the control socket. A
configuration filename on `config validate` allows offline validation.

`doctor` reports the overall daemon status. `serial discover` lists candidate
metadata like `serial list`. It performs no probes against unenrolled devices.
`serial inspect` reports active serial connection details like `serial status`.
