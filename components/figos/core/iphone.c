// figOS-CN：NimBLE 主机独占连接与订阅，界面只提交操作、核对数字和接收通知类型。
#include "iphone.h"
#ifdef FIG_IPHONE
#include <stdatomic.h>
#include <stdio.h>
#include <string.h>
#include "ancs_filter.h"
#ifndef IPHONE_TEST
#include "esp_timer.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "nimble/nimble_port.h"
#include "host/ble_hs.h"
#include "host/ble_hs_id.h"
#include "host/ble_gap.h"
#include "host/ble_sm.h"
#include "host/ble_store.h"
#include "services/gap/ble_svc_gap.h"
#include "services/gatt/ble_svc_gatt.h"
#include "figos.h"
#include "nimble/hci_common.h"
#include "pm.h"

#if !CONFIG_ESP_COREDUMP_ENABLE_TO_NONE || !CONFIG_ESP_SYSTEM_PANIC_SILENT_REBOOT
#error "iPhone notifications require silent reboot and no crash dumps"
#endif
#if CONFIG_BT_NIMBLE_ENABLE_CONN_REATTEMPT
#error "Only the iPhone service may restart advertising"
#endif
#if CONFIG_BT_NIMBLE_NVS_PERSIST || CONFIG_BT_NIMBLE_MAX_BONDS != 1 || CONFIG_BT_NIMBLE_MAX_CONNECTIONS != 1 || CONFIG_BT_NIMBLE_HANDLE_REPEAT_PAIRING_DELETION || !CONFIG_BT_NIMBLE_SMP_ID_RESET
#error "Use one explicit bond, no automatic key replacement or secondary NVS copy"
#endif
#if !CONFIG_BT_NIMBLE_SM_SC_ONLY || CONFIG_BT_NIMBLE_SM_LEGACY || CONFIG_BT_NIMBLE_SM_SC_DEBUG_KEYS || CONFIG_BT_NIMBLE_SM_LVL != 4 || !CONFIG_BT_NIMBLE_LOG_LEVEL_NONE
#error "Use authenticated Secure Connections without protocol logging"
#endif
void ble_store_config_init(void);
#endif
#include "iphone_bond.h"

static const ble_uuid128_t ancs = BLE_UUID128_INIT(
    0xd0,0x00,0x2d,0x12,0x1e,0x4b,0x0f,0xa4,0x99,0x4e,0xce,0xb5,0x31,0xf4,0x05,0x79);
static const ble_uuid128_t source = BLE_UUID128_INIT(
    0xbd,0x1d,0xa2,0x99,0xe6,0x25,0x58,0x8c,0xd9,0x42,0x01,0x63,0x0d,0x12,0xbf,0x9f);
static const ble_uuid128_t control = BLE_UUID128_INIT(
    0xd9,0xd9,0xaa,0xfd,0xbd,0x9b,0x21,0x98,0xa8,0x49,0xe1,0x45,0xf3,0xd8,0xd1,0x69);
static const ble_uuid128_t data = BLE_UUID128_INIT(
    0xfb,0x7b,0x7c,0xce,0x6a,0xb3,0x44,0xbe,0xb5,0x4b,0xd6,0x24,0xe9,0xc6,0xea,0x22);

enum { OFF, STARTING, ADVERTISING, SECURING, CONFIRM, DISCOVERY, WAIT_SERVICE, SUBSCRIBING, READY, CLOSING, STOPPED };
static const char *const states[] = {"off","starting","advertising","securing","confirm","discovery","waiting","subscribing","ready","closing","stopped"};
static atomic_int state, error_code;
static atomic_bool stopping, online, bound, storage_error, restart, screen_on = true;
static atomic_uint links, drops, delivered, lost, interval, generation, prompt, answer, digits;
enum { NONE, DISABLE, FORGET };
static atomic_int request;
static struct ble_npl_event work;
static struct ble_npl_callout timer;
static int64_t deadline;
static bool confirmed, profile_checked;
static atomic_bool saved_on;
static ble_addr_t owner;
static uint16_t conn = BLE_HS_CONN_HANDLE_NONE;

// 两个任务之间只传递枚举和会话编号，不向界面传递蓝牙原始数据。
typedef struct { unsigned session; ancs_result_t kind; } notice_t;
static notice_t inbox[16];
static atomic_uint head, tail;
static void publish(ancs_result_t kind)
{
    unsigned pos = tail;
    if (pos - head >= 16) { lost++; return; }
    inbox[pos % 16] = (notice_t){generation, kind};
    tail = pos + 1;
    pm_kick();
}

static void post(void)
{
    if (online) ble_npl_eventq_put(nimble_port_get_dflt_eventq(), &work);
}

static void screen(bool on)
{
    if (screen_on == on) return;
    screen_on = on;
    if (online && !on && state == READY) post();
}

static unsigned shown;
static void respond(bool yes)
{
    if (shown && shown == prompt) {
        answer = shown * 2 + (unsigned)yes;
        post();
    }
}
static void approve(void *arg) { respond(true); }
static void decline(void *arg) { respond(false); }

void iphone_frame(bool on, bool in_settings)
{
    screen(on);
    if ((!on || !in_settings) && !bound && !stopping && state != OFF && state != STOPPED)
        iphone_enable(false);
    unsigned p = prompt;
    if (shown && (shown != p || stopping)) {
        if (fig_alert_ctx() == &shown) fig_alert_close();
        shown = 0;
    }
    if (in_settings && on && p && !shown && !stopping && !fig_dialog_any()) {
        char title[32];
        snprintf(title, sizeof title, "iPhone  %06u", (unsigned)digits);
        if (p != prompt) return;
        shown = p;
        fig_alert_open(&(fig_alert_t){.title = title, .ctx = &shown,
            .text = fig_tr("Do the numbers match on your iPhone?"),
            .on_confirm = approve, .on_dismiss = decline, .on_swiped = decline});
    }
    while (head != tail) {
        notice_t item = inbox[head % 16];
        head++;
        if (stopping || item.session != generation) continue;
        const char *label = item.kind == CALL ? fig_tr("Incoming call") :
                            item.kind == WECHAT ? fig_tr("New WeChat message") : fig_tr("New message");
        fig_notify(NULL, "iPhone", label, NULL, NULL);
        delivered++;
    }
}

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
static void *ticket(void) { return (void *)(uintptr_t)generation; }
static bool current(uint16_t h, void *tag)
{
    return !stopping && h == conn && tag == ticket() && state != CLOSING;
}

static void invalidate(void)
{
    generation++;
    memset(&g, 0, sizeof g);
    prompt = digits = 0;
    deadline = 0;
    ble_npl_callout_stop(&timer);
    pm_kick();
}

// 停播、断开后再移除控制器身份。新配对失败时也要清理未提交的临时记录。
static void stopped(void)
{
    stopping = true;
    int op = request;
    if (op == FORGET) {
        if (bond_erase()) {
            bound = saved_on = storage_error = false;
            error_code = 0;
        } else storage_error = true;
    } else if (op == DISABLE && bound && saved_on) {
        if (bond_set_enabled(false)) saved_on = false;
        else storage_error = true;
    }
    if (!bound) {
        ble_addr_t peer;
        int n = 0;
        if (ble_store_util_bonded_peers(&peer, &n, 1) ||
            (n && ble_gap_unpair(&peer)) || ble_gap_wl_set(NULL, 0)) restart = true;
        memset(&owner, 0, sizeof owner);
    }
    state = STOPPED;
    if (op != NONE) request = NONE;
    pm_kick();
}

static void close_link(int reason, bool stop)
{
    // NimBLE 先用 ENOTCONN 结束 GATT 操作，随后才发 GAP 断线事件，由后者统一重连。
    if (bound && reason == BLE_HS_ENOTCONN && conn != BLE_HS_CONN_HANDLE_NONE && state != SECURING) return;
    if (reason) error_code = reason;
    if (stop) stopping = true;
    if (state == CLOSING) return;
    invalidate();
    if (conn == BLE_HS_CONN_HANDLE_NONE) {
        if (ble_gap_adv_active()) {
            int rc = ble_gap_adv_stop();
            if (rc && rc != BLE_HS_EALREADY) { error_code = rc; restart = true; return; }
        }
        stopped();
        return;
    }
    state = CLOSING;
    int rc = ble_gap_terminate(conn, BLE_ERR_REM_USER_CONN_TERM);
    if (rc && rc != BLE_HS_EALREADY && rc != BLE_HS_ENOTCONN) { error_code = rc; restart = true; }
}

static void arm(unsigned ms)
{
    if (!ms) { deadline = 0; ble_npl_callout_stop(&timer); return; }
    deadline = esp_timer_get_time() + (int64_t)ms * 1000;
    if (ble_npl_callout_reset(&timer, ble_npl_time_ms_to_ticks32(ms))) close_link(-10, true);
}

static void timed_out(struct ble_npl_event *ev)
{
    if (!deadline) return;
    int64_t left = deadline - esp_timer_get_time();
    if (left > 0) { arm((unsigned)((left + 999) / 1000)); return; }
    close_link(-11, !bound || state == SUBSCRIBING);
}

// iPhone 实测同一连接第二次由快切慢会遇到链路层超时。每次连接只在首次锁屏就绪时考虑一次。
static void profile(void)
{
    if (state != READY || stopping || screen_on || profile_checked) return;
    profile_checked = true;
    struct ble_gap_conn_desc d;
    int rc = ble_gap_conn_find(conn, &d);
    if (rc) return;
    interval = d.conn_itvl;
    struct ble_gap_upd_params p = {
        .itvl_min = BLE_GAP_CONN_ITVL_MS(60), .itvl_max = BLE_GAP_CONN_ITVL_MS(75),
        .latency = 0, .supervision_timeout = BLE_GAP_SUPERVISION_TIMEOUT_MS(4000)
    };
    if (!d.conn_latency && d.conn_itvl < p.itvl_min) ble_gap_update_params(conn, &p);
}

static void advertise(void);
static void dispatch(struct ble_npl_event *ev)
{
    if (stopping) {
        if (request != NONE && state != CLOSING) close_link(0, true);
        return;
    }
    if (state == STARTING) {
        if (bound && !saved_on) {
            if (!bond_set_enabled(true)) { storage_error = true; close_link(-28, true); return; }
            saved_on = true;
        }
        advertise();
        return;
    }
    unsigned response = atomic_exchange(&answer, 0);
    if (response && prompt && (response >> 1) == prompt && state == CONFIRM) {
        prompt = digits = 0;
        confirmed = (response & 1) != 0;
        state = SECURING;
        struct ble_sm_io io = { .action = BLE_SM_IOACT_NUMCMP, .numcmp_accept = confirmed };
        int rc = ble_sm_inject_io(conn, &io);
        if (rc || !confirmed) close_link(rc ? rc : -13, true);
    }
    profile();
}

static void check(int rc) { if (rc) close_link(rc, true); }
static void pump(void);
static int sent(uint16_t h, const struct ble_gatt_error *err, struct ble_gatt_attr *attr, void *tag)
{
    if (!current(h, tag)) return 0;
    // UID 在查询期间从手机消失是正常情况；授权失败则停止，不反复请求。
    if (err->status && err->status != BLE_HS_ATT_ERR(0xa2)) { close_link(err->status, true); return 0; }
    ancs_result_t result = ancs_written(&g.filter, !err->status);
    if (result == BAD_PACKET) { close_link(-14, true); return 0; }
    if (result != IGNORE) publish(result);
    pump();
    return 0;
}

static void pump(void)
{
    if (state != READY || stopping || g.filter.active) return;
    uint8_t request[6];
    if (!ancs_request(&g.filter, request)) { arm(0); return; }
    arm(5000);
    if (state == READY) check(ble_gattc_write_flat(conn, g.cp, request, sizeof request, sent, ticket()));
}

static void characteristics(bool gatt);
static void subscribe(characteristic_t *c);
static int subscribed(uint16_t h, const struct ble_gatt_error *err, struct ble_gatt_attr *attr, void *tag)
{
    if (!current(h, tag)) return 0;
    if (err->status) { close_link(err->status, true); return 0; }
    if (g.target == &g.changed) characteristics(false);
    else if (g.target == &g.ds) subscribe(&g.ns);
    else {
        state = READY;
        error_code = 0;
        profile();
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
        close_link(err->status != BLE_HS_EDONE ? err->status : -15, true);
    } else {
        uint8_t value_bytes[] = {c == &g.changed ? 2 : 1, 0};
        state = SUBSCRIBING;
        arm(35000);
        if (state == SUBSCRIBING) check(ble_gattc_write_flat(h, c->cccd, value_bytes, 2, subscribed, tag));
    }
    return 0;
}

static void subscribe(characteristic_t *c)
{
    if (!c->value || c->value >= c->end) { close_link(-16, true); return; }
    g.target = c;
    check(ble_gattc_disc_all_dscs(conn, c->value, c->end, descriptor, ticket()));
}

static int characteristic(uint16_t h, const struct ble_gatt_error *err, const struct ble_gatt_chr *c, void *tag)
{
    if (!current(h, tag)) return 0;
    if (err->status == BLE_HS_EDONE) {
        if (g.scanning_gatt) {
            if (g.changed.value) subscribe(&g.changed);
            else characteristics(false);
        } else if (!g.cp || !g.ds.value || !g.ns.value) close_link(-17, true);
        else subscribe(&g.ds); // 先开数据源，避免第一条通知在数据源就绪前到达。
        return 0;
    }
    if (err->status) { close_link(err->status, true); return 0; }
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
        if (!g.changed.cccd) { close_link(-18, true); return; }
        state = WAIT_SERVICE;
        arm(0);
        return;
    }
    g.scanning_gatt = gatt;
    state = DISCOVERY;
    check(ble_gattc_disc_all_chrs(conn, r.start, r.end, characteristic, ticket()));
}

static int service(uint16_t h, const struct ble_gatt_error *err, const struct ble_gatt_svc *s, void *tag)
{
    if (!current(h, tag)) return 0;
    if (err->status == BLE_HS_EDONE) characteristics(g.gatt.start != 0);
    else if (err->status) close_link(err->status, true);
    else {
        range_t r = {s->start_handle, s->end_handle};
        if (!ble_uuid_cmp(&s->uuid.u, BLE_UUID16_DECLARE(0x1801))) g.gatt = r;
        if (!ble_uuid_cmp(&s->uuid.u, &ancs.u)) g.phone = r;
    }
    return 0;
}

static void discover(void)
{
    invalidate();
    state = DISCOVERY;
    arm(35000);
    if (state == DISCOVERY) check(ble_gattc_disc_all_svcs(conn, service, ticket()));
}

static void receive(struct ble_gap_event *ev)
{
    if (ev->notify_rx.conn_handle != conn || stopping || state == CLOSING) return;
    uint16_t h = ev->notify_rx.attr_handle;
    if (!h) return;
    if (h == g.changed.value && ev->notify_rx.indication) {
        if (g.filter.active) close_link(0, false);
        else discover();
        return;
    }
    if (state != READY && !(state == SUBSCRIBING && g.target == &g.ns && g.ns.cccd)) return;
    if (h != g.ns.value && h != g.ds.value) return;
    uint8_t bytes[512];
    uint16_t n = 0;
    if (ble_hs_mbuf_to_flat(ev->notify_rx.om, bytes, sizeof bytes, &n)) { close_link(-19, true); return; }
    ancs_result_t result = h == g.ns.value ? ancs_source(&g.filter, bytes, n) : ancs_fragment(&g.filter, bytes, n);
    if (result == BAD_PACKET) { close_link(-20, true); return; }
    if (result == FULL) lost++;
    else if (result != IGNORE) publish(result);
    pump();
}

static int gap(struct ble_gap_event *ev, void *arg);
static void advertise(void)
{
    if (stopping) { stopped(); return; }
    struct ble_gap_adv_params p = { .conn_mode = BLE_GAP_CONN_MODE_UND,
        .disc_mode = bound ? BLE_GAP_DISC_MODE_NON : BLE_GAP_DISC_MODE_GEN,
        .filter_policy = bound ? BLE_HCI_ADV_FILT_CONN : BLE_HCI_ADV_FILT_NONE };
    const char *name = "figOS-CN";
    struct ble_hs_adv_fields fields = { .flags = BLE_HS_ADV_F_BREDR_UNSUP,
        .sol_uuids128 = &ancs, .sol_num_uuids128 = 1 };
    int rc = 0;
    if (bound) rc = ble_gap_wl_set(&owner, 1);
    else {
        fields.flags |= BLE_HS_ADV_F_DISC_GEN;
        fields.name = (const uint8_t *)name;
        fields.name_len = strlen(name);
        fields.name_is_complete = 1;
    }
    if (!rc) rc = ble_gap_adv_set_fields(&fields);
    if (rc) { close_link(rc, true); return; }
    state = ADVERTISING;
    check(ble_gap_adv_start(BLE_OWN_ADDR_RPA_PUBLIC_DEFAULT, NULL, bound ? BLE_HS_FOREVER : 120000, &p, gap, NULL));
}

static void secured(int status)
{
    struct ble_gap_conn_desc d;
    if (status || ble_gap_conn_find(conn, &d) || !d.sec_state.encrypted || !d.sec_state.authenticated ||
        !d.sec_state.bonded || d.sec_state.key_size != 16) {
        close_link(status ? status : -21, !bound);
        return;
    }
    if (bound) {
        if (ble_addr_cmp(&owner, &d.peer_id_addr)) { close_link(-22, false); return; }
    } else {
        int count = 0;
        if (!confirmed || ble_store_util_bonded_peers(&owner, &count, 1) || count != 1 ||
            ble_addr_cmp(&owner, &d.peer_id_addr)) { close_link(-23, true); return; }
        if (!bond_save(&owner)) { storage_error = true; close_link(-28, true); return; }
        bound = saved_on = true;
    }
    interval = d.conn_itvl;
    if (state == SECURING) discover();
}

static int gap(struct ble_gap_event *ev, void *arg)
{
    switch (ev->type) {
    case BLE_GAP_EVENT_CONNECT: {
        if (ev->connect.status) {
            // 早期断线时 NimBLE 在回调返回后才释放唯一的连接槽。
            if (bound && !stopping) { state = STARTING; post(); }
            else if (!stopping) close_link(ev->connect.status, true);
            break;
        }
        conn = ev->connect.conn_handle;
        links++;
        profile_checked = confirmed = false;
        state = SECURING;
        if (stopping) { close_link(0, true); break; }
        struct ble_gap_conn_desc d;
        if (ble_gap_conn_find(conn, &d) || (bound && ble_addr_cmp(&owner, &d.peer_id_addr))) {
            close_link(-22, !bound);
            break;
        }
        interval = d.conn_itvl;
        arm(30000);
        if (state != SECURING) break;
        int rc = ble_gap_security_initiate(conn);
        if (rc && rc != BLE_HS_EALREADY) close_link(rc, !bound);
        break;
    }
    case BLE_GAP_EVENT_REPEAT_PAIRING:
        return BLE_GAP_REPEAT_PAIRING_IGNORE; // 不替换原绑定。
    case BLE_GAP_EVENT_PASSKEY_ACTION:
        if (ev->passkey.conn_handle != conn) break;
        if (bound || stopping || state != SECURING || confirmed || ev->passkey.params.action != BLE_SM_IOACT_NUMCMP) {
            close_link(-24, !bound);
            break;
        }
        state = CONFIRM;
        digits = ev->passkey.params.numcmp;
        prompt = ++generation;
        arm(25000);
        pm_kick();
        break;
    case BLE_GAP_EVENT_ENC_CHANGE:
        if (ev->enc_change.conn_handle == conn && !stopping && state != CLOSING) secured(ev->enc_change.status);
        break;
    case BLE_GAP_EVENT_NOTIFY_RX:
        receive(ev);
        break;
    case BLE_GAP_EVENT_TERM_FAILURE:
        if (ev->term_failure.conn_handle == conn && state == CLOSING) restart = true;
        break;
    case BLE_GAP_EVENT_CONN_UPDATE:
        if (ev->conn_update.conn_handle == conn) {
            struct ble_gap_conn_desc d;
            if (!ble_gap_conn_find(conn, &d)) interval = d.conn_itvl;
        }
        break;
    case BLE_GAP_EVENT_DISCONNECT:
        if (ev->disconnect.conn.conn_handle != conn) break;
        invalidate();
        conn = BLE_HS_CONN_HANDLE_NONE;
        interval = 0;
        drops++;
        if (bound && !stopping) advertise();
        else stopped();
        break;
    case BLE_GAP_EVENT_ADV_COMPLETE:
        if (state == ADVERTISING) {
            // 未配对时两分钟到期是正常停播，已绑定的重连广播没有时限。
            int reason = ev->adv_complete.reason;
            close_link(!bound && reason == BLE_HS_ETIMEOUT ? 0 : reason, true);
        }
        break;
    }
    return 0;
}

static void synced(void)
{
    if (restart) return;
    online = true;
    int count = 0;
    int rc = ble_store_util_bonded_peers(&owner, &count, 1);
    if (rc || count != (int)bound) { storage_error = true; close_link(-29, true); return; }
    rc = ble_svc_gap_device_name_set("figOS-CN");
    if (rc) close_link(rc, true);
    else dispatch(NULL);
}

static void reset(int reason)
{
    online = false;
    stopping = restart = true;
    error_code = reason ? reason : -25;
    invalidate();
    conn = BLE_HS_CONN_HANDLE_NONE;
    state = STOPPED;
    request = NONE;
}

#ifndef IPHONE_TEST
static int start(void)
{
    int rc = nimble_port_init();
    if (rc) return rc;
    ble_npl_event_init(&work, dispatch, NULL);
    rc = ble_npl_callout_init(&timer, nimble_port_get_dflt_eventq(), timed_out, NULL);
    if (rc) return rc;
    ble_hs_cfg.sync_cb = synced;
    ble_hs_cfg.reset_cb = reset;
    ble_hs_cfg.sm_io_cap = BLE_HS_IO_DISPLAY_YESNO;
    ble_hs_cfg.sm_bonding = ble_hs_cfg.sm_mitm = ble_hs_cfg.sm_sc = 1;
    ble_hs_cfg.sm_our_key_dist = ble_hs_cfg.sm_their_key_dist = BLE_SM_PAIR_KEY_DIST_ENC | BLE_SM_PAIR_KEY_DIST_ID;
    ble_svc_gap_init();
    ble_svc_gatt_init();
    ble_store_config_init();
    if (bound && bond_load(true) != (saved_on ? BOND_ENABLED : BOND_DISABLED)) return -29;
    return 0;
}

static void host(void *arg)
{
    int rc = start();
    if (!rc) {
        nimble_port_run();
        reset(-26);
    } else {
        error_code = rc;
        stopping = restart = true;
        state = STOPPED;
        request = NONE;
        pm_kick();
    }
    vTaskDelete(NULL);
}

static bool launch(void)
{
    return xTaskCreatePinnedToCore(host, "nimble_host", NIMBLE_HS_STACK_SIZE, NULL,
                                   configMAX_PRIORITIES - 4, NULL, NIMBLE_CORE) == pdPASS;
}
#endif

phone_status_t iphone_status(void)
{
    int s = state;
    bool paired = bound;
    phone_phase_t phase;
    if (restart) phase = PHONE_RESTART;
    else if (request != NONE || s == CLOSING) phase = PHONE_STOPPING;
    else if (storage_error) phase = PHONE_STORAGE;
    else if (s == OFF || s == STOPPED) phase = error_code ? PHONE_FAILED : PHONE_OFF;
    else if (s == STARTING) phase = PHONE_STARTING;
    else if (!paired) phase = PHONE_PAIR;
    else if (s == ADVERTISING) phase = PHONE_RECONNECT;
    else if (s == WAIT_SERVICE || s == SUBSCRIBING) phase = PHONE_SHARE;
    else if (s == READY) phase = PHONE_READY;
    else phase = PHONE_CONNECTING;
    bool enabled = saved_on || (!stopping && s != OFF && s != STOPPED);
    return (phone_status_t){ phase, paired, enabled };
}

void iphone_enable(bool enable)
{
    if (request != NONE || restart || storage_error) return;
    error_code = 0;
    if (!enable) {
        if (state == OFF || (state == STOPPED && !saved_on)) return;
        if (state == STOPPED && !online) {
            // 任务未能创建时，没有主机事件队列，也没有可供重存的内存密钥。
            if (bond_set_enabled(false)) saved_on = false;
            else storage_error = true;
            return;
        }
        request = DISABLE;
        stopping = true;
        post();
    } else if (state == OFF || state == STOPPED) {
        state = STARTING;
        stopping = false;
        if (online) post();
        else if (!launch()) { error_code = -27; stopping = true; state = STOPPED; }
    }
}

void iphone_forget(void)
{
    if (request != NONE || (!bound && !storage_error)) return;
    if (!online) {
        if (state != OFF && state != STOPPED) return;
        storage_error = !bond_erase();
        if (!storage_error) { bound = saved_on = false; error_code = 0; }
        return;
    }
    request = FORGET;
    stopping = true;
    post();
}

static void status_command(const char *action, const char *rest)
{
    if (rest || (action && strcmp(action, "status"))) { printf("@ERR ancs status\n"); return; }
    printf("@OK ancs state=%s paired=%u phase=%d links=%u drops=%u cards=%u lost=%u ci=%u error=%d ok\n",
           states[state], (unsigned)bound, (int)iphone_status().phase, (unsigned)links, (unsigned)drops,
           (unsigned)delivered, (unsigned)lost, (unsigned)interval, (int)error_code);
}

void iphone_init(void)
{
    fig_console_add("ancs", status_command);
    bond_state_t b = bond_load(false);
    storage_error = b == BOND_ERROR;
    bound = b == BOND_ENABLED || b == BOND_DISABLED;
    saved_on = b == BOND_ENABLED;
    if (saved_on) iphone_enable(true);
}
#endif
