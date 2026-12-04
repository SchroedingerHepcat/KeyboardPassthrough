# Architecture

```text
physical event interfaces -> libevdev -> aggregate key state
                                              |
                              +---------------+--------------+
                              |                              |
                         virtual uinput               serial snapshots
                              |                              |
                         Linux desktop              Pico UART -> TinyUSB
```

The event loop observes Linux input, tty, udev, signal, and local RPC file
descriptors. Input uses bounded batches so busy endpoints do not monopolize
the loop. A separate udev worker enumerates input and tty metadata and wakes
the event loop with a fresh inventory. A single logical key remains pressed until all selected interfaces
release it. A shortcut reserves its trigger. Handoff releases previously
delivered keys and quarantines physically held keys.

Devices are opened read-only. The daemon validates existence, kind,
and identities before taking a grab. If the input event stream overruns, it
drops that grab, releases corresponding virtual keys, and reacquires after a
clean idle baseline. Failure to write to uinput exits the daemon and releases
grabs. Systemd supervises the main loop with a watchdog.
