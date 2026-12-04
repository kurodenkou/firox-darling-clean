#!/usr/bin/env bash
set -euo pipefail
cd /build/source
[[ $(dpkg --print-architecture) == amd64 ]]
git config --global --add safe.directory /build/source

commit=$(git rev-parse --short=12 HEAD)
timestamp=$(git show -s --format=%ct HEAD)
date_stamp=$(date -u -d "@$timestamp" +%Y%m%d%H%M%S)
release_date=$(LC_ALL=C date -u -R -d "@$timestamp")
version="0.1.${date_stamp}+git${commit}~deb13"
cat > debian/changelog <<EOF
darling ($version) trixie; urgency=medium

  * Local Firox Darling build from commit $commit.

 -- Firox Darling <noreply@darlinghq.org>  $release_date
EOF

printf '\n==> Check Debian build dependencies\n'
dpkg-checkbuilddeps
printf '\n==> Compile and package Darling\n'
dpkg-buildpackage -b -us -uc

printf '\n==> Inspect generated Debian packages\n'
cd /build
shopt -s nullglob
packages=(./*.deb)
cli=(./darling-cli_*_amd64.deb)
core=(./darling-core_*_amd64.deb)
if (( ${#cli[@]} != 1 || ${#core[@]} != 1 )); then
  echo 'Expected exactly one darling-cli and darling-core amd64 package.' >&2
  exit 1
fi
for package in "${packages[@]}"; do
  dpkg-deb --field "$package" Package Version Architecture
done
mkdir DEBS
mv -- "${packages[@]}" DEBS/
