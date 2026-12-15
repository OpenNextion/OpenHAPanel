#include "screen_config.h"

#include <stdlib.h>
#include <string.h>

#include "screen_validate.h"

static char *screen_strdup(const char *value)
{
    if (!value) {
        return NULL;
    }
    size_t len = strlen(value) + 1;
    char *copy = malloc(len);
    if (copy) {
        memcpy(copy, value, len);
    }
    return copy;
}

void screen_statistics_graph_data_free(screen_statistics_graph_card_data_t *data)
{
    if (!data) return;
    if (data->entities) {
        for (size_t i = 0; i < data->entity_count; i++) free(data->entities[i]);
    }
    if (data->stat_types) {
        for (size_t i = 0; i < data->stat_type_count; i++) free(data->stat_types[i]);
    }
    free(data->entities);
    free(data->stat_types);
    free(data->title);
    free(data->unit);
    free(data->period);
    free(data->chart_type);
    free(data->extra_json);
    memset(data, 0, sizeof(*data));
}

esp_err_t screen_statistics_graph_data_clone(
    screen_statistics_graph_card_data_t *dest,
    const screen_statistics_graph_card_data_t *source)
{
    if (!dest || !source || dest == source) return ESP_ERR_INVALID_ARG;
    memset(dest, 0, sizeof(*dest));
    *dest = *source;
    dest->entities = NULL;
    dest->stat_types = NULL;
    dest->title = screen_strdup(source->title);
    dest->unit = screen_strdup(source->unit);
    dest->period = screen_strdup(source->period);
    dest->chart_type = screen_strdup(source->chart_type);
    dest->extra_json = screen_strdup(source->extra_json);
    if ((source->title && !dest->title) || (source->unit && !dest->unit) ||
        (source->period && !dest->period) ||
        (source->chart_type && !dest->chart_type) ||
        (source->extra_json && !dest->extra_json)) goto no_mem;
    if (source->entity_count) {
        dest->entities = calloc(source->entity_count, sizeof(char *));
        if (!dest->entities) goto no_mem;
        for (size_t i = 0; i < source->entity_count; i++) {
            dest->entities[i] = screen_strdup(source->entities[i]);
            if (!dest->entities[i]) goto no_mem;
        }
    }
    if (source->stat_type_count) {
        dest->stat_types = calloc(source->stat_type_count, sizeof(char *));
        if (!dest->stat_types) goto no_mem;
        for (size_t i = 0; i < source->stat_type_count; i++) {
            dest->stat_types[i] = screen_strdup(source->stat_types[i]);
            if (!dest->stat_types[i]) goto no_mem;
        }
    }
    return ESP_OK;
no_mem:
    screen_statistics_graph_data_free(dest);
    return ESP_ERR_NO_MEM;
}

static const char *action_type_to_string(screen_action_type_t action)
{
    switch (action) {
    case SCREEN_ACTION_TOGGLE:
        return "toggle";
    case SCREEN_ACTION_MORE_INFO:
        return "more-info";
    case SCREEN_ACTION_NOTHING:
    default:
        return "nothing";
    }
}

static const char *feature_type_to_string(screen_feature_type_t type)
{
    switch (type) {
    case SCREEN_FEATURE_LIGHT_COLOR_TEMP:
        return "light-color-temp";
    case SCREEN_FEATURE_LIGHT_EFFECT:
        return "light-effect";
    case SCREEN_FEATURE_LIGHT_COLOR_FAVORITES:
        return "light-color-favorites";
    case SCREEN_FEATURE_COVER_OPEN_CLOSE:
        return "cover-open-close";
    case SCREEN_FEATURE_COVER_POSITION:
        return "cover-position";
    case SCREEN_FEATURE_COVER_FAVORITE_POSITIONS:
        return "cover-position-favorite";
    case SCREEN_FEATURE_TOGGLE:
        return "toggle";
    case SCREEN_FEATURE_BUTTON:
        return "button";
    case SCREEN_FEATURE_TREND_GRAPH:
        return "trend-graph";
    case SCREEN_FEATURE_CLIMATE_HVAC_MODES:
        return "climate-hvac-modes";
    case SCREEN_FEATURE_CLIMATE_FAN_MODES:
        return "climate-fan-modes";
    case SCREEN_FEATURE_CLIMATE_PRESET_MODES:
        return "climate-preset-modes";
    case SCREEN_FEATURE_CLIMATE_SWING_MODES:
        return "climate-swing-modes";
    case SCREEN_FEATURE_CLIMATE_SWING_HORIZONTAL_MODES:
        return "climate-swing-horizontal-modes";
    case SCREEN_FEATURE_CLIMATE_TARGET_TEMPERATURE:
        return "target-temperature";
    case SCREEN_FEATURE_CLIMATE_TARGET_HUMIDITY:
        return "target-humidity";
    case SCREEN_FEATURE_FAN_SPEED:
        return "fan-speed";
    case SCREEN_FEATURE_FAN_PRESET_MODES:
        return "fan-preset-modes";
    case SCREEN_FEATURE_FAN_DIRECTION:
        return "fan-direction";
    case SCREEN_FEATURE_FAN_OSCILLATION:
        return "fan-oscillate";
    case SCREEN_FEATURE_LIGHT_BRIGHTNESS:
    default:
        return "light-brightness";
}
}

static screen_action_type_t parse_action_type(const char *action)
{
    if (strcmp(action, "toggle") == 0) {
        return SCREEN_ACTION_TOGGLE;
    }
    if (strcmp(action, "more-info") == 0) {
        return SCREEN_ACTION_MORE_INFO;
    }
    return SCREEN_ACTION_NOTHING;
}

static screen_feature_type_t parse_feature_type(const char *type)
{
    if (strcmp(type, "light-brightness") == 0) {
        return SCREEN_FEATURE_LIGHT_BRIGHTNESS;
    }
    if (strcmp(type, "light-color-temp") == 0) {
        return SCREEN_FEATURE_LIGHT_COLOR_TEMP;
    }
    if (strcmp(type, "light-effect") == 0) {
        return SCREEN_FEATURE_LIGHT_EFFECT;
    }
    if (strcmp(type, "light-color-favorites") == 0) {
        return SCREEN_FEATURE_LIGHT_COLOR_FAVORITES;
    }
    if (strcmp(type, "cover-open-close") == 0) {
        return SCREEN_FEATURE_COVER_OPEN_CLOSE;
    }
    if (strcmp(type, "cover-position") == 0) {
        return SCREEN_FEATURE_COVER_POSITION;
    }
    if (strcmp(type, "cover-position-favorite") == 0) {
        return SCREEN_FEATURE_COVER_FAVORITE_POSITIONS;
    }
    if (strcmp(type, "toggle") == 0) {
        return SCREEN_FEATURE_TOGGLE;
    }
    if (strcmp(type, "button") == 0) {
        return SCREEN_FEATURE_BUTTON;
    }
    if (strcmp(type, "trend-graph") == 0) {
        return SCREEN_FEATURE_TREND_GRAPH;
    }
    if (strcmp(type, "climate-hvac-modes") == 0) {
        return SCREEN_FEATURE_CLIMATE_HVAC_MODES;
    }
    if (strcmp(type, "climate-fan-modes") == 0) {
        return SCREEN_FEATURE_CLIMATE_FAN_MODES;
    }
    if (strcmp(type, "climate-preset-modes") == 0) {
        return SCREEN_FEATURE_CLIMATE_PRESET_MODES;
    }
    if (strcmp(type, "climate-swing-modes") == 0) {
        return SCREEN_FEATURE_CLIMATE_SWING_MODES;
    }
    if (strcmp(type, "climate-swing-horizontal-modes") == 0) {
        return SCREEN_FEATURE_CLIMATE_SWING_HORIZONTAL_MODES;
    }
    if (strcmp(type, "target-temperature") == 0) {
        return SCREEN_FEATURE_CLIMATE_TARGET_TEMPERATURE;
    }
    if (strcmp(type, "target-humidity") == 0) {
        return SCREEN_FEATURE_CLIMATE_TARGET_HUMIDITY;
    }
    if (strcmp(type, "fan-speed") == 0) {
        return SCREEN_FEATURE_FAN_SPEED;
    }
    if (strcmp(type, "fan-preset-modes") == 0) {
        return SCREEN_FEATURE_FAN_PRESET_MODES;
    }
    if (strcmp(type, "fan-direction") == 0) {
        return SCREEN_FEATURE_FAN_DIRECTION;
    }
    if (strcmp(type, "fan-oscillate") == 0) {
        return SCREEN_FEATURE_FAN_OSCILLATION;
    }
    return SCREEN_FEATURE_INVALID;
}

static void parse_action_item(const cJSON *root, const char *key, bool *has_action, screen_action_t *out_action)
{
    const cJSON *item = root ? cJSON_GetObjectItemCaseSensitive(root, key) : NULL;
    const cJSON *action = item ? cJSON_GetObjectItemCaseSensitive(item, "action") : NULL;
    *has_action = cJSON_IsString(action) && action->valuestring;
    out_action->action = *has_action ? parse_action_type(action->valuestring) : SCREEN_ACTION_NOTHING;
}

static void parse_action_config(const cJSON *json, screen_action_config_t *out_config)
{
    parse_action_item(json, "tap_action", &out_config->has_tap_action, &out_config->tap_action);
    parse_action_item(json, "hold_action", &out_config->has_hold_action, &out_config->hold_action);
    parse_action_item(json, "icon_tap_action", &out_config->has_icon_tap_action, &out_config->icon_tap_action);
}

static esp_err_t parse_badges(const cJSON *badges_json, screen_view_t *view)
{
    view->badge_count = cJSON_GetArraySize(badges_json);
    if (view->badge_count == 0) {
        return ESP_OK;
    }

    view->badges = calloc(view->badge_count, sizeof(screen_badge_config_t));
    if (!view->badges) {
        return ESP_ERR_NO_MEM;
    }

    for (size_t i = 0; i < view->badge_count; i++) {
        const cJSON *badge_json = cJSON_GetArrayItem(badges_json, i);
        const cJSON *data_json = cJSON_GetObjectItemCaseSensitive(badge_json, "data");
        screen_badge_config_t *badge = &view->badges[i];
        badge->type = SCREEN_BADGE_TYPE_ENTITY;
        badge->has_data = cJSON_IsObject(data_json);

        if (badge->has_data) {
            const cJSON *entity = cJSON_GetObjectItemCaseSensitive(data_json, "entity");
            const cJSON *name = cJSON_GetObjectItemCaseSensitive(data_json, "name");
            const cJSON *action_config = cJSON_GetObjectItemCaseSensitive(data_json, "actionConfig");
            badge->data.entity = screen_strdup(entity->valuestring);
            badge->data.name = cJSON_IsString(name) ? screen_strdup(name->valuestring) : NULL;
            badge->data.has_action_config = cJSON_IsObject(action_config);
            if (badge->data.has_action_config) {
                parse_action_config(action_config, &badge->data.action_config);
            }
            if (!badge->data.entity) {
                return ESP_ERR_NO_MEM;
            }
        }
    }

    return ESP_OK;
}

static esp_err_t parse_features(const cJSON *features_json, screen_tile_card_data_t *tile)
{
    if (!cJSON_IsArray(features_json)) {
        return ESP_OK;
    }

    tile->feature_count = cJSON_GetArraySize(features_json);
    if (tile->feature_count == 0) {
        return ESP_OK;
    }

    tile->features = calloc(tile->feature_count, sizeof(screen_feature_config_t));
    if (!tile->features) {
        return ESP_ERR_NO_MEM;
    }

    for (size_t i = 0; i < tile->feature_count; i++) {
        const cJSON *feature_json = cJSON_GetArrayItem(features_json, i);
        const cJSON *type = cJSON_GetObjectItemCaseSensitive(feature_json, "type");
        const cJSON *data = cJSON_GetObjectItemCaseSensitive(feature_json, "data");
        tile->features[i].type = parse_feature_type(type->valuestring);
        if (tile->features[i].type == SCREEN_FEATURE_INVALID) {
            return ESP_ERR_INVALID_ARG;
        }
        tile->features[i].data = cJSON_IsObject(data) ? cJSON_Duplicate(data, true) : NULL;
        if (cJSON_IsObject(data) && !tile->features[i].data) {
            return ESP_ERR_NO_MEM;
        }
    }

    return ESP_OK;
}

static esp_err_t parse_heading_card_data(const cJSON *data_json, screen_heading_card_data_t *heading)
{
    const cJSON *heading_json = cJSON_GetObjectItemCaseSensitive(data_json, "heading");
    heading->heading = screen_strdup(heading_json->valuestring);
    return heading->heading ? ESP_OK : ESP_ERR_NO_MEM;
}

static esp_err_t parse_tile_card_data(const cJSON *data_json, screen_tile_card_data_t *tile)
{
    const cJSON *entity = cJSON_GetObjectItemCaseSensitive(data_json, "entity");
    const cJSON *name = cJSON_GetObjectItemCaseSensitive(data_json, "name");
    const cJSON *full_width = cJSON_GetObjectItemCaseSensitive(data_json, "full_width");
    const cJSON *action_config = cJSON_GetObjectItemCaseSensitive(data_json, "actionConfig");
    const cJSON *features = cJSON_GetObjectItemCaseSensitive(data_json, "features");
    const cJSON *features_position = cJSON_GetObjectItemCaseSensitive(data_json, "features_position");

    tile->entity = screen_strdup(entity->valuestring);
    tile->name = cJSON_IsString(name) ? screen_strdup(name->valuestring) : NULL;
    tile->full_width = cJSON_IsTrue(full_width);
    tile->features_position = screen_strdup(cJSON_IsString(features_position)
                                                ? features_position->valuestring
                                                : "bottom");
    tile->has_action_config = cJSON_IsObject(action_config);
    if (tile->has_action_config) {
        parse_action_config(action_config, &tile->action_config);
    }
    if (!tile->entity || !tile->features_position) {
        return ESP_ERR_NO_MEM;
    }

    return parse_features(features, tile);
}

static bool statistics_graph_known_field(const char *key)
{
    static const char *const keys[] = {
        "entities", "title", "unit", "period", "chart_type", "stat_types",
        "days_to_show", "min_y_axis", "max_y_axis", "fit_y_data",
        "logarithmic_scale", "hide_legend",
    };
    for (size_t i = 0; i < sizeof(keys) / sizeof(keys[0]); i++) {
        if (strcmp(key, keys[i]) == 0) return true;
    }
    return false;
}

static esp_err_t parse_statistics_graph_card_data(
    const cJSON *json, screen_statistics_graph_card_data_t *data)
{
    const cJSON *entities = cJSON_GetObjectItemCaseSensitive(json, "entities");
    data->entity_count = (size_t)cJSON_GetArraySize(entities);
    data->entities = calloc(data->entity_count, sizeof(char *));
    if (!data->entities) return ESP_ERR_NO_MEM;
    for (size_t i = 0; i < data->entity_count; i++) {
        data->entities[i] = screen_strdup(cJSON_GetArrayItem(entities, (int)i)->valuestring);
        if (!data->entities[i]) return ESP_ERR_NO_MEM;
    }
    const char *optional_strings[] = {"title", "unit", "period", "chart_type"};
    char **targets[] = {&data->title, &data->unit, &data->period, &data->chart_type};
    for (size_t i = 0; i < 4; i++) {
        const cJSON *item = cJSON_GetObjectItemCaseSensitive(json, optional_strings[i]);
        if (!cJSON_IsString(item)) continue;
        *targets[i] = screen_strdup(item->valuestring);
        if (!*targets[i]) return ESP_ERR_NO_MEM;
    }
    const cJSON *types = cJSON_GetObjectItemCaseSensitive(json, "stat_types");
    data->has_stat_types = cJSON_IsString(types) || cJSON_IsArray(types);
    data->stat_types_single = cJSON_IsString(types);
    if (data->has_stat_types) {
        data->stat_type_count = data->stat_types_single ? 1 :
            (size_t)cJSON_GetArraySize(types);
        data->stat_types = calloc(data->stat_type_count, sizeof(char *));
        if (!data->stat_types) return ESP_ERR_NO_MEM;
        for (size_t i = 0; i < data->stat_type_count; i++) {
            const cJSON *item = data->stat_types_single ? types :
                cJSON_GetArrayItem(types, (int)i);
            data->stat_types[i] = screen_strdup(item->valuestring);
            if (!data->stat_types[i]) return ESP_ERR_NO_MEM;
        }
    }
    const cJSON *days = cJSON_GetObjectItemCaseSensitive(json, "days_to_show");
    data->has_days_to_show = cJSON_IsNumber(days);
    if (data->has_days_to_show) data->days_to_show = days->valuedouble;
    const cJSON *min = cJSON_GetObjectItemCaseSensitive(json, "min_y_axis");
    const cJSON *max = cJSON_GetObjectItemCaseSensitive(json, "max_y_axis");
    data->has_min_y_axis = cJSON_IsNumber(min);
    data->has_max_y_axis = cJSON_IsNumber(max);
    if (data->has_min_y_axis) data->min_y_axis = min->valuedouble;
    if (data->has_max_y_axis) data->max_y_axis = max->valuedouble;
    const cJSON *fit = cJSON_GetObjectItemCaseSensitive(json, "fit_y_data");
    const cJSON *log = cJSON_GetObjectItemCaseSensitive(json, "logarithmic_scale");
    const cJSON *hide = cJSON_GetObjectItemCaseSensitive(json, "hide_legend");
    data->has_fit_y_data = cJSON_IsBool(fit);
    data->has_logarithmic_scale = cJSON_IsBool(log);
    data->has_hide_legend = cJSON_IsBool(hide);
    data->fit_y_data = cJSON_IsTrue(fit);
    data->logarithmic_scale = cJSON_IsTrue(log);
    data->hide_legend = cJSON_IsTrue(hide);
    cJSON *extra = cJSON_CreateObject();
    if (!extra) return ESP_ERR_NO_MEM;
    const cJSON *field = NULL;
    cJSON_ArrayForEach(field, json) {
        if (statistics_graph_known_field(field->string) && !cJSON_IsNull(field))
            continue;
        cJSON *copy = cJSON_Duplicate(field, true);
        if (!copy || !cJSON_AddItemToObject(extra, field->string, copy)) {
            cJSON_Delete(copy);
            cJSON_Delete(extra);
            return ESP_ERR_NO_MEM;
        }
    }
    if (extra->child) {
        char *printed = cJSON_PrintUnformatted(extra);
        data->extra_json = screen_strdup(printed);
        cJSON_free(printed);
        if (!data->extra_json) {
            cJSON_Delete(extra);
            return ESP_ERR_NO_MEM;
        }
    }
    cJSON_Delete(extra);
    return ESP_OK;
}

static esp_err_t parse_energy_usage_graph_card_data(
    const cJSON *json, screen_energy_usage_graph_card_data_t *data)
{
    const cJSON *title = cJSON_GetObjectItemCaseSensitive(json, "title");
    const cJSON *key = cJSON_GetObjectItemCaseSensitive(json, "collection_key");
    const cJSON *combine = cJSON_GetObjectItemCaseSensitive(json, "combine_sources");
    const cJSON *legend = cJSON_GetObjectItemCaseSensitive(json, "show_legend");
    const cJSON *expand = cJSON_GetObjectItemCaseSensitive(json, "expand_legend");
    data->title = cJSON_IsString(title) ? screen_strdup(title->valuestring) : NULL;
    data->collection_key = screen_strdup(cJSON_IsString(key)
        ? key->valuestring : SCREEN_ENERGY_DEFAULT_COLLECTION_KEY);
    data->combine_sources = cJSON_IsTrue(combine);
    data->show_legend = !cJSON_IsFalse(legend);
    data->expand_legend = cJSON_IsTrue(expand);
    if ((cJSON_IsString(title) && !data->title) || !data->collection_key) {
        free(data->title);
        free(data->collection_key);
        memset(data, 0, sizeof(*data));
        return ESP_ERR_NO_MEM;
    }
    return ESP_OK;
}

static uint32_t parse_energy_type_mask(const cJSON *types_json)
{
    if (!cJSON_IsArray(types_json)) {
        return SCREEN_ENERGY_TYPE_ALL;
    }

    uint32_t mask = 0;
    const cJSON *type = NULL;
    cJSON_ArrayForEach(type, types_json)
    {
        if (strcmp(type->valuestring, SCREEN_ENERGY_TYPE_NAME_GRID) == 0) {
            mask |= SCREEN_ENERGY_TYPE_GRID;
        } else if (strcmp(type->valuestring, SCREEN_ENERGY_TYPE_NAME_SOLAR) == 0) {
            mask |= SCREEN_ENERGY_TYPE_SOLAR;
        } else if (strcmp(type->valuestring, SCREEN_ENERGY_TYPE_NAME_BATTERY) == 0) {
            mask |= SCREEN_ENERGY_TYPE_BATTERY;
        } else if (strcmp(type->valuestring, SCREEN_ENERGY_TYPE_NAME_HOME) == 0) {
            mask |= SCREEN_ENERGY_TYPE_HOME;
        } else if (strcmp(type->valuestring, SCREEN_ENERGY_TYPE_NAME_GAS) == 0) {
            mask |= SCREEN_ENERGY_TYPE_GAS;
        } else if (strcmp(type->valuestring, SCREEN_ENERGY_TYPE_NAME_WATER) == 0) {
            mask |= SCREEN_ENERGY_TYPE_WATER;
        }
    }
    return mask;
}

static esp_err_t parse_energy_sources_table_card_data(
    const cJSON *data_json, screen_energy_sources_table_data_t *energy_table)
{
    const cJSON *title = cJSON_GetObjectItemCaseSensitive(data_json, "title");
    const cJSON *types = cJSON_GetObjectItemCaseSensitive(data_json, "types");
    const cJSON *show_only_totals =
        cJSON_GetObjectItemCaseSensitive(data_json, "show_only_totals");
    const cJSON *collection_key =
        cJSON_GetObjectItemCaseSensitive(data_json, "collection_key");

    energy_table->title = cJSON_IsString(title) ? screen_strdup(title->valuestring) : NULL;
    energy_table->types_mask = parse_energy_type_mask(types);
    energy_table->show_only_totals = cJSON_IsTrue(show_only_totals);
    energy_table->collection_key =
        cJSON_IsString(collection_key) && collection_key->valuestring[0]
            ? screen_strdup(collection_key->valuestring)
            : NULL;

    if ((cJSON_IsString(title) && !energy_table->title) ||
        (cJSON_IsString(collection_key) && collection_key->valuestring[0] &&
         !energy_table->collection_key)) {
        free(energy_table->title);
        free(energy_table->collection_key);
        memset(energy_table, 0, sizeof(*energy_table));
        return ESP_ERR_NO_MEM;
    }
    return ESP_OK;
}

static esp_err_t parse_energy_distribution_card_data(
    const cJSON *data_json, screen_energy_distribution_data_t *energy_distribution)
{
    const cJSON *title = cJSON_GetObjectItemCaseSensitive(data_json, "title");
    const cJSON *collection_key =
        cJSON_GetObjectItemCaseSensitive(data_json, "collection_key");

    energy_distribution->title =
        cJSON_IsString(title) ? screen_strdup(title->valuestring) : NULL;
    energy_distribution->collection_key = screen_strdup(
        cJSON_IsString(collection_key)
            ? collection_key->valuestring
            : SCREEN_ENERGY_DISTRIBUTION_DEFAULT_COLLECTION_KEY);

    if ((cJSON_IsString(title) && !energy_distribution->title) ||
        !energy_distribution->collection_key) {
        free(energy_distribution->title);
        free(energy_distribution->collection_key);
        memset(energy_distribution, 0, sizeof(*energy_distribution));
        return ESP_ERR_NO_MEM;
    }
    return ESP_OK;
}

static esp_err_t parse_energy_date_selection_card_data(const cJSON *data_json,
                                                       screen_energy_date_selection_card_data_t *energy)
{
    const cJSON *collection_key = cJSON_GetObjectItemCaseSensitive(data_json, "collection_key");
    const cJSON *vertical = cJSON_GetObjectItemCaseSensitive(data_json, "vertical_opening_direction");
    const cJSON *opening = cJSON_GetObjectItemCaseSensitive(data_json, "opening_direction");

    energy->collection_key =
        cJSON_IsString(collection_key) && collection_key->valuestring[0]
            ? screen_strdup(collection_key->valuestring)
            : NULL;
    energy->vertical_opening_direction = cJSON_IsString(vertical)
                                             ? screen_strdup(vertical->valuestring)
                                             : NULL;
    energy->opening_direction = cJSON_IsString(opening)
                                    ? screen_strdup(opening->valuestring)
                                    : NULL;

    if ((cJSON_IsString(collection_key) && collection_key->valuestring[0] &&
         !energy->collection_key) ||
        (cJSON_IsString(vertical) && !energy->vertical_opening_direction) ||
        (cJSON_IsString(opening) && !energy->opening_direction)) {
        free(energy->collection_key);
        free(energy->vertical_opening_direction);
        free(energy->opening_direction);
        memset(energy, 0, sizeof(*energy));
        return ESP_ERR_NO_MEM;
    }
    return ESP_OK;
}

static esp_err_t parse_cards(const cJSON *cards_json, screen_view_t *view)
{
    view->card_count = cJSON_GetArraySize(cards_json);
    if (view->card_count == 0) {
        return ESP_OK;
    }

    view->cards = calloc(view->card_count, sizeof(screen_card_config_t));
    if (!view->cards) {
        return ESP_ERR_NO_MEM;
    }

    for (size_t i = 0; i < view->card_count; i++) {
        const cJSON *card_json = cJSON_GetArrayItem(cards_json, i);
        const cJSON *type = cJSON_GetObjectItemCaseSensitive(card_json, "type");
        const cJSON *data = cJSON_GetObjectItemCaseSensitive(card_json, "data");
        screen_card_config_t *card = &view->cards[i];

        esp_err_t err = ESP_OK;
        if (strcmp(type->valuestring, SCREEN_CARD_TYPE_NAME_HEADING) == 0) {
            card->type = SCREEN_CARD_TYPE_HEADING;
            err = parse_heading_card_data(data, &card->data.heading);
        } else if (strcmp(type->valuestring,
                          SCREEN_CARD_TYPE_NAME_STATISTICS_GRAPH) == 0) {
            card->type = SCREEN_CARD_TYPE_STATISTICS_GRAPH;
            err = parse_statistics_graph_card_data(data, &card->data.statistics_graph);
        } else if (strcmp(type->valuestring,
                          SCREEN_CARD_TYPE_NAME_ENERGY_USAGE_GRAPH) == 0) {
            card->type = SCREEN_CARD_TYPE_ENERGY_USAGE_GRAPH;
            err = parse_energy_usage_graph_card_data(data, &card->data.energy_usage_graph);
        } else if (strcmp(type->valuestring, SCREEN_CARD_TYPE_NAME_TILE) == 0) {
            card->type = SCREEN_CARD_TYPE_TILE;
            err = parse_tile_card_data(data, &card->data.tile);
        } else if (strcmp(type->valuestring,
                          SCREEN_CARD_TYPE_NAME_ENERGY_SOURCES_TABLE) == 0) {
            card->type = SCREEN_CARD_TYPE_ENERGY_SOURCES_TABLE;
            err = parse_energy_sources_table_card_data(
                data, &card->data.energy_sources_table);
        } else if (strcmp(type->valuestring,
                          SCREEN_CARD_TYPE_NAME_ENERGY_DISTRIBUTION) == 0) {
            card->type = SCREEN_CARD_TYPE_ENERGY_DISTRIBUTION;
            err = parse_energy_distribution_card_data(
                data, &card->data.energy_distribution);
        } else if (strcmp(type->valuestring,
                          SCREEN_CARD_TYPE_NAME_ENERGY_DATE_SELECTION) == 0) {
            card->type = SCREEN_CARD_TYPE_ENERGY_DATE_SELECTION;
            err = parse_energy_date_selection_card_data(
                data, &card->data.energy_date_selection);
        } else {
            return ESP_ERR_NOT_SUPPORTED;
        }
        if (err != ESP_OK) {
            return err;
        }
    }

    return ESP_OK;
}

esp_err_t screen_parse_config(const cJSON *json, screen_config_t *out_config)
{
    if (!out_config || screen_validate_config(json) != ESP_OK) {
        return ESP_FAIL;
    }

    memset(out_config, 0, sizeof(*out_config));
    const cJSON *screens = cJSON_GetObjectItemCaseSensitive(json, "screens");
    out_config->screen_count = cJSON_GetArraySize(screens);
    if (out_config->screen_count == 0) {
        return ESP_OK;
    }

    out_config->screens = calloc(out_config->screen_count, sizeof(screen_view_t));
    if (!out_config->screens) {
        return ESP_ERR_NO_MEM;
    }

    for (size_t i = 0; i < out_config->screen_count; i++) {
        const cJSON *screen_json = cJSON_GetArrayItem(screens, i);
        const cJSON *index = cJSON_GetObjectItemCaseSensitive(screen_json, "index");
        const cJSON *title = cJSON_GetObjectItemCaseSensitive(screen_json, "title");
        const cJSON *icon = cJSON_GetObjectItemCaseSensitive(screen_json, "icon");
        const cJSON *columns = cJSON_GetObjectItemCaseSensitive(screen_json, "columns");
        const cJSON *badges = cJSON_GetObjectItemCaseSensitive(screen_json, "badges");
        const cJSON *cards = cJSON_GetObjectItemCaseSensitive(screen_json, "cards");
        screen_view_t *view = &out_config->screens[i];

        view->index = index->valueint;
        view->title = screen_strdup(title->valuestring);
        view->icon = cJSON_IsString(icon) ? screen_strdup(icon->valuestring) : NULL;
        view->type = SCREEN_VIEW_TYPE_SECTIONS;
        view->columns = cJSON_IsNumber(columns) ? (size_t)columns->valueint : 1;
        if (!view->title) {
            screen_free_config(out_config);
            return ESP_ERR_NO_MEM;
        }

        esp_err_t parse_err = parse_badges(badges, view);
        if (parse_err == ESP_OK) {
            parse_err = parse_cards(cards, view);
        }
        if (parse_err != ESP_OK) {
            screen_free_config(out_config);
            return parse_err;
        }
    }

    return ESP_OK;
}

static bool add_optional_string(cJSON *root, const char *key, const char *value)
{
    return !value || cJSON_AddStringToObject(root, key, value) != NULL;
}

static bool add_json_item_to_object(cJSON *root, const char *key, cJSON *item)
{
    if (!item) {
        return false;
    }
    if (!cJSON_AddItemToObject(root, key, item)) {
        cJSON_Delete(item);
        return false;
    }
    return true;
}

static bool add_json_item_to_array(cJSON *array, cJSON *item)
{
    if (!item) {
        return false;
    }
    if (!cJSON_AddItemToArray(array, item)) {
        cJSON_Delete(item);
        return false;
    }
    return true;
}

static bool add_action_item(cJSON *root, const char *key, const screen_action_t *action)
{
    cJSON *action_json = cJSON_CreateObject();
    if (!action_json) {
        return false;
    }
    if (!cJSON_AddStringToObject(action_json, "action", action_type_to_string(action->action))) {
        cJSON_Delete(action_json);
        return false;
    }
    return add_json_item_to_object(root, key, action_json);
}

static bool add_action_config(cJSON *root, const screen_action_config_t *config)
{
    cJSON *action_config = cJSON_CreateObject();
    if (!action_config) {
        return false;
    }

    if (config->has_tap_action &&
        !add_action_item(action_config, "tap_action", &config->tap_action)) {
        cJSON_Delete(action_config);
        return false;
    }
    if (config->has_hold_action &&
        !add_action_item(action_config, "hold_action", &config->hold_action)) {
        cJSON_Delete(action_config);
        return false;
    }
    if (config->has_icon_tap_action &&
        !add_action_item(action_config, "icon_tap_action", &config->icon_tap_action)) {
        cJSON_Delete(action_config);
        return false;
    }
    return add_json_item_to_object(root, "actionConfig", action_config);
}

static cJSON *badge_to_json(const screen_badge_config_t *badge)
{
    cJSON *badge_json = cJSON_CreateObject();
    if (!badge_json) {
        return NULL;
    }

    if (!cJSON_AddStringToObject(badge_json, "type", "entity")) {
        cJSON_Delete(badge_json);
        return NULL;
    }
    if (badge->has_data) {
        cJSON *data = cJSON_CreateObject();
        if (!data ||
            !cJSON_AddStringToObject(data, "entity", badge->data.entity) ||
            !add_optional_string(data, "name", badge->data.name) ||
            (badge->data.has_action_config &&
             !add_action_config(data, &badge->data.action_config))) {
            cJSON_Delete(data);
            cJSON_Delete(badge_json);
            return NULL;
        }
        if (!add_json_item_to_object(badge_json, "data", data)) {
            cJSON_Delete(badge_json);
            return NULL;
        }
    }

    return badge_json;
}

static cJSON *heading_card_to_json(const screen_heading_card_data_t *heading)
{
    cJSON *data = cJSON_CreateObject();
    if (!data) {
        return NULL;
    }
    if (!cJSON_AddStringToObject(data, "heading", heading->heading)) {
        cJSON_Delete(data);
        return NULL;
    }
    return data;
}

static cJSON *statistics_graph_card_to_json(
    const screen_statistics_graph_card_data_t *graph)
{
    cJSON *data = cJSON_CreateObject();
    if (!data) return NULL;
    cJSON *entities = cJSON_CreateArray();
    if (!add_json_item_to_object(data, "entities", entities)) goto fail;
    for (size_t i = 0; i < graph->entity_count; i++) {
        if (!add_json_item_to_array(entities, cJSON_CreateString(graph->entities[i])))
            goto fail;
    }
    if (!add_optional_string(data, "title", graph->title) ||
        !add_optional_string(data, "unit", graph->unit) ||
        !add_optional_string(data, "period", graph->period) ||
        !add_optional_string(data, "chart_type", graph->chart_type)) goto fail;
    if (graph->has_stat_types) {
        if (graph->stat_types_single) {
            if (!cJSON_AddStringToObject(data, "stat_types", graph->stat_types[0]))
                goto fail;
        } else {
            cJSON *types = cJSON_CreateArray();
            if (!add_json_item_to_object(data, "stat_types", types)) goto fail;
            for (size_t i = 0; i < graph->stat_type_count; i++) {
                if (!add_json_item_to_array(types,
                                            cJSON_CreateString(graph->stat_types[i])))
                    goto fail;
            }
        }
    }
    if ((graph->has_days_to_show &&
         !cJSON_AddNumberToObject(data, "days_to_show", graph->days_to_show)) ||
        (graph->has_min_y_axis &&
         !cJSON_AddNumberToObject(data, "min_y_axis", graph->min_y_axis)) ||
        (graph->has_max_y_axis &&
         !cJSON_AddNumberToObject(data, "max_y_axis", graph->max_y_axis)) ||
        (graph->has_fit_y_data &&
         !cJSON_AddBoolToObject(data, "fit_y_data", graph->fit_y_data)) ||
        (graph->has_logarithmic_scale &&
         !cJSON_AddBoolToObject(data, "logarithmic_scale", graph->logarithmic_scale)) ||
        (graph->has_hide_legend &&
         !cJSON_AddBoolToObject(data, "hide_legend", graph->hide_legend))) goto fail;
    if (graph->extra_json) {
        cJSON *extra = cJSON_Parse(graph->extra_json);
        if (!extra) goto fail;
        const cJSON *field = NULL;
        cJSON_ArrayForEach(field, extra) {
            cJSON *copy = cJSON_Duplicate(field, true);
            if (!copy || !cJSON_AddItemToObject(data, field->string, copy)) {
                cJSON_Delete(copy);
                cJSON_Delete(extra);
                goto fail;
            }
        }
        cJSON_Delete(extra);
    }
    return data;
fail:
    cJSON_Delete(data);
    return NULL;
}

static cJSON *energy_date_selection_card_to_json(const screen_energy_date_selection_card_data_t *energy)
{
    cJSON *data = cJSON_CreateObject();
    if (!data) {
        return NULL;
    }
    if (!add_optional_string(data, "collection_key", energy->collection_key) ||
        !add_optional_string(data, "vertical_opening_direction", energy->vertical_opening_direction) ||
        !add_optional_string(data, "opening_direction", energy->opening_direction)) {
        cJSON_Delete(data);
        return NULL;
    }
    return data;
}

static cJSON *energy_usage_graph_card_to_json(const screen_energy_usage_graph_card_data_t *graph)
{
    cJSON *data = cJSON_CreateObject();
    if (!data) return NULL;
    if (!add_optional_string(data, "title", graph->title) ||
        !add_optional_string(data, "collection_key", graph->collection_key) ||
        !cJSON_AddBoolToObject(data, "combine_sources", graph->combine_sources) ||
        !cJSON_AddBoolToObject(data, "show_legend", graph->show_legend) ||
        !cJSON_AddBoolToObject(data, "expand_legend", graph->expand_legend)) {
        cJSON_Delete(data);
        return NULL;
    }
    return data;
}

static cJSON *tile_card_to_json(const screen_tile_card_data_t *tile)
{
    cJSON *data = cJSON_CreateObject();
    if (!data) {
        return NULL;
    }

    if (!cJSON_AddStringToObject(data, "entity", tile->entity) ||
        !add_optional_string(data, "name", tile->name) ||
        !cJSON_AddStringToObject(data, "features_position",
                                 tile->features_position ? tile->features_position : "bottom") ||
        !cJSON_AddBoolToObject(data, "full_width", tile->full_width) ||
        (tile->has_action_config && !add_action_config(data, &tile->action_config))) {
        cJSON_Delete(data);
        return NULL;
    }
    if (tile->feature_count > 0) {
        cJSON *features = cJSON_CreateArray();
        if (!add_json_item_to_object(data, "features", features)) {
            cJSON_Delete(data);
            return NULL;
        }
        for (size_t i = 0; i < tile->feature_count; i++) {
            cJSON *feature = cJSON_CreateObject();
            if (!add_json_item_to_array(features, feature)) {
                cJSON_Delete(data);
                return NULL;
            }
            if (!cJSON_AddStringToObject(feature, "type", feature_type_to_string(tile->features[i].type))) {
                cJSON_Delete(data);
                return NULL;
            }
            if (tile->features[i].data) {
                cJSON *feature_data = cJSON_Duplicate(tile->features[i].data, true);
                if (!add_json_item_to_object(feature, "data", feature_data)) {
                    cJSON_Delete(data);
                    return NULL;
                }
            }
        }
    }

    return data;
}

static bool add_energy_type(cJSON *types, uint32_t mask, uint32_t flag,
                            const char *name)
{
    return !(mask & flag) || add_json_item_to_array(types, cJSON_CreateString(name));
}

static cJSON *energy_sources_table_card_to_json(
    const screen_energy_sources_table_data_t *energy_table)
{
    cJSON *data = cJSON_CreateObject();
    cJSON *types = cJSON_CreateArray();
    if (!data || !types) {
        cJSON_Delete(types);
        cJSON_Delete(data);
        return NULL;
    }
    if (!add_json_item_to_object(data, "types", types)) {
        cJSON_Delete(data);
        return NULL;
    }
    if (!add_optional_string(data, "title", energy_table->title) ||
        !add_energy_type(types, energy_table->types_mask, SCREEN_ENERGY_TYPE_GRID,
                         SCREEN_ENERGY_TYPE_NAME_GRID) ||
        !add_energy_type(types, energy_table->types_mask, SCREEN_ENERGY_TYPE_SOLAR,
                         SCREEN_ENERGY_TYPE_NAME_SOLAR) ||
        !add_energy_type(types, energy_table->types_mask, SCREEN_ENERGY_TYPE_BATTERY,
                         SCREEN_ENERGY_TYPE_NAME_BATTERY) ||
        !add_energy_type(types, energy_table->types_mask, SCREEN_ENERGY_TYPE_HOME,
                         SCREEN_ENERGY_TYPE_NAME_HOME) ||
        !add_energy_type(types, energy_table->types_mask, SCREEN_ENERGY_TYPE_GAS,
                         SCREEN_ENERGY_TYPE_NAME_GAS) ||
        !add_energy_type(types, energy_table->types_mask, SCREEN_ENERGY_TYPE_WATER,
                         SCREEN_ENERGY_TYPE_NAME_WATER) ||
        !cJSON_AddBoolToObject(data, "show_only_totals",
                               energy_table->show_only_totals) ||
        !add_optional_string(data, "collection_key",
                             energy_table->collection_key)) {
        cJSON_Delete(data);
        return NULL;
    }
    return data;
}

static cJSON *energy_distribution_card_to_json(
    const screen_energy_distribution_data_t *energy_distribution)
{
    cJSON *data = cJSON_CreateObject();
    if (!data) {
        return NULL;
    }
    if (!add_optional_string(data, "title", energy_distribution->title) ||
        !cJSON_AddStringToObject(
            data,
            "collection_key",
            energy_distribution->collection_key
                ? energy_distribution->collection_key
                : SCREEN_ENERGY_DISTRIBUTION_DEFAULT_COLLECTION_KEY)) {
        cJSON_Delete(data);
        return NULL;
    }
    return data;
}

static cJSON *card_to_json(const screen_card_config_t *card)
{
    cJSON *card_json = cJSON_CreateObject();
    if (!card_json) {
        return NULL;
    }

    const char *type_name = NULL;
    cJSON *data = NULL;
    switch (card->type) {
    case SCREEN_CARD_TYPE_HEADING:
        type_name = SCREEN_CARD_TYPE_NAME_HEADING;
        data = heading_card_to_json(&card->data.heading);
        break;
    case SCREEN_CARD_TYPE_TILE:
        type_name = SCREEN_CARD_TYPE_NAME_TILE;
        data = tile_card_to_json(&card->data.tile);
        break;
    case SCREEN_CARD_TYPE_STATISTICS_GRAPH:
        type_name = SCREEN_CARD_TYPE_NAME_STATISTICS_GRAPH;
        data = statistics_graph_card_to_json(&card->data.statistics_graph);
        break;
    case SCREEN_CARD_TYPE_ENERGY_USAGE_GRAPH:
        type_name = SCREEN_CARD_TYPE_NAME_ENERGY_USAGE_GRAPH;
        data = energy_usage_graph_card_to_json(&card->data.energy_usage_graph);
        break;
    case SCREEN_CARD_TYPE_ENERGY_SOURCES_TABLE:
        type_name = SCREEN_CARD_TYPE_NAME_ENERGY_SOURCES_TABLE;
        data = energy_sources_table_card_to_json(&card->data.energy_sources_table);
        break;
    case SCREEN_CARD_TYPE_ENERGY_DISTRIBUTION:
        type_name = SCREEN_CARD_TYPE_NAME_ENERGY_DISTRIBUTION;
        data = energy_distribution_card_to_json(&card->data.energy_distribution);
        break;
    case SCREEN_CARD_TYPE_ENERGY_DATE_SELECTION:
        type_name = SCREEN_CARD_TYPE_NAME_ENERGY_DATE_SELECTION;
        data = energy_date_selection_card_to_json(
            &card->data.energy_date_selection);
        break;
    default:
        cJSON_Delete(card_json);
        return NULL;
    }
    if (!data || !cJSON_AddStringToObject(card_json, "type", type_name)) {
        cJSON_Delete(data);
        cJSON_Delete(card_json);
        return NULL;
    }
    if (!add_json_item_to_object(card_json, "data", data)) {
        cJSON_Delete(card_json);
        return NULL;
    }
    return card_json;
}

cJSON *screen_config_to_json(const screen_config_t *config)
{
    cJSON *root = cJSON_CreateObject();
    if (!root) {
        return NULL;
    }
    cJSON *screens = cJSON_CreateArray();
    if (!add_json_item_to_object(root, "screens", screens)) {
        cJSON_Delete(root);
        return NULL;
    }

    for (size_t i = 0; config && i < config->screen_count; i++) {
        const screen_view_t *view = &config->screens[i];
        cJSON *screen = cJSON_CreateObject();
        if (!add_json_item_to_array(screens, screen)) {
            cJSON_Delete(root);
            return NULL;
        }

        if (!cJSON_AddNumberToObject(screen, "index", view->index) ||
            !cJSON_AddStringToObject(screen, "title", view->title) ||
            !add_optional_string(screen, "icon", view->icon) ||
            !cJSON_AddNumberToObject(screen, "columns", (double)(view->columns > 0 ? view->columns : 1)) ||
            !cJSON_AddStringToObject(screen, "type", "sections")) {
            cJSON_Delete(root);
            return NULL;
        }

        cJSON *badges = cJSON_CreateArray();
        if (!add_json_item_to_object(screen, "badges", badges)) {
            cJSON_Delete(root);
            return NULL;
        }

        for (size_t j = 0; j < view->badge_count; j++) {
            cJSON *badge = badge_to_json(&view->badges[j]);
            if (!add_json_item_to_array(badges, badge)) {
                cJSON_Delete(root);
                return NULL;
            }
        }

        cJSON *cards = cJSON_CreateArray();
        if (!add_json_item_to_object(screen, "cards", cards)) {
            cJSON_Delete(root);
            return NULL;
        }

        for (size_t j = 0; j < view->card_count; j++) {
            cJSON *card = card_to_json(&view->cards[j]);
            if (!add_json_item_to_array(cards, card)) {
                cJSON_Delete(root);
                return NULL;
            }
        }
    }

    return root;
}

void screen_free_config(screen_config_t *config)
{
    if (!config) {
        return;
    }

    for (size_t i = 0; i < config->screen_count; i++) {
        screen_view_t *view = &config->screens[i];
        free(view->title);
        free(view->icon);
        for (size_t j = 0; j < view->badge_count; j++) {
            screen_badge_config_t *badge = &view->badges[j];
            free(badge->data.entity);
            free(badge->data.name);
        }
        free(view->badges);
        for (size_t j = 0; j < view->card_count; j++) {
            screen_card_config_t *card = &view->cards[j];
            if (card->type == SCREEN_CARD_TYPE_HEADING) {
                free(card->data.heading.heading);
            } else if (card->type == SCREEN_CARD_TYPE_STATISTICS_GRAPH) {
                screen_statistics_graph_data_free(&card->data.statistics_graph);
            } else if (card->type == SCREEN_CARD_TYPE_ENERGY_USAGE_GRAPH) {
                free(card->data.energy_usage_graph.title);
                free(card->data.energy_usage_graph.collection_key);
            } else if (card->type == SCREEN_CARD_TYPE_ENERGY_DATE_SELECTION) {
                free(card->data.energy_date_selection.collection_key);
                free(card->data.energy_date_selection.vertical_opening_direction);
                free(card->data.energy_date_selection.opening_direction);
            } else if (card->type == SCREEN_CARD_TYPE_TILE) {
                screen_tile_card_data_t *tile = &card->data.tile;
                free(tile->entity);
                free(tile->name);
                free(tile->features_position);
                for (size_t k = 0; k < tile->feature_count; k++) {
                    cJSON_Delete(tile->features[k].data);
                }
                free(tile->features);
            } else if (card->type == SCREEN_CARD_TYPE_ENERGY_SOURCES_TABLE) {
                free(card->data.energy_sources_table.title);
                free(card->data.energy_sources_table.collection_key);
            } else if (card->type == SCREEN_CARD_TYPE_ENERGY_DISTRIBUTION) {
                free(card->data.energy_distribution.title);
                free(card->data.energy_distribution.collection_key);
            }
        }
        free(view->cards);
    }
    free(config->screens);
    memset(config, 0, sizeof(*config));
}
