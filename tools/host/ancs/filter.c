#include <assert.h>
#include <stdio.h>
#include <string.h>
#include "ancs_filter.h"

static uint8_t event[8] = {0,0,4,1,0,1,2,0xff};
static const uint8_t expected[6] = {0,0,1,2,0xff,0};
static uint8_t cmd[6];
static unsigned cases;

static void begin(ancs_filter_t *f)
{
    *f = (ancs_filter_t){0};
    assert(ancs_source(f, event, 8) == IGNORE);
    assert(ancs_request(f, cmd) && !memcmp(cmd, expected, 6));
    assert(!ancs_request(f, cmd));
}

static void splits(const char *app, ancs_result_t kind)
{
    size_t len = strlen(app), n = len + 8;
    uint8_t buf[128] = {0,0,1,2,0xff,0,(uint8_t)len,0};
    memcpy(buf + 8, app, len);
    for (int ack = 0; ack < 2; ack++) {
        for (size_t i = 1; i < n; i++) {
            ancs_filter_t f;
            begin(&f);
            if (ack) assert(ancs_written(&f, true) == IGNORE);
            assert(ancs_fragment(&f, buf, i) == IGNORE);
            assert(ancs_fragment(&f, buf+i, n-i) == (ack ? kind : IGNORE));
            if (!ack) assert(ancs_written(&f, true) == kind);
            assert(!f.count && !f.active && !ancs_request(&f, cmd));
            assert(ancs_source(&f, event, 8) == IGNORE && !f.count);
            cases++;
        }
    }
}

int main(void)
{
    splits("com.apple.MobileSMS", MESSAGES);
    splits("com.tencent.xin", WECHAT);
    splits("com.tencent.xinX", IGNORE);
    splits("com.tencent.Xin", IGNORE);
    splits("com.apple.mobilesms", IGNORE);
    splits("", IGNORE);
    ancs_filter_t f = {0};
    uint8_t call[] = {0,0,1,0,0,0,0,0};
    assert(ancs_source(&f, call, 7) == BAD_PACKET);
    for (int i = 0; i < 2; i++) {
        call[1] = i ? 4 : 1;
        assert(ancs_source(&f, call, 8) == IGNORE);
    }
    call[1] = 0;
    call[0] = 1;
    assert(ancs_source(&f, call, 8) == IGNORE);
    call[0] = 0;
    assert(ancs_source(&f, call, 8) == CALL && !ancs_request(&f, cmd));
    assert(ancs_source(&f, call, 8) == IGNORE);
    begin(&f);
    uint8_t other[] = {0,0,4,1,2,3,4,5};
    assert(ancs_source(&f, other, 8) == IGNORE && f.count == 2);
    other[0] = 2;
    assert(ancs_source(&f, other, 8) == IGNORE && f.count == 1);
    uint8_t removed[] = {2,0,4,1,0,1,2,0xff};
    assert(ancs_source(&f, removed, 8) == IGNORE);
    uint8_t reply[] = {0,0,1,2,0xff,0,15,0,'c','o','m','.','t','e','n','c','e','n','t','.','x','i','n'};
    assert(ancs_written(&f, true) == IGNORE);
    for (size_t i = 0; i < sizeof reply; i++) assert(ancs_fragment(&f, reply+i, 1) == IGNORE);
    assert(!f.active && !f.count);
    for (int i = 0; i < 8; i++) {
        begin(&f);
        reply[i] ^= 1;
        ancs_result_t result = ancs_fragment(&f, reply, sizeof reply);
        assert(result == BAD_PACKET || (result == IGNORE && !f.complete));
        reply[i] ^= 1;
    }
    begin(&f);
    assert(ancs_written(&f, false) == IGNORE && !f.active);
    assert(ancs_fragment(&f, reply, sizeof reply) == BAD_PACKET);
    begin(&f);
    for (int i = 0; i < 16; i++) {
        other[0] = 0; other[4] = i;
        assert(ancs_source(&f, other, 8) == (i == 15 ? FULL : IGNORE));
    }
    assert(ancs_written(&f, true) == IGNORE);
    for (size_t i = 0; i < sizeof reply; i++)
        assert(ancs_fragment(&f, reply+i, 1) == (i+1 == sizeof reply ? WECHAT : IGNORE));
    assert(ancs_request(&f, cmd) && cmd[1] == 0 && cmd[2] == 3 && cmd[5] == 0);
    printf("PASS: %u split/ack cases; app-only requests, calls, silence, old/removed/duplicate notices, malformed input, queue saturation\n", cases);
}
