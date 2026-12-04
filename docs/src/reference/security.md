# Security and recovery

A process reading keyboard event nodes can observe sensitive input. The device
group grants access only to the uinput node and locally enrolled event and
adapter nodes. Give the control group only to operators trusted to redirect
those keyboards. Protect the TOML, local udev rules and service configuration
from unauthorized edits.

The daemon logs failures and exposes device metadata without logging raw
keystrokes. UART CRC detects accidental corruption. A physical UART connection
is trusted and the protocol offers no cryptographic authentication. Keep
wiring and the Pico physically under your control. When testing, type only
nonsensitive text in a dedicated receiver test field.

Keep a separate path to stop the service, as described in
[Troubleshooting](../user-guide/troubleshooting.md).
