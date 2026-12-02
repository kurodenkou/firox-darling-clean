#!/usr/bin/env bash
# Build and install Dynarmic (AArch64 → x86_64 JIT) for Darling's mldr.
#
# Run this once before building Darling with -DMLDR_ARM64=ON.
# Dynarmic is built with GCC (not clang) because its bundled libstdc++
# headers don't compile cleanly under clang + CMake 4.x on Fedora.
#
# Usage:  sudo bash build-dynarmic.sh

set -euo pipefail

DYNARMIC_REPO="${DYNARMIC_REPO:-https://github.com/lioncash/dynarmic.git}"
# The commit the ARM64 JIT was built and tested with (lioncash/dynarmic's
# master, unchanged since 2024-03-03). DYNARMIC_REF (or the older
# DYNARMIC_TAG) can name another commit, tag or branch.
DYNARMIC_REF="${DYNARMIC_REF:-${DYNARMIC_TAG:-a41c380246d3d9f9874f0f792d234dc0cc17c180}}"
INSTALL_PREFIX="${INSTALL_PREFIX:-/usr/local}"
BUILD_DIR="${BUILD_DIR:-/tmp/dynarmic-build}"
DYNARMIC_BUILD_TYPE="${DYNARMIC_BUILD_TYPE:-Release}"

# --- dependencies ---------------------------------------------------------
echo "==> Checking / installing system dependencies..."
MISSING=""
for pkg in boost-devel fmt-devel xbyak-devel zydis-devel libcxx-devel; do
    if ! rpm -q "$pkg" &>/dev/null; then
        MISSING="$MISSING $pkg"
    fi
done
if [ -n "$MISSING" ]; then
    echo "    Installing:$MISSING"
    dnf install -y $MISSING
fi

# --- fetch ----------------------------------------------------------------
SRC_DIR="$BUILD_DIR/../dynarmic-src"
echo "==> Fetching Dynarmic ($DYNARMIC_REF)..."
if [ ! -d "$SRC_DIR/.git" ]; then
    # (by commit, which git clone --branch can't take; branches and tags work too)
    git init -q "$SRC_DIR"
    git -C "$SRC_DIR" fetch -q --depth=1 "$DYNARMIC_REPO" "$DYNARMIC_REF"
    git -C "$SRC_DIR" checkout -q --detach FETCH_HEAD
fi
have=$(git -C "$SRC_DIR" rev-parse HEAD)
case "$DYNARMIC_REF" in
    [0-9a-f]*)
        if [ "${#DYNARMIC_REF}" -ge 7 ] && [ "${have#"$DYNARMIC_REF"}" = "$have" ]; then
            echo "    $SRC_DIR holds $have, not $DYNARMIC_REF: remove it and run this again" >&2
            exit 1
        fi ;;
esac
echo "    Dynarmic $have"

# --- build -----------------------------------------------------------------
echo "==> Configuring Dynarmic (GCC, static, bundled deps)..."
mkdir -p "$BUILD_DIR"
cmake -S "$BUILD_DIR/../dynarmic-src" -B "$BUILD_DIR" \
    -DCMAKE_CXX_COMPILER=g++ \
    -DCMAKE_C_COMPILER=gcc \
    -DCMAKE_INSTALL_PREFIX="$INSTALL_PREFIX" \
    -DCMAKE_BUILD_TYPE="$DYNARMIC_BUILD_TYPE" \
    -DCMAKE_POLICY_VERSION_MINIMUM=3.5 \
    -DDYNARMIC_TESTS=OFF \
    -DDYNARMIC_WARNINGS_AS_ERRORS=OFF \
    -DDYNARMIC_USE_BUNDLED_EXTERNALS=ON

echo "==> Building Dynarmic..."
cmake --build "$BUILD_DIR" -j"$(nproc)"

# --- install ---------------------------------------------------------------
echo "==> Installing Dynarmic to $INSTALL_PREFIX..."
cmake --install "$BUILD_DIR"

echo ""
echo "==> Done!  Dynarmic installed to $INSTALL_PREFIX"
echo "    Libraries: $INSTALL_PREFIX/lib64/libdynarmic.a (and deps)"
echo "    Headers:   $INSTALL_PREFIX/include/dynarmic/"
echo ""
echo "    Now configure Darling with:"
echo "      cmake .. -DMLDR_ARM64=ON -DTARGET_arm64=ON -DMLDR_DYNARMIC_ROOT=\"$INSTALL_PREFIX\""
