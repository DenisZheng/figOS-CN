// 主机测试替身：只模拟 NimBLE、NVS 和界面边界；测试直接编译固件的状态机和持久化代码。
#define BT_TEST 1
#define EXT_RAM_BSS_ATTR
typedef int portMUX_TYPE;
#define portMUX_INITIALIZER_UNLOCKED 0
#define portENTER_CRITICAL(m) ((void)(m))
#define portEXIT_CRITICAL(m) ((void)(m))
#include <assert.h>
#include <stdatomic.h>
#include <stdlib.h>
#include <stdio.h>
#include <stdint.h>
#include <stdbool.h>
#include <string.h>
#include "ancs_filter.h"

typedef int TaskHandle_t;
typedef struct { unsigned char val[6], type; } ble_addr_t;
typedef struct { uint16_t id; uint8_t raw[16]; } ble_uuid_t;
typedef struct { ble_uuid_t u; } ble_uuid128_t;
#define BLE_UUID128_INIT(...) { .u = {.raw = {__VA_ARGS__}} }
#define BLE_UUID16_DECLARE(n) (&(ble_uuid_t){.id=(n)})
#define ble_uuid_cmp(a,b) memcmp(a,b,sizeof(ble_uuid_t))
#define ble_addr_cmp(a,b) memcmp(a,b,sizeof(ble_addr_t))
#define BLE_ADDR_IS_STATIC(a) ((a)->type == BLE_ADDR_RANDOM && ((a)->val[5] & 0xc0) == 0xc0)
struct ble_npl_event { int x; };
struct ble_npl_callout { int64_t due; };
struct ble_gap_conn_desc {
    struct { int encrypted, authenticated, bonded, key_size; } sec_state;
    ble_addr_t peer_id_addr;
    uint16_t conn_handle, conn_itvl, conn_latency, supervision_timeout;
};
struct ble_sm_io { int action, numcmp_accept; };
struct ble_gap_upd_params { int itvl_min, itvl_max, latency, supervision_timeout; };
struct ble_gatt_error { int status; };
struct ble_gatt_svc { unsigned start_handle, end_handle; ble_uuid128_t uuid; };
struct ble_gatt_dsc { unsigned handle; ble_uuid128_t uuid; };
struct ble_gatt_chr { unsigned def_handle, val_handle, properties; ble_uuid128_t uuid; };
struct ble_gatt_attr { int x; };
struct ble_gap_adv_params { int conn_mode, disc_mode, filter_policy; };
struct ble_hs_adv_fields { int flags, sol_num_uuids128, name_is_complete; size_t name_len; const uint8_t *name; const ble_uuid128_t *sol_uuids128; };
struct ble_gap_disc_params { int filter_duplicates, passive; };
struct ble_gap_disc_desc { int event_type; ble_addr_t addr; const uint8_t *data; int length_data; };
typedef struct { const uint8_t *bytes; size_t n; } packet_t;
struct ble_gap_event {
    int type;
    struct { unsigned conn_handle; int status; } connect, conn_update, enc_change;
    struct { struct ble_gap_conn_desc conn; int reason; } disconnect;
    struct { unsigned conn_handle; int status; } term_failure;
    struct { unsigned conn_handle; const struct ble_gap_upd_params *peer_params; } conn_update_req;
    struct { unsigned conn_handle; struct { int action, numcmp; } params; } passkey;
    struct { unsigned conn_handle, attr_handle; bool indication; packet_t *om; } notify_rx;
    struct { int reason; } adv_complete, disc_complete;
    struct ble_gap_disc_desc disc;
};
typedef struct { const char *title, *text; void *ctx; void (*on_confirm)(void *), (*on_dismiss)(void *), (*on_swiped)(void *); } fig_alert_t;
enum { BLE_GAP_EVENT_CONNECT, BLE_GAP_EVENT_DISCONNECT, BLE_GAP_EVENT_REPEAT_PAIRING,
       BLE_GAP_EVENT_PASSKEY_ACTION, BLE_GAP_EVENT_ENC_CHANGE, BLE_GAP_EVENT_NOTIFY_RX,
       BLE_GAP_EVENT_CONN_UPDATE, BLE_GAP_EVENT_ADV_COMPLETE, BLE_GAP_REPEAT_PAIRING_IGNORE,
       BLE_GAP_EVENT_CONN_UPDATE_REQ, BLE_GAP_EVENT_L2CAP_UPDATE_REQ, BLE_GAP_EVENT_TERM_FAILURE,
       BLE_GAP_EVENT_DISC, BLE_GAP_EVENT_DISC_COMPLETE,
       BLE_HCI_ADV_RPT_EVTYPE_ADV_IND, BLE_HCI_ADV_RPT_EVTYPE_DIR_IND, BLE_HCI_ADV_RPT_EVTYPE_SCAN_RSP,
       BLE_HS_EAPP = 9, BLE_HS_ETIMEOUT = 13, BLE_HS_EDONE = 14, BLE_HS_EALREADY = 2, BLE_HS_ENOTCONN = 7, BLE_SM_IOACT_NUMCMP = 4,
       BLE_HS_CONN_HANDLE_NONE = 65535, BLE_ERR_REM_USER_CONN_TERM = 19, BLE_GATT_CHR_PROP_WRITE = 8,
       BLE_GATT_CHR_PROP_NOTIFY = 16, BLE_GATT_CHR_PROP_INDICATE = 32, BLE_HS_FOREVER = -1,
       BLE_GAP_CONN_MODE_UND, BLE_GAP_DISC_MODE_GEN, BLE_OWN_ADDR_RPA_PUBLIC_DEFAULT, BLE_GAP_DISC_MODE_NON, BLE_HCI_ADV_FILT_NONE, BLE_HCI_ADV_FILT_CONN, BLE_HS_ADV_F_BREDR_UNSUP, BLE_HS_ADV_F_DISC_GEN };
#define BLE_HS_ATT_ERR(n) (256+(n))
#define BLE_GAP_CONN_ITVL_MS(n) ((n)*4/5)
#define BLE_GAP_SUPERVISION_TIMEOUT_MS(n) ((n)/10)
static int64_t now;
static int immediate;

enum { BLE_ADDR_PUBLIC, BLE_ADDR_RANDOM, BLE_STORE_OBJ_TYPE_PEER_SEC, NVS_READONLY, NVS_READWRITE,
       ESP_ERR_NVS_NOT_FOUND, ESP_ERR_INVALID_STATE, ESP_OK = 0 };
struct ble_store_key_sec { ble_addr_t peer_addr; };
struct ble_store_key_local_irk { ble_addr_t addr; };
struct ble_store_value_sec {
    ble_addr_t peer_addr;
    int sc, authenticated, key_size, irk_present, ltk_present;
    uint8_t irk[16], ltk[16];
};
struct ble_store_value_local_irk { ble_addr_t addr; uint8_t irk[16]; };
union ble_store_value { struct ble_store_value_sec sec; };
static struct ble_store_value_sec mine, other;
static struct ble_store_value_local_irk local_id;
static int saved, failed, launches, filter, erased, launch_failed;
static unsigned char flash[256];
static int radio = -1;
typedef int nvs_handle_t;
typedef int esp_err_t;
#define mbedtls_platform_zeroize(p,n) memset(p,0,n)
#define nvs_close(h) ((void)(h))
#define nvs_commit(h) (failed ? -1 : 0)
static int nvs_open(const char *ns, int mode, int *h)
{
    assert(!strcmp(ns, "fig.iphone"));
    *h = mode;
    return !saved && radio < 0 && mode == NVS_READONLY ? ESP_ERR_NVS_NOT_FOUND : 0;
}
static int nvs_set_u8(int h, const char *key, uint8_t v)
{
    assert(h == NVS_READWRITE && !strcmp(key,"radio"));
    if (failed) return -1;
    radio = v;
    return 0;
}
static int nvs_get_u8(int h, const char *key, uint8_t *v)
{
    assert(!strcmp(key,"radio"));
    if (radio < 0) return ESP_ERR_NVS_NOT_FOUND;
    *v = radio;
    return 0;
}
static int nvs_get_blob(int h, const char *key, void *p, size_t *n)
{
    assert(!strcmp(key,"bond"));
    if (!saved) return ESP_ERR_NVS_NOT_FOUND;
    if ((int)*n < saved) return -1;
    *n = saved;
    memcpy(p, flash, saved);
    return 0;
}
static int nvs_set_blob(int h, const char *key, const void *p, size_t n)
{
    assert(h == NVS_READWRITE && !strcmp(key,"bond") && n <= sizeof flash);
    if (failed) return -1;
    saved = n;
    memcpy(flash, p, n);
    return 0;
}
static int nvs_erase_key(int h, const char *key)
{
    assert(h == NVS_READWRITE && !strcmp(key,"bond"));
    if (failed) return -1;
    saved = 0;
    erased++;
    return 0;
}
#define ble_store_write_our_sec(v) (mine = *(v), 0)
#define ble_store_write(t,v) (other = (v)->sec, 0)
#define ble_store_write_local_irk(v) (local_id = *(v), 0)
#define ble_store_read_our_sec(k,v) (*(v) = mine, ble_addr_cmp(&(k)->peer_addr, &mine.peer_addr))
#define ble_store_read_peer_sec(k,v) (*(v) = other, ble_addr_cmp(&(k)->peer_addr, &other.peer_addr))
#define ble_store_read_local_irk(k,v) ((void)(k), *(v) = local_id, 0)
static int ble_store_util_bonded_peers(ble_addr_t *p, int *n, int max)
{
    assert(max == 1);
    *n = mine.ltk_present;
    if (*n) *p = mine.peer_addr;
    return 0;
}
static int ble_gap_unpair(const ble_addr_t *p)
{
    assert(!ble_addr_cmp(p, &mine.peer_addr));
    mine = other = (struct ble_store_value_sec){0};
    return 0;
}
static int ble_gap_wl_set(const ble_addr_t *p, int n)
{
    assert(!n || (n == 1 && !ble_addr_cmp(p, &mine.peer_addr)));
    filter = n;
    return 0;
}

static int adv, confirms, disconnects, scans, nwrite, updates, desired, dialog;
static uint8_t bytes[6];
static unsigned handle, size, from, to;
static const char *last_label;
static struct ble_gap_conn_desc peer = {{1,1,1,16},{{1},0},7,24,0,400};
static fig_alert_t alert;

#define fig_tr(s) (s)
#define fig_console_add(name,cmd) ((void)(cmd))
static void fig_notify(void *app, const char *title, const char *label, void *tap, void *ctx)
{ assert(!strcmp(title, "iPhone")); last_label = label; }
static void fig_alert_open(const fig_alert_t *a) { assert(!dialog && a->title && a->text); alert = *a; dialog = 1; }
static void fig_alert_close(void) { dialog = 0; }
static bool fig_dialog_any(void) { return dialog; }
static void *fig_alert_ctx(void) { return dialog ? alert.ctx : NULL; }
static void pm_kick(void) {}
static unsigned posted;
#define ble_npl_eventq_put(q,e) ((void)(e), posted++)
#define ble_npl_callout_stop(t) ((t)->due = 0)
#define ble_npl_callout_reset(t,d) ((t)->due = now + (int64_t)(d) * 1000, 0)
#define ble_npl_time_ms_to_ticks32(ms) (ms)
#define esp_timer_get_time() now
#define ble_gap_adv_active() (adv != 0)
#define ble_gap_adv_stop() (adv = 0)
static int searching, attempts, cancels;
static ble_addr_t dial_addr;
static void *gap_tag;
#define ble_gap_adv_start(addr,peer,time,p,cb,arg) (assert(!adv && !searching && (addr) == BLE_OWN_ADDR_RPA_PUBLIC_DEFAULT && \
    (p)->filter_policy == (filter ? BLE_HCI_ADV_FILT_CONN : BLE_HCI_ADV_FILT_NONE)), gap_tag = (arg), adv = (time), 0)
#define ble_gap_disc_active() (searching != 0)
#define ble_gap_disc_cancel() (searching = 0)
#define ble_gap_disc(addr,time,p,cb,arg) (assert(!adv && !searching && (p)->filter_duplicates && !(p)->passive), \
    gap_tag = (arg), searching = (time), 0)
#define ble_gap_conn_cancel() (cancels++, 0)
#define ble_gap_connect(addr,target,time,params,cb,arg) (gap_tag = (arg), dial((target),(time)))
static int dial(const ble_addr_t *target, int duration)
{
    assert(!adv && !searching && duration == 30000 && (!!target != !!filter));
    attempts++;
    if (target) dial_addr = *target;
    return 0;
}
static int ble_hs_adv_parse_fields(struct ble_hs_adv_fields *f, const uint8_t *data, int n)
{
    *f = (struct ble_hs_adv_fields){ .name=data, .name_len=n, .name_is_complete=1 };
    return 0;
}
#define ble_svc_gap_device_name_set(n) 0
#define ble_gap_terminate(h,r) (disconnects++, 0)
#define ble_gap_security_initiate(h) 0
#define ble_gap_conn_find(h,d) (*(d) = peer, 0)
#define ble_sm_inject_io(h,io) (confirms += (io)->numcmp_accept, 0)
#define ble_gap_update_params(h,p) (updates++, desired = (p)->itvl_max, immediate)
#define ble_gattc_disc_all_svcs(h,cb,t) (scans++, 0)
#define ble_gattc_disc_all_chrs(h,a,b,cb,t) (from=(a), to=(b), 0)
#define ble_gattc_disc_all_dscs(h,a,b,cb,t) (from=(a), to=(b), 0)
static int ble_gap_adv_set_fields(struct ble_hs_adv_fields *f)
{ assert(f->sol_num_uuids128 == 1 && f->sol_uuids128 && f->name_len + 23 <= 31); return 0; }
static int ble_gattc_write_flat(int h, unsigned a, void *p, unsigned len, void *cb, void *tag)
{ assert(len <= 6); nwrite++; handle = a; size = len; memcpy(bytes, p, len); return 0; }
static int ble_hs_mbuf_to_flat(packet_t *p, void *out, size_t cap, uint16_t *n)
{ if (p->n > cap) return 1; memcpy(out, p->bytes, p->n); *n = p->n; return 0; }


#include "bt_bond.c"
static bool launch(void) { launches++; return !launch_failed && (!saved || bond_restore()); }
#include "iphone.c"
#include "bluetooth.c"
