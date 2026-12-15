#ifndef HA_FREETYPE_PSRAM_H
#define HA_FREETYPE_PSRAM_H

#include <stdbool.h>

/** Load the UI TTF into PSRAM without creating any LVGL/FreeType objects. */
bool ha_freetype_preload_psram(void);

#endif
