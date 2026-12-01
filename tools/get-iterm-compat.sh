#!/usr/bin/env bash
# get-iterm-compat.sh: download the iTerm2 releases Firox's Darling is tested
# against, into build/iterm-compat/<version>/iTerm.app (as before; build/ is
# not tracked by git).
#
#   tools/get-iterm-compat.sh [VERSION...]    default: all of them
#
# Each download is checked: the iTerm2 program inside must have the SHA-256
# below, which is the one the tests were run with.
set -euo pipefail

declare -A SHA256=(
    [3_2_9]=4739aed3ad47767b3c620ca0d86d7cc52774a9feab0468ba6116b83fadea74d3
    [3_3_12]=359c9c503a09c95bdbf28852c4241da977040c3a37aaca4de49aa006a4bedae0
    [3_4_23]=3f259f726b118f5b9b1a140e99f73bc8fc3dacdf10a45d94912e7ed523f7bdc3
    [3_5_14]=9881794a9abe59e6031c0c7fd90f640770d515431375135993847d10f774cf54
    [3_6_11]=42824bb06b3106f5cdc8a831848a0fd0cd58da8938435035a053bcab5a83d240
)
top=$(git rev-parse --show-toplevel 2>/dev/null || pwd)
dest="$top/build/iterm-compat"
versions=("$@")
[ ${#versions[@]} -gt 0 ] || versions=(3_2_9 3_3_12 3_4_23 3_5_14 3_6_11)

for v in "${versions[@]}"; do
    want=${SHA256[$v]:-}
    [ -n "$want" ] || { echo "Unknown version $v (known: ${!SHA256[*]})" >&2; exit 2; }
    app="$dest/$v/iTerm.app"
    if [ -f "$app/Contents/MacOS/iTerm2" ] && echo "$want  $app/Contents/MacOS/iTerm2" | sha256sum -c --quiet - 2>/dev/null; then
        echo "iTerm2 ${v//_/.}: already there"
        continue
    fi
    tmp=$(mktemp -d)
    echo "iTerm2 ${v//_/.}: downloading..."
    curl -fL --progress-bar -o "$tmp/iTerm2.zip" "https://iterm2.com/downloads/stable/iTerm2-$v.zip"
    python3 -I -c 'import sys, zipfile
z = zipfile.ZipFile(sys.argv[1])
for i in z.infolist():                     # (keep symlinks and the executable bits)
    path = z.extract(i, sys.argv[2])
    mode = (i.external_attr >> 16) & 0o170777
    if (mode & 0o170000) == 0o120000:
        import os; target = open(path).read(); os.remove(path); os.symlink(target, path)
    elif mode & 0o777:
        import os; os.chmod(path, mode & 0o777)' "$tmp/iTerm2.zip" "$tmp/x"
    got=$(sha256sum "$tmp/x/iTerm.app/Contents/MacOS/iTerm2" | cut -d' ' -f1)
    if [ "$got" != "$want" ]; then
        echo "iTerm2 ${v//_/.}: the download doesn't match (got $got): not installing it" >&2
        rm -rf "$tmp"; exit 1
    fi
    rm -rf "$dest/$v"; mkdir -p "$dest/$v"
    mv "$tmp/x/iTerm.app" "$app"
    rm -rf "$tmp"
    echo "iTerm2 ${v//_/.}: $app"
done
