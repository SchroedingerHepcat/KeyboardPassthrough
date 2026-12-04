#!/usr/bin/env bash
set -euo pipefail
if [[ ${1:-} != --confirm-dedicated-keypass-rig ]]; then
    echo 'Use only an isolated, enrolled KeyPass rig and a dedicated HID receiver.' >&2
    exit 2
fi
keypass status
keypass local
trap 'keypass local' EXIT
keypass pico version
keypass serial status
keypass remote
keypass status | grep -q '"mode":"REMOTE"'
keypass local
keypass status | grep -q '"mode":"LOCAL"'
echo 'Pico negotiation and both mode transitions verified by the daemon.'
echo 'Receiver HID reports, auto recovery, and latency require separate observation.'
