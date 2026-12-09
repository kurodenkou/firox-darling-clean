#!/usr/bin/env bash
# Run as a regular user on an x86_64 Fedora server.
set -euo pipefail

usage() {
  cat <<'EOF'
Usage: bash build-fedora45.sh [OUTPUT_DIR]
Build Firox Darling x86_64 RPMs with ARM64 guest support in rootless Podman.
Prerequisites: sudo dnf install git git-lfs podman
Run as a regular user, not with sudo. Requires network access and a local
filesystem with space for a recursive checkout, container image and build tree.

OUTPUT_DIR defaults to ./firox-rpm-output. Each run gets its own directory
with build.log and, on success, RPMS/. Set JOBS to limit compile parallelism
(default: all processors reported by nproc). Set DARLING_SOURCE_BRANCH to
select a remote branch (default: main). Set DARLING_APPLE_WEBKIT=1 to
build the Apple WebKit package and its JavaScriptCore.
The terminal shows build phases and CMake percentages. See build.log for
compiler output and diagnostics.
EOF
}

die() { printf 'error: %s\n' "$*" >&2; exit 1; }
case "${1:-}" in
  -h|--help) usage; exit 0 ;;
  -*) usage >&2; exit 2 ;;
esac
(( $# <= 1 )) || { usage >&2; exit 2; }
[[ $EUID -ne 0 ]] || die 'Run this script as a regular user, without sudo.'
[[ $(uname -m) == x86_64 ]] || die 'This build targets an x86_64 host.'
for cmd in git podman; do
  command -v "$cmd" >/dev/null || die "Missing $cmd. Run: sudo dnf install git git-lfs podman"
done
git lfs version >/dev/null 2>&1 || die 'Missing Git LFS. Run: sudo dnf install git-lfs'

apple_webkit=${DARLING_APPLE_WEBKIT:-0}
[[ $apple_webkit == 0 || $apple_webkit == 1 ]] || die 'DARLING_APPLE_WEBKIT must be 0 or 1.'

if [[ -n ${JOBS:-} ]]; then
  [[ $JOBS =~ ^[1-9][0-9]*$ ]] || die 'JOBS must be a positive integer.'
  jobs=$JOBS
else
  jobs=$(nproc)
fi

out=${1:-./firox-rpm-output}
mkdir -p -- "$out"
out=$(cd -- "$out" && pwd -P)
[[ $out != *:* ]] || die "OUTPUT_DIR must not contain ':' (Podman volume syntax)."
run_dir=$(mktemp -d -- "$out/fedora45-$(date -u +%Y%m%dT%H%M%SZ)-XXXXXX")
work="$run_dir/work"
src="$work/source"
topdir="$work/rpmbuild"
log="$run_dir/build.log"
mkdir -p -- "$topdir"

phase() { printf '\n==> %s\n' "$*"; }
build() {
  phase 'Check rootless Podman'
  podman info >/dev/null

  phase 'Check out requested source branch and submodules'
  GIT_LFS_SKIP_SMUDGE=1 git clone --single-branch --branch "${DARLING_SOURCE_BRANCH:-main}" \
    https://github.com/kurodenkou/firox-darling-clean.git "$src"
  (
    cd -- "$src"
    git lfs install --local
    git lfs pull
    git submodule update --init --recursive
    git -C src/external/swift lfs pull
    if [[ $apple_webkit == 1 ]]; then
      git -C src/external/webkit-runtime/icu lfs pull --include=darling/data/icudt78l.dat.xz
    fi
    printf 'Source commit: '
    git rev-parse HEAD
    bash tools/firox-patches apply
  )

  phase 'Build the Fedora 45 container image'
  podman build --pull=newer --iidfile "$work/image-id" \
    --build-arg OS=docker.io/library/fedora:45 \
    --build-arg "DARLING_APPLE_WEBKIT=$apple_webkit" \
    -f "$src/rpm/Dockerfile" "$src/rpm"

  phase "Build and inspect the RPMs ($jobs compiler jobs)"
  podman run --rm --userns=host --user 0:0 \
    --env "DARLING_BUILD_JOBS=$jobs" \
    --env "DARLING_APPLE_WEBKIT=$apple_webkit" \
    --volume "$src:/src:ro,Z" \
    --volume "$topdir:/root/rpmbuild:rw,Z" \
    "$(<"$work/image-id")" bash -ec '
      bash /src/rpm/build.bsh
      shopt -s nullglob
      rpms=(/root/rpmbuild/RPMS/*/*.rpm)
      cores=(/root/rpmbuild/RPMS/x86_64/darling-core-*.fc45.x86_64.rpm)
      clis=(/root/rpmbuild/RPMS/x86_64/darling-cli-[0-9]*.fc45.x86_64.rpm)
      if (( ${#cores[@]} == 0 || ${#clis[@]} == 0 )); then
        echo "Expected Fedora 45 darling-core and darling-cli RPMs were not produced." >&2
        exit 1
      fi
      rpm --nosignature -qp --qf "%{NAME} %{VERSION}-%{RELEASE} %{ARCH}\n" "${rpms[@]}"
    '

  mv -- "$topdir/RPMS" "$run_dir/RPMS"
}

show_progress() {
  local interactive=0
  if [[ -t 1 && ${TERM:-dumb} != dumb ]]; then
    interactive=1
  fi

  awk -v interactive="$interactive" '
    function clear_progress() {
      if (active) {
        printf "\r\033[K"
        active = 0
      }
    }
    /^==> / {
      clear_progress()
      print
      percent = ""
      last_percent = ""
      last_tick = -1
      fflush()
      next
    }
    match($0, /^\[[[:space:]]*[0-9]+%\]/) {
      percent = substr($0, 2, RLENGTH - 2)
      sub(/^[[:space:]]+/, "", percent)
    }
    percent != "" {
      if (interactive) {
        tick = systime()
        if (percent != last_percent || tick != last_tick) {
          frame = substr("/-\\|", (frames++ % 4) + 1, 1)
          printf "\r\033[K%s Building %s", frame, percent
          active = 1
          last_tick = tick
        }
      } else if (percent != last_percent) {
        print "Building " percent
      }
      last_percent = percent
      fflush()
    }
    END {
      clear_progress()
      fflush()
    }
  '
}

# pipefail preserves build and log-write failures through the progress filter.
printf 'Full build log: %s\n' "$log"
set +e
( set -e; build ) 2>&1 | tee "$log" | show_progress
rc=$?
set -e
if (( rc != 0 )); then
  printf '\nBuild failed (exit %s). Log: %s\nWork tree: %s\n' "$rc" "$log" "$work" >&2
  exit "$rc"
fi
rm -rf -- "$work"
printf '\nRPMs: %s/RPMS\n' "$run_dir"
