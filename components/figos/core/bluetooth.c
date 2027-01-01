// figOS-CN：系统蓝牙管理单个安全连接。广播、搜索和连接互斥，通知同步可单独开关。
#include "bluetooth.h"
#ifdef FIG_BLUETOOTH
#include <stdatomic.h>
#include <stdio.h>
#include <string.h>
#include "fig_text_edit.h"
#ifndef BT_TEST
#include "esp_timer.h"
#include "esp_attr.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "nimble/nimble_port.h"
#include "nimble/hci_common.h"
#include "host/ble_hs.h"
#include "host/ble_hs_id.h"
#include "host/ble_hs_adv.h"
#include "host/ble_gap.h"
#include "host/ble_sm.h"
#include "host/ble_store.h"
#include "services/gap/ble_svc_gap.h"
#include "services/gatt/ble_svc_gatt.h"
#include "figos.h"
#include "pm.h"

#if !CONFIG_ESP_COREDUMP_ENABLE_TO_NONE || !CONFIG_ESP_SYSTEM_PANIC_SILENT_REBOOT
#error "Bluetooth requires silent reboot and no crash dumps"
#endif
#if CONFIG_BT_NIMBLE_ENABLE_CONN_REATTEMPT
#error "Only the Bluetooth service may restart advertising"
#endif
#if CONFIG_BT_NIMBLE_NVS_PERSIST || CONFIG_BT_NIMBLE_MAX_BONDS != 1 || CONFIG_BT_NIMBLE_MAX_CONNECTIONS != 1 || CONFIG_BT_NIMBLE_HANDLE_REPEAT_PAIRING_DELETION || !CONFIG_BT_NIMBLE_SMP_ID_RESET
#error "Use one explicit bond, no automatic key replacement or secondary NVS copy"
#endif
#if !CONFIG_BT_NIMBLE_SM_SC_ONLY || CONFIG_BT_NIMBLE_SM_LEGACY || CONFIG_BT_NIMBLE_SM_SC_DEBUG_KEYS || CONFIG_BT_NIMBLE_SM_LVL != 4 || !CONFIG_BT_NIMBLE_LOG_LEVEL_NONE
#error "Use authenticated Secure Connections without protocol logging"
#endif
void ble_store_config_init(void);
#endif
#include "bt_bond.h"
#include "iphone.h"

enum operation { NONE, POWER_ON, POWER_OFF, PAIR, SCAN, CONNECT, DISCONNECT, FORGET, SYNC_ON, SYNC_OFF };
typedef struct { ble_addr_t addr; bt_device_t device; } candidate_t;
typedef struct { unsigned session; ancs_result_t kind; } notice_t;

// 启动前由界面处理本地开关，启动后仅 NimBLE 主机修改 live、连接与配对记录。
static bt_status_t live, view;
static portMUX_TYPE mux = portMUX_INITIALIZER_UNLOCKED;
static bool launched;
static atomic_bool online, screen_on = true, pairing_page;
static atomic_int request, error_code;
static atomic_uint selected, prompt, digits, answer, session, interval, links, drops, delivered, lost;
static struct ble_npl_event work;
static struct ble_npl_callout timer;
static int64_t deadline;
static uint16_t conn = BLE_HS_CONN_HANDLE_NONE;
static ble_addr_t owner;
static bt_phase_t after_stop;
static bool confirmed, outgoing, dialing, forgetting, reconnect, profile_checked;
static unsigned procedure, next_id;
static EXT_RAM_BSS_ATTR candidate_t nearby[BT_NEARBY_MAX];
static EXT_RAM_BSS_ATTR notice_t notices[16];
static atomic_uint head, tail;
static unsigned shown;

static int gap(struct ble_gap_event *ev, void *arg);
static void dispatch(struct ble_npl_event *ev);
static void stop(bt_phase_t next, int reason);
static void profile(void);

static void publish_phase(bt_phase_t next)
{
    live.phase = next;
    live.connected = next == BT_CONNECTED;
    live.revision++;
    portENTER_CRITICAL(&mux);
    view = live;
    portEXIT_CRITICAL(&mux);
    pm_kick();
}

static bool cancelling(void)
{
    int op = request;
    return op == POWER_OFF || op == DISCONNECT || op == FORGET;
}

bt_status_t bt_status(void)
{
    portENTER_CRITICAL(&mux);
    bt_status_t s = view;
    portEXIT_CRITICAL(&mux);
    if (cancelling()) s.phase = BT_STOPPING;
    return s;
}

bool bt_nearby(unsigned i, bt_device_t *out)
{
    // 搜索结束才发布列表。清空或开始下一轮前先撤回结果，避免点击时换行。
    portENTER_CRITICAL(&mux);
    bool found = view.phase == BT_RESULTS && i < view.count;
    if (found) *out = nearby[i].device;
    portEXIT_CRITICAL(&mux);
    return found;
}

static void post(void)
{
    if (online) ble_npl_eventq_put(nimble_port_get_dflt_eventq(), &work);
}

static void respond(bool yes)
{
    if (shown && shown == prompt) {
        answer = shown * 2 + (unsigned)yes;
        post();
    }
}
static void approve(void *arg) { respond(true); }
static void decline(void *arg) { respond(false); }

void bt_frame(bool awake, bool in_settings)
{
    bool lock = screen_on && !awake;
    screen_on = awake;
    pairing_page = awake && in_settings;
    bt_status_t s = bt_status();
    if (!pairing_page && !s.paired && (s.phase == BT_PAIRING || s.phase == BT_SCANNING ||
        s.phase == BT_RESULTS || s.phase == BT_LINKING || s.phase == BT_STARTING)) bt_disconnect();
    if (lock && s.connected && !s.accessory) post();

    unsigned p = prompt;
    if (shown && (shown != p || !pairing_page || cancelling())) {
        if (fig_alert_ctx() == &shown) fig_alert_close();
        shown = 0;
    }
    if (pairing_page && p && !shown && !cancelling() && !fig_dialog_any()) {
        char number[16];
        snprintf(number, sizeof number, "%06u", (unsigned)digits);
        if (p != prompt) return;
        shown = p;
        fig_alert_open(&(fig_alert_t){ .title = number, .ctx = &shown,
            .text = fig_tr("Do the numbers match on the other device?"),
            .on_confirm = approve, .on_dismiss = decline, .on_swiped = decline });
    }
    while (head != tail) {
        notice_t item = notices[head % 16];
        head++;
        if (!s.connected || !s.notify || item.session != session || cancelling() || request == SYNC_OFF) continue;
        const char *label = item.kind == CALL ? fig_tr("Incoming call") :
                            item.kind == WECHAT ? fig_tr("New WeChat message") : fig_tr("New message");
        fig_notify(NULL, "iPhone", label, NULL, NULL);
        delivered++;
    }
}

bool bt_alerts_wanted(void)
{
    return live.connected && live.notify && !live.accessory && !cancelling() && request != SYNC_OFF;
}

void bt_notice(ancs_result_t kind)
{
    unsigned pos = tail;
    if (kind == FULL || pos - head >= 16) { lost++; return; }
    notices[pos % 16] = (notice_t){session, kind};
    tail = pos + 1;
    pm_kick();
}

void bt_alerts_set(bt_alerts_t sync, int err)
{
    if (!live.connected) return;
    live.sync = sync;
    error_code = err;
    if (sync == BT_ALERTS_OFF || sync == BT_ALERTS_ERROR) session++;
    publish_phase(BT_CONNECTED);
    if (sync == BT_ALERTS_READY) profile();
}

// 同一次连接只在首次满足锁屏条件时申请慢档，避免第二次协商引发 iPhone 链路层超时。
static void profile(void)
{
    if (!live.connected || live.accessory || screen_on || profile_checked || cancelling() ||
        (live.notify && live.sync != BT_ALERTS_READY)) return;
    profile_checked = true;
    struct ble_gap_conn_desc d;
    if (ble_gap_conn_find(conn, &d)) return;
    interval = d.conn_itvl;
    struct ble_gap_upd_params p = {
        .itvl_min = BLE_GAP_CONN_ITVL_MS(60), .itvl_max = BLE_GAP_CONN_ITVL_MS(75),
        .latency = 0, .supervision_timeout = BLE_GAP_SUPERVISION_TIMEOUT_MS(4000)
    };
    if (!d.conn_latency && d.conn_itvl < p.itvl_min) ble_gap_update_params(conn, &p);
}

static void arm(unsigned ms)
{
    if (!ms) { deadline = 0; ble_npl_callout_stop(&timer); return; }
    deadline = esp_timer_get_time() + (int64_t)ms * 1000;
    if (ble_npl_callout_reset(&timer, ble_npl_time_ms_to_ticks32(ms))) stop(BT_FAILED, -10);
}

void bt_alerts_timer(unsigned ms) { arm(ms); }

static void timed_out(struct ble_npl_event *ev)
{
    if (!deadline) return;
    int64_t left = deadline - esp_timer_get_time();
    if (left > 0) { arm((unsigned)((left + 999) / 1000)); return; }
    deadline = 0;
    if (live.connected) iphone_timeout();
    else if (live.phase == BT_STOPPING) publish_phase(BT_RESTART);
    else stop(BT_FAILED, -11);
}

static void invalidate(void)
{
    prompt = digits = answer = 0;
    session++;
    arm(0);
    live.sync = BT_ALERTS_OFF;
    iphone_detach();
    interval = 0;
}

static void clear_peer(void)
{
    live.paired = live.accessory = live.notify = false;
    memset(live.name, 0, sizeof live.name);
    memset(&owner, 0, sizeof owner);
}

static void finish_stop(void)
{
    arm(0);
    if (forgetting) {
        forgetting = false;
        if (bond_erase(live.enabled)) clear_peer();
        else after_stop = BT_STORAGE;
    }
    if (!live.paired) {
        // 临时配对中止或从 NVS 删除成功后，还须清空控制器里的对端记录。
        ble_addr_t peer;
        int n = 0;
        if (ble_store_util_bonded_peers(&peer, &n, 1) || (n && ble_gap_unpair(&peer)) ||
            ble_gap_wl_set(NULL, 0)) after_stop = BT_RESTART;
        clear_peer();
    }
    outgoing = false;
    publish_phase(after_stop);
}

static void stop(bt_phase_t next, int reason)
{
    error_code = reason;
    reconnect = false;
    after_stop = next;
    if (live.phase == BT_STOPPING) return;
    invalidate();
    live.count = 0;
    publish_phase(BT_STOPPING);
    memset(nearby, 0, sizeof nearby);
    int rc = 0;
    if (ble_gap_disc_active()) rc = ble_gap_disc_cancel();
    else if (ble_gap_adv_active()) rc = ble_gap_adv_stop();
    else if (dialing) rc = ble_gap_conn_cancel();
    else if (conn != BLE_HS_CONN_HANDLE_NONE) rc = ble_gap_terminate(conn, BLE_ERR_REM_USER_CONN_TERM);
    if (rc && rc != BLE_HS_EALREADY && rc != BLE_HS_ENOTCONN) {
        error_code = rc;
        publish_phase(BT_RESTART);
        return;
    }
    // 取消主动建链是异步的，成功或失败的 CONNECT 都必须先收完。
    if (dialing || conn != BLE_HS_CONN_HANDLE_NONE) arm(5000);
    else finish_stop();
}

static void advertise(void)
{
    struct ble_gap_adv_params p = { .conn_mode = BLE_GAP_CONN_MODE_UND,
        .disc_mode = live.paired ? BLE_GAP_DISC_MODE_NON : BLE_GAP_DISC_MODE_GEN,
        .filter_policy = live.paired ? BLE_HCI_ADV_FILT_CONN : BLE_HCI_ADV_FILT_NONE };
    struct ble_hs_adv_fields fields = { .flags = BLE_HS_ADV_F_BREDR_UNSUP,
        .sol_uuids128 = &iphone_ancs, .sol_num_uuids128 = 1 };
    int rc = 0;
    if (live.paired) rc = ble_gap_wl_set(&owner, 1);
    else {
        fields.flags |= BLE_HS_ADV_F_DISC_GEN;
        fields.name = (const uint8_t *)BT_LOCAL_NAME;
        fields.name_len = sizeof BT_LOCAL_NAME - 1;
        fields.name_is_complete = 1;
    }
    outgoing = false;
    if (!rc) rc = ble_gap_adv_set_fields(&fields);
    if (!rc) rc = ble_gap_adv_start(BLE_OWN_ADDR_RPA_PUBLIC_DEFAULT, NULL, live.paired ? BLE_HS_FOREVER : 120000,
                                    &p, gap, (void *)(uintptr_t)++procedure);
    if (rc) stop(BT_FAILED, rc);
    else publish_phase(live.paired ? BT_RECONNECT : BT_PAIRING);
}

// 广播名是外部数据，只保留完整、可显示的 UTF-8 字符，不把地址交给显示层。
static void display_name(char *out, const uint8_t *bytes, int n)
{
    int used = 0, len;
    for (int i = 0; i < n; i += len) {
        uint32_t cp = fig_utf8_at((const char *)bytes, n, i, &len);
        if (cp < 32 || (cp >= 127 && cp < 160) || cp == 0xfffd || cp == 0x061c ||
            (cp >= 0x200b && cp <= 0x200f) || (cp >= 0x2028 && cp <= 0x202e) ||
            (cp >= 0x2066 && cp <= 0x2069)) continue;
        if (used + len >= BT_NAME_CAP) break;
        memcpy(out + used, bytes + i, len);
        used += len;
    }
    out[used] = 0;
}

static void found(const struct ble_gap_disc_desc *d)
{
    bool response = d->event_type == BLE_HCI_ADV_RPT_EVTYPE_SCAN_RSP;
    if (!response && d->event_type != BLE_HCI_ADV_RPT_EVTYPE_ADV_IND &&
        d->event_type != BLE_HCI_ADV_RPT_EVTYPE_DIR_IND) return;
    unsigned i = 0;
    while (i < live.count && ble_addr_cmp(&nearby[i].addr, &d->addr)) i++;
    if (i == live.count) {
        if (response || i == BT_NEARBY_MAX) return;
        nearby[i].addr = d->addr;
        nearby[i].device.id = ++next_id;
        live.count++;
    }
    struct ble_hs_adv_fields fields;
    if (!ble_hs_adv_parse_fields(&fields, d->data, d->length_data) && fields.name_len &&
        (!nearby[i].device.name[0] || fields.name_is_complete))
        display_name(nearby[i].device.name, fields.name, fields.name_len);
}

static void scan(void)
{
    struct ble_gap_disc_params p = { .filter_duplicates = 1 };
    live.count = 0;
    publish_phase(BT_SCANNING);
    memset(nearby, 0, sizeof nearby);
    int rc = ble_gap_disc(BLE_OWN_ADDR_RPA_PUBLIC_DEFAULT, 10000, &p, gap, (void *)(uintptr_t)++procedure);
    if (rc) stop(BT_FAILED, rc);
}

static void connect_device(unsigned id)
{
    if (live.paired && !live.accessory) { advertise(); return; }
    ble_addr_t target;
    int rc = 0;
    if (live.paired) {
        rc = ble_gap_wl_set(&owner, 1);
    } else {
        unsigned i = 0;
        while (i < live.count && nearby[i].device.id != id) i++;
        if (i == live.count) return;
        target = nearby[i].addr;
        memcpy(live.name, nearby[i].device.name, sizeof live.name);
    }
    outgoing = true;
    live.count = 0;
    publish_phase(live.paired ? BT_RECONNECT : BT_LINKING);
    memset(nearby, 0, sizeof nearby);
    if (!rc) rc = ble_gap_connect(BLE_OWN_ADDR_RPA_PUBLIC_DEFAULT, live.paired ? NULL : &target, 30000,
                                  NULL, gap, (void *)(uintptr_t)++procedure);
    if (rc) stop(BT_FAILED, rc);
    else dialing = true;
}

static void secured(int status)
{
    struct ble_gap_conn_desc d;
    if (status || ble_gap_conn_find(conn, &d) || !d.sec_state.encrypted || !d.sec_state.authenticated ||
        !d.sec_state.bonded || d.sec_state.key_size != 16) {
        stop(BT_FAILED, status ? status : -21);
        return;
    }
    if (live.paired) {
        if (ble_addr_cmp(&owner, &d.peer_id_addr)) { stop(BT_FAILED, -22); return; }
    } else {
        int count = 0;
        if (!pairing_page || !confirmed || ble_store_util_bonded_peers(&owner, &count, 1) || count != 1 ||
            ble_addr_cmp(&owner, &d.peer_id_addr)) { stop(BT_FAILED, -23); return; }
        if (!bond_save(&owner, outgoing, live.name)) { stop(BT_STORAGE, -28); return; }
        live.paired = true;
        live.accessory = outgoing;
        live.notify = false;
    }
    if (live.connected) return;
    arm(0);
    interval = d.conn_itvl;
    error_code = 0;
    publish_phase(BT_CONNECTED);
    if (live.notify) iphone_sync(conn, true);
    else profile();
}

static void link_lost(int reason)
{
    bool was_stopping = live.phase == BT_STOPPING;
    conn = BLE_HS_CONN_HANDLE_NONE;
    dialing = false;
    invalidate();
    if (was_stopping) { finish_stop(); return; }
    if (!live.paired || !live.enabled || cancelling()) {
        after_stop = !live.enabled ? BT_OFF : cancelling() ? BT_IDLE : BT_FAILED;
        error_code = cancelling() ? 0 : reason;
        publish_phase(BT_STOPPING);
        finish_stop();
    } else if (live.accessory) {
        error_code = reason;
        publish_phase(reason ? BT_FAILED : BT_IDLE);
    } else {
        // 早期断线回调返回后 NimBLE 才释放唯一的连接槽。
        reconnect = true;
        publish_phase(BT_RECONNECT);
        post();
    }
}

static int gap(struct ble_gap_event *ev, void *arg)
{
    bool current_proc = (uintptr_t)arg == procedure;
    switch (ev->type) {
    case BLE_GAP_EVENT_DISC:
        if (current_proc && live.phase == BT_SCANNING && pairing_page && !cancelling()) found(&ev->disc);
        break;
    case BLE_GAP_EVENT_DISC_COMPLETE:
        if (current_proc && live.phase == BT_SCANNING) {
            if (ev->disc_complete.reason) stop(BT_FAILED, ev->disc_complete.reason);
            else publish_phase(BT_RESULTS);
        }
        break;
    case BLE_GAP_EVENT_CONNECT: {
        if (ev->connect.status) {
            if (current_proc && (dialing || live.phase == BT_PAIRING || live.phase == BT_RECONNECT))
                link_lost(ev->connect.status);
            break;
        }
        if (!current_proc || (!dialing && live.phase != BT_PAIRING && live.phase != BT_RECONNECT)) {
            ble_gap_terminate(ev->connect.conn_handle, BLE_ERR_REM_USER_CONN_TERM);
            break;
        }
        dialing = false;
        conn = ev->connect.conn_handle;
        links++;
        profile_checked = confirmed = false;
        if (live.phase == BT_STOPPING) {
            int rc = ble_gap_terminate(conn, BLE_ERR_REM_USER_CONN_TERM);
            if (rc && rc != BLE_HS_EALREADY && rc != BLE_HS_ENOTCONN) publish_phase(BT_RESTART);
            break;
        }
        if (cancelling() || (!live.paired && !pairing_page)) { stop(BT_IDLE, 0); break; }
        struct ble_gap_conn_desc d;
        if (ble_gap_conn_find(conn, &d) || (live.paired && ble_addr_cmp(&owner, &d.peer_id_addr))) {
            stop(BT_FAILED, -22);
            break;
        }
        interval = d.conn_itvl;
        publish_phase(BT_LINKING);
        arm(30000);
        if (live.phase != BT_LINKING) break;
        int rc = ble_gap_security_initiate(conn);
        if (rc && rc != BLE_HS_EALREADY) stop(BT_FAILED, rc);
        break;
    }
    case BLE_GAP_EVENT_REPEAT_PAIRING:
        return BLE_GAP_REPEAT_PAIRING_IGNORE;
    case BLE_GAP_EVENT_PASSKEY_ACTION:
        if (!current_proc || ev->passkey.conn_handle != conn) break;
        if (live.paired || live.phase != BT_LINKING || !pairing_page || confirmed || prompt || cancelling() ||
            ev->passkey.params.action != BLE_SM_IOACT_NUMCMP) {
            stop(BT_FAILED, -24);
            break;
        }
        digits = ev->passkey.params.numcmp;
        prompt = ++session;
        arm(25000);
        pm_kick();
        break;
    case BLE_GAP_EVENT_ENC_CHANGE:
        if (current_proc && ev->enc_change.conn_handle == conn && !cancelling() &&
            (live.phase == BT_LINKING || live.connected)) secured(ev->enc_change.status);
        break;
    case BLE_GAP_EVENT_NOTIFY_RX:
        if (current_proc && bt_alerts_wanted()) iphone_receive(ev);
        break;
    case BLE_GAP_EVENT_TERM_FAILURE:
        if (current_proc && ev->term_failure.conn_handle == conn && live.phase == BT_STOPPING) publish_phase(BT_RESTART);
        break;
    case BLE_GAP_EVENT_CONN_UPDATE:
        if (current_proc && ev->conn_update.conn_handle == conn) {
            struct ble_gap_conn_desc d;
            if (!ble_gap_conn_find(conn, &d)) interval = d.conn_itvl;
        }
        break;
    case BLE_GAP_EVENT_DISCONNECT:
        if (!current_proc || ev->disconnect.conn.conn_handle != conn) break;
        drops++;
        link_lost(0);
        break;
    case BLE_GAP_EVENT_ADV_COMPLETE:
        if (current_proc && (live.phase == BT_PAIRING || live.phase == BT_RECONNECT)) {
            int reason = ev->adv_complete.reason;
            if (!live.paired && reason == BLE_HS_ETIMEOUT) reason = 0;
            stop(reason ? BT_FAILED : BT_IDLE, reason);
        }
        break;
    }
    return 0;
}

// 如果还没有无线操作，开关只改本地偏好，不启动控制器，也不常驻扫描。
static void preferences(enum operation op)
{
    if (op == FORGET) {
        if (online) {
            forgetting = true;
            stop(live.enabled ? BT_IDLE : BT_OFF, 0);
        } else if (bond_erase(live.enabled)) {
            clear_peer();
            error_code = 0;
            publish_phase(live.enabled ? BT_IDLE : BT_OFF);
        } else publish_phase(BT_STORAGE);
        return;
    }
    if (op == POWER_ON || op == POWER_OFF) {
        bool on = op == POWER_ON;
        if (live.enabled == on) return;
        if (!bond_set_power(on)) {
            if (online) stop(BT_STORAGE, -28);
            else publish_phase(BT_STORAGE);
            return;
        }
        live.enabled = on;
        error_code = 0;
        if (!on && online) stop(BT_OFF, 0);
        else publish_phase(on ? BT_IDLE : BT_OFF);
        return;
    }
    bool on = op == SYNC_ON;
    if (!live.paired || live.accessory || live.notify == on) return;
    if (!bond_set_notify(on)) {
        if (online) stop(BT_STORAGE, -28);
        else publish_phase(BT_STORAGE);
        return;
    }
    session++;
    live.notify = on;
    live.sync = on && live.connected ? BT_ALERTS_WAIT : BT_ALERTS_OFF;
    publish_phase(live.phase);
    if (live.connected) iphone_sync(conn, on);
}

static void dispatch(struct ble_npl_event *ev)
{
    if (!online) return;
    unsigned id = selected;
    int op = atomic_exchange(&request, NONE);
    if (live.phase == BT_RESTART || (live.phase == BT_STORAGE && op != FORGET)) return;
    if (op == POWER_ON || op == POWER_OFF || op == FORGET || op == SYNC_ON || op == SYNC_OFF) {
        preferences(op);
        if (op == POWER_ON && live.phase == BT_IDLE && live.paired) reconnect = true;
    } else if (op == DISCONNECT || (!live.paired && !pairing_page && op != NONE)) {
        stop(live.enabled ? BT_IDLE : BT_OFF, 0);
    } else if (live.enabled) {
        if (op == PAIR && !live.paired) advertise();
        if (op == SCAN && !live.paired) scan();
        if (op == CONNECT) connect_device(id);
    }
    if (reconnect && !cancelling() && live.paired && live.enabled &&
        (live.phase == BT_RECONNECT || live.phase == BT_IDLE)) {
        reconnect = false;
        connect_device(0);
    }
    unsigned response = atomic_exchange(&answer, 0);
    if (response && prompt && (response >> 1) == prompt && live.phase == BT_LINKING && !cancelling()) {
        prompt = digits = 0;
        confirmed = pairing_page && (response & 1);
        struct ble_sm_io io = { .action = BLE_SM_IOACT_NUMCMP, .numcmp_accept = confirmed };
        int rc = ble_sm_inject_io(conn, &io);
        if (rc || !confirmed) stop(rc ? BT_FAILED : BT_IDLE, rc);
    }
    profile();
}

static void synced(void)
{
    if (live.phase == BT_RESTART) return;
    online = true;
    int count = 0;
    int rc = ble_store_util_bonded_peers(&owner, &count, 1);
    if (rc || count != (int)live.paired) { request = NONE; stop(BT_STORAGE, -29); return; }
    rc = ble_svc_gap_device_name_set(BT_LOCAL_NAME);
    if (rc) { request = NONE; stop(BT_FAILED, rc); }
    else dispatch(NULL);
}

static void reset(int reason)
{
    online = false;
    request = NONE;
    error_code = reason ? reason : -25;
    invalidate();
    conn = BLE_HS_CONN_HANDLE_NONE;
    publish_phase(BT_RESTART);
}

#ifndef BT_TEST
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
    if (live.paired && !bond_restore()) return -29;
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
        request = NONE;
        publish_phase(BT_RESTART);
    }
    vTaskDelete(NULL);
}

static bool launch(void)
{
    return xTaskCreatePinnedToCore(host, "nimble_host", NIMBLE_HS_STACK_SIZE, NULL,
                                   configMAX_PRIORITIES - 4, NULL, NIMBLE_CORE) == pdPASS;
}
#endif

static void submit(enum operation op, unsigned id)
{
    bt_status_t s = bt_status();
    if (s.phase == BT_RESTART || (s.phase == BT_STORAGE && op != FORGET)) return;
    if (s.phase == BT_STOPPING || (request != NONE && op != POWER_OFF && op != DISCONNECT)) return;
    if (!launched && (op == POWER_ON || op == POWER_OFF || op == SYNC_ON || op == SYNC_OFF || op == FORGET)) {
        preferences(op);
        if (op != POWER_ON || !live.paired || live.phase != BT_IDLE) return;
        op = CONNECT;
    }
    if (op == CONNECT) selected = id;
    request = op;
    if (launched) { post(); return; }

    publish_phase(BT_STARTING);
    launched = launch();
    if (!launched) {
        request = NONE;
        error_code = -27;
        publish_phase(BT_FAILED);
    }
}

void bt_enable(bool on)
{
    if (bt_status().enabled != on) submit(on ? POWER_ON : POWER_OFF, 0);
}

static bool idle(bt_status_t s)
{
    return s.enabled && (s.phase == BT_IDLE || s.phase == BT_FAILED);
}

void bt_pair(void)
{
    bt_status_t s = bt_status();
    if (idle(s) && !s.paired && pairing_page) submit(PAIR, 0);
}

void bt_scan(void)
{
    bt_status_t s = bt_status();
    if (idle(s) && !s.paired && pairing_page) submit(SCAN, 0);
}

void bt_connect(unsigned id)
{
    bt_status_t s = bt_status();
    if (!s.enabled) return;
    if (id == 0) {
        if (s.paired && idle(s)) submit(CONNECT, 0);
    } else if (!s.paired && pairing_page && s.phase == BT_RESULTS) submit(CONNECT, id);
}

void bt_disconnect(void)
{
    bt_status_t s = bt_status();
    if (s.enabled && (s.phase == BT_PAIRING || s.phase == BT_SCANNING || s.phase == BT_RESULTS ||
        s.phase == BT_STARTING || s.phase == BT_LINKING || s.phase == BT_RECONNECT || s.connected))
        submit(DISCONNECT, 0);
}

void bt_notify(bool on)
{
    bt_status_t s = bt_status();
    if (s.paired && !s.accessory && s.notify != on && s.phase != BT_STARTING)
        submit(on ? SYNC_ON : SYNC_OFF, 0);
}

void bt_forget(void)
{
    bt_status_t s = bt_status();
    if ((s.paired || s.phase == BT_STORAGE) && s.phase != BT_STARTING) submit(FORGET, 0);
}

// 串口只报告状态与计数，保留 ancs status 的既有字段，不打印名称、地址、配对数字或通知内容。
static void status_command(const char *action, const char *rest)
{
    if (rest || (action && strcmp(action, "status"))) { printf("@ERR ancs status\n"); return; }
    bt_status_t s = bt_status();
    const char *name = "stopped";
    int phase = 0;
    switch (s.phase) {
    case BT_OFF: name = "off"; break;
    case BT_STARTING: name = "starting"; phase = 1; break;
    case BT_PAIRING: name = "advertising"; phase = 2; break;
    case BT_RECONNECT: name = s.accessory ? "connecting" : "advertising"; phase = 3; break;
    case BT_LINKING: name = prompt ? "confirm" : "securing"; phase = s.paired ? 4 : 2; break;
    case BT_CONNECTED:
        if (s.sync == BT_ALERTS_READY) { name = "ready"; phase = 6; }
        else if (s.sync == BT_ALERTS_WAIT) { name = "waiting"; phase = 5; }
        else if (s.sync == BT_ALERTS_ERROR) phase = 8;
        break;
    case BT_STOPPING: name = "closing"; phase = 7; break;
    case BT_FAILED: phase = 8; break;
    case BT_STORAGE: phase = 9; break;
    case BT_RESTART: phase = 10; break;
    default: break;
    }
    printf("@OK ancs state=%s paired=%u phase=%d links=%u drops=%u cards=%u lost=%u ci=%u error=%d ok\n",
           name, (unsigned)s.paired, phase, (unsigned)links, (unsigned)drops,
           (unsigned)delivered, (unsigned)lost, (unsigned)interval, (int)error_code);
}

void bt_init(void)
{
    fig_console_add("ancs", status_command);
    live = (bt_status_t){0};
    if (!bond_load(&live)) { publish_phase(BT_STORAGE); return; }
    publish_phase(live.enabled ? BT_IDLE : BT_OFF);
    if (live.paired && live.enabled) bt_connect(0);
}
#endif
