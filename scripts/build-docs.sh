#!/usr/bin/env bash
set -euo pipefail
root=$(cd -- "$(dirname -- "${BASH_SOURCE[0]}")/.." && pwd)
version=0.4.52
checksum=c0b903f01dd8f4edc644372ad2b80b1fdddd12552d37b6a098657cbd8eddd768
generator=${MDBOOK:-mdbook}
if ! command -v "$generator" >/dev/null; then
    if [[ $(uname -sm) != 'Linux x86_64' ]]; then
        echo "Install mdBook v$version and set MDBOOK to its executable." >&2
        exit 2
    fi
    mkdir -p "$root/build/tools"
    generator="$root/build/tools/mdbook-$version/mdbook"
    if [[ ! -x $generator ]]; then
        temp=$(mktemp -d)
        trap 'rm -r -- "$temp"' EXIT
        artifact="mdbook-v$version-x86_64-unknown-linux-gnu.tar.gz"
        curl --fail --silent --show-error --location \
            "https://github.com/rust-lang/mdBook/releases/download/v$version/$artifact" \
            --output "$temp/$artifact"
        printf '%s  %s\n' "$checksum" "$temp/$artifact" | sha256sum -c -
        tar -xzf "$temp/$artifact" -C "$temp" mdbook
        mkdir -p "${generator%/*}"
        install -m 0755 "$temp/mdbook" "$generator"
    fi
fi
if [[ $("$generator" --version) != "mdbook v$version" ]]; then
    echo "KeyPass docs require mdBook v$version." >&2
    exit 2
fi
"$generator" build "$root/docs"
bash "$root/scripts/validate-docs.sh"
