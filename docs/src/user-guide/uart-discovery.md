# UART discovery and recovery

The daemon enumerates tty devices through libudev on startup and on udev
events. It periodically reconciles its view to tolerate missed events. A
selector combines supplied attributes by equality. Multiple matches are an
error even when one candidate was previously in use.

After choosing the sole allowed adapter, KeyPass opens it nonblocking, checks
the enrolled devlink, when configured,, configures the line and waits for the Pico identity response.
Readiness includes a USB-mounted, awake HID destination and periodic valid
replies. A serial write does not establish receipt by the USB host.

On loss or protocol error, the daemon closes the port and switches to LOCAL.
Reconnect retries use bounded backoff from 100 ms to 2 s. The next successful
connection remains in LOCAL. Use [UART enrollment](../getting-started/uart-setup.md)
to retrieve and save the correct selector.

When leaving REMOTE, LOCAL input resumes immediately. KeyPass allows up to 150 ms for a
protocol reply confirming the Pico queued the release. This confirms receipt
by the Pico. The USB host processes the release on its own schedule. The status field
`serial.release_pending` indicates the handoff is in progress. Control requests
that leave REMOTE or reload configuration reply after that handoff. If the
reply fails or the queue is full, KeyPass drops the link and the Pico watchdog
clears held keys.
