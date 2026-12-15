#include "screen_validate.h"

#include <string.h>
#include <math.h>

#include "esp_log.h"
#include "screen_schema.h"

static const char *TAG = "screen_validate";

static bool is_optional_null(const cJSON *item)
{
    return !item || cJSON_IsNull(item);
}

static bool is_string_value(const cJSON *item)
{
    return cJSON_IsString(item) && item->valuestring;
}

static bool string_in_list(const char *value, const char *const *allowed, size_t allowed_len)
{
    for (size_t i = 0; i < allowed_len; i++) {
        if (strcmp(value, allowed[i]) == 0) {
            return true;
        }
    }
    return false;
}

static esp_err_t validate_optional_string(const cJSON *root, const char *key)
{
    const cJSON *item = cJSON_GetObjectItemCaseSensitive(root, key);
    if (is_optional_null(item) || is_string_value(item)) {
        return ESP_OK;
    }

    ESP_LOGE(TAG, "Invalid optional string: %s", key);
    return ESP_FAIL;
}

static esp_err_t validate_optional_bool(const cJSON *root, const char *key)
{
    const cJSON *item = cJSON_GetObjectItemCaseSensitive(root, key);
    if (is_optional_null(item) || cJSON_IsBool(item)) {
        return ESP_OK;
    }

    ESP_LOGE(TAG, "Invalid optional bool: %s", key);
    return ESP_FAIL;
}

static esp_err_t validate_action_item(const cJSON *root, const char *key)
{
    const char *allowed[] = {"toggle", "more-info", "nothing"};
    const cJSON *item = cJSON_GetObjectItemCaseSensitive(root, key);
    if (is_optional_null(item)) {
        return ESP_OK;
    }
    if (!cJSON_IsObject(item)) {
        ESP_LOGE(TAG, "Invalid action object: %s", key);
        return ESP_FAIL;
    }

    const cJSON *action = cJSON_GetObjectItemCaseSensitive(item, "action");
    if (is_optional_null(action)) {
        return ESP_OK;
    }
    if (!is_string_value(action) || !string_in_list(action->valuestring, allowed, sizeof(allowed) / sizeof(allowed[0]))) {
        ESP_LOGE(TAG, "Invalid action value: %s", key);
        return ESP_FAIL;
    }

    return ESP_OK;
}

static esp_err_t validate_action_config(const cJSON *root)
{
    const cJSON *action_config = cJSON_GetObjectItemCaseSensitive(root, "actionConfig");
    if (is_optional_null(action_config)) {
        return ESP_OK;
    }
    if (!cJSON_IsObject(action_config)) {
        ESP_LOGE(TAG, "Invalid actionConfig");
        return ESP_FAIL;
    }

    if (validate_action_item(action_config, "tap_action") != ESP_OK ||
        validate_action_item(action_config, "hold_action") != ESP_OK ||
        validate_action_item(action_config, "icon_tap_action") != ESP_OK) {
        return ESP_FAIL;
    }

    return ESP_OK;
}

static esp_err_t validate_badge_data(const cJSON *data)
{
    if (is_optional_null(data)) {
        return ESP_OK;
    }
    if (!cJSON_IsObject(data)) {
        ESP_LOGE(TAG, "Invalid badge data");
        return ESP_FAIL;
    }

    const cJSON *entity = cJSON_GetObjectItemCaseSensitive(data, "entity");
    if (!is_string_value(entity)) {
        ESP_LOGE(TAG, "Missing or invalid badge entity");
        return ESP_FAIL;
    }

    if (validate_optional_string(data, "name") != ESP_OK || validate_action_config(data) != ESP_OK) {
        return ESP_FAIL;
    }

    return ESP_OK;
}

static esp_err_t validate_badge(const cJSON *badge)
{
    if (!cJSON_IsObject(badge)) {
        ESP_LOGE(TAG, "Invalid badge");
        return ESP_FAIL;
    }

    const cJSON *type = cJSON_GetObjectItemCaseSensitive(badge, "type");
    if (!is_string_value(type) || strcmp(type->valuestring, "entity") != 0) {
        ESP_LOGE(TAG, "Missing or invalid badge type");
        return ESP_FAIL;
    }

    return validate_badge_data(cJSON_GetObjectItemCaseSensitive(badge, "data"));
}

static esp_err_t validate_badges(const cJSON *screen)
{
    const cJSON *badges = cJSON_GetObjectItemCaseSensitive(screen, "badges");
    if (!cJSON_IsArray(badges)) {
        ESP_LOGE(TAG, "Missing or invalid badges");
        return ESP_FAIL;
    }

    const cJSON *badge = NULL;
    cJSON_ArrayForEach(badge, badges)
    {
        if (validate_badge(badge) != ESP_OK) {
            return ESP_FAIL;
        }
    }

    return ESP_OK;
}

static esp_err_t validate_feature(const cJSON *feature)
{
    const char *allowed[] = {"light-brightness", "light-color-temp", "light-effect", "light-color-favorites", "cover-open-close", "cover-position", "cover-position-favorite", "toggle", "button", "trend-graph", "climate-hvac-modes", "climate-fan-modes", "climate-preset-modes", "climate-swing-modes", "climate-swing-horizontal-modes", "target-temperature", "target-humidity", "fan-speed", "fan-preset-modes", "fan-direction", "fan-oscillate"};
    if (!cJSON_IsObject(feature)) {
        ESP_LOGE(TAG, "Invalid feature");
        return ESP_FAIL;
    }

    const cJSON *type = cJSON_GetObjectItemCaseSensitive(feature, "type");
    if (!is_string_value(type) || !string_in_list(type->valuestring, allowed, sizeof(allowed) / sizeof(allowed[0]))) {
        ESP_LOGE(TAG, "Missing or invalid feature type");
        return ESP_FAIL;
    }

    const cJSON *data = cJSON_GetObjectItemCaseSensitive(feature, "data");
    if (!is_optional_null(data) && !cJSON_IsObject(data)) {
        ESP_LOGE(TAG, "Invalid feature data");
        return ESP_FAIL;
    }

    if (strncmp(type->valuestring, "climate-", 8) == 0 && cJSON_IsObject(data)) {
        const cJSON *style = cJSON_GetObjectItemCaseSensitive(data, "style");
        if (!is_optional_null(style) &&
            (!is_string_value(style) ||
             (strcmp(style->valuestring, "icons") != 0 &&
              strcmp(style->valuestring, "dropdown") != 0))) {
            ESP_LOGE(TAG, "Invalid climate feature style");
            return ESP_FAIL;
        }
    }

    if (strcmp(type->valuestring, "trend-graph") == 0 && cJSON_IsObject(data)) {
        const cJSON *hours = cJSON_GetObjectItemCaseSensitive(data, "hours");
        if (hours && !cJSON_IsNull(hours) &&
            (!cJSON_IsNumber(hours) || hours->valuedouble != (double)hours->valueint ||
             hours->valueint < 1 || hours->valueint > 168)) {
            ESP_LOGE(TAG, "Invalid trend-graph hours");
            return ESP_FAIL;
        }
    }

    if (strcmp(type->valuestring, "fan-preset-modes") == 0 && cJSON_IsObject(data)) {
        const cJSON *style = cJSON_GetObjectItemCaseSensitive(data, "style");
        if (!is_optional_null(style) &&
            (!is_string_value(style) ||
             (strcmp(style->valuestring, "icons") != 0 &&
              strcmp(style->valuestring, "dropdown") != 0))) {
            ESP_LOGE(TAG, "Invalid fan-preset-modes style");
            return ESP_FAIL;
        }
    }

    return ESP_OK;
}

static esp_err_t validate_features(const cJSON *data)
{
    const cJSON *features = cJSON_GetObjectItemCaseSensitive(data, "features");
    if (is_optional_null(features)) {
        return ESP_OK;
    }
    if (!cJSON_IsArray(features)) {
        ESP_LOGE(TAG, "Invalid features");
        return ESP_FAIL;
    }

    const cJSON *feature = NULL;
    cJSON_ArrayForEach(feature, features)
    {
        if (validate_feature(feature) != ESP_OK) {
            return ESP_FAIL;
        }
    }

    return ESP_OK;
}

static esp_err_t validate_heading_card_data(const cJSON *data)
{
    const cJSON *heading = cJSON_GetObjectItemCaseSensitive(data, "heading");
    if (!is_string_value(heading)) {
        ESP_LOGE(TAG, "Missing or invalid heading");
        return ESP_FAIL;
    }

    return ESP_OK;
}

static esp_err_t validate_tile_card_data(const cJSON *data)
{
    const cJSON *entity = cJSON_GetObjectItemCaseSensitive(data, "entity");
    if (!is_string_value(entity)) {
        ESP_LOGE(TAG, "Missing or invalid tile entity");
        return ESP_FAIL;
    }

    const cJSON *position = cJSON_GetObjectItemCaseSensitive(data, "features_position");
    if (!is_optional_null(position) &&
        (!is_string_value(position) ||
         (strcmp(position->valuestring, "bottom") != 0 &&
          strcmp(position->valuestring, "inline") != 0))) {
        ESP_LOGE(TAG, "Invalid features_position");
        return ESP_FAIL;
    }

    if (validate_optional_string(data, "name") != ESP_OK || validate_optional_bool(data, "full_width") != ESP_OK ||
        validate_action_config(data) != ESP_OK || validate_features(data) != ESP_OK) {
        return ESP_FAIL;
    }

    return ESP_OK;
}

static esp_err_t validate_statistics_graph_card_data(const cJSON *data)
{
    const char *periods[] = {"5minute", "hour", "day", "week", "month", "year", "auto"};
    const char *charts[] = {"line", "line-stack", "bar", "bar-stack"};
    const char *types[] = {"change", "state", "sum", "min", "max", "mean"};
    const cJSON *entities = cJSON_GetObjectItemCaseSensitive(data, "entities");
    const cJSON *period = cJSON_GetObjectItemCaseSensitive(data, "period");
    const cJSON *chart = cJSON_GetObjectItemCaseSensitive(data, "chart_type");
    const cJSON *stat_types = cJSON_GetObjectItemCaseSensitive(data, "stat_types");
    if (!cJSON_IsArray(entities) || cJSON_GetArraySize(entities) < 1 ||
        cJSON_GetArraySize(entities) > 12) return ESP_FAIL;
    const cJSON *item = NULL;
    cJSON_ArrayForEach(item, entities) {
        if (!is_string_value(item) || strncmp(item->valuestring, "sensor.", 7) != 0 ||
            !item->valuestring[7]) return ESP_FAIL;
    }
    if (!is_optional_null(period) &&
        (!is_string_value(period) || !string_in_list(period->valuestring,
            periods, sizeof(periods) / sizeof(periods[0])))) return ESP_FAIL;
    if (!is_optional_null(chart) &&
        (!is_string_value(chart) || !string_in_list(chart->valuestring,
            charts, sizeof(charts) / sizeof(charts[0])))) return ESP_FAIL;
    if (!is_optional_null(stat_types)) {
        if (is_string_value(stat_types)) {
            if (!string_in_list(stat_types->valuestring, types,
                sizeof(types) / sizeof(types[0]))) return ESP_FAIL;
        } else {
            if (!cJSON_IsArray(stat_types) || cJSON_GetArraySize(stat_types) < 1 ||
                cJSON_GetArraySize(stat_types) > 6) return ESP_FAIL;
            cJSON_ArrayForEach(item, stat_types) {
                if (!is_string_value(item) || !string_in_list(item->valuestring,
                    types, sizeof(types) / sizeof(types[0]))) return ESP_FAIL;
            }
        }
    }
    if (validate_optional_string(data, "title") != ESP_OK ||
        validate_optional_string(data, "unit") != ESP_OK ||
        validate_optional_bool(data, "fit_y_data") != ESP_OK ||
        validate_optional_bool(data, "logarithmic_scale") != ESP_OK ||
        validate_optional_bool(data, "hide_legend") != ESP_OK) return ESP_FAIL;
    const cJSON *days = cJSON_GetObjectItemCaseSensitive(data, "days_to_show");
    if (!is_optional_null(days) && (!cJSON_IsNumber(days) ||
        !isfinite(days->valuedouble))) {
        ESP_LOGE(TAG, "Invalid statistics-graph days_to_show");
        return ESP_FAIL;
    }
    const char *bounds[] = {"min_y_axis", "max_y_axis"};
    for (size_t i = 0; i < 2; i++) {
        item = cJSON_GetObjectItemCaseSensitive(data, bounds[i]);
        if (!is_optional_null(item) && !cJSON_IsNumber(item)) return ESP_FAIL;
    }
    return ESP_OK;
}

static bool energy_collection_key_is_valid(const char *key)
{
    if (!key) {
        return false;
    }

    const size_t length = strlen(key);
    const size_t prefix_length = strlen(SCREEN_ENERGY_COLLECTION_KEY_PREFIX);
    if (length < prefix_length || length > SCREEN_ENERGY_COLLECTION_KEY_MAX_LEN ||
        strncmp(key, SCREEN_ENERGY_COLLECTION_KEY_PREFIX, prefix_length) != 0) {
        return false;
    }

    for (size_t i = 0; i < length; i++) {
        const char c = key[i];
        if (!((c >= 'a' && c <= 'z') ||
              (c >= 'A' && c <= 'Z') ||
              (c >= '0' && c <= '9') || c == '_' || c == '-')) {
            return false;
        }
    }
    return true;
}

static esp_err_t validate_energy_sources_table_card_data(const cJSON *data)
{
    const cJSON *title = cJSON_GetObjectItemCaseSensitive(data, "title");
    if (!is_optional_null(title) &&
        (!is_string_value(title) || strlen(title->valuestring) > SCREEN_ENERGY_TITLE_MAX_LEN)) {
        ESP_LOGE(TAG, "Invalid energy sources table title");
        return ESP_FAIL;
    }

    const cJSON *types = cJSON_GetObjectItemCaseSensitive(data, "types");
    if (!is_optional_null(types)) {
        if (!cJSON_IsArray(types)) {
            ESP_LOGE(TAG, "Invalid energy sources table types");
            return ESP_FAIL;
        }

        const char *allowed[] = {
            SCREEN_ENERGY_TYPE_NAME_GRID,
            SCREEN_ENERGY_TYPE_NAME_SOLAR,
            SCREEN_ENERGY_TYPE_NAME_BATTERY,
            SCREEN_ENERGY_TYPE_NAME_HOME,
            SCREEN_ENERGY_TYPE_NAME_GAS,
            SCREEN_ENERGY_TYPE_NAME_WATER,
        };
        const cJSON *type = NULL;
        cJSON_ArrayForEach(type, types)
        {
            if (!is_string_value(type) ||
                !string_in_list(type->valuestring, allowed, sizeof(allowed) / sizeof(allowed[0]))) {
                ESP_LOGE(TAG, "Invalid energy sources table source type");
                return ESP_FAIL;
            }
        }
    }

    if (validate_optional_bool(data, "show_only_totals") != ESP_OK) {
        return ESP_FAIL;
    }

    const cJSON *collection_key = cJSON_GetObjectItemCaseSensitive(data, "collection_key");
    if (!is_optional_null(collection_key) &&
        (!is_string_value(collection_key) ||
         (collection_key->valuestring[0] != '\0' &&
          !energy_collection_key_is_valid(collection_key->valuestring)))) {
        if (is_string_value(collection_key)) {
            ESP_LOGE(TAG, "Invalid energy card collection key: '%.*s'",
                     SCREEN_ENERGY_COLLECTION_KEY_MAX_LEN,
                     collection_key->valuestring);
        } else {
            ESP_LOGE(TAG, "Invalid energy card collection key type");
        }
        return ESP_FAIL;
    }

    return ESP_OK;
}

static esp_err_t validate_energy_distribution_card_data(const cJSON *data)
{
    const cJSON *title = cJSON_GetObjectItemCaseSensitive(data, "title");
    if (!is_optional_null(title) &&
        (!is_string_value(title) ||
         strlen(title->valuestring) > SCREEN_ENERGY_TITLE_MAX_LEN)) {
        ESP_LOGE(TAG, "Invalid energy distribution title");
        return ESP_FAIL;
    }

    const cJSON *collection_key =
        cJSON_GetObjectItemCaseSensitive(data, "collection_key");
    if (!is_optional_null(collection_key)) {
        if (!is_string_value(collection_key) ||
            (collection_key->valuestring[0] != '\0' &&
             !energy_collection_key_is_valid(collection_key->valuestring))) {
            ESP_LOGE(TAG, "Invalid energy distribution collection key");
            return ESP_FAIL;
        }
    }

    return ESP_OK;
}

static esp_err_t validate_energy_usage_graph_card_data(const cJSON *data)
{
    const cJSON *title = cJSON_GetObjectItemCaseSensitive(data, "title");
    const cJSON *key = cJSON_GetObjectItemCaseSensitive(data, "collection_key");
    if (!is_optional_null(title) &&
        (!is_string_value(title) || strlen(title->valuestring) > SCREEN_ENERGY_TITLE_MAX_LEN))
        return ESP_FAIL;
    if (!is_optional_null(key) &&
        (!is_string_value(key) ||
         (key->valuestring[0] != '\0' &&
          !energy_collection_key_is_valid(key->valuestring))))
        return ESP_FAIL;
    if (validate_optional_bool(data, "combine_sources") != ESP_OK ||
        validate_optional_bool(data, "show_legend") != ESP_OK ||
        validate_optional_bool(data, "expand_legend") != ESP_OK)
        return ESP_FAIL;
    return ESP_OK;
}

static esp_err_t validate_energy_date_selection_card_data(const cJSON *data)
{
    if (validate_optional_string(data, "collection_key") != ESP_OK ||
        validate_optional_string(data, "vertical_opening_direction") != ESP_OK ||
        validate_optional_string(data, "opening_direction") != ESP_OK) {
        return ESP_FAIL;
    }

    return ESP_OK;
}

static esp_err_t validate_card(const cJSON *card)
{
    if (!cJSON_IsObject(card)) {
        ESP_LOGE(TAG, "Invalid card");
        return ESP_FAIL;
    }

    const cJSON *type = cJSON_GetObjectItemCaseSensitive(card, "type");
    const cJSON *data = cJSON_GetObjectItemCaseSensitive(card, "data");
    if (!is_string_value(type) || !cJSON_IsObject(data)) {
        ESP_LOGE(TAG, "Missing or invalid card type/data");
        return ESP_FAIL;
    }

    if (strcmp(type->valuestring, SCREEN_CARD_TYPE_NAME_HEADING) == 0) {
        return validate_heading_card_data(data);
    }
    if (strcmp(type->valuestring, SCREEN_CARD_TYPE_NAME_TILE) == 0) {
        return validate_tile_card_data(data);
    }
    if (strcmp(type->valuestring, SCREEN_CARD_TYPE_NAME_STATISTICS_GRAPH) == 0) {
        return validate_statistics_graph_card_data(data);
    }
    if (strcmp(type->valuestring, SCREEN_CARD_TYPE_NAME_ENERGY_SOURCES_TABLE) == 0) {
        return validate_energy_sources_table_card_data(data);
    }
    if (strcmp(type->valuestring, SCREEN_CARD_TYPE_NAME_ENERGY_DISTRIBUTION) == 0) {
        return validate_energy_distribution_card_data(data);
    }
    if (strcmp(type->valuestring, SCREEN_CARD_TYPE_NAME_ENERGY_USAGE_GRAPH) == 0) {
        return validate_energy_usage_graph_card_data(data);
    }
    if (strcmp(type->valuestring, SCREEN_CARD_TYPE_NAME_ENERGY_DATE_SELECTION) == 0) {
        return validate_energy_date_selection_card_data(data);
    }

    ESP_LOGE(TAG, "Unsupported card type: %s", type->valuestring);
    return ESP_FAIL;
}

static esp_err_t validate_cards(const cJSON *screen)
{
    const cJSON *cards = cJSON_GetObjectItemCaseSensitive(screen, "cards");
    if (!cJSON_IsArray(cards)) {
        ESP_LOGE(TAG, "Missing or invalid cards");
        return ESP_FAIL;
    }

    const cJSON *card = NULL;
    cJSON_ArrayForEach(card, cards)
    {
        if (validate_card(card) != ESP_OK) {
            return ESP_FAIL;
        }
    }

    return ESP_OK;
}

static esp_err_t validate_screen(const cJSON *screen)
{
    if (!cJSON_IsObject(screen)) {
        ESP_LOGE(TAG, "Invalid screen");
        return ESP_FAIL;
    }

    const cJSON *index = cJSON_GetObjectItemCaseSensitive(screen, "index");
    const cJSON *title = cJSON_GetObjectItemCaseSensitive(screen, "title");
    if (!cJSON_IsNumber(index) || index->valuedouble != (double)index->valueint || !is_string_value(title)) {
        ESP_LOGE(TAG, "Missing or invalid screen index/title");
        return ESP_FAIL;
    }

    const cJSON *type = cJSON_GetObjectItemCaseSensitive(screen, "type");
    if (!is_optional_null(type) && (!is_string_value(type) || strcmp(type->valuestring, "sections") != 0)) {
        ESP_LOGE(TAG, "Invalid screen type");
        return ESP_FAIL;
    }

    const cJSON *columns = cJSON_GetObjectItemCaseSensitive(screen, "columns");
    if (columns && (!cJSON_IsNumber(columns) ||
                    columns->valuedouble != (double)columns->valueint ||
                    columns->valueint < 1)) {
        ESP_LOGE(TAG, "Invalid screen columns");
        return ESP_FAIL;
    }

    if (validate_optional_string(screen, "icon") != ESP_OK || validate_badges(screen) != ESP_OK ||
        validate_cards(screen) != ESP_OK) {
        return ESP_FAIL;
    }

    return ESP_OK;
}

esp_err_t screen_validate_config(const cJSON *config)
{
    if (!cJSON_IsObject(config)) {
        ESP_LOGE(TAG, "Invalid screen config root");
        return ESP_FAIL;
    }

    const cJSON *screens = cJSON_GetObjectItemCaseSensitive(config, "screens");
    if (!cJSON_IsArray(screens)) {
        ESP_LOGE(TAG, "Missing or invalid screens");
        return ESP_FAIL;
    }

    const cJSON *screen = NULL;
    cJSON_ArrayForEach(screen, screens)
    {
        if (validate_screen(screen) != ESP_OK) {
            return ESP_FAIL;
        }
    }

    return ESP_OK;
}
