#!/usr/bin/env bash
# Run ARM64 VLC and Sublime through an installed Darling on a test X server.
set -euo pipefail

if [[ $# != 2 ]]; then
    echo "Usage: xvfb-run -a $0 /path/to/arm64/VLC /path/to/arm64/sublime_text" >&2
    exit 2
fi

darling=${DARLING_EXECUTABLE:-darling}
vlc=$(realpath "$1")
sublime=$(realpath "$2")
work=$(mktemp -d)
export DPREFIX="$work/vlc-prefix"
launcher=
cleanup() {
    if [[ -n $launcher ]]; then
        kill "$launcher" 2>/dev/null || true
        wait "$launcher" || true
    fi
    timeout -k 2 5 "$darling" shutdown >"$work/shutdown.log" 2>&1 || true
    echo "Smoke test logs are in $work"
}
trap cleanup EXIT

python3 - "$work/input.wav" <<'PY'
import math
import struct
import sys
import wave

with wave.open(sys.argv[1], "wb") as audio:
    audio.setparams((1, 2, 22050, 0, "NONE", "not compressed"))
    audio.writeframes(b"".join(
        struct.pack("<h", int(8000 * math.sin(i * math.tau * 440 / 22050)))
        for i in range(22050 * 3)
    ))
PY

vlc_status=0
timeout -k 5 45 "$darling" exec "$vlc" -I dummy \
    "/Volumes/SystemRoot$work/input.wav" \
    --sout "#transcode{acodec=s16l,samplerate=44100,channels=2}:std{access=file,mux=wav,dst=/Volumes/SystemRoot$work/output.wav}" \
    vlc://quit >"$work/vlc.log" 2>&1 || vlc_status=$?

if ((vlc_status == 0)); then
    python3 - "$work/output.wav" <<'PY' || vlc_status=$?
import sys
import wave

with wave.open(sys.argv[1], "rb") as audio:
    if (audio.getnchannels(), audio.getsampwidth(), audio.getframerate()) != (2, 2, 44100):
        raise SystemExit("VLC returned unexpected PCM parameters")
    if audio.getnframes() < 44100 * 2:
        raise SystemExit("VLC returned incomplete audio")
PY
fi

timeout -k 2 5 "$darling" shutdown >"$work/vlc-shutdown.log" 2>&1 || true
export DPREFIX="$work/sublime-prefix"
if [[ ${SUBLIME_SOFTWARE_RENDERING:-0} == 1 ]]; then
    timeout -k 2 12 "$darling" shell /usr/bin/true >"$work/sublime-initialize.log" 2>&1
    settings="$DPREFIX/Users/$(id -un)/Library/Application Support/Sublime Text/Packages/User"
    mkdir -p "$settings"
    printf '%s\n' '{"hardware_acceleration": "none"}' >"$settings/Preferences.sublime-settings"
fi
timeout -k 5 35 "$darling" exec "$sublime" --new-window >"$work/sublime.log" 2>&1 &
launcher=$!
window_status=1
for ((poll=0; poll<30; ++poll)); do
    windows=$(xwininfo -root -tree)
    window=$(awk '/\("sublime_text" "sublime_text"\)/ && /[1-9][0-9]+x[1-9][0-9]+/ { print $1; exit }' <<<"$windows")
    if [[ -n $window ]] && xwininfo -id "$window" 2>/dev/null | grep -q 'Map State: IsViewable'; then
        window_status=0
        break
    fi
    kill -0 "$launcher" 2>/dev/null || break
    sleep 1
done
printf 'VLC status %s\nSublime window status %s\n' "$vlc_status" "$window_status"
exit $((vlc_status != 0 || window_status != 0))
