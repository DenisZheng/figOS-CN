#include "ancs_filter.h"
#include <string.h>

#define COUNT(x) (sizeof(x) / sizeof((x)[0]))
static const char messages[] = "com.apple.MobileSMS", wechat[] = "com.tencent.xin";

static uint32_t uid(const uint8_t *p)
{
    return p[0] | ((uint32_t)p[1] << 8) | ((uint32_t)p[2] << 16) | ((uint32_t)p[3] << 24);
}

static void drop(ancs_filter_t *f, unsigned i)
{
    f->count--;
    memmove(f->pending + i, f->pending + i + 1, (f->count - i) * sizeof(uint32_t));
}

ancs_result_t ancs_source(ancs_filter_t *f, const uint8_t *p, size_t n)
{
    if (n != 8) return BAD_PACKET;
    uint32_t id = uid(p + 4);
    if (p[0] == 2) {
        // 已发出的请求仍须收完，避免它的分片被拼到下一条消息。
        for (unsigned i = 0; i < f->count; i++) {
            if (f->pending[i] != id) continue;
            if (!i && f->active) f->removed = true;
            else drop(f, i);
            break;
        }
        return IGNORE;
    }
    if (p[0] != 0 || (p[1] & (1 | 4))) return IGNORE; // 修改、静默和订阅前的通知不打扰用户。
    for (unsigned i = 0; i < f->used; i++) if (f->recent[i] == id) return IGNORE;
    for (unsigned i = 0; i < f->count; i++) if (f->pending[i] == id) return IGNORE;
    f->recent[f->next++] = id;
    if (f->used < COUNT(f->recent)) f->used++;
    f->next %= COUNT(f->recent);
    if (p[2] == 1) return CALL;
    if (f->count == COUNT(f->pending)) return FULL;
    f->pending[f->count++] = id;
    return IGNORE;
}

bool ancs_request(ancs_filter_t *f, uint8_t out[6])
{
    if (!f->count || f->active) return false;
    f->active = true;
    f->removed = f->acknowledged = f->complete = false;
    f->bytes = 0;
    f->match = IGNORE;
    out[0] = 0; // Get Notification Attributes
    for (unsigned i = 0; i < 4; i++) out[1+i] = (uint8_t)(f->pending[0] >> (8*i));
    out[5] = 0; // 仅 AppIdentifier，无标题、姓名、号码或正文。
    return true;
}

static ancs_result_t finish(ancs_filter_t *f)
{
    if (!f->acknowledged || !f->complete) return IGNORE;
    f->active = false;
    drop(f, 0);
    return f->removed ? IGNORE : f->match;
}

ancs_result_t ancs_written(ancs_filter_t *f, bool accepted)
{
    if (!f->active || f->acknowledged) return BAD_PACKET;
    if (!accepted) {
        if (f->bytes) return BAD_PACKET;
        f->active = false;
        drop(f, 0);
        return IGNORE;
    }
    f->acknowledged = true;
    return finish(f);
}

ancs_result_t ancs_fragment(ancs_filter_t *f, const uint8_t *p, size_t n)
{
    if (!f->active || f->complete || !n) return BAD_PACKET;
    while (f->bytes < 8 && n) { f->header[f->bytes++] = *p++; n--; }
    if (f->bytes < 8) return IGNORE;
    const uint8_t *h = f->header;
    if (h[0] || uid(h + 1) != f->pending[0] || h[5]) return BAD_PACKET;
    unsigned len = h[6] | ((unsigned)h[7] << 8);
    unsigned offset = f->bytes - 8;
    if (n > len - offset) return BAD_PACKET;
    // 逐段比较，不缓存任意应用的标识，也不假定数据以零结尾。
    if (!offset) f->match = len == sizeof messages - 1 ? MESSAGES :
                            len == sizeof wechat - 1 ? WECHAT : IGNORE;
    if (f->match != IGNORE && memcmp((f->match == MESSAGES ? messages : wechat) + offset, p, n))
        f->match = IGNORE;
    f->bytes += n;
    f->complete = f->bytes == 8 + len;
    return finish(f);
}
