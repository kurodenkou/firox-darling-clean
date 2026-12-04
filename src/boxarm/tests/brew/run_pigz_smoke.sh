#!/bin/sh
# run_pigz_smoke.sh <boxarm> <arm64 pigz> <scratch dir>
# Multithreaded compression with the arm64 pigz, checked by the host's gzip,
# and back through pigz's own (callback-driven) decompressor.
set -e
box=$1 pigz=$2 dir=$3
mkdir -p "$dir"
in=$dir/pigz_in
i=0
: > "$in"
while [ $i -lt 4000 ]; do echo "line $i of the boxARM pigz smoke test $((i * 7919 % 1000))"; i=$((i + 1)); done >> "$in"
for p in 1 4 16; do
    "$box" "$pigz" -p $p -b 32 -c "$in" > "$dir/pigz_out.gz"
    gzip -dc "$dir/pigz_out.gz" | cmp - "$in"
    "$box" "$pigz" -d -c "$dir/pigz_out.gz" | cmp - "$in"
done
"$box" "$pigz" -t "$dir/pigz_out.gz"
echo "pigz ok"
