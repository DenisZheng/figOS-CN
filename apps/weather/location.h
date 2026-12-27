#pragma once
#include "figos.h"

extern const fig_menu_t WEATHER_PLACES;
extern const fig_menu_t WEATHER_SETTINGS;
void weather_location_start(void);
void weather_location_step(void);
const char *weather_place_label(const char *name);
