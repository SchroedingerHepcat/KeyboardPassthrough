#!/usr/bin/env bash
set -euo pipefail
root=$(cd -- "$(dirname -- "${BASH_SOURCE[0]}")/.." && pwd)
source_dir="$root/docs/src"
site="$root/docs/book"
test -s "$site/index.html"
test -s "$site/searchindex.js"
failed=0
while IFS= read -r -d '' file; do
    relative=${file#"$source_dir/"}
    [[ $relative == SUMMARY.md ]] && continue
    if ! grep -Fq "]($relative)" "$source_dir/SUMMARY.md"; then
        echo "Missing from navigation: $relative" >&2
        failed=1
    fi
done < <(find "$source_dir" -name '*.md' -type f -print0)
while IFS= read -r -d '' file; do
    while IFS= read -r attribute; do
        reference=${attribute#*\"}
        reference=${reference%\"}
        case "$reference" in
            *://* | //* | mailto:* | data:* | javascript:*) continue ;;
        esac
        path=${reference%%#*}
        path=${path%%\?*}
        if [[ -z $path ]]; then
            target=$file
        elif [[ $path == /KeyboardPassthrough/* ]]; then
            target="$site/${path#/KeyboardPassthrough/}"
        else
            target="${file%/*}/$path"
        fi
        if [[ -d $target ]]; then target="$target/index.html"; fi
        if [[ ! -f $target ]]; then
            echo "${file#"$site/"}: missing local target $reference" >&2
            failed=1
        elif [[ $reference == *#?* && $target == *.html ]]; then
            anchor=${reference#*#}
            if ! grep -Fq "id=\"$anchor\"" "$target"; then
                echo "${file#"$site/"}: missing local anchor $reference" >&2
                failed=1
            fi
        fi
    done < <(grep -Eo '(href|src)="[^"]*"' "$file")
done < <(find "$site" -name '*.html' -type f -print0)
for script in "$root"/scripts/*.sh; do bash -n "$script"; done
if [[ ${KEYPASS_CLI:-} ]]; then "$KEYPASS_CLI" config validate "$root/config/keypass.toml"; fi
exit "$failed"
