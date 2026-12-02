#!/usr/bin/env bash
# Install the Fedora packages needed to build this fork of Darling,
# including the ARM64 JIT (mldr with -DMLDR_ARM64=ON) and Dynarmic.
#
# Run this once, before build-dynarmic.sh and before configuring Darling.
#
# Usage:  sudo bash install-prereqs.sh

set -euo pipefail

if ! command -v dnf &>/dev/null; then
    echo "This script is for Fedora (dnf). On other distributions, install" >&2
    echo "the equivalents of the packages listed in it." >&2
    exit 1
fi

# Upstream Darling's Fedora list (darling-docs, build-instructions.md).
DARLING_PKGS=(
    make cmake clang bison dbus-devel flex glibc-devel.i686 fuse-devel
    systemd-devel elfutils-libelf-devel cairo-devel freetype-devel.{x86_64,i686}
    libjpeg-turbo-devel.{x86_64,i686} fontconfig-devel.{x86_64,i686}
    libglvnd-devel.{x86_64,i686} mesa-libGL-devel.{x86_64,i686}
    mesa-libEGL-devel.{x86_64,i686} mesa-libGLU-devel.{x86_64,i686}
    libtiff-devel.{x86_64,i686} libxml2-devel libbsd-devel git git-lfs
    libXcursor-devel libXrandr-devel giflib-devel pulseaudio-libs-devel
    libxkbfile-devel openssl-devel llvm llvm-devel libcap-devel
    libavcodec-free-devel libavformat-free-devel
    vulkan-loader-devel.{x86_64,i686} gawk xz libXi-devel
)

# This fork's extras: mldr's ARM64 JIT with X11 output, Dynarmic
# (built with GCC by build-dynarmic.sh, linked against libc++), and the
# 32-bit LLVM headers (llvm-config-i386.h) for Metal's 32-bit iridium.
# fuse and xdg-user-dirs are for running Darling: fusermount opens .dmg
# files, and Darling asks xdg-user-dir where your folders are. procps-ng
# is ps and friends, for seeing what is running in the container.
# LLVM is named for both architectures: each ships its own
# llvm-config-<arch>.h, and with only "llvm-devel" next to
# "llvm-devel.i686", dnf can install the i686 one alone.
FORK_PKGS=(
    lld libX11-devel fuse xdg-user-dirs procps-ng
    llvm.x86_64 llvm-devel.x86_64 llvm-devel.i686
    gcc gcc-c++ boost-devel fmt-devel xbyak-devel zydis-devel libcxx-devel
)

echo "==> Installing Darling build prerequisites..."
dnf install -y "${DARLING_PKGS[@]}" "${FORK_PKGS[@]}"

echo ""
echo "==> Done. Next:"
echo "      sudo bash build-dynarmic.sh"
echo "      mkdir -p build && cd build"
echo "      cmake .. -DMLDR_ARM64=ON -DTARGET_arm64=ON -DCMAKE_C_COMPILER=clang -DCMAKE_CXX_COMPILER=clang++"
