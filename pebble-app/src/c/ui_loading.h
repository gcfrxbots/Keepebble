#pragma once

#include <stdbool.h>

typedef void (*LoadingCancelCallback)(void);

void ui_loading_show(LoadingCancelCallback on_cancel);
void ui_loading_notify_sync_done(void);
void ui_loading_hide(void);
bool ui_loading_is_visible(void);
void ui_loading_deinit(void);
