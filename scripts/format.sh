#!/bin/bash
# SPDX-License-Identifier: GPL-3.0-or-later
# Format our C/C++ with clang-format and our Python with Black (versions: requirements-dev.txt).
#   scripts/format.sh           rewrite the files in place
#   scripts/format.sh --check   only list the files that are not formatted; exit 1 if there are any
set -euo pipefail
ROOT=$(cd "$(dirname "$0")/.." && pwd)
cd "$ROOT"

CLANG_FORMAT=${CLANG_FORMAT:-.venv/bin/clang-format}
BLACK=${BLACK:-.venv/bin/black}
for tool in "$CLANG_FORMAT" "$BLACK"; do
    command -v "$tool" >/dev/null || {
        echo "$tool not found. Install the formatters: python3 -m venv .venv && .venv/bin/pip install -r requirements-dev.txt" >&2
        exit 1
    }
done

c_files=()
while IFS= read -r f; do c_files+=("$f"); done < <(
    find src entry reader tests tools -type f \( -name '*.c' -o -name '*.cpp' -o -name '*.h' -o -name '*.inl' \) | sort)
py_files=(nbt-ssh/tests/fake-docker)
while IFS= read -r f; do py_files+=("$f"); done < <(
    find entry install nbt-ssh reader scripts tests tools -type f -name '*.py' | sort)

if [ "${1:-}" = "--check" ]; then
    rc=0
    "$CLANG_FORMAT" --dry-run --Werror "${c_files[@]}" 2>/dev/null || {
        rc=1
        for f in "${c_files[@]}"; do
            "$CLANG_FORMAT" --dry-run --Werror "$f" 2>/dev/null || echo "not formatted: $f"
        done
    }
    "$BLACK" --check --quiet "${py_files[@]}" || rc=1
    exit $rc
fi
"$CLANG_FORMAT" -i "${c_files[@]}"
"$BLACK" --quiet "${py_files[@]}"
echo "formatted ${#c_files[@]} C/C++ and ${#py_files[@]} Python files"
