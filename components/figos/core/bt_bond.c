// figOS-CN：沿用原命名空间，整个绑定作为一条 NVS 记录提交，不启用第二套 NimBLE 持久化。
#include "bluetooth.h"
#ifdef FIG_BLUETOOTH
#ifndef BT_TEST
#include "host/ble_hs.h"
#include "host/ble_store.h"
#include "nvs.h"
#include "mbedtls/platform_util.h"
#endif
#include <stddef.h>
#include <string.h>
#include "bt_bond.h"

#define SPACE "fig.iphone"
#define KEY "bond"
#define POWER "radio"

enum { ALERTS = 1, ACCESSORY = 2, PEER_IRK = 4 };
typedef struct {
    uint8_t version, enabled, peer_type;
    uint8_t local[6], peer[6], local_irk[16], peer_irk[16], ltk[16];
    uint8_t flags;
    char name[BT_NAME_CAP];
} record_t;

_Static_assert(offsetof(record_t, flags) == 63, "v1 BLE bond size");

static esp_err_t read_record(nvs_handle_t h, record_t *r)
{
    size_t n = sizeof *r;
    esp_err_t rc = nvs_get_blob(h, KEY, r, &n);
    if (rc != ESP_OK) return rc;
    if (r->version == 1 && n == offsetof(record_t, flags)) {
        // 旧开关同时控制通知和蓝牙。只在用户下一次改动时写入新版记录。
        r->version = 2;
        r->flags = PEER_IRK | (r->enabled ? ALERTS : 0);
        memset(r->name, 0, sizeof r->name);
    } else if (n != sizeof *r || r->version != 2) return ESP_ERR_INVALID_STATE;
    if (r->enabled > 1 || (r->peer_type != BLE_ADDR_PUBLIC && r->peer_type != BLE_ADDR_RANDOM) ||
        (r->flags & ~(ALERTS | ACCESSORY | PEER_IRK)) || r->name[BT_NAME_CAP - 1] ||
        ((r->flags & ACCESSORY) && (r->flags & ALERTS))) return ESP_ERR_INVALID_STATE;
    return ESP_OK;
}

bool bond_load(bt_status_t *s)
{
    nvs_handle_t h;
    esp_err_t rc = nvs_open(SPACE, NVS_READONLY, &h);
    if (rc == ESP_ERR_NVS_NOT_FOUND) return true;
    if (rc != ESP_OK) return false;
    record_t r;
    rc = read_record(h, &r);
    if (rc == ESP_OK) {
        s->enabled = r.enabled;
        s->paired = true;
        s->accessory = (r.flags & ACCESSORY) != 0;
        s->notify = (r.flags & ALERTS) != 0;
        memcpy(s->name, r.name, sizeof s->name);
    } else if (rc == ESP_ERR_NVS_NOT_FOUND) {
        uint8_t power = 0;
        rc = nvs_get_u8(h, POWER, &power);
        if (rc == ESP_ERR_NVS_NOT_FOUND) rc = ESP_OK;
        if (power > 1) rc = ESP_ERR_INVALID_STATE;
        s->enabled = rc == ESP_OK && power;
    }
    mbedtls_platform_zeroize(&r, sizeof r);
    nvs_close(h);
    return rc == ESP_OK;
}

bool bond_restore(void)
{
    nvs_handle_t h;
    if (nvs_open(SPACE, NVS_READONLY, &h) != ESP_OK) return false;
    record_t r;
    esp_err_t rc = read_record(h, &r);
    nvs_close(h);
    if (rc != ESP_OK) {
        mbedtls_platform_zeroize(&r, sizeof r);
        return false;
    }
    // 同步前只装入内存；同步时由 NimBLE 把 IRK 加入控制器的地址解析列表。
    struct ble_store_value_local_irk local = { .addr.type = BLE_ADDR_PUBLIC };
    memcpy(local.addr.val, r.local, 6);
    memcpy(local.irk, r.local_irk, 16);
    union ble_store_value v = { .sec = { .peer_addr.type = r.peer_type,
        .authenticated = 1, .sc = 1, .ltk_present = 1, .key_size = 16, .irk_present = 1 } };
    memcpy(v.sec.peer_addr.val, r.peer, 6);
    memcpy(v.sec.ltk, r.ltk, 16);
    memcpy(v.sec.irk, r.local_irk, 16);
    int err = ble_store_write_local_irk(&local);
    if (!err) err = ble_store_write_our_sec(&v.sec);
    v.sec.irk_present = !!(r.flags & PEER_IRK);
    memcpy(v.sec.irk, r.peer_irk, 16);
    if (!err) err = ble_store_write(BLE_STORE_OBJ_TYPE_PEER_SEC, &v);
    mbedtls_platform_zeroize(&v, sizeof v);
    mbedtls_platform_zeroize(&local, sizeof local);
    mbedtls_platform_zeroize(&r, sizeof r);
    return err == 0;
}

static bool commit(nvs_handle_t h, const record_t *r)
{
    return nvs_set_blob(h, KEY, r, sizeof *r) == ESP_OK && nvs_commit(h) == ESP_OK;
}

static bool update(bool power, bool on)
{
    nvs_handle_t h;
    if (nvs_open(SPACE, NVS_READWRITE, &h) != ESP_OK) return false;
    record_t r;
    esp_err_t rc = read_record(h, &r);
    bool ok = false;
    if (rc == ESP_OK && (power || !(r.flags & ACCESSORY))) {
        if (power) r.enabled = on;
        else r.flags = (r.flags & ~ALERTS) | (on ? ALERTS : 0);
        ok = commit(h, &r);
    } else if (rc == ESP_ERR_NVS_NOT_FOUND && power) {
        ok = nvs_set_u8(h, POWER, on) == ESP_OK && nvs_commit(h) == ESP_OK;
    }
    mbedtls_platform_zeroize(&r, sizeof r);
    nvs_close(h);
    return ok;
}

bool bond_set_power(bool on) { return update(true, on); }
bool bond_set_notify(bool on) { return update(false, on); }

bool bond_save(const ble_addr_t *peer, bool accessory, const char *name)
{
    struct ble_store_key_sec key = { .peer_addr = *peer };
    struct ble_store_value_sec ours, theirs;
    struct ble_store_key_local_irk any = {0};
    struct ble_store_value_local_irk local;
    record_t r = { .version = 2, .enabled = 1, .peer_type = peer->type };
    bool ok = false;
    if (!ble_store_read_our_sec(&key, &ours) && !ble_store_read_peer_sec(&key, &theirs) &&
        !ble_store_read_local_irk(&any, &local) && ours.sc && ours.authenticated &&
        ours.ltk_present && ours.key_size == 16 && theirs.sc && theirs.authenticated &&
        theirs.ltk_present && theirs.key_size == 16 &&
        (peer->type == BLE_ADDR_PUBLIC || BLE_ADDR_IS_STATIC(peer))) {
        memcpy(r.local, local.addr.val, 6);
        memcpy(r.local_irk, local.irk, 16);
        memcpy(r.peer, peer->val, 6);
        memcpy(r.ltk, ours.ltk, 16);
        if (theirs.irk_present) {
            r.flags |= PEER_IRK;
            memcpy(r.peer_irk, theirs.irk, 16);
        }
        if (accessory) {
            r.flags |= ACCESSORY;
            memcpy(r.name, name, sizeof r.name);
        }
        nvs_handle_t h;
        if (nvs_open(SPACE, NVS_READWRITE, &h) == ESP_OK) {
            ok = commit(h, &r);
            nvs_close(h);
        }
    }
    mbedtls_platform_zeroize(&r, sizeof r);
    mbedtls_platform_zeroize(&ours, sizeof ours);
    mbedtls_platform_zeroize(&theirs, sizeof theirs);
    mbedtls_platform_zeroize(&local, sizeof local);
    return ok;
}

bool bond_erase(bool power)
{
    nvs_handle_t h;
    if (nvs_open(SPACE, NVS_READWRITE, &h) != ESP_OK) return false;
    // 解除绑定只删除设备，不能让上次未配对时的旧开关值在下次启动时重新生效。
    bool ok = nvs_set_u8(h, POWER, power) == ESP_OK;
    if (ok) {
        esp_err_t rc = nvs_erase_key(h, KEY);
        ok = (rc == ESP_OK || rc == ESP_ERR_NVS_NOT_FOUND) && nvs_commit(h) == ESP_OK;
    }
    nvs_close(h);
    bt_status_t verify = {0};
    return ok && bond_load(&verify) && !verify.paired && verify.enabled == power;
}
#endif
