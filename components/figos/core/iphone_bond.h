// figOS-CN：一条经过数字核对的 LE Secure Connections 绑定。
#pragma once
#include <stdbool.h>

typedef enum { BOND_EMPTY, BOND_DISABLED, BOND_ENABLED, BOND_ERROR } bond_state_t;
bond_state_t bond_load(bool restore);
bool bond_save(const ble_addr_t *peer);
bool bond_set_enabled(bool enabled);
bool bond_erase(void);
