/* SPDX-License-Identifier: GPL-3.0-only
 * Copyright (C) 2026 And137. Added 2026-12-01 to a modified copy of
 * RecoveryGateway, Mattboxx Edition (Copyright (C) 2026 Mattboxx); see LICENSE
 * and LICENSE-EXCEPTION.md. */
/* BLE bridge for one Meshtastic nRF52 node (env esp32-s3-ble only,
 * CONFIG_TSR_BLE_MESH_BRIDGE).
 *
 * An nRF52 node has no IP stack. The FW+137 "_bleudp" firmware variants offer
 * a BLE service that carries the frames an ESP32 node sends to and receives
 * from Meshtastic's UDP multicast group (port 4403): the encoded, still
 * encrypted MeshPacket. This module connects to such a node as a BLE central
 * and hands its frames to the multicast relay (mesh_relay.c), which puts them
 * on the local groups of port 4403 and sends them to the peer gateways. In the
 * other direction the relay passes every datagram of port 4403 heard on the
 * LAN or from a peer to the node. The gateway never decrypts anything.
 *
 * Service b1e5f000-1377-4f2a-8c3d-6d6573682b37: b1e5f001 to the node (write
 * without response), b1e5f002 from the node (notify). A frame travels in
 * fragments: byte 0 = 0x80 first | 0x40 last | 6-bit sequence, then up to
 * MTU-4 bytes. Pairing uses the node's fixed Bluetooth PIN (or none).
 *
 * Needs the multicast relay switched on (with the BLE build it may run without
 * peer gateways). One BLE link: while the gateway is connected, a phone cannot
 * connect to the node over BLE.
 *
 * Original implementation by And137 (not part of upstream RecoveryGateway). */
#pragma once
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#define BLE_BRIDGE_MAX_FRAME 512
#define BLE_BRIDGE_FRAG_FIRST 0x80
#define BLE_BRIDGE_FRAG_LAST 0x40
#define BLE_BRIDGE_FRAG_SEQ 0x3f

typedef struct {
    uint8_t buf[BLE_BRIDGE_MAX_FRAME];
    size_t len;
    int seq;   /* -1 = waiting for a first fragment */
} ble_bridge_rx_t;

/* Core (pure). Returns the frame length when a fragment completes a frame
 * (then *frame points into rx->buf), 0 while incomplete, -1 when the
 * fragment was dropped. */
int ble_bridge_reassemble(ble_bridge_rx_t *rx, const uint8_t *frag, size_t len, const uint8_t **frame);
/* "AA:BB:CC:DD:EE:FF" -> addr[0..5] in display order; "" = any node. */
bool ble_bridge_parse_address(const char *text, uint8_t addr[6], bool *any);

#ifdef ESP_PLATFORM
#include "sdkconfig.h"
#if CONFIG_TSR_BLE_MESH_BRIDGE
#include "esp_err.h"
#include "esp_http_server.h"
void ble_bridge_init(void);
/* True once Bluetooth was started (at boot, before the Wi-Fi): the Wi-Fi then
 * keeps fewer static receive buffers to leave internal RAM for Tailscale. */
bool ble_bridge_active(void);
esp_err_t ble_bridge_register_http(httpd_handle_t server);
/* mesh_relay -> node: copies the datagram into the send queue; never blocks. */
void ble_bridge_send(const uint8_t *data, size_t len);
#endif
#endif
