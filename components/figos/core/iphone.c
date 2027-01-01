// figOS-CN：iPhone 通知是可选的 GATT 客户端，不控制蓝牙电源、连接或配对。
#include "bluetooth.h"
#ifdef FIG_BLUETOOTH
#include "iphone.h"
#include <string.h>

const ble_uuid128_t iphone_ancs = BLE_UUID128_INIT(
    0xd0,0x00,0x2d,0x12,0x1e,0x4b,0x0f,0xa4,0x99,0x4e,0xce,0xb5,0x31,0xf4,0x05,0x79);
static const ble_uuid128_t source = BLE_UUID128_INIT(
    0xbd,0x1d,0xa2,0x99,0xe6,0x25,0x58,0x8c,0xd9,0x42,0x01,0x63,0x0d,0x12,0xbf,0x9f);
static const ble_uuid128_t control = BLE_UUID128_INIT(
    0xd9,0xd9,0xaa,0xfd,0xbd,0x9b,0x21,0x98,0xa8,0x49,0xe1,0x45,0xf3,0xd8,0xd1,0x69);
static const ble_uuid128_t data = BLE_UUID128_INIT(
    0xfb,0x7b,0x7c,0xce,0x6a,0xb3,0x44,0xbe,0xb5,0x4b,0xd6,0x24,0xe9,0xc6,0xea,0x22);

// 仅在两端都完成加密与身份验证后进行服务发现。所有异步回调都绑定到本次发现。
typedef struct { uint16_t value, end, cccd; } characteristic_t;
typedef struct { uint16_t start, end; } range_t;
static struct {
    range_t gatt, phone;
    characteristic_t changed, ds, ns, *target;
    uint16_t cp;
    bool scanning_gatt;
    ancs_filter_t filter;
} g;

static enum { QUIET, DISCOVERY, WAIT_SERVICE, SUBSCRIBING, READY, MUTING } ancs_phase;
static uint16_t client = BLE_HS_CONN_HANDLE_NONE;
static unsigned client_epoch;
static bool resume;

static void *ticket(void) { return (void *)(uintptr_t)client_epoch; }
static bool current(uint16_t h, void *tag)
{
    return h == client && tag == ticket() && ancs_phase != QUIET && ancs_phase != MUTING && bt_alerts_wanted();
}

void iphone_detach(void)
{
    client_epoch++;
    client = BLE_HS_CONN_HANDLE_NONE;
    ancs_phase = QUIET;
    resume = false;
    memset(&g, 0, sizeof g);
}

static void discover(void);
static void unsubscribe(void);
static int muted(uint16_t h, const struct ble_gatt_error *err, struct ble_gatt_attr *attr, void *tag)
{
    if (ancs_phase == MUTING && h == client && tag == ticket()) {
        if (err->status == BLE_HS_ENOTCONN) iphone_detach();
        else unsubscribe();
    }
    return 0;
}

// 先停通知源，再停数据源。即使手机拒绝写入，关闭后也不再解析或请求任何通知。
static void unsubscribe(void)
{
    characteristic_t *channels[] = { &g.ns, &g.ds, &g.changed };
    for (unsigned i = 0; i < 3; i++) {
        uint16_t cccd = channels[i]->cccd;
        if (!cccd) continue;
        channels[i]->cccd = 0;
        uint8_t zero[2] = {0};
        int rc = ble_gattc_write_flat(client, cccd, zero, sizeof zero, muted, ticket());
        if (!rc) { bt_alerts_timer(5000); return; }
        if (rc == BLE_HS_ENOTCONN) break;
    }
    bt_alerts_timer(0);
    ancs_phase = QUIET;
    if (resume && bt_alerts_wanted()) discover();
}

static void stop_sync(int rc)
{
    if (ancs_phase == MUTING) { resume = false; return; }
    client_epoch++;
    bt_alerts_timer(0);
    memset(&g.filter, 0, sizeof g.filter);
    bt_alerts_set(rc ? BT_ALERTS_ERROR : BT_ALERTS_OFF, rc);
    if (rc == BLE_HS_ENOTCONN || client == BLE_HS_CONN_HANDLE_NONE) {
        iphone_detach();
        return;
    }
    ancs_phase = MUTING;
    resume = false;
    unsubscribe();
}

void iphone_sync(uint16_t h, bool on)
{
    if (!on) { stop_sync(0); return; }
    if (ancs_phase == MUTING) { resume = true; return; }
    client = h;
    discover();
}

void iphone_timeout(void)
{
    if (ancs_phase != MUTING) { stop_sync(-11); return; }
    client_epoch++;
    ancs_phase = QUIET;
    if (resume && bt_alerts_wanted()) discover();
}

static void check_gatt(int rc) { if (rc) stop_sync(rc); }
static void pump(void);
static int sent(uint16_t h, const struct ble_gatt_error *err, struct ble_gatt_attr *attr, void *tag)
{
    if (!current(h, tag)) return 0;
    // UID 在查询期间从手机消失是正常情况；授权失败则停止，不反复请求。
    if (err->status && err->status != BLE_HS_ATT_ERR(0xa2)) { stop_sync(err->status); return 0; }
    ancs_result_t result = ancs_written(&g.filter, !err->status);
    if (result == BAD_PACKET) { stop_sync(-14); return 0; }
    if (result != IGNORE) bt_notice(result);
    pump();
    return 0;
}

static void pump(void)
{
    if (ancs_phase != READY || !bt_alerts_wanted() || g.filter.active) return;
    uint8_t request[6];
    if (!ancs_request(&g.filter, request)) { bt_alerts_timer(0); return; }
    bt_alerts_timer(5000);
    if (ancs_phase == READY) check_gatt(ble_gattc_write_flat(client, g.cp, request, sizeof request, sent, ticket()));
}

static void characteristics(bool gatt);
static void subscribe(characteristic_t *c);
static int subscribed(uint16_t h, const struct ble_gatt_error *err, struct ble_gatt_attr *attr, void *tag)
{
    if (!current(h, tag)) return 0;
    if (err->status) { stop_sync(err->status); return 0; }
    if (g.target == &g.changed) characteristics(false);
    else if (g.target == &g.ds) subscribe(&g.ns);
    else {
        ancs_phase = READY;
        bt_alerts_set(BT_ALERTS_READY, 0);
        pump();
    }
    return 0;
}

static int descriptor(uint16_t h, const struct ble_gatt_error *err, uint16_t value,
                      const struct ble_gatt_dsc *d, void *tag)
{
    if (!current(h, tag)) return 0;
    characteristic_t *c = g.target;
    if (!err->status) {
        if (value == c->value && d->handle > value && d->handle <= c->end &&
            !ble_uuid_cmp(&d->uuid.u, BLE_UUID16_DECLARE(0x2902))) c->cccd = d->handle;
    } else if (err->status != BLE_HS_EDONE || !c->cccd) {
        stop_sync(err->status != BLE_HS_EDONE ? err->status : -15);
    } else {
        uint8_t value_bytes[] = {c == &g.changed ? 2 : 1, 0};
        ancs_phase = SUBSCRIBING;
        bt_alerts_timer(35000);
        if (ancs_phase == SUBSCRIBING) check_gatt(ble_gattc_write_flat(h, c->cccd, value_bytes, 2, subscribed, tag));
    }
    return 0;
}

static void subscribe(characteristic_t *c)
{
    if (!c->value || c->value >= c->end) { stop_sync(-16); return; }
    g.target = c;
    check_gatt(ble_gattc_disc_all_dscs(client, c->value, c->end, descriptor, ticket()));
}

static int characteristic(uint16_t h, const struct ble_gatt_error *err, const struct ble_gatt_chr *c, void *tag)
{
    if (!current(h, tag)) return 0;
    if (err->status == BLE_HS_EDONE) {
        if (g.scanning_gatt) {
            if (g.changed.value) subscribe(&g.changed);
            else characteristics(false);
        } else if (!g.cp || !g.ds.value || !g.ns.value) stop_sync(-17);
        else subscribe(&g.ds); // 先开数据源，避免第一条通知在数据源就绪前到达。
        return 0;
    }
    if (err->status) { stop_sync(err->status); return 0; }
    // 只在本特征到下一条声明之间查找 CCCD，不能误订阅相邻特征。
    characteristic_t *items[] = {&g.changed, &g.ds, &g.ns};
    for (unsigned i = 0; i < 3; i++) {
        characteristic_t *prev = items[i];
        if (prev->value && c->def_handle > prev->value && c->def_handle <= prev->end)
            prev->end = c->def_handle - 1;
    }
    const ble_uuid_t *uuid = &c->uuid.u;
    if (g.scanning_gatt) {
        if (!ble_uuid_cmp(uuid, BLE_UUID16_DECLARE(0x2a05)) && (c->properties & BLE_GATT_CHR_PROP_INDICATE))
            g.changed = (characteristic_t){.value = c->val_handle, .end = g.gatt.end};
    } else if (!ble_uuid_cmp(uuid, &control.u) && (c->properties & BLE_GATT_CHR_PROP_WRITE)) g.cp = c->val_handle;
    else if (c->properties & BLE_GATT_CHR_PROP_NOTIFY) {
        characteristic_t slot = {.value = c->val_handle, .end = g.phone.end};
        if (!ble_uuid_cmp(uuid, &source.u)) g.ns = slot;
        if (!ble_uuid_cmp(uuid, &data.u)) g.ds = slot;
    }
    return 0;
}

static void characteristics(bool gatt)
{
    range_t r = gatt ? g.gatt : g.phone;
    if (!r.start) {
        if (!g.changed.cccd) { stop_sync(-18); return; }
        ancs_phase = WAIT_SERVICE;
        bt_alerts_timer(0);
        return;
    }
    g.scanning_gatt = gatt;
    ancs_phase = DISCOVERY;
    check_gatt(ble_gattc_disc_all_chrs(client, r.start, r.end, characteristic, ticket()));
}

static int service(uint16_t h, const struct ble_gatt_error *err, const struct ble_gatt_svc *s, void *tag)
{
    if (!current(h, tag)) return 0;
    if (err->status == BLE_HS_EDONE) characteristics(g.gatt.start != 0);
    else if (err->status) stop_sync(err->status);
    else {
        range_t r = {s->start_handle, s->end_handle};
        if (!ble_uuid_cmp(&s->uuid.u, BLE_UUID16_DECLARE(0x1801))) g.gatt = r;
        if (!ble_uuid_cmp(&s->uuid.u, &iphone_ancs.u)) g.phone = r;
    }
    return 0;
}

static void discover(void)
{
    client_epoch++;
    memset(&g, 0, sizeof g);
    ancs_phase = DISCOVERY;
    bt_alerts_set(BT_ALERTS_WAIT, 0);
    bt_alerts_timer(35000);
    if (ancs_phase == DISCOVERY) check_gatt(ble_gattc_disc_all_svcs(client, service, ticket()));
}

void iphone_receive(struct ble_gap_event *ev)
{
    if (ev->notify_rx.conn_handle != client || !bt_alerts_wanted() || ancs_phase == MUTING || ancs_phase == QUIET) return;
    uint16_t h = ev->notify_rx.attr_handle;
    if (!h) return;
    if (h == g.changed.value && ev->notify_rx.indication) {
        discover();
        return;
    }
    if (ancs_phase != READY && !(ancs_phase == SUBSCRIBING && g.target == &g.ns && g.ns.cccd)) return;
    if (h != g.ns.value && h != g.ds.value) return;
    uint8_t bytes[512];
    uint16_t n = 0;
    if (ble_hs_mbuf_to_flat(ev->notify_rx.om, bytes, sizeof bytes, &n)) { stop_sync(-19); return; }
    ancs_result_t result = h == g.ns.value ? ancs_source(&g.filter, bytes, n) : ancs_fragment(&g.filter, bytes, n);
    if (result == BAD_PACKET) { stop_sync(-20); return; }
    if (result != IGNORE) bt_notice(result);
    pump();
}
#endif
