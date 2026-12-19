#pragma once

#include <stdint.h>

typedef void (*CompassMenuFindNewCb)(void);
typedef void (*CompassMenuSaveParkingCb)(void);
typedef void (*CompassMenuHeadingModeCb)(uint8_t new_mode);
typedef void (*CompassMenuMaxPoisCb)(uint8_t new_max);
typedef void (*CompassMenuRefreshCb)(void);

void compass_menu_show(CompassMenuFindNewCb find_new_cb,
                       CompassMenuSaveParkingCb save_parking_cb,
                       CompassMenuHeadingModeCb heading_mode_cb,
                       CompassMenuMaxPoisCb max_pois_cb,
                       CompassMenuRefreshCb refresh_cb);
void compass_menu_deinit(void);
