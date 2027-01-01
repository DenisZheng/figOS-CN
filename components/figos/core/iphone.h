// figOS-CN：手机绑定独立于电脑 Link。只有设置页能发起配对和解除绑定。
#pragma once
#include <stdbool.h>
#if !defined(HOST) && !defined(IPHONE_TEST)
#include "sdkconfig.h"
#endif
#if defined(CONFIG_BT_NIMBLE_ENABLED) || defined(IPHONE_TEST) || (defined(HOST) && (!defined(FIG_W) || FIG_W == 466))
#define FIG_IPHONE 1

typedef enum {
    PHONE_OFF, PHONE_STARTING, PHONE_PAIR, PHONE_RECONNECT, PHONE_CONNECTING,
    PHONE_SHARE, PHONE_READY, PHONE_STOPPING, PHONE_FAILED, PHONE_STORAGE, PHONE_RESTART
} phone_phase_t;
typedef struct { phone_phase_t phase; bool paired, enabled; } phone_status_t;

void iphone_init(void);
phone_status_t iphone_status(void);
void iphone_enable(bool enabled);
void iphone_forget(void);
void iphone_frame(bool screen_on, bool in_settings);
#endif
