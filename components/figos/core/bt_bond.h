// 仅蓝牙主机使用设备身份；界面不接触地址或密钥。
#pragma once
#include "bluetooth.h"

bool bond_load(bt_status_t *status);
bool bond_restore(void);
bool bond_save(const ble_addr_t *peer, bool accessory, const char *name);
bool bond_set_power(bool on);
bool bond_set_notify(bool on);
bool bond_erase(bool power);
