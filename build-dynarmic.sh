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
DYNARMIC_TAG="${DYNARMIC_TAG:-master}"
INSTALL_PREFIX="${INSTALL_PREFIX:-/usr/local}"
BUILD_DIR="${BUILD_DIR:-/tmp/dynarmic-build}"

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
echo "==> Fetching Dynarmic ($DYNARMIC_TAG)..."
if [ -d "$BUILD_DIR/../dynarmic-src" ]; then
    echo "    Source already present at $BUILD_DIR/../dynarmic-src"
else
    git clone --depth=1 --branch "$DYNARMIC_TAG" "$DYNARMIC_REPO" "$BUILD_DIR/../dynarmic-src"
fi

# --- build -----------------------------------------------------------------
echo "==> Configuring Dynarmic (GCC, static, bundled deps)..."
mkdir -p "$BUILD_DIR"
cmake -S "$BUILD_DIR/../dynarmic-src" -B "$BUILD_DIR" \
    -DCMAKE_CXX_COMPILER=g++ \
    -DCMAKE_C_COMPILER=gcc \
    -DCMAKE_INSTALL_PREFIX="$INSTALL_PREFIX" \
    -DCMAKE_POLICY_VERSION_MINIMUM=3.5 \
    -DDYNARMIC_TESTS=OFF \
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
echo "      cmake .. -DMLDR_ARM64=ON"