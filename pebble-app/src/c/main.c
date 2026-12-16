#include <pebble.h>
#include "comm.h"
#include "store.h"
#include "ui_header.h"
#include "ui_list.h"
#include "ui_picker.h"
#include "ui_popup.h"

#define AUTO_REFRESH_INTERVAL_MS 15000

static AppTimer *s_auto_refresh_timer = NULL;
static bool s_popup_dismissed = false;

static void auto_refresh_timer_cb(void *context) {
  (void)context;
  s_auto_refresh_timer = app_timer_register(AUTO_REFRESH_INTERVAL_MS, auto_refresh_timer_cb, NULL);
  KeepStore *store = store_get();
  if (store->sync_status != STATUS_SYNCING && store->sync_status != STATUS_AUTH_REQUIRED) {
    comm_send_silent_refresh(store->active_list_hash);
  }
}

static void on_comm_update(void) {
  ui_list_refresh();
  ui_picker_refresh();
}

static void on_popup_retry(void) {
  s_popup_dismissed = false;
  KeepStore *store = store_get();
  store_set_status(STATUS_SYNCING, "Syncing...");
  ui_header_start_manual_sync_anim();
  if (store->list_count == 0) {
    comm_send_init(store->active_list_hash);
  } else {
    comm_send_refresh(store->active_list_hash);
  }
  on_comm_update();
}

static void on_popup_dismiss(void) {
  s_popup_dismissed = true;
}

static void on_comm_error(CommErrorType error, bool force_show) {
  if (error == COMM_ERR_NONE) {
    s_popup_dismissed = false;
    ui_popup_hide();
    return;
  }

  if (store_get()->sync_status == STATUS_SYNCING) {
    store_set_status(STATUS_OK, "");
    on_comm_update();
  }

  if (s_popup_dismissed && !force_show) {
    return;
  }

  s_popup_dismissed = false;
  if (error == COMM_ERR_BT_DISCONNECTED) {
    ui_popup_show("Phone disconnected", "Check Bluetooth and the Pebble app.",
                  on_popup_retry, on_popup_dismiss);
  } else {
    ui_popup_show("Can't reach phone", "Open Keepebble on your Android phone.",
                  on_popup_retry, on_popup_dismiss);
  }
}

static void init(void) {
  store_init();
  comm_init();
  comm_set_update_callback(on_comm_update);
  comm_set_error_callback(on_comm_error);
  ui_picker_init();
  ui_list_push(false);
  comm_send_init(store_get()->active_list_hash);
  s_auto_refresh_timer = app_timer_register(AUTO_REFRESH_INTERVAL_MS, auto_refresh_timer_cb, NULL);
}

static void deinit(void) {
  if (s_auto_refresh_timer) {
    app_timer_cancel(s_auto_refresh_timer);
    s_auto_refresh_timer = NULL;
  }
  store_save_cache();
  comm_deinit();
  ui_popup_deinit();
  ui_header_deinit();
  ui_list_deinit();
  ui_picker_deinit();
}

int main(void) {
  init();
  app_event_loop();
  deinit();
  return 0;
}
