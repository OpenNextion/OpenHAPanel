#ifndef OPEN_NEXTION_HA_STATISTICS_GRAPH_CARD_H
#define OPEN_NEXTION_HA_STATISTICS_GRAPH_CARD_H

#include "ha_entity_store.h"
#include "lvgl.h"
#include "screen_config.h"

lv_obj_t *ha_statistics_graph_card_create(lv_obj_t *parent,
    const screen_statistics_graph_card_data_t *data);
int32_t ha_statistics_graph_card_height(const screen_statistics_graph_card_data_t *data);
void ha_statistics_graph_card_apply_theme(lv_obj_t *root);
/* Reformat axis labels after the device language changes. */
void ha_statistics_graph_card_refresh_language(lv_obj_t *root);
/* Bind every configured entity to the live state subscription. */
size_t ha_statistics_graph_card_set_entity_store(lv_obj_t *root,
                                                ha_entity_store_t *store);
/* Called on the LVGL thread when a configured HA entity state changes. */
void ha_statistics_graph_card_refresh_entity(lv_obj_t *root,
                                              const char *entity_id);

#endif
