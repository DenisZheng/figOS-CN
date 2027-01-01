// 模拟器只演示设置页。协议与存储在 ancs/replay.c 直接运行固件回调。
#include "iphone.h"
#ifdef FIG_IPHONE
#include <string.h>
#include "figos.h"

static phone_status_t phone;
static double until;

static void simulate(const char *action, const char *rest)
{
    if (!action || rest || !phone.enabled) return;
    if (!strcmp(action, "share")) phone = (phone_status_t){ PHONE_SHARE, true, true };
    if (!strcmp(action, "ready")) phone = (phone_status_t){ PHONE_READY, true, true };
}

void iphone_init(void) { fig_console_add("ancs", simulate); }
phone_status_t iphone_status(void) { return phone; }
void iphone_enable(bool on)
{
    phone.enabled = on;
    phone.phase = !on ? PHONE_OFF : phone.paired ? PHONE_RECONNECT : PHONE_PAIR;
    until = fig_now() + 120;
}
void iphone_forget(void) { phone = (phone_status_t){0}; }
void iphone_frame(bool on, bool in_settings)
{
    if (phone.phase == PHONE_PAIR && (!on || !in_settings || fig_now() >= until)) iphone_enable(false);
}
#endif
