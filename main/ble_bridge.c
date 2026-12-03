/* SPDX-License-Identifier: GPL-3.0-only
 * Copyright (C) 2026 And137. Added 2026-12-01 to a modified copy of
 * RecoveryGateway, Mattboxx Edition (Copyright (C) 2026 Mattboxx); see LICENSE
 * and LICENSE-EXCEPTION.md. */
/* BLE bridge for one Meshtastic nRF52 node: see ble_bridge.h. */
#include "ble_bridge.h"
#include <ctype.h>
#include <errno.h>
#include <stdarg.h>
#include "esp_http_client.h"
#include "mbedtls/md.h"
#include "ml_tls_distrust.h"
#include "esp_console.h"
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
/* Disconnected by hand on the card while the address is empty: that node is
 * passed over until the settings are saved again or the gateway restarts, so
 * the next node offering the bridge gets the link (s_lock). */
static ble_addr_t s_user_skip;
static bool s_user_skip_set;
/* A node firmware update is running: the bridge does not scan, send or proxy. */
static atomic_bool s_ota_active;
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

static bool user_skipped(const ble_addr_t *a)
{
    xSemaphoreTake(s_lock, portMAX_DELAY);
    bool r = s_user_skip_set && ble_addr_cmp(&s_user_skip, a) == 0;
    xSemaphoreGive(s_lock);
    return r;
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
            (c.any && user_skipped(&event->disc.addr)) || (c.any && !adv_has_service(event->disc.data, event->disc.length_data)))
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
    if (atomic_load(&s_ota_active)) return;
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
    if (atomic_load(&s_ota_active)) return;   /* the node update owns the link */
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
/* ---- Node firmware update over Bluetooth (And137 fork, 3.1.0-mr12) -------
 * The gateway downloads the node's FW+137 release package (-ota.zip) into
 * PSRAM, checks it against the release's SHA256SUMS.txt, asks the node to
 * restart into its bootloader (Adafruit BLEDfu, service 1530) and sends the
 * image with Nordic's legacy DFU protocol, the way the Mesh+ 137 app does.
 * Nothing is written to the gateway's flash. One worker task at a time. */

#define NODE_OTA_RELEASES "https://github.com/And137/firmware-plus137/releases"
#define NODE_OTA_ZIP_MAX (1536 * 1024)
#define NODE_OTA_SUMS_MAX (64 * 1024)
#define NODE_OTA_PRN 10   /* packets per receipt; the bootloaders' safe ceiling */

/* 00001530-1212-EFDE-1523-785FEABCD123 and its characteristics (bytes reversed). */
#define DFU_UUID(x) BLE_UUID128_INIT(0x23, 0xd1, 0xbc, 0xea, 0x5f, 0x78, 0x23, 0x15, 0xde, 0xef, 0x12, 0x12, x, 0x15, 0x00, 0x00)
static const ble_uuid128_t DFU_SVC = DFU_UUID(0x30);
static const ble_uuid128_t DFU_CP = DFU_UUID(0x31);
static const ble_uuid128_t DFU_PKT = DFU_UUID(0x32);

enum {FAM_NONE, FAM_XIAO, FAM_RAK, FAM_PROMICRO};
static const struct {const char *env, *label; int family;} NODE_OTA_BOARDS[] = {
    {"seeed_xiao_nrf52840_kit", "Seeed Xiao nRF52840 Kit", FAM_XIAO},
    {"rak4631", "RAK WisBlock 4631", FAM_RAK},
    {"nrf52_promicro_diy_tcxo", "nRF52840 Pro-micro DIY", FAM_PROMICRO},
    {"rak_killer_v2", "RAK Killer v2", FAM_PROMICRO},
};
#define NODE_OTA_BOARD_COUNT (sizeof NODE_OTA_BOARDS / sizeof NODE_OTA_BOARDS[0])

enum {OTA_IDLE, OTA_RUNNING, OTA_DONE, OTA_FAILED};
static atomic_int s_ota_phase = OTA_IDLE;
static atomic_uint s_ota_progress;          /* percent of the image sent */
static char s_ota_text[160];                /* s_lock */
static char s_ota_version[24];              /* s_lock: the release being installed */
static int s_ota_board = -1;                /* index into NODE_OTA_BOARDS, worker input */
static ble_addr_t s_ota_node;               /* the node's address (app and bootloader) */
static bool s_ota_node_known;
static SemaphoreHandle_t s_ota_sem;
static volatile int s_ota_rc;
static QueueHandle_t s_dfu_notes;           /* control point notifications, 20 bytes each */
static atomic_uint s_dfu_conn = BLE_HS_CONN_HANDLE_NONE;
static uint16_t s_dfu_svc_s, s_dfu_svc_e, s_dfu_cp, s_dfu_pkt, s_dfu_cccd;
static atomic_uint s_dfu_mtu;
static ble_addr_t s_dfu_found;
static atomic_bool s_dfu_found_ok;
static char s_dfu_model[48];

static void ota_say(int phase, const char *fmt, ...)
{
    char text[sizeof s_ota_text];
    va_list ap;
    va_start(ap, fmt);
    vsnprintf(text, sizeof text, fmt, ap);
    va_end(ap);
    xSemaphoreTake(s_lock, portMAX_DELAY);
    memcpy(s_ota_text, text, sizeof text);
    xSemaphoreGive(s_lock);
    if (phase >= 0) atomic_store(&s_ota_phase, phase);
    ESP_LOGW(TAG, "node update: %s", text);
}

/* ---- download --------------------------------------------------------- */

static esp_err_t ota_http_event(esp_http_client_event_t *e)
{
    char *location = e->user_data;
    if (e->event_id == HTTP_EVENT_ON_HEADER && location && e->header_key && e->header_value &&
        !strcasecmp(e->header_key, "Location"))
        snprintf(location, 1024, "%s", e->header_value);
    return ESP_OK;
}

static bool ota_url_allowed(const char *u)
{
    return !strncmp(u, NODE_OTA_RELEASES "/", strlen(NODE_OTA_RELEASES) + 1) ||
           !strncmp(u, "https://release-assets.githubusercontent.com/", 45) ||
           !strncmp(u, "https://objects.githubusercontent.com/", 38);
}

/* GET url into buf (up to cap bytes), following GitHub's redirects; with
 * redirect_out, stops at the first redirect and returns its target instead.
 * Returns the body length, or -1. */
static long ota_get(const char *url, uint8_t *buf, size_t cap, char *redirect_out)
{
    char *location = heap_caps_calloc(1, 1024, MALLOC_CAP_SPIRAM);
    if (!location) return -1;
    esp_http_client_config_t cfg = {
        .url = url, .crt_bundle_attach = ml_tls_bundle_attach, .disable_auto_redirect = true,
        .timeout_ms = 10000, .buffer_size = 2048, .buffer_size_tx = 1024,
        .event_handler = ota_http_event, .user_data = location};
    esp_http_client_handle_t c = esp_http_client_init(&cfg);
    long result = -1;
    if (!c) goto out;
    esp_http_client_set_header(c, "User-Agent", "RecoveryGateway-node-updater");
    for (int hop = 0; hop <= 4; hop++) {
        location[0] = 0;
        if (esp_http_client_open(c, 0) != ESP_OK) break;
        int64_t len = esp_http_client_fetch_headers(c);
        int code = esp_http_client_get_status_code(c);
        if (code >= 300 && code < 400) {
            esp_http_client_close(c);
            if (!location[0] || !ota_url_allowed(location)) break;
            if (redirect_out) {snprintf(redirect_out, 1024, "%s", location); result = 0; break;}
            if (esp_http_client_set_url(c, location) != ESP_OK) break;
            continue;
        }
        if (code != 200 || redirect_out || (len > 0 && (uint64_t)len > cap)) break;
        size_t used = 0;
        int64_t deadline = esp_timer_get_time() + 300LL * 1000000;
        bool ok = true;
        while (ok) {
            if (esp_timer_get_time() > deadline) {ok = false; break;}
            size_t room = cap - used;
            if (!room) {ok = len > 0 && used == (size_t)len; break;}
            errno = 0;
            int n = esp_http_client_read(c, (char *)buf + used, (int)(room > 4096 ? 4096 : room));
            if (n > 0) {
                used += (size_t)n;
                if (len > 0 && used == (size_t)len) break;
                continue;
            }
            if (n == -ESP_ERR_HTTP_EAGAIN || ((n == 0 || n == -1) && (errno == EAGAIN || errno == EWOULDBLOCK || errno == EINTR))) {
                vTaskDelay(pdMS_TO_TICKS(50));
                continue;
            }
            ok = n == 0 && esp_http_client_is_complete_data_received(c);
            break;
        }
        if (ok && (len <= 0 || used == (size_t)len)) result = (long)used;
        break;
    }
    esp_http_client_cleanup(c);
out:
    free(location);
    return result;
}

static bool hex_digest(const char *hex, uint8_t out[32])
{
    for (int i = 0; i < 32; i++) {
        unsigned v;
        if (!isxdigit((unsigned char)hex[2 * i]) || !isxdigit((unsigned char)hex[2 * i + 1]) ||
            sscanf(hex + 2 * i, "%2x", &v) != 1)
            return false;
        out[i] = (uint8_t)v;
    }
    return true;
}

/* The digest of `name` in a SHA256SUMS.txt ("<64 hex>  <name>" per line). */
static bool sums_lookup(const char *sums, const char *name, uint8_t out[32])
{
    size_t n = strlen(name);
    for (const char *line = sums; line && *line; line = strchr(line, '\n') ? strchr(line, '\n') + 1 : NULL) {
        const char *p = line + 64;
        if (strlen(line) < 66 + n) continue;
        while (*p == ' ' || *p == '*') p++;
        if (!strncmp(p, name, n) && (p[n] == '\n' || p[n] == '\r' || p[n] == 0)) return hex_digest(line, out);
    }
    return false;
}

static uint32_t rd16(const uint8_t *p) {return p[0] | (uint32_t)p[1] << 8;}
static uint32_t rd32(const uint8_t *p) {return rd16(p) | rd16(p + 2) << 16;}

/* Finds the first stored (uncompressed) entry whose name ends in `ext` in a
 * ZIP file, through its central directory. */
static bool zip_entry(const uint8_t *z, size_t len, const char *ext, const uint8_t **data, size_t *size)
{
    if (len < 22) return false;
    size_t eocd = len - 22, stop = len > 22 + 65535 ? len - 22 - 65535 : 0;
    while (rd32(z + eocd) != 0x06054b50) {if (eocd == stop) return false; eocd--;}
    uint32_t count = rd16(z + eocd + 10), cd = rd32(z + eocd + 16);
    size_t e = strlen(ext);
    for (uint32_t i = 0; i < count; i++) {
        if (cd + 46 > len || rd32(z + cd) != 0x02014b50) return false;
        uint32_t method = rd16(z + cd + 10), csize = rd32(z + cd + 20), usize = rd32(z + cd + 24);
        uint32_t nlen = rd16(z + cd + 28), xlen = rd16(z + cd + 30), clen = rd16(z + cd + 32), loc = rd32(z + cd + 42);
        const char *name = (const char *)z + cd + 46;
        if (cd + 46 + nlen > len) return false;
        if (nlen > e && !memcmp(name + nlen - e, ext, e)) {
            if (method != 0 || csize != usize || (size_t)loc + 30 > len || rd32(z + loc) != 0x04034b50) return false;
            size_t start = loc + 30 + rd16(z + loc + 26) + rd16(z + loc + 28);
            if (start + usize > len) return false;
            *data = z + start;
            *size = usize;
            return true;
        }
        cd += 46 + nlen + xlen + clen;
    }
    return false;
}

/* ---- Bluetooth -------------------------------------------------------- */

static int ota_wait(uint32_t ms)
{
    return xSemaphoreTake(s_ota_sem, pdMS_TO_TICKS(ms)) == pdTRUE ? s_ota_rc : BLE_HS_ETIMEOUT;
}
static void ota_arm(void) {xSemaphoreTake(s_ota_sem, 0); s_ota_rc = BLE_HS_ETIMEOUT;}
static void ota_done(int rc) {s_ota_rc = rc; xSemaphoreGive(s_ota_sem);}

static int dfu_gatt_cb(uint16_t conn, const struct ble_gatt_error *err, struct ble_gatt_attr *attr, void *arg)
{
    (void)conn; (void)attr; (void)arg;
    ota_done(err->status);
    return 0;
}

static int dfu_mtu_cb(uint16_t conn, const struct ble_gatt_error *err, uint16_t mtu, void *arg)
{
    (void)conn; (void)arg;
    if (err->status == 0) atomic_store(&s_dfu_mtu, mtu);
    ota_done(err->status);
    return 0;
}

static int dfu_svc_cb(uint16_t conn, const struct ble_gatt_error *err, const struct ble_gatt_svc *svc, void *arg)
{
    (void)conn; (void)arg;
    if (err->status == 0) {s_dfu_svc_s = svc->start_handle; s_dfu_svc_e = svc->end_handle; return 0;}
    ota_done(err->status == BLE_HS_EDONE ? 0 : err->status);
    return 0;
}

static int dfu_chr_cb(uint16_t conn, const struct ble_gatt_error *err, const struct ble_gatt_chr *chr, void *arg)
{
    (void)conn; (void)arg;
    if (err->status == 0) {
        if (ble_uuid_cmp(&chr->uuid.u, &DFU_CP.u) == 0) s_dfu_cp = chr->val_handle;
        else if (ble_uuid_cmp(&chr->uuid.u, &DFU_PKT.u) == 0) s_dfu_pkt = chr->val_handle;
        return 0;
    }
    ota_done(err->status == BLE_HS_EDONE ? 0 : err->status);
    return 0;
}

static int dfu_dsc_cb(uint16_t conn, const struct ble_gatt_error *err, uint16_t chr_val, const struct ble_gatt_dsc *dsc, void *arg)
{
    (void)conn; (void)chr_val; (void)arg;
    if (err->status == 0) {
        if (!s_dfu_cccd && dsc->handle > s_dfu_cp && dsc->uuid.u.type == BLE_UUID_TYPE_16 &&
            ble_uuid_u16(&dsc->uuid.u) == BLE_GATT_DSC_CLT_CFG_UUID16)
            s_dfu_cccd = dsc->handle;
        return 0;
    }
    ota_done(err->status == BLE_HS_EDONE ? 0 : err->status);
    return 0;
}

static int dfu_model_cb(uint16_t conn, const struct ble_gatt_error *err, struct ble_gatt_attr *attr, void *arg)
{
    (void)conn; (void)arg;
    if (err->status == 0 && attr) {
        uint16_t n = 0;
        if (ble_hs_mbuf_to_flat(attr->om, s_dfu_model, sizeof s_dfu_model - 1, &n) == 0) s_dfu_model[n] = 0;
        return 0;
    }
    ota_done(err->status == BLE_HS_EDONE ? 0 : err->status);
    return 0;
}

static bool addr_plus(const ble_addr_t *a, const ble_addr_t *b, int add)
{
    uint8_t v[6];
    memcpy(v, a->val, 6);
    for (int i = 0; i < 6 && add; i++) {v[i] = (uint8_t)(v[i] + 1); if (v[i]) add = 0;}
    return memcmp(v, b->val, 6) == 0;
}

static int dfu_gap_event(struct ble_gap_event *event, void *arg)
{
    switch (event->type) {
    case BLE_GAP_EVENT_DISC:
        /* The bootloader advertises with the node's address (bond shared by
         * BLEDfu) or with that address + 1. */
        if (!atomic_load(&s_dfu_found_ok) &&
            (addr_plus(&s_ota_node, &event->disc.addr, 0) || addr_plus(&s_ota_node, &event->disc.addr, 1))) {
            s_dfu_found = event->disc.addr;
            atomic_store(&s_dfu_found_ok, true);
            ble_gap_disc_cancel();
            ota_done(0);
        }
        return 0;
    case BLE_GAP_EVENT_DISC_COMPLETE:
        if (!atomic_load(&s_dfu_found_ok)) ota_done(BLE_HS_ETIMEOUT);
        return 0;
    case BLE_GAP_EVENT_CONNECT:
        if (event->connect.status == 0) atomic_store(&s_dfu_conn, event->connect.conn_handle);
        ota_done(event->connect.status);
        return 0;
    case BLE_GAP_EVENT_DISCONNECT: {
        atomic_store(&s_dfu_conn, BLE_HS_CONN_HANDLE_NONE);
        uint8_t gone[20] = {0xff};
        xQueueSend(s_dfu_notes, gone, 0);
        return 0;
    }
    case BLE_GAP_EVENT_ENC_CHANGE:
        ota_done(event->enc_change.status);
        return 0;
    case BLE_GAP_EVENT_MTU:
        atomic_store(&s_dfu_mtu, event->mtu.value);
        return 0;
    case BLE_GAP_EVENT_NOTIFY_RX:
        if (event->notify_rx.attr_handle == s_dfu_cp) {
            uint8_t note[20] = {0};
            uint16_t n = 0;
            ble_hs_mbuf_to_flat(event->notify_rx.om, note, sizeof note, &n);
            if (n && xQueueSend(s_dfu_notes, note, 0) != pdTRUE) ESP_LOGW(TAG, "node update: notification lost");
        }
        return 0;
    case BLE_GAP_EVENT_PASSKEY_ACTION:
    case BLE_GAP_EVENT_REPEAT_PAIRING:
        return gap_event(event, arg);   /* the node's fixed PIN, as for the bridge */
    default:
        return 0;
    }
}

/* Next control point notification: its first bytes in out, or -1 on timeout,
 * -2 when the link dropped. */
static int dfu_note(uint8_t out[20], uint32_t ms)
{
    if (xQueueReceive(s_dfu_notes, out, pdMS_TO_TICKS(ms)) != pdTRUE) return -1;
    return out[0] == 0xff ? -2 : 0;
}

/* Waits for the response to `op`, skipping packet receipts. */
static const char *dfu_response(uint8_t op, uint32_t ms)
{
    static char why[64];
    uint8_t n[20];
    for (;;) {
        int r = dfu_note(n, ms);
        if (r == -1) {snprintf(why, sizeof why, "no answer from the bootloader (step %u)", op); return why;}
        if (r == -2) return "the bootloader dropped the link";
        if (n[0] == 0x11) continue;
        if (n[0] != 0x10 || n[1] != op) continue;
        if (n[2] == 0x01) return NULL;
        static const char *const names[] = {"", "", "invalid state", "not supported", "image too large", "CRC error", "operation failed"};
        snprintf(why, sizeof why, "bootloader refused step %u: %s", op, n[2] < 7 ? names[n[2]] : "unknown error");
        return why;
    }
}

static int dfu_write(uint16_t conn, uint16_t handle, const void *data, uint16_t len)
{
    ota_arm();
    int rc = ble_gattc_write_flat(conn, handle, data, len, dfu_gatt_cb, NULL);
    return rc ? rc : ota_wait(10000);
}

/* Write without response, waiting out a full controller buffer. */
static int dfu_send(uint16_t conn, const void *data, uint16_t len)
{
    int64_t until = esp_timer_get_time() + 5000000;
    for (;;) {
        int rc = ble_gattc_write_no_rsp_flat(conn, s_dfu_pkt, data, len);
        if (rc != BLE_HS_ENOMEM && rc != BLE_HS_EBUSY) return rc;
        if (esp_timer_get_time() > until || atomic_load(&s_dfu_conn) == BLE_HS_CONN_HANDLE_NONE) return rc;
        vTaskDelay(pdMS_TO_TICKS(2));
    }
}

/* Finds the DFU service on conn and subscribes to its control point. */
static const char *dfu_discover(uint16_t conn)
{
    s_dfu_svc_s = s_dfu_svc_e = s_dfu_cp = s_dfu_pkt = s_dfu_cccd = 0;
    ota_arm();
    if (ble_gattc_disc_svc_by_uuid(conn, &DFU_SVC.u, dfu_svc_cb, NULL) || ota_wait(10000) || !s_dfu_svc_s)
        return "no DFU service on the node";
    ota_arm();
    if (ble_gattc_disc_all_chrs(conn, s_dfu_svc_s, s_dfu_svc_e, dfu_chr_cb, NULL) || ota_wait(10000) || !s_dfu_cp)
        return "DFU control point not found";
    ota_arm();
    if (ble_gattc_disc_all_dscs(conn, s_dfu_cp, s_dfu_svc_e, dfu_dsc_cb, NULL) || ota_wait(10000) || !s_dfu_cccd)
        return "DFU control point cannot notify";
    static const uint8_t on[2] = {1, 0};
    return dfu_write(conn, s_dfu_cccd, on, 2) ? "DFU notifications refused" : NULL;
}

static int board_family_of(const char *model)
{
    char m[sizeof s_dfu_model];
    size_t i = 0;
    for (; model[i] && i < sizeof m - 1; i++) m[i] = (char)tolower((unsigned char)model[i]);
    m[i] = 0;
    if (strstr(m, "xiao")) return FAM_XIAO;
    if (strstr(m, "4631") || strstr(m, "wisblock")) return FAM_RAK;
    if (strstr(m, "promicro") || strstr(m, "pro_micro") || strstr(m, "pro micro") || strstr(m, "nice") || strstr(m, "supermini"))
        return FAM_PROMICRO;
    return FAM_NONE;
}

/* Asks the running node to restart into its bootloader, over the bridge's link. */
static const char *dfu_trigger(void)
{
    uint16_t conn = (uint16_t)atomic_load(&s_conn);
    if (conn == BLE_HS_CONN_HANDLE_NONE) return NULL;   /* maybe already in the bootloader: look for it */
    for (int i = 0; i < 250 && s_gatt_busy; i++) vTaskDelay(pdMS_TO_TICKS(20));
    const char *why = dfu_discover(conn);
    if (why) return why;
    static const uint8_t start[2] = {0x01, 0x04};   /* START_DFU, application */
    int rc = dfu_write(conn, s_dfu_cp, start, 2);
    if (rc == BLE_HS_ERR_ATT_BASE + BLE_ATT_ERR_INSUFFICIENT_AUTHEN || rc == BLE_HS_ERR_ATT_BASE + BLE_ATT_ERR_INSUFFICIENT_ENC)
        return "the node refused: its Bluetooth must use a fixed PIN for updates";
    for (int i = 0; i < 100 && atomic_load(&s_conn) != BLE_HS_CONN_HANDLE_NONE; i++) vTaskDelay(pdMS_TO_TICKS(100));
    if (atomic_load(&s_conn) != BLE_HS_CONN_HANDLE_NONE) return "the node did not restart into its bootloader";
    return NULL;
}

/* Bootloader found, connected and identified; returns the DFU link or NONE. */
static const char *dfu_connect(int family, uint16_t *out)
{
    atomic_store(&s_dfu_found_ok, false);
    struct ble_gap_disc_params p = {.itvl = 0x60, .window = 0x30, .filter_duplicates = 1, .passive = 1};
    ota_arm();
    if (ble_gap_disc(s_own_addr_type, 40000, &p, dfu_gap_event, NULL) != 0) return "scan for the bootloader not started";
    if (ota_wait(41000) || !atomic_load(&s_dfu_found_ok)) return "the node's bootloader was not found within 40 s";
    static const struct ble_gap_conn_params cp = {
        .scan_itvl = 0x60, .scan_window = 0x30, .itvl_min = 6, .itvl_max = 12, .latency = 0,
        .supervision_timeout = 400, .min_ce_len = 0, .max_ce_len = 0};
    xQueueReset(s_dfu_notes);
    atomic_store(&s_dfu_mtu, 23);
    ota_arm();
    if (ble_gap_connect(s_own_addr_type, &s_dfu_found, 15000, &cp, dfu_gap_event, NULL) != 0 || ota_wait(16000))
        return "could not connect to the bootloader";
    uint16_t conn = (uint16_t)atomic_load(&s_dfu_conn);
    *out = conn;
    ota_arm();
    if (ble_gattc_exchange_mtu(conn, dfu_mtu_cb, NULL) == 0) ota_wait(5000);
    s_dfu_model[0] = 0;
    ble_uuid16_t model_uuid = BLE_UUID16_INIT(0x2A24);
    ota_arm();
    if (ble_gattc_read_by_uuid(conn, 1, 0xffff, &model_uuid.u, dfu_model_cb, NULL) == 0) ota_wait(5000);
    int found = s_dfu_model[0] ? board_family_of(s_dfu_model) : FAM_NONE;
    if (found != FAM_NONE && found != family) {
        static char why[96];
        snprintf(why, sizeof why, "the bootloader says \"%s\", not the chosen board: nothing written", s_dfu_model);
        return why;
    }
    const char *why = dfu_discover(conn);
    if (why) return why;
    return NULL;
}

/* The legacy DFU upload: START, init packet, image with receipts, VALIDATE, ACTIVATE. */
static const char *dfu_upload(uint16_t conn, const uint8_t *bin, size_t bin_len, const uint8_t *dat, size_t dat_len)
{
    uint8_t sizes[12] = {0};
    for (int i = 0; i < 4; i++) sizes[8 + i] = (uint8_t)(bin_len >> (8 * i));
    static const uint8_t start[2] = {0x01, 0x04};
    int rc = dfu_write(conn, s_dfu_cp, start, 2);
    if (rc == BLE_HS_ERR_ATT_BASE + BLE_ATT_ERR_INSUFFICIENT_AUTHEN || rc == BLE_HS_ERR_ATT_BASE + BLE_ATT_ERR_INSUFFICIENT_ENC) {
        ota_arm();
        if (ble_gap_security_initiate(conn) != 0 || ota_wait(20000)) return "the bootloader wants encryption, which failed";
        rc = dfu_write(conn, s_dfu_cp, start, 2);
    }
    if (rc) return "the bootloader refused the start";
    if (dfu_send(conn, sizes, sizeof sizes)) return "image size not sent";
    ota_say(-1, "Erasing the node's old firmware");
    const char *why = dfu_response(0x01, 90000);   /* the bootloader erases first */
    if (why) return why;
    static const uint8_t init_start[2] = {0x02, 0x00}, init_end[2] = {0x02, 0x01};
    if (dfu_write(conn, s_dfu_cp, init_start, 2)) return "init packet refused";
    for (size_t off = 0; off < dat_len; off += 20)
        if (dfu_send(conn, dat + off, (uint16_t)(dat_len - off > 20 ? 20 : dat_len - off))) return "init packet not sent";
    if (dfu_write(conn, s_dfu_cp, init_end, 2)) return "init packet refused";
    if ((why = dfu_response(0x02, 10000))) return why;
    static const uint8_t prn[3] = {0x08, NODE_OTA_PRN, 0x00}, receive[1] = {0x03};
    if (dfu_write(conn, s_dfu_cp, prn, 3) || dfu_write(conn, s_dfu_cp, receive, 1)) return "the bootloader refused the image";
    uint32_t mtu = atomic_load(&s_dfu_mtu);
    uint16_t chunk = (uint16_t)((mtu > 23 ? (mtu - 3 > 244 ? 244 : mtu - 3) : 20) & ~3u);
    if (chunk < 20) chunk = 20;
    ota_say(-1, "Sending the image to the node (%u bytes in %u-byte packets)", (unsigned)bin_len, chunk);
    size_t off = 0;
    unsigned since = 0;
    while (off < bin_len) {
        uint16_t n = (uint16_t)(bin_len - off > chunk ? chunk : bin_len - off);
        if (dfu_send(conn, bin + off, n)) return atomic_load(&s_dfu_conn) == BLE_HS_CONN_HANDLE_NONE ? "the link dropped while sending" : "a packet was not sent";
        off += n;
        atomic_store(&s_ota_progress, (unsigned)(off * 100 / bin_len));
        if (++since == NODE_OTA_PRN && off < bin_len) {
            since = 0;
            uint8_t note[20];
            for (;;) {
                int r = dfu_note(note, 10000);
                if (r == -1) return "no receipt from the bootloader";
                if (r == -2) return "the link dropped while sending";
                if (note[0] == 0x11) {
                    if (rd32(note + 1) != off) return "the bootloader lost data (receipt mismatch)";
                    break;
                }
                if (note[0] == 0x10) return "the bootloader stopped the transfer";
            }
        }
    }
    if ((why = dfu_response(0x03, 60000))) return why;
    static const uint8_t validate[1] = {0x04}, activate[1] = {0x05};
    if (dfu_write(conn, s_dfu_cp, validate, 1)) return "validation request refused";
    if ((why = dfu_response(0x04, 60000))) return why;
    dfu_write(conn, s_dfu_cp, activate, 1);   /* the node resets, maybe before answering */
    for (int i = 0; i < 100 && atomic_load(&s_dfu_conn) != BLE_HS_CONN_HANDLE_NONE; i++) vTaskDelay(pdMS_TO_TICKS(100));
    return NULL;
}

static void node_ota_task(void *arg)
{
    (void)arg;
    int board = s_ota_board;
    uint8_t *sums = heap_caps_malloc(NODE_OTA_SUMS_MAX + 1, MALLOC_CAP_SPIRAM);
    uint8_t *zip = heap_caps_malloc(NODE_OTA_ZIP_MAX, MALLOC_CAP_SPIRAM);
    char *url = heap_caps_malloc(1024, MALLOC_CAP_SPIRAM);
    char version[24] = "", asset[128];
    const char *why = NULL;
    uint16_t dfu = BLE_HS_CONN_HANDLE_NONE;
    bool touched_node = false;
    if (!sums || !zip || !url) {why = "not enough memory"; goto end;}

    ota_say(-1, "Looking up the latest FW+137 release");
    if (ota_get(NODE_OTA_RELEASES "/latest", NULL, 0, url) != 0 || !strstr(url, "/releases/tag/v")) {
        why = "the latest release could not be found (no internet?)";
        goto end;
    }
    snprintf(version, sizeof version, "%s", strstr(url, "/releases/tag/v") + 15);
    for (char *p = version; *p; p++) if (!isalnum((unsigned char)*p) && *p != '.') {*p = 0; break;}
    xSemaphoreTake(s_lock, portMAX_DELAY);
    snprintf(s_ota_version, sizeof s_ota_version, "%s", version);
    xSemaphoreGive(s_lock);
    snprintf(asset, sizeof asset, "firmware-%s_bleudp-%s-ota.zip", NODE_OTA_BOARDS[board].env, version);

    ota_say(-1, "Downloading %s", asset);
    snprintf(url, 1024, NODE_OTA_RELEASES "/download/v%s/SHA256SUMS.txt", version);
    long sums_len = ota_get(url, sums, NODE_OTA_SUMS_MAX, NULL);
    uint8_t want[32], got[32];
    if (sums_len <= 0) {why = "SHA256SUMS.txt not downloaded"; goto end;}
    sums[sums_len] = 0;
    if (!sums_lookup((const char *)sums, asset, want)) {why = "this board has no bridge build in the release"; goto end;}
    snprintf(url, 1024, NODE_OTA_RELEASES "/download/v%s/%s", version, asset);
    long zip_len = ota_get(url, zip, NODE_OTA_ZIP_MAX, NULL);
    if (zip_len <= 0) {why = "the package was not downloaded"; goto end;}
    if (mbedtls_md(mbedtls_md_info_from_type(MBEDTLS_MD_SHA256), zip, (size_t)zip_len, got) != 0 || memcmp(want, got, 32)) {
        why = "the package does not match its SHA-256: nothing sent to the node";
        goto end;
    }
    const uint8_t *bin, *dat;
    size_t bin_len, dat_len;
    if (!zip_entry(zip, (size_t)zip_len, ".bin", &bin, &bin_len) || !zip_entry(zip, (size_t)zip_len, ".dat", &dat, &dat_len) ||
        dat_len < 14 || dat_len > 64 || bin_len < 1024) {
        why = "the package has no usable image";
        goto end;
    }

    /* From here the bridge stands aside: no scans, no frames, no TCP client. */
    atomic_store(&s_ota_active, true);
    ble_gap_disc_cancel();
    uint16_t conn = (uint16_t)atomic_load(&s_conn);
    struct ble_gap_conn_desc desc;
    if (conn != BLE_HS_CONN_HANDLE_NONE && ble_gap_conn_find(conn, &desc) == 0) {s_ota_node = desc.peer_ota_addr; s_ota_node_known = true;}
    if (!s_ota_node_known) {why = "connect the gateway to the node first"; goto end;}
    ota_say(-1, "Restarting the node into its bootloader");
    touched_node = true;
    if ((why = dfu_trigger())) goto end;
    ota_say(-1, "Looking for the node's bootloader");
    vTaskDelay(pdMS_TO_TICKS(1500));
    if ((why = dfu_connect(NODE_OTA_BOARDS[board].family, &dfu))) goto end;
    why = dfu_upload(dfu, bin, bin_len, dat, dat_len);

end:
    dfu = (uint16_t)atomic_load(&s_dfu_conn);
    if (dfu != BLE_HS_CONN_HANDLE_NONE) ble_gap_terminate(dfu, BLE_ERR_REM_USER_CONN_TERM);
    if (why) ota_say(OTA_FAILED, "Not updated: %s.%s", why,
                     touched_node ? " The node may wait in its bootloader: try again, or flash it over USB." : "");
    else ota_say(OTA_DONE, "Updated to %s. The node restarts and the gateway connects to it again.", version);
    free(sums);
    free(zip);
    free(url);
    atomic_store(&s_ota_active, false);
    scan_later(why ? RECONNECT_MS : 8000);
    vTaskDeleteWithCaps(NULL);
}

/* Starts the update worker for a board env; NULL, or why not. */
static const char *node_update_begin(const char *env)
{
    int board = -1;
    for (unsigned i = 0; i < NODE_OTA_BOARD_COUNT; i++) if (!strcmp(env, NODE_OTA_BOARDS[i].env)) board = (int)i;
    const char *why = NULL;
    if (board < 0) why = "unknown board";
    else if (!s_stack_started || !current().enabled) why = "the bridge is off";
    else if (atomic_load(&s_ota_phase) == OTA_RUNNING) why = "an update is already running";
    else if (atomic_load(&s_conn) == BLE_HS_CONN_HANDLE_NONE && !s_ota_node_known) why = "connect the gateway to the node first";
    if (!why && !s_ota_sem) s_ota_sem = xSemaphoreCreateBinary();
    if (!why && !s_dfu_notes) s_dfu_notes = xQueueCreateWithCaps(8, 20, MALLOC_CAP_SPIRAM);
    if (!why && (!s_ota_sem || !s_dfu_notes)) why = "not enough memory";
    if (!why) {
        s_ota_board = board;
        atomic_store(&s_ota_progress, 0);
        ota_say(OTA_RUNNING, "Starting");
        if (xTaskCreateWithCaps(node_ota_task, "node_ota", 16384, NULL, 4, NULL, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT) != pdPASS) {
            ota_say(OTA_FAILED, "Not started: not enough memory");
            why = "not enough memory";
        }
    }
    return why;
}

/* {"node_update": "<board env>"} from the card. */
static esp_err_t start_node_update(httpd_req_t *req, const char *env)
{
    const char *why = node_update_begin(env);
    httpd_resp_set_type(req, "application/json");
    if (why) {
        httpd_resp_set_status(req, "409 Conflict");
        char text[128];
        snprintf(text, sizeof text, "{\"ok\":false,\"error\":\"%s\"}", why);
        return httpd_resp_sendstr(req, text);
    }
    return httpd_resp_sendstr(req, "{\"ok\":true}");
}

/* Console: node_update <board env>, for a gateway without its web UI at hand. */
static int cmd_node_update(int argc, char **argv)
{
    if (argc != 2) {
        puts("usage: node_update <board>: seeed_xiao_nrf52840_kit | rak4631 | nrf52_promicro_diy_tcxo | rak_killer_v2");
        return 1;
    }
    const char *why = node_update_begin(argv[1]);
    puts(why ? why : "node update started; progress in the log (node update: ...)");
    return why ? 1 : 0;
}

void ble_bridge_register_console(void)
{
    const esp_console_cmd_t cmd = {
        .command = "node_update",
        .help = "Update the bridged nRF52 node to the latest FW+137 bridge build over Bluetooth",
        .hint = "<board>",
        .func = cmd_node_update,
    };
    (void)esp_console_cmd_register(&cmd);
}

static void add_node_update_json(cJSON *root)
{
    cJSON *u = cJSON_AddObjectToObject(root, "node_update");
    if (!u) return;
    static const char *const phases[] = {"idle", "running", "done", "failed"};
    int phase = atomic_load(&s_ota_phase);
    cJSON_AddStringToObject(u, "state", phases[phase & 3]);
    cJSON_AddNumberToObject(u, "progress", atomic_load(&s_ota_progress));
    xSemaphoreTake(s_lock, portMAX_DELAY);
    cJSON_AddStringToObject(u, "text", s_ota_text);
    cJSON_AddStringToObject(u, "version", s_ota_version);
    xSemaphoreGive(s_lock);
    cJSON *boards = cJSON_AddArrayToObject(u, "boards");
    for (unsigned i = 0; boards && i < NODE_OTA_BOARD_COUNT; i++) {
        cJSON *b = cJSON_CreateObject();
        if (!b) break;
        cJSON_AddStringToObject(b, "env", NODE_OTA_BOARDS[i].env);
        cJSON_AddStringToObject(b, "label", NODE_OTA_BOARDS[i].label);
        cJSON_AddItemToArray(boards, b);
    }
}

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
    char skipping[18] = "";
    xSemaphoreTake(s_lock, portMAX_DELAY);
    if (s_user_skip_set && c.any) {
        uint8_t a[6];
        for (int i = 0; i < 6; i++) a[i] = s_user_skip.val[5 - i];
        format_addr(a, skipping, sizeof skipping);
    }
    xSemaphoreGive(s_lock);
    cJSON_AddBoolToObject(root, "enabled", c.enabled);
    cJSON_AddStringToObject(root, "skipping", skipping);
    add_node_update_json(root);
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
/* {"disconnect": true}: drops the node's link. With an empty address the node
 * is skipped until the next save or restart; with an address the gateway
 * connects to it again. */
static esp_err_t disconnect_by_hand(httpd_req_t *req)
{
    uint16_t conn = (uint16_t)atomic_load(&s_conn);
    httpd_resp_set_type(req, "application/json");
    if (!s_stack_started || conn == BLE_HS_CONN_HANDLE_NONE) {
        httpd_resp_set_status(req, "409 Conflict");
        return httpd_resp_sendstr(req, "{\"ok\":false,\"error\":\"no node is connected\"}");
    }
    bool skip = current().any;
    struct ble_gap_conn_desc d;
    if (skip && ble_gap_conn_find(conn, &d) == 0) {
        xSemaphoreTake(s_lock, portMAX_DELAY);
        s_user_skip = d.peer_ota_addr;
        s_user_skip_set = true;
        xSemaphoreGive(s_lock);
    }
    ble_gap_terminate(conn, BLE_ERR_REM_USER_CONN_TERM);
    ESP_LOGI(TAG, "disconnected by hand%s", skip ? ", node skipped" : "");
    return httpd_resp_sendstr(req, skip ? "{\"ok\":true,\"skipped\":true}" : "{\"ok\":true,\"skipped\":false}");
}

static esp_err_t post_bridge(httpd_req_t *req)
{
    if (web_ui_require_auth(req) != ESP_OK) return ESP_FAIL;
    char body[256];
    int total = req->content_len, received = 0;
    bool ok = total > 0 && total < (int)sizeof body;
    while (ok && received < total) {int n = httpd_req_recv(req, body + received, total - received); if (n <= 0) ok = false; else received += n;}
    body[ok ? received : 0] = 0;
    cJSON *root = ok ? json_guard_parse(body) : NULL;
    if (cJSON_IsTrue(cJSON_GetObjectItemCaseSensitive(root, "disconnect"))) {
        cJSON_Delete(root);
        return disconnect_by_hand(req);
    }
    const cJSON *update = cJSON_GetObjectItemCaseSensitive(root, "node_update");
    if (cJSON_IsString(update)) {
        char env[40];
        snprintf(env, sizeof env, "%s", update->valuestring);
        cJSON_Delete(root);
        return start_node_update(req, env);
    }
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
    if (ok) {   /* a save ends a skip made with the Disconnect button */
        xSemaphoreTake(s_lock, portMAX_DELAY);
        s_user_skip_set = false;
        xSemaphoreGive(s_lock);
    }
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
