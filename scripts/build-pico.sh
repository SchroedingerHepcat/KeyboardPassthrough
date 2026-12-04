#!/usr/bin/env bash
set -euo pipefail
root=$(cd -- "$(dirname -- "${BASH_SOURCE[0]}")/.." && pwd)
: "${PICO_SDK_PATH:?Set PICO_SDK_PATH to Pico SDK 2.1.1 with TinyUSB initialized}"
for tool in cmake git ninja arm-none-eabi-g++; do command -v "$tool" >/dev/null; done
picotool_dir=${KEYPASS_PICOTOOL_DIR:-}
if [[ -z $picotool_dir ]]; then
    tools="$root/build/tools/picotool"
    expected=de8ae5ac334e1126993f72a5c67949712fd1e1a4
    if [[ ! -d $tools/source/.git ]]; then
        mkdir -p "$tools"
        git clone --branch 2.1.1 --depth 1 https://github.com/raspberrypi/picotool.git "$tools/source"
    fi
    if [[ $(git -C "$tools/source" rev-parse HEAD) != "$expected" ]]; then
        echo 'Expected picotool 2.1.1 at the pinned commit.' >&2
        exit 2
    fi
    cmake -S "$tools/source" -B "$tools/build" -G Ninja \
        -DPICO_SDK_PATH="$PICO_SDK_PATH" -DPICOTOOL_NO_LIBUSB=ON \
        -DCMAKE_INSTALL_PREFIX="$tools/install"
    cmake --build "$tools/build" --parallel "${KEYPASS_JOBS:-2}"
    cmake --install "$tools/build"
    picotool_dir="$tools/install/lib/cmake/picotool"
fi
cmake -S "$root/pico" -B "$root/build/pico" -DCMAKE_BUILD_TYPE=Release \
    -Dpicotool_DIR="$picotool_dir" "$@"
cmake --build "$root/build/pico" --parallel "${KEYPASS_JOBS:-2}"
for extension in elf bin uf2; do
    test -s "$root/build/pico/keypass-pico.$extension"
done
arm-none-eabi-size "$root/build/pico/keypass-pico.elf"
