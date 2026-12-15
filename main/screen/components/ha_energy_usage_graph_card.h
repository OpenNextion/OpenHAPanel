#pragma once

#include <stddef.h>
#include <time.h>

#include "lvgl.h"
#include "screen_config.h"
#include "ha_entity_store.h"
#include "ha_energy_store.h"

lv_obj_t *ha_energy_usage_graph_card_create(
    lv_obj_t *parent, const screen_energy_usage_graph_card_data_t *config);
void ha_energy_usage_graph_card_apply_theme(lv_obj_t *root);
void ha_energy_usage_graph_card_set_period(lv_obj_t *root,
                                           time_t start, time_t end);
/** Release handles from the old Entity Store and optionally bind a new one. */
size_t ha_energy_usage_graph_card_set_entity_store(lv_obj_t *root,
                                                   ha_entity_store_t *store);
/** Refresh this graph when its shared Energy collection publishes a revision. */
void ha_energy_usage_graph_card_refresh(lv_obj_t *root,
                                       ha_energy_store_t *store);
