# Performance

Targets for added latency are local median below 0.5 ms and p99 below 2 ms.
Remote targets are median below 5 ms and p99 below 10 ms. They require physical
measurement on the intended machines.

The core benchmark measures routing and serial frame construction on the CPU.

```bash
bash scripts/build-linux.sh release
cmake --build --preset release --target keypass_core_benchmark
build/release/tests/keypass_core_benchmark
```

For local event-to-event latency, record simulated source timestamps and
virtual device receive timestamps on the same monotonic clock. Measure UART
serialization separately with a logic analyzer. A 16-byte 8-N-1 state frame
at 115200 baud takes about 1.39 ms on the wire. For end-to-end latency, record
source and destination events with a common hardware timestamp or calibrated
trigger, including USB polling and host scheduling. Collect enough samples to
report median and p99 with the load, baud rate, and hardware noted.

Build with `-DKEYPASS_TIMING=ON` to add sample count, mean and maximum for
kernel input event to uinput submission to `keypass status`. The default
build compiles out this instrumentation.
