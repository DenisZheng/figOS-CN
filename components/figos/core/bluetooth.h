// figOS-CN：系统蓝牙的界面只拿到状态、显示名和本轮搜索的临时编号。
#pragma once
#include <stdbool.h>
#include <stdint.h>
#if !defined(HOST) && !defined(BT_TEST)
#include "sdkconfig.h"
#endif
#if defined(CONFIG_BT_NIMBLE_ENABLED) || defined(BT_TEST) || (defined(HOST) && (!defined(FIG_W) || FIG_W == 466))
#define FIG_BLUETOOTH 1
#define BT_LOCAL_NAME "figOS-CN"
#define BT_NEARBY_MAX 8
#define BT_NAME_CAP 32

typedef enum {
    BT_OFF, BT_STARTING, BT_IDLE, BT_PAIRING, BT_SCANNING, BT_RESULTS,
    BT_LINKING, BT_RECONNECT, BT_CONNECTED, BT_STOPPING, BT_FAILED, BT_STORAGE, BT_RESTART
} bt_phase_t;
typedef enum { BT_ALERTS_OFF, BT_ALERTS_WAIT, BT_ALERTS_READY, BT_ALERTS_ERROR } bt_alerts_t;
typedef struct {
    bt_phase_t phase;
    bt_alerts_t sync;
    bool enabled, paired, connected, accessory, notify;
    unsigned count, revision;
    char name[BT_NAME_CAP];
} bt_status_t;
typedef struct { unsigned id; char name[BT_NAME_CAP]; } bt_device_t;

void bt_init(void);
void bt_frame(bool awake, bool in_settings);
bt_status_t bt_status(void);
void bt_enable(bool on);
void bt_pair(void);             // 让手机发现手表，最多两分钟。
void bt_scan(void);             // 只在用户明确发起时短暂搜索。
bool bt_nearby(unsigned index, bt_device_t *out);
void bt_connect(unsigned id);   // 0 为已绑定设备；其他编号只在当前搜索有效。
void bt_disconnect(void);       // 停止配对或搜索，或断开并暂停重连；不关闭总开关。
void bt_notify(bool on);        // 仅对已配对手机生效，独立于连接开关。
void bt_forget(void);           // 须先在界面二次确认。
#endif
