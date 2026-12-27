#pragma once

typedef enum { FIG_LANG_CN, FIG_LANG_EN, FIG_LANG_COUNT } fig_language_t;

fig_language_t fig_language(void);
/// 仅传入界面文案。未知文案原样返回，不翻译用户输入和协议字段。
const char *fig_tr(const char *english) __attribute__((format_arg(1)));
