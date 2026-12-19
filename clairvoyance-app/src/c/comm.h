#pragma once

#include <stdbool.h>
#include <stdint.h>

typedef void (*ClairvoyanceDataCb)(void);
typedef void (*ClairvoyanceHeadingCb)(uint16_t phone_heading_deg);

void comm_init(void);
void comm_deinit(void);
void comm_set_callbacks(ClairvoyanceDataCb data_cb, ClairvoyanceHeadingCb heading_cb);

void comm_send_start(void);
void comm_send_refresh(void);
void comm_send_stop(void);
void comm_send_set_range(uint16_t range_m);
void comm_send_set_dest(uint8_t poi_index);
void comm_send_clear_dest(void);
void comm_send_find_new(void);
void comm_send_set_max_pois(uint8_t max_pois);
void comm_send_save_parking(void);
void comm_send_set_heading_mode(uint8_t heading_mode);
