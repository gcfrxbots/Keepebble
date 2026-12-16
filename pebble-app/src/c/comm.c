#include "comm.h"
#include "protocol.h"
#include "store.h"
#include <pebble.h>
#include <string.h>

#define OUTBOX_QUEUE_SIZE 8
#define COMM_RESPONSE_TIMEOUT_MS 6000

static CommUpdateCallback s_update_cb = NULL;
static CommErrorCallback s_error_cb = NULL;
static AppTimer *s_retry_timer = NULL;
static AppTimer *s_response_timer = NULL;
static bool s_force_next_error = false;

typedef struct {
  uint8_t msg_type;
  uint8_t list_index;
  uint32_t list_hash;
  uint32_t item_hash;
  uint8_t checked;
  char text[MAX_TEXT_LEN];
  uint8_t retries_left;
} PendingOutbox;

static PendingOutbox s_queue[OUTBOX_QUEUE_SIZE];
static uint8_t s_q_head = 0;
static uint8_t s_q_count = 0;
static bool s_in_flight = false;

static void notify_ui(void) {
  if (s_update_cb) {
    s_update_cb();
  }
}

static uint32_t tuple_to_u32(const Tuple *t) {
  if (!t) return 0;
  switch (t->type) {
    case TUPLE_UINT:
      if (t->length == 1) return t->value->uint8;
      if (t->length == 2) return t->value->uint16;
      return t->value->uint32;
    case TUPLE_INT:
      if (t->length == 1) return (uint32_t)(uint8_t)t->value->int8;
      if (t->length == 2) return (uint32_t)(uint16_t)t->value->int16;
      return (uint32_t)t->value->int32;
    default:
      return 0;
  }
}

static void dispatch_next_outbox(void);

static void cancel_response_timer(void) {
  if (s_response_timer) {
    app_timer_cancel(s_response_timer);
    s_response_timer = NULL;
  }
}

static void response_timeout_cb(void *ctx) {
  (void)ctx;
  s_response_timer = NULL;
  CommErrorType err = connection_service_peek_pebble_app_connection()
                          ? COMM_ERR_NO_COMPANION
                          : COMM_ERR_BT_DISCONNECTED;
  bool force = s_force_next_error;
  s_force_next_error = false;
  if (s_error_cb) {
    s_error_cb(err, force);
  }
}

static void start_response_timer(bool force_show) {
  if (force_show) {
    s_force_next_error = true;
  }
  if (!s_response_timer) {
    s_response_timer = app_timer_register(COMM_RESPONSE_TIMEOUT_MS, response_timeout_cb, NULL);
  }
}

static void pop_head_outbox(void) {
  if (s_q_count == 0) return;
  s_q_head = (uint8_t)((s_q_head + 1) % OUTBOX_QUEUE_SIZE);
  s_q_count--;
  s_in_flight = false;
}

static void retry_timer_cb(void *ctx) {
  (void)ctx;
  s_retry_timer = NULL;
  dispatch_next_outbox();
}

static void schedule_retry(void) {
  if (s_q_count == 0) {
    s_in_flight = false;
    return;
  }
  PendingOutbox *head = &s_queue[s_q_head];
  if (head->retries_left == 0) {
    bool should_notify = (head->msg_type != MSG_W2P_SILENT_REFRESH);
    bool force = (head->msg_type != MSG_W2P_INIT);
    pop_head_outbox();
    if (should_notify && s_error_cb) {
      cancel_response_timer();
      s_force_next_error = false;
      CommErrorType err = connection_service_peek_pebble_app_connection()
                              ? COMM_ERR_NO_COMPANION
                              : COMM_ERR_BT_DISCONNECTED;
      s_error_cb(err, force);
    }
    dispatch_next_outbox();
    return;
  }
  uint8_t attempt = (head->retries_left >= 4) ? 1 : (uint8_t)(4 - head->retries_left);
  head->retries_left--;
  if (s_retry_timer) {
    app_timer_cancel(s_retry_timer);
  }
  s_retry_timer = app_timer_register((uint32_t)(350 * attempt), retry_timer_cb, NULL);
}

static void dispatch_next_outbox(void) {
  if (s_q_count == 0 || s_in_flight || s_retry_timer) return;

  PendingOutbox *head = &s_queue[s_q_head];
  DictionaryIterator *iter = NULL;
  AppMessageResult res = app_message_outbox_begin(&iter);
  if (res != APP_MSG_OK || !iter) {
    schedule_retry();
    return;
  }

  dict_write_uint8(iter, KEY_MSG_TYPE, head->msg_type);
  switch (head->msg_type) {
    case MSG_W2P_INIT:
      if (head->list_hash != 0) {
        dict_write_uint32(iter, KEY_LIST_HASH, head->list_hash);
      }
      break;
    case MSG_W2P_SELECT_LIST:
      dict_write_uint8(iter, KEY_LIST_INDEX, head->list_index);
      dict_write_uint32(iter, KEY_LIST_HASH, head->list_hash);
      break;
    case MSG_W2P_TOGGLE_ITEM:
      dict_write_uint32(iter, KEY_LIST_HASH, head->list_hash);
      dict_write_uint32(iter, KEY_ITEM_HASH, head->item_hash);
      dict_write_uint8(iter, KEY_CHECKED, head->checked);
      break;
    case MSG_W2P_ADD_ITEM:
      dict_write_uint32(iter, KEY_LIST_HASH, head->list_hash);
      dict_write_cstring(iter, KEY_TEXT, head->text);
      break;
    case MSG_W2P_REFRESH:
    case MSG_W2P_SILENT_REFRESH:
      dict_write_uint32(iter, KEY_LIST_HASH, head->list_hash);
      break;
    default:
      break;
  }

  uint8_t msg_type = head->msg_type;
  s_in_flight = true;
  AppMessageResult send_res = app_message_outbox_send();
  if (send_res != APP_MSG_OK) {
    s_in_flight = false;
    schedule_retry();
  } else if (msg_type != MSG_W2P_SILENT_REFRESH) {
    start_response_timer(msg_type != MSG_W2P_INIT);
  }
}

static void enqueue_outbox(const PendingOutbox *msg, bool drop_if_busy) {
  if (!msg) return;
  if (drop_if_busy && (s_q_count > 0 || s_in_flight)) {
    return;
  }

  if (s_q_count >= OUTBOX_QUEUE_SIZE) {
    uint8_t start_offset = s_in_flight ? 1 : 0;
    uint8_t evict_offset = start_offset;
    for (uint8_t offset = start_offset; offset < s_q_count; offset++) {
      uint8_t idx = (uint8_t)((s_q_head + offset) % OUTBOX_QUEUE_SIZE);
      if (s_queue[idx].msg_type == MSG_W2P_SILENT_REFRESH ||
          s_queue[idx].msg_type == MSG_W2P_REFRESH) {
        evict_offset = offset;
        break;
      }
    }
    for (uint8_t offset = evict_offset; offset + 1 < s_q_count; offset++) {
      uint8_t dst = (uint8_t)((s_q_head + offset) % OUTBOX_QUEUE_SIZE);
      uint8_t src = (uint8_t)((s_q_head + offset + 1) % OUTBOX_QUEUE_SIZE);
      s_queue[dst] = s_queue[src];
    }
    s_q_count--;
    if (!s_in_flight && evict_offset == 0 && s_retry_timer) {
      app_timer_cancel(s_retry_timer);
      s_retry_timer = NULL;
    }
  }

  uint8_t tail = (uint8_t)((s_q_head + s_q_count) % OUTBOX_QUEUE_SIZE);
  s_queue[tail] = *msg;
  s_q_count++;
  dispatch_next_outbox();
}

static void inbox_received_cb(DictionaryIterator *iter, void *context) {
  (void)context;
  Tuple *type_t = dict_find(iter, KEY_MSG_TYPE);
  if (!type_t) return;

  cancel_response_timer();
  s_force_next_error = false;
  if (s_error_cb) {
    s_error_cb(COMM_ERR_NONE, false);
  }

  uint8_t msg_type = (uint8_t)tuple_to_u32(type_t);
  switch (msg_type) {
    case MSG_P2W_LIST_META: {
      uint16_t seq = (uint16_t)tuple_to_u32(dict_find(iter, KEY_SEQ));
      uint8_t idx = (uint8_t)tuple_to_u32(dict_find(iter, KEY_LIST_INDEX));
      uint8_t total = (uint8_t)tuple_to_u32(dict_find(iter, KEY_LIST_COUNT));
      uint32_t list_hash = tuple_to_u32(dict_find(iter, KEY_LIST_HASH));
      uint8_t color_id = (uint8_t)tuple_to_u32(dict_find(iter, KEY_COLOR_ID));
      uint8_t unchecked = (uint8_t)tuple_to_u32(dict_find(iter, KEY_UNCHECKED_COUNT));
      Tuple *title_t = dict_find(iter, KEY_TEXT);
      if (store_apply_list_meta(seq, idx, total, list_hash, color_id, unchecked,
                                title_t ? title_t->value->cstring : "List")) {
        notify_ui();
      }
      break;
    }
    case MSG_P2W_LIST_BEGIN: {
      uint16_t seq = (uint16_t)tuple_to_u32(dict_find(iter, KEY_SEQ));
      uint32_t list_hash = tuple_to_u32(dict_find(iter, KEY_LIST_HASH));
      uint8_t color_id = (uint8_t)tuple_to_u32(dict_find(iter, KEY_COLOR_ID));
      uint8_t count = (uint8_t)tuple_to_u32(dict_find(iter, KEY_ITEM_COUNT));
      bool is_preload = tuple_to_u32(dict_find(iter, KEY_STATUS)) != 0;
      Tuple *title_t = dict_find(iter, KEY_TEXT);
      if (store_begin_items(seq, list_hash, color_id, count,
                            title_t ? title_t->value->cstring : "Shopping List",
                            is_preload)) {
        notify_ui();
      }
      break;
    }
    case MSG_P2W_ITEM_DATA: {
      uint16_t seq = (uint16_t)tuple_to_u32(dict_find(iter, KEY_SEQ));
      uint32_t list_hash = tuple_to_u32(dict_find(iter, KEY_LIST_HASH));
      uint8_t idx = (uint8_t)tuple_to_u32(dict_find(iter, KEY_ITEM_INDEX));
      uint8_t total = (uint8_t)tuple_to_u32(dict_find(iter, KEY_ITEM_COUNT));
      uint32_t item_hash = tuple_to_u32(dict_find(iter, KEY_ITEM_HASH));
      bool checked = tuple_to_u32(dict_find(iter, KEY_CHECKED)) != 0;
      Tuple *text_t = dict_find(iter, KEY_TEXT);
      if (store_apply_item(seq, list_hash, idx, total, item_hash, checked,
                           text_t ? text_t->value->cstring : "")) {
        notify_ui();
      }
      break;
    }
    case MSG_P2W_SYNC_STATUS: {
      uint8_t status = (uint8_t)tuple_to_u32(dict_find(iter, KEY_STATUS));
      Tuple *msg_t = dict_find(iter, KEY_TEXT);
      Tuple *interval_t = dict_find(iter, KEY_SYNC_INTERVAL);
      Tuple *kitty_t = dict_find(iter, KEY_KITTY_ODDS);
      if (interval_t) {
        store_set_sync_interval((uint16_t)tuple_to_u32(interval_t));
      }
      if (kitty_t) {
        store_set_kitty_chance_bps((uint16_t)tuple_to_u32(kitty_t));
      }
      if (status == STATUS_OK) {
        store_flush_staging_if_any();
      }
      store_set_status(status, msg_t ? msg_t->value->cstring : "");
      notify_ui();
      break;
    }
    default:
      break;
  }
}

static void inbox_dropped_cb(AppMessageResult reason, void *context) {
  (void)context;
  APP_LOG(APP_LOG_LEVEL_WARNING, "Inbox dropped: %d", (int)reason);
}

static void outbox_sent_cb(DictionaryIterator *iter, void *context) {
  (void)iter;
  (void)context;
  if (s_q_count > 0 && s_queue[s_q_head].msg_type != MSG_W2P_SILENT_REFRESH) {
    start_response_timer(s_queue[s_q_head].msg_type != MSG_W2P_INIT);
  }
  pop_head_outbox();
  dispatch_next_outbox();
}

static void outbox_failed_cb(DictionaryIterator *iter, AppMessageResult reason, void *context) {
  (void)iter;
  (void)context;
  APP_LOG(APP_LOG_LEVEL_WARNING, "Outbox failed: %d", (int)reason);
  s_in_flight = false;
  if ((reason == APP_MSG_NOT_CONNECTED || reason == APP_MSG_CLOSED) &&
      s_q_count > 0 && s_queue[s_q_head].msg_type != MSG_W2P_SILENT_REFRESH) {
    bool force = (s_queue[s_q_head].msg_type != MSG_W2P_INIT);
    pop_head_outbox();
    cancel_response_timer();
    s_force_next_error = false;
    if (s_error_cb) {
      s_error_cb(COMM_ERR_BT_DISCONNECTED, force);
    }
    dispatch_next_outbox();
    return;
  }
  if (reason == APP_MSG_BUSY || reason == APP_MSG_SEND_TIMEOUT) {
    schedule_retry();
  } else {
    bool should_notify = (s_q_count > 0 && s_queue[s_q_head].msg_type != MSG_W2P_SILENT_REFRESH);
    bool force = (s_q_count > 0 && s_queue[s_q_head].msg_type != MSG_W2P_INIT);
    pop_head_outbox();
    if (should_notify && s_error_cb) {
      cancel_response_timer();
      s_force_next_error = false;
      CommErrorType err = connection_service_peek_pebble_app_connection()
                              ? COMM_ERR_NO_COMPANION
                              : COMM_ERR_BT_DISCONNECTED;
      s_error_cb(err, force);
    }
    dispatch_next_outbox();
  }
}

static void pebble_app_connection_handler(bool connected) {
  if (!connected) {
    cancel_response_timer();
    s_force_next_error = false;
    if (s_error_cb) {
      s_error_cb(COMM_ERR_BT_DISCONNECTED, false);
    }
  } else {
    if (s_error_cb) {
      s_error_cb(COMM_ERR_NONE, false);
    }
    comm_send_init(store_get()->active_list_hash);
  }
}

void comm_init(void) {
  memset(s_queue, 0, sizeof(s_queue));
  s_q_head = 0;
  s_q_count = 0;
  s_in_flight = false;
  s_force_next_error = false;
  app_message_register_inbox_received(inbox_received_cb);
  app_message_register_inbox_dropped(inbox_dropped_cb);
  app_message_register_outbox_sent(outbox_sent_cb);
  app_message_register_outbox_failed(outbox_failed_cb);
  app_message_open(APPMESSAGE_INBOX_SIZE, APPMESSAGE_OUTBOX_SIZE);
  connection_service_subscribe((ConnectionHandlers){
    .pebble_app_connection_handler = pebble_app_connection_handler,
  });
}

void comm_deinit(void) {
  connection_service_unsubscribe();
  cancel_response_timer();
  if (s_retry_timer) {
    app_timer_cancel(s_retry_timer);
    s_retry_timer = NULL;
  }
  memset(s_queue, 0, sizeof(s_queue));
  s_q_head = 0;
  s_q_count = 0;
  s_in_flight = false;
  s_force_next_error = false;
  s_update_cb = NULL;
  s_error_cb = NULL;
}

void comm_set_update_callback(CommUpdateCallback callback) {
  s_update_cb = callback;
}

void comm_set_error_callback(CommErrorCallback callback) {
  s_error_cb = callback;
}

void comm_send_init(uint32_t preferred_list_hash) {
  PendingOutbox msg;
  memset(&msg, 0, sizeof(msg));
  msg.msg_type = MSG_W2P_INIT;
  msg.list_hash = preferred_list_hash;
  msg.retries_left = 3;
  enqueue_outbox(&msg, false);
}

void comm_send_select_list(uint8_t list_index, uint32_t list_hash) {
  PendingOutbox msg;
  memset(&msg, 0, sizeof(msg));
  msg.msg_type = MSG_W2P_SELECT_LIST;
  msg.list_index = list_index;
  msg.list_hash = list_hash;
  msg.retries_left = 3;
  enqueue_outbox(&msg, false);
}

void comm_send_toggle_item(uint32_t list_hash, uint32_t item_hash, bool checked) {
  PendingOutbox msg;
  memset(&msg, 0, sizeof(msg));
  msg.msg_type = MSG_W2P_TOGGLE_ITEM;
  msg.list_hash = list_hash;
  msg.item_hash = item_hash;
  msg.checked = checked ? 1 : 0;
  msg.retries_left = 3;
  enqueue_outbox(&msg, false);
}

void comm_send_add_item(uint32_t list_hash, const char *text) {
  if (!text || text[0] == '\0') return;
  PendingOutbox msg;
  memset(&msg, 0, sizeof(msg));
  msg.msg_type = MSG_W2P_ADD_ITEM;
  msg.list_hash = list_hash;
  strncpy(msg.text, text, MAX_TEXT_LEN - 1);
  msg.text[MAX_TEXT_LEN - 1] = '\0';
  msg.retries_left = 3;
  enqueue_outbox(&msg, false);
}

void comm_send_refresh(uint32_t list_hash) {
  PendingOutbox msg;
  memset(&msg, 0, sizeof(msg));
  msg.msg_type = MSG_W2P_REFRESH;
  msg.list_hash = list_hash;
  msg.retries_left = 2;
  enqueue_outbox(&msg, false);
}

void comm_send_silent_refresh(uint32_t list_hash) {
  PendingOutbox msg;
  memset(&msg, 0, sizeof(msg));
  msg.msg_type = MSG_W2P_SILENT_REFRESH;
  msg.list_hash = list_hash;
  msg.retries_left = 1;
  enqueue_outbox(&msg, true);
}
