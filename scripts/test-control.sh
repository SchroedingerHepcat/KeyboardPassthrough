#!/usr/bin/env bash
set -euo pipefail
daemon=$1
cli=$2
module=$3
python=$4
fixture=$(mktemp -d)
pid=
cleanup() {
    status=$?
    if [[ $pid ]]; then
        kill "$pid" 2>/dev/null || true
        wait "$pid" 2>/dev/null || true
    fi
    if ((status != 0)); then cat "$fixture/daemon.log"; fi
    rm -r -- "$fixture"
}
trap cleanup EXIT
export KEYPASS_SOCKET="$fixture/control.sock"
config="$fixture/config.toml"
printf '[serial]\nbaud = 115200\n' >"$config"
"$daemon" "$config" "$KEYPASS_SOCKET" >"$fixture/daemon.log" 2>&1 &
pid=$!
for ((attempt = 0; attempt < 50; ++attempt)); do
    if "$cli" status >"$fixture/status.json" 2>/dev/null; then break; fi
    sleep 0.02
done
grep -q '"mode":"LOCAL"' "$fixture/status.json"
"$cli" local
"$cli" config validate "$config"
if "$cli" remote; then
    echo 'Unexpected remote activation on a fixture without devices' >&2
    exit 1
fi
PYTHONPATH="$module" "$python" - "$KEYPASS_SOCKET" <<'PY'
import sys
import keypass

client = keypass.Client(sys.argv[1])
assert client.status()["mode"] == "LOCAL"
assert not client.serial_status()["ready"]
assert isinstance(client.serial_devices(), list)
assert isinstance(client.devices(), list)
client.local()
client.set_shortcut("remote", "KEY_LEFTCTRL+KEY_LEFTALT+KEY_F10")
try:
    client.remote()
except keypass.ControlError:
    pass
else:
    raise AssertionError("Remote activated without any fixture devices")
PY
