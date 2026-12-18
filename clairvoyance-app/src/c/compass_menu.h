#pragma once

#include <stdint.h>

typedef void (*CompassMenuFindNewCb)(void);
typedef void (*CompassMenuRefreshCb)(void);
typedef void (*CompassMenuSaveParkingCb)(void);
typedef void (*CompassMenuMaxPoisCb)(uint8_t new_max);

void compass_menu_show(CompassMenuFindNewCb find_new_cb,
                       CompassMenuRefreshCb refresh_cb,
                       CompassMenuSaveParkingCb save_parking_cb,
                       CompassMenuMaxPoisCb max_pois_cb);
void compass_menu_deinit(void);
