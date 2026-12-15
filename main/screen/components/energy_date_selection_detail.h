#ifndef OPEN_NEXTION_MAIN_SCREEN_ENERGY_DATE_SELECTION_DETAIL_H
#define OPEN_NEXTION_MAIN_SCREEN_ENERGY_DATE_SELECTION_DETAIL_H

#include <stdbool.h>
#include "lvgl.h"

#ifdef __cplusplus
extern "C" {
#endif

/** Load the energy date selection detail page while retaining the current screen. */
bool energy_date_selection_detail_open(lv_obj_t *card);
/** Animate back to the retained screen. */
void energy_date_selection_detail_close(void);
bool energy_date_selection_detail_is_open(void);
/** Apply the selected theme to the visible detail page. */
bool energy_date_selection_detail_refresh_theme(void);
/** Refresh the formatted month label after a language change. */
void energy_date_selection_detail_refresh_language(void);
/** Tear down the detail page layout before the display resolution changes. */
bool energy_date_selection_detail_prepare_for_rotation(void);
/** Rebuild a detail page cleared by prepare_for_rotation(). */
bool energy_date_selection_detail_complete_rotation(void);

#ifdef __cplusplus
}
#endif

#endif // OPEN_NEXTION_MAIN_SCREEN_ENERGY_DATE_SELECTION_DETAIL_H
