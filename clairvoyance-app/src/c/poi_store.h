#pragma once

#include <stdbool.h>
#include <stdint.h>
#include "protocol.h"

typedef struct {
  uint16_t bearing_deg;
  uint16_t dist_m;
  uint8_t icon_id;
  uint8_t priority_rank;
  bool is_destination;
  bool is_parking;
  char name[MAX_POI_NAME_BYTES + 1];
} ClairvoyancePoi;

typedef struct {
  ClairvoyancePoi pois[MAX_POIS];
  uint8_t poi_count;
  int16_t declination_deg;
  uint16_t range_m;
  uint8_t speed_tier;
  uint8_t heading_mode;
  uint16_t phone_heading_deg;
  bool has_phone_heading;
  bool keep_backlight;
  uint8_t max_pois;
  uint8_t status_code;
  char status_text[36];
} ClairvoyanceState;

void poi_store_init(void);
ClairvoyanceState *poi_store_get(void);
void poi_store_unpack_batch(const uint8_t *data, uint16_t len);
void poi_store_append_batch(const uint8_t *data, uint16_t len);
void poi_store_set_max_pois(uint8_t max_pois);
void poi_store_set_heading_mode(uint8_t heading_mode);
void poi_store_set_keep_backlight(bool enabled);
void poi_store_set_state(int16_t declination_deg, uint16_t range_m,
                         uint8_t speed_tier, uint8_t heading_mode);
void poi_store_set_phone_heading(uint16_t heading_deg);
void poi_store_set_status(uint8_t status_code, const char *text);
