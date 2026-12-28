#include "xiaozhi.h"
#include "fig_xiaozhi.h"
#include "fig_perm.h"

#include <math.h>
#include "fig_dialog.h"
#include "fig_loading.h"

#define C FIG_REF_C
#define ORB_Y 216
#define ORB_R 114
#define SPARK_X (C + 128)
#define SPARK_Y 132

static const fig_screen_t MAIN;
static bool autoListen, permissionAsked, attached;
static fig_xiaozhi_snapshot_t current;

static const char *label(fig_xiaozhi_state_t state)
{
    switch (state) {
    case FIG_XIAOZHI_CONNECTING: return fig_tr("Connecting");
    case FIG_XIAOZHI_ACTIVATING: return fig_tr("Xiaozhi");
    case FIG_XIAOZHI_READY: return fig_tr("Ready");
    case FIG_XIAOZHI_LISTENING: return fig_tr("Listening");
    case FIG_XIAOZHI_THINKING: return fig_tr("Thinking");
    case FIG_XIAOZHI_SPEAKING: return fig_tr("Speaking");
    case FIG_XIAOZHI_ERROR: return fig_tr("Error");
    }
    return fig_tr("Error");
}

static void mic_permission_answer(bool allowed, void *ctx)
{
    (void)ctx;
    permissionAsked = false;
    if (!allowed) autoListen = false;
}

static void request_listen(void)
{
    fig_perm_t permission = fig_permission(&XIAOZHI_APP, FIG_PERM_MIC);
    if (permission == FIG_PERM_ASK) {
        autoListen = true;
        if (!permissionAsked) {
            permissionAsked = true;
            fig_permission_request(&XIAOZHI_APP, FIG_PERM_MIC, mic_permission_answer, NULL);
        }
    } else if (permission == FIG_PERM_ALLOWED) {
        autoListen = false;
        fig_xiaozhi_listen(&XIAOZHI_APP);
    } else {
        autoListen = false;
        fig_alert_open(&(fig_alert_t){ .app = &XIAOZHI_APP, .icon = FIG_ICON_MIC, .dismiss_only = true,
                       .title = fig_tr("Microphone"), .text = fig_tr("Microphone off in Settings › Apps") });
    }
}

static void app_frame(float dt)
{
    (void)dt;
    bool front = fig_nav_top() == &MAIN && !fig_locked();
    // 从通知打开的页面返回时不会再调用 on_open，只恢复连接，不恢复录音。
    if (front && !attached) fig_xiaozhi_start(&XIAOZHI_APP);
    attached = front;
    if (!front) autoListen = false;
    fig_xiaozhi_step(&XIAOZHI_APP);
    fig_xiaozhi_snapshot(&XIAOZHI_APP, &current);
    if (autoListen && !fig_nav_moving() && current.state == FIG_XIAOZHI_READY) request_listen();
    if (current.state == FIG_XIAOZHI_ERROR || current.state == FIG_XIAOZHI_ACTIVATING) autoListen = false;
    fig_screen_keep_on(&XIAOZHI_APP, front && (current.state == FIG_XIAOZHI_SPEAKING ||
                       current.state == FIG_XIAOZHI_THINKING || current.state == FIG_XIAOZHI_ACTIVATING));
}

static void on_open(void)
{
    autoListen = false;
    permissionAsked = false;
    if (fig_nav_has(&MAIN)) fig_nav_jump(NULL);
    fig_nav_push(&MAIN, FIG_ENTER_PUSH);
    attached = fig_nav_top() == &MAIN;
    if (attached) fig_xiaozhi_start(&XIAOZHI_APP);
}

static bool global_hold(void)
{
    if (fig_dialog_any() || fig_nav_moving()) return false;
    if (fig_nav_top() != &MAIN) on_open();
    if (fig_nav_top() != &MAIN) return false;
    fig_xiaozhi_snapshot(&XIAOZHI_APP, &current);
    if (current.state == FIG_XIAOZHI_SPEAKING || current.state == FIG_XIAOZHI_THINKING)
        fig_xiaozhi_interrupt(&XIAOZHI_APP);
    else if (current.state == FIG_XIAOZHI_ERROR) request_listen();
    else autoListen = current.state == FIG_XIAOZHI_READY || current.state == FIG_XIAOZHI_CONNECTING;
    return true;
}

static bool top_press(void)
{
    fig_xiaozhi_snapshot(&XIAOZHI_APP, &current);
    switch (current.state) {
    case FIG_XIAOZHI_READY:
    case FIG_XIAOZHI_ERROR:
        request_listen();
        return true;
    case FIG_XIAOZHI_LISTENING:
        fig_xiaozhi_stop_listening(&XIAOZHI_APP);
        return true;
    case FIG_XIAOZHI_THINKING:
    case FIG_XIAOZHI_SPEAKING:
        fig_xiaozhi_interrupt(&XIAOZHI_APP);
        return true;
    default:
        return false;
    }
}

static void on_lock(void)
{
    attached = autoListen = false;
    fig_xiaozhi_leave(&XIAOZHI_APP);
}

static void tap(float x, float y)
{
    (void)x;
    (void)y;
    (void)top_press();
}

static const char *edge(int *icon, bool *tonal)
{
    fig_xiaozhi_snapshot(&XIAOZHI_APP, &current);
    *tonal = true;
    *icon = FIG_ICON_NONE;
    switch (current.state) {
    case FIG_XIAOZHI_ACTIVATING:
    case FIG_XIAOZHI_CONNECTING: return NULL;
    case FIG_XIAOZHI_LISTENING: *icon = FIG_ICON_STOP; return fig_tr("Stop");
    case FIG_XIAOZHI_THINKING:
    case FIG_XIAOZHI_SPEAKING: return fig_tr("Interrupt");
    case FIG_XIAOZHI_ERROR: return fig_tr("Retry");
    default: *icon = FIG_ICON_MIC; return fig_tr("Talk");
    }
}

static void edge_tap(void) { (void)top_press(); }

static bool waiting(fig_xiaozhi_state_t state)
{
    return state == FIG_XIAOZHI_CONNECTING || state == FIG_XIAOZHI_ACTIVATING || state == FIG_XIAOZHI_THINKING;
}

// 头像和图标共用球心坐标，聆听和说话时只刷新眼睛或嘴巴。
typedef struct {
    const fig_xf_t *f;
    float a, x, y, k;
    fig_color_t gold, amber, coral, white, ink;
} orb_t;

static orb_t orb(const fig_xf_t *f, float a, float x, float y, float radius)
{
    fig_color_t black = fig_field(FIG_FIELD_NONE)->field;
    fig_color_t amber = fig_theme_for_seed(0xF3AE07)->seed;
    return (orb_t){ f, a, x, y, radius / ORB_R, fig_theme_for_seed(0xFACD35)->seed,
                    amber, fig_theme_for_seed(0xFA674F)->seed, fig_field(FIG_FIELD_LIGHT)->field, black };
}

static void oval(const orb_t *o, float x, float y, float w, float h, fig_color_t color)
{
    const fig_xf_t *f = o->f;
    float k = o->k * f->k;
    fig_gfx_fill_ellipse(FIG_X(f, o->x + x * o->k), FIG_Y(f, o->y + y * o->k), w * k, h * k, color, o->a);  // figos-lint: allow (FIG_X/Y, f->k)
}

static void arc(const orb_t *o, float x, float y, float r, float w, float a0, float a1)
{
    const fig_xf_t *f = o->f;
    float k = o->k * f->k;
    fig_gfx_arc(FIG_X(f, o->x + x * o->k), FIG_Y(f, o->y + y * o->k), r * k, w * k, a0, a1, o->ink, o->a);
}

static void shell(const orb_t *o, bool icon)
{
    oval(o, 0, 0, ORB_R, ORB_R, o->gold);
    if (icon) return;

    // 经线越靠近球缘越密，灯珠从顶部的暖白过渡到底部的琥珀色。
    fig_color_t light = fig_color_mix(o->gold, o->white, 0.55f);
    fig_color_t shade = fig_color_mix(o->amber, o->coral, 0.38f);
    for (int i = -7; i <= 7; i++) {
        float t = i * 0.195f;
        float x = 108 * cosf(t), y = 108 * sinf(t);
        fig_color_t led = fig_color_mix(light, shade, (y + 108) / 216);
        for (int side = -1; side <= 1; side += 2) {
            oval(o, side * x, y, 2.6f, 2.6f, led);
            oval(o, side * x * 0.91f, y * 0.91f, 3.5f, 3.5f, led);
        }
    }
}

static void eyes(const orb_t *o, float dx, float dy)
{
    for (int side = -1; side <= 1; side += 2) {
        float x = 41 * side + dx, y = -12 + dy;
        oval(o, x, y, 17, 28, o->ink);
        oval(o, x - 5, y - 11, 5.5f, 7, o->white);
    }
}

static void face(const orb_t *o, fig_xiaozhi_state_t state, bool icon)
{
    bool curious = state == FIG_XIAOZHI_LISTENING, thinking = waiting(state);
    bool sad = state == FIG_XIAOZHI_ERROR;
    shell(o, icon);
    if (!icon) {
        fig_color_t blush = fig_color_mix(o->amber, o->coral, 0.68f);
        for (int side = -1; side <= 1; side += 2) {
            oval(o, 63 * side, 25, 14, 7, blush);
            if (sad) arc(o, 41 * side, -31, 31, 6, side < 0 ? -2.35f : -1.62f, side < 0 ? -1.52f : -0.79f);
            else if (curious || thinking) arc(o, 41 * side, side < 0 ? -30 : -41, 29, 6, -2.08f, -1.06f);
        }
    }
    if (!curious) eyes(o, thinking ? 6 : 0, thinking ? -7 : 0);
    if (sad) arc(o, 0, 68, 28, 7, -2.35f, -0.79f);
    else if (thinking) arc(o, 6, 29, 24, 7, 0.45f, 1.55f);
    else if (curious) oval(o, 0, 44, 10, 13, o->ink);
    else if (state != FIG_XIAOZHI_SPEAKING) arc(o, 0, 13, 47, 9, 0.46f, 2.68f);
}

static void draw(const fig_xf_t *f, float a)
{
    fig_xiaozhi_snapshot(&XIAOZHI_APP, &current);
    const fig_theme_t *th = fig_theme();
    bool compact = current.state == FIG_XIAOZHI_ACTIVATING || current.state == FIG_XIAOZHI_ERROR;
    orb_t o = orb(f, a, C, compact ? 193 : ORB_Y, compact ? 91 : ORB_R);
    face(&o, current.state, false);
    fig_text_mid(&FIG_TYPE_TITLE_MEDIUM, label(current.state), f, C, 65, th->onSurface, a);
    if (current.state == FIG_XIAOZHI_ERROR) {
        fig_text_mid(&FIG_TYPE_LABEL_SMALL, fig_tr(current.error), f, C, 326, th->onSurface, a);
    } else if (current.state == FIG_XIAOZHI_ACTIVATING) {
        fig_text_mid(&FIG_TYPE_NUMERAL_SMALL, current.activation_code, f, C, 334, th->onSurface, a);
        fig_text_mid(&FIG_TYPE_LABEL_MEDIUM, "xiaozhi.me", f, C, 391, th->onSurfaceVariant, a);
    }
}

static void moving(const fig_xf_t *f, float a)
{
    fig_xiaozhi_snapshot(&XIAOZHI_APP, &current);
    if (waiting(current.state)) {
        fig_loading(f, a, SPARK_X, SPARK_Y, FIG_LOADING_S, false);
        return;
    }
    orb_t o = orb(f, a, C, ORB_Y, ORB_R);
    float t = (float)fig_now();
    if (current.state == FIG_XIAOZHI_LISTENING) {
        eyes(&o, 4 * sinf(t * 2), -4 + 3 * cosf(t * 2));
    } else if (current.state == FIG_XIAOZHI_SPEAKING) {
        float h = 15 + 5 * sinf(t * 16) + 3 * sinf(t * 9);
        oval(&o, 0, 40 + h, 34, h, o.ink);
        oval(&o, 0, 40 + h * 1.48f, 18, h * 0.38f, o.coral);
    }
}

static bool moving_box(int b[4])
{
    fig_xiaozhi_snapshot(&XIAOZHI_APP, &current);
    if (waiting(current.state)) return fig_loading_box(SPARK_X, SPARK_Y, FIG_LOADING_S, b);
    if (current.state == FIG_XIAOZHI_LISTENING) {
        b[0] = C - 64; b[1] = ORB_Y - 49; b[2] = C + 64; b[3] = ORB_Y + 17;
        return true;
    }
    if (current.state == FIG_XIAOZHI_SPEAKING) {
        b[0] = C - 37; b[1] = ORB_Y + 37; b[2] = C + 37; b[3] = ORB_Y + 88;
        return true;
    }
    return false;
}

static const fig_screen_t MAIN = {
    .name = "xiaozhi", .app = &XIAOZHI_APP, .draw = draw, .tap = tap,
    .top_press = top_press, .edge_action = edge, .edge_tap = edge_tap,
    .draw_moving = moving, .moving_box = moving_box,
};

static void draw_icon(const fig_xf_t *f, float a, float cx, float cy, float size)
{
    orb_t o = orb(f, a, cx, cy, size * 0.5f);
    face(&o, FIG_XIAOZHI_READY, true);
}

const fig_app_t XIAOZHI_APP = {
    .id = "xiaozhi", .name = "Xiaozhi", .icon = FIG_ICON_MIC, .draw_icon = draw_icon, .seed = 0xFACD35,
    .needs = FIG_HW_MIC | FIG_HW_SPEAKER,
    .on_open = on_open, .on_frame = app_frame, .on_global_hold = global_hold, .on_lock = on_lock,
};
