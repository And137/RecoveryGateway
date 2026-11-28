#!/usr/bin/env bash
# SPDX-License-Identifier: GPL-3.0-only
# Copyright (C) 2026 And137. Modified RecoveryGateway (fork of Mattboxx/RecoveryGateway).
#
# Build the ESP32-P4 image (Waveshare ESP32-P4-Nano) with ESP-IDF 6.1.
#
#   tools/build_p4.sh [v3|v1] [build-dir]
#
#   v3 (default)  ESP32-P4 chip revision v3.x
#   v1            ESP32-P4 chip revision v1.x (older boards); the two images
#                 are not interchangeable. Check the board with
#                 `esptool --chip esp32p4 -p <PORT> chip-id`.
#   c6            ESP-Hosted slave firmware for the board's ESP32-C6 (SDIO),
#                 the same ESP-Hosted version as the P4 image. Needs a v3 or
#                 v1 build first (it fetches the esp_hosted component).
#
# The pinned PlatformIO platform (espressif32 7.1.3) cannot build the P4, so
# this script drives ESP-IDF's CMake build directly. It uses an ESP-IDF 6.1
# environment when IDF_PATH is set (export.sh), otherwise the ESP-IDF 6.1,
# RISC-V toolchain and Python environment that PlatformIO already installed
# for the ESP32-S3 build.
set -euo pipefail

variant="${1:-v3}"
root="$(cd "$(dirname "$0")/.." && pwd)"
build="${2:-${TMPDIR:-${TEMP:-/tmp}}/rg-p4-${variant}}"
case "$variant" in
  v3) extra="" ;;
  v1) extra="sdkconfig.defaults.esp32p4-rev1" ;;
  c6) extra="" ;;
  *) echo "usage: $0 [v3|v1|c6] [build-dir]" >&2; exit 2 ;;
esac

win() { if command -v cygpath >/dev/null 2>&1; then cygpath -m "$1"; else printf '%s' "$1"; fi; }

if [ -z "${IDF_PATH:-}" ]; then
  pio="${PLATFORMIO_CORE_DIR:-$HOME/.platformio}"
  pkg="$pio/packages"
  penv="$pio/penv/.espidf-6.1.0"
  [ -d "$pkg/framework-espidf" ] && [ -d "$penv" ] || {
    echo "No ESP-IDF 6.1: run the esp32-s3 PlatformIO build once, or source ESP-IDF's export.sh" >&2; exit 1; }
  export IDF_PATH="$(win "$pkg/framework-espidf")"
  pybin="$penv/Scripts"; [ -d "$pybin" ] || pybin="$penv/bin"
  export PATH="$pybin:$pkg/toolchain-riscv32-esp/bin:$pkg/tool-cmake/bin:$pkg/tool-ninja:$PATH"
  # PlatformIO's ESP-IDF environment lacks esptool 5 and its dependencies;
  # borrow them from PlatformIO's own environment without installing anything.
  site="$pio/penv/Lib/site-packages"; [ -d "$site" ] || site="$(echo "$pio"/penv/lib/python3*/site-packages)"
  shim="$build/pyshim"
  mkdir -p "$shim"
  for m in esptool espefuse espsecure intelhex serial bitstring tibs ecdsa yaml _yaml reedsolo.py six.py; do
    [ -e "$site/$m" ] && [ ! -e "$shim/$m" ] && cp -r "$site/$m" "$shim/"
  done
  export PYTHONPATH="$(win "$shim")"
  python_exe="$(win "$pybin/python")"
else
  python_exe="$(command -v python)"
fi
export ESP_IDF_VERSION="${ESP_IDF_VERSION:-6.1}"

if [ "$variant" = c6 ]; then
  hosted="$root/managed_components/espressif__esp_hosted"
  [ -d "$hosted/slave" ] || { echo "Build v3 or v1 first: $hosted is missing" >&2; exit 1; }
  # The slave project reads ../common, so build a copy of the whole component.
  src="$build/src"
  [ -d "$src/slave" ] || { mkdir -p "$src" && cp -r "$hosted/slave" "$hosted/common" "$src/"; }
  [ -f "$build/out/build.ninja" ] || cmake -G Ninja -S "$(win "$src/slave")" -B "$(win "$build/out")"       -DIDF_TARGET=esp32c6 -DSDKCONFIG="$(win "$build/out")/sdkconfig" -DPYTHON="$python_exe" -DPYTHON_DEPS_CHECKED=1
  ninja -C "$(win "$build/out")"
  mkdir -p "$build/release"
  cp "$build/out/network_adapter.bin" "$build/release/network_adapter-esp32c6.bin"
  ls -l "$build/release"
  exit 0
fi

cfg=(-G Ninja -S "$(win "$root")" -B "$(win "$build")" -DIDF_TARGET=esp32p4
     -DSDKCONFIG="$(win "$build")/sdkconfig" -DPYTHON="$python_exe" -DPYTHON_DEPS_CHECKED=1)
[ -n "$extra" ] && cfg+=(-DTSR_SDKCONFIG_EXTRA="$extra")
[ -f "$build/build.ninja" ] || cmake "${cfg[@]}"
ninja -C "$(win "$build")"

# Release files, named like the ESP32-S3 set with a -p4 / -p4v1 suffix.
suffix="p4"; [ "$variant" = v1 ] && suffix="p4v1"
out="$build/release"
mkdir -p "$out"
cp "$build/esp32_tsr.bin" "$out/firmware-$suffix.bin"
cp "$build/bootloader/bootloader.bin" "$out/bootloader-$suffix.bin"
cp "$build/partition_table/partition-table.bin" "$out/partitions-$suffix.bin"
cp "$build/ota_data_initial.bin" "$out/ota_data_initial.bin"
(cd "$build" && "$python_exe" -m esptool --chip esp32p4 merge-bin -o "$(win "$out")/factory-16MB-$suffix.bin" \
   --flash-mode dio --flash-size 16MB @flash_args)
ls -l "$out"
