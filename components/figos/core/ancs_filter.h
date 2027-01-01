#pragma once
#include <stdint.h>
#include <stddef.h>
#include <stdbool.h>

typedef enum { IGNORE, CALL, MESSAGES, WECHAT, BAD_PACKET, FULL } ancs_result_t;

// 每次打开新的 ANCS 会话都要清空。UID 只在当前会话内有意义。
typedef struct {
    uint32_t pending[16], recent[20];
    unsigned count, used, next;
    bool active, removed, acknowledged, complete;
    uint8_t header[8];
    unsigned bytes;
    ancs_result_t match;
} ancs_filter_t;

ancs_result_t ancs_source(ancs_filter_t *f, const uint8_t *p, size_t n);
bool ancs_request(ancs_filter_t *f, uint8_t out[6]);
ancs_result_t ancs_fragment(ancs_filter_t *f, const uint8_t *p, size_t n);
ancs_result_t ancs_written(ancs_filter_t *f, bool accepted);
