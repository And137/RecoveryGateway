# SPDX-License-Identifier: GPL-3.0-only
# Copyright (C) 2026 And137. Part of a modified RecoveryGateway (Mattboxx Edition).
"""PIO pre-build hook for env:esp32-s3-r2 (EXPERIMENTAL, And137 fork).

Derives sdkconfig.esp32-s3-r2 from sdkconfig.esp32-s3 for ESP32-S3 boards with
4 MB of flash and 2 MB of quad-SPI PSRAM, such as the ESP32-S3FH4R2
"SuperMini" (HW-747). A lean Meshtastic relay gateway:

- PSRAM in quad mode instead of octal;
- code and read-only data run from flash: the 8 MB-PSRAM build copies them to
  PSRAM (XIP from PSRAM), which does not fit in 2 MB;
- the 4 MB layout of partitions-2x.csv: two 1920 KiB OTA slots, no "storage"
  partition (no on-flash history), NVS at the usual offset;
- smaller image: optimisation for size (-Os) instead of speed, silent
  assertions, INFO logs compiled out (WARN and above stay), the common CA
  bundle instead of the full one, English-only web UI;
- left out: W5500 SPI Ethernet, PPP (cellular modems with AT/PPP), the SNMP
  agent and dynamic DNS. Their cards report "not compiled"/"disabled". Wi-Fi
  uplink, AP, Tailscale, routing, the web UI and the multicast relay stay.

The online updater of this build looks for the asset firmware-r2.bin (see
OTA_ASSET in main/ota_validation.h), so it never installs an octal-PSRAM image.
Whether 2 MB of PSRAM leaves enough memory for the gateway is NOT verified.
"""
import os
Import("env")  # type: ignore  # noqa: F821

root = env["PROJECT_DIR"]  # type: ignore  # noqa: F821
name = env["PIOENV"]  # type: ignore  # noqa: F821
base = os.path.join(root, "sdkconfig.esp32-s3")
target = os.path.join(root, "sdkconfig." + name)

SET = {
    "CONFIG_SPIRAM_MODE_OCT": "# CONFIG_SPIRAM_MODE_OCT is not set",
    "CONFIG_SPIRAM_MODE_QUAD": "CONFIG_SPIRAM_MODE_QUAD=y",
    "CONFIG_SPIRAM_XIP_FROM_PSRAM": "# CONFIG_SPIRAM_XIP_FROM_PSRAM is not set",
    "CONFIG_SPIRAM_FETCH_INSTRUCTIONS": "# CONFIG_SPIRAM_FETCH_INSTRUCTIONS is not set",
    "CONFIG_SPIRAM_RODATA": "# CONFIG_SPIRAM_RODATA is not set",
    # Not needed for a Meshtastic relay gateway (same switches as the 2.1 bridge).
    "CONFIG_ETH_SPI_ETHERNET_W5500": "# CONFIG_ETH_SPI_ETHERNET_W5500 is not set",
    "CONFIG_LWIP_PPP_SUPPORT": "# CONFIG_LWIP_PPP_SUPPORT is not set",
    "CONFIG_TSR_SNMP": "# CONFIG_TSR_SNMP is not set",
    "CONFIG_TSR_DDNS": "# CONFIG_TSR_DDNS is not set",
    # 4 MB flash: the 2.x layout with two 1920 KiB slots.
    "CONFIG_ESPTOOLPY_FLASHSIZE_4MB": "CONFIG_ESPTOOLPY_FLASHSIZE_4MB=y",
    "CONFIG_ESPTOOLPY_FLASHSIZE_8MB": "# CONFIG_ESPTOOLPY_FLASHSIZE_8MB is not set",
    "CONFIG_ESPTOOLPY_FLASHSIZE": 'CONFIG_ESPTOOLPY_FLASHSIZE="4MB"',
    "CONFIG_PARTITION_TABLE_CUSTOM_FILENAME": 'CONFIG_PARTITION_TABLE_CUSTOM_FILENAME="partitions-2x.csv"',
    "CONFIG_PARTITION_TABLE_FILENAME": 'CONFIG_PARTITION_TABLE_FILENAME="partitions-2x.csv"',
    # Size over speed.
    "CONFIG_COMPILER_OPTIMIZATION_PERF": "# CONFIG_COMPILER_OPTIMIZATION_PERF is not set",
    "CONFIG_COMPILER_OPTIMIZATION_SIZE": "CONFIG_COMPILER_OPTIMIZATION_SIZE=y",
    "CONFIG_COMPILER_OPTIMIZATION_ASSERTIONS_ENABLE": "# CONFIG_COMPILER_OPTIMIZATION_ASSERTIONS_ENABLE is not set",
    "CONFIG_COMPILER_OPTIMIZATION_ASSERTIONS_SILENT": "CONFIG_COMPILER_OPTIMIZATION_ASSERTIONS_SILENT=y",
    "CONFIG_LOG_MAXIMUM_LEVEL_INFO": "# CONFIG_LOG_MAXIMUM_LEVEL_INFO is not set",
    "CONFIG_LOG_MAXIMUM_EQUALS_DEFAULT": "CONFIG_LOG_MAXIMUM_EQUALS_DEFAULT=y",
    "CONFIG_MBEDTLS_CERTIFICATE_BUNDLE_DEFAULT_FULL": "# CONFIG_MBEDTLS_CERTIFICATE_BUNDLE_DEFAULT_FULL is not set",
    "CONFIG_MBEDTLS_CERTIFICATE_BUNDLE_DEFAULT_CMN": "CONFIG_MBEDTLS_CERTIFICATE_BUNDLE_DEFAULT_CMN=y",
    "CONFIG_TSR_LEAN_4MB": "CONFIG_TSR_LEAN_4MB=y",
}
# Derived values and deprecated aliases of the options above: dropped so the
# build recomputes them from the new choices.
DROP = {
    "CONFIG_COMPILER_OPTIMIZATION_ASSERTION_LEVEL", "CONFIG_LOG_MAXIMUM_LEVEL",
    "CONFIG_OPTIMIZATION_LEVEL_DEBUG", "CONFIG_COMPILER_OPTIMIZATION_LEVEL_DEBUG",
    "CONFIG_COMPILER_OPTIMIZATION_DEFAULT", "CONFIG_OPTIMIZATION_LEVEL_RELEASE",
    "CONFIG_COMPILER_OPTIMIZATION_LEVEL_RELEASE", "CONFIG_OPTIMIZATION_ASSERTIONS_ENABLED",
    "CONFIG_OPTIMIZATION_ASSERTIONS_SILENT", "CONFIG_OPTIMIZATION_ASSERTIONS_DISABLED",
    "CONFIG_OPTIMIZATION_ASSERTION_LEVEL",
}


def option_name(line):
    line = line.strip()
    if line.startswith("# CONFIG_") and line.endswith(" is not set"):
        return line[2:-len(" is not set")]
    if line.startswith("CONFIG_") and "=" in line:
        return line.split("=", 1)[0]
    return None


if not os.path.exists(base):
    raise SystemExit("r2_sdkconfig: sdkconfig.esp32-s3 is required: build env esp32-s3 first")
newest = max(os.path.getmtime(base), os.path.getmtime(os.path.join(root, "tools", "r2_sdkconfig.py")))
if not os.path.exists(target) or os.path.getmtime(target) < newest:
    wanted = dict(SET)
    lines = []
    with open(base, encoding="utf-8") as handle:
        for line in handle:
            name_ = option_name(line)
            if name_ in wanted:
                line = wanted.pop(name_) + "\n"
            elif name_ in DROP:
                continue
            elif name_ and (name_.startswith("CONFIG_LWIP_PPP_") or name_ == "CONFIG_PPP_SUPPORT"):
                continue  # PPP sub-options vanish with PPP support
            lines.append(line)
    lines.extend(value + "\n" for value in wanted.values())
    with open(target, "w", encoding="utf-8", newline="\n") as handle:
        handle.writelines(lines)
    print("r2_sdkconfig: derived sdkconfig.%s from sdkconfig.esp32-s3" % name)
