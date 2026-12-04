#!/usr/bin/env bash
set -euo pipefail
root=$(cd -- "$(dirname -- "${BASH_SOURCE[0]}")/.." && pwd)
preset=${1:-debug}
if (($#)); then shift; fi
bash "$root/scripts/build-linux.sh" "$preset" "$@"
cd "$root"
ctest --preset "$preset" --no-tests=error
