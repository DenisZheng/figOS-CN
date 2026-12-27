#include "location.h"
#include "weather.h"
#include "cities.h"
#include "cJSON.h"
#include <math.h>
#include <stdio.h>
#include <string.h>

#define REGION_COUNT ((int)(sizeof regions / sizeof regions[0]))

// 只有地点词表中的名称才走翻译，避免把用户通过串口设置的名字当作界面文案。
const char *weather_place_label(const char *name)
{
    if (fig_language() == FIG_LANG_EN) return name;
    if (!strcmp(name, "Custom")) return fig_tr("Custom");
    for (int i = 0; i < fig_place_count(); i++)
        if (!strcmp(name, fig_place_at(i)->name)) return fig_tr(name);
    for (int i = 0; i < REGION_COUNT; i++)
        for (const fig_place_t *p = regions[i].cities; p->name[0]; p++)
            if (!strcmp(name, p->name)) return fig_tr(name);
    return name;
}

static bool automatic, online, lookupFailed;
static int lookup = -1, revision;
static double retryAt;

static void cancel_lookup(void)
{
    if (lookup >= 0) fig_http_cancel(lookup);
    lookup = -1;
    lookupFailed = false;
    revision++;
}

static bool set_mode(bool on)
{
    if (automatic == on) return true;
    if (!fig_settings_set(&WEATHER_APP, "wx.auto", on ? "1" : "0")) {
        revision++;
        fig_confirm_show(false, fig_tr("Couldn't save location"), &WEATHER_APP);
        return false;
    }
    cancel_lookup();
    automatic = on;
    retryAt = 0;
    return true;
}

static bool choose(const fig_place_t *p)
{
    // 先取消旧请求，手选之后到达的定位结果不能再替换位置。
    if (!set_mode(false)) return false;
    fig_place_set(p);
    revision++;
    return true;
}

static void lookup_result(const fig_http_result_t *r, void *ctx)
{
    if (r->id != lookup || !automatic) return;
    lookup = -1;
    revision++;
    const cJSON *j = r->json;
    const cJSON *city = cJSON_GetObjectItem(j, "city");
    const cJSON *lat = cJSON_GetObjectItem(j, "latitude");
    const cJSON *lon = cJSON_GetObjectItem(j, "longitude");
    fig_place_t p;
    if (r->status != 200 || !cJSON_IsTrue(cJSON_GetObjectItem(j, "success")) ||
        !cJSON_IsNumber(lat) || !isfinite(lat->valuedouble) || fabs(lat->valuedouble) > 90 ||
        !cJSON_IsNumber(lon) || !isfinite(lon->valuedouble) || fabs(lon->valuedouble) > 180 ||
        !cJSON_IsString(city) || !city->valuestring[0] || strlen(city->valuestring) >= sizeof p.name ||
        strpbrk(city->valuestring, "\r\n\t")) {
        lookupFailed = true;
        retryAt = fig_now() + 600;
        return;
    }
    lookupFailed = false;
    p.lat = (float)lat->valuedouble;
    p.lon = (float)lon->valuedouble;
    snprintf(p.name, sizeof p.name, "%s", city->valuestring);
    fig_place_t old;
    fig_place_get(&old);
    if (strcmp(old.name, p.name) || fabsf(old.lat - p.lat) > 0.00005f || fabsf(old.lon - p.lon) > 0.00005f)
        fig_place_set(&p);
}

void weather_location_start(void)
{
    char flag[4];
    automatic = fig_settings_get(&WEATHER_APP, "wx.auto", flag, sizeof flag) && !strcmp(flag, "1");
}

void weather_location_step(void)
{
    bool up = fig_http_online();
    if (online != up) {
        online = up;
        cancel_lookup();
        retryAt = 0;
    }
    // 只在开启、重新联网或上次失败时查询，天气本身的定期刷新不触发定位。
    if (!automatic || !online || lookup >= 0 || retryAt < 0 || fig_now() < retryAt) return;
    lookup = fig_http_get("https://ipwho.is/?fields=success,city,latitude,longitude", 10000, lookup_result, NULL);
    lookupFailed = lookup < 0;
    retryAt = lookupFailed ? fig_now() + 60 : -1;
    revision++;
}

// 省份菜单只展开当前一组城市，避免超过圆屏列表的行数上限。
static const fig_screen_t CITIES;
static int region;
static fig_list_t *list;
static int region_count(void) { return REGION_COUNT; }
static void region_item(int i, fig_menu_item_t *o)
{
    o->kind = FIG_MENU_ACTION;
    o->label = fig_tr(regions[i].name);
}
static void region_pick(int i)
{
    region = i;
    if (!regions[i].cities[1].name[0]) { choose(regions[i].cities); return; }
    if (!list) list = fig_list_alloc();
    if (!list) { fig_confirm_show(false, fig_tr("Not enough memory"), &WEATHER_APP); return; }
    fig_nav_push(&CITIES, FIG_ENTER_PUSH);
}
static const fig_menu_t REGIONS = { .app = &WEATHER_APP, .title = "China cities",
    .count = region_count, .item = region_item, .pick = region_pick };

static fig_button_t city_button(int i)
{
    const fig_place_t *p = &regions[region].cities[i - 1];
    fig_place_t here;
    fig_place_get(&here);
    bool active = !automatic && !strcmp(here.name, p->name);
    return (fig_button_t){ .icon = -1, .label = fig_tr(p->name), .kind = active ? FIG_BTN_TONAL : FIG_BTN_CONTAINER,
                           .trailing = active ? FIG_TRAIL_RADIO_ON : FIG_TRAIL_RADIO_OFF };
}
static void city_row(fig_list_t *l, int i, const fig_xf_t *f, float a, float w, float h, float r, bool pressed)
{
    if (!i) { fig_list_header(f, a, fig_tr(regions[region].name), w / 2, 32); return; }
    fig_button_t button = city_button(i);
    fig_button_draw(f, a, &button, 0, 0, w, h, r, 1, pressed);
}
static void cities_enter(void)
{
    list->draw = city_row;
    list->n = 1;
    list->w[0] = FIG_LIST_HEADER_W; list->h[0] = FIG_LIST_HEADER_H;
    for (const fig_place_t *p = regions[region].cities; p->name[0] && list->n < FIG_LIST_MAX; p++) {
        int i = list->n++;
        fig_button_t b = city_button(i);
        list->w[i] = FIG_ROW_W; list->h[i] = (int16_t)fig_button_height(&b, FIG_ROW_W); list->r0[i] = FIG_RADIUS_L;
    }
    fig_list_reset(list, FIG_LIST_PAD_TOP, FIG_LIST_PAD_BOTTOM, false);
}
static void cities_step(float dt) { fig_list_step(list, dt); }
static void cities_draw(const fig_xf_t *f, float a) { fig_list_draw(list, f, a); }
static void cities_press(float x, float y, bool down) { fig_list_press(list, x, y, down); }
static bool cities_drag(int p, int axis, float dx, float dy, float v) { return fig_list_drag(list, p, axis, dy); }
static void cities_tap(float x, float y)
{
    int i = fig_list_hit(list, x, y);
    if (i > 0 && choose(&regions[region].cities[i - 1])) { fig_sfx(FIG_SFX_CLICK); fig_nav_back(); }
}
static const fig_screen_t CITIES = { .name = "weather cities", .app = &WEATHER_APP, .enter = cities_enter,
    .step = cities_step, .draw = cities_draw, .press = cities_press, .drag = cities_drag, .tap = cities_tap };

// 左轮选有符号的整数，右轮选百分位。负零单独占一行，允许输入 -0.01 到 -0.99。
static fig_wheels_t wheels;
static int degrees, fraction, limit;
static float latitude;
static void coord_label(int side, int k, char *out, int n, void *ctx)
{
    if (side) snprintf(out, n, ".%02d", k);
    else if (k <= limit) snprintf(out, n, "-%d", limit - k);
    else snprintf(out, n, "%d", k - limit - 1);
}
static void coord_begin(int max, float value)
{
    limit = max;
    int v = isfinite(value) && fabsf(value) <= max ? (int)lroundf(fabsf(value) * 100) : 0;
    degrees = value < 0 ? max - v / 100 : max + 1 + v / 100;
    fraction = v % 100;
    wheels = (fig_wheels_t){ .w = { { .n = max * 2 + 2, .value = &degrees },
                                    { .n = 100, .cyclic = true, .value = &fraction } },
                              .label = coord_label };
    fig_wheels_init(&wheels);
}
static void coord_enter(void) { fig_place_t p; fig_place_get(&p); coord_begin(90, p.lat); }
static void coord_step(float dt) { fig_wheels_step(&wheels, dt); }
static void coord_draw(const fig_xf_t *f, float a)
{
    const char *title = limit == 90 ? fig_tr("Latitude") : fig_tr("Longitude");
    fig_text_c(&FIG_TYPE_TITLE_MEDIUM, title, f, FIG_REF_C, 60, fig_theme()->onSurface, a);
}
// 沿用双滚轮的触摸、惯性和旋钮逻辑，只绘制中间三行，避免每次点按都刷新整块圆屏。
static void coord_moving(const fig_xf_t *f, float a)
{
    const fig_theme_t *th = fig_theme();
    for (int side = 0; side < 2; side++) {
        float pos = fig_wheels_pos(&wheels, side);
        float x = FIG_REF_C + (side ? 74 : -74);
        for (int k = (int)floorf(pos) - 1; k <= (int)floorf(pos) + 2; k++) {
            if (!side && (k < 0 || k >= wheels.w[0].n)) continue;
            float d = k - pos, dist = fabsf(d);
            if (dist >= 1.5f) continue;
            char value[12];
            coord_label(side, side ? (k % 100 + 100) % 100 : k, value, sizeof value, NULL);
            const fig_text_style_t *st = dist < 0.5f ? &FIG_TYPE_NUMERAL_EXTRA_SMALL : &FIG_TYPE_TITLE_MEDIUM;
            fig_text_mid(st, value, f, x, FIG_REF_C + d * 70,
                         dist < 0.5f ? th->primary : th->onSurfaceVariant, a * fminf(1, 1.5f - dist));
        }
    }
}
static bool coord_box(int b[4])
{
    bool left = wheels.w[0].st.mv, right = wheels.w[1].st.mv;
    if (!left && !right) return false;
    b[0] = left ? 86 : 234; b[2] = right ? 380 : 232;
    b[1] = 106; b[3] = 360;
    return true;
}
static void coord_press(float x, float y, bool down) { fig_wheels_press(&wheels, x, y, down); }
static void coord_tap(float x, float y) { fig_wheels_tap(&wheels, x, y); }
static bool coord_drag(int p, int axis, float dx, float dy, float v) { return fig_wheels_drag(&wheels, p, axis, dx, dy, v); }
static const char *coord_edge(int *icon, bool *tonal) { return limit == 90 ? fig_tr("Next") : fig_tr("Save"); }
static void coord_commit(void)
{
    float value = degrees <= limit ? degrees - limit - fraction / 100.f : degrees - limit - 1 + fraction / 100.f;
    if (fabsf(value) > limit) { fig_confirm_show(false, fig_tr("Out of range"), &WEATHER_APP); return; }
    if (limit == 90) {
        latitude = value;
        fig_place_t p; fig_place_get(&p);
        coord_begin(180, p.lon);
        return;
    }
    fig_place_t p = { .name = "Custom", .lat = latitude, .lon = value };
    if (choose(&p)) fig_nav_back();
}
static const fig_screen_t COORDS = { .name = "weather coordinates", .app = &WEATHER_APP, .enter = coord_enter,
    .step = coord_step, .draw = coord_draw, .draw_moving = coord_moving, .moving_box = coord_box,
    .press = coord_press, .tap = coord_tap, .drag = coord_drag, .edge_action = coord_edge, .edge_tap = coord_commit };

enum { AUTO, CHINA, COORD, WORLD };
static int menu_count(void) { return WORLD + fig_place_count(); }
static int menu_version(void) { return revision + fig_place_version(); }
static void menu_item(int i, fig_menu_item_t *o)
{
    if (i == AUTO) {
        o->kind = FIG_MENU_SWITCH; o->label = fig_tr("Auto location"); o->on = automatic;
        o->sub = !automatic ? fig_tr("By IP via ipwho.is") : !online ? fig_tr("No Wi-Fi") :
                 lookup >= 0 ? fig_tr("Locating…") : lookupFailed ? fig_tr("Failed, keeping location") : fig_tr("By IP via ipwho.is");
    } else if (i == CHINA) {
        o->kind = FIG_MENU_SUBMENU; o->icon = FIG_ICON_LOCATION;
        o->label = fig_tr("China cities"); o->submenu = &REGIONS;
    } else if (i == COORD) {
        o->kind = FIG_MENU_ACTION; o->icon = FIG_ICON_EDIT; o->label = fig_tr("Coordinates");
        static char coords[32];
        fig_place_t p; fig_place_get(&p);
        snprintf(coords, sizeof coords, "%.4f, %.4f", p.lat, p.lon);
        o->sub = coords;
    } else {
        o->icon = FIG_ICON_LOCATION;
        o->label = fig_tr(fig_place_at(i - WORLD)->name);
        o->checked = !automatic && fig_place_index() == i - WORLD;
    }
}
static void menu_pick(int i)
{
    if (i == AUTO) set_mode(!automatic);
    else if (i == COORD) fig_nav_push(&COORDS, FIG_ENTER_PUSH);
    else if (i >= WORLD) choose(fig_place_at(i - WORLD));
}
const fig_menu_t WEATHER_PLACES = { .app = &WEATHER_APP, .title = "Places", .count = menu_count,
    .item = menu_item, .pick = menu_pick, .version = menu_version, .settings_menu = &WEATHER_SETTINGS };
