#include "poi_store.h"
#include <pebble.h>
#include <string.h>

#define PERSIST_KEY_BACKLIGHT    1
#define PERSIST_KEY_HEADING_MODE 2

static ClairvoyanceState s_state;

static uint8_t normalize_heading_mode(uint8_t mode) {
  return (mode == HEADING_PHONE) ? HEADING_PHONE : HEADING_WATCH;
}

void poi_store_init(void) {
  memset(&s_state, 0, sizeof(s_state));
  s_state.range_m = 500;
  s_state.speed_tier = 0;
  s_state.heading_mode = persist_exists(PERSIST_KEY_HEADING_MODE)
      ? normalize_heading_mode((uint8_t)persist_read_int(PERSIST_KEY_HEADING_MODE))
      : HEADING_WATCH;
  s_state.keep_backlight = persist_exists(PERSIST_KEY_BACKLIGHT)
      ? persist_read_bool(PERSIST_KEY_BACKLIGHT)
      : true;
  s_state.max_pois = 24;
  s_state.status_code = STATUS_SEARCHING;
  strncpy(s_state.status_text, "Scanning nearby...", sizeof(s_state.status_text) - 1);
}

ClairvoyanceState *poi_store_get(void) {
  return &s_state;
}

static void unpack_records_into(const uint8_t *data, uint16_t len, uint8_t start_idx) {
  if (!data || len < 1) return;

  uint8_t count = data[0];
  uint16_t pos = 1;
  uint8_t parsed = start_idx;
  for (uint8_t i = 0; i < count && parsed < MAX_POIS; i++) {
    if (pos + 7 > len) break;
    uint16_t bearing = (uint16_t)data[pos] | ((uint16_t)data[pos + 1] << 8);
    uint16_t dist = (uint16_t)data[pos + 2] | ((uint16_t)data[pos + 3] << 8);
    uint8_t icon_id = data[pos + 4];
    uint8_t meta = data[pos + 5];
    uint8_t name_len = data[pos + 6];
    pos += 7;
    if (pos + name_len > len) break;

    ClairvoyancePoi *poi = &s_state.pois[parsed];
    bool is_dest = (meta & POI_FLAG_DESTINATION) != 0;
    bool is_park = (meta & POI_FLAG_PARKING) != 0;
    poi->bearing_deg = bearing % 360;
    poi->dist_m = dist;
    poi->is_destination = is_dest;
    poi->is_parking = is_park;
    poi->priority_rank = meta & 0x0F;
    if (is_park) {
      poi->icon_id = ICON_PARKING_CAR;
    } else if (is_dest) {
      poi->icon_id = (icon_id == ICON_PARKING_CAR || icon_id >= 64) ? ICON_QUEST_MARKER : icon_id;
    } else {
      poi->icon_id = (icon_id == ICON_QUEST_MARKER || icon_id == ICON_PARKING_CAR || icon_id >= 64)
          ? ICON_DEFAULT_LANDMARK
          : icon_id;
    }

    uint8_t copy_len = (name_len <= MAX_POI_NAME_BYTES) ? name_len : MAX_POI_NAME_BYTES;
    if (copy_len > 0) {
      memcpy(poi->name, &data[pos], copy_len);
    }
    poi->name[copy_len] = '\0';

    pos += name_len;
    parsed++;
  }
  s_state.poi_count = parsed;
}

void poi_store_unpack_batch(const uint8_t *data, uint16_t len) {
  if (!data || len < 1) return;
  s_state.poi_count = 0;
  unpack_records_into(data, len, 0);
}

void poi_store_append_batch(const uint8_t *data, uint16_t len) {
  if (!data || len < 1) return;
  unpack_records_into(data, len, s_state.poi_count);
}

void poi_store_set_max_pois(uint8_t max_pois) {
  if (max_pois < 6) max_pois = 6;
  if (max_pois > MAX_POIS) max_pois = MAX_POIS;
  s_state.max_pois = max_pois;
}

void poi_store_set_heading_mode(uint8_t heading_mode) {
  uint8_t norm = normalize_heading_mode(heading_mode);
  if (s_state.heading_mode != norm || !persist_exists(PERSIST_KEY_HEADING_MODE)) {
    s_state.heading_mode = norm;
    persist_write_int(PERSIST_KEY_HEADING_MODE, norm);
  }
}

void poi_store_set_keep_backlight(bool enabled) {
  if (s_state.keep_backlight != enabled || !persist_exists(PERSIST_KEY_BACKLIGHT)) {
    s_state.keep_backlight = enabled;
    persist_write_bool(PERSIST_KEY_BACKLIGHT, enabled);
  }
}

void poi_store_set_state(int16_t declination_deg, uint16_t range_m,
                         uint8_t speed_tier, uint8_t heading_mode) {
  s_state.declination_deg = declination_deg;
  s_state.range_m = (range_m >= 50) ? range_m : 500;
  s_state.speed_tier = speed_tier;
  poi_store_set_heading_mode(heading_mode);
}

void poi_store_set_phone_heading(uint16_t heading_deg) {
  s_state.phone_heading_deg = heading_deg % 360;
  s_state.has_phone_heading = true;
}

void poi_store_set_status(uint8_t status_code, const char *text) {
  s_state.status_code = status_code;
  if (text) {
    strncpy(s_state.status_text, text, sizeof(s_state.status_text) - 1);
    s_state.status_text[sizeof(s_state.status_text) - 1] = '\0';
  } else {
    s_state.status_text[0] = '\0';
  }
}
