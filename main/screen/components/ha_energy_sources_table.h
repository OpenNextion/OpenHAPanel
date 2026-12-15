#ifndef OPEN_NEXTION_MAIN_SCREEN_HA_ENERGY_SOURCES_TABLE_H
#define OPEN_NEXTION_MAIN_SCREEN_HA_ENERGY_SOURCES_TABLE_H

#include "ha_energy_store.h"
#include "lvgl.h"
#include "screen_config.h"

#ifdef __cplusplus
extern "C" {
#endif

LV_ATTRIBUTE_EXTERN_DATA extern const lv_obj_class_t ha_energy_sources_table_class;

/** Create a read-only Energy Sources Table card owned by parent. */
lv_obj_t *ha_energy_sources_table_create(
    lv_obj_t *parent, const screen_energy_sources_table_data_t *config);

/** Rebuild the bounded table from the latest Store snapshot. */
void ha_energy_sources_table_update(lv_obj_t *obj, ha_energy_store_t *store);

/** Reapply the current light/dark palette to the card and its rows. */
void ha_energy_sources_table_apply_theme(lv_obj_t *obj);

/** Exact pixel height requested by the card for the current table contents. */
int32_t ha_energy_sources_table_get_natural_height(lv_obj_t *obj);

#ifdef __cplusplus
}
#endif

#endif
