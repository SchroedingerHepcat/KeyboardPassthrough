# Shortcuts and Sway

Left Ctrl + left Alt + F12 returns to LOCAL. Left Ctrl + left Alt + F11 toggles
modes. Configure a dedicated REMOTE shortcut in the TOML file if desired.
Use exact left/right Linux modifier names. Place the trigger after the modifiers.

```toml
[shortcuts]
local = "KEY_LEFTCTRL+KEY_LEFTALT+KEY_F12"
remote = "KEY_LEFTCTRL+KEY_LEFTALT+KEY_F10"
toggle = "KEY_LEFTCTRL+KEY_LEFTALT+KEY_F11"
```

KeyPass detects chords across selected devices before delivering the trigger.
Modifiers are forwarded immediately to keep ordinary typing responsive and may
already have reached the active destination. A mode switch releases forwarded
keys and suppresses held keys until they are physically released.

Sway bindings can operate the daemon from an unselected keyboard.

```sway
bindsym $mod+F10 exec keypass remote
bindsym $mod+F12 exec keypass local
```

In REMOTE use the daemon escape chord on a selected keyboard. Sway sees no
ordinary key events from selected keyboards during redirection.
