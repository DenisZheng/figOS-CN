// figOS-CN：只模拟附近设备和手机的响应；所有用户操作均经过系统界面。
#include "bluetooth.h"
#ifdef FIG_BLUETOOTH
#include <string.h>
#include "figos.h"

static bt_status_t state;
static double deadline;
static unsigned scan_id;
static bt_device_t selected;

static void phase(bt_phase_t next)
{
    state.phase = next;
    state.revision++;
    state.connected = next == BT_CONNECTED;
    state.sync = state.connected && state.notify ? BT_ALERTS_WAIT : BT_ALERTS_OFF;
    if (next != BT_RESULTS) state.count = 0;
}

bt_status_t bt_status(void) { return state; }

void bt_enable(bool on)
{
    if (state.enabled == on || state.phase == BT_RESTART || state.phase == BT_STORAGE) return;
    state.enabled = on;
    phase(!on ? BT_OFF : state.paired ? BT_RECONNECT : BT_IDLE);
    deadline = fig_now() + 2;
}

void bt_pair(void)
{
    if (!state.enabled || state.paired) return;
    phase(BT_PAIRING);
    deadline = fig_now() + 120;
}

void bt_scan(void)
{
    if (!state.enabled || state.paired) return;
    phase(BT_SCANNING);
    deadline = fig_now() + 10;
}

bool bt_nearby(unsigned index, bt_device_t *out)
{
    if (state.phase != BT_RESULTS || index >= state.count) return false;
    *out = (bt_device_t){ .id = scan_id + index };
    if (!index) strcpy(out->name, "Fig Sensor");
    return true;
}

void bt_connect(unsigned id)
{
    if (!state.enabled) return;
    if (!id && state.paired) {
        phase(BT_RECONNECT);
        deadline = fig_now() + 2;
    } else if (id && !state.paired && bt_nearby(id - scan_id, &selected)) {
        phase(BT_LINKING);
    }
}

void bt_disconnect(void)
{
    phase(state.enabled ? BT_IDLE : BT_OFF);
    if (fig_alert_ctx() == &selected) fig_alert_close();
}

void bt_notify(bool on)
{
    if (!state.paired || state.accessory) return;
    state.notify = on;
    state.sync = state.connected && on ? BT_ALERTS_WAIT : BT_ALERTS_OFF;
    state.revision++;
}

void bt_forget(void)
{
    state = (bt_status_t){ .enabled = state.enabled, .revision = state.revision };
    bt_disconnect();
}

static void confirm(void *ctx)
{
    if (state.phase != BT_LINKING || state.paired || fig_locked()) return;
    state.paired = true;
    state.accessory = selected.id != 0;
    strcpy(state.name, selected.name);
    phase(BT_CONNECTED);
}

static void decline(void *ctx)
{
    if (state.phase == BT_LINKING) phase(BT_IDLE);
}

void bt_frame(bool awake, bool in_settings)
{
    if (!awake || !in_settings) {
        if (state.phase == BT_SCANNING || state.phase == BT_RESULTS || state.phase == BT_PAIRING || state.phase == BT_LINKING)
            bt_disconnect();
    } else if (state.phase == BT_LINKING && !fig_dialog_any()) {
        fig_alert_open(&(fig_alert_t){ .title = "123456", .text = fig_tr("Do the numbers match on the other device?"),
            .ctx = &selected, .on_confirm = confirm, .on_swiped = decline, .on_dismiss = decline });
    }
    if (fig_now() < deadline) return;
    if (state.phase == BT_PAIRING) bt_disconnect();
    else if (state.phase == BT_SCANNING) {
        scan_id += BT_NEARBY_MAX;
        state.count = 2;
        phase(BT_RESULTS);
    } else if (state.phase == BT_RECONNECT) phase(BT_CONNECTED);
}

static void simulate(const char *action, const char *rest)
{
    if (!action || rest || !state.enabled) return;
    if (!strcmp(action, "phone") && state.phase == BT_PAIRING) {
        selected = (bt_device_t){0};
        phase(BT_LINKING);
    } else if (!strcmp(action, "ready") && state.sync == BT_ALERTS_WAIT) {
        state.sync = BT_ALERTS_READY;
        state.revision++;
    } else if (!strcmp(action, "failed")) phase(BT_FAILED);
    else if (!strcmp(action, "storage")) phase(BT_STORAGE);
    else if (!strcmp(action, "restart")) phase(BT_RESTART);
}

void bt_init(void) { fig_console_add("bt", simulate); }
#endif
