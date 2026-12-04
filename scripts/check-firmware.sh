#!/usr/bin/env bash
set -euo pipefail
prefix=${1:?Specify path without extension}
for extension in uf2 elf bin; do test -s "$prefix.$extension"; done
magic=$(od -An -N8 -tx1 -- "$prefix.uf2" | tr -d '[:space:]')
size=$(stat -c '%s' -- "$prefix.uf2")
[[ $magic == 5546320a57515d9e ]]
((size % 512 == 0))
symbols=$(arm-none-eabi-nm "$prefix.elf")
for symbol in main tud_hid_descriptor_report_cb tud_descriptor_device_cb; do
    grep -Eq "[[:space:]]T $symbol$" <<<"$symbols"
done
