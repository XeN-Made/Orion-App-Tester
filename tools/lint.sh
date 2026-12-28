#!/usr/bin/env bash
# ORION App Tester - Checks the code: format, file headers, static analysis.
# Copyright (C) 2026 BlackBearReloaded
# SPDX-License-Identifier: GPL-3.0-or-later
#
#   tools/lint.sh <files...>
set -u
failed=0
format=$(command -v clang-format-18 || command -v clang-format)
tidy=$(command -v clang-tidy-18 || command -v clang-tidy)
if [[ -z $format || -z $tidy ]]; then
    echo "clang-format and clang-tidy are needed (packages clang-format-18 and clang-tidy-18)"
    exit 2
fi
"$format" --dry-run -Werror "$@" 2>&1 | grep -E 'error:' | cut -d: -f1 | sort | uniq -c | sed 's/^/format (make format): /'
[[ ${PIPESTATUS[0]} -eq 0 ]] || failed=1
for file in "$@"; do
    mapfile -t head < <(head -n 3 "$file")
    if [[ ${head[0]} != "// ORION App Tester - "*. || ${head[1]} != "// Copyright (C) 2026 BlackBearReloaded" ||
        ${head[2]} != "// SPDX-License-Identifier: GPL-3.0-or-later" ]]; then
        echo "$file: the first three lines are not the file header"
        failed=1
    fi
done
sources=()
for file in "$@"; do
    [[ $file == *.cpp ]] && sources+=("$file")
done
printf '%s\n' "${sources[@]}" |
    xargs -P "$(nproc)" -I{} "$tidy" --quiet --warnings-as-errors='*' {} -- \
        -std=c++20 -Isrc -Itests -isystem third_party -DPS5TEST_VERSION='"lint"' -pthread 2>/dev/null
[[ ${PIPESTATUS[1]} -eq 0 ]] || failed=1
[[ $failed -eq 0 ]] && echo "lint: all good"
exit "$failed"
