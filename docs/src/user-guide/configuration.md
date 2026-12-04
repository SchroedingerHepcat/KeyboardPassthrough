# Configuration

The daemon reads `/etc/keypass/keypass.toml` at boot. An empty configuration
defaults to LOCAL with no grabs and no serial probes. The installed example is
`/usr/share/doc/keypass/keypass.toml` on Arch packages.

Validate a file before loading it:

```bash
keypass config validate /etc/keypass/keypass.toml
keypass reload
keypass config show
```

Reload applies a validated configuration and returns to LOCAL. Keep a safe
control path when changing selectors. Runtime shortcut updates are held in
memory until restart or reload. See the [field reference](../reference/configuration.md).
