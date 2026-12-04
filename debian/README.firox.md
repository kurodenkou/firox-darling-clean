# Build Firox Darling .deb packages

Target: Debian 13 (Trixie) on amd64. Install the host tools once:

```sh
sudo apt-get update
sudo apt-get install curl git git-lfs podman uidmap
curl -fLo build-debian13.sh https://raw.githubusercontent.com/kurodenkou/firox-darling-clean/packaging/fedora-45/debian/build-debian13.sh
bash build-debian13.sh
```

Run the script as a regular user with rootless Podman, not with sudo. It fetches
a fresh source checkout, initializes the submodules, applies the Firox patches,
and builds the Debian package set inside a Debian 13 container. It enables
both native x86-64 and emulated Apple Silicon guest apps. Legacy i386 guest
slices are disabled in this build; this does not affect the amd64 package
architecture or ARM64 guest support.

Each run writes a `build.log` and, on success, a `DEBS/` directory beneath
`./firox-deb-output/`. Pass a directory to override the output location.
By default the script uses one compile job per available processor. Use
`JOBS=2 bash build-debian13.sh` to reduce parallelism. Failed runs keep the
build tree for troubleshooting, so use a local filesystem with ample space.
The script inspects package metadata but does not install or runtime-test
Darling. GitHub Actions is not used.
