#!/usr/bin/env bash
# Run as a regular user on an x86_64 Debian server.
set -euo pipefail

usage() {
  cat <<'EOF'
Usage: bash build-debian13.sh [OUTPUT_DIR]
Build Firox Darling amd64 Debian 13 packages with ARM64 guest support in rootless Podman.
Prerequisites: sudo apt-get install git git-lfs podman
Run as a regular user, not with sudo. Requires network access and a local
filesystem with space for a recursive checkout, container image and build tree.

OUTPUT_DIR defaults to ./firox-deb-output. Each run gets its own directory
with build.log and, on success, DEBS/. Set JOBS to limit compile parallelism
(default: up to 4, capped by the available CPU count).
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
  command -v "$cmd" >/dev/null || die "Missing $cmd. Run: sudo apt-get install git git-lfs podman"
done
git lfs version >/dev/null 2>&1 || die 'Missing Git LFS. Run: sudo apt-get install git-lfs'

if [[ -n ${JOBS:-} ]]; then
  [[ $JOBS =~ ^[1-9][0-9]*$ ]] || die 'JOBS must be a positive integer.'
  jobs=$JOBS
else
  jobs=$(nproc)
  if (( jobs > 4 )); then jobs=4; fi
fi

out=${1:-./firox-deb-output}
mkdir -p -- "$out"
out=$(cd -- "$out" && pwd -P)
[[ $out != *:* ]] || die "OUTPUT_DIR must not contain ':' (Podman volume syntax)."
run_dir=$(mktemp -d -- "$out/debian13-$(date -u +%Y%m%dT%H%M%SZ)-XXXXXX")
work="$run_dir/work"
src="$work/source"
context="$work/context"
log="$run_dir/build.log"
mkdir -p -- "$context"

phase() { printf '\n==> %s\n' "$*"; }
build() {
  phase 'Check rootless Podman'
  podman info >/dev/null

  phase 'Check out packaging/fedora-45 and submodules'
  GIT_LFS_SKIP_SMUDGE=1 git clone --single-branch --branch packaging/fedora-45 \
    https://github.com/kurodenkou/firox-darling-clean.git "$src"
  (
    cd -- "$src"
    git lfs install --local
    git lfs pull
    git submodule update --init --recursive
    printf 'Source commit: '
    git rev-parse HEAD
    bash tools/firox-patches apply
  )

  phase 'Build the Debian 13 container image'
  cp -- "$src/debian/control" "$src/debian/Containerfile.firox" "$context/"
  podman build --pull=newer --iidfile "$work/image-id" \
    -f "$context/Containerfile.firox" "$context"

  phase "Build and inspect the Debian packages ($jobs compiler jobs)"
  podman run --rm --userns=host --user 0:0 \
    --env "DEB_BUILD_OPTIONS=parallel=$jobs noautodbgsym" \
    --volume "$work:/build:rw,Z" \
    "$(<"$work/image-id")" bash /build/source/debian/build-in-container.bash

  mv -- "$work/DEBS" "$run_dir/DEBS"
  printf '\nPackages: %s/DEBS\nLog:      %s\n' "$run_dir" "$log"
}

# Keep failures visible to callers even though the output is piped through tee.
# The subshell runs independently of the status check, with errexit enabled.
set +e
( set -e; build ) 2>&1 | tee "$log"
rc=$?
set -e
if (( rc != 0 )); then
  printf '\nBuild failed (exit %s). Log: %s\nWork tree: %s\n' "$rc" "$log" "$work" >&2
  exit "$rc"
fi
rm -rf -- "$work"
