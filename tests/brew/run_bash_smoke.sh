#!/bin/sh
# run_bash_smoke.sh <boxarm> <arm64 bash> <dir with bash_smoke.sh/.expected>
out=$("$1" "$2" "$3/bash_smoke.sh" 2>&1)
rc=$?
if [ "$out" != "$(cat "$3/bash_smoke.expected")" ]; then
    echo "output differs (rc=$rc):"
    printf '%s\n' "$out" | diff "$3/bash_smoke.expected" - || true
    exit 1
fi
exit $rc
