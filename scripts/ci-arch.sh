#!/usr/bin/env bash
set -euo pipefail
root=$(cd -- "$(dirname -- "${BASH_SOURCE[0]}")/.." && pwd)
output=${1:-$root/build/arch-ci}
mkdir -p "$output"
output=$(cd -- "$output" && pwd)
commit=$(git -C "$root" rev-parse HEAD)
image='archlinux@sha256:25f10772416c8021a1a6bbdc2598c76b71645cc405335b52c02d13bdf37059a3'
docker run --rm -i \
    --mount "type=bind,src=$root,dst=/checkout,readonly" \
    --mount "type=bind,src=$output,dst=/output" \
    "$image" bash -se -- "$(id -u)" "$commit" <<'CONTAINER'
set -euo pipefail
uid=$1
commit=$2
pacman -Syu --noconfirm --needed git cmake ninja libevdev systemd-libs \
    tomlplusplus nlohmann-json gtest pybind11 python namcap
useradd --create-home --uid "$uid" builder
git -c safe.directory=/checkout clone --no-local /checkout /home/builder/KeyPass
chown -R builder:builder /home/builder/KeyPass
cd /home/builder/KeyPass/packaging/arch
runuser -u builder -- makepkg --printsrcinfo > /tmp/keypass.SRCINFO
diff -u .SRCINFO /tmp/keypass.SRCINFO
runuser -u builder -- env KEYPASS_SOURCE_URL=/home/builder/KeyPass \
    KEYPASS_SOURCE_REF="commit=$commit" makepkg --noconfirm
shopt -s nullglob
packages=(keypass-[0-9]*-x86_64.pkg.tar.zst)
(( ${#packages[@]} == 1 ))
package=${packages[0]}
namcap PKGBUILD "$package" | tee /tmp/namcap
if grep -q ' E:' /tmp/namcap; then exit 1; fi
pacman -U --noconfirm -- "$PWD/$package"
pacman -Qk keypass
keypass --help
python -c 'import keypass; assert hasattr(keypass, "Client")'
test -f /usr/lib/systemd/system/keypass.service
test -f /usr/lib/udev/rules.d/70-keypass.rules
pacman -R --noconfirm keypass
test ! -e /usr/bin/keypass
install -m 0644 -o builder -- "$package" /output/
CONTAINER
