#!/usr/bin/env bash
set -euo pipefail
root=$(cd -- "$(dirname -- "${BASH_SOURCE[0]}")/.." && pwd)
usage() {
    echo 'Usage: scripts/install.sh [--dependencies] [--enable] EXACT_PACKAGE_PATH'
}
dependencies=false
enable=false
package=
while (($#)); do
    case "$1" in
        --dependencies) dependencies=true ;;
        --enable) enable=true ;;
        --help)
            usage
            exit 0
            ;;
        --*)
            usage >&2
            exit 2
            ;;
        *)
            if [[ -n $package ]]; then
                usage >&2
                exit 2
            fi
            package=$1
            ;;
    esac
    shift
done
command -v pacman >/dev/null
command -v sudo >/dev/null
if "$dependencies"; then
    sudo pacman -S --needed base-devel git cmake ninja libevdev systemd-libs \
        python pybind11 tomlplusplus nlohmann-json gtest
fi
if [[ -z $package && $dependencies == true ]]; then exit 0; fi
if [[ ! -f $package ]]; then
    usage >&2
    exit 2
fi
restart=false
if systemctl is-active --quiet keypass.service; then restart=true; fi
sudo pacman -U -- "$package"
sudo systemd-sysusers
sudo install -d -m 0755 /etc/keypass
if [[ ! -e /etc/keypass/keypass.toml && ! -L /etc/keypass/keypass.toml ]]; then
    sudo cp --no-clobber -- "$root/config/keypass.toml" /etc/keypass/keypass.toml
fi
sudo systemctl daemon-reload
sudo modprobe uinput
sudo modprobe usbserial
sudo modprobe cdc_acm
sudo udevadm control --reload
sudo udevadm trigger --action=add --subsystem-match=misc --sysname-match=uinput
if "$restart"; then sudo systemctl restart keypass.service; fi
if "$enable"; then sudo systemctl enable --now keypass.service; fi
