#!/usr/bin/env bash
# ORION App Tester - Finds the Windows headers and libraries of an installed Visual Studio.
# Copyright (C) 2026 BlackBearReloaded
# SPDX-License-Identifier: GPL-3.0-or-later
#
# Usage: find-windows-sdk.sh vc|kit|kit-version. Prints nothing when there is none.

set -u
shopt -s nullglob
drive=/mnt/c

# The newest set of C++ libraries that this clang is new enough for: each says in
# yvals_core.h which clang it wants at least.
find_vc() {
    local clang wanted root
    clang=$(clang -dumpversion | cut -d. -f1)
    printf '%s\n' "$drive/Program Files/Microsoft Visual Studio"/*/*/VC/Tools/MSVC/* | sort -V -r |
        while IFS= read -r root; do
            [ -f "$root/lib/x64/libcmt.lib" ] || continue
            wanted=$(grep -oE 'expected Clang [0-9]+' "$root/include/yvals_core.h" | grep -oE '[0-9]+' | head -1)
            if [ "${wanted:-0}" -le "$clang" ]; then
                printf '%s\n' "$root"
                break
            fi
        done
}

kit="$drive/Program Files (x86)/Windows Kits/10"
case "${1:-}" in
vc) find_vc ;;
kit) [ -d "$kit/Include" ] && printf '%s\n' "$kit" ;;
kit-version)
    for version in "$kit"/Include/10.*; do
        [ -f "$version/um/windows.h" ] && basename "$version"
    done | sort -V | tail -1
    ;;
*)
    echo "usage: $0 vc|kit|kit-version" >&2
    exit 2
    ;;
esac
