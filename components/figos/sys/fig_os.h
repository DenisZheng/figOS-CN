// figOS-CN 修改：简体中文和英文界面。
// The OS's own headers, for the OS's sources and for a product built with figOS that needs more than the app API
// (components/figos/include). Nothing here is API: any of it may change in any release.
#pragma once
#include "figos.h"
#include "audio.h"
#include "board.h"
#include "console.h"
#include "curved_text.h"
#include "face.h"
#include "fig_device.h"
#include "fig_home.h"
#include "fig_link_int.h"
#include "fig_notify.h"
#include "fig_perm_int.h"
#include "fig_store_int.h"
#include "gfx.h"
#include "http.h"
#include "icons.h"
#include "imu.h"
#include "logring.h"
#include "menu.h"
#include "nav.h"
#include "net.h"
#include "part.h"
#include "pm.h"
#include "recovery.h"
#include "secret.h"
#include "settings.h"
#include "shapes.h"
#include "store.h"
#include "text.h"
#include "textview.h"
#include "top_bar.h"
#include "widgets.h"

// 内置应用名随界面语言切换，安装的应用保留自己的名字。
const char *fig__app_label(const fig_app_t *app);
