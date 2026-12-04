#!/usr/bin/env bash
set -euo pipefail
if (($# != 3)) || [[ $3 != --yes ]]; then
    echo 'Usage: scripts/flash-pico.sh FIRMWARE.uf2 EXACT_RPI_RP2_MOUNT --yes' >&2
    exit 2
fi
firmware=$1
target=$2
magic=$(od -An -N8 -tx1 -- "$firmware" | tr -d '[:space:]')
size=$(stat -c '%s' -- "$firmware")
if [[ $magic != 5546320a57515d9e ]] || ((size == 0 || size % 512 != 0)); then
    echo 'Expected a UF2 firmware image.' >&2
    exit 2
fi
if ! mountpoint -q -- "$target" ||
    ! grep -qx 'Board-ID: RPI-RP2' < <(tr -d '\r' <"$target/INFO_UF2.TXT"); then
    echo 'The specified mount is not an original Pico in BOOTSEL mode.' >&2
    exit 2
fi
cp -- "$firmware" "$target/KEYPASS.UF2"
sync
