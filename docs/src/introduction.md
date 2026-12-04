# KeyPass

KeyPass bridges a Linux PC and one destination computer. Selected keyboards and
keypads stay plugged into Linux. The daemon routes them through its virtual
keyboard in LOCAL. In REMOTE it sends their physical key usages to an RP2040
Pico. The destination sees a USB boot keyboard and needs no KeyPass software.

Start with [installation](getting-started/installation.md) and
[hardware](getting-started/hardware.md). Use the
[recovery instructions](user-guide/troubleshooting.md) if the daemon loses access
to an input device. Physical HID, hotplug, and latency validation are pending.
