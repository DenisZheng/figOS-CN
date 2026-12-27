#include "i18n.h"
#include "settings.h"
#include <string.h>

static const char *const codes[FIG_LANG_COUNT] = { "zh-Hans", "en" };
static fig_language_t current = FIG_LANG_CN;

void i18n_init(void)
{
    current = FIG_LANG_CN;
    char code[16];
    if (!settings_get("lang", code, sizeof code)) return;
    for (int i = 0; i < FIG_LANG_COUNT; i++)
        if (!strcmp(codes[i], code)) current = (fig_language_t)i;
}

bool i18n_set(fig_language_t lang)
{
    if ((unsigned)lang >= FIG_LANG_COUNT || !settings_set("lang", codes[lang])) return false;
    current = lang;
    return true;
}

fig_language_t fig_language(void) { return current; }

// 按英文原文的 UTF-8 字节排序，查找时不分配内存。
static const struct { const char *en, *cn; } words[] = {
#include "translations.inc"
};

const char *fig_tr(const char *english)
{
    if (current == FIG_LANG_EN || !english || !*english) return english;
    int lo = 0, hi = sizeof words / sizeof words[0];
    while (lo < hi) {
        int mid = (lo + hi) / 2;
        int cmp = strcmp(english, words[mid].en);
        if (!cmp) return words[mid].cn;
        if (cmp < 0) hi = mid;
        else lo = mid + 1;
    }
    return english;
}
