# KeyPass

KeyPass routes selected Linux keyboards locally or through an RP2040 USB
keyboard. This foundation includes multi-keyboard state, shortcut handling,
versioned UART framing, and the portable firmware state machine.

To build and test the core on Linux, install a C++20 compiler, CMake, Ninja and
GoogleTest/GoogleMock. Configure with the debug preset, build it, and run CTest.

```bash
cmake --preset debug -DKEYPASS_LINUX=OFF
cmake --build --preset debug
ctest --preset debug
```

## License

KeyPass is licensed under the GNU General Public License, version 3 only
(GPL-3.0-only). [Full license text](LICENSE)
