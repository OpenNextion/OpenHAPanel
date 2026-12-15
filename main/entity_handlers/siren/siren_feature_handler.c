#include "siren_feature_handler.h"

#include <string.h>

#include "app.h"
#include "assets/mdi_symbol_def.h"
#include "common/ha_control_button_group/ha_control_button_group.h"
#include "common/ha_control_toggle/ha_control_toggle.h"
#include "esp_log.h"

static const char *TAG = "siren_feature_handler";

static bool siren_feature_supports(ha_entity_store_t *store,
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
    esp_err_t err = app_ha_call_entity_service("siren", service,
                                                instance->entity_id);
    if (err != ESP_OK) {
        ESP_LOGW(TAG, "siren.%s for %s failed: %s",
                 service, instance->entity_id, esp_err_to_name(err));
    }
}

typedef enum {
    SIREN_TOGGLE_CONTROL_TOGGLE = 0,
    SIREN_TOGGLE_CONTROL_BUTTONS = 1,
} siren_toggle_control_t;

static siren_toggle_control_t siren_toggle_control_type(lv_obj_t *host)
{
    return (siren_toggle_control_t)(uintptr_t)lv_obj_get_user_data(host);
}

static void siren_toggle_set_control_type(lv_obj_t *host,
                                          siren_toggle_control_t type)
{
    lv_obj_set_user_data(host, (void *)(uintptr_t)type);
}

static bool siren_toggle_uses_buttons(ha_entity_store_t *store,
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

static void siren_delete_control(entity_feature_instance_t *instance)
{
    if (instance->control) {
        lv_obj_delete(instance->control);
        instance->control = NULL;
    }
}

static esp_err_t siren_create_toggle(entity_feature_instance_t *instance)
{
    instance->control = ha_control_toggle_create(instance->host);
    if (!instance->control) {
        return ESP_ERR_NO_MEM;
    }
    ha_control_toggle_set_disabled(instance->control, true);
    ha_control_toggle_set_change_cb(instance->control, toggle_changed,
                                    instance);
    ha_control_toggle_set_icon_text(instance->control, MDI_SYMBOL_VOLUME_OFF);
    ha_control_toggle_set_light_colors(instance->control,
#if LV_COLOR_DEPTH < 24
                                       lv_color_hex(0xE3E3E3),
#else
                                       lv_color_hex(0xECECEC),
#endif
                                       lv_color_hex(0xFDD9D7),
                                       lv_color_hex(0x999999),
                                       lv_color_hex(0xF44336),
                                       lv_color_hex(0xE2E4E8),
                                       lv_color_hex(0xCECECE));
    return ESP_OK;
}

static esp_err_t siren_create_buttons(entity_feature_instance_t *instance)
{
    const ha_control_button_group_config_t config = {
        .on_symbol = MDI_SYMBOL_VOLUME_HIGH,
        .off_symbol = MDI_SYMBOL_VOLUME_OFF,
        .on_active_color = 0xF44336,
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

static esp_err_t siren_feature_create(entity_feature_instance_t *instance)
{
    if (!instance || !instance->host || !instance->entity_id ||
        !instance->config ||
        instance->config->type != SCREEN_FEATURE_TOGGLE) {
        return ESP_ERR_INVALID_ARG;
    }
    siren_toggle_set_control_type(instance->host,
                                  SIREN_TOGGLE_CONTROL_TOGGLE);
    return siren_create_toggle(instance);
}

static void siren_feature_update(entity_feature_instance_t *instance,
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

    const bool use_buttons = siren_toggle_uses_buttons(store,
                                                       instance->entity_id,
                                                       snapshot);
    const siren_toggle_control_t current =
        siren_toggle_control_type(instance->host);
    if (use_buttons && current != SIREN_TOGGLE_CONTROL_BUTTONS) {
        siren_delete_control(instance);
        if (siren_create_buttons(instance) != ESP_OK) {
            return;
        }
        siren_toggle_set_control_type(instance->host,
                                      SIREN_TOGGLE_CONTROL_BUTTONS);
    } else if (!use_buttons && current != SIREN_TOGGLE_CONTROL_TOGGLE) {
        siren_delete_control(instance);
        if (siren_create_toggle(instance) != ESP_OK) {
            return;
        }
        siren_toggle_set_control_type(instance->host,
                                      SIREN_TOGGLE_CONTROL_TOGGLE);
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
                                           lv_color_hex(0xF44336));
        ha_control_toggle_set_value(instance->control, on, LV_ANIM_ON);
        ha_control_toggle_set_disabled(instance->control, !available);
        ha_control_toggle_set_icon_text(instance->control,
                                        on ? MDI_SYMBOL_VOLUME_HIGH
                                           : MDI_SYMBOL_VOLUME_OFF);
    }
}

static void siren_feature_apply_theme(entity_feature_instance_t *instance)
{
    if (!instance || !instance->control) {
        return;
    }
    if (siren_toggle_control_type(instance->host) ==
        SIREN_TOGGLE_CONTROL_BUTTONS) {
        ha_control_button_group_refresh_theme(instance->control);
    } else {
        ha_control_toggle_refresh_theme(instance->control);
    }
}

const entity_feature_handler_t siren_feature_handler = {
    .supports = siren_feature_supports,
    .create = siren_feature_create,
    .update = siren_feature_update,
    .apply_theme = siren_feature_apply_theme,
};
