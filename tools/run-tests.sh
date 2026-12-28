#!/usr/bin/env bash
# ORION App Tester - Runs the test program in several parts at the same time.
# Copyright (C) 2026 BlackBearReloaded
# SPDX-License-Identifier: GPL-3.0-or-later
#
#   tools/run-tests.sh <test program> <parts> [part of a test's name]
#
# A Windows program is run from Windows' folder for temporary files: started from a folder of
# WSL it works, but every helper process it starts is read through WSL again.
set -u
program=$1
parts=$2
only=${3:-}
work=$(mktemp -d)
trap 'rm -rf "$work" "${copy:-}"' EXIT
if [[ $program == *.exe ]]; then
    temp=$(wslpath "$(cmd.exe /c 'echo %TEMP%' 2>/dev/null | tr -d '\r')")
    copy=$(mktemp -d "$temp/ps5test-XXXXXX") || exit 1
    cp "$program" "$copy/" && program=$copy/$(basename "$program")
    cd "$copy" || exit 1
fi
[[ $program == /* ]] || program=./$program
running=()
for ((part = 1; part <= parts; ++part)); do
    "$program" ${only:+"$only"} --part "$part/$parts" >"$work/$part" 2>&1 &
    running+=($!)
done
failed=0
for ((part = 1; part <= parts; ++part)); do
    wait "${running[part - 1]}"
    code=$?
    # A part without a test in it is no failure, as long as another one has some.
    if [[ $code -ne 0 ]] && ! grep -q '^0 of 0 tests' "$work/$part"; then
        failed=1
        [[ $code -gt 1 ]] && echo "part $part of $parts ended with code $code"
    fi
    tr -d '\r' <"$work/$part" | grep -v '^0 of 0 tests'
done
if ! grep -q 'tests passed' "$work"/* || ! grep -qv '^0 of 0' <(grep -h 'tests passed' "$work"/*); then
    echo "there is no such test"
    failed=1
fi
exit "$failed"
