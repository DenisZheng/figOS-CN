// figOS-CN：蓝牙设置和快捷面板共用的状态与图标。
#pragma once
#include "bluetooth.h"
#ifdef FIG_BLUETOOTH
#include "fig_nav.h"
extern const fig_screen_t FIG_SCREEN_BLUETOOTH, FIG_SCREEN_BT_DEVICE;
const char *bt_label(bt_status_t status);
void bt_symbol(const fig_xf_t *f, float a, float cx, float cy, float size, fig_color_t c);
void bt_avatar(const fig_xf_t *f, float a, float cx, float cy, float size, void *ctx);
#endif
