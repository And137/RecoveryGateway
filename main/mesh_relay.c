/* SPDX-License-Identifier: GPL-3.0-only
 * Copyright (C) 2026 And137. Added 2026-11-27 to a modified copy of
 * RecoveryGateway, Mattboxx Edition (Copyright (C) 2026 Mattboxx); see LICENSE
 * and LICENSE-EXCEPTION.md. */
/* UDP multicast relay between gateways: see mesh_relay.h. */
#include "mesh_relay.h"
#include <stdio.h>
#include <string.h>

/* --- mesh relay core (begin) --- */
#define MR_STR_(x) #x
#define MR_STR(x) MR_STR_(x)

static void why_set(char *why, size_t cap, const char *text)
{
    if (why && cap) snprintf(why, cap, "%s", text);
}

void mesh_relay_default_config(mesh_relay_config_t *c)
{
    memset(c, 0, sizeof *c);
    c->iface = MESH_RELAY_IF_UPLINK;
    c->tunnel_port = MESH_RELAY_DEFAULT_TUNNEL_PORT;
    c->bridge = 1;
    c->tailnet_tcp = 1;   /* as before the per-peer flags: the whole Tailnet */
    /* Meshtastic: older/stock firmware and current FW+, one family. */
    c->groups[0].group = MESH_RELAY_LEGACY_GROUP;
    c->groups[0].port = MESH_RELAY_DEFAULT_PORT;
    c->groups[1].group = MESH_RELAY_DEFAULT_GROUP;
    c->groups[1].port = MESH_RELAY_DEFAULT_PORT;
}

static uint8_t octet(uint32_t ip_nbo, int i) {return (uint8_t)(ip_nbo >> (8 * i));}

static bool unicast_ok(uint32_t ip)
{
    uint8_t a = octet(ip, 0);
    return ip != 0 && ip != 0xffffffffu && a != 0 && a != 127 && a < 224;
}

static bool group_ok(uint32_t ip)
{
    uint8_t a = octet(ip, 0);
    /* 224.0.0.0/24 carries link-local protocols (IGMP, mDNS, ...): never relayed,
     * except 224.0.0.69, Meshtastic's group before FW+ build 38 and in stock firmware. */
    if (ip == MESH_RELAY_LEGACY_GROUP) return true;
    return a >= 224 && a <= 239 && !(a == 224 && octet(ip, 1) == 0 && octet(ip, 2) == 0);
}

bool mesh_relay_config_valid(const mesh_relay_config_t *c, char *why, size_t cap)
{
    if (!c) {why_set(why, cap, "missing settings"); return false;}
    if (c->enabled > 1 || c->iface > MESH_RELAY_IF_AP || c->bridge > 1 || c->tailnet_tcp > 1) {why_set(why, cap, "invalid mode"); return false;}
    for (size_t i = 0; i < sizeof c->reserved; i++) if (c->reserved[i]) {why_set(why, cap, "invalid mode"); return false;}
    if (!c->tunnel_port) {why_set(why, cap, "tunnel port must be 1-65535"); return false;}
    int peers = 0, groups = 0;
    for (int i = 0; i < MESH_RELAY_MAX_PEERS; i++) {
        if (c->peer_tcp[i] > 1 || (c->peer_tcp[i] && !c->peers[i])) {why_set(why, cap, "TCP access without a peer"); return false;}
        if (!c->peers[i]) continue;
        if (!unicast_ok(c->peers[i])) {why_set(why, cap, "peer must be a unicast IPv4 address"); return false;}
        for (int j = 0; j < i; j++) if (c->peers[j] == c->peers[i]) {why_set(why, cap, "peer listed twice"); return false;}
        peers++;
    }
    for (int i = 0; i < MESH_RELAY_MAX_GROUPS; i++) {
        const mesh_relay_group_t *g = &c->groups[i];
        if (!g->port) {
            if (g->group) {why_set(why, cap, "group without a port"); return false;}
            continue;
        }
        if (!group_ok(g->group)) {why_set(why, cap, "group must be 224.0.0.69 or a multicast address 224.0.1.0-239.255.255.255"); return false;}
        if (g->port == c->tunnel_port) {why_set(why, cap, "tunnel port must differ from the group ports"); return false;}
        for (int j = 0; j < i; j++)
            if (c->groups[j].port == g->port && c->groups[j].group == g->group) {why_set(why, cap, "group listed twice"); return false;}
        groups++;
    }
#if !CONFIG_TSR_BLE_MESH_BRIDGE
    if (c->enabled && !peers) {why_set(why, cap, "add at least one peer gateway"); return false;}
#else
    (void)peers;   /* the BLE build may run the relay for its nRF52 node alone (LAN <-> BLE) */
#endif
    if (c->enabled && !groups) {why_set(why, cap, "add at least one group"); return false;}
    return true;
}

static const char *skip_space(const char *p) {while (*p == ' ' || *p == '\t') p++; return p;}

/* Dotted quad, no leading zeros beyond "0", into network order. */
static const char *parse_ipv4(const char *p, uint32_t *out)
{
    uint32_t ip = 0;
    for (int i = 0; i < 4; i++) {
        if (i && *p++ != '.') return NULL;
        if (*p < '0' || *p > '9') return NULL;
        unsigned v = 0, digits = 0;
        const char *start = p;
        while (*p >= '0' && *p <= '9') {v = v * 10 + (unsigned)(*p++ - '0'); if (++digits > 3) return NULL;}
        if (v > 255 || (digits > 1 && *start == '0')) return NULL;
        ip |= (uint32_t)v << (8 * i);
    }
    *out = ip;
    return p;
}

bool mesh_relay_parse_peers(const char *text, uint32_t out[MESH_RELAY_MAX_PEERS], char *why, size_t cap)
{
    uint32_t peers[MESH_RELAY_MAX_PEERS] = {0};
    int n = 0;
    const char *p = text ? skip_space(text) : "";
    while (*p) {
        uint32_t ip;
        if (n == MESH_RELAY_MAX_PEERS) {why_set(why, cap, "at most " MR_STR(MESH_RELAY_MAX_PEERS) " peers"); return false;}
        const char *end = parse_ipv4(p, &ip);
        if (!end || !unicast_ok(ip)) {why_set(why, cap, "peer must be a unicast IPv4 address such as 100.64.0.2"); return false;}
        for (int j = 0; j < n; j++) if (peers[j] == ip) {why_set(why, cap, "peer listed twice"); return false;}
        peers[n++] = ip;
        p = skip_space(end);
        if (*p == ',') {p = skip_space(p + 1); if (!*p) {why_set(why, cap, "empty entry after a comma"); return false;}}
        else if (*p) {why_set(why, cap, "separate peers with commas"); return false;}
    }
    memcpy(out, peers, sizeof peers);
    return true;
}

bool mesh_relay_parse_peer(const char *text, uint32_t *out, char *why, size_t cap)
{
    const char *p = text ? skip_space(text) : "";
    uint32_t ip = 0;
    if (*p) {
        const char *end = parse_ipv4(p, &ip);
        if (!end || !unicast_ok(ip) || *skip_space(end)) {why_set(why, cap, "peer must be a unicast IPv4 address such as 100.64.0.2"); return false;}
    }
    *out = ip;
    return true;
}

bool mesh_relay_parse_groups(const char *text, mesh_relay_group_t out[MESH_RELAY_MAX_GROUPS], char *why, size_t cap)
{
    mesh_relay_group_t groups[MESH_RELAY_MAX_GROUPS];
    memset(groups, 0, sizeof groups);
    int n = 0;
    const char *p = text ? skip_space(text) : "";
    while (*p) {
        uint32_t ip;
        if (n == MESH_RELAY_MAX_GROUPS) {why_set(why, cap, "at most 4 groups"); return false;}
        const char *end = parse_ipv4(p, &ip);
        if (!end || !group_ok(ip)) {why_set(why, cap, "group must be a multicast address such as 239.0.0.69 (224.0.0.x only 224.0.0.69)"); return false;}
        if (*end != ':') {why_set(why, cap, "group needs a port, such as 239.0.0.69:4403"); return false;}
        p = end + 1;
        unsigned port = 0, digits = 0;
        while (*p >= '0' && *p <= '9') {port = port * 10 + (unsigned)(*p++ - '0'); if (++digits > 5) break;}
        if (!digits || digits > 5 || port == 0 || port > 65535) {why_set(why, cap, "port must be 1-65535"); return false;}
        for (int j = 0; j < n; j++)
            if (groups[j].port == port && groups[j].group == ip) {why_set(why, cap, "group listed twice"); return false;}
        groups[n].group = ip;
        groups[n].port = (uint16_t)port;
        n++;
        p = skip_space(p);
        if (*p == ',') {p = skip_space(p + 1); if (!*p) {why_set(why, cap, "empty entry after a comma"); return false;}}
        else if (*p) {why_set(why, cap, "separate groups with commas"); return false;}
    }
    memcpy(out, groups, sizeof groups);
    return true;
}

static void append(char *out, size_t cap, size_t *used, const char *text)
{
    int n = snprintf(out + *used, cap - *used, "%s", text);
    if (n > 0) *used += (size_t)n < cap - *used ? (size_t)n : cap - *used - 1;
}

void mesh_relay_format_peers(const uint32_t peers[MESH_RELAY_MAX_PEERS], char *out, size_t cap)
{
    size_t used = 0;
    if (!cap) return;
    out[0] = 0;
    for (int i = 0; i < MESH_RELAY_MAX_PEERS; i++) {
        if (!peers[i]) continue;
        char one[20];
        snprintf(one, sizeof one, "%s%u.%u.%u.%u", used ? ", " : "", octet(peers[i], 0), octet(peers[i], 1),
                 octet(peers[i], 2), octet(peers[i], 3));
        append(out, cap, &used, one);
    }
}

void mesh_relay_format_groups(const mesh_relay_group_t groups[MESH_RELAY_MAX_GROUPS], char *out, size_t cap)
{
    size_t used = 0;
    if (!cap) return;
    out[0] = 0;
    for (int i = 0; i < MESH_RELAY_MAX_GROUPS; i++) {
        if (!groups[i].port) continue;
        char one[28];
        uint32_t g = groups[i].group;
        snprintf(one, sizeof one, "%s%u.%u.%u.%u:%u", used ? ", " : "", octet(g, 0), octet(g, 1), octet(g, 2),
                 octet(g, 3), groups[i].port);
        append(out, cap, &used, one);
    }
}

/* Frame: 'M' 'R' version(1) flags(0) group(4, network order) port(2, big endian) payload. */
size_t mesh_relay_encap(uint32_t group, uint16_t port, const uint8_t *payload, size_t len, uint8_t *out, size_t cap)
{
    if (!out || (!payload && len) || len > MESH_RELAY_MAX_PAYLOAD || cap < MESH_RELAY_HEADER_LEN + len) return 0;
    out[0] = 'M'; out[1] = 'R'; out[2] = 1; out[3] = 0;
    memcpy(out + 4, &group, 4);
    out[8] = (uint8_t)(port >> 8); out[9] = (uint8_t)port;
    if (len) memcpy(out + MESH_RELAY_HEADER_LEN, payload, len);
    return MESH_RELAY_HEADER_LEN + len;
}

bool mesh_relay_decap(const uint8_t *frame, size_t len, uint32_t *group, uint16_t *port,
                      const uint8_t **payload, size_t *payload_len)
{
    if (!frame || len < MESH_RELAY_HEADER_LEN || len > MESH_RELAY_HEADER_LEN + MESH_RELAY_MAX_PAYLOAD) return false;
    if (frame[0] != 'M' || frame[1] != 'R' || frame[2] != 1 || frame[3] != 0) return false;
    memcpy(group, frame + 4, 4);
    *port = (uint16_t)((frame[8] << 8) | frame[9]);
    *payload = frame + MESH_RELAY_HEADER_LEN;
    *payload_len = len - MESH_RELAY_HEADER_LEN;
    return *port != 0;
}

uint32_t mesh_relay_hash(uint16_t port, const uint8_t *payload, size_t len)
{
    uint32_t h = 2166136261u;   /* FNV-1a */
    uint8_t key[2];
    key[0] = (uint8_t)(port >> 8); key[1] = (uint8_t)port;
    for (size_t i = 0; i < sizeof key; i++) {h ^= key[i]; h *= 16777619u;}
    for (size_t i = 0; i < len; i++) {h ^= payload[i]; h *= 16777619u;}
    return h;
}

bool mesh_relay_seen(mesh_relay_seen_t *s, uint32_t hash, uint32_t now_ms)
{
    for (int i = 0; i < MESH_RELAY_SEEN_SLOTS; i++)
        if (s->used[i] && s->hash[i] == hash && now_ms - s->at_ms[i] < MESH_RELAY_SEEN_WINDOW_MS) return true;
    s->hash[s->next] = hash;
    s->at_ms[s->next] = now_ms;
    s->used[s->next] = 1;
    s->next = (uint8_t)((s->next + 1) % MESH_RELAY_SEEN_SLOTS);
    return false;
}

bool mesh_relay_is_peer(const mesh_relay_config_t *c, uint32_t ip)
{
    for (int i = 0; ip && i < MESH_RELAY_MAX_PEERS; i++) if (c->peers[i] == ip) return true;
    return false;
}

int mesh_relay_port_owner(const mesh_relay_config_t *c, uint16_t port)
{
    for (int i = 0; port && i < MESH_RELAY_MAX_GROUPS; i++)
        if (c->groups[i].port == port) return i;
    return -1;
}

void mesh_relay_tcp_acl_from_config(const mesh_relay_config_t *c, mesh_relay_tcp_acl_t *a)
{
    memset(a, 0, sizeof *a);
    memcpy(a->peers, c->peers, sizeof a->peers);
    for (int i = 0; i < MESH_RELAY_MAX_PEERS; i++) a->tcp[i] = c->peers[i] && c->peer_tcp[i];
    a->tailnet_tcp = c->tailnet_tcp;
}

bool mesh_relay_tcp_acl_open(const mesh_relay_tcp_acl_t *a)
{
    if (!a->tailnet_tcp) return false;
    for (int i = 0; i < MESH_RELAY_MAX_PEERS; i++) if (a->peers[i] && !a->tcp[i]) return false;
    return true;
}

static uint32_t host_order(uint32_t ip_nbo)
{
    return (uint32_t)octet(ip_nbo, 0) << 24 | (uint32_t)octet(ip_nbo, 1) << 16 | (uint32_t)octet(ip_nbo, 2) << 8 | octet(ip_nbo, 3);
}

bool mesh_relay_tcp_acl_allows(const mesh_relay_tcp_acl_t *a, uint32_t src, bool src_is_node)
{
    if (!src) return a->tailnet_tcp;
    for (int i = 0; i < MESH_RELAY_MAX_PEERS; i++) if (a->peers[i] == src) return a->tcp[i];
    /* Another device's own address: WireGuard took it from that device, not
     * from a peer whose subnet happens to hold it. */
    if (src_is_node) return a->tailnet_tcp;
    uint32_t h = host_order(src);
    int best = -1, best_len = 0;
    for (int i = 0; i < MESH_RELAY_MAX_PEERS; i++) {
        if (!a->peers[i]) continue;
        int n = a->route_count[i] < MESH_RELAY_PEER_ROUTES ? a->route_count[i] : MESH_RELAY_PEER_ROUTES;
        for (int r = 0; r < n; r++) {
            int len = a->routes[i][r].prefix_len;
            if (len < 1 || len > 32) continue;   /* 0.0.0.0/0 (exit node) owns nothing here */
            uint32_t mask = len == 32 ? 0xffffffffu : ~(0xffffffffu >> len);
            if ((h & mask) == (a->routes[i][r].network & mask) && len > best_len) {best = i; best_len = len;}
        }
    }
    return best >= 0 ? a->tcp[best] : a->tailnet_tcp;
}
/* --- mesh relay core (end) --- */

#ifdef ESP_PLATFORM
#include "eth_uplink.h"
#if CONFIG_TSR_BLE_MESH_BRIDGE
#include "ble_bridge.h"
#endif
#include "json_guard.h"
#include "task_reaper.h"
#include "web_ui.h"
#include "esp_attr.h"
#include "esp_heap_caps.h"
#include "esp_log.h"
#include "esp_netif.h"
#include "esp_rom_crc.h"
#include "esp_timer.h"
#include "freertos/FreeRTOS.h"
#include "freertos/idf_additions.h"
#include "freertos/semphr.h"
#include "freertos/task.h"
#include "lwip/pbuf.h"
#include "lwip/netif.h"
#include "lwip/sockets.h"
#include "microlink.h"
#include "tailscale_config.h"
#include "nvs.h"
#include "nvs_params.h"
#include <stdatomic.h>
#include <stdlib.h>

static const char *TAG = "mesh_relay";
#define CFG_MAGIC 0x4d524c31u   /* MRL1 */
#define CFG_VERSION 4
#define OLD_PEERS 4             /* records 1 and 2 */
#define V3_PEERS 5              /* record 3 */
typedef struct {uint32_t magic, version; mesh_relay_config_t config; uint32_t checksum;} cfg_record_t;
_Static_assert(sizeof(mesh_relay_config_t) == 92, "record 4 layout");
typedef struct {
    uint8_t enabled, iface;
    uint16_t tunnel_port;
    uint32_t peers[OLD_PEERS];
    mesh_relay_group_t groups[MESH_RELAY_MAX_GROUPS];
} cfg_v1_t;
typedef struct {uint32_t magic, version; cfg_v1_t config; uint32_t checksum;} cfg_record_v1_t;
typedef struct {
    uint8_t enabled, iface;
    uint16_t tunnel_port;
    uint32_t peers[OLD_PEERS];
    mesh_relay_group_t groups[MESH_RELAY_MAX_GROUPS];
    uint8_t bridge, reserved[3];
} cfg_v2_t;
typedef struct {uint32_t magic, version; cfg_v2_t config; uint32_t checksum;} cfg_record_v2_t;
typedef struct {
    uint8_t enabled, iface;
    uint16_t tunnel_port;
    uint32_t peers[V3_PEERS];
    mesh_relay_group_t groups[MESH_RELAY_MAX_GROUPS];
    uint8_t bridge, tailnet_tcp, peer_tcp[V3_PEERS], reserved[1];
} cfg_v3_t;
typedef struct {uint32_t magic, version; cfg_v3_t config; uint32_t checksum;} cfg_record_v3_t;
_Static_assert(sizeof(cfg_v3_t) == 64, "record 3 layout");
_Static_assert(sizeof(cfg_record_v1_t) != sizeof(cfg_record_v2_t) && sizeof(cfg_record_v1_t) != sizeof(cfg_record_v3_t) &&
               sizeof(cfg_record_v1_t) != sizeof(cfg_record_t) && sizeof(cfg_record_v2_t) != sizeof(cfg_record_v3_t) &&
               sizeof(cfg_record_v2_t) != sizeof(cfg_record_t) && sizeof(cfg_record_v3_t) != sizeof(cfg_record_t),
               "record versions are told apart by size");

static mesh_relay_config_t s_cfg;
static SemaphoreHandle_t s_lock;
static StaticSemaphore_t s_lock_storage;
static atomic_uint s_generation;
static atomic_bool s_running;
static atomic_uint s_to_peers, s_from_peers, s_drop_dup, s_drop_peer, s_drop_group, s_drop_source, s_send_errors;
static atomic_uint s_last_local_s, s_last_peer_s;
#if CONFIG_TSR_BLE_MESH_BRIDGE
static atomic_uint s_ble_port, s_from_ble;
uint16_t mesh_relay_ble_port(void) {return (uint16_t)atomic_load(&s_ble_port);}
#endif
static char s_status[MESH_RELAY_TEXT_LEN] = "Off";
EXT_RAM_BSS_ATTR static uint8_t s_rx[MESH_RELAY_HEADER_LEN + MESH_RELAY_MAX_PAYLOAD + 1];
EXT_RAM_BSS_ATTR static uint8_t s_tx[MESH_RELAY_HEADER_LEN + MESH_RELAY_MAX_PAYLOAD];
EXT_RAM_BSS_ATTR static mesh_relay_seen_t s_seen;

/* Recent local senders (network order), so the client list can ask for the
 * MAC of a node that only ever sends multicast and so never appears in ARP. */
#define RECENT_SOURCES 8
static atomic_uint s_recent_src[RECENT_SOURCES];
static unsigned s_recent_next;

static void note_source(uint32_t src)
{
    for (int i = 0; i < RECENT_SOURCES; i++) if (atomic_load(&s_recent_src[i]) == src) return;
    atomic_store(&s_recent_src[s_recent_next], src);
    s_recent_next = (s_recent_next + 1) % RECENT_SOURCES;
}

size_t mesh_relay_recent_sources(uint32_t *out, size_t max)
{
    size_t n = 0;
    for (int i = 0; i < RECENT_SOURCES && n < max; i++) {
        uint32_t a = atomic_load(&s_recent_src[i]);
        if (a) out[n++] = a;
    }
    return n;
}

static uint32_t now_ms(void) {return (uint32_t)(esp_timer_get_time() / 1000);}
static uint32_t now_s(void) {return (uint32_t)(esp_timer_get_time() / 1000000);}
static uint32_t checksum(const cfg_record_t *r) {return esp_rom_crc32_le(0, (const uint8_t *)r, offsetof(cfg_record_t, checksum));}
static uint32_t checksum_v1(const cfg_record_v1_t *r) {return esp_rom_crc32_le(0, (const uint8_t *)r, offsetof(cfg_record_v1_t, checksum));}
static uint32_t checksum_v2(const cfg_record_v2_t *r) {return esp_rom_crc32_le(0, (const uint8_t *)r, offsetof(cfg_record_v2_t, checksum));}
static uint32_t checksum_v3(const cfg_record_v3_t *r) {return esp_rom_crc32_le(0, (const uint8_t *)r, offsetof(cfg_record_v3_t, checksum));}

static void set_status(const char *fmt, const char *arg)
{
    xSemaphoreTake(s_lock, portMAX_DELAY);
    snprintf(s_status, sizeof s_status, fmt, arg ? arg : "");
    xSemaphoreGive(s_lock);
}

/* An older record into the current settings. Records 1 and 2 had four peers
 * and no TCP flags (tcp NULL): every peer, like the rest of the Tailnet,
 * could use TCP 4403, and keeps it. Record 3 had five peers with their flags. */
static void migrate(mesh_relay_config_t *m, uint8_t enabled, uint8_t iface, uint16_t tunnel_port, const uint32_t *peers,
                    const uint8_t *tcp, int count, const mesh_relay_group_t groups[MESH_RELAY_MAX_GROUPS], uint8_t bridge)
{
    mesh_relay_default_config(m);
    m->enabled = enabled; m->iface = iface; m->tunnel_port = tunnel_port; m->bridge = bridge;
    for (int i = 0; i < count; i++) {m->peers[i] = peers[i]; m->peer_tcp[i] = tcp ? tcp[i] : peers[i] != 0;}
    memcpy(m->groups, groups, sizeof m->groups);
}

static void load(mesh_relay_config_t *c)
{
    mesh_relay_default_config(c);
    nvs_handle_t h;
    if (nvs_open("tsr", NVS_READONLY, &h) != ESP_OK) return;
    union {cfg_record_t v4; cfg_record_v3_t v3; cfg_record_v2_t v2; cfg_record_v1_t v1;} r;
    size_t n = sizeof r;
    /* Fail closed: a damaged record means the defaults (off). */
    esp_err_t err = nvs_get_blob(h, "mrelay_cfg", &r, &n);
    mesh_relay_config_t m;
    if (err == ESP_OK && n == sizeof r.v4 && r.v4.magic == CFG_MAGIC && r.v4.version == CFG_VERSION &&
        r.v4.checksum == checksum(&r.v4) && mesh_relay_config_valid(&r.v4.config, NULL, 0)) *c = r.v4.config;
    else if (err == ESP_OK && n == sizeof r.v3 && r.v3.magic == CFG_MAGIC && r.v3.version == 3 && r.v3.checksum == checksum_v3(&r.v3)) {
        const cfg_v3_t *o = &r.v3.config;
        migrate(&m, o->enabled, o->iface, o->tunnel_port, o->peers, o->peer_tcp, V3_PEERS, o->groups, o->bridge);
        m.tailnet_tcp = o->tailnet_tcp;
        if (!o->reserved[0] && mesh_relay_config_valid(&m, NULL, 0)) *c = m;
    } else if (err == ESP_OK && n == sizeof r.v2 && r.v2.magic == CFG_MAGIC && r.v2.version == 2 && r.v2.checksum == checksum_v2(&r.v2)) {
        const cfg_v2_t *o = &r.v2.config;
        migrate(&m, o->enabled, o->iface, o->tunnel_port, o->peers, NULL, OLD_PEERS, o->groups, o->bridge);
        if (!o->reserved[0] && !o->reserved[1] && !o->reserved[2] && mesh_relay_config_valid(&m, NULL, 0)) *c = m;
    } else if (err == ESP_OK && n == sizeof r.v1 && r.v1.magic == CFG_MAGIC && r.v1.version == 1 && r.v1.checksum == checksum_v1(&r.v1)) {
        /* First build: no bridge byte; it always bridged. */
        const cfg_v1_t *o = &r.v1.config;
        migrate(&m, o->enabled, o->iface, o->tunnel_port, o->peers, NULL, OLD_PEERS, o->groups, 1);
        if (mesh_relay_config_valid(&m, NULL, 0)) *c = m;
    }
    nvs_close(h);
}

static esp_err_t save(const mesh_relay_config_t *c)
{
    cfg_record_t r = {.magic = CFG_MAGIC, .version = CFG_VERSION, .config = *c};
    r.checksum = checksum(&r);
    return nvs_param_set_blob("mrelay_cfg", &r, sizeof r);   /* namespace "tsr"; journaled inside a settings transaction */
}

esp_err_t mesh_relay_store_for_reboot(const mesh_relay_config_t *c, char *why, size_t cap)
{
    if (!mesh_relay_config_valid(c, why, cap)) return ESP_ERR_INVALID_ARG;
    return save(c);
}

static esp_netif_t *local_netif(uint8_t iface)
{
    return iface == MESH_RELAY_IF_AP ? esp_netif_get_handle_from_ifkey("WIFI_AP_DEF") : eth_uplink_service_netif();
}

static bool local_address(uint8_t iface, esp_netif_ip_info_t *info)
{
    esp_netif_t *nif = local_netif(iface);
    return nif && esp_netif_is_netif_up(nif) && esp_netif_get_ip_info(nif, info) == ESP_OK && info->ip.addr != 0;
}

typedef struct {
    int group_fd[MESH_RELAY_MAX_GROUPS];
    int tunnel_fd;
    int ble_fd;   /* loopback socket for frames from the BLE bridge, -1 without it */
    uint32_t local_ip, local_mask;
} sockets_t;

static void close_all(sockets_t *s)
{
    for (int i = 0; i < MESH_RELAY_MAX_GROUPS; i++) if (s->group_fd[i] >= 0) {close(s->group_fd[i]); s->group_fd[i] = -1;}
    if (s->tunnel_fd >= 0) {close(s->tunnel_fd); s->tunnel_fd = -1;}
    if (s->ble_fd >= 0) {close(s->ble_fd); s->ble_fd = -1;}
#if CONFIG_TSR_BLE_MESH_BRIDGE
    atomic_store(&s_ble_port, 0);
#endif
    s->local_ip = s->local_mask = 0;
}

static int bound_socket(uint16_t port)
{
    int fd = socket(AF_INET, SOCK_DGRAM, IPPROTO_UDP);
    if (fd < 0) return -1;
    int one = 1;
    setsockopt(fd, SOL_SOCKET, SO_REUSEADDR, &one, sizeof one);
    struct sockaddr_in a = {.sin_family = AF_INET, .sin_port = htons(port), .sin_addr.s_addr = htonl(INADDR_ANY)};
    if (bind(fd, (struct sockaddr *)&a, sizeof a) != 0) {close(fd); return -1;}
    return fd;
}

static bool open_all(const mesh_relay_config_t *c, const esp_netif_ip_info_t *info, sockets_t *s)
{
    s->tunnel_fd = bound_socket(c->tunnel_port);
    if (s->tunnel_fd < 0) {set_status("Cannot open the tunnel port (in use?)%s", NULL); return false;}
    for (int i = 0; i < MESH_RELAY_MAX_GROUPS; i++) {
        if (!c->groups[i].port) continue;
        int owner = mesh_relay_port_owner(c, c->groups[i].port);
        int fd = owner == i ? bound_socket(c->groups[i].port) : s->group_fd[owner];
        if (fd < 0) {set_status("Cannot open a group port (in use?)%s", NULL); return false;}
        if (owner == i) s->group_fd[i] = fd;   /* other groups of the port share the owner's socket */
        struct ip_mreq m = {.imr_multiaddr.s_addr = c->groups[i].group, .imr_interface.s_addr = info->ip.addr};
        if (setsockopt(fd, IPPROTO_IP, IP_ADD_MEMBERSHIP, &m, sizeof m) != 0) {set_status("Cannot join the group%s", NULL); return false;}
        if (owner != i) continue;
        struct in_addr out = {.s_addr = info->ip.addr};
        uint8_t ttl = 1, loop = 0;
        /* Best effort: the source check below also drops our own datagrams. */
        setsockopt(fd, IPPROTO_IP, IP_MULTICAST_IF, &out, sizeof out);
        setsockopt(fd, IPPROTO_IP, IP_MULTICAST_TTL, &ttl, sizeof ttl);
        setsockopt(fd, IPPROTO_IP, IP_MULTICAST_LOOP, &loop, sizeof loop);
    }
    s->local_ip = info->ip.addr;
    s->local_mask = info->netmask.addr;
#if CONFIG_TSR_BLE_MESH_BRIDGE
    /* Frames from the nRF52 node arrive on a loopback port the bridge sends to. */
    if (mesh_relay_port_owner(c, MESH_RELAY_DEFAULT_PORT) >= 0) {
        s->ble_fd = socket(AF_INET, SOCK_DGRAM, IPPROTO_UDP);
        struct sockaddr_in a = {.sin_family = AF_INET, .sin_port = 0, .sin_addr.s_addr = htonl(INADDR_LOOPBACK)};
        socklen_t alen = sizeof a;
        if (s->ble_fd < 0 || bind(s->ble_fd, (struct sockaddr *)&a, sizeof a) != 0 ||
            getsockname(s->ble_fd, (struct sockaddr *)&a, &alen) != 0) {
            set_status("Cannot open the BLE bridge port%s", NULL);
            return false;
        }
        atomic_store(&s_ble_port, ntohs(a.sin_port));
    }
#endif
    return true;
}

static int family_size(const mesh_relay_config_t *c, uint16_t port)
{
    int n = 0;
    for (int i = 0; i < MESH_RELAY_MAX_GROUPS; i++) if (c->groups[i].port == port) n++;
    return n;
}

/* Send to every group of the owner's port through the owner's socket. */
static void emit_local(const mesh_relay_config_t *c, const sockets_t *s, int owner, const uint8_t *data, size_t len)
{
    uint16_t port = c->groups[owner].port;
    for (int i = 0; i < MESH_RELAY_MAX_GROUPS; i++) {
        if (c->groups[i].port != port) continue;
        struct sockaddr_in to = {.sin_family = AF_INET, .sin_port = htons(port), .sin_addr.s_addr = c->groups[i].group};
        if (sendto(s->group_fd[owner], data, len, 0, (struct sockaddr *)&to, sizeof to) < 0) atomic_fetch_add(&s_send_errors, 1);
    }
}

static void to_peers(const mesh_relay_config_t *c, const sockets_t *s, uint32_t group, uint16_t port,
                     const uint8_t *data, size_t n)
{
    size_t len = mesh_relay_encap(group, port, data, n, s_tx, sizeof s_tx);
    for (int i = 0; len && i < MESH_RELAY_MAX_PEERS; i++) {
        if (!c->peers[i]) continue;
        struct sockaddr_in to = {.sin_family = AF_INET, .sin_port = htons(c->tunnel_port), .sin_addr.s_addr = c->peers[i]};
        if (sendto(s->tunnel_fd, s_tx, len, 0, (struct sockaddr *)&to, sizeof to) < 0) atomic_fetch_add(&s_send_errors, 1);
        else atomic_fetch_add(&s_to_peers, 1);
    }
}

static void from_local(const mesh_relay_config_t *c, const sockets_t *s, int index)
{
    struct sockaddr_in from;
    socklen_t flen = sizeof from;
    int n = recvfrom(s->group_fd[index], s_rx, sizeof s_rx, 0, (struct sockaddr *)&from, &flen);
    if (n < 0) return;
    uint32_t src = from.sin_addr.s_addr;
    /* Only hosts of the local subnet, never the gateway itself (its own re-sent datagrams). */
    if (src == s->local_ip || (src & s->local_mask) != (s->local_ip & s->local_mask) || n > MESH_RELAY_MAX_PAYLOAD) {
        atomic_fetch_add(&s_drop_source, 1);
        return;
    }
    note_source(src);
    const mesh_relay_group_t *g = &c->groups[index];
    if (mesh_relay_seen(&s_seen, mesh_relay_hash(g->port, s_rx, (size_t)n), now_ms())) {
        atomic_fetch_add(&s_drop_dup, 1);
        return;
    }
    /* A port with several groups: the datagram's own group is unknown (no
     * IP_PKTINFO), so it goes to all of them; receivers drop the repeat by
     * packet id and the sender drops its own packet. */
    if (c->bridge && family_size(c, g->port) > 1) emit_local(c, s, index, s_rx, (size_t)n);
    to_peers(c, s, g->group, g->port, s_rx, (size_t)n);
#if CONFIG_TSR_BLE_MESH_BRIDGE
    if (g->port == MESH_RELAY_DEFAULT_PORT) ble_bridge_send(s_rx, (size_t)n);
#endif
    atomic_store(&s_last_local_s, now_s());
}

static void from_peer(const mesh_relay_config_t *c, const sockets_t *s)
{
    struct sockaddr_in from;
    socklen_t flen = sizeof from;
    int n = recvfrom(s->tunnel_fd, s_rx, sizeof s_rx, 0, (struct sockaddr *)&from, &flen);
    if (n < 0) return;
    if (!mesh_relay_is_peer(c, from.sin_addr.s_addr)) {atomic_fetch_add(&s_drop_peer, 1); return;}
    uint32_t group;
    uint16_t port;
    const uint8_t *payload;
    size_t plen;
    int index = -1;
    /* The frame's group is informational: the port selects the family. */
    if (mesh_relay_decap(s_rx, (size_t)n, &group, &port, &payload, &plen)) index = mesh_relay_port_owner(c, port);
    if (index < 0 || s->group_fd[index] < 0) {atomic_fetch_add(&s_drop_group, 1); return;}
    /* Recorded so the copy coming back from the LAN (or from another peer) is not relayed again. */
    if (mesh_relay_seen(&s_seen, mesh_relay_hash(port, payload, plen), now_ms())) {
        atomic_fetch_add(&s_drop_dup, 1);
        return;
    }
    unsigned errors = atomic_load(&s_send_errors);
    emit_local(c, s, index, payload, plen);
    if (atomic_load(&s_send_errors) == errors) atomic_fetch_add(&s_from_peers, 1);
#if CONFIG_TSR_BLE_MESH_BRIDGE
    if (port == MESH_RELAY_DEFAULT_PORT) ble_bridge_send(payload, plen);
#endif
    atomic_store(&s_last_peer_s, now_s());
}

#if CONFIG_TSR_BLE_MESH_BRIDGE
/* A frame from the nRF52 node: to the LAN groups of port 4403 and to the peers. */
static void from_ble(const mesh_relay_config_t *c, const sockets_t *s)
{
    struct sockaddr_in from;
    socklen_t flen = sizeof from;
    int n = recvfrom(s->ble_fd, s_rx, sizeof s_rx, 0, (struct sockaddr *)&from, &flen);
    if (n <= 0) return;
    int owner = mesh_relay_port_owner(c, MESH_RELAY_DEFAULT_PORT);
    if (from.sin_addr.s_addr != htonl(INADDR_LOOPBACK) || n > MESH_RELAY_MAX_PAYLOAD || owner < 0) {
        atomic_fetch_add(&s_drop_source, 1);
        return;
    }
    /* Recorded so the copy coming back from a peer is not sent again. */
    if (mesh_relay_seen(&s_seen, mesh_relay_hash(MESH_RELAY_DEFAULT_PORT, s_rx, (size_t)n), now_ms())) {
        atomic_fetch_add(&s_drop_dup, 1);
        return;
    }
    emit_local(c, s, owner, s_rx, (size_t)n);
    to_peers(c, s, c->groups[owner].group, MESH_RELAY_DEFAULT_PORT, s_rx, (size_t)n);
    atomic_fetch_add(&s_from_ble, 1);
    atomic_store(&s_last_local_s, now_s());
}
#endif

static void worker(void *arg)
{
    (void)arg;
    sockets_t s;
    for (int i = 0; i < MESH_RELAY_MAX_GROUPS; i++) s.group_fd[i] = -1;
    s.tunnel_fd = -1;
    s.ble_fd = -1;
    s.local_ip = s.local_mask = 0;
    unsigned generation = UINT32_MAX;
    mesh_relay_config_t c;
    mesh_relay_default_config(&c);
    uint32_t retry_at = 0;
    memset(&s_seen, 0, sizeof s_seen);
    for (;;) {
        unsigned now_generation = atomic_load(&s_generation);
        if (now_generation != generation) {
            xSemaphoreTake(s_lock, portMAX_DELAY);
            c = s_cfg;
            xSemaphoreGive(s_lock);
            generation = now_generation;
            close_all(&s);
            retry_at = 0;
            if (!c.enabled) {
                /* Exit only if still off: apply() starts a task only while none runs. */
                xSemaphoreTake(s_lock, portMAX_DELAY);
                bool still_off = !s_cfg.enabled;
                if (still_off) {atomic_store(&s_running, false); snprintf(s_status, sizeof s_status, "Off");}
                xSemaphoreGive(s_lock);
                if (still_off) break;
                generation = UINT32_MAX;
                continue;
            }
        }
        esp_netif_ip_info_t info;
        bool have = local_address(c.iface, &info);
        if (s.tunnel_fd >= 0 && (!have || info.ip.addr != s.local_ip || info.netmask.addr != s.local_mask)) close_all(&s);
        if (s.tunnel_fd < 0) {
            if (!have) set_status("Waiting for an address on the %s interface", c.iface == MESH_RELAY_IF_AP ? "AP" : "uplink");
            else if (now_s() >= retry_at) {
                if (open_all(&c, &info, &s)) {
                    char addr[16];
                    esp_ip4addr_ntoa(&info.ip, addr, sizeof addr);
                    set_status("Relaying on %s", addr);
                    ESP_LOGI(TAG, "relaying on %s", addr);
                } else {
                    close_all(&s);
                    retry_at = now_s() + 10;
                }
            }
            if (s.tunnel_fd < 0) {vTaskDelay(pdMS_TO_TICKS(2000)); continue;}
        }
        fd_set rd;
        FD_ZERO(&rd);
        int maxfd = s.tunnel_fd;
        FD_SET(s.tunnel_fd, &rd);
        for (int i = 0; i < MESH_RELAY_MAX_GROUPS; i++)
            if (s.group_fd[i] >= 0) {FD_SET(s.group_fd[i], &rd); if (s.group_fd[i] > maxfd) maxfd = s.group_fd[i];}
        if (s.ble_fd >= 0) {FD_SET(s.ble_fd, &rd); if (s.ble_fd > maxfd) maxfd = s.ble_fd;}
        struct timeval tv = {.tv_sec = 2, .tv_usec = 0};
        int ready = select(maxfd + 1, &rd, NULL, NULL, &tv);
        if (ready <= 0) continue;
        if (FD_ISSET(s.tunnel_fd, &rd)) from_peer(&c, &s);
        for (int i = 0; i < MESH_RELAY_MAX_GROUPS; i++)
            if (s.group_fd[i] >= 0 && FD_ISSET(s.group_fd[i], &rd)) from_local(&c, &s, i);
#if CONFIG_TSR_BLE_MESH_BRIDGE
        if (s.ble_fd >= 0 && FD_ISSET(s.ble_fd, &rd)) from_ble(&c, &s);
#endif
    }
    close_all(&s);
    task_reaper_self_delete();
}

/* Caller holds no lock. Starts the task when enabled and not running; a
 * running task picks up the new generation itself and exits when off. */
/* TCP 4403 from the tunnel (mesh_relay.h). The TCP/IP core reads s_acl under
 * s_acl_mux; while s_acl_open nothing is filtered and no task runs. */
static portMUX_TYPE s_acl_mux = portMUX_INITIALIZER_UNLOCKED;
static mesh_relay_tcp_acl_t s_acl;
static atomic_bool s_acl_open = true;
static SemaphoreHandle_t s_acl_build_lock;
static StaticSemaphore_t s_acl_build_storage;
static TaskHandle_t s_acl_task;
static atomic_uint s_tcp_blocked, s_tcp_blocked_ip, s_tcp_blocked_s;

/* Rebuilds the filter from the settings. with_routes asks microlink for the
 * subnets the listed peers advertise; otherwise (or without the Tailscale
 * lease) a peer keeps the subnets last seen for its address. Task context
 * only, never the TCP/IP core. */
static void acl_update(bool with_routes)
{
    EXT_RAM_BSS_ATTR static mesh_relay_tcp_acl_t next;   /* under s_acl_build_lock; task context only */
    static microlink_peer_info_t info;
    xSemaphoreTake(s_acl_build_lock, portMAX_DELAY);
    xSemaphoreTake(s_lock, portMAX_DELAY);
    mesh_relay_tcp_acl_from_config(&s_cfg, &next);
    xSemaphoreGive(s_lock);
    bool fresh = false;
    if (with_routes && !mesh_relay_tcp_acl_open(&next) && tailscale_lifecycle_try_acquire()) {
        microlink_t *ml = tailscale_get_microlink();
        int count = ml ? microlink_get_peer_count(ml) : 0;
        for (int i = 0; i < count; i++) {
            if (microlink_get_peer_info(ml, i, &info) != ESP_OK || !info.vpn_ip) continue;
            uint32_t ip = lwip_htonl(info.vpn_ip);
            int n = info.subnet_route_count < MESH_RELAY_PEER_ROUTES ? info.subnet_route_count : MESH_RELAY_PEER_ROUTES;
            for (int j = 0; j < MESH_RELAY_MAX_PEERS; j++) {
                if (next.peers[j] != ip) continue;
                for (int r = 0; r < n; r++)
                    next.routes[j][r] = (mesh_relay_route_t){.network = info.subnet_routes[r].network,
                                                             .prefix_len = info.subnet_routes[r].prefix_len};
                next.route_count[j] = (uint8_t)n;
            }
        }
        tailscale_lifecycle_release();
        fresh = true;
    }
    portENTER_CRITICAL(&s_acl_mux);
    for (int j = 0; !fresh && j < MESH_RELAY_MAX_PEERS; j++)
        for (int k = 0; next.peers[j] && k < MESH_RELAY_MAX_PEERS; k++)
            if (s_acl.peers[k] == next.peers[j]) {
                memcpy(next.routes[j], s_acl.routes[k], sizeof next.routes[j]);
                next.route_count[j] = s_acl.route_count[k];
            }
    s_acl = next;
    portEXIT_CRITICAL(&s_acl_mux);
    atomic_store(&s_acl_open, mesh_relay_tcp_acl_open(&next));
    xSemaphoreGive(s_acl_build_lock);
}

/* Follows the peers' advertised subnets; started the first time a setting
 * restricts TCP 4403. */
static void acl_task(void *arg)
{
    (void)arg;
    for (;;) {
        acl_update(true);
        ulTaskNotifyTake(pdTRUE, pdMS_TO_TICKS(10000));
    }
}

bool mesh_relay_tunnel_input_allowed(struct pbuf *p, struct netif *input)
{
    if (atomic_load(&s_acl_open) || !p || !input || input->name[0] != 'w' || input->name[1] != 'g') return true;
    uint8_t ip[20], tcp[14];
    if (pbuf_copy_partial(p, ip, sizeof ip, 0) != sizeof ip || (ip[0] >> 4) != 4 || ip[9] != 6) return true;
    if (((ip[6] & 0x1f) << 8 | ip[7]) != 0) return true;   /* a later fragment: the first one carries the ports */
    unsigned hlen = (ip[0] & 15) * 4u;
    u16_t got = hlen >= 20 ? pbuf_copy_partial(p, tcp, sizeof tcp, (u16_t)hlen) : 0;
    if (got < 4 || ((unsigned)tcp[2] << 8 | tcp[3]) != MESH_RELAY_APP_PORT) return true;   /* lwIP drops a cut header */
    uint32_t src;
    memcpy(&src, ip + 12, sizeof src);
    bool node = microlink_wg_has_peer_ip(input, src);
    portENTER_CRITICAL(&s_acl_mux);
    bool ok = mesh_relay_tcp_acl_allows(&s_acl, src, node);
    portEXIT_CRITICAL(&s_acl_mux);
    if (!ok && got >= 14 && (tcp[13] & 0x12) == 0x02) {   /* SYN without ACK: a connection attempt */
        uint32_t t = now_s();
        atomic_fetch_add(&s_tcp_blocked, 1);
        atomic_store(&s_tcp_blocked_ip, src);
        atomic_store(&s_tcp_blocked_s, t ? t : 1);
    }
    return ok;
}

static void apply(void)
{
    atomic_fetch_add(&s_generation, 1);
    acl_update(false);
    if (!atomic_load(&s_acl_open)) {
        if (s_acl_task) xTaskNotifyGive(s_acl_task);
        else if (xTaskCreateWithCaps(acl_task, "mrelay_acl", 3072, NULL, 3, &s_acl_task, MALLOC_CAP_SPIRAM) != pdPASS) {
            s_acl_task = NULL;   /* the filter still works by address; a listed peer's subnets count as other Tailnet devices */
            ESP_LOGW(TAG, "TCP %d filter: subnet task not started", MESH_RELAY_APP_PORT);
        }
    }
    xSemaphoreTake(s_lock, portMAX_DELAY);
    bool start = s_cfg.enabled && !atomic_load(&s_running);
    if (start) atomic_store(&s_running, true);
    xSemaphoreGive(s_lock);
    if (!start) return;
    if (xTaskCreateWithCaps(worker, "mesh_relay", 4096, NULL, 4, NULL, MALLOC_CAP_SPIRAM) != pdPASS) {
        atomic_store(&s_running, false);
        set_status("Not started: out of memory%s", NULL);
        ESP_LOGW(TAG, "task not started");
    }
}

void mesh_relay_init(void)
{
    if (!s_lock) s_lock = xSemaphoreCreateMutexStatic(&s_lock_storage);
    if (!s_acl_build_lock) s_acl_build_lock = xSemaphoreCreateMutexStatic(&s_acl_build_storage);
    load(&s_cfg);
    apply();
}

static esp_err_t get_relay(httpd_req_t *req)
{
    if (web_ui_require_auth(req) != ESP_OK) return ESP_FAIL;
    cJSON *root = cJSON_CreateObject();
    char text[MESH_RELAY_TEXT_LEN];
    xSemaphoreTake(s_lock, portMAX_DELAY);
    mesh_relay_config_t c = s_cfg;
    cJSON_AddStringToObject(root, "status", s_status);
    xSemaphoreGive(s_lock);
    cJSON_AddBoolToObject(root, "enabled", c.enabled);
    cJSON_AddBoolToObject(root, "bridge_groups", c.bridge);
    cJSON_AddStringToObject(root, "interface", c.iface == MESH_RELAY_IF_AP ? "ap" : "uplink");
    /* One entry per peer field, empty ones included: {"ip": "100.64.0.2", "tcp": true}. */
    cJSON *list = cJSON_AddArrayToObject(root, "peers");
    for (int i = 0; list && i < MESH_RELAY_MAX_PEERS; i++) {
        cJSON *peer = cJSON_CreateObject();
        if (!peer) break;
        char ip[16] = "";
        if (c.peers[i]) {struct in_addr a = {.s_addr = c.peers[i]}; inet_ntoa_r(a, ip, sizeof ip);}
        cJSON_AddStringToObject(peer, "ip", ip);
        cJSON_AddBoolToObject(peer, "tcp", c.peer_tcp[i]);
        cJSON_AddItemToArray(list, peer);
    }
    cJSON_AddBoolToObject(root, "tailnet_tcp", c.tailnet_tcp);
    cJSON_AddNumberToObject(root, "app_port", MESH_RELAY_APP_PORT);
    uint32_t blocked_s = atomic_load(&s_tcp_blocked_s);
    cJSON_AddNumberToObject(root, "tcp_blocked", atomic_load(&s_tcp_blocked));
    if (blocked_s) {
        char ip[16];
        struct in_addr a = {.s_addr = atomic_load(&s_tcp_blocked_ip)};
        inet_ntoa_r(a, ip, sizeof ip);
        cJSON_AddStringToObject(root, "tcp_blocked_from", ip);
    }
    cJSON_AddNumberToObject(root, "tcp_blocked_ago_s", blocked_s ? (double)(now_s() - blocked_s) : -1);
    mesh_relay_format_groups(c.groups, text, sizeof text);
    cJSON_AddStringToObject(root, "groups", text);
    cJSON_AddNumberToObject(root, "tunnel_port", c.tunnel_port);
    cJSON_AddBoolToObject(root, "running", atomic_load(&s_running));
    cJSON_AddNumberToObject(root, "to_peers", atomic_load(&s_to_peers));
    cJSON_AddNumberToObject(root, "from_peers", atomic_load(&s_from_peers));
    cJSON_AddNumberToObject(root, "dropped_duplicate", atomic_load(&s_drop_dup));
    cJSON_AddNumberToObject(root, "dropped_unknown_peer", atomic_load(&s_drop_peer));
    cJSON_AddNumberToObject(root, "dropped_unknown_group", atomic_load(&s_drop_group));
    cJSON_AddNumberToObject(root, "dropped_source", atomic_load(&s_drop_source));
    cJSON_AddNumberToObject(root, "send_errors", atomic_load(&s_send_errors));
#if CONFIG_TSR_BLE_MESH_BRIDGE
    cJSON_AddNumberToObject(root, "from_ble", atomic_load(&s_from_ble));
    cJSON_AddBoolToObject(root, "peers_optional", true);
#endif
    uint32_t t = now_s(), local = atomic_load(&s_last_local_s), peer = atomic_load(&s_last_peer_s);
    cJSON_AddNumberToObject(root, "last_local_ago_s", local ? (double)(t - local) : -1);
    cJSON_AddNumberToObject(root, "last_peer_ago_s", peer ? (double)(t - peer) : -1);
    char *out = cJSON_PrintUnformatted(root);
    cJSON_Delete(root);
    if (!out) {httpd_resp_send_500(req); return ESP_FAIL;}
    httpd_resp_set_type(req, "application/json");
    httpd_resp_set_hdr(req, "Cache-Control", "no-store");
    esp_err_t err = httpd_resp_sendstr(req, out);
    cJSON_free(out);
    return err;
}

static esp_err_t post_relay(httpd_req_t *req)
{
    if (web_ui_require_auth(req) != ESP_OK) return ESP_FAIL;
    char body[1536];   /* ten peers with their flags fit in about 700 bytes */
    int total = req->content_len, received = 0;
    bool ok = total > 0 && total < (int)sizeof body;
    while (ok && received < total) {int n = httpd_req_recv(req, body + received, total - received); if (n <= 0) ok = false; else received += n;}
    body[ok ? received : 0] = 0;
    cJSON *root = ok ? json_guard_parse(body) : NULL;
    char why[96] = "invalid request";
    mesh_relay_config_t next;
    xSemaphoreTake(s_lock, portMAX_DELAY);
    next = s_cfg;
    xSemaphoreGive(s_lock);
    const cJSON *enabled = cJSON_GetObjectItemCaseSensitive(root, "enabled");
    const cJSON *iface = cJSON_GetObjectItemCaseSensitive(root, "interface");
    const cJSON *peers = cJSON_GetObjectItemCaseSensitive(root, "peers");
    const cJSON *groups = cJSON_GetObjectItemCaseSensitive(root, "groups");
    const cJSON *port = cJSON_GetObjectItemCaseSensitive(root, "tunnel_port");
    const cJSON *bridge = cJSON_GetObjectItemCaseSensitive(root, "bridge_groups");   /* optional: absent keeps it */
    const cJSON *tailnet_tcp = cJSON_GetObjectItemCaseSensitive(root, "tailnet_tcp");   /* optional: absent keeps it */
    ok = cJSON_IsObject(root) && cJSON_IsBool(enabled) && cJSON_IsString(iface) && (cJSON_IsString(peers) || cJSON_IsArray(peers)) &&
         cJSON_IsString(groups) && cJSON_IsNumber(port);
    if (ok) {
        next.enabled = cJSON_IsTrue(enabled);
        if (!strcmp(iface->valuestring, "ap")) next.iface = MESH_RELAY_IF_AP;
        else if (!strcmp(iface->valuestring, "uplink")) next.iface = MESH_RELAY_IF_UPLINK;
        else {ok = false; snprintf(why, sizeof why, "interface must be uplink or ap");}
    }
    if (ok && (port->valuedouble < 1 || port->valuedouble > 65535 || port->valuedouble != (int)port->valuedouble)) {
        ok = false;
        snprintf(why, sizeof why, "tunnel port must be 1-65535");
    }
    if (ok && bridge && !cJSON_IsBool(bridge)) {ok = false; snprintf(why, sizeof why, "bridge_groups must be true or false");}
    if (ok) next.tunnel_port = (uint16_t)port->valueint;
    if (ok && bridge) next.bridge = cJSON_IsTrue(bridge);
    if (ok && tailnet_tcp && !cJSON_IsBool(tailnet_tcp)) {ok = false; snprintf(why, sizeof why, "tailnet_tcp must be true or false");}
    if (ok && tailnet_tcp) next.tailnet_tcp = cJSON_IsTrue(tailnet_tcp);
    if (ok && cJSON_IsArray(peers)) {
        /* [{"ip": "100.64.0.2", "tcp": true}, ...]: one entry per field, "" for an empty one. */
        if (cJSON_GetArraySize(peers) > MESH_RELAY_MAX_PEERS) {ok = false; snprintf(why, sizeof why, "at most %d peers", MESH_RELAY_MAX_PEERS);}
        memset(next.peers, 0, sizeof next.peers);
        memset(next.peer_tcp, 0, sizeof next.peer_tcp);
        int i = 0;
        const cJSON *entry;
        cJSON_ArrayForEach(entry, peers) {
            if (!ok) break;
            const cJSON *ip = cJSON_GetObjectItemCaseSensitive(entry, "ip");
            const cJSON *tcp = cJSON_GetObjectItemCaseSensitive(entry, "tcp");
            if (!cJSON_IsObject(entry) || !cJSON_IsString(ip) || (tcp && !cJSON_IsBool(tcp))) {
                ok = false;
                snprintf(why, sizeof why, "each peer needs \"ip\" and an optional \"tcp\" true or false");
                break;
            }
            ok = mesh_relay_parse_peer(ip->valuestring, &next.peers[i], why, sizeof why);
            next.peer_tcp[i] = ok && next.peers[i] && cJSON_IsTrue(tcp);
            i++;
        }
    } else if (ok) {
        /* Older form, "100.64.0.2, 100.64.0.3": a peer already listed keeps its
         * TCP flag, a new one gets the relay only. */
        mesh_relay_config_t old = next;
        ok = mesh_relay_parse_peers(peers->valuestring, next.peers, why, sizeof why);
        for (int i = 0; ok && i < MESH_RELAY_MAX_PEERS; i++) {
            next.peer_tcp[i] = 0;
            for (int j = 0; next.peers[i] && j < MESH_RELAY_MAX_PEERS; j++)
                if (old.peers[j] == next.peers[i]) next.peer_tcp[i] = old.peer_tcp[j];
        }
    }
    if (ok) ok = mesh_relay_parse_groups(groups->valuestring, next.groups, why, sizeof why);
    cJSON_Delete(root);
    if (ok) ok = mesh_relay_config_valid(&next, why, sizeof why);
    esp_err_t err = ESP_OK;
    if (ok) {
        xSemaphoreTake(s_lock, portMAX_DELAY);
        bool changed = memcmp(&s_cfg, &next, sizeof next) != 0;
        if (changed) err = save(&next);   /* persist before publishing */
        if (changed && err == ESP_OK) s_cfg = next;
        xSemaphoreGive(s_lock);
        if (changed && err == ESP_OK) {apply(); ESP_LOGI(TAG, "%s", next.enabled ? "on" : "off");}
    }
    httpd_resp_set_type(req, "application/json");
    if (!ok || err != ESP_OK) {
        httpd_resp_set_status(req, ok ? "500 Internal Server Error" : "400 Bad Request");
        cJSON *r = cJSON_CreateObject();
        cJSON_AddBoolToObject(r, "ok", false);
        cJSON_AddStringToObject(r, "error", ok ? esp_err_to_name(err) : why);
        char *text = cJSON_PrintUnformatted(r);
        cJSON_Delete(r);
        esp_err_t e = httpd_resp_sendstr(req, text ? text : "{\"ok\":false}");
        cJSON_free(text);
        return e;
    }
    return httpd_resp_sendstr(req, "{\"ok\":true}");
}

esp_err_t mesh_relay_register_http(httpd_handle_t server)
{
    const httpd_uri_t routes[] = {
        {.uri = "/api/mesh-relay", .method = HTTP_GET, .handler = get_relay},
        {.uri = "/api/mesh-relay", .method = HTTP_POST, .handler = post_relay}};
    for (unsigned i = 0; i < sizeof routes / sizeof routes[0]; i++) {
        esp_err_t err = httpd_register_uri_handler(server, &routes[i]);
        if (err != ESP_OK) return err;
    }
    return ESP_OK;
}
#endif
