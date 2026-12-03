#!/bin/sh
# run_test.sh <boxarm> <expected-exit> <expected-stdout (printf %b escapes)> <guest> [args...]
set -u
boxarm=$1 want_rc=$2 want_out=$3
shift 3

out=$("$boxarm" "$@")
rc=$?
want=$(printf '%b' "$want_out")

status=0
if [ "$rc" != "$want_rc" ]; then
    echo "exit status: got $rc, want $want_rc"
    status=1
fi
if [ "$out" != "$want" ]; then
    echo "stdout mismatch"
    echo "--- want"; printf '%s\n' "$want"
    echo "--- got"; printf '%s\n' "$out"
    status=1
fi
[ $status = 0 ] && printf '%s\n' "$out"
exit $status
