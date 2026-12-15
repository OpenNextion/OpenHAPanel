#ifndef OPEN_NEXTION_MAIN_SCREEN_HA_ENERGY_DISTRIBUTION_CARD_H
#define OPEN_NEXTION_MAIN_SCREEN_HA_ENERGY_DISTRIBUTION_CARD_H

#include "ha_energy_store.h"
#include "lvgl.h"
#include "screen_config.h"

#ifdef __cplusplus
extern "C" {
#endif

LV_ATTRIBUTE_EXTERN_DATA extern const lv_obj_class_t
    ha_energy_distribution_card_class;

/** Create a read-only Energy Distribution card owned by parent. */
lv_obj_t *ha_energy_distribution_card_create(
    lv_obj_t *parent, const screen_energy_distribution_data_t *config);

/** Apply the latest derived Energy Store snapshot to the static diagram. */
void ha_energy_distribution_card_update(lv_obj_t *obj,
                                        ha_energy_store_t *store);

/** Reapply the current light/dark palette without rebuilding the card. */
void ha_energy_distribution_card_apply_theme(lv_obj_t *obj);

/** Exact pixel height requested by the current title/state/topology. */
int32_t ha_energy_distribution_card_get_natural_height(lv_obj_t *obj);

#ifdef __cplusplus
}
#endif

#endif
