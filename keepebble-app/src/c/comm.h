#pragma once

#include <stdbool.h>
#include <stdint.h>

typedef void (*CommUpdateCallback)(void);

typedef enum {
  COMM_ERR_NONE = 0,
  COMM_ERR_BT_DISCONNECTED = 1,
  COMM_ERR_NO_COMPANION = 2,
} CommErrorType;

typedef void (*CommErrorCallback)(CommErrorType error, bool force_show);

void comm_init(void);
void comm_deinit(void);
void comm_set_update_callback(CommUpdateCallback callback);
void comm_set_error_callback(CommErrorCallback callback);

void comm_send_init(uint32_t preferred_list_hash);
void comm_send_select_list(uint8_t list_index, uint32_t list_hash);
void comm_send_toggle_item(uint32_t list_hash, uint32_t item_hash, bool checked);
void comm_send_add_item(uint32_t list_hash, const char *text);
void comm_send_refresh(uint32_t list_hash);
void comm_send_silent_refresh(uint32_t list_hash);
