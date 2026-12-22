#!/usr/bin/env bash
set -euo pipefail

if [[ "${MSYSTEM:-}" != "UCRT64" ]]; then
    echo "Please run this script from MSYS2 UCRT64."
    exit 1
fi

PREFIX=mingw-w64-ucrt-x86_64

# ============================================================
# System packages
# ============================================================

pacman -S --needed --noconfirm \
    git \
    xz \
    "${PREFIX}-toolchain" \
    "${PREFIX}-cmake" \
    "${PREFIX}-ninja" \
    "${PREFIX}-pkgconf"

# ============================================================
# Host C++ dependencies
# ============================================================

pacman -S --needed --noconfirm \
    "${PREFIX}-boost" \
    "${PREFIX}-asio"

# ============================================================
# GUI, Graphics, USB and Data
# ============================================================

pacman -S --needed --noconfirm \
    "${PREFIX}-glfw" \
    "${PREFIX}-hdf5" \
    "${PREFIX}-libusb" \
    "${PREFIX}-protobuf"

# ============================================================
# Python environment
# ============================================================

py -3 -m venv ../.venv

../.venv/Scripts/python.exe -m pip install --upgrade pip

../.venv/Scripts/python.exe -m pip install \
    Jinja2 \
    nanopb \
    grpcio-tools \
    protobuf \
    zensical

# ============================================================
# Verification
# ============================================================

echo "========================================"
echo "Development environment installed"
echo "========================================"

cmake --version
gcc --version
gdb --version
ninja --version
protoc --version

../.venv/Scripts/python.exe --version
../.venv/Scripts/python.exe -m pip list