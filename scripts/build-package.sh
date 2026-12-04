#!/usr/bin/env bash
set -euo pipefail
root=$(cd -- "$(dirname -- "${BASH_SOURCE[0]}")/.." && pwd)
command -v makepkg >/dev/null
if ((EUID == 0)); then
    echo 'Run makepkg as an unprivileged user.' >&2
    exit 2
fi
export PKGDEST=${PKGDEST:-$root/build/packages}
mkdir -p "$PKGDEST"
cd "$root/packaging/arch"
makepkg "$@"
