#!/usr/bin/env bash
# ORION App Tester - Puts what people download into dist/: a ZIP for Windows, a tar.gz for Linux.
# Copyright (C) 2026 BlackBearReloaded
# SPDX-License-Identifier: GPL-3.0-or-later
#
#   tools/package.sh <version> <linux program> [windows program]
#
# AnyPS5 is not in them: it is another project's program under another licence, and the tester
# fetches it itself.
set -euo pipefail
version=$1
linux=$2
windows=${3:-}
work=$(mktemp -d)
trap 'rm -rf "$work"' EXIT
mkdir -p dist

# No path of the PC this was built on may be in a program: it has a person's name in it.
clean() {
    if strings -a "$1"; strings -a -el "$1"; then :; fi >"$work/strings"
    if grep -iF -e "$HOME" -e "$(id -un)" -e '/home/' -e ':\Users\' "$work/strings" | head -5 | grep .; then
        echo "$1 names the PC it was built on"
        exit 1
    fi
}

fill() { # <folder>
    mkdir -p "$1/docs/pictures" "$1/examples" "$1/third_party/stb" "$1/third_party/fonts"
    cp README.md LICENSE THIRD_PARTY_NOTICES.md "$1/"
    cp docs/TESTS.md docs/HARDWARE.md docs/AI_AGENTS.md "$1/docs/"
    cp docs/pictures/*.png "$1/docs/pictures/"
    cp -r examples/basics "$1/examples/"
    cp third_party/stb/LICENSE "$1/third_party/stb/"
    cp third_party/fonts/*-LICENSE.txt "$1/third_party/fonts/"
}

name=orion-app-tester-$version-linux-x64
fill "$work/$name"
strip -o "$work/$name/ps5test" "$linux"
chmod 755 "$work/$name/ps5test"
clean "$work/$name/ps5test"
"$work/$name/ps5test" --version | grep -qF "$version"
tar -C "$work" --owner=0 --group=0 --numeric-owner --sort=name -czf "dist/$name.tar.gz" "$name"
echo "dist/$name.tar.gz, needs glibc $(objdump -T "$work/$name/ps5test" | grep -oP 'GLIBC_\K[0-9.]+' | sort -V | tail -1)"

if [[ -n $windows ]]; then
    name=orion-app-tester-$version-windows-x64
    fill "$work/$name"
    cp "$windows" "$work/$name/ps5test.exe"
    clean "$work/$name/ps5test.exe"
    # Notepad and others on Windows show these as they should be.
    find "$work/$name" -type f ! -name '*.exe' ! -name '*.png' -exec sed -i 's/$/\r/' {} +
    rm -f "dist/$name.zip"
    (cd "$work" && zip -qrX - "$name") >"dist/$name.zip"
    echo "dist/$name.zip"
fi
(cd dist && sha256sum orion-app-tester-"$version"-* >SHA256SUMS.txt)
