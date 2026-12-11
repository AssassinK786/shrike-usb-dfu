#!/usr/bin/env bash
# Host tests, then the firmware: build/shrike-usb-dfu.uf2.
# Needs cmake, a host C compiler, arm-none-eabi-gcc, git. pico-sdk and TinyUSB
# are cloned (pinned tags) into ${PICO_DIR:-~/tools/pico} if missing.
#   scripts/build.sh [version]
set -euo pipefail
cd "$(dirname "$0")/.."
version="${1:-local}"
pico="${PICO_DIR:-$HOME/tools/pico}"
mkdir -p "$pico"
[[ -d $pico/pico-sdk ]] || git clone --depth 1 --branch 2.3.1 https://github.com/raspberrypi/pico-sdk.git "$pico/pico-sdk"
[[ -d $pico/tinyusb ]] || git clone --depth 1 --branch 0.21.0 https://github.com/hathach/tinyusb.git "$pico/tinyusb"
export PICO_SDK_PATH="$pico/pico-sdk" PICO_TINYUSB_PATH="$pico/tinyusb"

tests/run.sh
cmake -S . -B build -DCMAKE_BUILD_TYPE=Release -DFIRMWARE_VERSION="$version"
cmake --build build --parallel
echo "Built build/shrike-usb-dfu.uf2 (version $version)"
