// 电脑负责聚合会话，怀表只显示选中主机的最新快照。
#include "agentlamp.h"
#include "cJSON.h"
#include "esp_heap_caps.h"
#include "esp_log.h"
#include <math.h>
#include <stdio.h>
#include <string.h>

#define C FIG_REF_C
#define LINK_CY 120
#define AGENT_Y 45
#define PAN_Y 206
#define GRIP_Y 390

typedef enum { IDLE, WORKING, WAITING, DONE, FAILED } state_t;
static const fig_screen_t MAIN;
static struct {
    fig_link_status_t link;
    double checked, requested, started;
    int request, seq, count;
    state_t state;
    char agent[97];  // 电脑端最多发送 24 个 Unicode 字符
} *lamp;

static const char *label(void)
{
    switch (lamp->state) {
    case WORKING: return fig_tr("Working");
    case WAITING: return fig_tr("Waiting");
    case DONE: return fig_tr("Completed");
    case FAILED: return fig_tr("Error");
    default: return fig_tr("No tasks");
    }
}

static bool connected(void) { return lamp && lamp->link.state == FIG_LINK_ST_CONNECTED; }

static void refresh_link(void)
{
    if (!lamp) return;
    uint32_t old = lamp->link.host;
    lamp->checked = fig_now();
    fig_link_status(&AGENTLAMP_APP, 0, &lamp->link);
    if (!connected() || old != lamp->link.host) {
        if (lamp->request) fig_link_cancel(lamp->request);
        lamp->request = 0;
        lamp->requested = -5;
        lamp->seq = -1;
        lamp->state = IDLE;
    }
}

static void receive(const fig_link_msg_t *msg, bool sound)
{
    if (!connected() || msg->host != lamp->link.host) return;
    cJSON *root = fig_link_json(msg);
    if (!root) return;
    const cJSON *st = cJSON_GetObjectItemCaseSensitive(root, "state");
    const cJSON *seq = cJSON_GetObjectItemCaseSensitive(root, "seq");
    const cJSON *agent = cJSON_GetObjectItemCaseSensitive(root, "agent");
    const cJSON *active = cJSON_GetObjectItemCaseSensitive(root, "active");
    const cJSON *elapsed = cJSON_GetObjectItemCaseSensitive(root, "elapsed");
    static const char *const names[] = { "idle", "working", "waiting", "done", "error" };
    if (cJSON_IsString(st) && cJSON_IsNumber(seq) && seq->valueint > lamp->seq &&
        cJSON_IsString(agent) && strlen(agent->valuestring) < sizeof lamp->agent &&
        cJSON_IsNumber(active) && active->valueint >= 0) {
        for (int i = IDLE; i <= FAILED; i++) {
            if (strcmp(st->valuestring, names[i])) continue;
            bool changed = lamp->state != (state_t)i;
            lamp->state = (state_t)i;
            lamp->seq = seq->valueint;
            lamp->count = active->valueint;
            strcpy(lamp->agent, agent->valuestring);
            lamp->started = fig_now() - (cJSON_IsNumber(elapsed) && elapsed->valueint > 0 ? elapsed->valueint : 0);
            if (sound && changed && i >= WAITING) {
                if (fig_nav_top() != &MAIN || fig_locked())
                    fig_notify(&AGENTLAMP_APP, lamp->agent, label(), NULL, NULL);
                else fig_sfx(i == WAITING ? FIG_SFX_NOTIFY : i == DONE ? FIG_SFX_SUCCESS : FIG_SFX_FAILURE);
            }
            break;
        }
    }
    cJSON_Delete(root);
}

static void on_link(const fig_link_event_t *ev, void *ctx)
{
    (void)ctx;
    if (ev->kind == FIG_LINK_EV_REACH || ev->kind == FIG_LINK_EV_GRANTS) refresh_link();
    if (ev->kind == FIG_LINK_EV_MESSAGE && !strcmp(ev->msg->path, "state")) receive(ev->msg, true);
}

static void reply(int status, const fig_link_msg_t *msg, void *ctx)
{
    (void)ctx;
    lamp->request = 0;
    if (status == FIG_OK && msg) receive(msg, false);
}

static void request(bool ack)
{
    char body[32];
    int n = snprintf(body, sizeof body, "{\"seq\":%d}", lamp->seq);
    fig_link_req_t opt = { .host = lamp->link.host, .timeout_ms = 4000 };
    lamp->requested = fig_now();
    int id = fig_link_request(&AGENTLAMP_APP, ack ? "ack" : "state", body, n, &opt, reply, NULL);
    if (id > 0) lamp->request = id;
    else ESP_LOGW("agentlamp", "Link: %s", fig_err_str(id));
}

static void step(float dt)
{
    (void)dt;
    if (!lamp) return;
    double now = fig_now();
    if (!connected() && now - lamp->checked >= 0.25) refresh_link();
    // 偶尔重读一次，恢复漏掉的推送。超时只重读，不自动重发确认。
    if (connected() && !lamp->request && now - lamp->requested >= (lamp->seq < 0 ? 5 : 30)) request(false);
}

static void tap(float x, float y)
{
    (void)x; (void)y;
    if (!connected() || (lamp->state != DONE && lamp->state != FAILED)) return;
    // 等电脑回传新状态再熄灯。黄灯只能在电脑上处理，不代替授权。
    if (lamp->request) fig_link_cancel(lamp->request);
    lamp->request = 0;
    request(true);
    fig_sfx(FIG_SFX_CLICK);
}

// 平底锅的位置不变，锅柄沿用任务灯的颜色，锅里的动作表示当前阶段。
typedef struct {
    const fig_xf_t *f;
    float a;
    fig_color_t rim, well, white, gold, color;
} pan_t;

static pan_t palette(const fig_xf_t *f, float a)
{
    const fig_theme_t *th = fig_theme();
    fig_color_t gold = fig_theme_for_seed(0xFACD35)->seed;
    fig_color_t red = fig_color_dim(fig_color_mix(th->seed, th->vivid, 0.45f), 0.9f);
    const fig_color_t colors[] = { th->surfaceContainer, red, gold, th->success, fig_theme_for_seed(0xFA674F)->seed };
    return (pan_t){ f, a, th->surfaceContainer, fig_color_mix(th->surfaceContainerHigh, th->outlineVariant, 0.23f),
                    fig_field(FIG_FIELD_LIGHT)->field, gold, colors[lamp->state] };
}

static void stroke(const pan_t *p, float x, float y, float u, float v, float w, fig_color_t color)
{
    const fig_xf_t *f = p->f;
    fig_gfx_line(FIG_X(f, x), FIG_Y(f, y), FIG_X(f, u), FIG_Y(f, v), w * f->k, color, p->a); // figos-lint: allow (FIG_X/Y, f->k)
}

static void pan(const pan_t *p)
{
    const fig_xf_t *f = p->f;
    float a = p->a;
    fig_circle(f, C, C, C, fig_field(FIG_FIELD_PAD)->field, a);
    fig_rrect(f, C - 21, 307, 42, 122, FIG_RADIUS_FULL(42), p->rim, a);
    fig_circle(f, C, PAN_Y, 130, p->rim, a);
    fig_circle(f, C, PAN_Y, 103, p->well, a);
    if (lamp->state != IDLE) {
        fig_rrect(f, C - 25, 348, 50, 86, FIG_RADIUS_FULL(50), p->color, a);
        int icon = lamp->state == WORKING ? FIG_ICON_TIMER : lamp->state == WAITING ? FIG_ICON_LAPTOP :
                   lamp->state == DONE ? FIG_ICON_CHECK : FIG_ICON_CLOSE;
        fig_icon(f, icon, C, GRIP_Y, FIG_ICON_SIZE_M, p->rim, a);
    }
}

static void egg(const pan_t *p, float x, float y)
{
    bool burnt = lamp->state == FAILED;
    fig_color_t white = burnt ? fig_field(FIG_FIELD_PAD)->onSurfaceVariant : p->white;
    fig_color_t yolk = burnt ? fig_theme_for_seed(0xD97757)->seed : fig_color_mix(p->gold, p->white, 0.23f);
    const fig_xf_t *f = p->f;
    float a = p->a;
    // 几块相交的圆组成不规则蛋白，避免在小屏上逐帧栅格化复杂轮廓。
    fig_circle(f, x + 4, y, 53, white, a);
    fig_circle(f, x - 34, y - 18, 22, white, a);
    fig_circle(f, x - 31, y + 17, 24, white, a);
    fig_circle(f, x - 2, y + 37, 25, white, a);
    fig_circle(f, x, y, 33, yolk, a);
    if (burnt) {
        fig_color_t charred = fig_field(FIG_FIELD_NONE)->field;
        fig_circle(f, x + 29, y - 20, 10, charred, a);
        fig_circle(f, x + 13, y - 31, 4, charred, a);
        fig_circle(f, x - 33, y + 19, 7, charred, a);
        fig_circle(f, x - 20, y + 35, 4, charred, a);
    }
}

static void spatula(const pan_t *p)
{
    fig_color_t steel = fig_theme()->onSurfaceVariant;
    stroke(p, 250, 231, 345, 308, FIG_STROKE_INDICATOR, steel);
    stroke(p, 335, 300, 395, 349, FIG_STROKE_RING_L, p->color);
    for (int i = -1; i <= 1; i++)
        stroke(p, 216 + 16 * i, 201 - 19 * i, 266 + 16 * i, 242 - 19 * i, FIG_STROKE_RING, steel);
    stroke(p, 246, 259, 282, 215, FIG_STROKE_RING_L, steel);
}

static void agent_name(const fig_xf_t *f, float a)
{
    const fig_theme_t *th = fig_theme();
    const fig_text_style_t *name = &FIG_TYPE_TITLE_MEDIUM, *small = &FIG_TYPE_LABEL_SMALL;
    char extra[16];
    float badge = 0;
    if (lamp->count > 1) {
        snprintf(extra, sizeof extra, "+%d", lamp->count - 1);
        badge = fig_text_width(small, extra) + 2 * FIG_PAD_CHIP;
    }
    float tail = badge ? badge + FIG_SPACE_S : 0;
    if (fig_text_width(name, lamp->agent) + tail > 208) name = &FIG_TYPE_TITLE_SMALL;
    float w = fminf(fig_text_width(name, lamp->agent) + FIG_SPACE_XXS, 208 - tail);
    float x = C - (w + tail) / 2;
    const fig_text_layer_t *line = fig_text_layer(name, lamp->agent, w, 1, FIG_TEXT_CENTER);
    if (line) fig_layer(line, f, x, AGENT_Y - name->line / 2, th->surfaceContainer, a);
    if (badge) {
        float right = x + w + tail, h = FIG_SPACE_XL;
        fig_rrect(f, right - badge, AGENT_Y - h / 2, badge, h, FIG_RADIUS_FULL(h), th->surfaceContainerHigh, a);
        fig_text_mid(small, extra, f, right - badge / 2, AGENT_Y, th->onSurface, a);
    }
}

static void garnish(const pan_t *p)
{
    fig_color_t green = fig_theme()->successContainer;
    stroke(p, 197, 181, 202, 189, 6, green);
    stroke(p, 245, 166, 254, 163, 6, green);
    stroke(p, 269, 211, 276, 218, 6, green);
    stroke(p, 206, 237, 213, 233, 6, green);
    stroke(p, 241, 245, 238, 254, 6, green);
}

static void draw(const fig_xf_t *f, float a)
{
    if (!lamp) return;
    if (!connected()) { fig_link_status_draw(f, a, &lamp->link, LINK_CY); return; }
    const fig_theme_t *th = fig_theme();
    // 首条状态到达前沿用 Link 的加载布局，避免短暂闪出一张空表盘。
    if (lamp->seq < 0) {
        fig_text_mid(&FIG_TYPE_TITLE_MEDIUM, fig_tr("Connecting"), f, C, 212, th->onSurface, a);
        return;
    }
    pan_t p = palette(f, a);
    pan(&p);
    if (lamp->state == IDLE) return;
    agent_name(f, a);
    if (lamp->state == WORKING) return;
    if (lamp->state == WAITING) {
        spatula(&p);
        egg(&p, 210, 187);
    } else {
        egg(&p, C, PAN_Y);
        if (lamp->state == DONE) garnish(&p);
    }
}

static void sparkle(const pan_t *p, float x, float y, float r)
{
    stroke(p, x, y - r, x, y + r, FIG_STROKE_MARK, p->gold);
    stroke(p, x - r * 0.76f, y, x + r * 0.76f, y, FIG_STROKE_MARK, p->gold);
    fig_circle(p->f, x, y, r / 2, p->gold, p->a);
}

static void moving(const fig_xf_t *f, float a)
{
    if (!lamp) return;
    if (!connected()) { fig_link_status_moving(f, a, &lamp->link, LINK_CY); return; }
    if (lamp->seq < 0) { fig_loading(f, a, C, LINK_CY, FIG_ICON_SIZE_XL, true); return; }
    pan_t p = palette(f, a);
    float fps = lamp->state == WORKING ? 8 : 12;
    float t = floorf(fmodf((float)fig_now(), 12) * fps) / fps;
    float phase = t * FIG_PI * 4 / 3;
    switch (lamp->state) {
    case WORKING: {
        // 把计时也放进局部刷新区，秒数变化就不必重画整张底色。
        int sec = (int)fmin(fig_now() - lamp->started, 359999);
        char timer[24];
        if (sec >= 3600) snprintf(timer, sizeof timer, "%d:%02d:%02d", sec / 3600, sec / 60 % 60, sec % 60);
        else snprintf(timer, sizeof timer, "%02d:%02d", sec / 60, sec % 60);
        fig_text_mid(sec >= 3600 ? &FIG_TYPE_LABEL_SMALL : &FIG_TYPE_TITLE_MEDIUM, timer, f, C, 275, p.white, a);
        // 油泡从蛋白两侧冒出来，破开后再出现。
        for (int i = 0; i < 2; i++) {
            float u = fmodf(t / 0.75f + i * 0.5f, 1);
            float x = i ? 300 : 166, y = (i ? 189 : 232) - 31 * u;
            fig_circle(f, x, y, 2 + 5 * u, p.gold, a);
            if (u > 0.4f) fig_circle(f, x, y, 5 * u, p.well, a);
        }
        egg(&p, C + 17 * sinf(phase), 182 + 7 * cosf(phase));
        break;
    }
    case WAITING: {
        float y = 156 + 6 * sinf(phase);
        fig_gfx_arc(FIG_X(f, 291), FIG_Y(f, y), 12 * f->k, FIG_STROKE_TRACK * f->k,
                    FIG_PI, FIG_PI * 2.48f, p.gold, a);
        stroke(&p, 291, y + 12, 291, y + 18, FIG_STROKE_TRACK, p.gold);
        fig_circle(f, 291, y + 31, 5, p.gold, a);
        break;
    }
    case DONE:
        sparkle(&p, 287, 149, 10 + 4 * sinf(phase));
        sparkle(&p, 303, 169, 6 - 3 * sinf(phase));
        break;
    case FAILED:
        for (int i = 0; i < 3; i++) {
            float u = fmodf(t / 1.5f + i / 3.0f, 1);
            fig_circle(f, 211 + 10 * sinf(2 * FIG_PI * u), 177 - 74 * u, 8 + 10 * u, p.white, a * (1 - u));
        }
        if (fmodf(t, 0.5f) >= 0.25f)
            fig_rrect(f, C - 25, 348, 50, 86, FIG_RADIUS_FULL(50), p.rim, a * FIG_STATE_DISABLED);
        break;
    default: break;
    }
}

static int boxes(int b[][4], int max)
{
    if (!lamp || max < 1) return 0;
    if (!connected()) return fig_link_status_box(&lamp->link, LINK_CY, b[0]);
    if (lamp->seq < 0) return fig_loading_box(C, LINK_CY, FIG_ICON_SIZE_XL, b[0]);
    if (lamp->state == IDLE) return 0;
    static const int bounds[][2][4] = {
        [WORKING] = {{157, 120, 309, 298}},
        [WAITING] = {{272, 132, 310, 201}},
        [DONE] = {{268, 129, 317, 182}},
        [FAILED] = {{182, 83, 241, 190}, {207, 347, 260, 435}},
    };
    int n = lamp->state == FAILED ? 2 : 1;
    if (n > max) return 0;
    memcpy(b, bounds[lamp->state], n * sizeof *b);
    return n;
}

static const char *edge(int *icon, bool *tonal)
{
    (void)icon;
    *tonal = true;
    return lamp ? fig_tr(lamp->link.action) : NULL;
}
static void edge_tap(void) { fig_link_status_act(&AGENTLAMP_APP, &lamp->link, NULL, NULL); }
static const fig_screen_t MAIN = {
    .name = "agentlamp", .app = &AGENTLAMP_APP, .enter = refresh_link, .step = step, .draw = draw,
    .tap = tap, .edge_action = edge, .edge_tap = edge_tap, .draw_moving = moving, .moving_boxes = boxes,
};

static void open_lamp(void)
{
    if (fig_nav_has(&MAIN)) fig_nav_jump(NULL);
    fig_nav_push(&MAIN, FIG_ENTER_PUSH);
}
static void frame(float dt)
{
    (void)dt;
    bool live = connected() && fig_nav_top() == &MAIN;
    if (live && lamp->state == DONE) fig_screen_keep_until_ack(&AGENTLAMP_APP);
    else fig_screen_keep_on(&AGENTLAMP_APP, live && lamp->state != IDLE);
}
static void start(void)
{
    lamp = heap_caps_calloc(1, sizeof *lamp, MALLOC_CAP_SPIRAM);
    if (!lamp) { ESP_LOGE("agentlamp", "PSRAM 不足"); return; }
    lamp->seq = -1;
    fig_err_t err = fig_link_register(&AGENTLAMP_APP, &(fig_link_app_t){ .on_event = on_link, .version = 1 });
    if (err != FIG_OK) ESP_LOGE("agentlamp", "Link: %s", fig_err_str(err));
}
// 启动器与通知图标：与主界面一致的平底锅煎蛋，按 size 等比缩放。
static void draw_app_icon(const fig_xf_t *f, float a, float cx, float cy, float size)
{
    float s = size / 118.0f;
    const fig_theme_t *th = fig_theme();
    fig_color_t pad = fig_field(FIG_FIELD_PAD)->field;
    fig_color_t rim = th->surfaceContainer;
    fig_color_t well = fig_color_mix(th->surfaceContainerHigh, th->outlineVariant, 0.23f);
    fig_color_t white = fig_field(FIG_FIELD_LIGHT)->field;
    fig_color_t yolk = fig_color_mix(fig_theme_for_seed(0xFACD35)->seed, white, 0.16f);
    fig_color_t accent = fig_color_dim(fig_color_mix(th->seed, th->vivid, 0.45f), 0.9f);

    // 暖米白底盘
    fig_circle(f, cx, cy, size * 0.5f, pad, a);
    // 朝下的锅柄 + 红色握把点缀
    float py = cy - 9.0f * s;
    float hw = 13.0f * s, hh = 34.0f * s;
    fig_rrect(f, cx - hw * 0.5f, py + 24.0f * s, hw, hh, FIG_RADIUS_FULL(hw), rim, a);
    float gw = 15.0f * s, gh = 20.0f * s;
    fig_rrect(f, cx - gw * 0.5f, py + 38.0f * s, gw, gh, FIG_RADIUS_FULL(gw), accent, a);
    // 平底锅外圈与锅底
    fig_circle(f, cx, py, 36.0f * s, rim, a);
    fig_circle(f, cx, py, 28.5f * s, well, a);
    // 锅里的荷包蛋（与主界面同款多圆蛋白 + 蛋黄）
    float ex = cx + 1.0f * s, ey = py;
    fig_circle(f, ex + 1.0f * s, ey, 16.0f * s, white, a);
    fig_circle(f, ex - 10.5f * s, ey - 5.5f * s, 6.8f * s, white, a);
    fig_circle(f, ex - 9.5f * s, ey + 5.2f * s, 7.2f * s, white, a);
    fig_circle(f, ex - 0.5f * s, ey + 11.2f * s, 7.5f * s, white, a);
    fig_circle(f, ex, ey, 10.0f * s, yolk, a);
}

const fig_app_t AGENTLAMP_APP = {
    .id = "agentlamp", .name = "Agent Lamp", .icon = FIG_ICON_LIGHTBULB, .draw_icon = draw_app_icon, .seed = 0xE52B3F,
    .on_start = start, .on_frame = frame, .on_open = open_lamp,
};
