# Build Fedora 45 RPMs on a server

Use an x86_64 Fedora server with rootless Podman. Install the tools once:

```sh
sudo dnf install git git-lfs podman
```

Then download and run the standalone entry point **as your regular user**:

```sh
curl -fLo build-fedora45.sh https://raw.githubusercontent.com/kurodenkou/firox-darling-clean/packaging/fedora-45/rpm/build-fedora45.sh
bash build-fedora45.sh
```

The script fetches a fresh copy of `packaging/fedora-45`, including submodules,
applies the fork patches and uses the Fedora 45 image to build the x86_64 RPMs
with ARM64 guest support. Podman isolates build dependencies and the locally
built Mach-O dependency generator from the server. Network access and ample
local disk space for the checkout, image and build tree are required.

Give the script an output directory as its first argument, or leave it blank
for `./firox-rpm-output`. Each run has a new subdirectory containing
`build.log` and, on success, `RPMS/`. If a build fails, the log and work tree
are retained. The work tree may be large; delete it once you no longer need it.
Use `JOBS=2 bash build-fedora45.sh /path/to/output` on a memory-constrained
server. Without `JOBS`, the script uses one compile job per available processor.

The local build queries the generated RPM headers. It does not install or
runtime-test Darling on the build server.
