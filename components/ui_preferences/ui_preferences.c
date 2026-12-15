#include "ui_preferences.h"

#include <errno.h>
#include <stdio.h>
#include <stdlib.h>
#include <stdint.h>
#include <string.h>

#include "nvs_storage.h"

#define UI_PREFERENCES_NVS_NAMESPACE        "ui_prefs"
#define UI_PREFERENCES_HA_SWIPE_HINT_KEY    "ha_swipe_seen"
#define UI_PREFERENCES_SCREEN_ROTATION_KEY   "screen_rot"
#define UI_PREFERENCES_SCREEN_THEME_KEY      "screen_theme"
#define UI_PREFERENCES_ENERGY_KEY_MAX_LEN    64
#define UI_PREFERENCES_ENERGY_RECORD_SIZE    128

static bool energy_collection_key_valid(const char *collection_key)
{
    return collection_key &&
           strlen(collection_key) <= UI_PREFERENCES_ENERGY_KEY_MAX_LEN;
}

/* NVS names are short, so use a stable 64-bit hash to make a per-collection
 * item key. The record also stores the original collection key to detect the
 * extremely unlikely event of a hash collision. */
static void energy_period_storage_key(const char *collection_key,
                                      char output[16])
{
    static const char alphabet[] = "abcdefghijklmnopqrstuvwxyz234567";
    uint64_t hash = UINT64_C(14695981039346656037);
    for (const unsigned char *cursor =
             (const unsigned char *)collection_key;
         *cursor; cursor++) {
        hash ^= *cursor;
        hash *= UINT64_C(1099511628211);
    }

    output[0] = 'p';
    for (size_t index = 14; index > 1; index--) {
        output[index - 1] = alphabet[hash & 0x1fU];
        hash >>= 5;
    }
    output[14] = '\0';
}

static bool energy_period_record_matches_collection(
    char *record, const char *collection_key)
{
    char *separator = strchr(record, '|');
    if (!separator) return false;
    *separator = '\0';
    return strcmp(record, collection_key) == 0;
}

esp_err_t ui_preferences_get_energy_period(const char *collection_key,
                                           time_t *start, time_t *end,
                                           bool *found)
{
    if (!energy_collection_key_valid(collection_key) || !start || !end ||
        !found) {
        return ESP_ERR_INVALID_ARG;
    }
    *found = false;

    char storage_key[16];
    char record[UI_PREFERENCES_ENERGY_RECORD_SIZE] = {0};
    energy_period_storage_key(collection_key, storage_key);
    esp_err_t err = nvs_storage_get_string(UI_PREFERENCES_NVS_NAMESPACE,
                                           storage_key, record,
                                           sizeof(record));
    if (err == ESP_ERR_NVS_NOT_FOUND) return ESP_OK;
    if (err != ESP_OK) return err;

    char collection_record[UI_PREFERENCES_ENERGY_RECORD_SIZE];
    strlcpy(collection_record, record, sizeof(collection_record));
    if (!energy_period_record_matches_collection(collection_record,
                                                 collection_key)) {
        return ESP_ERR_INVALID_STATE;
    }
    char *first_separator = strchr(record, '|');
    char *second_separator = first_separator
        ? strchr(first_separator + 1, '|') : NULL;
    if (!first_separator || !second_separator) {
        return ESP_ERR_INVALID_STATE;
    }

    errno = 0;
    char *parse_end = NULL;
    long long start_value = strtoll(first_separator + 1, &parse_end, 10);
    if (errno == ERANGE || parse_end == first_separator + 1 ||
        parse_end != second_separator) {
        return ESP_ERR_INVALID_STATE;
    }
    errno = 0;
    long long end_value = strtoll(second_separator + 1, &parse_end, 10);
    if (errno == ERANGE || parse_end == second_separator + 1 ||
        *parse_end != '\0' || start_value < 0 || end_value < start_value) {
        return ESP_ERR_INVALID_STATE;
    }

    time_t restored_start = (time_t)start_value;
    time_t restored_end = (time_t)end_value;
    if ((long long)restored_start != start_value ||
        (long long)restored_end != end_value) {
        return ESP_ERR_INVALID_STATE;
    }
    *start = restored_start;
    *end = restored_end;
    *found = true;
    return ESP_OK;
}

esp_err_t ui_preferences_set_energy_period(const char *collection_key,
                                           time_t start, time_t end)
{
    if (!energy_collection_key_valid(collection_key) || start < 0 ||
        end < start) {
        return ESP_ERR_INVALID_ARG;
    }

    char storage_key[16];
    char record[UI_PREFERENCES_ENERGY_RECORD_SIZE];
    energy_period_storage_key(collection_key, storage_key);

    /* Refuse to replace another collection's range if its hash ever collides. */
    char existing[UI_PREFERENCES_ENERGY_RECORD_SIZE] = {0};
    esp_err_t err = nvs_storage_get_string(UI_PREFERENCES_NVS_NAMESPACE,
                                           storage_key, existing,
                                           sizeof(existing));
    if (err == ESP_OK &&
        !energy_period_record_matches_collection(existing, collection_key)) {
        return ESP_ERR_INVALID_STATE;
    }
    if (err != ESP_OK && err != ESP_ERR_NVS_NOT_FOUND) return err;

    int written = snprintf(record, sizeof(record), "%s|%lld|%lld",
                           collection_key, (long long)start,
                           (long long)end);
    if (written < 0 || (size_t)written >= sizeof(record)) {
        return ESP_ERR_INVALID_SIZE;
    }
    return nvs_storage_set_string(UI_PREFERENCES_NVS_NAMESPACE,
                                  storage_key, record);
}

esp_err_t ui_preferences_get_ha_swipe_hint_seen(bool *seen)
{
    if (!seen) {
        return ESP_ERR_INVALID_ARG;
    }

    uint8_t value = 0;
    esp_err_t err = nvs_storage_get_u8(UI_PREFERENCES_NVS_NAMESPACE,
                                       UI_PREFERENCES_HA_SWIPE_HINT_KEY,
                                       &value);
    if (err == ESP_ERR_NVS_NOT_FOUND) {
        *seen = false;
        return ESP_OK;
    }
    if (err != ESP_OK) {
        return err;
    }

    *seen = value != 0;
    return ESP_OK;
}

esp_err_t ui_preferences_set_ha_swipe_hint_seen(void)
{
    return nvs_storage_set_u8(UI_PREFERENCES_NVS_NAMESPACE,
                              UI_PREFERENCES_HA_SWIPE_HINT_KEY,
                              1);
}

esp_err_t ui_preferences_get_screen_rotation(uint8_t *quarter_turns)
{
    if (!quarter_turns) {
        return ESP_ERR_INVALID_ARG;
    }

    return nvs_storage_get_u8(UI_PREFERENCES_NVS_NAMESPACE,
                              UI_PREFERENCES_SCREEN_ROTATION_KEY,
                              quarter_turns);
}

esp_err_t ui_preferences_set_screen_rotation(uint8_t quarter_turns)
{
    return nvs_storage_set_u8(UI_PREFERENCES_NVS_NAMESPACE,
                              UI_PREFERENCES_SCREEN_ROTATION_KEY,
                              quarter_turns);
}

esp_err_t ui_preferences_get_screen_theme(uint8_t *theme)
{
    if (!theme) {
        return ESP_ERR_INVALID_ARG;
    }

    return nvs_storage_get_u8(UI_PREFERENCES_NVS_NAMESPACE,
                              UI_PREFERENCES_SCREEN_THEME_KEY,
                              theme);
}

esp_err_t ui_preferences_set_screen_theme(uint8_t theme)
{
    return nvs_storage_set_u8(UI_PREFERENCES_NVS_NAMESPACE,
                              UI_PREFERENCES_SCREEN_THEME_KEY,
                              theme);
}

esp_err_t ui_preferences_prepare_factory_reset(void)
{
    esp_err_t err = nvs_storage_erase_namespace(UI_PREFERENCES_NVS_NAMESPACE);
    return err == ESP_ERR_NVS_NOT_FOUND ? ESP_OK : err;
}
