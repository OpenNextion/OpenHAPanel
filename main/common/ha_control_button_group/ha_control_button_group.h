// main/common/ha_control_button_group/ha_control_button_group.h
#ifndef OPEN_NEXTION_HA_CONTROL_BUTTON_GROUP_H
#define OPEN_NEXTION_HA_CONTROL_BUTTON_GROUP_H

#include <stdbool.h>
#include <stdint.h>
#include "lvgl.h"

/**
 * Generic two-button (on/off) power control.
 *
 * Domain handlers render this instead of a single toggle when an entity reports
 * assumed_state: true (or its state is unknown), because a toggle is ambiguous
 * in that situation while explicit on/off buttons always express intent.
 */
typedef void (*ha_control_button_group_change_cb_t)(bool on, void *user_data);

typedef struct {
    /** MDI symbol drawn on the "on" button. */
    const char *on_symbol;
    /** MDI symbol drawn on the "off" button. */
    const char *off_symbol;
    /** Active background colour of the "on" button (both themes). */
    uint32_t on_active_color;
    /**
     * Compact horizontal tile-feature layout. When true the buttons are laid
     * out side by side (off first, on second), fill the parent and use the
     * tile-feature palette instead of the detail-page palette.
     */
    bool feature_mode;
} ha_control_button_group_config_t;

lv_obj_t *ha_control_button_group_create(
    lv_obj_t *parent,
    const ha_control_button_group_config_t *config);
void ha_control_button_group_set_height(lv_obj_t *obj, int32_t height);
void ha_control_button_group_set_state(lv_obj_t *obj, bool known, bool on);
void ha_control_button_group_set_disabled(lv_obj_t *obj, bool disabled);
void ha_control_button_group_set_active_color(lv_obj_t *obj, lv_color_t color);
void ha_control_button_group_refresh_theme(lv_obj_t *obj);
void ha_control_button_group_set_change_cb(
    lv_obj_t *obj,
    ha_control_button_group_change_cb_t callback,
    void *user_data);

#endif // OPEN_NEXTION_HA_CONTROL_BUTTON_GROUP_H
