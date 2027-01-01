// figOS-CN：已认证连接上的可选 ANCS 同步，以下接口只在 NimBLE 任务调用。
#pragma once
#include "bluetooth.h"
#include "ancs_filter.h"
#ifndef BT_TEST
#include "host/ble_hs.h"
#include "host/ble_gap.h"
#include "host/ble_gatt.h"
#endif

extern const ble_uuid128_t iphone_ancs;
void iphone_sync(uint16_t handle, bool on);
void iphone_receive(struct ble_gap_event *event);
void iphone_timeout(void);
void iphone_detach(void);

bool bt_alerts_wanted(void);
void bt_alerts_set(bt_alerts_t state, int err);
void bt_alerts_timer(unsigned ms);
void bt_notice(ancs_result_t kind);
