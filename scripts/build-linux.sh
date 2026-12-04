#!/usr/bin/env bash
set -euo pipefail
root=$(cd -- "$(dirname -- "${BASH_SOURCE[0]}")/.." && pwd)
preset=${1:-release}
if (($#)); then shift; fi
for tool in cmake ninja pkg-config; do command -v "$tool" >/dev/null; done
cd "$root"
cmake --preset "$preset" "$@"
cmake --build --preset "$preset" --parallel "${KEYPASS_JOBS:-2}"
