#!/usr/bin/env bash
# Run a guest from the host filesystem through an installed Darling.
set -eu

binary=$1
shift
guest_args=()
for arg; do
    if [[ $arg == /* ]]; then
        arg="/Volumes/SystemRoot$arg"
    fi
    guest_args+=("$arg")
done

# A newly started darlingserver can keep the launcher's descriptors open.
# Use files so the test harness can collect both streams when the app exits.
capture=$(mktemp -d)
trap 'rm -rf "$capture"' EXIT
status=0
"${BOXARM_DARLING_EXECUTABLE:-darling}" exec "$binary" "${guest_args[@]}"     >"$capture/stdout" 2>"$capture/stderr" || status=$?
cat "$capture/stdout"
cat "$capture/stderr" >&2
exit "$status"
