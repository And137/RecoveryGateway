/* SPDX-License-Identifier: GPL-3.0-only
 * Copyright (C) 2026 And137. Added 2026-12-01 to a modified copy of
 * RecoveryGateway, Mattboxx Edition (Copyright (C) 2026 Mattboxx); see LICENSE
 * and LICENSE-EXCEPTION.md. */
/* BLE bridge for one Meshtastic nRF52 node: see ble_bridge.h. */
#include "ble_bridge.h"
#include <ctype.h>
#include <errno.h>
#include <stdio.h>
#include <string.h>

/* --- ble bridge core (begin) --- */
int ble_bridge_reassemble(ble_bridge_rx_t *rx, const uint8_t *frag, size_t len, const uint8_t **frame)
{
    if (!rx || !frag || !len) return -1;
    uint8_t h = frag[0];
    if (h & BLE_BRIDGE_FRAG_FIRST) {
        rx->len = 0;
        rx->seq = h & BLE_BRIDGE_FRAG_SEQ;
    } else if (rx->seq < 0 || (h & BLE_BRIDGE_FRAG_SEQ) != rx->seq) {
        rx->seq = -1;   /* the start of this frame was lost: wait for the next first fragment */
        return -1;
    }
    size_t n = len - 1;
    if (rx->len + n > sizeof rx->buf) {rx->seq = -1; return -1;}
    memcpy(rx->buf + rx->len, frag + 1, n);
    rx->len += n;
    if (!(h & BLE_BRIDGE_FRAG_LAST)) return 0;
    rx->seq = -1;
    if (!rx->len) return -1;
    if (frame) *frame = rx->buf;
    return (int)rx->len;
}

int ble_proxy_feed(ble_proxy_rx_t *rx, uint8_t byte, const uint8_t **frame)
{
    if (!rx) return 0;
    switch (rx->state) {
    case 0: if (byte == BLE_PROXY_START1) rx->state = 1; return 0;
    case 1: rx->state = byte == BLE_PROXY_START2 ? 2 : byte == BLE_PROXY_START1 ? 1 : 0; return 0;
    case 2: rx->need = (size_t)byte << 8; rx->state = 3; return 0;
    case 3:
        rx->need |= byte;
        rx->have = 0;
        rx->state = rx->need && rx->need <= sizeof rx->buf ? 4 : 0;
        return 0;
    default:
        rx->buf[rx->have++] = byte;
        if (rx->have < rx->need) return 0;
        rx->state = 0;
        if (frame) *frame = rx->buf;
        return (int)rx->need;
    }
}

static int hex_digit(char c)
{
    if (c >= '0' && c <= '9') return c - '0';
    c = (char)tolower((unsigned char)c);
    return c >= 'a' && c <= 'f' ? c - 'a' + 10 : -1;
}

bool ble_bridge_parse_address(const char *text, uint8_t addr[6], bool *any)
{
    if (!text || !addr || !any) return false;
    while (*text == ' ') text++;
    size_t n = strlen(text);
    while (n && text[n - 1] == ' ') n--;
    if (!n) {memset(addr, 0, 6); *any = true; return true;}
    if (n != 17) return false;
    for (int i = 0; i < 6; i++) {
        int hi = hex_digit(text[i * 3]), lo = hex_digit(text[i * 3 + 1]);
        if (hi < 0 || lo < 0) return false;
        if (i < 5 && text[i * 3 + 2] != ':' && text[i * 3 + 2] != '-') return false;
        addr[i] = (uint8_t)(hi << 4 | lo);
    }
    *any = false;
    return true;
}
/* --- ble bridge core (end) --- */

#if defined(ESP_PLATFORM) && CONFIG_TSR_BLE_MESH_BRIDGE
#include "json_guard.h"
#include "mesh_relay.h"
#include "web_ui.h"
#include "esp_coexist.h"
#include "esp_heap_caps.h"
#include "esp_log.h"
#include "esp_rom_crc.h"
#include "esp_timer.h"
#include "freertos/FreeRTOS.h"
#include "freertos/idf_additions.h"
#include "freertos/queue.h"
#include "freertos/semphr.h"
#include "freertos/task.h"
#include "host/ble_hs.h"
#include "host/ble_store.h"
#include "host/util/util.h"
#include "lwip/sockets.h"
#include "nimble/nimble_port.h"
#include "nimble/nimble_port_freertos.h"
#include "nimble/nimble_npl.h"
#include "services/gap/ble_svc_gap.h"
#include "services/gatt/ble_svc_gatt.h"
#include "nvs.h"
#include <stdatomic.h>

void ble_store_config_init(void);

static const char *TAG = "ble_bridge";
#define CFG_MAGIC 0x424c4231u   /* BLB1 */
#define QUEUE_DEPTH 12
#define TEXT_LEN 96

typedef struct {
    uint8_t enabled;
    uint8_t any;        /* 1 = first node that advertises the service */
    uint8_t addr[6];    /* display order (AA:BB:...) */
    uint8_t has_pin;
    uint8_t proxy;      /* 1 = TCP proxy on port 4403 (was reserved, 0 in older records) */
    uint8_t reserved[2];
    uint32_t pin;
} cfg_t;
typedef struct {uint32_t magic, version; cfg_t config; uint32_t checksum;} cfg_record_t;
typedef struct {uint16_t len; uint8_t data[BLE_BRIDGE_MAX_FRAME];} frame_t;

/* b1e5f000-1377-4f2a-8c3d-6d6573682b37 and its characteristics b1e5f001 / b1e5f002. */
static const ble_uuid128_t SVC_UUID = BLE_UUID128_INIT(0x37, 0x2b, 0x68, 0x73, 0x65, 0x6d, 0x3d, 0x8c,
                                                       0x2a, 0x4f, 0x77, 0x13, 0x00, 0xf0, 0xe5, 0xb1);
static const ble_uuid128_t TO_NODE_UUID = BLE_UUID128_INIT(0x37, 0x2b, 0x68, 0x73, 0x65, 0x6d, 0x3d, 0x8c,
                                                           0x2a, 0x4f, 0x77, 0x13, 0x01, 0xf0, 0xe5, 0xb1);
static const ble_uuid128_t FROM_NODE_UUID = BLE_UUID128_INIT(0x37, 0x2b, 0x68, 0x73, 0x65, 0x6d, 0x3d, 0x8c,
                                                             0x2a, 0x4f, 0x77, 0x13, 0x02, 0xf0, 0xe5, 0xb1);

static cfg_t s_cfg;
static SemaphoreHandle_t s_lock;
static StaticSemaphore_t s_lock_storage;
static QueueHandle_t s_queue;
static bool s_stack_started;
static atomic_bool s_synced;
static uint8_t s_own_addr_type;
static char s_status[TEXT_LEN] = "Off";
static char s_peer_text[24] = "";
static char s_error[TEXT_LEN] = "";   /* why the last link setup failed */

/* Link state: written by the NimBLE host task, read by the send task. */
static atomic_uint s_conn = BLE_HS_CONN_HANDLE_NONE;
static atomic_bool s_ready;          /* subscribed: frames may flow */
static atomic_uint s_mtu = 23;
static uint16_t s_svc_start, s_svc_end, s_to_handle, s_from_handle;
/* The standard Meshtastic service (6ba1b218-15a8-461f-9fa8-5dcae273eafd): it
 * fills the node's advertising packet, so the bridge UUID does not fit there
 * and is checked after connecting instead. */
static const ble_uuid128_t MESH_UUID = BLE_UUID128_INIT(0xfd, 0xea, 0x73, 0xe2, 0xca, 0x5d, 0xa8, 0x9f,
                                                        0x1f, 0x46, 0xa8, 0x15, 0x18, 0xb2, 0xa1, 0x6b);
/* Meshtastic nodes found without the bridge: not tried again for a while. */
#define SKIP_SLOTS 8
#define SKIP_S 600
static struct {ble_addr_t addr; uint32_t until_s;} s_skip[SKIP_SLOTS];
static ble_bridge_rx_t s_rx = {.seq = -1};
static uint8_t s_tx_seq;
static frame_t *s_cur;          /* PSRAM, the frame being sent (host task only) */
static bool s_cur_valid;
static int s_udp_fd = -1;            /* to the relay's loopback port */

static atomic_uint s_in, s_out, s_dropped, s_queue_full, s_connects;
static atomic_uint s_last_in_s, s_last_out_s;

/* One GATT client procedure at a time on the link (bridge writes and the
 * proxy share it): the node's ATT server takes one request at a time. Host
 * task only. */
static bool s_gatt_busy;

/* TCP proxy to the node's phone API (standard Meshtastic service). */
#define PROXY_PORT 4403
#define PROXY_QUEUE 16
static const ble_uuid128_t TORADIO_UUID = BLE_UUID128_INIT(0xe7, 0x01, 0x44, 0x12, 0x66, 0x78, 0xdd, 0xa1,
                                                           0xad, 0x4d, 0x9e, 0x12, 0xd2, 0x76, 0x5c, 0xf7);
static const ble_uuid128_t FROMRADIO_UUID = BLE_UUID128_INIT(0x02, 0x00, 0x12, 0xac, 0x42, 0x02, 0x78, 0xb8,
                                                             0xed, 0x11, 0x93, 0x49, 0x9e, 0xe6, 0x55, 0x2c);
static const ble_uuid128_t FROMNUM_UUID = BLE_UUID128_INIT(0x53, 0x44, 0xe3, 0x47, 0x75, 0xaa, 0x70, 0xa6,
                                                           0x66, 0x4f, 0x00, 0xa8, 0x8c, 0xa1, 0x9d, 0xed);
static uint16_t s_mesh_start, s_mesh_end, s_api_to, s_api_from, s_api_num, s_api_cccd;   /* host task */
static atomic_bool s_api_ready;      /* phone API found and fromNum subscribed */
static atomic_bool s_api_client;     /* a TCP client is connected */
static atomic_bool s_api_lost;       /* the node refused a read: a phone took the API over */
static atomic_uint s_api_lost_s;     /* when; new TCP clients wait PROXY_BACKOFF_S after it */
#define PROXY_BACKOFF_S 10
#define PROXY_IDLE_S 15              /* a client silent this long may be replaced by a new one */
static QueueHandle_t s_api_txq;      /* TCP -> node, ToRadio */
static QueueHandle_t s_api_rxq;      /* node -> TCP, FromRadio */
static frame_t *s_api_cur, *s_api_read;   /* PSRAM, host task only */
static bool s_api_cur_valid, s_api_drain, s_api_overflow;
static atomic_uint s_api_to_n, s_api_from_n, s_api_sessions;
static char s_api_problem[TEXT_LEN] = "";
static char s_api_peer[48] = "";

static uint32_t now_s(void) {return (uint32_t)(esp_timer_get_time() / 1000000);}
static uint32_t checksum(const cfg_record_t *r) {return esp_rom_crc32_le(0, (const uint8_t *)r, offsetof(cfg_record_t, checksum));}

static void set_status(const char *fmt, const char *arg)
{
    xSemaphoreTake(s_lock, portMAX_DELAY);
    snprintf(s_status, sizeof s_status, fmt, arg ? arg : "");
    xSemaphoreGive(s_lock);
}

static cfg_t current(void)
{
    xSemaphoreTake(s_lock, portMAX_DELAY);
    cfg_t c = s_cfg;
    xSemaphoreGive(s_lock);
    return c;
}

static void load(cfg_t *c)
{
    memset(c, 0, sizeof *c);
    c->any = 1;
    nvs_handle_t h;
    if (nvs_open("tsr", NVS_READONLY, &h) != ESP_OK) return;
    cfg_record_t r;
    size_t n = sizeof r;
    if (nvs_get_blob(h, "bleb_cfg", &r, &n) == ESP_OK && n == sizeof r && r.magic == CFG_MAGIC && r.version == 1 &&
        r.checksum == checksum(&r) && r.config.enabled <= 1 && r.config.any <= 1 && r.config.has_pin <= 1 &&
        r.config.pin <= 999999)
        *c = r.config;
    nvs_close(h);
}

static esp_err_t save(const cfg_t *c)
{
    cfg_record_t r = {.magic = CFG_MAGIC, .version = 1, .config = *c};
    r.checksum = checksum(&r);
    nvs_handle_t h;
    esp_err_t err = nvs_open("tsr", NVS_READWRITE, &h);
    if (err != ESP_OK) return err;
    err = nvs_set_blob(h, "bleb_cfg", &r, sizeof r);
    if (err == ESP_OK) err = nvs_commit(h);
    nvs_close(h);
    return err;
}

static void format_addr(const uint8_t a[6], char *out, size_t cap)
{
    snprintf(out, cap, "%02X:%02X:%02X:%02X:%02X:%02X", a[0], a[1], a[2], a[3], a[4], a[5]);
}

/* NimBLE keeps addresses little endian; the settings use display order. */
static bool addr_matches(const cfg_t *c, const ble_addr_t *a)
{
    if (c->any) return true;
    for (int i = 0; i < 6; i++) if (a->val[5 - i] != c->addr[i]) return false;
    return true;
}

static bool adv_has_service(const uint8_t *data, uint8_t len)
{
    struct ble_hs_adv_fields f;
    if (ble_hs_adv_parse_fields(&f, data, len) != 0) return false;
    for (int i = 0; i < f.num_uuids128; i++)
        if (ble_uuid_cmp(&f.uuids128[i].u, &SVC_UUID.u) == 0 || ble_uuid_cmp(&f.uuids128[i].u, &MESH_UUID.u) == 0)
            return true;
    return false;
}

static bool skipped(const ble_addr_t *a)
{
    uint32_t t = now_s();
    for (int i = 0; i < SKIP_SLOTS; i++)
        if (s_skip[i].until_s > t && ble_addr_cmp(&s_skip[i].addr, a) == 0) return true;
    return false;
}

static void skip_peer(uint16_t conn)
{
    struct ble_gap_conn_desc d;
    if (ble_gap_conn_find(conn, &d) != 0) return;
    int slot = 0;
    for (int i = 1; i < SKIP_SLOTS; i++) if (s_skip[i].until_s < s_skip[slot].until_s) slot = i;
    s_skip[slot].addr = d.peer_ota_addr;
    s_skip[slot].until_s = now_s() + SKIP_S;
}

static int gap_event(struct ble_gap_event *event, void *arg);
static void start_scan(void);
/* Bluetooth shares the radio with the Wi-Fi (and its access point, which loses
 * phones first): scans are short, low duty and paused between rounds. */
#define SCAN_ROUND_MS 20000
#define SCAN_PAUSE_MS 20000
#define RETRY_MS 10000
#define RECONNECT_MS 3000
static struct ble_npl_callout s_scan_timer;
static bool s_scan_timer_ready;
static void scan_later(uint32_t ms)
{
    if (s_scan_timer_ready) ble_npl_callout_reset(&s_scan_timer, ble_npl_time_ms_to_ticks32(ms));
}
static void scan_timer_cb(struct ble_npl_event *ev) {(void)ev; start_scan();}

/* Packets the node sent recently, by (from, id). Other nodes on the LAN
 * rebroadcast them (with new hop fields, so the relay's byte hash differs);
 * the node would only drop them as duplicates, at the cost of a write each. */
#define SENT_IDS 16
static struct {uint32_t from, id;} s_sent[SENT_IDS];
static unsigned s_sent_next;
static portMUX_TYPE s_sent_mux = portMUX_INITIALIZER_UNLOCKED;

/* MeshPacket fields 1 (from) and 6 (id), both fixed32. */
static bool packet_ids(const uint8_t *p, size_t len, uint32_t *from, uint32_t *id)
{
    bool has_from = false, has_id = false;
    size_t i = 0;
    while (i < len) {
        uint64_t key = 0;
        for (int shift = 0; i < len && shift < 64; shift += 7) {
            key |= (uint64_t)(p[i] & 0x7f) << shift;
            if (!(p[i++] & 0x80)) break;
        }
        unsigned field = (unsigned)(key >> 3), type = (unsigned)(key & 7);
        if (type == 0) {while (i < len && (p[i++] & 0x80)) {}}
        else if (type == 1) i += 8;
        else if (type == 2) {
            uint64_t n = 0;
            for (int shift = 0; i < len && shift < 64; shift += 7) {
                n |= (uint64_t)(p[i] & 0x7f) << shift;
                if (!(p[i++] & 0x80)) break;
            }
            if (n > len - i) return false;
            i += (size_t)n;
        } else if (type == 5) {
            if (len - i < 4) return false;
            uint32_t v = (uint32_t)p[i] | (uint32_t)p[i + 1] << 8 | (uint32_t)p[i + 2] << 16 | (uint32_t)p[i + 3] << 24;
            if (field == 1) {*from = v; has_from = true;}
            else if (field == 6) {*id = v; has_id = true;}
            i += 4;
        } else return false;
    }
    return has_from && has_id && *id;
}

static void forward_to_relay(const uint8_t *frame, size_t len)
{
    uint32_t from, id;
    if (packet_ids(frame, len, &from, &id)) {
        taskENTER_CRITICAL(&s_sent_mux);
        s_sent[s_sent_next].from = from;
        s_sent[s_sent_next].id = id;
        s_sent_next = (s_sent_next + 1) % SENT_IDS;
        taskEXIT_CRITICAL(&s_sent_mux);
    }
    uint16_t port = mesh_relay_ble_port();
    if (!port) {atomic_fetch_add(&s_dropped, 1); return;}
    if (s_udp_fd < 0) s_udp_fd = socket(AF_INET, SOCK_DGRAM, IPPROTO_UDP);
    if (s_udp_fd < 0) {atomic_fetch_add(&s_dropped, 1); return;}
    struct sockaddr_in to = {.sin_family = AF_INET, .sin_port = htons(port), .sin_addr.s_addr = htonl(INADDR_LOOPBACK)};
    if (sendto(s_udp_fd, frame, len, 0, (struct sockaddr *)&to, sizeof to) < 0) atomic_fetch_add(&s_dropped, 1);
    else {atomic_fetch_add(&s_in, 1); atomic_store(&s_last_in_s, now_s());}
}

static void link_lost(void)
{
    atomic_store(&s_ready, false);
    atomic_store(&s_conn, BLE_HS_CONN_HANDLE_NONE);
    s_svc_start = s_svc_end = s_to_handle = s_from_handle = 0;
    s_rx.seq = -1;
    xQueueReset(s_queue);
    if (s_cur_valid) atomic_fetch_add(&s_dropped, 1);
    s_cur_valid = false;
    s_gatt_busy = false;
    atomic_store(&s_api_ready, false);
    s_mesh_start = s_mesh_end = s_api_to = s_api_from = s_api_num = s_api_cccd = 0;
    s_api_cur_valid = s_api_drain = false;
    if (s_api_txq) xQueueReset(s_api_txq);
}

static void fail(uint16_t conn, const char *why)
{
    ESP_LOGW(TAG, "%s", why);
    xSemaphoreTake(s_lock, portMAX_DELAY);
    snprintf(s_status, sizeof s_status, "%s", why);
    snprintf(s_error, sizeof s_error, "%s", why);
    xSemaphoreGive(s_lock);
    ble_gap_terminate(conn, BLE_ERR_REM_USER_CONN_TERM);
}

static void gatt_next(void);

/* Proxy setup, after the bridge is up: find the node's phone API and
 * subscribe to fromNum. Bridge frames wait meanwhile (s_gatt_busy). A node
 * without it keeps the bridge; only the proxy stays off. */
static void api_setup_done(uint16_t conn, const char *problem)
{
    s_gatt_busy = false;
    xSemaphoreTake(s_lock, portMAX_DELAY);
    snprintf(s_api_problem, sizeof s_api_problem, "%s", problem ? problem : "");
    xSemaphoreGive(s_lock);
    if (problem) ESP_LOGW(TAG, "TCP proxy unavailable: %s", problem);
    else {atomic_store(&s_api_ready, true); ESP_LOGI(TAG, "TCP proxy: node's phone API ready");}
    if (conn == atomic_load(&s_conn)) gatt_next();
}

static int on_api_subscribed(uint16_t conn, const struct ble_gatt_error *error, struct ble_gatt_attr *attr, void *arg)
{
    (void)attr; (void)arg;
    api_setup_done(conn, error->status ? "the node refused the fromNum subscription" : NULL);
    return 0;
}

static int on_api_dsc(uint16_t conn, const struct ble_gatt_error *error, uint16_t chr_val_handle,
                      const struct ble_gatt_dsc *dsc, void *arg)
{
    (void)chr_val_handle; (void)arg;
    if (error->status == 0) {
        /* The first CCCD after fromNum's value is its own. */
        if (!s_api_cccd && ble_uuid_cmp(&dsc->uuid.u, BLE_UUID16_DECLARE(BLE_GATT_DSC_CLT_CFG_UUID16)) == 0)
            s_api_cccd = dsc->handle;
        return 0;
    }
    if (error->status != BLE_HS_EDONE) {api_setup_done(conn, "descriptor discovery failed"); return 0;}
    if (!s_api_cccd) {api_setup_done(conn, "fromNum has no notification descriptor"); return 0;}
    static const uint8_t on[2] = {1, 0};
    if (ble_gattc_write_flat(conn, s_api_cccd, on, sizeof on, on_api_subscribed, NULL) != 0)
        api_setup_done(conn, "subscription write failed");
    return 0;
}

static int on_api_chr(uint16_t conn, const struct ble_gatt_error *error, const struct ble_gatt_chr *chr, void *arg)
{
    (void)arg;
    if (error->status == 0) {
        if (ble_uuid_cmp(&chr->uuid.u, &TORADIO_UUID.u) == 0) s_api_to = chr->val_handle;
        else if (ble_uuid_cmp(&chr->uuid.u, &FROMRADIO_UUID.u) == 0) s_api_from = chr->val_handle;
        else if (ble_uuid_cmp(&chr->uuid.u, &FROMNUM_UUID.u) == 0) s_api_num = chr->val_handle;
        return 0;
    }
    if (error->status != BLE_HS_EDONE) {api_setup_done(conn, "characteristic discovery failed"); return 0;}
    if (!s_api_to || !s_api_from || !s_api_num) {api_setup_done(conn, "the node's phone service is incomplete"); return 0;}
    if (ble_gattc_disc_all_dscs(conn, s_api_num, s_mesh_end, on_api_dsc, NULL) != 0)
        api_setup_done(conn, "descriptor discovery failed");
    return 0;
}

static int on_api_svc(uint16_t conn, const struct ble_gatt_error *error, const struct ble_gatt_svc *svc, void *arg)
{
    (void)arg;
    if (error->status == 0) {s_mesh_start = svc->start_handle; s_mesh_end = svc->end_handle; return 0;}
    if (error->status != BLE_HS_EDONE) {api_setup_done(conn, "service discovery failed"); return 0;}
    if (!s_mesh_start) {api_setup_done(conn, "the node has no phone service"); return 0;}
    if (ble_gattc_disc_all_chrs(conn, s_mesh_start, s_mesh_end, on_api_chr, NULL) != 0)
        api_setup_done(conn, "characteristic discovery failed");
    return 0;
}

static void api_setup(uint16_t conn)
{
    s_gatt_busy = true;
    if (ble_gattc_disc_svc_by_uuid(conn, &MESH_UUID.u, on_api_svc, NULL) != 0) api_setup_done(conn, "service discovery failed");
}

static int on_subscribed(uint16_t conn, const struct ble_gatt_error *error, struct ble_gatt_attr *attr, void *arg)
{
    (void)attr; (void)arg;
    if (error->status != 0) {fail(conn, "Node refused the subscription (check the Bluetooth PIN)"); return 0;}
    atomic_store(&s_ready, true);
    char text[TEXT_LEN];
    xSemaphoreTake(s_lock, portMAX_DELAY);
    snprintf(text, sizeof text, "Connected to %s", s_peer_text);
    snprintf(s_status, sizeof s_status, "%s", text);
    s_error[0] = 0;
    xSemaphoreGive(s_lock);
    ESP_LOGI(TAG, "%s", text);
    if (current().proxy) api_setup(conn);
    return 0;
}

static int on_dsc(uint16_t conn, const struct ble_gatt_error *error, uint16_t chr_val_handle,
                  const struct ble_gatt_dsc *dsc, void *arg)
{
    (void)chr_val_handle; (void)arg;
    static uint16_t cccd;
    if (error->status == 0) {
        if (ble_uuid_cmp(&dsc->uuid.u, BLE_UUID16_DECLARE(BLE_GATT_DSC_CLT_CFG_UUID16)) == 0) cccd = dsc->handle;
        return 0;
    }
    if (error->status != BLE_HS_EDONE) {fail(conn, "Descriptor discovery failed"); return 0;}
    uint16_t handle = cccd;
    cccd = 0;
    if (!handle) {fail(conn, "Node has no notification descriptor"); return 0;}
    static const uint8_t on[2] = {1, 0};
    if (ble_gattc_write_flat(conn, handle, on, sizeof on, on_subscribed, NULL) != 0) fail(conn, "Subscription write failed");
    return 0;
}

static int on_chr(uint16_t conn, const struct ble_gatt_error *error, const struct ble_gatt_chr *chr, void *arg)
{
    (void)arg;
    if (error->status == 0) {
        if (ble_uuid_cmp(&chr->uuid.u, &TO_NODE_UUID.u) == 0) s_to_handle = chr->val_handle;
        else if (ble_uuid_cmp(&chr->uuid.u, &FROM_NODE_UUID.u) == 0) s_from_handle = chr->val_handle;
        return 0;
    }
    if (error->status != BLE_HS_EDONE) {fail(conn, "Characteristic discovery failed"); return 0;}
    if (!s_to_handle || !s_from_handle) {fail(conn, "Node lacks the bridge characteristics (old firmware?)"); return 0;}
    if (ble_gattc_disc_all_dscs(conn, s_from_handle, s_svc_end, on_dsc, NULL) != 0) fail(conn, "Descriptor discovery failed");
    return 0;
}

static int on_svc(uint16_t conn, const struct ble_gatt_error *error, const struct ble_gatt_svc *svc, void *arg)
{
    (void)arg;
    if (error->status == 0) {s_svc_start = svc->start_handle; s_svc_end = svc->end_handle; return 0;}
    if (error->status != BLE_HS_EDONE) {fail(conn, "Service discovery failed"); return 0;}
    if (!s_svc_start) {
        skip_peer(conn);
        fail(conn, "Node has no bridge service (not a FW+137 _bleudp variant)");
        return 0;
    }
    /* The bridge is there: encrypt (with a bond this is quick; without one
     * the node asks for the PIN), then find the characteristics. */
    /* A node without a PIN (No PIN mode) is not encrypted at all: the frames
     * are encrypted mesh packets already, and the ESP32-S3 controller stops
     * sending on encrypted links after a while (under test). */
    cfg_t c = current();
    if ((!c.has_pin || ble_gap_security_initiate(conn) != 0) &&
        ble_gattc_disc_all_chrs(conn, s_svc_start, s_svc_end, on_chr, NULL) != 0)
        fail(conn, "Characteristic discovery failed");
    return 0;
}

static void discover(uint16_t conn)
{
    set_status("Connected to %s, setting up", s_peer_text);
    /* The service list is readable without pairing: a node without the
     * bridge is left before any PIN is tried on it. */
    if (ble_gattc_disc_svc_by_uuid(conn, &SVC_UUID.u, on_svc, NULL) != 0) fail(conn, "Service discovery failed");
}

static int on_mtu(uint16_t conn, const struct ble_gatt_error *error, uint16_t mtu, void *arg)
{
    (void)conn; (void)arg;
    if (error->status == 0) atomic_store(&s_mtu, mtu);
    return 0;
}

static int gap_event(struct ble_gap_event *event, void *arg)
{
    (void)arg;
    switch (event->type) {
    case BLE_GAP_EVENT_DISC: {
        cfg_t c = current();
        if (!c.enabled || !addr_matches(&c, &event->disc.addr) || skipped(&event->disc.addr) ||
            (c.any && !adv_has_service(event->disc.data, event->disc.length_data)))
            return 0;
        ble_gap_disc_cancel();
        uint8_t a[6];
        for (int i = 0; i < 6; i++) a[i] = event->disc.addr.val[5 - i];
        xSemaphoreTake(s_lock, portMAX_DELAY);
        format_addr(a, s_peer_text, sizeof s_peer_text);
        snprintf(s_status, sizeof s_status, "Connecting to %s", s_peer_text);
        xSemaphoreGive(s_lock);
        /* 30-50 ms: a few frames a minute need few radio events, and each one
         * is time the Wi-Fi does not get; tested stable with the AP busy. */
        static const struct ble_gap_conn_params cp = {
            .scan_itvl = 0x100, .scan_window = 0x30,   /* initiating: 30 ms every 160 ms, up to 15 s */
            .itvl_min = 24, .itvl_max = 40,            /* 1.25 ms units */
            .latency = 0, .supervision_timeout = 600,  /* 6 s */
            .min_ce_len = 0, .max_ce_len = 0};
        if (ble_gap_connect(s_own_addr_type, &event->disc.addr, 15000, &cp, gap_event, NULL) != 0) scan_later(RETRY_MS);
        return 0;
    }
    case BLE_GAP_EVENT_DISC_COMPLETE:
        if (atomic_load(&s_conn) == BLE_HS_CONN_HANDLE_NONE) scan_later(SCAN_PAUSE_MS);
        return 0;
    case BLE_GAP_EVENT_CONNECT:
        if (event->connect.status != 0) {set_status("Connection failed%s", NULL); scan_later(RETRY_MS); return 0;}
        atomic_store(&s_conn, event->connect.conn_handle);
        atomic_store(&s_mtu, 23);
        atomic_fetch_add(&s_connects, 1);
        ble_gattc_exchange_mtu(event->connect.conn_handle, on_mtu, NULL);
        discover(event->connect.conn_handle);
        return 0;
    case BLE_GAP_EVENT_ENC_CHANGE:
        if (event->enc_change.status != 0) ESP_LOGW(TAG, "encryption failed (%d), trying without", event->enc_change.status);
        if (s_svc_start && !s_to_handle &&
            ble_gattc_disc_all_chrs(event->enc_change.conn_handle, s_svc_start, s_svc_end, on_chr, NULL) != 0)
            fail(event->enc_change.conn_handle, "Characteristic discovery failed");
        return 0;
    case BLE_GAP_EVENT_PASSKEY_ACTION: {
        struct ble_sm_io io = {.action = event->passkey.params.action};
        cfg_t c = current();
        if (io.action == BLE_SM_IOACT_INPUT) io.passkey = c.has_pin ? c.pin : 0;
        else if (io.action == BLE_SM_IOACT_NUMCMP) io.numcmp_accept = 1;
        else return 0;
        ble_sm_inject_io(event->passkey.conn_handle, &io);
        return 0;
    }
    case BLE_GAP_EVENT_REPEAT_PAIRING: {
        /* The node forgot the bond (reflash, factory reset): pair again. */
        struct ble_gap_conn_desc desc;
        if (ble_gap_conn_find(event->repeat_pairing.conn_handle, &desc) == 0) ble_store_util_delete_peer(&desc.peer_id_addr);
        return BLE_GAP_REPEAT_PAIRING_RETRY;
    }
    case BLE_GAP_EVENT_MTU:
        atomic_store(&s_mtu, event->mtu.value);
        return 0;
    case BLE_GAP_EVENT_NOTIFY_RX: {
        if (s_api_num && event->notify_rx.attr_handle == s_api_num) {
            /* fromNum: the node has something for its phone API (us while a TCP client holds it). */
            if (atomic_load(&s_api_client)) {s_api_drain = true; gatt_next();}
            return 0;
        }
        if (event->notify_rx.attr_handle != s_from_handle) return 0;
        uint8_t frag[256];
        uint16_t len = 0;
        if (ble_hs_mbuf_to_flat(event->notify_rx.om, frag, sizeof frag, &len) != 0) {atomic_fetch_add(&s_dropped, 1); return 0;}
        const uint8_t *frame = NULL;
        int n = ble_bridge_reassemble(&s_rx, frag, len, &frame);
        if (n < 0) atomic_fetch_add(&s_dropped, 1);
        else if (n > 0) forward_to_relay(frame, (size_t)n);
        return 0;
    }
    case BLE_GAP_EVENT_DISCONNECT:
        ESP_LOGW(TAG, "disconnected (reason 0x%x)", event->disconnect.reason);
        link_lost();
        set_status("Disconnected, looking for the node%s", NULL);
        scan_later(event->disconnect.reason == BLE_HS_ERR_HCI_BASE + BLE_ERR_CONN_TERM_LOCAL ? RECONNECT_MS : RETRY_MS);
        return 0;
    default:
        return 0;
    }
}

static void start_scan(void)
{
    cfg_t c = current();
    if (!c.enabled || !atomic_load(&s_synced) || atomic_load(&s_conn) != BLE_HS_CONN_HANDLE_NONE) return;
    if (ble_gap_disc_active()) return;
    /* 20 ms every 500 ms (4 % of the radio) for 20 s, then a 20 s pause. A node
     * advertising every 100 ms to 1 s is still found within a round or two. */
    struct ble_gap_disc_params p = {.itvl = 0x320, .window = 0x20, .filter_duplicates = 1, .passive = 1};
    int rc = ble_gap_disc(s_own_addr_type, SCAN_ROUND_MS, &p, gap_event, NULL);
    if (rc == 0) {
        if (c.any) set_status("Looking for a FW+137 node with the BLE bridge%s", NULL);
        else {char a[24]; format_addr(c.addr, a, sizeof a); set_status("Looking for %s", a);}
    } else {
        ESP_LOGW(TAG, "scan not started (%d)", rc);
        scan_later(RETRY_MS);
    }
}

static void on_sync(void)
{
    if (ble_hs_id_infer_auto(0, &s_own_addr_type) != 0) {set_status("Bluetooth address error%s", NULL); return;}
    atomic_store(&s_synced, true);
    start_scan();
}

static void on_reset(int reason)
{
    ESP_LOGW(TAG, "host reset (%d)", reason);
    atomic_store(&s_synced, false);
    link_lost();
}

static void host_task(void *arg)
{
    (void)arg;
    nimble_port_run();
    nimble_port_freertos_deinit();
}

/* Sends queued frames to the node, all in the NimBLE host task: one write
 * with response at a time (the node confirms each fragment or names why
 * not), the next fragment from the confirmation. Frames come from the relay
 * task through s_queue and a host event. */
static struct ble_npl_event s_tx_ev;
static struct ble_npl_callout s_tx_retry;
static size_t s_cur_off, s_cur_n;
static uint8_t s_cur_seq;
static uint8_t s_frag[248];

static void tx_pump(void);

static void frame_done(bool ok)
{
    if (ok) {atomic_fetch_add(&s_out, 1); atomic_store(&s_last_out_s, now_s());}
    else atomic_fetch_add(&s_dropped, 1);
    s_cur_valid = false;
}

static bool link_going_down(uint16_t conn, const struct ble_gatt_error *error)
{
    /* A procedure started from here would outlive the link and, on the next
     * link with the same handle, take the answer meant for the service
     * discovery. */
    return error->status == BLE_HS_ETIMEOUT || error->status == BLE_HS_ENOTCONN || conn != atomic_load(&s_conn);
}

static int on_written(uint16_t conn, const struct ble_gatt_error *error, struct ble_gatt_attr *attr, void *arg)
{
    (void)attr; (void)arg;
    s_gatt_busy = false;
    if (link_going_down(conn, error)) {
        if (s_cur_valid) frame_done(false);
        return 0;
    }
    if (s_cur_valid) {
        if (error->status != 0) {
            ESP_LOGW(TAG, "write refused by the node: status %d (0x%x)", error->status, error->status);
            frame_done(false);
        } else {
            s_cur_off += s_cur_n;
            if (s_cur_off >= s_cur->len) frame_done(true);
        }
    }
    gatt_next();
    return 0;
}

static void tx_pump(void)
{
    while (!s_gatt_busy) {
        uint16_t conn = (uint16_t)atomic_load(&s_conn);
        if (!s_cur_valid) {
            if (!s_cur || xQueueReceive(s_queue, s_cur, 0) != pdTRUE) return;
            if (!atomic_load(&s_ready) || conn == BLE_HS_CONN_HANDLE_NONE || !s_to_handle) {atomic_fetch_add(&s_dropped, 1); continue;}
            s_cur_valid = true;
            s_cur_off = 0;
            s_cur_seq = s_tx_seq++ & BLE_BRIDGE_FRAG_SEQ;
        } else if (!atomic_load(&s_ready) || conn == BLE_HS_CONN_HANDLE_NONE || !s_to_handle) {
            frame_done(false);
            continue;
        }
        unsigned mtu = atomic_load(&s_mtu);
        size_t room = mtu > 4 ? mtu - 3 : 20;
        if (room > sizeof s_frag) room = sizeof s_frag;
        size_t chunk = room - 1;
        size_t n = s_cur->len - s_cur_off < chunk ? s_cur->len - s_cur_off : chunk;
        s_frag[0] = s_cur_seq | (s_cur_off == 0 ? BLE_BRIDGE_FRAG_FIRST : 0) |
                    (s_cur_off + n >= s_cur->len ? BLE_BRIDGE_FRAG_LAST : 0);
        memcpy(s_frag + 1, s_cur->data + s_cur_off, n);
        s_cur_n = n;
        int rc = ble_gattc_write_flat(conn, s_to_handle, s_frag, n + 1, on_written, NULL);
        if (rc == 0) {s_gatt_busy = true; return;}
        if (rc == BLE_HS_ENOMEM) {ble_npl_callout_reset(&s_tx_retry, ble_npl_time_ms_to_ticks32(20)); return;}
        frame_done(false);
    }
}

/* Proxy, host task: one ToRadio write or one FromRadio read at a time, after
 * the bridge's own frames. Reads go on until the node returns an empty value. */
static int on_api_written(uint16_t conn, const struct ble_gatt_error *error, struct ble_gatt_attr *attr, void *arg)
{
    (void)attr; (void)arg;
    s_gatt_busy = false;
    s_api_cur_valid = false;
    if (link_going_down(conn, error)) return 0;
    if (error->status != 0) ESP_LOGW(TAG, "TCP proxy: ToRadio write refused (0x%x)", error->status);
    else atomic_fetch_add(&s_api_to_n, 1);
    s_api_drain = true;   /* the answer, if any */
    gatt_next();
    return 0;
}

static int on_api_read(uint16_t conn, const struct ble_gatt_error *error, struct ble_gatt_attr *attr, void *arg)
{
    (void)arg;
    if (error->status == 0) {
        /* One part of a long read. */
        uint16_t n = attr && attr->om ? OS_MBUF_PKTLEN(attr->om) : 0;
        if (s_api_read->len + n > sizeof s_api_read->data) s_api_overflow = true;
        else if (n) {
            uint16_t got = 0;
            ble_hs_mbuf_to_flat(attr->om, s_api_read->data + s_api_read->len, n, &got);
            s_api_read->len += got;
        }
        return 0;
    }
    s_gatt_busy = false;
    if (link_going_down(conn, error)) return 0;
    if (error->status == BLE_HS_EDONE) {
        if (s_api_read->len && !s_api_overflow) {
            if (xQueueSend(s_api_rxq, s_api_read, 0) == pdTRUE) atomic_fetch_add(&s_api_from_n, 1);
            s_api_drain = true;   /* there may be more */
        } else if (s_api_overflow) {
            s_api_drain = true;
        }
    } else if (error->status == BLE_HS_ERR_ATT_BASE + BLE_ATT_ERR_INSUFFICIENT_AUTHOR) {
        ESP_LOGI(TAG, "TCP proxy: a phone took over the node's phone API");
        atomic_store(&s_api_lost_s, now_s());
        atomic_store(&s_api_lost, true);
        s_api_drain = false;
        xQueueReset(s_api_txq);
    } else {
        ESP_LOGW(TAG, "TCP proxy: FromRadio read failed (0x%x)", error->status);
    }
    gatt_next();
    return 0;
}

static struct ble_npl_callout s_api_retry;

static void api_pump(void)
{
    if (s_gatt_busy || !atomic_load(&s_api_ready) || !s_api_cur || !s_api_read) return;
    uint16_t conn = (uint16_t)atomic_load(&s_conn);
    if (conn == BLE_HS_CONN_HANDLE_NONE) return;
    if (!s_api_cur_valid && xQueueReceive(s_api_txq, s_api_cur, 0) == pdTRUE) s_api_cur_valid = true;
    if (s_api_cur_valid) {
        unsigned mtu = atomic_load(&s_mtu);
        int rc;
        if (s_api_cur->len + 3u <= mtu) {
            rc = ble_gattc_write_flat(conn, s_api_to, s_api_cur->data, s_api_cur->len, on_api_written, NULL);
        } else {
            struct os_mbuf *om = ble_hs_mbuf_from_flat(s_api_cur->data, s_api_cur->len);
            rc = om ? ble_gattc_write_long(conn, s_api_to, 0, om, on_api_written, NULL) : BLE_HS_ENOMEM;
        }
        if (rc == 0) {s_gatt_busy = true; return;}
        if (rc == BLE_HS_ENOMEM) {ble_npl_callout_reset(&s_api_retry, ble_npl_time_ms_to_ticks32(20)); return;}
        ESP_LOGW(TAG, "TCP proxy: ToRadio write not started (%d)", rc);
        s_api_cur_valid = false;
    }
    if (!s_api_drain || !atomic_load(&s_api_client) || atomic_load(&s_api_lost)) return;
    if (!uxQueueSpacesAvailable(s_api_rxq)) {ble_npl_callout_reset(&s_api_retry, ble_npl_time_ms_to_ticks32(20)); return;}
    s_api_drain = false;
    s_api_read->len = 0;
    s_api_overflow = false;
    int rc = ble_gattc_read_long(conn, s_api_from, 0, on_api_read, NULL);
    if (rc == 0) {s_gatt_busy = true; return;}
    s_api_drain = true;
    ble_npl_callout_reset(&s_api_retry, ble_npl_time_ms_to_ticks32(20));
}

static void gatt_next(void)
{
    tx_pump();
    api_pump();
}

static void tx_event(struct ble_npl_event *ev) {(void)ev; gatt_next();}

void ble_bridge_send(const uint8_t *data, size_t len)
{
    if (!s_queue || !atomic_load(&s_ready) || !data || !len || len > BLE_BRIDGE_MAX_FRAME) return;
    uint32_t from, id;
    if (packet_ids(data, len, &from, &id)) {
        bool own = false;
        taskENTER_CRITICAL(&s_sent_mux);
        for (int i = 0; i < SENT_IDS && !own; i++) own = s_sent[i].id == id && s_sent[i].from == from;
        taskEXIT_CRITICAL(&s_sent_mux);
        if (own) return;
    }
    static frame_t f;   /* only the relay task calls this */
    f.len = (uint16_t)len;
    memcpy(f.data, data, len);
    if (xQueueSend(s_queue, &f, 0) != pdTRUE) atomic_fetch_add(&s_queue_full, 1);
    else ble_npl_eventq_put(nimble_port_get_dflt_eventq(), &s_tx_ev);
}

/* TCP side of the proxy: one client at a time; a new one replaces it only after PROXY_IDLE_S of silence. */
static struct ble_npl_event s_api_ev;

static void api_post(const uint8_t *data, size_t len, frame_t *f)
{
    f->len = (uint16_t)len;
    memcpy(f->data, data, len);
    if (xQueueSend(s_api_txq, f, pdMS_TO_TICKS(1000)) == pdTRUE) ble_npl_eventq_put(nimble_port_get_dflt_eventq(), &s_api_ev);
}

/* A FromRadio read takes a few connection events: while a TCP client is on,
 * the link runs at 7.5-15 ms so the app loads in time, then back to 30-50 ms
 * (the radio time the Wi-Fi gets). */
static void api_link_speed(bool fast)
{
    uint16_t conn = (uint16_t)atomic_load(&s_conn);
    if (conn == BLE_HS_CONN_HANDLE_NONE) return;
    struct ble_gap_upd_params p = {.itvl_min = fast ? 6 : 24, .itvl_max = fast ? 12 : 40,
                                   .latency = 0, .supervision_timeout = 600, .min_ce_len = 0, .max_ce_len = 0};
    int rc = ble_gap_update_params(conn, &p);
    if (rc) ESP_LOGW(TAG, "TCP proxy: connection interval not changed (%d)", rc);
}

static void api_client_end(int *cs, frame_t *f, bool tell_node)
{
    if (*cs < 0) return;
    close(*cs);
    *cs = -1;
    atomic_store(&s_api_client, false);
    xQueueReset(s_api_rxq);
    /* ToRadio {disconnect: true}: the node closes its phone API session. */
    static const uint8_t bye[2] = {0x20, 0x01};
    if (tell_node && atomic_load(&s_api_ready) && !atomic_load(&s_api_lost)) api_post(bye, sizeof bye, f);
    api_link_speed(false);
    ESP_LOGI(TAG, "TCP proxy: client %s left", s_api_peer);
}

/* Short stalls (Wi-Fi retries, lwIP out of internal buffers) are waited out;
 * the client is dropped on a real error or after 15 s without progress. */
static bool send_all(int fd, const uint8_t *p, size_t n)
{
    int64_t last_progress = esp_timer_get_time();
    while (n) {
        int k = send(fd, p, n, MSG_DONTWAIT);
        if (k > 0) {
            p += k;
            n -= (size_t)k;
            last_progress = esp_timer_get_time();
            continue;
        }
        int e = errno;
        if (k < 0 && (e == EAGAIN || e == EWOULDBLOCK || e == ENOMEM || e == ENOBUFS || e == EINTR) &&
            esp_timer_get_time() - last_progress < 15000000) {
            vTaskDelay(pdMS_TO_TICKS(20));
            continue;
        }
        ESP_LOGD(TAG, "TCP proxy: send failed (errno %d)", e);
        return false;
    }
    return true;
}

static void proxy_task(void *arg)
{
    (void)arg;
    int ls = -1, cs = -1;
    uint32_t last_rx_s = 0;
    ble_proxy_rx_t *rx = heap_caps_calloc(1, sizeof *rx, MALLOC_CAP_SPIRAM);
    frame_t *f = heap_caps_malloc(sizeof *f, MALLOC_CAP_SPIRAM);
    uint8_t *out = heap_caps_malloc(4 + BLE_BRIDGE_MAX_FRAME, MALLOC_CAP_SPIRAM);
    uint8_t in[256];
    if (!rx || !f || !out) {ESP_LOGE(TAG, "TCP proxy: out of memory"); vTaskDelete(NULL); return;}
    for (;;) {
        cfg_t c = current();
        if (!c.enabled || !c.proxy) {
            api_client_end(&cs, f, true);
            if (ls >= 0) {close(ls); ls = -1;}
            vTaskDelay(pdMS_TO_TICKS(1000));
            continue;
        }
        if (ls < 0) {
            ls = socket(AF_INET, SOCK_STREAM, IPPROTO_TCP);
            int one = 1;
            struct sockaddr_in a = {.sin_family = AF_INET, .sin_port = htons(PROXY_PORT), .sin_addr.s_addr = htonl(INADDR_ANY)};
            if (ls < 0 || setsockopt(ls, SOL_SOCKET, SO_REUSEADDR, &one, sizeof one) != 0 ||
                bind(ls, (struct sockaddr *)&a, sizeof a) != 0 || listen(ls, 1) != 0) {
                ESP_LOGW(TAG, "TCP proxy: port %d not opened", PROXY_PORT);
                if (ls >= 0) close(ls);
                ls = -1;
                vTaskDelay(pdMS_TO_TICKS(5000));
                continue;
            }
        }
        if (cs >= 0 && (atomic_load(&s_api_lost) || !atomic_load(&s_api_ready))) api_client_end(&cs, f, false);
        fd_set rd;
        FD_ZERO(&rd);
        FD_SET(ls, &rd);
        if (cs >= 0) FD_SET(cs, &rd);
        struct timeval tv = {.tv_sec = 0, .tv_usec = 50000};
        int maxfd = cs > ls ? cs : ls;
        if (select(maxfd + 1, &rd, NULL, NULL, &tv) > 0) {
            if (FD_ISSET(ls, &rd)) {
                struct sockaddr_in peer;
                socklen_t plen = sizeof peer;
                int ns = accept(ls, (struct sockaddr *)&peer, &plen);
                if (ns >= 0 && (!atomic_load(&s_api_ready) ||
                                (atomic_load(&s_api_lost) && now_s() - atomic_load(&s_api_lost_s) < PROXY_BACKOFF_S))) {
                    /* No node, a node without the phone API, or a phone holds it: refused without
                     * asking the node, the app retries. */
                    close(ns);
                } else if (ns >= 0 && cs >= 0 && now_s() - last_rx_s < PROXY_IDLE_S) {
                    close(ns);   /* the current client is active: two apps would keep replacing each other */
                } else if (ns >= 0) {
                    api_client_end(&cs, f, true);
                    cs = ns;
                    int one = 1;
                    setsockopt(cs, IPPROTO_TCP, TCP_NODELAY, &one, sizeof one);
                    memset(rx, 0, sizeof *rx);
                    xQueueReset(s_api_rxq);
                    atomic_store(&s_api_lost, false);
                    atomic_store(&s_api_client, true);
                    last_rx_s = now_s();
                    api_link_speed(true);
                    atomic_fetch_add(&s_api_sessions, 1);
                    xSemaphoreTake(s_lock, portMAX_DELAY);
                    inet_ntoa_r(peer.sin_addr, s_api_peer, sizeof s_api_peer);
                    xSemaphoreGive(s_lock);
                    ESP_LOGI(TAG, "TCP proxy: client %s connected", s_api_peer);
                }
            }
            if (cs >= 0 && FD_ISSET(cs, &rd)) {
                int n = recv(cs, in, sizeof in, 0);
                if (n <= 0) api_client_end(&cs, f, true);
                else last_rx_s = now_s();
                for (int i = 0; i < n; i++) {
                    const uint8_t *frame = NULL;
                    int len = ble_proxy_feed(rx, in[i], &frame);
                    if (len > 0) api_post(frame, (size_t)len, f);
                }
            }
        }
        while (cs >= 0 && xQueueReceive(s_api_rxq, f, 0) == pdTRUE) {
            out[0] = BLE_PROXY_START1;
            out[1] = BLE_PROXY_START2;
            out[2] = (uint8_t)(f->len >> 8);
            out[3] = (uint8_t)f->len;
            memcpy(out + 4, f->data, f->len);
            if (!send_all(cs, out, 4u + f->len)) api_client_end(&cs, f, true);
        }
    }
}

static bool s_booted;
static TaskHandle_t s_proxy_task;

bool ble_bridge_active(void) {return s_stack_started;}

static void start_stack(void)
{
    if (s_stack_started) return;
    esp_err_t err = nimble_port_init();
    if (err != ESP_OK) {
        ESP_LOGW(TAG, "nimble_port_init: %s, internal free %u, largest %u", esp_err_to_name(err),
                 (unsigned)heap_caps_get_free_size(MALLOC_CAP_INTERNAL | MALLOC_CAP_8BIT),
                 (unsigned)heap_caps_get_largest_free_block(MALLOC_CAP_INTERNAL | MALLOC_CAP_8BIT));
        if (err == ESP_ERR_NO_MEM && s_booted)
            set_status("Low on memory: Bluetooth starts after a restart of the gateway%s", NULL);
        else
            set_status("Bluetooth did not start: %s", esp_err_to_name(err));
        return;
    }
    /* Default (balanced) coexistence: PREFER_WIFI starved the link's writes. The
     * access point keeps its phones thanks to the short scan rounds. */
    ble_npl_callout_init(&s_scan_timer, nimble_port_get_dflt_eventq(), scan_timer_cb, NULL);
    s_scan_timer_ready = true;
    ble_hs_cfg.sync_cb = on_sync;
    ble_hs_cfg.reset_cb = on_reset;
    ble_hs_cfg.store_status_cb = ble_store_util_status_rr;
    ble_hs_cfg.sm_io_cap = BLE_SM_IO_CAP_KEYBOARD_ONLY;   /* we type the node's fixed PIN */
    ble_hs_cfg.sm_bonding = 1;
    ble_hs_cfg.sm_mitm = 1;
    ble_hs_cfg.sm_sc = 1;
    ble_hs_cfg.sm_our_key_dist = BLE_SM_PAIR_KEY_DIST_ENC | BLE_SM_PAIR_KEY_DIST_ID;
    ble_hs_cfg.sm_their_key_dist = BLE_SM_PAIR_KEY_DIST_ENC | BLE_SM_PAIR_KEY_DIST_ID;
    ble_store_config_init();
    /* Answers the node's read of our device name (see tools/ble_sdkconfig.py). */
    ble_svc_gap_init();
    ble_svc_gatt_init();
    ble_svc_gap_device_name_set("Mesh gateway");
    ble_npl_event_init(&s_tx_ev, tx_event, NULL);
    ble_npl_callout_init(&s_tx_retry, nimble_port_get_dflt_eventq(), tx_event, NULL);
    ble_npl_event_init(&s_api_ev, tx_event, NULL);
    ble_npl_callout_init(&s_api_retry, nimble_port_get_dflt_eventq(), tx_event, NULL);
    if (!s_cur) s_cur = heap_caps_malloc(sizeof *s_cur, MALLOC_CAP_SPIRAM);
    if (!s_api_cur) s_api_cur = heap_caps_malloc(sizeof *s_api_cur, MALLOC_CAP_SPIRAM);
    if (!s_api_read) s_api_read = heap_caps_malloc(sizeof *s_api_read, MALLOC_CAP_SPIRAM);
    if (!s_api_txq) s_api_txq = xQueueCreateWithCaps(PROXY_QUEUE / 2, sizeof(frame_t), MALLOC_CAP_SPIRAM);
    if (!s_api_rxq) s_api_rxq = xQueueCreateWithCaps(PROXY_QUEUE, sizeof(frame_t), MALLOC_CAP_SPIRAM);
    if (!s_cur || !s_api_cur || !s_api_read || !s_api_txq || !s_api_rxq ||
        (!s_proxy_task && xTaskCreateWithCaps(proxy_task, "ble_proxy", 4096, NULL, 4, &s_proxy_task, MALLOC_CAP_SPIRAM) != pdPASS)) {
        set_status("Not started: out of memory%s", NULL);
        return;
    }
    nimble_port_freertos_init(host_task);
    s_stack_started = true;
    set_status("Starting Bluetooth%s", NULL);
}

/* Called after a settings change (and at boot). */
static void apply(bool forget_bonds)
{
    cfg_t c = current();
    if (!c.enabled) {
        if (s_stack_started) {
            ble_npl_callout_stop(&s_scan_timer);
            ble_gap_disc_cancel();
            uint16_t conn = (uint16_t)atomic_load(&s_conn);
            if (conn != BLE_HS_CONN_HANDLE_NONE) ble_gap_terminate(conn, BLE_ERR_REM_USER_CONN_TERM);
        }
        set_status("Off%s", NULL);
        return;
    }
    if (!s_stack_started) {start_stack(); return;}   /* on_sync starts the scan */
    if (forget_bonds) ble_store_clear();
    uint16_t conn = (uint16_t)atomic_load(&s_conn);
    if (conn != BLE_HS_CONN_HANDLE_NONE) ble_gap_terminate(conn, BLE_ERR_REM_USER_CONN_TERM);   /* reconnects with the new settings */
    else {ble_gap_disc_cancel(); start_scan();}
}

void ble_bridge_init(void)
{
    if (!s_lock) s_lock = xSemaphoreCreateMutexStatic(&s_lock_storage);
    if (!s_queue) s_queue = xQueueCreateWithCaps(QUEUE_DEPTH, sizeof(frame_t), MALLOC_CAP_SPIRAM);
    if (!s_queue) {set_status("Not started: out of memory%s", NULL); return;}
    load(&s_cfg);
    apply(false);
    s_booted = true;   /* later starts come from the web UI, after the Wi-Fi took its memory */
}

static esp_err_t get_bridge(httpd_req_t *req)
{
    if (web_ui_require_auth(req) != ESP_OK) return ESP_FAIL;
    cJSON *root = cJSON_CreateObject();
    char addr[24] = "";
    xSemaphoreTake(s_lock, portMAX_DELAY);
    cfg_t c = s_cfg;
    cJSON_AddStringToObject(root, "status", s_status);
    cJSON_AddStringToObject(root, "node", s_peer_text);
    cJSON_AddStringToObject(root, "last_error", s_error);
    cJSON_AddStringToObject(root, "proxy_problem", s_api_problem);
    cJSON_AddStringToObject(root, "proxy_peer", s_api_peer);
    xSemaphoreGive(s_lock);
    if (!c.any) format_addr(c.addr, addr, sizeof addr);
    cJSON_AddBoolToObject(root, "enabled", c.enabled);
    cJSON_AddStringToObject(root, "address", addr);
    cJSON_AddBoolToObject(root, "pin_set", c.has_pin);
    cJSON_AddBoolToObject(root, "connected", atomic_load(&s_ready));
    cJSON_AddBoolToObject(root, "relay_ready", mesh_relay_ble_port() != 0);
    cJSON_AddNumberToObject(root, "from_node", atomic_load(&s_in));
    cJSON_AddNumberToObject(root, "to_node", atomic_load(&s_out));
    cJSON_AddNumberToObject(root, "dropped", atomic_load(&s_dropped));
    cJSON_AddNumberToObject(root, "queue_full", atomic_load(&s_queue_full));
    cJSON_AddNumberToObject(root, "connects", atomic_load(&s_connects));
    cJSON_AddBoolToObject(root, "tcp_proxy", c.proxy);
    cJSON_AddBoolToObject(root, "proxy_ready", atomic_load(&s_api_ready));
    cJSON_AddBoolToObject(root, "proxy_client", atomic_load(&s_api_client));
    cJSON_AddBoolToObject(root, "proxy_phone_took_over", atomic_load(&s_api_lost));
    cJSON_AddNumberToObject(root, "proxy_to_node", atomic_load(&s_api_to_n));
    cJSON_AddNumberToObject(root, "proxy_from_node", atomic_load(&s_api_from_n));
    cJSON_AddNumberToObject(root, "proxy_sessions", atomic_load(&s_api_sessions));
    uint32_t t = now_s(), in = atomic_load(&s_last_in_s), out = atomic_load(&s_last_out_s);
    cJSON_AddNumberToObject(root, "last_from_node_ago_s", in ? (double)(t - in) : -1);
    cJSON_AddNumberToObject(root, "last_to_node_ago_s", out ? (double)(t - out) : -1);
    char *text = cJSON_PrintUnformatted(root);
    cJSON_Delete(root);
    if (!text) {httpd_resp_send_500(req); return ESP_FAIL;}
    httpd_resp_set_type(req, "application/json");
    httpd_resp_set_hdr(req, "Cache-Control", "no-store");
    esp_err_t err = httpd_resp_sendstr(req, text);
    cJSON_free(text);
    return err;
}

/* {"enabled": bool, "address": "" | "AA:BB:CC:DD:EE:FF", "pin": optional "" (none) | "123456",
 *  "tcp_proxy": optional bool} */
static esp_err_t post_bridge(httpd_req_t *req)
{
    if (web_ui_require_auth(req) != ESP_OK) return ESP_FAIL;
    char body[256];
    int total = req->content_len, received = 0;
    bool ok = total > 0 && total < (int)sizeof body;
    while (ok && received < total) {int n = httpd_req_recv(req, body + received, total - received); if (n <= 0) ok = false; else received += n;}
    body[ok ? received : 0] = 0;
    cJSON *root = ok ? json_guard_parse(body) : NULL;
    char why[96] = "invalid request";
    cfg_t next = current(), before = next;
    const cJSON *enabled = cJSON_GetObjectItemCaseSensitive(root, "enabled");
    const cJSON *address = cJSON_GetObjectItemCaseSensitive(root, "address");
    const cJSON *pin = cJSON_GetObjectItemCaseSensitive(root, "pin");   /* absent keeps it */
    const cJSON *proxy = cJSON_GetObjectItemCaseSensitive(root, "tcp_proxy");   /* absent keeps it */
    ok = cJSON_IsObject(root) && cJSON_IsBool(enabled) && cJSON_IsString(address) && (!pin || cJSON_IsString(pin)) &&
         (!proxy || cJSON_IsBool(proxy));
    if (ok) {
        next.enabled = cJSON_IsTrue(enabled);
        if (proxy) next.proxy = cJSON_IsTrue(proxy);
        bool any = true;
        ok = ble_bridge_parse_address(address->valuestring, next.addr, &any);
        if (!ok) snprintf(why, sizeof why, "address must be empty or like AA:BB:CC:DD:EE:FF");
        next.any = any;
    }
    if (ok && pin) {
        const char *p = pin->valuestring;
        size_t n = strlen(p);
        if (!n) {next.has_pin = 0; next.pin = 0;}
        else {
            uint32_t v = 0;
            for (size_t i = 0; ok && i < n; i++) {if (!isdigit((unsigned char)p[i]) || n > 6) ok = false; else v = v * 10 + (uint32_t)(p[i] - '0');}
            if (!ok) snprintf(why, sizeof why, "PIN must be up to 6 digits (the node's fixed Bluetooth PIN)");
            next.has_pin = 1; next.pin = v;
        }
    }
    cJSON_Delete(root);
    esp_err_t err = ESP_OK;
    bool changed = ok && memcmp(&before, &next, sizeof next) != 0;
    if (changed) {
        err = save(&next);
        if (err == ESP_OK) {
            xSemaphoreTake(s_lock, portMAX_DELAY);
            s_cfg = next;
            xSemaphoreGive(s_lock);
            bool forget = before.has_pin != next.has_pin || before.pin != next.pin || before.any != next.any ||
                          memcmp(before.addr, next.addr, sizeof next.addr) != 0;
            apply(forget);
            ESP_LOGI(TAG, "%s", next.enabled ? "on" : "off");
        }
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

esp_err_t ble_bridge_register_http(httpd_handle_t server)
{
    const httpd_uri_t routes[] = {
        {.uri = "/api/ble-bridge", .method = HTTP_GET, .handler = get_bridge},
        {.uri = "/api/ble-bridge", .method = HTTP_POST, .handler = post_bridge}};
    for (unsigned i = 0; i < sizeof routes / sizeof routes[0]; i++) {
        esp_err_t err = httpd_register_uri_handler(server, &routes[i]);
        if (err != ESP_OK) return err;
    }
    return ESP_OK;
}
#endif
