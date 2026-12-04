# UART protocol version 1

Each frame is `4b a7 | revision | type | sequence | length | payload | CRC16`.
All header fields after the two-byte sync are one byte. Payloads are at most
16 bytes. CRC-16/CCITT-FALSE (initial `ffff`, polynomial `1021`) covers
revision through payload, and its low byte is sent first.

| Type | Direction | Payload |
| --- | --- | --- |
| 1 Hello | host to Pico | ASCII `KPAS` |
| 2 Identity | Pico to host | `KPAS`, firmware major/minor/patch, flags |
| 3 Ping | host to Pico | Empty |
| 4 Status | Pico to host | Flags |
| 5 State | host to Pico | Eight-byte boot keyboard report |
| 6 Release | host to Pico | Empty |
| 7 Error | Pico to host | 1 version, 2 session/sequence, 3 overflow, 4 payload |

Bit 0 of the flags indicates USB HID readiness. Hello starts a session and
clears previous reports. Subsequent host sequences increment modulo 256.
Replies echo the sequence of their corresponding request. The host sends
heartbeats at roughly 100 ms while connected. At 600 ms without valid traffic
the Pico clears its report queue and schedules an empty report. Corrupt frames
resynchronize at the following valid header. Errors or timeout require a new
handshake. The boot report is one modifier byte, one reserved zero byte, and
six usage slots. More than six ordinary keys signal ErrorRollOver. Separate
consumer/media usages and HID LED forwarding are unsupported.

Reports are queued in order, including releases. The Pico dequeues only
after TinyUSB accepts a report, and checks endpoint readiness before starting
the next transfer. Protocol traffic is bounded and state submissions are
unacknowledged per event. Heartbeats establish protocol health only.
