// figOS-CN：只在确认后用 ESP-IDF NVS 一次提交两端的安全记录和开关。
// NimBLE 5.5.2 自带的分项持久化会分开写入，而且空库恢复时用记录数减一作下标。
#include "iphone.h"
#ifdef FIG_IPHONE
#ifndef IPHONE_TEST
#include "host/ble_hs.h"
#include "host/ble_store.h"
#include "nvs.h"
#include "mbedtls/platform_util.h"
#endif
#include <string.h>
#include "iphone_bond.h"

#define SPACE "fig.iphone"
#define KEY "bond"

// 仅保存 SC 用到的固定宽度字段，不把 SDK 的位域、对齐填充或临时地址写入 Flash。
typedef struct {
    uint8_t version, enabled, peer_type;
    uint8_t local[6], peer[6], local_irk[16], peer_irk[16], ltk[16];
} record_t;

static bool install(const record_t *r)
{
    // 在主机同步前装入内存，NimBLE 同步时才将 IRK 写入控制器的地址解析列表。
    struct ble_store_value_local_irk local = { .addr.type = BLE_ADDR_PUBLIC };
    memcpy(local.addr.val, r->local, 6);
    memcpy(local.irk, r->local_irk, 16);
    union ble_store_value v = { .sec = { .peer_addr.type = r->peer_type,
        .authenticated = 1, .sc = 1, .ltk_present = 1, .key_size = 16, .irk_present = 1 } };
    memcpy(v.sec.peer_addr.val, r->peer, 6);
    memcpy(v.sec.ltk, r->ltk, 16);
    memcpy(v.sec.irk, r->local_irk, 16);
    int rc = ble_store_write_local_irk(&local);
    if (!rc) rc = ble_store_write_our_sec(&v.sec);
    memcpy(v.sec.irk, r->peer_irk, 16);
    if (!rc) rc = ble_store_write(BLE_STORE_OBJ_TYPE_PEER_SEC, &v);
    mbedtls_platform_zeroize(&v, sizeof v);
    mbedtls_platform_zeroize(&local, sizeof local);
    return rc == 0;
}

static bond_state_t read_record(record_t *r)
{
    nvs_handle_t h;
    esp_err_t rc = nvs_open(SPACE, NVS_READONLY, &h);
    if (rc == ESP_ERR_NVS_NOT_FOUND) return BOND_EMPTY;
    if (rc != ESP_OK) return BOND_ERROR;
    size_t n = sizeof *r;
    rc = nvs_get_blob(h, KEY, r, &n);
    nvs_close(h);
    if (rc == ESP_ERR_NVS_NOT_FOUND) return BOND_EMPTY;
    if (rc != ESP_OK || n != sizeof *r || r->version != 1 || r->enabled > 1 ||
        (r->peer_type != BLE_ADDR_PUBLIC && r->peer_type != BLE_ADDR_RANDOM)) return BOND_ERROR;
    return r->enabled ? BOND_ENABLED : BOND_DISABLED;
}

bond_state_t bond_load(bool restore)
{
    record_t r;
    bond_state_t state = read_record(&r);
    if (restore && (state == BOND_ENABLED || state == BOND_DISABLED) && !install(&r)) state = BOND_ERROR;
    mbedtls_platform_zeroize(&r, sizeof r);
    return state;
}

static bool write_record(record_t *r)
{
    nvs_handle_t h;
    if (nvs_open(SPACE, NVS_READWRITE, &h) != ESP_OK) return false;
    bool ok = nvs_set_blob(h, KEY, r, sizeof *r) == ESP_OK && nvs_commit(h) == ESP_OK;
    nvs_close(h);
    return ok;
}

bool bond_set_enabled(bool enabled)
{
    record_t r;
    bond_state_t state = read_record(&r);
    bool ok = state == BOND_ENABLED || state == BOND_DISABLED;
    if (ok && r.enabled != enabled) {
        r.enabled = enabled;
        ok = write_record(&r);
    }
    mbedtls_platform_zeroize(&r, sizeof r);
    return ok;
}

bool bond_save(const ble_addr_t *peer)
{
    struct ble_store_key_sec key = { .peer_addr = *peer };
    struct ble_store_value_sec ours, theirs;
    struct ble_store_key_local_irk any = {0};
    struct ble_store_value_local_irk local;
    record_t r = { .version = 1, .enabled = 1, .peer_type = peer->type };
    bool ok = false;
    if (!ble_store_read_our_sec(&key, &ours) && !ble_store_read_peer_sec(&key, &theirs) &&
        !ble_store_read_local_irk(&any, &local) && ours.sc && ours.authenticated &&
        ours.ltk_present && ours.key_size == 16 && theirs.irk_present) {
        memcpy(r.local, local.addr.val, 6);
        memcpy(r.local_irk, local.irk, 16);
        memcpy(r.peer, peer->val, 6);
        memcpy(r.peer_irk, theirs.irk, 16);
        memcpy(r.ltk, ours.ltk, 16);
        ok = write_record(&r);
    }
    mbedtls_platform_zeroize(&r, sizeof r);
    mbedtls_platform_zeroize(&ours, sizeof ours);
    mbedtls_platform_zeroize(&theirs, sizeof theirs);
    mbedtls_platform_zeroize(&local, sizeof local);
    return ok;
}

bool bond_erase(void)
{
    nvs_handle_t h;
    esp_err_t rc = nvs_open(SPACE, NVS_READWRITE, &h);
    if (rc != ESP_OK) return false;
    rc = nvs_erase_key(h, KEY);
    bool ok = (rc == ESP_OK || rc == ESP_ERR_NVS_NOT_FOUND) && nvs_commit(h) == ESP_OK;
    nvs_close(h);
    return ok && bond_load(false) == BOND_EMPTY;
}
#endif
