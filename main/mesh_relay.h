/* SPDX-License-Identifier: GPL-3.0-only
 * Copyright (C) 2026 And137. Added 2026-11-27 to a modified copy of
 * RecoveryGateway, Mattboxx Edition (Copyright (C) 2026 Mattboxx); see LICENSE
 * and LICENSE-EXCEPTION.md. */
/* UDP multicast relay between gateways (for example Meshtastic's
 * 239.0.0.69:4403 mesh traffic).
 *
 * lwIP does not route multicast and WireGuard carries only IP, so a group
 * seen on one gateway's LAN never reaches the LAN of another gateway. This
 * module joins the configured groups on one local interface (the uplink or
 * the AP), wraps every datagram it receives there in a small header and sends
 * it by unicast to each configured peer gateway (normally its Tailnet IPv4).
 * A peer re-sends the datagram to the same group on its own local interface.
 *
 * Groups that share a port form one family: a datagram heard on any of them
 * is sent to every group of that port on the far side, and also to the other
 * groups of that port locally (the local part can be turned off: bridge). Meshtastic moved from 224.0.0.69 (stock and
 * older FW+) to 239.0.0.69 (FW+ Hydra build 38 and later) on port 4403;
 * listing both lets old and new nodes hear each other.
 *
 * Loops are prevented by: listening on one interface only, ignoring the
 * gateway's own transmissions, never sending what came from a peer back to
 * the peers, and a short window of recently relayed datagrams. Datagrams from
 * a peer are accepted only from a configured peer address and only for a
 * configured group. The original sender address is not kept: the LAN sees
 * the gateway as the source.
 *
 * Off by default: off, there is no task and no socket. The Tailnet policy
 * must allow UDP between the gateways on the tunnel port.
 *
 * The peer list also says who may open a TCP connection to port 4403 (the
 * Meshtastic app's port) through the tunnel: to the BLE bridge's proxy on
 * the gateway and to Wi-Fi nodes behind it. A listed peer counts with its
 * Tailnet address and the subnets it advertises, and gets its own flag;
 * every other Tailnet source gets tailnet_tcp. The local network (uplink and
 * gateway Wi-Fi) is never filtered. These rules hold with the relay off too.
 *
 * Original implementation by And137 (not part of upstream RecoveryGateway). */
#pragma once
#ifdef ESP_PLATFORM
#include "sdkconfig.h"
#endif
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#define MESH_RELAY_MAX_PEERS 10           /* a full mesh of up to 11 gateways */
#define MESH_RELAY_MAX_GROUPS 4
#define MESH_RELAY_HEADER_LEN 10
#define MESH_RELAY_MAX_PAYLOAD 1400
#define MESH_RELAY_DEFAULT_GROUP 0x450000efu   /* 239.0.0.69, network order */
#define MESH_RELAY_LEGACY_GROUP 0x450000e0u    /* 224.0.0.69, network order */
#define MESH_RELAY_DEFAULT_PORT 4403
#define MESH_RELAY_DEFAULT_TUNNEL_PORT 4430
#define MESH_RELAY_APP_PORT 4403             /* TCP: the Meshtastic app */
#define MESH_RELAY_PEER_ROUTES 16            /* subnets kept per listed peer */
#define MESH_RELAY_SEEN_SLOTS 64
#define MESH_RELAY_SEEN_WINDOW_MS 5000u
#define MESH_RELAY_TEXT_LEN 96

enum {MESH_RELAY_IF_UPLINK = 0, MESH_RELAY_IF_AP = 1};

typedef struct {
    uint32_t group;   /* network order */
    uint16_t port;    /* host order, 0 = unused */
    uint16_t reserved;
} mesh_relay_group_t;

typedef struct {
    uint8_t enabled;
    uint8_t iface;          /* MESH_RELAY_IF_* */
    uint16_t tunnel_port;   /* host order */
    uint32_t peers[MESH_RELAY_MAX_PEERS];          /* network order, 0 = unused */
    mesh_relay_group_t groups[MESH_RELAY_MAX_GROUPS];
    uint8_t bridge;         /* 1 = copy local datagrams to the other groups of their port */
    uint8_t tailnet_tcp;    /* 1 = Tailnet sources that are not a listed peer may use TCP 4403 */
    uint8_t peer_tcp[MESH_RELAY_MAX_PEERS];        /* 1 = peers[i] may use TCP 4403; 0 for an empty slot */
    uint8_t reserved[4];    /* zero; keeps the record free of padding */
} mesh_relay_config_t;

typedef struct {
    uint32_t network;       /* host order */
    uint8_t prefix_len;
} mesh_relay_route_t;

/* What the packet filter needs: the listed peers, their flags and the
 * subnets each advertises on the Tailnet. */
typedef struct {
    uint32_t peers[MESH_RELAY_MAX_PEERS];          /* network order, 0 = unused */
    uint8_t tcp[MESH_RELAY_MAX_PEERS];
    uint8_t tailnet_tcp;
    uint8_t route_count[MESH_RELAY_MAX_PEERS];
    mesh_relay_route_t routes[MESH_RELAY_MAX_PEERS][MESH_RELAY_PEER_ROUTES];
} mesh_relay_tcp_acl_t;

typedef struct {
    uint32_t hash[MESH_RELAY_SEEN_SLOTS];
    uint32_t at_ms[MESH_RELAY_SEEN_SLOTS];
    uint8_t used[MESH_RELAY_SEEN_SLOTS];
    uint8_t next;
} mesh_relay_seen_t;

/* Core (pure, host-tested). */
void mesh_relay_default_config(mesh_relay_config_t *c);
bool mesh_relay_config_valid(const mesh_relay_config_t *c, char *why, size_t cap);
/* "100.64.0.2, 100.64.0.3": up to MESH_RELAY_MAX_PEERS unicast IPv4 addresses. */
bool mesh_relay_parse_peers(const char *text, uint32_t out[MESH_RELAY_MAX_PEERS], char *why, size_t cap);
/* One peer field: a unicast IPv4 address, or empty (spaces only) for 0. */
bool mesh_relay_parse_peer(const char *text, uint32_t *out, char *why, size_t cap);
/* "224.0.0.69:4403, 239.0.0.69:4403": up to MESH_RELAY_MAX_GROUPS; a port may
 * carry several groups. */
bool mesh_relay_parse_groups(const char *text, mesh_relay_group_t out[MESH_RELAY_MAX_GROUPS], char *why, size_t cap);
void mesh_relay_format_peers(const uint32_t peers[MESH_RELAY_MAX_PEERS], char *out, size_t cap);
void mesh_relay_format_groups(const mesh_relay_group_t groups[MESH_RELAY_MAX_GROUPS], char *out, size_t cap);
/* Returns the frame length, 0 if it does not fit or the payload is too large. */
size_t mesh_relay_encap(uint32_t group, uint16_t port, const uint8_t *payload, size_t len, uint8_t *out, size_t cap);
bool mesh_relay_decap(const uint8_t *frame, size_t len, uint32_t *group, uint16_t *port,
                      const uint8_t **payload, size_t *payload_len);
/* Keyed by port and payload, not group: the same datagram on two groups of a
 * port is one datagram. */
uint32_t mesh_relay_hash(uint16_t port, const uint8_t *payload, size_t len);
/* True if the same datagram was relayed within MESH_RELAY_SEEN_WINDOW_MS;
 * otherwise records it and returns false. */
bool mesh_relay_seen(mesh_relay_seen_t *s, uint32_t hash, uint32_t now_ms);
bool mesh_relay_is_peer(const mesh_relay_config_t *c, uint32_t ip_nbo);
/* Index of the first group using this port (the family owner), -1 if none. */
int mesh_relay_port_owner(const mesh_relay_config_t *c, uint16_t port);
/* The filter's view of c, without routes. */
void mesh_relay_tcp_acl_from_config(const mesh_relay_config_t *c, mesh_relay_tcp_acl_t *a);
/* True if every source may use TCP 4403 (nothing to filter). */
bool mesh_relay_tcp_acl_open(const mesh_relay_tcp_acl_t *a);
/* May src (network order), which reached this gateway through the tunnel,
 * open TCP 4403? src_is_node: src is some Tailnet device's own address. A
 * listed peer's address gives its flag; otherwise the longest advertised
 * subnet of a listed peer that holds src (unless src is another device's own
 * address); otherwise tailnet_tcp. */
bool mesh_relay_tcp_acl_allows(const mesh_relay_tcp_acl_t *a, uint32_t src, bool src_is_node);

#ifdef ESP_PLATFORM
#include "esp_err.h"
#include "esp_http_server.h"
struct pbuf;
struct netif;
void mesh_relay_init(void);
/* IPv4 input on the TCP/IP core: false drops the packet (TCP to port 4403
 * from the tunnel by a source the peer list does not allow). */
bool mesh_relay_tunnel_input_allowed(struct pbuf *packet, struct netif *input);
esp_err_t mesh_relay_register_http(httpd_handle_t server);
#if CONFIG_TSR_BLE_MESH_BRIDGE
/* Loopback UDP port (host order) on which the relay takes frames from the
 * BLE bridge (ble_bridge.h); 0 while the relay is not running or has no
 * group on port 4403. */
uint16_t mesh_relay_ble_port(void);
#endif
/* Validates c and writes it as the saved settings without applying them (the
 * first-boot setup, inside its settings transaction); used after a restart. */
esp_err_t mesh_relay_store_for_reboot(const mesh_relay_config_t *c, char *why, size_t cap);

/* Up to max IPv4 addresses (network order) of local hosts that recently sent
 * to a relayed group; returns how many. */
size_t mesh_relay_recent_sources(uint32_t *out, size_t max);
#endif
