# Darling

> **Project discontinued.** Firox Linux has discontinued Darling integration, and this fork is no longer maintained. The source and releases remain available for reference. [Read the announcement](https://firoxlinux.com/news.html#2026-12-12).

## About this fork

This is Firox's Darling: upstream [Darling](https://github.com/darlinghq/darling)
plus support for ARM64 (Apple Silicon) apps on x86-64 hosts, through a JIT
built on [Dynarmic](https://github.com/lioncash/dynarmic), and fixes for apps
such as Sublime Text, iTerm2 and VLC.

The submodules in `src/external` are upstream's; this fork's changes to them
are in `patches/`. To get the source and build it:

```sh
git clone https://github.com/kurodenkou/firox-darling-clean.git darling
cd darling
git submodule update --init --recursive
tools/firox-patches apply
sudo bash install-prereqs.sh     # Fedora build dependencies (dnf)
```

Then build as described in Darling's build instructions below, configuring
with clang and both ARM64 options:

```sh
mkdir build && cd build
cmake .. -DMLDR_ARM64=ON -DTARGET_arm64=ON \
    -DCMAKE_C_COMPILER=clang -DCMAKE_CXX_COMPILER=clang++
```

`MLDR_ARM64` links the CPU core from `src/boxarm` and its pinned Dynarmic into mldr.
`TARGET_arm64` adds ARM64 slices to
Darling's own libraries, including dyld, which ARM64 apps need ("No
supported architecture found in fat binary" without it). `make install` adds
those ARM64 builds to the installed files as arm64 slices (see
`src/arm64-slices`), so ARM64 apps need no runtime folder. To build without
ARM64 support and Dynarmic, leave both out and set `-DMLDR_ARM64=OFF`.
`patches/README.md` explains working on the patched submodules. The packages
under upstream's releases, mentioned below, don't include this fork's changes.

Build and test the standalone BoxArm runner from the same source tree:

```sh
cmake -S src/boxarm -B build-boxarm
cmake --build build-boxarm
ctest --test-dir build-boxarm --output-on-failure
```

A Darling development build can use a separate BoxArm checkout via
`-DBOXARM_SOURCE_DIR=/path/to/boxarm`.

The ARM64 build requires CMake 3.16 or newer. With an installed build and
ARM64 copies of VLC and Sublime Text, run the app checks with an X server.

```sh
SUBLIME_SOFTWARE_RENDERING=1 xvfb-run -a tools/arm64-app-smoke.sh \
    /path/to/VLC /path/to/sublime_text
```

The smoke test uses fresh Darling prefixes and enables software rendering in
the Sublime test prefix when requested. To repeat the ARM64 run with memory
callbacks, set `BOXARM_NO_FASTMEM=1`. Use a thin ARM64 Sublime executable
to exercise BoxArm on x86-64 hosts. Darling normally selects the native
x86-64 slice from a universal Sublime executable on those hosts.

For ARM64 VLC on X11, use `--vout=macosx` in the app's Arguments setting
if the default OpenGL layer output displays only a thin strip. This output
was verified with a moving raw I420 test pattern.

Native Intel macOS apps can select the Wayland backend with
`DARLING_APPKIT_BACKEND=wayland` in the app environment. The container needs
access to the compositor socket and the app needs `WAYLAND_DISPLAY` and
`XDG_RUNTIME_DIR`. ARM64 apps under BoxArm use the X11 backend.

Set `DARLING_APPLE_WEBKIT=1` when running `rpm/build-fedora45.sh` to build the
optional `darling-webkit` RPM from upstream's Apple WebKit sources. This
build also uses upstream JavaScriptCore, ICU 78, and libc++ 19. The standard Fedora
build uses Firox's WebKitGTK backend.

The rest of this README is upstream's.

![Darling logo](https://darlinghq.org/img/darling250.png)

Darling is a runtime environment for macOS applications.

Please note that most GUI applications will not run at the moment.

## Download

Packages for some distributions are available for download
under [releases](https://github.com/darlinghq/darling/releases).

## Build Instructions

For build instructions, visit [Darling Docs](https://docs.darlinghq.org/build-instructions.html).

The graphical WebKit framework requires the WebKitGTK 4.1 runtime
(`libwebkit2gtk-4.1.so.0`) in the Linux environment that runs Darling.
Install `webkit2gtk4.1` on Fedora or `libwebkit2gtk-4.1-0` on Debian.

### Prefixes

Darling has support for DPREFIXes, which are very similar to WINEPREFIXes. They are virtual “chroot” environments with an macOS-like filesystem structure, where you can install software safely. The default DPREFIX location is `~/.darling`, but this can be changed by exporting an identically named environment variable. A prefix is automatically created and initialized on first use.

Please note that we use `overlayfs` for creating prefixes, and so we cannot support putting prefix on a filesystem like NFS or eCryptfs. In particular, the default prefix location won't work if you have an encrypted home directory.

### Hello world

Let's start with a Hello world:

````
$ darling shell echo Hello world
Hello world
````

Congratulations, you have printed Hello world through Darling's OS X system call emulation and runtime libraries.

### Installing software

You can install `.pkg` packages with the installer tool available inside shell. It is a somewhat limited cousin of OS X's installer:

````
$ darling shell
Darling [~]$ installer -pkg mc-4.8.7-0.pkg -target /
````

The Midnight Commander package from the above example is [available for download](https://darling-misc.s3.eu-central-1.amazonaws.com/mc-4.8.7-0.pkg).

You can uninstall and list packages with the `uninstaller` command.

### Working with DMG images

DMG images can be attached and detached from inside `darling shell` with `hdiutil`. This is how you can install Xcode along with its toolchain and SDKs (note that Xcode itself doesn't run yet):

````
Darling [~]$ hdiutil attach Xcode_7.2.dmg
/Volumes/Xcode_7.2
Darling [~]$ cp -r /Volumes/Xcode_7.2/Xcode.app /Applications
Darling [~]$ export SDKROOT=/Applications/Xcode.app/Contents/Developer/Platforms/MacOSX.platform/Developer/SDKs/MacOSX10.11.sdk
Darling [~]$ echo 'void main() { puts("Hello world"); }' > helloworld.c
Darling [~]$ /Applications/Xcode.app/Contents/Developer/Toolchains/XcodeDefault.xctoolchain/usr/bin/clang helloworld.c -o helloworld
Darling [~]$ ./helloworld
Hello world
````

Congratulations, you have just compiled and run your own Hello world application with Apple's toolchain.

### Working with XIP archives

Xcode is now distributed in `.xip` files. These can be installed using `unxip`:

```
cd /Applications
unxip Xcode_11.3.xip
```
