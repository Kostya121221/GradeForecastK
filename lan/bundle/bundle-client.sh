#!/usr/bin/env bash
set -euo pipefail
dir="$(mktemp -d)"
trap 'rm -rf -- "$dir"' EXIT
cd "$dir"
mkdir -p lib plugins/platforms licenses
cp /usr/local/bin/gf_client .
cp /usr/lib/x86_64-linux-gnu/qt6/plugins/platforms/libqxcb.so plugins/platforms/
printf '[Paths]\nPlugins=plugins\n' > qt.conf
{
    for binary in /usr/local/bin/gf_client /usr/lib/x86_64-linux-gnu/qt6/plugins/platforms/libqxcb.so /usr/lib/x86_64-linux-gnu/libxcb-cursor.so.0; do
        printf 'Проверка зависимостей %s\n' "$binary" >&2
        ldd "$binary" | awk '$3=="not" {print $0 > "/dev/stderr"; exit 1} $2 == "=>" && $3 ~ /^\// {print $3}'
    done
    printf '%s\n' /usr/lib/x86_64-linux-gnu/libxcb-cursor.so.0
} | sort -u > libraries
while read -r lib; do
    case "$(basename "$lib")" in
        libc.so.*|libpthread.so.*|librt.so.*|libdl.so.*|libm.so.*|libresolv.so.*|libmvec.so.*|libutil.so.*) continue ;;
    esac
    cp -L "$lib" lib/
done < libraries
for file in /usr/share/doc/*/copyright; do
    [[ -f "$file" ]] || continue
    cp -L "$file" "licenses/$(basename "$(dirname "$file")")"
done
cp -R /usr/share/common-licenses licenses/
tar -cf - lib plugins licenses gf_client qt.conf
