#ifndef HA_UI_FONT_H
#define HA_UI_FONT_H

#include <stdbool.h>

#include "lvgl.h"

const lv_font_t *ha_ui_font_regular(uint32_t size);
const lv_font_t *ha_ui_font_medium(uint32_t size);

/**
 * Publish whether the optional on-filesystem TTF fallback is ready for use.
 * This may be called by the background font installer from a non-LVGL task.
 */
void ha_ui_font_set_ttf_available(bool available);

/**
 * Attach a newly available TTF fallback to bitmap fonts that are already in
 * use. Must be called from the LVGL task (or while holding its lock).
 *
 * @return true when at least one existing font was updated.
 */
bool ha_ui_font_refresh_fallbacks(void);

#endif
