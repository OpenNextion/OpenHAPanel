#ifdef __cplusplus
extern "C" {
#endif

#ifndef OPEN_NEXTION_MAIN_SCREEN_SCREEN_UI_H
#define OPEN_NEXTION_MAIN_SCREEN_SCREEN_UI_H

#include <stdbool.h>
#include <stddef.h>

#include "esp_err.h"
#include "ha_energy_store.h"
#include "ha_entity_store_type.h"
#include "lvgl.h"
#include "screen_config.h"
#include "screen_state.h"

typedef enum {
    SCREEN_NOTIFICATION_HA_DISCONNECTED = 1,
    SCREEN_NOTIFICATION_HA_AUTH_CANCELED,
    SCREEN_NOTIFICATION_HA_AUTH_EXPIRED,
    SCREEN_NOTIFICATION_WIFI_DISCONNECTED,
    SCREEN_NOTIFICATION_FIRMWARE_UPDATE,
    SCREEN_NOTIFICATION_COUNT,
} screen_notification_type_t;

/** Register the screen-state transition-request listener. Idempotent. */
esp_err_t screen_ui_init(void);
/** Load and stage configuration, then request scheduling through the state handler. */
esp_err_t screen_ui_reload(void);
/**
 * If the split-view home screen is currently visible, destroy it and
 * synchronously flush a black frame before the display resolution changes.
 * Other LVGL screens are left untouched. This function manages the LVGL lock.
 */
esp_err_t screen_ui_prepare_for_rotation(void);
/** Request rebuilding a home screen cleared by screen_ui_prepare_for_rotation. */
esp_err_t screen_ui_complete_rotation(void);
void clear_lvgl_screen(void);

void screen_ui_set_status_title(const char *title);
void screen_ui_set_status_time(const char *time_str);
/** Show or hide the new-firmware indicator in every system status bar. */
void screen_ui_set_ota_update_available(bool available);
/** Show or hide the Home Assistant connected indicator in every system status bar. */
void screen_ui_set_ha_connected(bool connected);
/** Show the Wi-Fi indicator only when the STA interface has a usable IP address. */
void screen_ui_set_wifi_sta_connected(bool connected);
void screen_ui_set_active_screen(int32_t screen_index);

/** Show or hide the static device-information page. */
void screen_ui_show_device_info(void);
void screen_ui_hide_device_info(void);
/** Keep the top-edge device-information gesture clear of modal screens. */
void screen_ui_refresh_device_info_gesture_area(void);
/** Reflow orientation-aware system overlays after the logical resolution changes. */
void screen_ui_apply_orientation_layout(void);

/**
 * Activate or clear a persistent system notification condition.
 * Call while holding the LVGL lock. Repeated activation is deduplicated.
 */
void screen_ui_set_notification_active(screen_notification_type_t type, bool active);

/**
 * Schedule or cancel the transient Wi-Fi-connected Toast.
 * Call while holding the LVGL lock. A scheduled Toast is shown after the HA
 * provisioning page has been created.
 */
void screen_ui_set_wifi_connected_toast_pending(bool pending);

bool screen_ui_update_badge(int32_t screen_index,
                            size_t badge_index,
                            const char *name,
                            const char *state);
size_t screen_ui_update_entity(int32_t screen_index,
                               const char *entity_id,
                               const char *name,
                               const char *state);
size_t screen_ui_update_entity_all(const char *entity_id,
                                   const char *name,
                                   const char *state);
size_t screen_ui_refresh_entity_all(ha_entity_store_t *store,
                                    const char *entity_id);
/** Refresh every rendered Energy card from its shared Store snapshot. */
size_t screen_ui_refresh_energy_all(ha_energy_store_t *store);
/** Notify every rendered subscriber in one Energy collection. */
size_t screen_ui_refresh_energy_collection(const char *collection_key,
                                           ha_energy_store_t *store);
/** Update matching date selectors without scheduling another HA fetch. */
void screen_ui_apply_energy_period(const char *collection_key,
                                   time_t start, time_t end);
/** Publish a user-selected inclusive range to every card in its collection. */
void screen_ui_select_energy_period(const char *collection_key,
                                    time_t start, time_t end);

/** Rebind rendered badges and tiles to store. Pass NULL to release all subscriptions. */
void screen_ui_set_entity_store(ha_entity_store_t *store);

#endif // OPEN_NEXTION_MAIN_SCREEN_SCREEN_UI_H

#ifdef __cplusplus
}
#endif
