"""PIO pre-build hook for env:esp32-s3-ble (And137 fork: BLE bridge for one
Meshtastic nRF52 node, see main/ble_bridge.h).

Derives sdkconfig.esp32-s3-ble from sdkconfig.esp32-s3: the same image plus
the NimBLE host (central and observer roles, a GATT server for the GAP service, one link, bonds in NVS, host
memory in PSRAM) and CONFIG_TSR_BLE_MESH_BRIDGE. Options left out here get
their ESP-IDF defaults when CMake regenerates the file.
"""
import os
Import("env")  # type: ignore  # noqa: F821

root = env["PROJECT_DIR"]  # type: ignore  # noqa: F821
name = env["PIOENV"]  # type: ignore  # noqa: F821
base = os.path.join(root, "sdkconfig.esp32-s3")
target = os.path.join(root, "sdkconfig." + name)

SET = {
    "CONFIG_BT_ENABLED": "CONFIG_BT_ENABLED=y",
    "CONFIG_BT_NIMBLE_ENABLED": "CONFIG_BT_NIMBLE_ENABLED=y",
    "CONFIG_BT_BLUEDROID_ENABLED": "# CONFIG_BT_BLUEDROID_ENABLED is not set",
    "CONFIG_BT_CONTROLLER_ENABLED": "CONFIG_BT_CONTROLLER_ENABLED=y",
    "CONFIG_BT_NIMBLE_ROLE_CENTRAL": "CONFIG_BT_NIMBLE_ROLE_CENTRAL=y",
    "CONFIG_BT_NIMBLE_ROLE_OBSERVER": "CONFIG_BT_NIMBLE_ROLE_OBSERVER=y",
    # Peripheral role only for the GATT server it brings (NimBLE has none
    # without it): Meshtastic reads our device name right after connecting;
    # unanswered, that ATT read times out after 30 s and the node's SoftDevice
    # then drops every write of ours on that link. We never advertise.
    "CONFIG_BT_NIMBLE_ROLE_PERIPHERAL": "CONFIG_BT_NIMBLE_ROLE_PERIPHERAL=y",
    "CONFIG_BT_NIMBLE_GATT_SERVER": "CONFIG_BT_NIMBLE_GATT_SERVER=y",
    "CONFIG_BT_NIMBLE_ROLE_BROADCASTER": "# CONFIG_BT_NIMBLE_ROLE_BROADCASTER is not set",
    "CONFIG_BT_NIMBLE_MAX_CONNECTIONS": "CONFIG_BT_NIMBLE_MAX_CONNECTIONS=1",
    "CONFIG_BT_NIMBLE_MEM_ALLOC_MODE_INTERNAL": "# CONFIG_BT_NIMBLE_MEM_ALLOC_MODE_INTERNAL is not set",
    "CONFIG_BT_NIMBLE_MEM_ALLOC_MODE_EXTERNAL": "CONFIG_BT_NIMBLE_MEM_ALLOC_MODE_EXTERNAL=y",
    "CONFIG_BT_NIMBLE_NVS_PERSIST": "CONFIG_BT_NIMBLE_NVS_PERSIST=y",
    "CONFIG_BT_NIMBLE_ATT_PREFERRED_MTU": "CONFIG_BT_NIMBLE_ATT_PREFERRED_MTU=247",
    "CONFIG_BT_NIMBLE_LOG_LEVEL_INFO": "# CONFIG_BT_NIMBLE_LOG_LEVEL_INFO is not set",
    "CONFIG_BT_NIMBLE_LOG_LEVEL_WARNING": "CONFIG_BT_NIMBLE_LOG_LEVEL_WARNING=y",
    # Controller in internal RAM kept small: one scan plus one link (and the
    # connect attempt) instead of 6 activities, a small duplicate filter.
    "CONFIG_BT_CTRL_BLE_MAX_ACT": "CONFIG_BT_CTRL_BLE_MAX_ACT=3",
    "CONFIG_BT_CTRL_SCAN_DUPL_CACHE_SIZE": "CONFIG_BT_CTRL_SCAN_DUPL_CACHE_SIZE=20",
    # Controller code stays in IRAM: run from flash it stalls whenever the
    # flash cache is off for an NVS write, and sending to the node stopped.
    # The room Tailscale's task stacks need comes from the Wi-Fi code instead
    # (IRAM and DRAM share one SRAM on the ESP32-S3), at a little Wi-Fi speed.
    "CONFIG_BT_CTRL_RUN_IN_FLASH_ONLY": "# CONFIG_BT_CTRL_RUN_IN_FLASH_ONLY is not set",
    "CONFIG_ESP_WIFI_IRAM_OPT": "# CONFIG_ESP_WIFI_IRAM_OPT is not set",
    "CONFIG_ESP_WIFI_RX_IRAM_OPT": "# CONFIG_ESP_WIFI_RX_IRAM_OPT is not set",
    "CONFIG_ESP32_WIFI_IRAM_OPT": "# CONFIG_ESP32_WIFI_IRAM_OPT is not set",
    "CONFIG_ESP32_WIFI_RX_IRAM_OPT": "# CONFIG_ESP32_WIFI_RX_IRAM_OPT is not set",
    # ACL TX buffers reserved at start: allocated per packet from internal RAM
    # (the default), sending to the node stalled once Tailscale had taken it.
    "CONFIG_BT_CTRL_BLE_STATIC_ACL_TX_BUF_NB": "CONFIG_BT_CTRL_BLE_STATIC_ACL_TX_BUF_NB=8",
    "CONFIG_TSR_BLE_MESH_BRIDGE": "CONFIG_TSR_BLE_MESH_BRIDGE=y",
}


def option_name(line):
    line = line.strip()
    if line.startswith("# CONFIG_") and line.endswith(" is not set"):
        return line[2:-len(" is not set")]
    if line.startswith("CONFIG_") and "=" in line:
        return line.split("=", 1)[0]
    return None


if not os.path.exists(base):
    raise SystemExit("sdkconfig.esp32-s3 is required to derive the BLE build: build env esp32-s3 first")
script = os.path.join(root, "tools", "ble_sdkconfig.py")
newest = max(os.path.getmtime(base), os.path.getmtime(script))
stale = not os.path.exists(target) or os.path.getmtime(target) < newest
if stale:
    wanted = dict(SET)
    lines = []
    with open(base, encoding="utf-8") as handle:
        for line in handle:
            name_ = option_name(line)
            if name_ in wanted:
                line = wanted.pop(name_) + "\n"
            elif name_ and name_.startswith("CONFIG_BT_"):
                continue  # BT sub-options come back with their defaults
            lines.append(line)
    lines.extend(value + "\n" for value in wanted.values())
    with open(target, "w", encoding="utf-8", newline="\n") as handle:
        handle.writelines(lines)
    print("ble_sdkconfig: derived sdkconfig.%s from sdkconfig.esp32-s3" % name)
