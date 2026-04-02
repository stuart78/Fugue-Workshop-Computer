#!/bin/bash
set -e

SCRIPT_DIR="$(cd "$(dirname "$0")" && pwd)"
DEPS_DIR="$SCRIPT_DIR/deps"
TOOLCHAIN_DIR="$DEPS_DIR/arm-gnu-toolchain"

echo "=== Fugue Workshop Computer Build ==="
echo ""

# ---- 1. Check / install ARM toolchain ----
if [ -x "$TOOLCHAIN_DIR/bin/arm-none-eabi-gcc" ]; then
    echo "[1/4] ARM toolchain found at $TOOLCHAIN_DIR"
elif command -v arm-none-eabi-gcc &>/dev/null; then
    echo "[1/4] ARM toolchain found in PATH: $(arm-none-eabi-gcc --version | head -1)"
else
    echo "[1/4] Downloading ARM GNU Toolchain..."
    mkdir -p "$TOOLCHAIN_DIR"
    ARCH=$(uname -m)
    if [ "$ARCH" = "arm64" ] || [ "$ARCH" = "aarch64" ]; then
        URL="https://developer.arm.com/-/media/Files/downloads/gnu/14.2.rel1/binrel/arm-gnu-toolchain-14.2.rel1-darwin-arm64-arm-none-eabi.tar.xz"
    else
        URL="https://developer.arm.com/-/media/Files/downloads/gnu/14.2.rel1/binrel/arm-gnu-toolchain-14.2.rel1-darwin-x86_64-arm-none-eabi.tar.xz"
    fi
    curl -L -o /tmp/arm-toolchain.tar.xz "$URL"
    tar xf /tmp/arm-toolchain.tar.xz -C "$TOOLCHAIN_DIR" --strip-components=1
    rm /tmp/arm-toolchain.tar.xz
fi

# Put our toolchain first on PATH so cmake finds it
if [ -x "$TOOLCHAIN_DIR/bin/arm-none-eabi-gcc" ]; then
    export PATH="$TOOLCHAIN_DIR/bin:$PATH"
fi

echo "    Using: $(arm-none-eabi-gcc --version | head -1)"

# ---- 2. Check / install cmake ----
if ! command -v cmake &>/dev/null; then
    echo "[2/4] Installing cmake via Homebrew..."
    HOMEBREW_NO_AUTO_UPDATE=1 brew install cmake
else
    echo "[2/4] cmake found: $(cmake --version | head -1)"
fi

# ---- 3. Clone dependencies ----
mkdir -p "$DEPS_DIR"

# Pico SDK
if [ ! -d "$DEPS_DIR/pico-sdk" ]; then
    echo "[3/4] Cloning Pico SDK..."
    git clone --depth 1 https://github.com/raspberrypi/pico-sdk.git "$DEPS_DIR/pico-sdk"
    cd "$DEPS_DIR/pico-sdk"
    git submodule update --init --depth 1
    cd "$SCRIPT_DIR"
else
    echo "[3/4] Pico SDK found at $DEPS_DIR/pico-sdk"
fi

# ComputerCard (from Workshop_Computer repo)
if [ ! -f "$DEPS_DIR/ComputerCard/ComputerCard.h" ]; then
    echo "[3/4] Cloning Workshop_Computer for ComputerCard library..."
    git clone --depth 1 --filter=blob:none --sparse \
        https://github.com/TomWhitwell/Workshop_Computer.git \
        "$DEPS_DIR/Workshop_Computer"
    cd "$DEPS_DIR/Workshop_Computer"
    git sparse-checkout set "Demonstrations+HelloWorlds/PicoSDK/ComputerCard"
    cd "$SCRIPT_DIR"
    ln -sf "$DEPS_DIR/Workshop_Computer/Demonstrations+HelloWorlds/PicoSDK/ComputerCard" \
           "$DEPS_DIR/ComputerCard"
else
    echo "[3/4] ComputerCard found at $DEPS_DIR/ComputerCard"
fi

export PICO_SDK_PATH="$DEPS_DIR/pico-sdk"
export COMPUTER_CARD_PATH="$DEPS_DIR/ComputerCard"

# ---- 4. Build ----
echo "[4/4] Building..."
rm -rf "$SCRIPT_DIR/build"
mkdir -p "$SCRIPT_DIR/build"
cd "$SCRIPT_DIR/build"

cmake .. \
    -DPICO_SDK_PATH="$PICO_SDK_PATH" \
    -DCMAKE_BUILD_TYPE=Release

make -j$(sysctl -n hw.ncpu 2>/dev/null || nproc 2>/dev/null || echo 4)

echo ""
echo "=== Build complete ==="
echo "UF2 file: $SCRIPT_DIR/build/fugue.uf2"
echo "Copy this file to the Workshop Computer in BOOTSEL mode."
