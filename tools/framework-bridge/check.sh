#!/usr/bin/env bash
# Run portable callback test, then optionally the real Darling smoke test.
set -euo pipefail
cd "$(dirname "$0")"
work=$(mktemp -d)
trap 'rm -rf "$work"' EXIT
"${CC:-cc}" -std=c11 -Wall -Wextra -Werror client.c test_client.c -o "$work/test_client"
timeout 30 "$work/test_client"
echo "PASS: portable callback transport"
if [[ $# == 2 ]]; then
    python3 smoke.py "$1" "$2"
elif [[ $# != 0 ]]; then
    echo "usage: check.sh [native-MachO guest-MachO]" >&2
    exit 2
fi
