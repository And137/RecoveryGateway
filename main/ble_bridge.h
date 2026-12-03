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
 * peer gateways). From FW+137 build 1379 a phone can connect to the node next
 * to the gateway (the node keeps a second link free).
 *
 * TCP proxy (optional, off by default): the gateway listens on TCP port 4403
 * and passes the Meshtastic TCP API (0x94 0xC3, 16-bit length, ToRadio /
 * FromRadio) to the node's phone API over the same link: ToRadio written to
 * the node's toRadio characteristic, FromRadio read from fromRadio until
 * empty, a read started by each fromNum notification. The app connects to the
 * gateway's address as to a Wi-Fi node. The node lets the gateway use its
 * phone API only while no phone is connected over Bluetooth (FW+137 build
 * 13710 or later); a phone that connects takes it over, and the node then
 * refuses the gateway's reads, which ends the TCP session.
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

/* TCP API stream reader: 0x94 0xC3, length (big-endian, 1..512), payload. */
#define BLE_PROXY_START1 0x94
#define BLE_PROXY_START2 0xc3
typedef struct {
    uint8_t buf[BLE_BRIDGE_MAX_FRAME];
    size_t have, need;
    int state;   /* 0 start1, 1 start2, 2 length high, 3 length low, 4 payload */
} ble_proxy_rx_t;
/* Feeds one byte. Returns the payload length when it completes a frame (then
 * *frame points into rx->buf), 0 otherwise; bad lengths resynchronise on the
 * next 0x94 0xC3. */
int ble_proxy_feed(ble_proxy_rx_t *rx, uint8_t byte, const uint8_t **frame);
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
/* Console command node_update (call after the console is up). */
void ble_bridge_register_console(void);
#endif
#endif
