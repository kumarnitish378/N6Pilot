#!/usr/bin/env bash
# N6Pilot - install build prerequisites on Ubuntu (22.04 / 24.04).
#
#   Tools/environment_install/install-prereqs-ubuntu.sh
#
# Installs host g++ (SITL), the Arm GNU Toolchain (STM32N6 boards) into
# ~/.n6pilot, and the Python packages used by Tools/vision.
set -euo pipefail

ARM_VERSION="${ARM_VERSION:-15.2.rel1}"
PREFIX="${PREFIX:-$HOME/.n6pilot}"
ARCH="$(uname -m)"   # x86_64 or aarch64

sudo apt-get update
sudo apt-get install -y git python3 python3-pip python3-venv g++ curl xz-utils

ARM_NAME="arm-gnu-toolchain-${ARM_VERSION}-${ARCH}-arm-none-eabi"
ARM_DIR="$PREFIX/$ARM_NAME"
mkdir -p "$PREFIX"
if [ -x "$ARM_DIR/bin/arm-none-eabi-gcc" ]; then
    echo "Arm GNU Toolchain found: $ARM_DIR"
else
    URL="https://developer.arm.com/-/media/Files/downloads/gnu/${ARM_VERSION}/binrel/${ARM_NAME}.tar.xz"
    echo "downloading $URL ..."
    curl -fL "$URL" | tar -xJ -C "$PREFIX"
fi

LINE="export PATH=\"$ARM_DIR/bin:\$PATH\""
grep -qxF "$LINE" "$HOME/.bashrc" || echo "$LINE" >> "$HOME/.bashrc"

SCRIPT_DIR="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
python3 -m pip install --user -q -r "$SCRIPT_DIR/requirements-build.txt" -r "$SCRIPT_DIR/../vision/requirements.txt" \
    || python3 -m pip install --user --break-system-packages -q -r "$SCRIPT_DIR/requirements-build.txt" -r "$SCRIPT_DIR/../vision/requirements.txt"

echo
echo "Done. Open a new terminal (or: source ~/.bashrc), then:"
echo "  ./waf configure --board sitl && ./waf persondetect"
echo "  ./waf configure --board N6570-DK && ./waf persondetect"
