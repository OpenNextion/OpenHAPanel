#ifndef OPEN_NEXTION_MAIN_SCREEN_HA_ENERGY_DATE_SELECTION_CARD_H
#define OPEN_NEXTION_MAIN_SCREEN_HA_ENERGY_DATE_SELECTION_CARD_H

#include <stdbool.h>
#include <stddef.h>
#include <time.h>

#include "lvgl.h"

#ifdef __cplusplus
extern "C" {
#endif

/** Preferred height of the card inside the main view card grid. */
#define HA_ENERGY_DATE_SELECTION_CARD_HEIGHT 68
/** Preset value used when the current range was not produced by a preset. */
#define HA_ENERGY_DATE_SELECTION_CARD_NO_PRESET (-1)

LV_ATTRIBUTE_EXTERN_DATA extern const lv_obj_class_t ha_energy_date_selection_card_class;

typedef void (*ha_energy_date_selection_card_body_click_cb_t)(lv_obj_t *card,
                                                              void *user_data);
typedef void (*ha_energy_date_selection_card_range_changed_cb_t)(
    lv_obj_t *card, time_t start, time_t end, void *user_data);

/** Create an energy date selection card owned by parent. Delete it with lv_obj_delete(). */
lv_obj_t *ha_energy_date_selection_card_create(lv_obj_t *parent);
/** Reapply theme-dependent surface, text and icon colors. */
void ha_energy_date_selection_card_apply_theme(lv_obj_t *obj);
/** Set the callback for clicks on the card outside the arrow hit areas. */
void ha_energy_date_selection_card_set_body_click_cb(lv_obj_t *obj,
                                                     ha_energy_date_selection_card_body_click_cb_t callback,
                                                     void *user_data);
/** Select a single day as a whole-day range (1-based month/day). */
void ha_energy_date_selection_card_set_day(lv_obj_t *obj,
                                           unsigned year,
                                           unsigned month,
                                           unsigned day);
/** Read or commit the inclusive local-time selection. */
bool ha_energy_date_selection_card_get_range(lv_obj_t *obj,
                                             time_t *start, time_t *end);
void ha_energy_date_selection_card_set_range(lv_obj_t *obj,
                                             time_t start, time_t end);
/** Commit a user selection and notify its collection owner. */
void ha_energy_date_selection_card_select_range(lv_obj_t *obj,
                                                time_t start, time_t end);
/** Read or commit the preset index that produced the current selection. */
int ha_energy_date_selection_card_get_selected_preset(lv_obj_t *obj);
void ha_energy_date_selection_card_set_selected_preset(lv_obj_t *obj,
                                                       int preset);
void ha_energy_date_selection_card_set_range_changed_cb(
    lv_obj_t *obj, ha_energy_date_selection_card_range_changed_cb_t callback,
    void *user_data);
/** Reformat the date label from the selected range (e.g. after a language change). */
void ha_energy_date_selection_card_refresh_date(lv_obj_t *obj);
/** Re-select today from the system clock (e.g. after time synchronization). */
void ha_energy_date_selection_card_refresh_today(lv_obj_t *obj);
/** Copy the locale-aware text of the currently selected day into buf. */
bool ha_energy_date_selection_card_get_date_text(lv_obj_t *obj,
                                                 char *buf,
                                                 size_t size);

#ifdef __cplusplus
}
#endif

#endif // OPEN_NEXTION_MAIN_SCREEN_HA_ENERGY_DATE_SELECTION_CARD_H
