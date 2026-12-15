#include "switch_feature_handler.h"

#include <string.h>

#include "app.h"
#include "assets/ha_ui_assets.h"
#include "assets/mdi_symbol_def.h"
#include "common/ha_control_button_group/ha_control_button_group.h"
#include "common/ha_control_toggle/ha_control_toggle.h"
#include "esp_log.h"

static const char *TAG = "switch_feature_handler";

#define SWITCH_GLYPH_SIZE   14
#define SWITCH_GLYPH_STROKE 2

/* Light-mode toggle colours matching the switch detail page. */
#if LV_COLOR_DEPTH < 24
#define SWITCH_TOGGLE_TRACK_OFF_LIGHT      0xE3E3E3
#else
#define SWITCH_TOGGLE_TRACK_OFF_LIGHT      0xECECEC
#endif
#define SWITCH_TOGGLE_TRACK_ON_LIGHT       0xFFF3CD
#define SWITCH_TOGGLE_KNOB_OFF_LIGHT       0x9E9E9E
#define SWITCH_TOGGLE_KNOB_ON_LIGHT        0xFFC107
#define SWITCH_TOGGLE_DISABLED_TRACK_LIGHT 0xE2E4E8
#define SWITCH_TOGGLE_DISABLED_KNOB_LIGHT  0xCECECE

static bool switch_feature_supports(ha_entity_store_t *store,
                                    const char *entity_id,
                                    screen_feature_type_t type)
{
    (void)store;
    (void)entity_id;
    return type == SCREEN_FEATURE_TOGGLE;
}

static void toggle_changed(bool on, void *user_data)
{
    entity_feature_instance_t *instance = user_data;
    if (!instance || !instance->entity_id) {
        return;
    }
    ha_entity_store_t *store = app_get_ha_entity_store();
    ha_entity_snapshot_t snapshot = {0};
    if (!store ||
        ha_entity_store_get(store, instance->entity_id, &snapshot) != ESP_OK ||
        entity_handler_snapshot_is_unavailable(&snapshot)) {
        return;
    }
    const char *service = on ? "turn_on" : "turn_off";
    esp_err_t err = app_ha_call_entity_service("switch", service,
                                                instance->entity_id);
    if (err != ESP_OK) {
        ESP_LOGW(TAG, "switch.%s for %s failed: %s",
                 service, instance->entity_id, esp_err_to_name(err));
    }
}

static void build_ring(lv_obj_t *parent)
{
    lv_obj_t *ring = lv_obj_create(parent);
    lv_obj_remove_style_all(ring);
    lv_obj_remove_flag(ring, LV_OBJ_FLAG_SCROLLABLE | LV_OBJ_FLAG_CLICKABLE);
    lv_obj_set_size(ring, SWITCH_GLYPH_SIZE, SWITCH_GLYPH_SIZE);
    lv_obj_set_style_radius(ring, LV_RADIUS_CIRCLE, 0);
    lv_obj_set_style_bg_opa(ring, LV_OPA_TRANSP, 0);
    lv_obj_set_style_border_width(ring, SWITCH_GLYPH_STROKE, 0);
    lv_obj_set_style_border_color(ring, lv_color_hex(0xFFFFFF), 0);
    lv_obj_set_style_border_opa(ring, LV_OPA_COVER, 0);
    lv_obj_align(ring, LV_ALIGN_CENTER, 0, 0);
}

static void build_power_glyph(lv_obj_t *parent)
{
    lv_obj_t *box = lv_obj_create(parent);
    lv_obj_remove_style_all(box);
    lv_obj_remove_flag(box, LV_OBJ_FLAG_SCROLLABLE | LV_OBJ_FLAG_CLICKABLE);
    lv_obj_set_size(box, SWITCH_GLYPH_SIZE, SWITCH_GLYPH_SIZE);
    lv_obj_set_style_pad_all(box, 0, 0);
    lv_obj_center(box);

    build_ring(box);

    lv_obj_t *mask = lv_obj_create(box);
    lv_obj_remove_style_all(mask);
    lv_obj_remove_flag(mask, LV_OBJ_FLAG_SCROLLABLE | LV_OBJ_FLAG_CLICKABLE);
    lv_obj_set_size(mask, SWITCH_GLYPH_SIZE / 2 + 1, SWITCH_GLYPH_STROKE + 2);
    lv_obj_set_style_bg_color(mask, lv_color_hex(0xF9C000), 0);
    lv_obj_set_style_bg_opa(mask, LV_OPA_COVER, 0);
    lv_obj_align(mask, LV_ALIGN_TOP_MID, 0, -1);

    lv_obj_t *stem = lv_obj_create(box);
    lv_obj_remove_style_all(stem);
    lv_obj_remove_flag(stem, LV_OBJ_FLAG_SCROLLABLE | LV_OBJ_FLAG_CLICKABLE);
    lv_obj_set_size(stem, SWITCH_GLYPH_STROKE, 8);
    lv_obj_set_style_radius(stem, SWITCH_GLYPH_STROKE / 2, 0);
    lv_obj_set_style_bg_color(stem, lv_color_hex(0xFFFFFF), 0);
    lv_obj_set_style_bg_opa(stem, LV_OPA_COVER, 0);
    lv_obj_align(stem, LV_ALIGN_TOP_MID, 0, -2);
}

static void rebuild_icon(lv_obj_t *toggle, bool on)
{
    lv_obj_t *knob = ha_control_toggle_get_knob(toggle);
    if (!knob) {
        return;
    }
    lv_obj_clean(knob);
    if (on) {
        build_power_glyph(knob);
    } else {
        build_ring(knob);
    }
}

typedef enum {
    SWITCH_TOGGLE_CONTROL_TOGGLE = 0,
    SWITCH_TOGGLE_CONTROL_BUTTONS = 1,
} switch_toggle_control_t;

static switch_toggle_control_t switch_toggle_control_type(lv_obj_t *host)
{
    return (switch_toggle_control_t)(uintptr_t)lv_obj_get_user_data(host);
}

static void switch_toggle_set_control_type(lv_obj_t *host,
                                           switch_toggle_control_t type)
{
    lv_obj_set_user_data(host, (void *)(uintptr_t)type);
}

static bool switch_toggle_uses_buttons(ha_entity_store_t *store,
                                       const char *entity_id,
                                       const ha_entity_snapshot_t *snapshot)
{
    if (!snapshot) {
        return false;
    }
    bool assumed_state = false;
    if (store && entity_id) {
        ha_entity_store_get_attr_bool(store, entity_id, "assumed_state",
                                      &assumed_state);
    }
    return assumed_state || strcmp(snapshot->state, "unknown") == 0;
}

static void switch_delete_control(entity_feature_instance_t *instance)
{
    if (instance->control) {
        lv_obj_delete(instance->control);
        instance->control = NULL;
    }
}

static esp_err_t switch_create_toggle(entity_feature_instance_t *instance)
{
    instance->control = ha_control_toggle_create(instance->host);
    if (!instance->control) {
        return ESP_ERR_NO_MEM;
    }
    ha_control_toggle_set_light_colors(
        instance->control,
        lv_color_hex(SWITCH_TOGGLE_TRACK_OFF_LIGHT),
        lv_color_hex(SWITCH_TOGGLE_TRACK_ON_LIGHT),
        lv_color_hex(SWITCH_TOGGLE_KNOB_OFF_LIGHT),
        lv_color_hex(SWITCH_TOGGLE_KNOB_ON_LIGHT),
        lv_color_hex(SWITCH_TOGGLE_DISABLED_TRACK_LIGHT),
        lv_color_hex(SWITCH_TOGGLE_DISABLED_KNOB_LIGHT));
    ha_control_toggle_set_disabled(instance->control, true);
    ha_control_toggle_set_change_cb(instance->control, toggle_changed,
                                    instance);
    rebuild_icon(instance->control, false);
    return ESP_OK;
}

static esp_err_t switch_create_buttons(entity_feature_instance_t *instance)
{
    const ha_control_button_group_config_t config = {
        .on_symbol = MDI_SYMBOL_POWER,
        .off_symbol = MDI_SYMBOL_POWER_OFF,
        .on_active_color = 0xFFC107,
        .feature_mode = true,
    };
    instance->control = ha_control_button_group_create(instance->host, &config);
    if (!instance->control) {
        return ESP_ERR_NO_MEM;
    }
    ha_control_button_group_set_disabled(instance->control, true);
    ha_control_button_group_set_change_cb(instance->control, toggle_changed,
                                          instance);
    return ESP_OK;
}

static esp_err_t switch_feature_create(entity_feature_instance_t *instance)
{
    if (!instance || !instance->host || !instance->entity_id ||
        !instance->config ||
        instance->config->type != SCREEN_FEATURE_TOGGLE) {
        return ESP_ERR_INVALID_ARG;
    }
    switch_toggle_set_control_type(instance->host, SWITCH_TOGGLE_CONTROL_TOGGLE);
    return switch_create_toggle(instance);
}

static void switch_feature_update(entity_feature_instance_t *instance,
                                  ha_entity_store_t *store,
                                  const ha_entity_snapshot_t *snapshot)
{
    if (!instance || !instance->host) {
        return;
    }
    const bool available = store && snapshot &&
                           !entity_handler_snapshot_is_unavailable(snapshot);
    const bool on = available && snapshot &&
                    strcmp(snapshot->state, "on") == 0;

    const bool use_buttons = switch_toggle_uses_buttons(store,
                                                        instance->entity_id,
                                                        snapshot);
    const switch_toggle_control_t current =
        switch_toggle_control_type(instance->host);
    if (use_buttons && current != SWITCH_TOGGLE_CONTROL_BUTTONS) {
        switch_delete_control(instance);
        if (switch_create_buttons(instance) != ESP_OK) {
            return;
        }
        switch_toggle_set_control_type(instance->host,
                                       SWITCH_TOGGLE_CONTROL_BUTTONS);
    } else if (!use_buttons && current != SWITCH_TOGGLE_CONTROL_TOGGLE) {
        switch_delete_control(instance);
        if (switch_create_toggle(instance) != ESP_OK) {
            return;
        }
        switch_toggle_set_control_type(instance->host,
                                       SWITCH_TOGGLE_CONTROL_TOGGLE);
    }

    if (!instance->control) {
        return;
    }
    if (use_buttons) {
        const bool state_unknown = snapshot &&
                                   strcmp(snapshot->state, "unknown") == 0;
        ha_control_button_group_set_state(instance->control,
                                          !state_unknown, on);
        ha_control_button_group_set_disabled(
            instance->control,
            entity_handler_snapshot_is_service_unavailable(snapshot));
    } else {
        ha_control_toggle_set_active_color(instance->control,
                                           lv_color_hex(0xFFC107));
        ha_control_toggle_set_value(instance->control, on, LV_ANIM_ON);
        ha_control_toggle_set_disabled(instance->control, !available);
        rebuild_icon(instance->control, on);
    }
}

static void switch_feature_apply_theme(entity_feature_instance_t *instance)
{
    if (!instance || !instance->control) {
        return;
    }
    if (switch_toggle_control_type(instance->host) ==
        SWITCH_TOGGLE_CONTROL_BUTTONS) {
        ha_control_button_group_refresh_theme(instance->control);
    } else {
        ha_control_toggle_refresh_theme(instance->control);
    }
}

const entity_feature_handler_t switch_feature_handler = {
    .supports = switch_feature_supports,
    .create = switch_feature_create,
    .update = switch_feature_update,
    .apply_theme = switch_feature_apply_theme,
};
