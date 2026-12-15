#include "ui_i18n.h"
#include "ha_ui_font.h"
#include "i18n.h"
#include "screen_ui.h"
#include "app.h"

#include <inttypes.h>
#include <stdio.h>
#include <string.h>
#include <time.h>

#include "cJSON.h"
#include "assets/ha_ui_assets.h"
#include "components/badge_display.h"
#include "components/main_view.h"
#include "components/ha_statistics_chart.h"
#include "components/notification.h"
#include "components/ap_provisioning_view.h"
#include "components/energy_date_selection_detail.h"
#include "components/forgot_password_view.h"
#include "components/ha_provisioning_view.h"
#include "components/more_info_screen.h"
#include "components/reset_password_view.h"
#include "components/screen_device_info.h"
#include "components/screen_indicator.h"
#include "components/screen_ota_update.h"
#include "components/system_status_bar.h"
#include "components/toast.h"
#include "esp_app_desc.h"
#include "esp_log.h"
#include "esp_netif.h"
#include "esp_netif_ip_addr.h"
#include "esp_wifi.h"
#include "esp_event.h"
#include "esp_lvgl_port.h"
#include "firmware_auto_check.h"
#include "firmware_update.h"
#include "freertos/FreeRTOS.h"
#include "ha_entity_store.h"
#include "lwip/ip4_addr.h"
#include "network.h"
#include "network_wifi_ap.h"
#include "screen.h"
#include "screen_theme.h"
#include "sys_time_api.h"
#include "ui_preferences.h"
#include "webserver_config_forget_password.h"

#define SCREEN_DEVICE_INFO_GESTURE_HEIGHT 44
#define SCREEN_DEVICE_INFO_REFRESH_MS 1000
#define SCREEN_MANUAL_OTA_START_DELAY_MS 150
#define SCREEN_DEFAULT_CONTENT_WIDTH 280
#define SCREEN_PAGE_GESTURE_RELEASE_POLL_MS 20
#define SCREEN_HOME_CARD_BUILD_INTERVAL_MS 40
#if LV_COLOR_DEPTH < 24
#define SCREEN_HOME_LIGHT_BG_COLOR 0xE8E8E8
#define SCREEN_HOME_DARK_BG_COLOR 0x000000
#else
#define SCREEN_HOME_LIGHT_BG_COLOR 0xFAFAFA
#define SCREEN_HOME_DARK_BG_COLOR 0x111111
#endif

typedef struct {
    lv_color_t bg_color;
    lv_style_t home_text_style;
    bool home_text_style_initialized;
    lv_obj_t *root_screen;
    const screen_config_t *config;
    system_status_bar_t *status_bar;
    screen_device_info_t *device_info;
    screen_ota_update_t *ota_update;
    lv_obj_t *device_info_gesture_area;
    lv_timer_t *device_info_refresh_timer;
    lv_timer_t *manual_ota_start_timer;
    lv_timer_t *page_gesture_release_timer;
    lv_timer_t *home_card_build_timer;
    lv_obj_t *ha_provisioning_root;
    lv_obj_t *ap_provisioning_root;
    lv_obj_t *forgot_password_root;
    lv_obj_t *reset_password_root;
    lv_obj_t *tileview;
    lv_obj_t *home_loading_overlay;
    lv_obj_t *home_loading_icon;
    screen_indicator_t *screen_indicator;
    lv_obj_t **tiles;
    main_view_t **main_views;
    size_t page_count;
    size_t active_page;
    size_t home_card_build_page;
    bool home_cards_building;
    lv_indev_t *page_gesture_indev;
    bool page_gesture_handled;
    bool manual_ota_active;
    bool manual_ota_retry_check;
    bool manual_ota_activation_requested;
    bool manual_ota_reboot_requested;
    bool manual_ota_retry_activation;
    bool manual_ota_failure_visible;
    bool manual_ota_failed_candidate_visible;
    char manual_ota_failed_candidate_text[64];
    bool background_ota_check_feedback;
} screen_ctx_t;

static screen_ctx_t *s_screen_ctx = NULL;
static screen_config_t s_screen_config = {0};
static screen_config_t s_pending_screen_config = {0};
static bool s_config_update_pending;
static bool s_state_handler_registered;
static bool s_orientation_handler_registered;
static bool s_theme_handler_registered;
static bool s_time_sync_handler_registered;
static uint32_t s_notification_active_mask;
static uint32_t s_notification_dismissed_mask;
static notification_t *s_active_notification;
static screen_notification_type_t s_visible_notification;
static bool s_wifi_connected_toast_pending;
static toast_t *s_wifi_connected_toast;
static bool s_ha_swipe_hint_seen;
static bool s_ha_swipe_hint_state_loaded;
static bool s_device_info_ota_result_dismissed;
static uint32_t s_device_info_ota_result_revision;
static bool s_device_info_manual_ota_check_active;
static bool s_device_info_manual_ota_result_visible;
static uint32_t s_device_info_manual_ota_result_revision;
static bool s_rotation_home_rebuild_pending;
static bool s_rotation_home_rebuild_deferred;
static bool s_rotation_restore_screen_pending;
static bool s_rotation_device_info_rebuild_pending;
static int32_t s_rotation_restore_screen_index;
static const char *TAG = "screen_ui";
static lv_timer_t *s_language_timer;
static uint32_t s_rendered_language_revision;
static bool s_language_detail_pending;
static bool s_theme_apply_pending;
static bool s_rotation_apply_pending;
static void screen_ui_language_timer_cb(lv_timer_t *timer);
static void screen_ui_apply_theme_async(void *user_data);
static void screen_ui_complete_rotation_async(void *user_data);
static void screen_ui_theme_event_handler(void *arg,
                                          esp_event_base_t event_base,
                                          int32_t event_id,
                                          void *event_data);
static void screen_ui_time_sync_event_handler(void *arg,
                                              esp_event_base_t event_base,
                                              int32_t event_id,
                                              void *event_data);

static screen_ctx_t *screen_ctx_create(void);
static void screen_ctx_destroy(screen_ctx_t *ctx);
static void screen_ui_destroy_current(void);
static bool screen_ui_create_system_layer(void);
static bool screen_create_device_info_view(screen_ctx_t *ctx);
static bool screen_create_device_info_gesture_area(screen_ctx_t *ctx);
static void screen_destroy_device_info_view(screen_ctx_t *ctx);
static esp_err_t screen_complete_device_info_rotation(void);
static void screen_ui_apply_pending_config(void);
static void screen_ui_render_ap_provisioning_page(void);
static void screen_ui_render_centered_label(const char *text);
static void screen_ui_sync_notification(void);
static void screen_ui_sync_wifi_connected_toast(void);
static void screen_ui_wifi_connected_toast_closed_cb(toast_t *toast,
                                                     void *user_data);
static void screen_ui_load_ha_swipe_hint_state(void);
static void screen_ui_ha_swipe_hint_dismissed_cb(void *user_data);
static screen_notification_type_t screen_ui_select_notification(void);
static void screen_ui_notification_closed_cb(notification_t *notification,
                                             notification_close_reason_t reason,
                                             void *user_data);
static void screen_ui_notification_swipe_down_cb(notification_t *notification,
                                                 void *user_data);
static void screen_ui_build_wifi_notification_description(char *output, size_t output_size);
static void screen_render(const screen_config_t *config);
static bool screen_ui_can_enter_page(screen_page_t page);
static void screen_ui_enter_page(screen_page_t page);
static void screen_ui_state_event_handler(void *arg,
                                          esp_event_base_t event_base,
                                          int32_t event_id,
                                          void *event_data);
static void screen_ui_orientation_event_handler(void *arg,
                                                esp_event_base_t event_base,
                                                int32_t event_id,
                                                void *event_data);
static void screen_ui_root_screen_event_cb(lv_event_t *event);
static void screen_create_components(screen_ctx_t *ctx, lv_obj_t *screen, const screen_config_t *config);
static void screen_ui_apply_home_theme(screen_ctx_t *ctx);
static void screen_ui_create_home_loading(screen_ctx_t *ctx, lv_obj_t *screen);
static void screen_ui_layout_home_loading(screen_ctx_t *ctx);
static void screen_ui_sync_home_loading(void);
static void screen_ui_home_card_build_timer_cb(lv_timer_t *timer);
static void screen_ui_finish_home_card_build(screen_ctx_t *ctx);
static void screen_create_status_bar(screen_ctx_t *ctx, lv_obj_t *screen);
static void screen_create_pages(screen_ctx_t *ctx, lv_obj_t *screen, const screen_config_t *config);
static void screen_create_indicator(screen_ctx_t *ctx, lv_obj_t *screen);
static void screen_create_default_content(screen_ctx_t *ctx,
                                          lv_obj_t *parent,
                                          lv_coord_t y_offset);
static bool screen_view_has_badges_or_entities(const screen_view_t *view);
static void screen_create_device_info(screen_ctx_t *ctx);
static bool screen_device_info_is_available(void);
static void screen_update_device_info(screen_ctx_t *ctx);
static void screen_device_info_refresh_timer_cb(lv_timer_t *timer);
static void screen_device_info_check_update_cb(screen_device_info_t *view,
                                               void *user_data);
static void screen_device_info_upgrade_cb(screen_device_info_t *view,
                                          void *user_data);
static void screen_device_info_hidden_cb(screen_device_info_t *view,
                                         void *user_data);
static void screen_manual_ota_start_timer_cb(lv_timer_t *timer);
static void screen_manual_ota_start_install(screen_ctx_t *ctx);
static void screen_manual_ota_retry_cb(screen_ota_update_t *view,
                                       void *user_data);
static void screen_manual_ota_cancel_cb(screen_ota_update_t *view,
                                        void *user_data);
static void screen_update_manual_ota(screen_ctx_t *ctx,
                                     const firmware_update_status_t *status);
static void screen_manual_ota_show_failure(screen_ctx_t *ctx,
                                           esp_err_t error,
                                           bool retry_activation);
static bool screen_get_netif_ipv4(const char *if_key, char *output, size_t output_size);
static void screen_get_firmware_version(char *output, size_t output_size);
static void screen_get_available_firmware_version(const firmware_update_status_t *status,
                                                  char *output,
                                                  size_t output_size);
static void screen_get_staged_firmware_version(char *output, size_t output_size);
static void screen_format_target_firmware_version(const char *version,
                                                  const char *published_at,
                                                  char *output,
                                                  size_t output_size);
static int screen_month_number(const char *month_name);
static void screen_device_info_open_gesture_cb(lv_event_t *event);
static void screen_device_info_close_gesture_cb(lv_event_t *event);
static void screen_page_gesture_cb(lv_event_t *event);
static void screen_page_gesture_release_timer_cb(lv_timer_t *timer);
static lv_dir_t screen_page_scroll_dirs(size_t index, size_t count);
static void screen_tileview_event_cb(lv_event_t *event);
static void screen_update_active_page(screen_ctx_t *ctx, size_t active_page);
static bool screen_find_page_position(const screen_ctx_t *ctx, int32_t screen_index, size_t *position);

void clear_lvgl_screen(void)
{
    lv_obj_clean(lv_screen_active());
    lv_obj_clean(lv_layer_top());
    lv_obj_clean(lv_layer_sys());
    lv_obj_clean(lv_layer_bottom());
}

static void screen_render(const screen_config_t *config)
{
    if (!s_screen_ctx) {
        ESP_LOGE(TAG, "Cannot render split view without system layer");
        return;
    }

    lv_obj_t *screen = lv_screen_active();
    screen_create_components(s_screen_ctx, screen, config);
    screen_ui_create_home_loading(s_screen_ctx, screen);
    screen_ui_sync_home_loading();
    if (s_screen_ctx->home_cards_building) {
        s_screen_ctx->home_card_build_timer =
            lv_timer_create(screen_ui_home_card_build_timer_cb,
                            SCREEN_HOME_CARD_BUILD_INTERVAL_MS,
                            s_screen_ctx);
        if (!s_screen_ctx->home_card_build_timer) {
            ESP_LOGW(TAG, "Failed to defer home cards; building them now");
            while (s_screen_ctx->home_cards_building) {
                screen_ui_home_card_build_timer_cb(NULL);
            }
        }
    }
}

esp_err_t screen_ui_init(void)
{
    screen_ui_load_ha_swipe_hint_state();
    if (!s_language_timer) {
        if (!lvgl_port_lock(0)) return ESP_ERR_TIMEOUT;
        s_rendered_language_revision = i18n_get_revision();
        s_language_timer = lv_timer_create(screen_ui_language_timer_cb, 200, NULL);
        lvgl_port_unlock();
        if (!s_language_timer) return ESP_ERR_NO_MEM;
    }

    if (!s_state_handler_registered) {
        esp_err_t err = esp_event_handler_register(
            SCREEN_STATE_EVENT,
            SCREEN_STATE_EVENT_TRANSITION_REQUESTED,
            screen_ui_state_event_handler,
            NULL);
        if (err != ESP_OK) {
            return err;
        }
        s_state_handler_registered = true;
    }

    if (!s_orientation_handler_registered) {
        esp_err_t err = esp_event_handler_register(
            SCREEN_EVENT,
            SCREEN_EVENT_ORIENTATION_CHANGED,
            screen_ui_orientation_event_handler,
            NULL);
        if (err != ESP_OK) {
            return err;
        }
        s_orientation_handler_registered = true;
    }

    if (!s_theme_handler_registered) {
        esp_err_t err = esp_event_handler_register(
            SCREEN_THEME_EVENT,
            SCREEN_EVENT_THEME_CHANGED,
            screen_ui_theme_event_handler,
            NULL);
        if (err != ESP_OK) {
            return err;
        }
        s_theme_handler_registered = true;
    }

    if (!s_time_sync_handler_registered) {
        esp_err_t err = esp_event_handler_register(
            SYS_TIME_EVENT,
            SYS_TIME_EVENT_SYNCED,
            screen_ui_time_sync_event_handler,
            NULL);
        if (err != ESP_OK) {
            return err;
        }
        s_time_sync_handler_registered = true;
    }
    return ESP_OK;
}

esp_err_t screen_ui_reload(void)
{
    cJSON *config_json = screen_load_config();
    if (!config_json) {
        ESP_LOGE(TAG, "Failed to load screen config JSON");
        return ESP_FAIL;
    }

    screen_config_t parsed_config = {0};
    esp_err_t ret = screen_parse_config(config_json, &parsed_config);
    cJSON_Delete(config_json);
    if (ret != ESP_OK) {
        ESP_LOGE(TAG, "Failed to parse screen config JSON");
        screen_free_config(&parsed_config);
        return ret;
    }

    if (s_config_update_pending) {
        screen_free_config(&s_pending_screen_config);
    }
    s_pending_screen_config = parsed_config;
    s_config_update_pending = true;

    const bool home_screen_hidden =
        screen_state_get_current() == SCREEN_PAGE_SPLIT_VIEW &&
        s_screen_ctx && s_screen_ctx->root_screen &&
        lv_screen_active() != s_screen_ctx->root_screen;
    if (home_screen_hidden) {
        s_rotation_home_rebuild_deferred = true;
        return ESP_OK;
    }

    esp_err_t refresh_err = screen_state_request_refresh();
    if (refresh_err != ESP_OK && refresh_err != ESP_ERR_INVALID_STATE) {
        ESP_LOGE(TAG, "Failed to request screen refresh: %s", esp_err_to_name(refresh_err));
        return refresh_err;
    }
    return ESP_OK;
}

esp_err_t screen_ui_prepare_for_rotation(void)
{
    if (!lvgl_port_lock(0)) {
        return ESP_ERR_TIMEOUT;
    }

    s_rotation_home_rebuild_pending = false;
    s_rotation_restore_screen_pending = false;
    s_rotation_device_info_rebuild_pending = false;
    if (more_info_screen_prepare_for_rotation()) {
        if (s_screen_ctx && s_screen_ctx->device_info) {
            screen_destroy_device_info_view(s_screen_ctx);
            s_rotation_device_info_rebuild_pending = true;
        }
        lv_refr_now(lv_display_get_default());
        lvgl_port_unlock();
        return ESP_OK;
    }
    if (energy_date_selection_detail_prepare_for_rotation()) {
        lv_refr_now(lv_display_get_default());
        lvgl_port_unlock();
        return ESP_OK;
    }

    const bool home_screen_visible =
        screen_state_get_current() == SCREEN_PAGE_SPLIT_VIEW &&
        s_screen_ctx && s_screen_ctx->root_screen &&
        lv_screen_active() == s_screen_ctx->root_screen;
    if (!home_screen_visible) {
        lvgl_port_unlock();
        return ESP_OK;
    }

    s_rotation_home_rebuild_pending = true;
    if (s_screen_ctx->config &&
        s_screen_ctx->active_page < s_screen_ctx->page_count) {
        s_rotation_restore_screen_index =
            s_screen_ctx->config->screens[s_screen_ctx->active_page].index;
        s_rotation_restore_screen_pending = true;
    }
    screen_ui_destroy_current();

    lv_obj_t *screen = lv_screen_active();
    lv_obj_set_style_bg_color(screen, lv_color_hex(0x000000), 0);
    lv_obj_set_style_bg_opa(screen, LV_OPA_COVER, 0);
    lv_obj_invalidate(screen);
    lv_refr_now(lv_display_get_default());
    lvgl_port_unlock();
    return ESP_OK;
}

esp_err_t screen_ui_complete_rotation(void)
{
    esp_err_t more_info_err = ESP_OK;
    if (more_info_screen_is_open()) {
        if (lvgl_port_lock(0)) {
            more_info_err = screen_complete_device_info_rotation();
            more_info_screen_complete_rotation();
            lvgl_port_unlock();
        }
        else {
            more_info_err = ESP_ERR_TIMEOUT;
        }
    }
    if (energy_date_selection_detail_is_open()) {
        if (lvgl_port_lock(0)) {
            energy_date_selection_detail_complete_rotation();
            lvgl_port_unlock();
        }
        else {
            more_info_err = ESP_ERR_TIMEOUT;
        }
    }
    if (!s_rotation_home_rebuild_pending) {
        return more_info_err;
    }
    return screen_state_request_refresh();
}

static bool screen_ui_can_enter_page(screen_page_t page)
{
    screen_page_t password_page = webserver_config_forget_password_get_screen_page();
    if (password_page != SCREEN_PAGE_NONE &&
        page != password_page &&
        page != SCREEN_PAGE_RESTARTING) {
        return false;
    }

    switch (page) {
    case SCREEN_PAGE_SPLIT_VIEW:
        return true;
    case SCREEN_PAGE_AP_PROVISIONING:
    case SCREEN_PAGE_HA_PROVISIONING:
        return true;
    case SCREEN_PAGE_FORGOT_PASSWORD:
    case SCREEN_PAGE_RESET_PASSWORD:
        return page == password_page;
    case SCREEN_PAGE_RESTARTING:
        return true;
    default:
        return false;
    }
}

static void screen_ui_enter_page(screen_page_t page)
{
    int32_t restore_screen_index = 0;
    bool restore_screen = false;
    if (page == SCREEN_PAGE_SPLIT_VIEW) {
        if (s_rotation_restore_screen_pending) {
            restore_screen_index = s_rotation_restore_screen_index;
            restore_screen = true;
        }
        else if (s_screen_ctx && s_screen_ctx->config &&
                 s_screen_ctx->active_page < s_screen_ctx->page_count) {
            restore_screen_index =
                s_screen_ctx->config->screens[s_screen_ctx->active_page].index;
            restore_screen = true;
        }
    }
    s_rotation_home_rebuild_pending = false;
    s_rotation_home_rebuild_deferred = false;
    s_rotation_restore_screen_pending = false;

    screen_ui_destroy_current();
    if (page != SCREEN_PAGE_HA_PROVISIONING) {
        s_wifi_connected_toast_pending = false;
    }
    screen_ui_apply_pending_config();

    if (page != SCREEN_PAGE_RESTARTING && !screen_ui_create_system_layer()) {
        ESP_LOGE(TAG,
                 "Failed to create system layer for page: %s",
                 screen_state_to_string(page));
        return;
    }

    switch (page) {
    case SCREEN_PAGE_AP_PROVISIONING:
        screen_ui_render_ap_provisioning_page();
        break;
    case SCREEN_PAGE_HA_PROVISIONING: {
        const ha_provisioning_view_config_t ha_view_config = {
            .show_device_info_hint = !s_ha_swipe_hint_seen,
            .hint_dismissed_cb = screen_ui_ha_swipe_hint_dismissed_cb,
            .hint_dismissed_user_data = NULL,
        };
        s_screen_ctx->ha_provisioning_root =
            ha_provisioning_view_create(lv_screen_active(), &ha_view_config);
        break;
    }
    case SCREEN_PAGE_FORGOT_PASSWORD:
        s_screen_ctx->forgot_password_root =
            forgot_password_view_create(lv_screen_active());
        break;
    case SCREEN_PAGE_RESET_PASSWORD:
        s_screen_ctx->reset_password_root =
            reset_password_view_create(lv_screen_active());
        break;
    case SCREEN_PAGE_SPLIT_VIEW:
        screen_render(&s_screen_config);
        if (restore_screen && s_screen_ctx && s_screen_ctx->tileview) {
            size_t position = 0;
            if (screen_find_page_position(s_screen_ctx,
                                          restore_screen_index,
                                          &position)) {
                lv_tileview_set_tile_by_index(s_screen_ctx->tileview,
                                              (uint32_t)position,
                                              0,
                                              LV_ANIM_OFF);
                screen_update_active_page(s_screen_ctx, position);
            }
        }
        break;
    case SCREEN_PAGE_RESTARTING:
        ESP_LOGI(TAG, "Entered screen page without renderer: %s", screen_state_to_string(page));
        break;
    default:
        ESP_LOGW(TAG, "Cannot render unsupported screen page: %d", page);
        break;
    }

    if (page != SCREEN_PAGE_RESTARTING) {
        screen_ui_sync_wifi_connected_toast();
        screen_ui_sync_notification();
    }
}

static void screen_ui_state_event_handler(void *arg,
                                          esp_event_base_t event_base,
                                          int32_t event_id,
                                          void *event_data)
{
    (void)arg;
    (void)event_base;
    if (event_id != SCREEN_STATE_EVENT_TRANSITION_REQUESTED || !event_data) {
        return;
    }

    const screen_state_transition_request_t *request = event_data;
    if (!lvgl_port_lock(0)) {
        ESP_LOGW(TAG, "Rejected screen transition because LVGL is busy");
        screen_state_reject_transition(request);
        return;
    }

    if (!screen_ui_can_enter_page(request->requested)) {
        ESP_LOGW(TAG,
                 "Rejected screen transition: %s -> %s",
                 screen_state_to_string(request->current),
                 screen_state_to_string(request->requested));
        screen_state_reject_transition(request);
        lvgl_port_unlock();
        return;
    }

    esp_err_t err = screen_state_commit_transition(request);
    if (err == ESP_OK) {
        screen_ui_enter_page(request->requested);
    } else if (err != ESP_ERR_INVALID_STATE) {
        ESP_LOGE(TAG, "Failed to commit screen transition: %s", esp_err_to_name(err));
    }
    lvgl_port_unlock();
}

static void screen_ui_orientation_event_handler(void *arg,
                                                esp_event_base_t event_base,
                                                int32_t event_id,
                                                void *event_data)
{
    (void)arg;
    (void)event_base;
    (void)event_data;
    if (event_id != SCREEN_EVENT_ORIENTATION_CHANGED) {
        return;
    }

    if (!lvgl_port_lock(1000)) {
        ESP_LOGW(TAG, "Failed to acquire LVGL lock for screen rotation update");
        return;
    }

    if (!s_rotation_apply_pending) {
        if (lv_async_call(screen_ui_complete_rotation_async, NULL) ==
            LV_RESULT_OK) {
            s_rotation_apply_pending = true;
        } else {
            ESP_LOGW(TAG, "Failed to queue screen rotation update");
        }
    }
    lvgl_port_unlock();
}

static void screen_ui_complete_rotation_async(void *user_data)
{
    (void)user_data;
    s_rotation_apply_pending = false;

    const bool home_screen_hidden =
        screen_state_get_current() == SCREEN_PAGE_SPLIT_VIEW &&
        s_screen_ctx && s_screen_ctx->root_screen &&
        lv_screen_active() != s_screen_ctx->root_screen;
    if (home_screen_hidden) {
        s_rotation_home_rebuild_deferred = true;
    }

    esp_err_t err = screen_ui_complete_rotation();
    if (err != ESP_OK && err != ESP_ERR_INVALID_STATE) {
        ESP_LOGW(TAG,
                 "Failed to rebuild screen after rotation: %s",
                 esp_err_to_name(err));
    }
}

static void screen_ui_theme_event_handler(void *arg,
                                          esp_event_base_t event_base,
                                          int32_t event_id,
                                          void *event_data)
{
    (void)arg;
    (void)event_base;
    if (event_id != SCREEN_EVENT_THEME_CHANGED) {
        return;
    }

    const screen_theme_changed_event_t *event = event_data;
    if (event) {
        ESP_LOGI(TAG,
                 "Applying screen theme: %s -> %s",
                 screen_theme_mode_to_string(event->old_theme),
                 screen_theme_mode_to_string(event->new_theme));
    }

    if (!lvgl_port_lock(1000)) {
        ESP_LOGW(TAG, "Failed to acquire LVGL lock for screen theme update");
        return;
    }

    /* The default event task has a 4 KB stack. Rebuilding themed screens from
     * this callback can exhaust it, especially while More Info is open. */
    if (!s_theme_apply_pending) {
        if (lv_async_call(screen_ui_apply_theme_async, NULL) == LV_RESULT_OK) {
            s_theme_apply_pending = true;
        } else {
            ESP_LOGW(TAG, "Failed to queue screen theme update");
        }
    }
    lvgl_port_unlock();
}

static void screen_ui_time_sync_event_handler(void *arg,
                                              esp_event_base_t event_base,
                                              int32_t event_id,
                                              void *event_data)
{
    (void)arg;
    (void)event_base;
    (void)event_data;
    if (event_id != SYS_TIME_EVENT_SYNCED) {
        return;
    }

    /* The Energy Store can start before the asynchronous timezone query has
     * populated the UTC offset. Re-fetch after every time-sync notification so
     * its default local-day range cannot remain based on UTC until the user
     * operates an Energy Date Picker. In-flight requests coalesce internally. */
    app_ha_energy_refresh_all();

    if (!lvgl_port_lock(1000)) {
        ESP_LOGW(TAG, "Failed to acquire LVGL lock for date refresh");
        return;
    }

    for (size_t i = 0; s_screen_ctx && i < s_screen_ctx->page_count; ++i) {
        if (s_screen_ctx->main_views[i]) {
            main_view_refresh_energy_date(s_screen_ctx->main_views[i]);
        }
    }

    lvgl_port_unlock();
}

static void screen_ui_apply_theme_async(void *user_data)
{
    (void)user_data;
    s_theme_apply_pending = false;

    system_status_bar_apply_theme_all();

    if (screen_state_get_current() == SCREEN_PAGE_HA_PROVISIONING &&
        s_screen_ctx && s_screen_ctx->ha_provisioning_root) {
        ha_provisioning_view_apply_theme(
            s_screen_ctx->ha_provisioning_root);
    }
    if (s_screen_ctx && s_screen_ctx->forgot_password_root) {
        forgot_password_view_apply_theme(
            s_screen_ctx->forgot_password_root);
    }
    if (s_screen_ctx && s_screen_ctx->reset_password_root) {
        reset_password_view_apply_theme(
            s_screen_ctx->reset_password_root);
    }
    if (s_screen_ctx && s_screen_ctx->device_info) {
        screen_device_info_apply_theme(s_screen_ctx->device_info);
    }
    if (s_screen_ctx && s_screen_ctx->ota_update) {
        screen_ota_update_apply_theme(s_screen_ctx->ota_update);
    }
    if (s_screen_ctx && s_screen_ctx->root_screen) {
        screen_ui_apply_home_theme(s_screen_ctx);
    }
    if (!more_info_screen_refresh_theme()) {
        ESP_LOGW(TAG, "Failed to refresh More Info screen theme");
    }
    if (!energy_date_selection_detail_refresh_theme()) {
        ESP_LOGW(TAG, "Failed to refresh energy date selection detail theme");
    }

    /* Notification colors are captured when the component is created. Rebuild
     * the visible notification so a runtime theme switch is reflected
     * immediately without changing its active/dismissed state. */
    if (s_active_notification) {
        notification_t *previous = s_active_notification;
        s_active_notification = NULL;
        s_visible_notification = 0;
        notification_close(previous);
    }
    screen_ui_sync_notification();
}

static void screen_ui_root_screen_event_cb(lv_event_t *event)
{
    screen_ctx_t *ctx = lv_event_get_user_data(event);
    lv_event_code_t code = lv_event_get_code(event);
    if (!ctx || ctx != s_screen_ctx ||
        lv_event_get_target_obj(event) != ctx->root_screen ||
        code != LV_EVENT_SCREEN_LOAD_START ||
        !s_rotation_home_rebuild_deferred) {
        return;
    }

    /* Hide the old layout before LVGL makes the home screen active. Keep the
     * objects alive until the queued refresh releases their owner context. */
    const uint32_t child_count = lv_obj_get_child_count(ctx->root_screen);
    for (uint32_t i = 0; i < child_count; i++) {
        lv_obj_add_flag(lv_obj_get_child(ctx->root_screen, i), LV_OBJ_FLAG_HIDDEN);
    }
    lv_obj_set_style_bg_color(ctx->root_screen, lv_color_hex(0x000000), 0);
    lv_obj_set_style_bg_opa(ctx->root_screen, LV_OPA_COVER, 0);
    lv_obj_invalidate(ctx->root_screen);

    esp_err_t err = screen_state_request_refresh();
    if (err != ESP_OK && err != ESP_ERR_INVALID_STATE) {
        ESP_LOGW(TAG,
                 "Failed to rebuild split-view home screen after returning: %s",
                 esp_err_to_name(err));
    }
}

void screen_ui_set_status_title(const char *title)
{
    if (!s_screen_ctx) {
        return;
    }

    system_status_bar_set_title(s_screen_ctx->status_bar, title);
}

void screen_ui_set_status_time(const char *time_str)
{
    if (!s_screen_ctx) {
        return;
    }

    system_status_bar_set_time(s_screen_ctx->status_bar, time_str);
}

void screen_ui_set_ota_update_available(bool available)
{
    system_status_bar_set_ota_update_visible(available);
}

void screen_ui_set_ha_connected(bool connected)
{
    system_status_bar_set_hass_connected_visible(connected);
}

void screen_ui_set_wifi_sta_connected(bool connected)
{
    system_status_bar_set_wifi_sta_connected_visible(connected);
}

void screen_ui_set_active_screen(int32_t screen_index)
{
    size_t position = 0;
    if (!s_screen_ctx || !s_screen_ctx->tileview ||
        s_screen_ctx->home_cards_building ||
        !screen_find_page_position(s_screen_ctx, screen_index, &position)) {
        return;
    }

    lv_tileview_set_tile_by_index(s_screen_ctx->tileview, (uint32_t)position, 0, LV_ANIM_ON);
    screen_update_active_page(s_screen_ctx, position);
}

void screen_ui_show_device_info(void)
{
    if (!s_screen_ctx || !screen_device_info_is_available()) {
        return;
    }

    if (s_screen_ctx->ha_provisioning_root) {
        ha_provisioning_view_dismiss_hint(s_screen_ctx->ha_provisioning_root);
    }
    screen_update_device_info(s_screen_ctx);
    if (s_screen_ctx->device_info_refresh_timer) {
        lv_timer_resume(s_screen_ctx->device_info_refresh_timer);
    }
    screen_device_info_show(s_screen_ctx->device_info);
}

void screen_ui_hide_device_info(void)
{
    if (!s_screen_ctx) {
        return;
    }

    if (s_screen_ctx->device_info_refresh_timer) {
        lv_timer_pause(s_screen_ctx->device_info_refresh_timer);
    }
    screen_device_info_hide(s_screen_ctx->device_info);
}

void screen_ui_refresh_device_info_gesture_area(void)
{
    if (!s_screen_ctx || !s_screen_ctx->device_info_gesture_area ||
        !lv_obj_is_valid(s_screen_ctx->device_info_gesture_area)) {
        return;
    }
    if (screen_device_info_is_available() &&
        !energy_date_selection_detail_is_open()) {
        lv_obj_remove_flag(s_screen_ctx->device_info_gesture_area,
                           LV_OBJ_FLAG_HIDDEN);
    } else {
        lv_obj_add_flag(s_screen_ctx->device_info_gesture_area,
                        LV_OBJ_FLAG_HIDDEN);
    }
}

void screen_ui_apply_orientation_layout(void)
{
    if (!s_screen_ctx) {
        return;
    }
    if (s_screen_ctx->ha_provisioning_root) {
        ha_provisioning_view_apply_orientation(s_screen_ctx->ha_provisioning_root);
    }
    if (s_screen_ctx->forgot_password_root) {
        forgot_password_view_apply_orientation(s_screen_ctx->forgot_password_root);
    }
    if (s_screen_ctx->reset_password_root) {
        reset_password_view_apply_orientation(s_screen_ctx->reset_password_root);
    }
    if (s_screen_ctx->device_info) {
        screen_device_info_apply_orientation(s_screen_ctx->device_info);
    }
    if (s_screen_ctx->ota_update) {
        screen_ota_update_apply_orientation(s_screen_ctx->ota_update);
    }
    if (s_screen_ctx->home_loading_overlay) {
        screen_ui_layout_home_loading(s_screen_ctx);
    }
    if (s_active_notification) {
        notification_apply_orientation(s_active_notification);
    }
}

void screen_ui_set_notification_active(screen_notification_type_t type, bool active)
{
    if (type <= 0 || type >= SCREEN_NOTIFICATION_COUNT) {
        return;
    }

    uint32_t mask = 1U << (uint32_t)type;
    bool was_active = (s_notification_active_mask & mask) != 0;
    if (active) {
        s_notification_active_mask |= mask;
        if (!was_active) {
            s_notification_dismissed_mask &= ~mask;
        }
    }
    else {
        s_notification_active_mask &= ~mask;
        s_notification_dismissed_mask &= ~mask;
    }

    screen_ui_sync_notification();
}

void screen_ui_set_wifi_connected_toast_pending(bool pending)
{
    s_wifi_connected_toast_pending = pending;
    screen_ui_sync_wifi_connected_toast();
}

bool screen_ui_update_badge(int32_t screen_index,
                            size_t badge_index,
                            const char *name,
                            const char *state)
{
    size_t position = 0;
    if (!s_screen_ctx || !s_screen_ctx->main_views ||
        !screen_find_page_position(s_screen_ctx, screen_index, &position)) {
        return false;
    }

    return main_view_update_badge(s_screen_ctx->main_views[position], badge_index, name, state);
}

size_t screen_ui_update_entity(int32_t screen_index,
                               const char *entity_id,
                               const char *name,
                               const char *state)
{
    size_t position = 0;
    if (!s_screen_ctx || !s_screen_ctx->main_views ||
        !screen_find_page_position(s_screen_ctx, screen_index, &position)) {
        return 0;
    }

    return main_view_update_entity(s_screen_ctx->main_views[position], entity_id, name, state);
}

size_t screen_ui_update_entity_all(const char *entity_id,
                                   const char *name,
                                   const char *state)
{
    if (!s_screen_ctx || !s_screen_ctx->main_views || !entity_id) {
        return 0;
    }

    size_t updated = 0;
    for (size_t i = 0; i < s_screen_ctx->page_count; i++) {
        updated += main_view_update_entity(s_screen_ctx->main_views[i], entity_id, name, state);
    }

    return updated;
}

size_t screen_ui_refresh_entity_all(ha_entity_store_t *store,
                                    const char *entity_id)
{
    if (!s_screen_ctx || !s_screen_ctx->main_views || !store || !entity_id) {
        return 0;
    }

    size_t refreshed = 0;
    for (size_t i = 0; i < s_screen_ctx->page_count; i++) {
        refreshed += main_view_refresh_entity(s_screen_ctx->main_views[i], store, entity_id);
    }

    more_info_screen_refresh_entity(store, entity_id);

    return refreshed;
}

size_t screen_ui_refresh_energy_all(ha_energy_store_t *store)
{
    if (!s_screen_ctx || !s_screen_ctx->main_views) {
        return 0;
    }

    size_t refreshed = 0;
    for (size_t i = 0; i < s_screen_ctx->page_count; i++) {
        refreshed += main_view_refresh_energy(s_screen_ctx->main_views[i], store);
    }
    return refreshed;
}

size_t screen_ui_refresh_energy_collection(const char *collection_key,
                                           ha_energy_store_t *store)
{
    if (!s_screen_ctx || !s_screen_ctx->main_views) return 0;
    const char *key = collection_key ? collection_key : "";
    size_t refreshed = 0;
    for (size_t i = 0; i < s_screen_ctx->page_count; i++) {
        refreshed += main_view_refresh_energy_collection(
            s_screen_ctx->main_views[i], key, store);
    }
    return refreshed;
}

void screen_ui_apply_energy_period(const char *collection_key,
                                   time_t start, time_t end)
{
    if (start > end || !s_screen_ctx || !s_screen_ctx->main_views) return;
    const char *key = collection_key ? collection_key : "";
    for (size_t i = 0; i < s_screen_ctx->page_count; i++) {
        main_view_apply_energy_period(s_screen_ctx->main_views[i],
                                      key, start, end);
    }
}

void screen_ui_select_energy_period(const char *collection_key,
                                    time_t start, time_t end)
{
    if (start > end) return;
    const char *key = collection_key ? collection_key : "";
    esp_err_t persist_err = ui_preferences_set_energy_period(key, start, end);
    if (persist_err != ESP_OK) {
        ESP_LOGW(TAG, "Failed to persist Energy period for collection %s: %s",
                 key, esp_err_to_name(persist_err));
    }
    ha_energy_store_t *store = app_get_ha_energy_store_for_key(key);
    if (store) {
        esp_err_t err = ha_energy_store_set_period(store, start, end);
        if (err != ESP_OK) {
            ESP_LOGW(TAG, "Failed to refresh Energy collection %s: %s",
                     key, esp_err_to_name(err));
        }
    }
    screen_ui_apply_energy_period(key, start, end);
}

void screen_ui_set_entity_store(ha_entity_store_t *store)
{
    if (!s_screen_ctx || !s_screen_ctx->main_views) {
        return;
    }

    size_t acquired = 0;
    for (size_t i = 0; i < s_screen_ctx->page_count; i++) {
        acquired += main_view_set_entity_store(s_screen_ctx->main_views[i], store);
    }

    if (store && acquired > 0) {
        esp_err_t err = ha_entity_store_sync(store);
        if (err != ESP_OK) {
            ESP_LOGW(TAG, "Failed to synchronize rebound entities: %s", esp_err_to_name(err));
        }
    }
    screen_ui_sync_home_loading();
}

static screen_ctx_t *screen_ctx_create(void)
{
    screen_ctx_t *ctx = lv_malloc(sizeof(screen_ctx_t));
    if (!ctx) {
        return NULL;
    }
    memset(ctx, 0, sizeof(screen_ctx_t));
    lv_style_init(&ctx->home_text_style);
    ctx->home_text_style_initialized = true;

    const screen_theme_mode_t mode = screen_theme_get();
    const screen_theme_palette_t *palette =
        screen_theme_get_palette_for_mode(mode);
    const bool light = mode == SCREEN_THEME_LIGHT;
    ctx->bg_color = lv_color_hex(light ? SCREEN_HOME_LIGHT_BG_COLOR
                                       : SCREEN_HOME_DARK_BG_COLOR);
    lv_style_set_text_color(&ctx->home_text_style,
                            lv_color_hex(light ? palette->text_primary
                                               : 0xFFFFFF));

    return ctx;
}

static void screen_ctx_destroy(screen_ctx_t *ctx)
{
    if (!ctx) {
        return;
    }

    if (ctx->root_screen && lv_obj_is_valid(ctx->root_screen)) {
        lv_obj_remove_event_cb_with_user_data(ctx->root_screen,
                                              screen_ui_root_screen_event_cb,
                                              ctx);
    }

    if (ctx->main_views) {
        for (size_t i = 0; i < ctx->page_count; i++) {
            main_view_destroy(ctx->main_views[i]);
        }
        lv_free(ctx->main_views);
    }
    if (ctx->tiles) {
        lv_free(ctx->tiles);
    }
    if (ctx->device_info_refresh_timer) {
        lv_timer_delete(ctx->device_info_refresh_timer);
        ctx->device_info_refresh_timer = NULL;
    }
    if (ctx->manual_ota_start_timer) {
        lv_timer_delete(ctx->manual_ota_start_timer);
        ctx->manual_ota_start_timer = NULL;
    }
    if (ctx->page_gesture_release_timer) {
        lv_timer_delete(ctx->page_gesture_release_timer);
        ctx->page_gesture_release_timer = NULL;
    }
    if (ctx->home_card_build_timer) {
        lv_timer_delete(ctx->home_card_build_timer);
        ctx->home_card_build_timer = NULL;
    }
    screen_indicator_destroy(ctx->screen_indicator);
    screen_device_info_destroy(ctx->device_info);
    screen_ota_update_destroy(ctx->ota_update);
    if (ctx->home_text_style_initialized) {
        lv_style_reset(&ctx->home_text_style);
        ctx->home_text_style_initialized = false;
    }
    lv_free(ctx);
}

static void screen_ui_destroy_current(void)
{
    clear_lvgl_screen();
    screen_ctx_destroy(s_screen_ctx);
    s_screen_ctx = NULL;
}

static bool screen_ui_create_system_layer(void)
{
    s_screen_ctx = screen_ctx_create();
    if (!s_screen_ctx) {
        return false;
    }

    lv_obj_t *screen = lv_screen_active();
    s_screen_ctx->root_screen = screen;
    lv_obj_add_event_cb(screen,
                        screen_ui_root_screen_event_cb,
                        LV_EVENT_ALL,
                        s_screen_ctx);
    lv_obj_set_style_bg_color(screen, s_screen_ctx->bg_color, 0);
    lv_obj_set_style_bg_opa(screen, LV_OPA_COVER, 0);

    screen_create_device_info(s_screen_ctx);
    if (!s_screen_ctx->device_info || !s_screen_ctx->device_info_gesture_area ||
        !s_screen_ctx->ota_update) {
        screen_ui_destroy_current();
        return false;
    }

    ESP_LOGI(TAG, "System device information overlay initialized");
    return true;
}

static void screen_ui_apply_pending_config(void)
{
    if (!s_config_update_pending) {
        return;
    }

    screen_free_config(&s_screen_config);
    s_screen_config = s_pending_screen_config;
    memset(&s_pending_screen_config, 0, sizeof(s_pending_screen_config));
    s_config_update_pending = false;
}

static void screen_ui_render_ap_provisioning_page(void)
{
    NetworkState *network = network_get_state();
    const char *ssid = NETWORK_DEFAULT_AP_SSID_PREFIX;
    char setup_url[32] = NETWORK_DEFAULT_AP_IP;
    char credential[128];
    i18n_copy(credential, sizeof(credential), i18n_get(I18N_PROVISION_NO_PASSWORD));

    if (network) {
        if (network->ap_params.ssid[0] != '\0') {
            ssid = (const char *)network->ap_params.ssid;
        }

        if (network->current_ap_ip.gateway != 0) {
            ip4_addr_t gateway = {.addr = network->current_ap_ip.gateway};
            char gateway_text[16] = {0};
            if (ip4addr_ntoa_r(&gateway, gateway_text, sizeof(gateway_text))) {
                strlcpy(setup_url, gateway_text, sizeof(setup_url));
            }
        }

        if (network->ap_params.password[0] != '\0') {
            snprintf(credential,
                     sizeof(credential),
                     i18n_get(I18N_PROVISION_PASSWORD),
                     (const char *)network->ap_params.password);
        }
    }

    const ap_provisioning_view_config_t config = {
        .ssid = ssid,
        .setup_url = setup_url,
        .credential_text = credential,
    };
    if (s_screen_ctx->ap_provisioning_root)
        lv_obj_delete(s_screen_ctx->ap_provisioning_root);
    s_screen_ctx->ap_provisioning_root =
        ap_provisioning_view_create(s_screen_ctx->root_screen, &config);
}

static void screen_ui_render_centered_label(const char *text)
{
    lv_obj_t *screen = lv_screen_active();
    lv_obj_set_style_bg_color(screen, lv_color_hex(0x010203), 0);
    lv_obj_set_style_bg_opa(screen, LV_OPA_COVER, 0);

    lv_obj_t *label = lv_label_create(screen);
    ui_i18n_label_set_text(label, text ? text : "");
    lv_obj_set_style_text_color(label, lv_color_hex(0xFFFFFF), 0);
    lv_obj_set_style_text_font(label, ha_ui_font_regular(16), 0);
    lv_obj_center(label);
}


static screen_notification_type_t screen_ui_select_notification(void)
{
    static const screen_notification_type_t priorities[] = {
        SCREEN_NOTIFICATION_WIFI_DISCONNECTED,
        SCREEN_NOTIFICATION_FIRMWARE_UPDATE,
        SCREEN_NOTIFICATION_HA_AUTH_EXPIRED,
        SCREEN_NOTIFICATION_HA_AUTH_CANCELED,
        SCREEN_NOTIFICATION_HA_DISCONNECTED,
    };
    const screen_page_t current_page = screen_state_get_current();

    for (size_t i = 0; i < sizeof(priorities) / sizeof(priorities[0]); i++) {
        if (current_page == SCREEN_PAGE_AP_PROVISIONING &&
            priorities[i] == SCREEN_NOTIFICATION_FIRMWARE_UPDATE) {
            continue;
        }

        uint32_t mask = 1U << (uint32_t)priorities[i];
        if ((s_notification_active_mask & mask) &&
            !(s_notification_dismissed_mask & mask)) {
            return priorities[i];
        }
    }
    return 0;
}

static void screen_ui_sync_wifi_connected_toast(void)
{
    bool can_show = s_wifi_connected_toast_pending &&
                    screen_state_get_current() == SCREEN_PAGE_HA_PROVISIONING &&
                    s_screen_ctx && s_screen_ctx->ha_provisioning_root;

    if (!can_show) {
        if (s_wifi_connected_toast) {
            toast_t *toast = s_wifi_connected_toast;
            s_wifi_connected_toast = NULL;
            toast_close(toast);
        }
        return;
    }
    if (s_wifi_connected_toast) {
        return;
    }

    const toast_config_t config = {
        .title = i18n_get(I18N_SYSTEM_WIFI_CONNECTED),
        .icon_src = &ok_icon_green,
        .duration_ms = 2000,
        .background_color = 0x272B32,
        .background_opa = LV_OPA_80,
        .width = 280,
        .height = 60,
        .x = 0,
        .y = 20,
        .radius = 12,
        .behind_siblings = false,
        .closed_cb = screen_ui_wifi_connected_toast_closed_cb,
        .closed_user_data = NULL,
    };
    s_wifi_connected_toast = toast_show(s_screen_ctx->ha_provisioning_root,
                                        &config);
    if (!s_wifi_connected_toast) {
        s_wifi_connected_toast_pending = false;
        ESP_LOGE(TAG, "Failed to show Wi-Fi-connected Toast");
    }
}

static void screen_ui_wifi_connected_toast_closed_cb(toast_t *toast,
                                                     void *user_data)
{
    (void)user_data;
    if (toast != s_wifi_connected_toast) {
        return;
    }

    s_wifi_connected_toast = NULL;
    s_wifi_connected_toast_pending = false;
}

static void screen_ui_load_ha_swipe_hint_state(void)
{
    if (s_ha_swipe_hint_state_loaded) {
        return;
    }

    bool seen = false;
    esp_err_t err = ui_preferences_get_ha_swipe_hint_seen(&seen);
    if (err != ESP_OK) {
        ESP_LOGW(TAG,
                 "Failed to load HA swipe-hint preference: %s",
                 esp_err_to_name(err));
    }

    s_ha_swipe_hint_seen = err == ESP_OK && seen;
    s_ha_swipe_hint_state_loaded = true;
}

static void screen_ui_ha_swipe_hint_dismissed_cb(void *user_data)
{
    (void)user_data;
    if (s_ha_swipe_hint_seen) {
        return;
    }

    s_ha_swipe_hint_seen = true;
    esp_err_t err = ui_preferences_set_ha_swipe_hint_seen();
    if (err != ESP_OK) {
        ESP_LOGW(TAG,
                 "Failed to save HA swipe-hint preference: %s",
                 esp_err_to_name(err));
    }
}

static void screen_ui_sync_notification(void)
{
    screen_notification_type_t selected = screen_ui_select_notification();
    if (s_active_notification && s_visible_notification == selected) {
        return;
    }

    if (s_active_notification) {
        notification_t *previous = s_active_notification;
        s_active_notification = NULL;
        s_visible_notification = 0;
        notification_close(previous);
    }

    if (!selected || !s_screen_ctx) {
        return;
    }

    char wifi_description[256] = {0};
    char firmware_status[96] = {0};
    const bool light_theme = screen_theme_get() == SCREEN_THEME_LIGHT;
    notification_config_t config = {
        .durations = 0,
        .tips = NULL,
        .closeable = false,
        .swipe_down_cb = screen_ui_notification_swipe_down_cb,
        .swipe_down_user_data = NULL,
        .closed_cb = screen_ui_notification_closed_cb,
        .closed_user_data = NULL,
    };

    switch (selected) {
    case SCREEN_NOTIFICATION_HA_AUTH_CANCELED:
        config.title = i18n_get(I18N_SYSTEM_HA_DISCONNECTED);
        config.icon_src = &hass_red_48x48;
        config.status_icon_src = &warning_red;
        config.status_text = i18n_get(I18N_SYSTEM_HA_NOT_CONNECTED);
        config.description = i18n_get(I18N_SYSTEM_HA_RECONNECT);
        config.icon_includes_background = true;
        config.icon_size = 48;
        config.status_in_header = false;
        config.landscape_compact_layout = true;
        config.dialog_background_color = light_theme ? 0xFFDAD9 : 0x321918;
        config.title_color = light_theme ? 0x333333 : 0xFFFFFF;
        config.accent_color = 0xF1524B;
        config.description_color = 0x666666;
        config.level = NOTIFICATION_LEVEL_ERROR;
        break;
    case SCREEN_NOTIFICATION_HA_DISCONNECTED:
        config.title = i18n_get(I18N_SYSTEM_HA_LOST);
        config.icon_src = &hass_yellow_48x48;
        config.status_icon_src = &warning_yellow;
        config.status_text = i18n_get(I18N_SYSTEM_HA_NOT_CONNECTED);
        config.description = i18n_get(I18N_SYSTEM_HA_CHECK);
        config.icon_includes_background = true;
        config.icon_size = 48;
        config.status_in_header = false;
        config.landscape_compact_layout = true;
        config.dialog_background_color = light_theme ? 0xFDEDD1 : 0x322918;
        config.title_color = light_theme ? 0x333333 : 0xFFFFFF;
        config.accent_color = 0xEF961D;
        config.description_color = 0x666666;
        config.level = NOTIFICATION_LEVEL_WARNING;
        break;
    case SCREEN_NOTIFICATION_HA_AUTH_EXPIRED:
        config.title = i18n_get(I18N_SYSTEM_HA_AUTH_INVALID);
        config.icon_src = &hass_grey_48x48;
        config.status_icon_src = &warning_grey;
        config.status_text = i18n_get(I18N_SYSTEM_HA_NOT_CONNECTED);
        config.description = i18n_get(I18N_SYSTEM_HA_REAUTHORIZE);
        config.icon_includes_background = true;
        config.icon_size = 48;
        config.status_in_header = false;
        config.landscape_compact_layout = true;
        config.dialog_background_color = light_theme ? 0xCACACA : 0x18253A;
        config.title_color = light_theme ? 0x333333 : 0xFFFFFF;
        config.accent_color = 0x666666;
        config.description_color = 0x666666;
        config.level = NOTIFICATION_LEVEL_INACTIVE;
        break;
    case SCREEN_NOTIFICATION_WIFI_DISCONNECTED:
        screen_ui_build_wifi_notification_description(wifi_description,
                                                      sizeof(wifi_description));
        config.title = i18n_get(I18N_SYSTEM_WIFI_DISCONNECTED);
        config.icon_src = &wifi_disconnected_48x48;
        config.status_icon_src = &warning_red;
        config.status_text = i18n_get(I18N_SYSTEM_NETWORK_LOST);
        config.description = wifi_description;
        config.icon_includes_background = true;
        config.icon_size = 48;
        config.status_in_header = false;
        config.landscape_compact_layout = true;
        config.dialog_background_color = light_theme ? 0xFFDAD9 : 0x321918;
        config.title_color = light_theme ? 0x333333 : 0xFFFFFF;
        config.accent_color = 0xF1524B;
        config.description_color = 0x666666;
        config.level = NOTIFICATION_LEVEL_ERROR;
        break;
    case SCREEN_NOTIFICATION_FIRMWARE_UPDATE: {
        char staged_version[64] = {0};
        screen_get_staged_firmware_version(staged_version,
                                           sizeof(staged_version));
        snprintf(firmware_status,
                 sizeof(firmware_status),
                 i18n_get(I18N_DEVICE_AVAILABLE_VERSION),
                 staged_version[0] ? " " : "",
                 staged_version);
        config.title = i18n_get(I18N_SYSTEM_NEW_FIRMWARE);
        config.icon_src = &cloud_update_32;
        config.status_text = firmware_status;
        config.description = i18n_get(I18N_SYSTEM_UPDATE_HINT);
        config.closeable = true;
        config.icon_includes_background = true;
        config.dialog_background_color = light_theme ? 0xDEEBFF : 0x18253A;
        config.title_color = light_theme ? 0x333333 : 0xFFFFFF;
        config.accent_color = 0x0177FD;
        config.description_color = 0x666666;
        config.level = NOTIFICATION_LEVEL_INFO;
        break;
    }
    default:
        return;
    }

    s_active_notification = notification_show(&config);
    if (!s_active_notification) {
        ESP_LOGE(TAG, "Failed to show system notification: %d", selected);
        return;
    }
    s_visible_notification = selected;
    if (screen_ota_update_is_visible(s_screen_ctx->ota_update)) {
        screen_ota_update_bring_to_front(s_screen_ctx->ota_update);
    }
    else if (screen_device_info_is_visible(s_screen_ctx->device_info)) {
        lv_obj_t *device_info_obj =
            screen_device_info_get_obj(s_screen_ctx->device_info);
        if (device_info_obj) {
            lv_obj_move_foreground(device_info_obj);
        }
    }
}

static void screen_ui_notification_swipe_down_cb(notification_t *notification,
                                                 void *user_data)
{
    (void)user_data;
    if (notification != s_active_notification) {
        return;
    }

    ESP_LOGI(TAG, "Opening device information page from notification swipe-down gesture");
    screen_ui_show_device_info();
}

static void screen_ui_notification_closed_cb(notification_t *notification,
                                             notification_close_reason_t reason,
                                             void *user_data)
{
    (void)user_data;
    if (notification != s_active_notification) {
        return;
    }

    screen_notification_type_t closed_type = s_visible_notification;
    s_active_notification = NULL;
    s_visible_notification = 0;
    if ((reason == NOTIFICATION_CLOSE_USER || reason == NOTIFICATION_CLOSE_TIMEOUT) &&
        closed_type > 0 && closed_type < SCREEN_NOTIFICATION_COUNT) {
        s_notification_dismissed_mask |= 1U << (uint32_t)closed_type;
    }
}

static void screen_ui_build_wifi_notification_description(char *output, size_t output_size)
{
    if (!output || output_size == 0) {
        return;
    }

    NetworkState *network = network_get_state();
    const char *ssid = network && network->ap_params.ssid[0]
                           ? (const char *)network->ap_params.ssid
                           : NETWORK_DEFAULT_AP_SSID_PREFIX;
    char ap_ip[16] = {0};
    if (!screen_get_netif_ipv4("WIFI_AP_DEF", ap_ip, sizeof(ap_ip))) {
        if (network && network->current_ap_ip.gateway != 0) {
            esp_ip4_addr_t gateway = {.addr = network->current_ap_ip.gateway};
            snprintf(ap_ip, sizeof(ap_ip), IPSTR, IP2STR(&gateway));
        }
        else {
            strlcpy(ap_ip, NETWORK_DEFAULT_AP_IP, sizeof(ap_ip));
        }
    }

    snprintf(output,
             output_size,
             i18n_get(I18N_PROVISION_NETWORK_HELP),
             ssid,
             ap_ip);
}

static void screen_create_components(screen_ctx_t *ctx, lv_obj_t *screen, const screen_config_t *config)
{
    if (!ctx || !screen) {
        return;
    }

    ctx->config = config;
    ctx->page_count = config && config->screens ? config->screen_count : 0;
    ctx->active_page = 0;

    screen_create_status_bar(ctx, screen);
    if (ctx->page_count == 0) {
        system_status_bar_set_title(ctx->status_bar, i18n_get(I18N_DEVICE_DEFAULT_SPLIT));
        screen_create_default_content(ctx, screen, 0);
        screen_ui_apply_home_theme(ctx);
        return;
    }

    screen_create_pages(ctx, screen, config);
    screen_create_indicator(ctx, screen);
    screen_update_active_page(ctx, 0);
    screen_ui_apply_home_theme(ctx);
}

static void screen_ui_apply_home_theme(screen_ctx_t *ctx)
{
    if (!ctx) {
        return;
    }

    const screen_theme_mode_t mode = screen_theme_get();
    const screen_theme_palette_t *palette =
        screen_theme_get_palette_for_mode(mode);
    const bool light = mode == SCREEN_THEME_LIGHT;
    ctx->bg_color = lv_color_hex(light ? SCREEN_HOME_LIGHT_BG_COLOR
                                       : SCREEN_HOME_DARK_BG_COLOR);

    if (ctx->root_screen) {
        lv_obj_set_style_bg_color(ctx->root_screen, ctx->bg_color, 0);
    }
    if (ctx->home_loading_overlay) {
        lv_obj_set_style_bg_color(ctx->home_loading_overlay, ctx->bg_color, 0);
    }
    if (ctx->home_text_style_initialized) {
        lv_style_set_text_color(&ctx->home_text_style,
                                lv_color_hex(light ? palette->text_primary
                                                   : 0xFFFFFF));
        lv_obj_report_style_change(&ctx->home_text_style);
    }
    if (ctx->status_bar) {
        system_status_bar_apply_theme(ctx->status_bar);
    }
    if (ctx->screen_indicator) {
        screen_indicator_apply_theme(ctx->screen_indicator);
    }
    for (size_t i = 0; ctx->main_views && i < ctx->page_count; ++i) {
        main_view_apply_theme(ctx->main_views[i]);
    }
    if (ctx->root_screen) {
        lv_obj_invalidate(ctx->root_screen);
    }
}

static void screen_ui_set_home_loading_rotation(void *obj, int32_t angle)
{
    lv_image_set_rotation((lv_obj_t *)obj, angle);
}

static void screen_ui_layout_home_loading(screen_ctx_t *ctx)
{
    if (!ctx || !ctx->home_loading_overlay) {
        return;
    }
    lv_obj_set_size(ctx->home_loading_overlay,
                    LV_HOR_RES,
                    LV_VER_RES - SYSTEM_STATUS_BAR_HEIGHT);
    lv_obj_align(ctx->home_loading_overlay,
                 LV_ALIGN_TOP_LEFT,
                 0,
                 SYSTEM_STATUS_BAR_HEIGHT);
}

static void screen_ui_create_home_loading(screen_ctx_t *ctx, lv_obj_t *screen)
{
    if (!ctx || !screen || !ctx->config || !ctx->config->screens) {
        return;
    }

    lv_obj_t *overlay = lv_obj_create(screen);
    if (!overlay) {
        return;
    }
    ctx->home_loading_overlay = overlay;
    lv_obj_remove_style_all(overlay);
    lv_obj_remove_flag(overlay, LV_OBJ_FLAG_SCROLLABLE);
    lv_obj_add_flag(overlay, LV_OBJ_FLAG_CLICKABLE | LV_OBJ_FLAG_HIDDEN);
    lv_obj_set_style_bg_color(overlay, ctx->bg_color, 0);
    lv_obj_set_style_bg_opa(overlay, LV_OPA_COVER, 0);
    screen_ui_layout_home_loading(ctx);

    lv_obj_t *content = lv_obj_create(overlay);
    if (!content) {
        lv_obj_delete(overlay);
        ctx->home_loading_overlay = NULL;
        return;
    }
    lv_obj_remove_style_all(content);
    lv_obj_remove_flag(content, LV_OBJ_FLAG_SCROLLABLE);
    lv_obj_set_size(content, LV_SIZE_CONTENT, LV_SIZE_CONTENT);
    lv_obj_set_layout(content, LV_LAYOUT_FLEX);
    lv_obj_set_flex_flow(content, LV_FLEX_FLOW_COLUMN);
    lv_obj_set_flex_align(content,
                          LV_FLEX_ALIGN_CENTER,
                          LV_FLEX_ALIGN_CENTER,
                          LV_FLEX_ALIGN_CENTER);
    lv_obj_set_style_pad_all(content, 0, 0);
    lv_obj_set_style_pad_gap(content, 8, 0);
    lv_obj_align(content, LV_ALIGN_CENTER, 0, 0);

    ctx->home_loading_icon = lv_image_create(content);
    if (!ctx->home_loading_icon) {
        lv_obj_delete(overlay);
        ctx->home_loading_overlay = NULL;
        return;
    }
    lv_image_set_src(ctx->home_loading_icon, &loading_60);
    lv_obj_set_size(ctx->home_loading_icon, 60, 60);
    lv_image_set_pivot(ctx->home_loading_icon, 30, 30);

    lv_obj_t *label = lv_label_create(content);
    if (!label) {
        lv_obj_delete(overlay);
        ctx->home_loading_overlay = NULL;
        ctx->home_loading_icon = NULL;
        return;
    }
    ui_i18n_label_set_text(label, i18n_get(I18N_HOME_LOADING));
    lv_obj_set_style_text_font(label, ha_ui_font_medium(20), 0);
    lv_obj_add_style(label, &ctx->home_text_style, 0);
}

static bool screen_ui_home_data_ready(const screen_ctx_t *ctx,
                                      ha_entity_store_t *store)
{
    if (!ctx || !ctx->config || !ctx->config->screens) {
        return true;
    }

    /* Entity Store keeps usable snapshots while rebuilding subscribe_entities.
     * Gate the full-screen loader on each configured entity instead of the
     * transient global SYNCING state. New entities remain UNKNOWN and still
     * keep the loader visible; disconnects mark cached entries STALE. */
    for (size_t i = 0; i < ctx->config->screen_count; i++) {
        const screen_view_t *view = &ctx->config->screens[i];
        for (size_t j = 0; view->badges && j < view->badge_count; j++) {
            const screen_badge_config_t *badge = &view->badges[j];
            if (badge->type != SCREEN_BADGE_TYPE_ENTITY || !badge->has_data ||
                !badge_display_supported(badge->data.entity)) {
                continue;
            }
            const char *id = badge->data.entity;
            ha_entity_snapshot_t snapshot = {0};
            if (!store || ha_entity_store_get(store, id, &snapshot) != ESP_OK ||
                (snapshot.sync_status != HA_ENTITY_SYNC_READY &&
                 snapshot.sync_status != HA_ENTITY_SYNC_REMOVED)) {
                return false;
            }
        }
        for (size_t j = 0; view->cards && j < view->card_count; j++) {
            const screen_card_config_t *card = &view->cards[j];
            if (card->type != SCREEN_CARD_TYPE_TILE) {
                continue;
            }
            const char *id = card->data.tile.entity;
            if (!id || !id[0]) {
                continue;
            }
            ha_entity_snapshot_t snapshot = {0};
            if (!store || ha_entity_store_get(store, id, &snapshot) != ESP_OK ||
                (snapshot.sync_status != HA_ENTITY_SYNC_READY &&
                 snapshot.sync_status != HA_ENTITY_SYNC_REMOVED)) {
                return false;
            }
        }
    }
    return true;
}

static void screen_ui_sync_home_loading(void)
{
    screen_ctx_t *ctx = s_screen_ctx;
    if (!ctx || !ctx->home_loading_overlay || !ctx->home_loading_icon) {
        return;
    }

    const bool should_show = ctx->home_cards_building ||
        !screen_ui_home_data_ready(ctx, app_get_ha_entity_store());
    const bool visible = !lv_obj_has_flag(ctx->home_loading_overlay,
                                          LV_OBJ_FLAG_HIDDEN);
    if (should_show == visible) {
        return;
    }
    if (should_show) {
        lv_obj_move_foreground(ctx->home_loading_overlay);
        lv_obj_remove_flag(ctx->home_loading_overlay, LV_OBJ_FLAG_HIDDEN);
        lv_image_set_rotation(ctx->home_loading_icon, 0);
        lv_anim_t animation;
        lv_anim_init(&animation);
        lv_anim_set_var(&animation, ctx->home_loading_icon);
        lv_anim_set_exec_cb(&animation, screen_ui_set_home_loading_rotation);
        lv_anim_set_values(&animation, 0, 3600);
        lv_anim_set_duration(&animation, 1000);
        lv_anim_set_repeat_count(&animation, LV_ANIM_REPEAT_INFINITE);
        lv_anim_start(&animation);
    }
    else {
        lv_anim_delete(ctx->home_loading_icon,
                       screen_ui_set_home_loading_rotation);
        lv_obj_add_flag(ctx->home_loading_overlay, LV_OBJ_FLAG_HIDDEN);
    }
}

static void screen_create_device_info(screen_ctx_t *ctx)
{
    if (!ctx) {
        return;
    }

    if (!screen_create_device_info_view(ctx) ||
        !screen_create_device_info_gesture_area(ctx)) {
        return;
    }

    ctx->ota_update = screen_ota_update_create(lv_layer_sys());
    if (!ctx->ota_update) {
        ESP_LOGE(TAG, "Failed to create firmware update overlay");
        return;
    }
    screen_ota_update_set_callbacks(ctx->ota_update,
                                    screen_manual_ota_retry_cb,
                                    screen_manual_ota_cancel_cb,
                                    ctx);
}

static bool screen_create_device_info_gesture_area(screen_ctx_t *ctx)
{
    if (!ctx || ctx->device_info_gesture_area) {
        return ctx && ctx->device_info_gesture_area;
    }

    ctx->device_info_gesture_area = lv_obj_create(lv_layer_top());
    if (!ctx->device_info_gesture_area) {
        ESP_LOGE(TAG, "Failed to create device information gesture area");
        return false;
    }

    lv_obj_remove_style_all(ctx->device_info_gesture_area);
    lv_obj_remove_flag(ctx->device_info_gesture_area,
                       LV_OBJ_FLAG_SCROLLABLE | LV_OBJ_FLAG_GESTURE_BUBBLE);
    lv_obj_add_flag(ctx->device_info_gesture_area, LV_OBJ_FLAG_CLICKABLE);
    lv_obj_set_size(ctx->device_info_gesture_area,
                    LV_PCT(100),
                    SCREEN_DEVICE_INFO_GESTURE_HEIGHT);
    lv_obj_align(ctx->device_info_gesture_area, LV_ALIGN_TOP_MID, 0, 0);
    lv_obj_set_style_bg_opa(ctx->device_info_gesture_area, LV_OPA_TRANSP, 0);
    lv_obj_add_event_cb(ctx->device_info_gesture_area,
                        screen_device_info_open_gesture_cb,
                        LV_EVENT_GESTURE,
                        ctx);

    if (!screen_device_info_is_available() ||
        energy_date_selection_detail_is_open()) {
        lv_obj_add_flag(ctx->device_info_gesture_area, LV_OBJ_FLAG_HIDDEN);
        ESP_LOGI(TAG, "Device information gesture disabled on AP provisioning page");
    }
    lv_obj_move_to_index(ctx->device_info_gesture_area, 0);
    return true;
}

static bool screen_create_device_info_view(screen_ctx_t *ctx)
{
    if (!ctx || ctx->device_info) {
        return ctx && ctx->device_info;
    }

    ctx->device_info = screen_device_info_create(lv_layer_sys());
    if (!ctx->device_info) {
        ESP_LOGE(TAG, "Failed to create device information page");
        return false;
    }

    lv_obj_t *device_info_obj = screen_device_info_get_obj(ctx->device_info);
    lv_obj_add_event_cb(device_info_obj,
                        screen_device_info_close_gesture_cb,
                        LV_EVENT_GESTURE,
                        ctx);
    screen_device_info_set_check_update_cb(ctx->device_info,
                                           screen_device_info_check_update_cb,
                                           ctx);
    screen_device_info_set_upgrade_cb(ctx->device_info,
                                      screen_device_info_upgrade_cb,
                                      ctx);
    screen_device_info_set_hidden_cb(ctx->device_info,
                                     screen_device_info_hidden_cb,
                                     ctx);

    ctx->device_info_refresh_timer = lv_timer_create(screen_device_info_refresh_timer_cb,
                                                      SCREEN_DEVICE_INFO_REFRESH_MS,
                                                      ctx);
    if (ctx->device_info_refresh_timer) {
        lv_timer_pause(ctx->device_info_refresh_timer);
    }
    else {
        ESP_LOGW(TAG, "Failed to create device information refresh timer");
    }
    return true;
}

static void screen_destroy_device_info_view(screen_ctx_t *ctx)
{
    if (!ctx) {
        return;
    }

    if (ctx->device_info_refresh_timer) {
        lv_timer_delete(ctx->device_info_refresh_timer);
        ctx->device_info_refresh_timer = NULL;
    }
    if (ctx->device_info_gesture_area &&
        lv_obj_is_valid(ctx->device_info_gesture_area)) {
        lv_obj_delete(ctx->device_info_gesture_area);
    }
    ctx->device_info_gesture_area = NULL;
    if (!ctx->device_info) {
        return;
    }

    lv_obj_t *device_info_obj = screen_device_info_get_obj(ctx->device_info);
    if (device_info_obj && lv_obj_is_valid(device_info_obj)) {
        lv_obj_delete(device_info_obj);
    }
    screen_device_info_destroy(ctx->device_info);
    ctx->device_info = NULL;
}

static esp_err_t screen_complete_device_info_rotation(void)
{
    if (!s_rotation_device_info_rebuild_pending) {
        return ESP_OK;
    }

    s_rotation_device_info_rebuild_pending = false;
    if (!s_screen_ctx) {
        return ESP_ERR_INVALID_STATE;
    }
    if (!screen_create_device_info_view(s_screen_ctx) ||
        !screen_create_device_info_gesture_area(s_screen_ctx)) {
        return ESP_ERR_NO_MEM;
    }
    return ESP_OK;
}

static bool screen_device_info_is_available(void)
{
    return screen_state_get_current() != SCREEN_PAGE_AP_PROVISIONING;
}

static void screen_update_device_info(screen_ctx_t *ctx)
{
    if (!ctx || !ctx->device_info) {
        return;
    }

    screen_device_info_data_t data = {0};

    wifi_ap_record_t station = {0};
    if (esp_wifi_sta_get_ap_info(&station) == ESP_OK) {
        data.wifi_connected = true;
        size_t ssid_length = strnlen((const char *)station.ssid, sizeof(station.ssid));
        snprintf(data.wifi_ssid,
                 sizeof(data.wifi_ssid),
                 "%.*s",
                 (int)ssid_length,
                 (const char *)station.ssid);
        screen_get_netif_ipv4("WIFI_STA_DEF", data.wifi_ip, sizeof(data.wifi_ip));
    }

    data.ap_enabled = network_wifi_get_ap_enabled();
    if (data.ap_enabled) {
        wifi_config_t ap_config = {0};
        if (esp_wifi_get_config(WIFI_IF_AP, &ap_config) == ESP_OK) {
            size_t ssid_length = ap_config.ap.ssid_len;
            if (ssid_length == 0 || ssid_length > sizeof(ap_config.ap.ssid)) {
                ssid_length = strnlen((const char *)ap_config.ap.ssid,
                                      sizeof(ap_config.ap.ssid));
            }
            snprintf(data.ap_ssid,
                     sizeof(data.ap_ssid),
                     "%.*s",
                     (int)ssid_length,
                     (const char *)ap_config.ap.ssid);
        }

        if (!data.ap_ssid[0]) {
            NetworkState *network = network_get_state();
            if (network) {
                strlcpy(data.ap_ssid,
                        (const char *)network->ap_params.ssid,
                        sizeof(data.ap_ssid));
            }
        }
        screen_get_netif_ipv4("WIFI_AP_DEF", data.ap_ip, sizeof(data.ap_ip));
    }

    screen_get_firmware_version(data.firmware_version,
                                sizeof(data.firmware_version));

    time_t now = 0;
    time(&now);
    if (now >= 1577836800) {
        struct tm *local_time = sys_time_get_local_time();
        if (local_time) {
            strftime(data.time_text,
                     sizeof(data.time_text),
                     "%H:%M",
                     local_time);
        }
    }

    screen_device_info_set_data(ctx->device_info, &data);

    firmware_update_status_t update_status = {0};
    if (firmware_update_get_status(&update_status) == ESP_OK) {
        screen_device_info_update_state_t view_state = SCREEN_DEVICE_INFO_UPDATE_IDLE;
        if (s_device_info_manual_ota_result_visible &&
            update_status.revision != s_device_info_manual_ota_result_revision) {
            s_device_info_manual_ota_result_visible = false;
        }
        bool manual_check_result =
            update_status.state == FIRMWARE_UPDATE_STATE_UP_TO_DATE ||
            update_status.state == FIRMWARE_UPDATE_STATE_AVAILABLE ||
            update_status.state == FIRMWARE_UPDATE_STATE_STAGED ||
            update_status.state == FIRMWARE_UPDATE_STATE_FAILED;
        if (s_device_info_manual_ota_check_active && manual_check_result) {
            s_device_info_manual_ota_check_active = false;
            s_device_info_manual_ota_result_visible = true;
            s_device_info_manual_ota_result_revision = update_status.revision;
        }
        bool show_manual_ota_state =
            s_device_info_manual_ota_check_active ||
            (s_device_info_manual_ota_result_visible &&
             update_status.revision == s_device_info_manual_ota_result_revision);
        if (s_device_info_ota_result_dismissed &&
            update_status.revision != s_device_info_ota_result_revision) {
            s_device_info_ota_result_dismissed = false;
        }
        bool ota_result_dismissed =
            s_device_info_ota_result_dismissed &&
            update_status.revision == s_device_info_ota_result_revision;
        bool background_download_active =
            update_status.state == FIRMWARE_UPDATE_STATE_DOWNLOADING ||
            update_status.state == FIRMWARE_UPDATE_STATE_VERIFYING;
        if (!background_download_active) {
            ctx->background_ota_check_feedback = false;
        }

        switch (update_status.state) {
        case FIRMWARE_UPDATE_STATE_CHECKING:
            if (show_manual_ota_state) {
                view_state = SCREEN_DEVICE_INFO_UPDATE_CHECKING;
            }
            break;
        case FIRMWARE_UPDATE_STATE_DOWNLOADING:
        case FIRMWARE_UPDATE_STATE_VERIFYING:
            if (ctx->background_ota_check_feedback) {
                view_state = SCREEN_DEVICE_INFO_UPDATE_CHECKING;
            }
            break;
        case FIRMWARE_UPDATE_STATE_UP_TO_DATE:
            if (show_manual_ota_state && !ota_result_dismissed) {
                view_state = SCREEN_DEVICE_INFO_UPDATE_UP_TO_DATE;
            }
            break;
        case FIRMWARE_UPDATE_STATE_AVAILABLE:
            if (show_manual_ota_state ||
                firmware_auto_check_has_wifi_candidate()) {
                view_state = SCREEN_DEVICE_INFO_UPDATE_AVAILABLE;
            }
            break;
        case FIRMWARE_UPDATE_STATE_STAGED:
            ctx->manual_ota_failed_candidate_visible = false;
            ctx->manual_ota_failed_candidate_text[0] = '\0';
            if (show_manual_ota_state && update_status.last_error != ESP_OK &&
                !ota_result_dismissed) {
                view_state = SCREEN_DEVICE_INFO_UPDATE_CHECK_FAILED;
            }
            else {
                view_state = SCREEN_DEVICE_INFO_UPDATE_STAGED;
            }
            break;
        case FIRMWARE_UPDATE_STATE_FAILED:
            if (ctx->manual_ota_failed_candidate_visible) {
                view_state = SCREEN_DEVICE_INFO_UPDATE_AVAILABLE;
            }
            else if (show_manual_ota_state && !ota_result_dismissed) {
                view_state = SCREEN_DEVICE_INFO_UPDATE_CHECK_FAILED;
            }
            break;
        default:
            break;
        }
        char available_version[64] = {0};
        if (view_state == SCREEN_DEVICE_INFO_UPDATE_AVAILABLE) {
            if (update_status.state == FIRMWARE_UPDATE_STATE_FAILED &&
                ctx->manual_ota_failed_candidate_visible) {
                strlcpy(available_version,
                        ctx->manual_ota_failed_candidate_text,
                        sizeof(available_version));
            }
            else {
                screen_get_available_firmware_version(&update_status,
                                                      available_version,
                                                      sizeof(available_version));
            }
        }
        else if (view_state == SCREEN_DEVICE_INFO_UPDATE_STAGED) {
            screen_get_staged_firmware_version(available_version,
                                               sizeof(available_version));
        }
        screen_device_info_set_update_state(
            ctx->device_info,
            view_state,
            available_version[0] ? available_version : update_status.target_version);
        screen_update_manual_ota(ctx, &update_status);
    }
}

static void screen_device_info_refresh_timer_cb(lv_timer_t *timer)
{
    screen_ctx_t *ctx = lv_timer_get_user_data(timer);
    screen_update_device_info(ctx);
}

static void screen_device_info_check_update_cb(screen_device_info_t *view,
                                               void *user_data)
{
    screen_ctx_t *ctx = user_data;
    firmware_update_status_t status = {0};
    if (ctx && firmware_update_get_status(&status) == ESP_OK &&
        (status.state == FIRMWARE_UPDATE_STATE_DOWNLOADING ||
         status.state == FIRMWARE_UPDATE_STATE_VERIFYING)) {
        ctx->background_ota_check_feedback = true;
        screen_device_info_set_checking(view, true);
        ESP_LOGI(TAG,
                 "Firmware is already downloading in background; showing checking feedback only");
        return;
    }

    esp_err_t err = firmware_update_check_async();
    if (err != ESP_OK) {
        ESP_LOGW(TAG, "Cannot start firmware update check: %s", esp_err_to_name(err));
        return;
    }

    s_device_info_manual_ota_check_active = true;
    s_device_info_manual_ota_result_visible = false;
    s_device_info_ota_result_dismissed = false;
    if (ctx) {
        ctx->manual_ota_failed_candidate_visible = false;
        ctx->manual_ota_failed_candidate_text[0] = '\0';
    }
    ESP_LOGI(TAG, "Firmware update check requested from device information page");
    screen_device_info_set_checking(view, true);
}

static void screen_device_info_upgrade_cb(screen_device_info_t *view,
                                          void *user_data)
{
    (void)view;
    screen_ctx_t *ctx = user_data;
    if (!ctx || !ctx->ota_update) {
        return;
    }

    firmware_update_status_t status = {0};
    bool status_valid = firmware_update_get_status(&status) == ESP_OK;
    bool staged = status_valid && status.state == FIRMWARE_UPDATE_STATE_STAGED;
    bool retry_failed_download = status_valid &&
                                 status.state == FIRMWARE_UPDATE_STATE_FAILED &&
                                 ctx->manual_ota_failed_candidate_visible;
    if (status_valid && status.state == FIRMWARE_UPDATE_STATE_AVAILABLE) {
        screen_get_available_firmware_version(
            &status,
            ctx->manual_ota_failed_candidate_text,
            sizeof(ctx->manual_ota_failed_candidate_text));
        ctx->manual_ota_failed_candidate_visible = false;
    }

    app_set_manual_ota_web_lock(true);
    ctx->manual_ota_active = true;
    firmware_auto_check_set_manual_ota_active(true);
    ctx->manual_ota_retry_check = retry_failed_download;
    ctx->manual_ota_activation_requested = staged;
    ctx->manual_ota_reboot_requested = false;
    ctx->manual_ota_retry_activation = false;
    ctx->manual_ota_failure_visible = false;
    screen_ota_update_show_updating(ctx->ota_update, 0);

    ctx->manual_ota_start_timer = lv_timer_create(screen_manual_ota_start_timer_cb,
                                                   SCREEN_MANUAL_OTA_START_DELAY_MS,
                                                   ctx);
    if (ctx->manual_ota_start_timer) {
        lv_timer_set_repeat_count(ctx->manual_ota_start_timer, 1);
        lv_timer_set_auto_delete(ctx->manual_ota_start_timer, true);
        return;
    }

    ESP_LOGW(TAG, "Cannot defer OTA installation; starting immediately");
    screen_manual_ota_start_install(ctx);
}

static void screen_device_info_hidden_cb(screen_device_info_t *view,
                                         void *user_data)
{
    screen_ctx_t *ctx = user_data;
    if (!ctx || view != ctx->device_info || ctx != s_screen_ctx) {
        return;
    }

    firmware_update_status_t status = {0};
    if (firmware_update_get_status(&status) == ESP_OK &&
        (status.state == FIRMWARE_UPDATE_STATE_UP_TO_DATE ||
         status.state == FIRMWARE_UPDATE_STATE_FAILED ||
         (status.state == FIRMWARE_UPDATE_STATE_STAGED &&
          status.last_error != ESP_OK))) {
        s_device_info_ota_result_dismissed = true;
        s_device_info_ota_result_revision = status.revision;
        screen_device_info_set_update_state(view,
                                            SCREEN_DEVICE_INFO_UPDATE_IDLE,
                                            NULL);
        ESP_LOGI(TAG,
                 "Device information OTA result dismissed: state=%s revision=%" PRIu32,
                 firmware_update_state_to_string(status.state),
                 status.revision);
    }
}

static void screen_manual_ota_start_timer_cb(lv_timer_t *timer)
{
    screen_ctx_t *ctx = lv_timer_get_user_data(timer);
    if (!ctx || ctx->manual_ota_start_timer != timer) {
        return;
    }

    ctx->manual_ota_start_timer = NULL;
    screen_manual_ota_start_install(ctx);
}

static void screen_manual_ota_start_install(screen_ctx_t *ctx)
{
    if (!ctx || !ctx->manual_ota_active) {
        return;
    }

    if (ctx->manual_ota_retry_check) {
        esp_err_t check_err = firmware_update_check_async();
        if (check_err != ESP_OK) {
            ctx->manual_ota_retry_check = false;
            screen_manual_ota_show_failure(ctx, check_err, false);
        }
        else {
            ESP_LOGI(TAG, "Rechecking firmware before retrying failed download");
        }
        return;
    }

    firmware_update_status_t status = {0};
    bool staged = firmware_update_get_status(&status) == ESP_OK &&
                  status.state == FIRMWARE_UPDATE_STATE_STAGED;
    if (staged) {
        ctx->manual_ota_activation_requested = true;
        esp_err_t activate_err = firmware_update_activate_staged();
        if (activate_err != ESP_OK) {
            ctx->manual_ota_activation_requested = false;
            screen_manual_ota_show_failure(ctx, activate_err, true);
            return;
        }
        ESP_LOGI(TAG, "Previously staged firmware activation requested");
        return;
    }

    esp_err_t err = firmware_update_install_async();
    if (err != ESP_OK) {
        screen_manual_ota_show_failure(ctx, err, false);
        return;
    }

    ESP_LOGI(TAG, "Manual firmware installation requested");
}

static void screen_manual_ota_retry_cb(screen_ota_update_t *view,
                                       void *user_data)
{
    screen_ctx_t *ctx = user_data;
    if (!ctx || view != ctx->ota_update || !ctx->manual_ota_active) {
        return;
    }

    app_set_manual_ota_web_lock(true);
    screen_ota_update_show_updating(view, 0);
    ctx->manual_ota_failure_visible = false;
    ctx->manual_ota_reboot_requested = false;

    esp_err_t err;
    if (ctx->manual_ota_retry_activation) {
        ctx->manual_ota_activation_requested = true;
        ctx->manual_ota_retry_activation = false;
        err = firmware_update_activate_staged();
        if (err == ESP_OK) {
            ESP_LOGI(TAG, "Manual staged firmware activation retry requested");
            return;
        }
        ctx->manual_ota_activation_requested = false;
        screen_manual_ota_show_failure(ctx, err, true);
        return;
    }

    ctx->manual_ota_retry_check = true;
    ctx->manual_ota_activation_requested = false;
    err = firmware_update_check_async();
    if (err == ESP_OK) {
        ESP_LOGI(TAG, "Manual firmware update retry check requested");
        return;
    }

    ctx->manual_ota_retry_check = false;
    screen_manual_ota_show_failure(ctx, err, false);
}

static void screen_manual_ota_cancel_cb(screen_ota_update_t *view,
                                        void *user_data)
{
    screen_ctx_t *ctx = user_data;
    if (!ctx || view != ctx->ota_update) {
        return;
    }

    ctx->manual_ota_active = false;
    ctx->manual_ota_retry_check = false;
    ctx->manual_ota_activation_requested = false;
    ctx->manual_ota_reboot_requested = false;
    ctx->manual_ota_retry_activation = false;
    ctx->manual_ota_failure_visible = false;
    firmware_auto_check_set_manual_ota_active(false);
    app_set_manual_ota_web_lock(false);
    screen_ota_update_hide(view);
    ESP_LOGI(TAG, "Manual firmware update result dismissed");
}

static void screen_update_manual_ota(screen_ctx_t *ctx,
                                     const firmware_update_status_t *status)
{
    if (!ctx || !ctx->ota_update || !status || !ctx->manual_ota_active) {
        return;
    }

    /* A failed manual OTA is a user-decision state. Background Wi-Fi or daily
     * checks share the firmware state machine, but must not replace this page.
     * Retry and Cancel both clear this latch before starting their next UI
     * transition. */
    if (ctx->manual_ota_failure_visible) {
        return;
    }

    switch (status->state) {
    case FIRMWARE_UPDATE_STATE_CHECKING:
        screen_ota_update_show_updating(ctx->ota_update, 0);
        break;

    case FIRMWARE_UPDATE_STATE_AVAILABLE:
        if (ctx->manual_ota_retry_check) {
            ctx->manual_ota_retry_check = false;
            esp_err_t err = firmware_update_install_async();
            if (err != ESP_OK) {
                screen_manual_ota_show_failure(ctx, err, false);
            }
            else {
                ESP_LOGI(TAG, "Manual firmware installation retry requested");
            }
        }
        break;

    case FIRMWARE_UPDATE_STATE_DOWNLOADING:
    case FIRMWARE_UPDATE_STATE_VERIFYING:
        screen_ota_update_show_updating(ctx->ota_update, status->progress);
        break;

    case FIRMWARE_UPDATE_STATE_STAGED:
        screen_ota_update_show_updating(ctx->ota_update, 100);
        if (status->last_error != ESP_OK) {
            ctx->manual_ota_activation_requested = false;
            screen_manual_ota_show_failure(ctx, status->last_error, true);
        }
        else if (!ctx->manual_ota_activation_requested) {
            ctx->manual_ota_activation_requested = true;
            esp_err_t err = firmware_update_activate_staged();
            if (err != ESP_OK) {
                ctx->manual_ota_activation_requested = false;
                screen_manual_ota_show_failure(ctx, err, true);
            }
            else {
                ESP_LOGI(TAG, "Downloaded firmware staged; activation requested");
            }
        }
        break;

    case FIRMWARE_UPDATE_STATE_ACTIVATING:
        screen_ota_update_show_updating(ctx->ota_update, 100);
        break;

    case FIRMWARE_UPDATE_STATE_READY_TO_REBOOT:
        screen_ota_update_show_restarting(ctx->ota_update);
        if (!ctx->manual_ota_reboot_requested) {
            ctx->manual_ota_reboot_requested = true;
            esp_err_t err = firmware_update_reboot();
            if (err != ESP_OK) {
                ctx->manual_ota_reboot_requested = false;
                screen_manual_ota_show_failure(ctx, err, false);
            }
            else {
                ESP_LOGI(TAG, "Firmware activated; reboot requested");
            }
        }
        break;

    case FIRMWARE_UPDATE_STATE_REBOOTING:
        screen_ota_update_show_restarting(ctx->ota_update);
        break;

    case FIRMWARE_UPDATE_STATE_FAILED:
        ctx->manual_ota_retry_check = false;
        ctx->manual_ota_activation_requested = false;
        screen_manual_ota_show_failure(ctx, status->last_error, false);
        break;

    case FIRMWARE_UPDATE_STATE_UP_TO_DATE:
        if (ctx->manual_ota_retry_check) {
            ctx->manual_ota_retry_check = false;
            screen_manual_ota_show_failure(ctx, ESP_ERR_NOT_FOUND, false);
        }
        break;

    case FIRMWARE_UPDATE_STATE_IDLE:
    case FIRMWARE_UPDATE_STATE_BOOT_VERIFYING:
    case FIRMWARE_UPDATE_STATE_SUCCESS:
    case FIRMWARE_UPDATE_STATE_ROLLED_BACK:
    default:
        break;
    }
}

static void screen_manual_ota_show_failure(screen_ctx_t *ctx,
                                           esp_err_t error,
                                           bool retry_activation)
{
    if (!ctx || !ctx->ota_update) {
        return;
    }
    app_set_manual_ota_web_lock(false);
    if (!retry_activation) {
        firmware_update_status_t status = {0};
        bool failed_download = firmware_update_get_status(&status) == ESP_OK &&
                               status.state == FIRMWARE_UPDATE_STATE_FAILED &&
                               status.target_version[0] != '\0';
        ctx->manual_ota_failed_candidate_visible = failed_download;
        if (failed_download && !ctx->manual_ota_failed_candidate_text[0]) {
            screen_format_target_firmware_version(
                status.target_version,
                NULL,
                ctx->manual_ota_failed_candidate_text,
                sizeof(ctx->manual_ota_failed_candidate_text));
        }
        else if (!failed_download) {
            ctx->manual_ota_failed_candidate_text[0] = '\0';
        }
    }
    bool already_visible = ctx->manual_ota_failure_visible &&
                           ctx->manual_ota_retry_activation == retry_activation;
    ctx->manual_ota_retry_activation = retry_activation;
    ctx->manual_ota_failure_visible = true;
    screen_ota_update_show_failed(ctx->ota_update);
    if (!already_visible) {
        ESP_LOGE(TAG,
                 "Manual firmware update failed: %s (retry=%s)",
                 esp_err_to_name(error),
                 retry_activation ? "activate" : "check-and-download");
    }
}

static bool screen_get_netif_ipv4(const char *if_key,
                                  char *output,
                                  size_t output_size)
{
    if (!if_key || !output || output_size == 0) {
        return false;
    }

    output[0] = '\0';
    esp_netif_t *netif = esp_netif_get_handle_from_ifkey(if_key);
    if (!netif) {
        return false;
    }

    esp_netif_ip_info_t ip_info = {0};
    if (esp_netif_get_ip_info(netif, &ip_info) != ESP_OK || ip_info.ip.addr == 0) {
        return false;
    }

    snprintf(output, output_size, IPSTR, IP2STR(&ip_info.ip));
    return true;
}

static void screen_get_firmware_version(char *output, size_t output_size)
{
    if (!output || output_size == 0) {
        return;
    }

    const esp_app_desc_t *description = esp_app_get_description();
    if (!description) {
        strlcpy(output, "--", output_size);
        return;
    }

    char month_name[4] = {0};
    int day = 0;
    int year = 0;
    int month = 0;
    if (sscanf(description->date, "%3s %d %d", month_name, &day, &year) == 3) {
        month = screen_month_number(month_name);
    }

    if (month > 0) {
        snprintf(output,
                 output_size,
                 "%s%s(%04d%02d%02d)",
                 description->version[0] == 'v' ? "" : "v",
                 description->version,
                 year,
                 month,
                 day);
    }
    else {
        snprintf(output,
                 output_size,
                 "%s%s",
                 description->version[0] == 'v' ? "" : "v",
                 description->version);
    }
}

static void screen_get_available_firmware_version(const firmware_update_status_t *status,
                                                  char *output,
                                                  size_t output_size)
{
    if (!status || !output || output_size == 0) {
        return;
    }
    output[0] = '\0';
    if (!status->target_version[0]) {
        return;
    }

    firmware_manifest_t manifest = {0};
    const char *published_at = NULL;
    if (firmware_update_get_available_manifest(&manifest) == ESP_OK) {
        published_at = manifest.published_at;
    }
    screen_format_target_firmware_version(status->target_version,
                                          published_at,
                                          output,
                                          output_size);
}

static void screen_get_staged_firmware_version(char *output, size_t output_size)
{
    if (!output || output_size == 0) {
        return;
    }
    output[0] = '\0';

    firmware_update_staged_info_t staged = {0};
    if (firmware_update_get_staged_info(&staged) != ESP_OK) {
        return;
    }
    screen_format_target_firmware_version(staged.version,
                                          staged.published_at,
                                          output,
                                          output_size);
}

static void screen_format_target_firmware_version(const char *version,
                                                  const char *published_at,
                                                  char *output,
                                                  size_t output_size)
{
    if (!version || !version[0] || !output || output_size == 0) {
        return;
    }

    const char *prefix = version[0] == 'v' ? "" : "v";
    if (published_at && strlen(published_at) >= 10) {
        snprintf(output,
                 output_size,
                 "%s%s(%.4s%.2s%.2s)",
                 prefix,
                 version,
                 published_at,
                 published_at + 5,
                 published_at + 8);
        return;
    }
    snprintf(output, output_size, "%s%s", prefix, version);
}

static int screen_month_number(const char *month_name)
{
    static const char *const months[] = {
        "Jan", "Feb", "Mar", "Apr", "May", "Jun",
        "Jul", "Aug", "Sep", "Oct", "Nov", "Dec",
    };

    if (!month_name) {
        return 0;
    }

    for (size_t i = 0; i < sizeof(months) / sizeof(months[0]); i++) {
        if (strcmp(month_name, months[i]) == 0) {
            return (int)i + 1;
        }
    }
    return 0;
}

static void screen_device_info_open_gesture_cb(lv_event_t *event)
{
    screen_ctx_t *ctx = lv_event_get_user_data(event);
    lv_indev_t *indev = lv_indev_active();
    if (!ctx || !ctx->device_info || !indev || !screen_device_info_is_available()) {
        return;
    }

    if (lv_indev_get_gesture_dir(indev) == LV_DIR_BOTTOM) {
        ESP_LOGI(TAG, "Opening device information page by swipe-down gesture");
        lv_indev_wait_release(indev);
        screen_ui_show_device_info();
    }
}

static void screen_device_info_close_gesture_cb(lv_event_t *event)
{
    screen_ctx_t *ctx = lv_event_get_user_data(event);
    lv_indev_t *indev = lv_indev_active();
    if (!ctx || !ctx->device_info || !indev) {
        return;
    }

    if (lv_indev_get_gesture_dir(indev) == LV_DIR_TOP) {
        ESP_LOGI(TAG, "Closing device information page by swipe-up gesture");
        lv_indev_wait_release(indev);
        screen_ui_hide_device_info();
    }
}

static void screen_create_status_bar(screen_ctx_t *ctx, lv_obj_t *screen)
{
    ctx->status_bar = system_status_bar_create(screen);
}

static void screen_create_pages(screen_ctx_t *ctx, lv_obj_t *screen, const screen_config_t *config)
{
    ctx->tileview = lv_tileview_create(screen);
    /* Keep TileView as the page container, but do not let pointer dragging
     * continuously move and redraw it. Horizontal gestures switch pages in
     * one step from screen_page_gesture_cb instead. */
    lv_obj_remove_flag(ctx->tileview,
                       LV_OBJ_FLAG_SCROLLABLE |
                           LV_OBJ_FLAG_SCROLL_MOMENTUM |
                           LV_OBJ_FLAG_SCROLL_ELASTIC);
    lv_obj_set_size(ctx->tileview, LV_PCT(100), LV_VER_RES - SYSTEM_STATUS_BAR_HEIGHT);
    lv_obj_align(ctx->tileview, LV_ALIGN_TOP_MID, 0, SYSTEM_STATUS_BAR_HEIGHT);
    lv_obj_set_style_bg_opa(ctx->tileview, LV_OPA_TRANSP, 0);
    lv_obj_set_style_border_width(ctx->tileview, 0, 0);
    lv_obj_set_style_pad_all(ctx->tileview, 0, 0);
    lv_obj_set_scrollbar_mode(ctx->tileview, LV_SCROLLBAR_MODE_OFF);
    lv_obj_add_event_cb(ctx->tileview, screen_tileview_event_cb, LV_EVENT_VALUE_CHANGED, ctx);
    lv_obj_add_event_cb(screen, screen_page_gesture_cb, LV_EVENT_GESTURE, ctx);
    ctx->page_gesture_release_timer =
        lv_timer_create(screen_page_gesture_release_timer_cb,
                        SCREEN_PAGE_GESTURE_RELEASE_POLL_MS,
                        ctx);
    if (ctx->page_gesture_release_timer) {
        lv_timer_pause(ctx->page_gesture_release_timer);
    }
    else {
        ESP_LOGW(TAG, "Failed to create split-view gesture release timer");
    }

    ctx->tiles = lv_malloc(sizeof(lv_obj_t *) * config->screen_count);
    ctx->main_views = lv_malloc(sizeof(main_view_t *) * config->screen_count);
    if (!ctx->tiles || !ctx->main_views) {
        lv_free(ctx->tiles);
        lv_free(ctx->main_views);
        ctx->tiles = NULL;
        ctx->main_views = NULL;
        return;
    }
    memset(ctx->tiles, 0, sizeof(lv_obj_t *) * config->screen_count);
    memset(ctx->main_views, 0, sizeof(main_view_t *) * config->screen_count);

    for (size_t i = 0; i < config->screen_count; i++) {
        lv_obj_t *tile = lv_tileview_add_tile(ctx->tileview, (uint8_t)i, 0, screen_page_scroll_dirs(i, config->screen_count));
        ctx->tiles[i] = tile;
        lv_obj_set_style_bg_opa(tile, LV_OPA_TRANSP, 0);
        lv_obj_set_style_border_width(tile, 0, 0);
        lv_obj_set_style_pad_all(tile, 0, 0);
        const screen_view_t *view = &config->screens[i];
        if (screen_view_has_badges_or_entities(view)) {
            ctx->main_views[i] = main_view_create_deferred(tile, view);
        }
        else {
            screen_create_default_content(ctx,
                                          tile,
                                          -(SYSTEM_STATUS_BAR_HEIGHT / 2));
        }
    }

    ctx->home_cards_building = true;
    ctx->home_card_build_page = 0;
}

static void screen_ui_finish_home_card_build(screen_ctx_t *ctx)
{
    ctx->home_cards_building = false;
    if (ctx->home_card_build_timer) {
        lv_timer_delete(ctx->home_card_build_timer);
        ctx->home_card_build_timer = NULL;
    }

    /* Bind newly built cards before clearing the loading overlay. */
    ha_entity_store_t *store = app_get_ha_entity_store();
    if (store) {
        for (size_t i = 0; i < ctx->page_count; i++) {
            if (ctx->main_views[i]) {
                main_view_set_entity_store(ctx->main_views[i], store);
            }
        }
        ha_entity_store_prune_unreferenced(store);
        esp_err_t err = ha_entity_store_sync(store);
        if (err != ESP_OK) {
            ESP_LOGW(TAG,
                     "Failed to synchronize entities after screen configuration reload: %s",
                     esp_err_to_name(err));
        }
    }
    screen_ui_sync_home_loading();
}

static void screen_ui_home_card_build_timer_cb(lv_timer_t *timer)
{
    screen_ctx_t *ctx = timer ? lv_timer_get_user_data(timer) : s_screen_ctx;
    if (!ctx || ctx != s_screen_ctx || !ctx->home_cards_building) {
        return;
    }
    if (timer && bsp_lcd_boot_screen_active()) {
        return;
    }

    while (ctx->home_card_build_page < ctx->page_count) {
        main_view_t *view = ctx->main_views[ctx->home_card_build_page];
        if (view && main_view_build_next_card(view)) {
            return;
        }
        ctx->home_card_build_page++;
        if (view) {
            return;
        }
    }
    screen_ui_finish_home_card_build(ctx);
}

static void screen_create_indicator(screen_ctx_t *ctx, lv_obj_t *screen)
{
    if (!ctx || !screen || ctx->page_count < 2) {
        return;
    }

    ctx->screen_indicator = screen_indicator_create(screen, ctx->page_count);
    if (!ctx->screen_indicator) {
        ESP_LOGW(TAG, "Failed to create screen indicator");
    }
}

static void screen_create_default_content(screen_ctx_t *ctx,
                                          lv_obj_t *parent,
                                          lv_coord_t y_offset)
{
    lv_obj_t *container = lv_obj_create(parent);
    lv_obj_remove_style_all(container);
    lv_obj_remove_flag(container, LV_OBJ_FLAG_SCROLLABLE);
    lv_obj_set_size(container, SCREEN_DEFAULT_CONTENT_WIDTH, LV_SIZE_CONTENT);
    lv_obj_set_layout(container, LV_LAYOUT_FLEX);
    lv_obj_set_flex_flow(container, LV_FLEX_FLOW_COLUMN);
    lv_obj_set_flex_align(container,
                          LV_FLEX_ALIGN_CENTER,
                          LV_FLEX_ALIGN_CENTER,
                          LV_FLEX_ALIGN_CENTER);
    lv_obj_set_style_pad_all(container, 0, 0);
    lv_obj_set_style_pad_gap(container, 8, 0);

    lv_obj_t *image = lv_img_create(container);
    lv_img_set_src(image, &no_entity_160);

    lv_obj_t *label = lv_label_create(container);
    lv_label_set_long_mode(label, LV_LABEL_LONG_MODE_WRAP);
    lv_obj_set_width(label, LV_PCT(100));
    ui_i18n_label_set_text(label,
                      i18n_get(I18N_SYSTEM_NO_ENTITIES));
    lv_obj_add_style(label, &ctx->home_text_style, 0);
    lv_obj_set_style_text_font(label, ha_ui_font_regular(16), 0);
    lv_obj_set_style_text_align(label, LV_TEXT_ALIGN_CENTER, 0);

    lv_obj_align(container, LV_ALIGN_CENTER, 0, y_offset);
}

static bool screen_view_has_badges_or_entities(const screen_view_t *view)
{
    if (!view) {
        return false;
    }

    for (size_t i = 0; view->badges && i < view->badge_count; i++) {
        if (view->badges[i].type == SCREEN_BADGE_TYPE_ENTITY &&
            view->badges[i].has_data &&
            badge_display_supported(view->badges[i].data.entity)) {
            return true;
        }
    }

    for (size_t i = 0; view->cards && i < view->card_count; i++) {
        const screen_card_config_t *card = &view->cards[i];
        if (card->type == SCREEN_CARD_TYPE_STATISTICS_GRAPH ||
            card->type == SCREEN_CARD_TYPE_ENERGY_USAGE_GRAPH || 
            card->type == SCREEN_CARD_TYPE_ENERGY_SOURCES_TABLE ||
            card->type == SCREEN_CARD_TYPE_ENERGY_DISTRIBUTION ||
            card->type == SCREEN_CARD_TYPE_ENERGY_DATE_SELECTION ||
            (card->type == SCREEN_CARD_TYPE_TILE &&
            card->data.tile.entity &&
            card->data.tile.entity[0] != '\0')) {
            return true;
        }
    }

    return false;
}
static lv_dir_t screen_page_scroll_dirs(size_t index, size_t count)
{
    lv_dir_t dir = LV_DIR_NONE;
    if (index > 0) {
        dir = (lv_dir_t)(dir | LV_DIR_LEFT);
    }
    if (index + 1 < count) {
        dir = (lv_dir_t)(dir | LV_DIR_RIGHT);
    }

    return dir;
}

static void screen_page_gesture_cb(lv_event_t *event)
{
    screen_ctx_t *ctx = lv_event_get_user_data(event);
    lv_indev_t *indev = lv_indev_active();
    if (!ctx || ctx != s_screen_ctx || !indev || !ctx->tileview ||
        (ctx->home_loading_overlay &&
         !lv_obj_has_flag(ctx->home_loading_overlay, LV_OBJ_FLAG_HIDDEN)) ||
        ctx->page_count < 2 || lv_screen_active() != ctx->root_screen) {
        return;
    }

    if (ctx->page_gesture_handled) {
        return;
    }

    lv_dir_t direction = lv_indev_get_gesture_dir(indev);
    size_t next_page = ctx->active_page;
    if (direction == LV_DIR_LEFT) {
        if (next_page + 1 < ctx->page_count) {
            next_page++;
        }
    }
    else if (direction == LV_DIR_RIGHT) {
        if (next_page > 0) {
            next_page--;
        }
    }
    else {
        return;
    }

    /* LVGL can deliver more than one gesture event during the same pointer
     * cycle (for example while moving and again on release). Latch the first
     * horizontal gesture until the input device has physically released so
     * one swipe can advance at most one page. */
    if (ctx->page_gesture_release_timer) {
        ctx->page_gesture_handled = true;
        ctx->page_gesture_indev = indev;
        lv_timer_reset(ctx->page_gesture_release_timer);
        lv_timer_resume(ctx->page_gesture_release_timer);
    }

    /* A recognized horizontal gesture must not turn into a card click when
     * the pointer is released, including gestures at the first/last page. */
    lv_indev_wait_release(indev);
    if (next_page == ctx->active_page) {
        return;
    }

    lv_tileview_set_tile_by_index(ctx->tileview,
                                  (uint32_t)next_page,
                                  0,
                                  LV_ANIM_OFF);
    screen_update_active_page(ctx, next_page);
}

static void screen_page_gesture_release_timer_cb(lv_timer_t *timer)
{
    screen_ctx_t *ctx = lv_timer_get_user_data(timer);
    if (!ctx || ctx != s_screen_ctx || !ctx->page_gesture_handled ||
        !ctx->page_gesture_indev) {
        lv_timer_pause(timer);
        return;
    }

    if (lv_indev_get_state(ctx->page_gesture_indev) != LV_INDEV_STATE_RELEASED) {
        return;
    }

    ctx->page_gesture_handled = false;
    ctx->page_gesture_indev = NULL;
    lv_timer_pause(timer);
}

static void screen_tileview_event_cb(lv_event_t *event)
{
    screen_ctx_t *ctx = lv_event_get_user_data(event);
    lv_obj_t *active_tile = lv_tileview_get_tile_active(lv_event_get_target_obj(event));
    if (!ctx || !active_tile || !ctx->tiles) {
        return;
    }

    for (size_t i = 0; i < ctx->page_count; i++) {
        if (ctx->tiles[i] == active_tile) {
            screen_update_active_page(ctx, i);
            return;
        }
    }
}

static void screen_update_active_page(screen_ctx_t *ctx, size_t active_page)
{
    if (!ctx || !ctx->config || active_page >= ctx->page_count) {
        return;
    }

    ctx->active_page = active_page;
    screen_indicator_set_active(ctx->screen_indicator, active_page);
    const screen_view_t *view = &ctx->config->screens[active_page];
    screen_ui_set_status_title(view->title ? view->title : "");
}

static bool screen_find_page_position(const screen_ctx_t *ctx, int32_t screen_index, size_t *position)
{
    if (!ctx || !ctx->config || !ctx->config->screens || !position) {
        return false;
    }

    for (size_t i = 0; i < ctx->page_count; i++) {
        if (ctx->config->screens[i].index == screen_index) {
            *position = i;
            return true;
        }
    }

    return false;
}

/* LVGL timer callbacks already run under the display task's LVGL lock. */
static void screen_ui_language_timer_cb(lv_timer_t *timer)
{
    (void)timer;
    screen_ui_sync_home_loading();
    if (ha_ui_font_refresh_fallbacks()) {
        /* Existing labels keep pointers to the mutable bitmap font wrappers,
         * so invalidating the active screen is sufficient after attaching the
         * newly installed TTF fallback. */
        lv_obj_invalidate(lv_screen_active());
    }
    const uint32_t revision = i18n_get_revision();
    if (revision != s_rendered_language_revision && s_screen_ctx) {
        s_rendered_language_revision = revision;
        ui_i18n_refresh_labels();
        energy_date_selection_detail_refresh_language();
        ha_entity_store_t *store = app_get_ha_entity_store();
        for (size_t i = 0; s_screen_ctx->main_views && i < s_screen_ctx->page_count; ++i)
            main_view_refresh_language(s_screen_ctx->main_views[i], store);
        if (screen_state_get_current() == SCREEN_PAGE_AP_PROVISIONING)
            screen_ui_render_ap_provisioning_page();
        screen_update_device_info(s_screen_ctx);
        /* Recreate formatted notification descriptions without dismissing the
         * underlying condition. Simple labels, password timers and OTA views
         * are updated in place and retain their state. */
        if (s_active_notification) {
            notification_t *previous = s_active_notification;
            s_active_notification = NULL;
            s_visible_notification = 0;
            notification_close(previous);
        }
        screen_ui_sync_notification();
        s_language_detail_pending = true;
    }
    if (s_language_detail_pending && more_info_screen_refresh_language())
        s_language_detail_pending = false;
}
