#!/usr/bin/env bash
set -euo pipefail
if ((EUID != 0)) || [[ ! -c /dev/uinput || ! -d /run/udev/data ]]; then
    echo 'Virtual input tests require root, /dev/uinput, and active udev in an isolated Linux runner.'
    exit 77
fi
if pgrep -x keypassd >/dev/null; then
    echo 'Stop existing KeyPass instances on the isolated test machine.' >&2
    exit 1
fi
test_executable=$1
export KEYPASS_TEST_DAEMON=$2
export KEYPASS_TEST_DIR
KEYPASS_TEST_DIR=$(mktemp -d)
# The per-run prefix limits matching to fixture keyboards created by this
# test, even when the runner exposes other input devices.
export KEYPASS_TEST_PREFIX="KeyPassVirtual-${KEYPASS_TEST_DIR##*.}"
mkdir -p /run/udev/rules.d
rule=$(mktemp --suffix=.rules /run/udev/rules.d/70-keypass-virtual-XXXXXX)
cleanup() {
    rm -f -- "$rule"
    udevadm control --reload
    rm -r -- "$KEYPASS_TEST_DIR"
}
trap cleanup EXIT
for device in first second spare; do
    printf 'SUBSYSTEM=="input", KERNEL=="event*", ATTRS{name}=="%s-%s", ENV{KEYPASS_TEST_KEYBOARD}="1", SYMLINK+="input/by-path/%s-%s"\n' \
        "$KEYPASS_TEST_PREFIX" "$device" "$KEYPASS_TEST_PREFIX" "$device" >>"$rule"
done
udevadm control --reload
"$test_executable"
