#pragma once

#include <stdbool.h>

typedef void (*PopupCallback)(void);

void ui_popup_show(const char *title, const char *message,
                   PopupCallback on_retry, PopupCallback on_dismiss);
void ui_popup_hide(void);
bool ui_popup_is_visible(void);
void ui_popup_deinit(void);
