# SPDX-License-Identifier: GPL-3.0-only
# Copyright (C) 2026 And137. Part of a modified RecoveryGateway (Mattboxx Edition).
"""PIO pre-build hook for env:esp32-s3-r2 (EXPERIMENTAL, And137 fork).

Derives sdkconfig.esp32-s3-r2 from sdkconfig.esp32-s3 for ESP32-S3 boards with
2 MB of quad-SPI PSRAM, such as the ESP32-S3FH4R2 "SuperMini" (HW-747) with
external flash of 8 MB or more:

- PSRAM in quad mode instead of octal;
- code and read-only data run from flash: the 8 MB-PSRAM build copies them to
  PSRAM (XIP from PSRAM), which does not fit in 2 MB;
- the same 8 MB partition layout, so OTA keeps working on 8/16 MB flash;
- modules a Meshtastic relay gateway does not need are left out to save RAM
  and flash: W5500 SPI Ethernet, PPP (cellular modems with AT/PPP), SNMP agent
  and dynamic DNS. Their cards report "not compiled"/"disabled". Wi-Fi uplink,
  AP, Tailscale, routing, the web UI and the multicast relay stay.

The online updater of this build looks for the asset firmware-r2.bin (see
OTA_ASSET in main/ota_validation.h), so it never installs an octal-PSRAM image.
Whether 2 MB leaves enough memory for the gateway is NOT verified.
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
            elif name_ and (name_.startswith("CONFIG_LWIP_PPP_") or name_ == "CONFIG_PPP_SUPPORT"):
                continue  # PPP sub-options vanish with PPP support
            lines.append(line)
    lines.extend(value + "\n" for value in wanted.values())
    with open(target, "w", encoding="utf-8", newline="\n") as handle:
        handle.writelines(lines)
    print("r2_sdkconfig: derived sdkconfig.%s from sdkconfig.esp32-s3" % name)
