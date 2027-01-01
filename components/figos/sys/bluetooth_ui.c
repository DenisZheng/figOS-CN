// figOS-CN：蓝牙设置与已配对设备详情。发现、搜索和连接都由蓝牙服务管理。
#include "bluetooth_ui.h"
#ifdef FIG_BLUETOOTH
#include <string.h>
#include "esp_heap_caps.h"
#include "figos.h"
#include "fig_list.h"
#include "widgets.h"

void bt_symbol(const fig_xf_t *f, float a, float cx, float cy, float size, fig_color_t c)
{
    float x = FIG_X(f, cx), y = FIG_Y(f, cy), u = size * f->k / 24;
    const float points[] = { x - 6 * u, y - 6 * u, x + 5 * u, y + 5 * u, x, y + 10 * u,
                             x, y - 10 * u, x + 5 * u, y - 5 * u, x - 6 * u, y + 6 * u };
    fig_gfx_polyline(points, 6, 2.2f * u, c, a);
}

void bt_avatar(const fig_xf_t *f, float a, float cx, float cy, float size, void *ctx)
{
    bt_symbol(f, a, cx, cy, size * 0.68f, fig_theme()->primary);
}

const char *bt_label(bt_status_t s)
{
    switch (s.phase) {
    case BT_OFF: return fig_tr("Off");
    case BT_STARTING: return fig_tr("Starting Bluetooth");
    case BT_IDLE: return s.paired ? fig_tr("Not connected") : fig_tr("On");
    case BT_PAIRING: return fig_tr("Ready to pair");
    case BT_SCANNING: return fig_tr("Searching…");
    case BT_RESULTS: return s.count ? fig_tr("Nearby devices") : fig_tr("No devices found");
    case BT_LINKING: return fig_tr("Connecting");
    case BT_RECONNECT: return fig_tr("Reconnecting");
    case BT_CONNECTED: return fig_tr("Connected");
    case BT_STOPPING: return fig_tr("Disconnecting");
    case BT_FAILED: return fig_tr("Couldn't connect");
    case BT_STORAGE: return fig_tr("Storage error");
    case BT_RESTART: return fig_tr("Restart required");
    }
    return "";
}

typedef enum { NOTE, POWER, PAIR, SCAN, CANCEL, NEARBY, DETAILS, CONNECT, NOTIFY } action_t;
typedef struct {
    fig_button_t button;
    action_t action;
    bt_device_t device;
} row_t;
typedef struct {
    fig_list_t list;
    bt_status_t status;
    row_t rows[BT_NEARBY_MAX + 4];
    int pressed;
} page_t;

// 页面切换动画会同时绘制两页列表，需各自保留行内容和滚动位置。
static page_t *pages;
static bool details(void) { return fig_nav_current() == &FIG_SCREEN_BT_DEVICE; }
static page_t *page(void) { return &pages[details()]; }

static const fig_text_layer_t *note_text(const char *s)
{
    return fig_text_layer(&FIG_TYPE_BODY_SMALL, s, 320, 8, FIG_TEXT_CENTER);
}

static void item(fig_list_t *list, int i, const fig_xf_t *f, float a, float w, float h, float r, bool pressed)
{
    page_t *p = list->ctx;
    row_t *row = &p->rows[i];
    if (i == 0) fig_list_header(f, a, row->button.label, w / 2, 32);
    else if (row->action == NOTE) fig_layer(note_text(row->button.label), f, (w - 320) / 2, FIG_SPACE_XS, fig_theme()->onSurfaceVariant, a);
    else fig_button_draw(f, a, &row->button, 0, 0, w, h, r, 1, pressed);
}

static row_t *add(page_t *p, action_t action, int icon, const char *label, const char *sub)
{
    row_t *row = &p->rows[p->list.n++];
    *row = (row_t){ .action = action, .button = { .icon = icon, .label = label, .sub = sub } };
    return row;
}

static void note(page_t *p, const char *text) { add(p, NOTE, -1, text, NULL); }
static const char *device_name(bt_status_t *s)
{
    if (s->name[0]) return s->name;
    return s->accessory ? fig_tr("BLE accessory") : fig_tr("Phone");
}

static void main_rows(page_t *p)
{
    bt_status_t *s = &p->status;
    row_t *power = add(p, POWER, -1, BT_LOCAL_NAME, bt_label(*s));
    power->button.draw_avatar = bt_avatar;
    power->button.trailing = s->enabled ? FIG_TRAIL_SWITCH_ON : FIG_TRAIL_SWITCH_OFF;
    if (s->phase == BT_STORAGE || s->phase == BT_RESTART || s->phase == BT_FAILED) power->button.sub_role = 2;
    if (s->phase == BT_RESTART || s->phase == BT_STORAGE || s->phase == BT_STOPPING || s->phase == BT_STARTING) return;
    if (s->paired) {
        add(p, DETAILS, FIG_ICON_DEVICES, device_name(s), fig_tr("Paired device"));
        note(p, fig_tr("To pair another device, forget this one first."));
    } else if (!s->enabled) {
        note(p, fig_tr("Turn on Bluetooth to pair a device."));
    } else if (s->phase == BT_RESULTS) {
        for (unsigned k = 0; k < s->count && k < BT_NEARBY_MAX; k++) {
            bt_device_t d;
            if (!bt_nearby(k, &d) || !d.id) continue;
            row_t *row = add(p, NEARBY, FIG_ICON_DEVICES, NULL, fig_tr("Name not verified"));
            row->device = d;
            row->button.label = d.name[0] ? row->device.name : fig_tr("BLE accessory");
        }
        if (!s->count) note(p, fig_tr("Put the BLE accessory in pairing mode and try again."));
        add(p, CANCEL, FIG_ICON_CLOSE, fig_tr("Cancel"), NULL);
    } else if (s->phase == BT_PAIRING || s->phase == BT_SCANNING || s->phase == BT_LINKING) {
        if (s->phase == BT_PAIRING) note(p, fig_tr("On your phone, select figOS-CN in Bluetooth within 2 minutes."));
        else if (s->phase == BT_SCANNING) note(p, fig_tr("Looking for compatible BLE devices for 10 seconds."));
        else note(p, fig_tr("Check that both devices show the same number."));
        add(p, CANCEL, FIG_ICON_CLOSE, fig_tr("Cancel"), NULL);
    } else {
        add(p, PAIR, FIG_ICON_ADD, fig_tr("Pair new device"), fig_tr("From your phone"));
        add(p, SCAN, FIG_ICON_REFRESH, fig_tr("Search nearby"), fig_tr("BLE accessories"));
    }
}

static const char *sync_label(bt_status_t s)
{
    if (!s.notify) return fig_tr("Off");
    if (!s.connected || s.sync == BT_ALERTS_OFF) return fig_tr("On");
    if (s.sync == BT_ALERTS_READY) return fig_tr("Syncing");
    if (s.sync == BT_ALERTS_ERROR) return fig_tr("Sync failed");
    return fig_tr("Allow sharing");
}

static void device_rows(page_t *p)
{
    bt_status_t *s = &p->status;
    if (s->phase == BT_RESTART || s->phase == BT_STORAGE) return;
    if (!s->enabled) note(p, fig_tr("Turn on Bluetooth to connect."));
    else if (s->phase == BT_STARTING || s->phase == BT_STOPPING) note(p, bt_label(*s));
    else if (s->phase == BT_LINKING || s->phase == BT_RECONNECT) add(p, CANCEL, FIG_ICON_CLOSE, fig_tr("Cancel"), bt_label(*s));
    else if (s->phase == BT_FAILED) add(p, CONNECT, FIG_ICON_REFRESH, fig_tr("Try again"), bt_label(*s))->button.sub_role = 2;
    else add(p, s->connected ? CANCEL : CONNECT, FIG_ICON_DEVICES, s->connected ? fig_tr("Disconnect") : fig_tr("Connect"), device_name(s));
    if (!s->accessory) {
        row_t *sync = add(p, NOTIFY, -1, fig_tr("Sync iPhone alerts"), sync_label(*s));
        sync->button.trailing = s->notify ? FIG_TRAIL_SWITCH_ON : FIG_TRAIL_SWITCH_OFF;
        if (s->connected && s->notify && s->sync == BT_ALERTS_WAIT)
            note(p, fig_tr("On iPhone, enable Share System Notifications."));
        if (s->connected && s->notify && s->sync == BT_ALERTS_ERROR)
            note(p, fig_tr("Check notification sharing on your iPhone and try again."));
        note(p, fig_tr("Calls, Messages and WeChat. No names or text."));
    }
}

static void fill(page_t *p, bt_status_t s)
{
    p->status = s;
    p->pressed = -1;
    fig_list_t *list = &p->list;
    list->ctx = p;
    list->draw = item;
    list->n = 0;
    fig_list_footer_off(list);
    note(p, details() ? fig_tr("Paired device") : fig_tr("Bluetooth"));
    if (details()) device_rows(p); else main_rows(p);
    if (s.phase == BT_STORAGE) note(p, fig_tr("Can't read or save pairing. Forget on both devices and try again."));
    if (s.phase == BT_RESTART) note(p, fig_tr("Restart the watch to reset Bluetooth."));
    if (s.phase == BT_FAILED) note(p, fig_tr("Keep the other device nearby and try again."));
    if ((details() || s.phase == BT_STORAGE) && s.phase != BT_RESTART && s.phase != BT_STOPPING)
        fig_list_footer(list, -1, fig_tr("Unpair"), false);
    list->w[0] = FIG_LIST_HEADER_W;
    list->h[0] = FIG_LIST_HEADER_H;
    for (int i = 1; i < list->n; i++) {
        row_t *row = &p->rows[i];
        if (row->action == NOTE) {
            const fig_text_layer_t *t = note_text(row->button.label);
            list->w[i] = 320;
            list->h[i] = (t ? t->box_h : 40) + FIG_SPACE_M;
            list->r0[i] = 0;
        } else {
            list->w[i] = FIG_ROW_W;
            list->h[i] = fig_button_height(&row->button, FIG_ROW_W);
            list->r0[i] = FIG_RADIUS_L;
        }
    }
    fig_list_reset(list, FIG_LIST_PAD_TOP, FIG_LIST_PAD_BOTTOM, false);
}

static void enter(void)
{
    if (!pages) pages = heap_caps_calloc(2, sizeof *pages, MALLOC_CAP_SPIRAM);
    if (pages) fill(page(), bt_status());
}

static bool changed(bt_status_t a, bt_status_t b)
{
    return a.revision != b.revision || a.phase != b.phase || a.sync != b.sync || a.enabled != b.enabled ||
           a.paired != b.paired || a.connected != b.connected || a.accessory != b.accessory || a.notify != b.notify ||
           a.count != b.count || strcmp(a.name, b.name);
}

static void step(float dt)
{
    if (!pages) return;
    page_t *p = page();
    bt_status_t s = bt_status();
    if (details() && !s.paired && s.phase != BT_STORAGE) {
        if (fig_nav_showing(&FIG_SCREEN_BT_DEVICE)) fig_nav_back();
        return;
    }
    if (changed(s, p->status)) fill(p, s);
    fig_list_step(&p->list, dt);
}

static void forget(void *ctx) { bt_forget(); }
static void tap(float x, float y)
{
    if (!pages) return;
    page_t *p = page();
    int i = fig_list_hit(&p->list, x, y);
    // 异步结果改变列表后，旧的按压不能落在新出现的设备或操作上。
    if (p->pressed != i || changed(bt_status(), p->status)) return;
    if (i == FIG_LIST_FOOTER) {
        fig_sfx(FIG_SFX_CLICK);
        fig_alert_open(&(fig_alert_t){ .icon = FIG_ICON_CLOSE, .title = fig_tr("Forget device?"),
            .text = fig_tr("Also forget figOS-CN on the other device."), .on_confirm = forget });
        return;
    }
    if (i < 1 || p->rows[i].action == NOTE) return;
    fig_sfx(FIG_SFX_CLICK);
    switch (p->rows[i].action) {
    case POWER:
        if (p->status.phase != BT_STORAGE && p->status.phase != BT_RESTART && p->status.phase != BT_STOPPING)
            bt_enable(!p->status.enabled);
        break;
    case PAIR: bt_pair(); break;
    case SCAN: bt_scan(); break;
    case CANCEL: bt_disconnect(); break;
    case NEARBY: bt_connect(p->rows[i].device.id); break;
    case DETAILS: fig_nav_push(&FIG_SCREEN_BT_DEVICE, FIG_ENTER_PUSH); break;
    case CONNECT: bt_connect(0); break;
    case NOTIFY: bt_notify(!p->status.notify); break;
    case NOTE: break;
    }
}

static void draw(const fig_xf_t *f, float a) { if (pages) fig_list_draw(&page()->list, f, a); }
static void press(float x, float y, bool down)
{
    if (!pages) return;
    page_t *p = page();
    fig_list_press(&p->list, x, y, down);
    if (down) p->pressed = p->list.pressed;
}
static bool drag(int phase, int axis, float dx, float dy, float v) { return pages && fig_list_drag(&page()->list, phase, axis, dy); }

const fig_screen_t FIG_SCREEN_BLUETOOTH = { .name = "bluetooth", .time = true, .enter = enter, .step = step,
    .draw = draw, .press = press, .tap = tap, .drag = drag };
const fig_screen_t FIG_SCREEN_BT_DEVICE = { .name = "bluetooth device", .time = true, .enter = enter, .step = step,
    .draw = draw, .press = press, .tap = tap, .drag = drag };
#endif
