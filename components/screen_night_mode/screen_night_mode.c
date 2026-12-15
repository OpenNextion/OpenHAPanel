#include "screen_night_mode.h"

#include <string.h>
#include <stdio.h>
#include <time.h>
#include "esp_log.h"
#include "esp_event.h"
#include "freertos/FreeRTOS.h"
#include "freertos/semphr.h"
#include "freertos/timers.h"
#include "cJSON.h"
#include "cjson_helpers.h"
#include "littlefs.h"
#include "bsp_lcd.h"
#include "sys_time_api.h"
#include "webserver_config_api.h"
#include "webserver_config.h"
#include "webserver_screen.h"

#define NIGHT_MODE_INVALID_TIME_RECHECK_MS (30000)
#define NIGHT_MODE_CONFIG_FILE "night_mode.json"
#define NIGHT_MODE_TIME_STR_LEN 10
#define NIGHT_MODE_MIN_VALID_UNIX_TIME ((time_t)1577836800) /* 2020-01-01 UTC */

static const char *TAG = "night_mode";

extern night_mode_config_t s_night_mode_config;
static TimerHandle_t s_night_mode_timer = NULL;
static SemaphoreHandle_t s_night_mode_mutex = NULL;
static bool s_in_night_period;
static bool s_time_state_known;
static bool s_time_synced_this_boot;
static bool s_display_ready;
static bool s_startup_assumed_night_brightness;
static bool s_suppressed_while_time_unknown;
static bool s_last_effective_mode_known;
static bool s_last_effective_night_mode;

static esp_err_t night_mode_save_config(const night_mode_config_t *config);

static void night_mode_lock(void)
{
    if (s_night_mode_mutex) {
        xSemaphoreTake(s_night_mode_mutex, portMAX_DELAY);
    }
}

static void night_mode_unlock(void)
{
    if (s_night_mode_mutex) {
        xSemaphoreGive(s_night_mode_mutex);
    }
}

static bool night_mode_has_valid_epoch(void)
{
    time_t now = 0;
    time(&now);
    return now >= NIGHT_MODE_MIN_VALID_UNIX_TIME;
}

static bool night_mode_is_time_valid(void)
{
    return s_time_synced_this_boot && night_mode_has_valid_epoch() &&
           sys_time_get_dst_sync_status();
}

static bool night_mode_parse_time(const char *time_str, int *hour, int *min)
{
    if (!time_str || !hour || !min || strlen(time_str) < 5) {
        return false;
    }

    int h, m;
    char trailing_char;
    if (sscanf(time_str, "%d:%d%c", &h, &m, &trailing_char) != 2 ||
        h < 0 || h > 23 || m < 0 || m > 59) {
        return false;
    }

    *hour = h;
    *min = m;
    return true;
}

static bool night_mode_is_in_time_range(const char *from, const char *to)
{
    if (!from || !to || !night_mode_is_time_valid()) {
        return false;
    }

    int from_h, from_m, to_h, to_m;
    if (!night_mode_parse_time(from, &from_h, &from_m) ||
        !night_mode_parse_time(to, &to_h, &to_m)) {
        return false;
    }

    struct tm *current_tm_ptr = sys_time_get_local_time();
    if (!current_tm_ptr) {
        return false;
    }
    struct tm current_tm = *current_tm_ptr;

    int current_min = current_tm.tm_hour * 60 + current_tm.tm_min;
    int from_min = from_h * 60 + from_m;
    int to_min = to_h * 60 + to_m;
    if (from_min > to_min) {
        return current_min >= from_min || current_min <= to_min;
    }
    return current_min >= from_min && current_min <= to_min;
}

static bool night_mode_should_apply(void)
{
    return s_night_mode_config.enable &&
           !s_night_mode_config.suppressed_this_period &&
           night_mode_is_in_time_range(s_night_mode_config.from,
                                       s_night_mode_config.to);
}

static uint8_t night_mode_get_manual_brightness(void)
{
    device_info_t *dev_info = webserver_config_get_device_info();
    return dev_info && dev_info->brightness != 0 ? dev_info->brightness : 100;
}

static void night_mode_record_effective_mode_locked(bool night_mode)
{
    bool changed = !s_last_effective_mode_known ||
                   s_last_effective_night_mode != night_mode;
    s_last_effective_mode_known = true;
    s_last_effective_night_mode = night_mode;
    if (changed) {
        esp_err_t err = night_mode_save_config(&s_night_mode_config);
        if (err != ESP_OK) {
            ESP_LOGW(TAG, "Failed to persist last effective brightness mode: %s",
                     esp_err_to_name(err));
        }
    }
}

static esp_err_t night_mode_apply_target_locked(uint8_t manual_brightness)
{
    if (screen_is_locked()) {
        return ESP_OK;
    }

    bool time_valid = night_mode_is_time_valid();
    bool should_apply = time_valid
                            ? night_mode_should_apply()
                            : (s_night_mode_config.enable &&
                               s_last_effective_mode_known &&
                               s_last_effective_night_mode);
    uint8_t target_brightness = should_apply
                                    ? s_night_mode_config.brightness
                                    : manual_brightness;
    ESP_LOGI(TAG, "%s brightness=%d",
             should_apply ? "Night mode applied" : "Restoring manual",
             target_brightness);
    esp_err_t err = bsp_lcd_br_set(target_brightness);
    if (err != ESP_OK) {
        return err;
    }

    if (time_valid) {
        s_startup_assumed_night_brightness = false;
        night_mode_record_effective_mode_locked(should_apply);
    } else {
        s_startup_assumed_night_brightness = should_apply;
        night_mode_record_effective_mode_locked(should_apply);
    }
    return ESP_OK;
}

static bool night_mode_refresh_period_locked(void)
{
    if (!night_mode_is_time_valid()) {
        return false;
    }

    bool current_period = night_mode_is_in_time_range(
        s_night_mode_config.from, s_night_mode_config.to);

    if (!s_time_state_known) {
        bool assumed_night_brightness = s_startup_assumed_night_brightness;
        bool manually_suppressed = s_suppressed_while_time_unknown;

        s_time_state_known = true;
        s_in_night_period = current_period;
        s_startup_assumed_night_brightness = false;
        s_suppressed_while_time_unknown = false;

        if (current_period) {
            if (!manually_suppressed) {
                s_night_mode_config.suppressed_this_period = false;
            }
            /* Re-evaluate the saved startup mode against the synchronized time. */
            return !manually_suppressed;
        }

        if (manually_suppressed) {
            s_night_mode_config.suppressed_this_period = false;
        }
        return assumed_night_brightness;
    }

    if (current_period == s_in_night_period) {
        return false;
    }

    s_in_night_period = current_period;
    s_startup_assumed_night_brightness = false;
    if (current_period) {
        s_night_mode_config.suppressed_this_period = false;
    }
    return true;
}

static int32_t night_mode_seconds_until_next_boundary(void)
{
    int from_h, from_m, to_h, to_m;
    if (!night_mode_parse_time(s_night_mode_config.from, &from_h, &from_m) ||
        !night_mode_parse_time(s_night_mode_config.to, &to_h, &to_m) ||
        !night_mode_is_time_valid()) {
        return -1;
    }

    struct tm *current_tm_ptr = sys_time_get_local_time();
    if (!current_tm_ptr) {
        return -1;
    }
    struct tm current_tm = *current_tm_ptr;

    const int seconds_per_day = 24 * 60 * 60;
    int seconds_now = current_tm.tm_hour * 60 * 60 +
                      current_tm.tm_min * 60 + current_tm.tm_sec;
    int from_seconds = from_h * 60 * 60 + from_m * 60;
    /* The range check includes the complete `to` minute. */
    int to_exit_seconds = ((to_h * 60 + to_m + 1) % (24 * 60)) * 60;

    int32_t until_from = from_seconds - seconds_now;
    int32_t until_to = to_exit_seconds - seconds_now;
    if (until_from <= 0) {
        until_from += seconds_per_day;
    }
    if (until_to <= 0) {
        until_to += seconds_per_day;
    }

    int32_t seconds_until_transition = until_from < until_to ? until_from : until_to;
    timezone_info_t time_info = {0};
    time_t utc_now = 0;
    time(&utc_now);
    if (sys_time_get_time_info(&time_info) == 0 && time_info.has_dst &&
        time_info.next_dst > (uint64_t)utc_now) {
        uint64_t seconds_until_dst = time_info.next_dst - (uint64_t)utc_now;
        if (seconds_until_dst < (uint64_t)seconds_until_transition) {
            seconds_until_transition = (int32_t)seconds_until_dst;
        }
    }
    return seconds_until_transition;
}

static void night_mode_schedule_next_transition_locked(void)
{
    if (!s_night_mode_timer) {
        return;
    }

    int32_t seconds = night_mode_seconds_until_next_boundary();
    TickType_t delay_ticks = seconds < 0
                                ? pdMS_TO_TICKS(NIGHT_MODE_INVALID_TIME_RECHECK_MS)
                                : pdMS_TO_TICKS((uint32_t)seconds * 1000U);
    if (delay_ticks == 0) {
        delay_ticks = 1;
    }

    if (xTimerChangePeriod(s_night_mode_timer, delay_ticks, 0) != pdPASS) {
        ESP_LOGW(TAG, "Failed to schedule next night mode transition");
    }
}

static void night_mode_on_time_synced(void *argument,
                                      esp_event_base_t event_base,
                                      int32_t event_id,
                                      void *event_data)
{
    (void)argument;
    (void)event_base;
    (void)event_id;
    (void)event_data;

    night_mode_lock();
    if (night_mode_has_valid_epoch()) {
        s_time_synced_this_boot = true;
    }
    bool period_changed = night_mode_refresh_period_locked();
    if (period_changed) {
        if (s_display_ready && !screen_is_locked()) {
            esp_err_t err = night_mode_apply_target_locked(
                night_mode_get_manual_brightness());
            if (err != ESP_OK) {
                ESP_LOGW(TAG, "Failed to apply brightness after time sync: %s",
                         esp_err_to_name(err));
            }
        } else {
            night_mode_record_effective_mode_locked(night_mode_should_apply());
        }
    }
    night_mode_schedule_next_transition_locked();
    night_mode_unlock();
}

static void night_mode_timer_cb(TimerHandle_t xTimer)
{
    (void)xTimer;

    night_mode_lock();
    bool period_changed = night_mode_refresh_period_locked();
    if (period_changed) {
        if (s_display_ready && !screen_is_locked()) {
            esp_err_t err = night_mode_apply_target_locked(
                night_mode_get_manual_brightness());
            if (err != ESP_OK) {
                ESP_LOGW(TAG, "Failed to apply brightness at period boundary: %s",
                         esp_err_to_name(err));
            }
        } else if (night_mode_is_time_valid()) {
            night_mode_record_effective_mode_locked(night_mode_should_apply());
        }
    }
    night_mode_schedule_next_transition_locked();
    night_mode_unlock();
}

static esp_err_t night_mode_save_config(const night_mode_config_t *config)
{
    if (!config) {
        return ESP_FAIL;
    }

    cJSON *root = cJSON_CreateObject();
    if (!root) {
        return ESP_FAIL;
    }
    cJSON_AddBoolToObject(root, "enable", config->enable);
    cJSON_AddNumberToObject(root, "brightness", config->brightness);
    cJSON_AddStringToObject(root, "from", config->from);
    cJSON_AddStringToObject(root, "to", config->to);
    cJSON_AddBoolToObject(root, "suppressed_this_period",
                          config->suppressed_this_period);
    cJSON_AddBoolToObject(root, "last_effective_mode_known",
                          s_last_effective_mode_known);
    cJSON_AddBoolToObject(root, "last_effective_night_mode",
                          s_last_effective_night_mode);
    if (!little_file_system_write_json_to_file(root, NIGHT_MODE_CONFIG_FILE)) {
        return ESP_FAIL;
    }
    if (config != &s_night_mode_config) {
        memcpy(&s_night_mode_config, config, sizeof(night_mode_config_t));
    }
    return ESP_OK;
}

esp_err_t night_mode_load_config(night_mode_config_t *config)
{
    if (!config) {
        return ESP_FAIL;
    }

    cJSON *root = little_file_system_read_file_to_json(NIGHT_MODE_CONFIG_FILE);
    if (!root) {
        return ESP_FAIL;
    }
    cjson_parse_bool_field(root, "enable", &config->enable);
    cJSON *json_br = cJSON_GetObjectItem(root, "brightness");
    if (json_br && cJSON_IsNumber(json_br)) {
        int br = json_br->valueint;
        config->brightness = (br >= 1 && br <= 50) ? (uint8_t)br : 20;
    }
    char *str;
    if (cjson_parse_string_field(root, "from", &str)) {
        strlcpy(config->from, str, NIGHT_MODE_TIME_STR_LEN);
    }
    if (cjson_parse_string_field(root, "to", &str)) {
        strlcpy(config->to, str, NIGHT_MODE_TIME_STR_LEN);
    }
    cJSON *last_mode_known = cJSON_GetObjectItem(root,
                                                 "last_effective_mode_known");
    cJSON *last_night_mode = cJSON_GetObjectItem(root,
                                                 "last_effective_night_mode");
    if (cJSON_IsTrue(last_mode_known) && cJSON_IsBool(last_night_mode)) {
        s_last_effective_mode_known = true;
        s_last_effective_night_mode = cJSON_IsTrue(last_night_mode);
    } else {
        s_last_effective_mode_known = false;
        s_last_effective_night_mode = false;
    }
    cJSON_Delete(root);
    return ESP_OK;
}

bool night_mode_notify_manual_brightness(void)
{
    night_mode_lock();
    bool time_valid = night_mode_is_time_valid();
    bool in_or_unknown_period = s_in_night_period ||
                                !time_valid;
    bool suppressed = s_night_mode_config.enable && in_or_unknown_period;
    if (suppressed) {
        s_night_mode_config.suppressed_this_period = true;
    }
    if (!time_valid && suppressed) {
        s_suppressed_while_time_unknown = true;
        s_startup_assumed_night_brightness = false;
    }

    s_last_effective_mode_known = true;
    s_last_effective_night_mode = false;
    esp_err_t err = night_mode_save_config(&s_night_mode_config);
    if (err != ESP_OK) {
        ESP_LOGW(TAG, "Failed to persist manual brightness mode: %s",
                 esp_err_to_name(err));
    }
    if (suppressed) {
        ESP_LOGI(TAG, "Night mode suppressed for this period by manual brightness");
    }
    night_mode_unlock();
    return suppressed;
}

uint8_t night_mode_get_effective_brightness(uint8_t manual_brightness)
{
    night_mode_lock();
    bool time_valid = night_mode_is_time_valid();
    bool should_apply = time_valid
                            ? night_mode_should_apply()
                            : (s_night_mode_config.enable &&
                               s_last_effective_mode_known &&
                               s_last_effective_night_mode &&
                               !s_suppressed_while_time_unknown);
    uint8_t brightness = should_apply ? s_night_mode_config.brightness
                                      : manual_brightness;
    if (time_valid) {
        night_mode_record_effective_mode_locked(should_apply);
    }
    night_mode_unlock();
    return brightness;
}

esp_err_t night_mode_display_ready(uint8_t manual_brightness)
{
    night_mode_lock();
    night_mode_refresh_period_locked();
    s_display_ready = true;
    esp_err_t err = night_mode_apply_target_locked(manual_brightness);
    night_mode_schedule_next_transition_locked();
    night_mode_unlock();
    return err;
}

esp_err_t night_mode_api_set_config(bool enable, uint8_t brightness,
                                    const char *from, const char *to)
{
    int from_hour, from_minute, to_hour, to_minute;
    if (!from || !to || brightness == 0 || brightness > 50 ||
        !night_mode_parse_time(from, &from_hour, &from_minute) ||
        !night_mode_parse_time(to, &to_hour, &to_minute)) {
        return ESP_ERR_INVALID_ARG;
    }

    night_mode_lock();
    night_mode_config_t config = {0};
    memcpy(&config, &s_night_mode_config, sizeof(night_mode_config_t));
    config.enable = enable;
    config.brightness = brightness;
    strlcpy(config.from, from, NIGHT_MODE_TIME_STR_LEN);
    strlcpy(config.to, to, NIGHT_MODE_TIME_STR_LEN);
    esp_err_t ret = night_mode_save_config(&config);
    if (ret != ESP_OK) {
        ESP_LOGE(TAG, "Failed to save night mode config: %s", esp_err_to_name(ret));
        night_mode_unlock();
        return ret;
    }

    s_night_mode_config.suppressed_this_period = false;
    s_suppressed_while_time_unknown = false;
    s_startup_assumed_night_brightness = false;
    s_time_state_known = night_mode_is_time_valid();
    s_in_night_period = s_time_state_known &&
                        night_mode_is_in_time_range(config.from, config.to);

    if (s_display_ready && !screen_is_locked()) {
        ret = night_mode_apply_target_locked(night_mode_get_manual_brightness());
        if (ret != ESP_OK) {
            ESP_LOGW(TAG, "Failed to apply updated night mode brightness: %s",
                     esp_err_to_name(ret));
        }
    }
    night_mode_schedule_next_transition_locked();
    night_mode_unlock();
    return ESP_OK;
}

void night_mode_init(void)
{
    s_time_synced_this_boot = false;
    s_night_mode_mutex = xSemaphoreCreateMutex();
    if (!s_night_mode_mutex) {
        ESP_LOGE(TAG, "Failed to create night mode mutex");
    }

    if (night_mode_load_config(&s_night_mode_config) != ESP_OK) {
        s_night_mode_config.enable = false;
        s_night_mode_config.brightness = 20;
        s_night_mode_config.suppressed_this_period = false;
        strlcpy(s_night_mode_config.from, "20:00", NIGHT_MODE_TIME_STR_LEN);
        strlcpy(s_night_mode_config.to, "07:00", NIGHT_MODE_TIME_STR_LEN);
        night_mode_save_config(&s_night_mode_config);
        ESP_LOGI(TAG, "Night mode initialized with defaults");
    } else {
        ESP_LOGI(TAG, "Night mode config loaded: enable=%d, br=%d, %s-%s",
                 s_night_mode_config.enable, s_night_mode_config.brightness,
                 s_night_mode_config.from, s_night_mode_config.to);
    }

    s_time_state_known = night_mode_is_time_valid();
    s_in_night_period = s_time_state_known &&
                        night_mode_is_in_time_range(s_night_mode_config.from,
                                                    s_night_mode_config.to);

    s_night_mode_timer = xTimerCreate(
        "night_mode",
        pdMS_TO_TICKS(NIGHT_MODE_INVALID_TIME_RECHECK_MS),
        pdFALSE,
        (void *)0,
        night_mode_timer_cb);
    if (!s_night_mode_timer) {
        ESP_LOGE(TAG, "Failed to create night mode timer");
    }

    esp_err_t event_err = esp_event_handler_register(
        SYS_TIME_EVENT, SYS_TIME_EVENT_SYNCED, night_mode_on_time_synced, NULL);
    if (event_err != ESP_OK) {
        ESP_LOGW(TAG, "Failed to subscribe to system time sync events: %s",
                 esp_err_to_name(event_err));
    }

    if (s_night_mode_timer && xTimerStart(s_night_mode_timer, 0) != pdPASS) {
        ESP_LOGE(TAG, "Failed to start night mode timer");
    }

    night_mode_lock();
    bool period_changed = night_mode_refresh_period_locked();
    (void)period_changed;
    night_mode_schedule_next_transition_locked();
    night_mode_unlock();
    ESP_LOGI(TAG, "Night mode transition timer initialized");
}
