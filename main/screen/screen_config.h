#ifdef __cplusplus
extern "C" {
#endif

#ifndef OPEN_NEXTION_MAIN_SCREEN_SCREEN_CONFIG_H
#define OPEN_NEXTION_MAIN_SCREEN_SCREEN_CONFIG_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include "cJSON.h"
#include "esp_err.h"
#include "screen_schema.h"

typedef enum {
    SCREEN_VIEW_TYPE_SECTIONS,
} screen_view_type_t;

typedef enum {
    SCREEN_BADGE_TYPE_ENTITY,
} screen_badge_type_t;

typedef enum {
    SCREEN_CARD_TYPE_HEADING,
    SCREEN_CARD_TYPE_TILE,
    SCREEN_CARD_TYPE_STATISTICS_GRAPH,
    SCREEN_CARD_TYPE_ENERGY_USAGE_GRAPH,
    SCREEN_CARD_TYPE_ENERGY_SOURCES_TABLE,
    SCREEN_CARD_TYPE_ENERGY_DISTRIBUTION,
    SCREEN_CARD_TYPE_ENERGY_DATE_SELECTION,
} screen_card_type_t;

typedef enum {
    SCREEN_ENERGY_TYPE_GRID = 1U << 0,
    SCREEN_ENERGY_TYPE_SOLAR = 1U << 1,
    SCREEN_ENERGY_TYPE_BATTERY = 1U << 2,
    SCREEN_ENERGY_TYPE_HOME = 1U << 3,
    SCREEN_ENERGY_TYPE_GAS = 1U << 4,
    SCREEN_ENERGY_TYPE_WATER = 1U << 5,
    SCREEN_ENERGY_TYPE_ALL = (1U << 6) - 1U,
} screen_energy_type_mask_t;

typedef enum {
    SCREEN_ACTION_NOTHING,
    SCREEN_ACTION_TOGGLE,
    SCREEN_ACTION_MORE_INFO,
} screen_action_type_t;

typedef enum {
    SCREEN_FEATURE_INVALID = -1,
    SCREEN_FEATURE_LIGHT_BRIGHTNESS,
    SCREEN_FEATURE_LIGHT_COLOR_TEMP,
    SCREEN_FEATURE_LIGHT_EFFECT,
    SCREEN_FEATURE_LIGHT_COLOR_FAVORITES,
    SCREEN_FEATURE_COVER_OPEN_CLOSE,
    SCREEN_FEATURE_COVER_POSITION,
    SCREEN_FEATURE_COVER_FAVORITE_POSITIONS,
    SCREEN_FEATURE_TOGGLE,
    SCREEN_FEATURE_BUTTON,
    SCREEN_FEATURE_TREND_GRAPH,
    SCREEN_FEATURE_CLIMATE_HVAC_MODES,
    SCREEN_FEATURE_CLIMATE_FAN_MODES,
    SCREEN_FEATURE_CLIMATE_PRESET_MODES,
    SCREEN_FEATURE_CLIMATE_SWING_MODES,
    SCREEN_FEATURE_CLIMATE_SWING_HORIZONTAL_MODES,
    SCREEN_FEATURE_CLIMATE_TARGET_TEMPERATURE,
    SCREEN_FEATURE_CLIMATE_TARGET_HUMIDITY,
    SCREEN_FEATURE_FAN_SPEED,
    SCREEN_FEATURE_FAN_PRESET_MODES,
    SCREEN_FEATURE_FAN_DIRECTION,
    SCREEN_FEATURE_FAN_OSCILLATION,
} screen_feature_type_t;

typedef struct {
    screen_action_type_t action;
} screen_action_t;

typedef struct {
    bool has_tap_action;
    bool has_hold_action;
    bool has_icon_tap_action;
    screen_action_t tap_action;
    screen_action_t hold_action;
    screen_action_t icon_tap_action;
} screen_action_config_t;

typedef struct {
    char *entity;
    char *name;
    bool has_action_config;
    screen_action_config_t action_config;
} screen_entity_badge_data_t;

typedef struct {
    screen_badge_type_t type;
    bool has_data;
    screen_entity_badge_data_t data;
} screen_badge_config_t;

typedef struct {
    char *heading;
} screen_heading_card_data_t;

typedef struct {
    screen_feature_type_t type;
    cJSON *data;
} screen_feature_config_t;

typedef struct {
    char *entity;
    char *name;
    bool full_width;
    bool has_action_config;
    screen_action_config_t action_config;
    size_t feature_count;
    screen_feature_config_t *features;
    char *features_position; /**< Parsed default is "bottom"; owned by this tile. */
} screen_tile_card_data_t;

typedef struct {
    size_t entity_count;
    char **entities;
    char *title;
    char *unit;
    char *period;
    char *chart_type;
    size_t stat_type_count;
    char **stat_types;
    bool has_stat_types;
    bool stat_types_single;
    bool has_days_to_show;
    double days_to_show;
    bool has_min_y_axis;
    bool has_max_y_axis;
    double min_y_axis;
    double max_y_axis;
    bool has_fit_y_data;
    bool fit_y_data;
    bool has_logarithmic_scale;
    bool logarithmic_scale;
    bool has_hide_legend;
    bool hide_legend;
    char *extra_json; /**< Unknown or null fields retained for config round trips. */
} screen_statistics_graph_card_data_t;

typedef struct {
    char *title;
    char *collection_key;
    bool combine_sources;
    bool show_legend;
    bool expand_legend;
} screen_energy_usage_graph_card_data_t;

typedef struct {
    char *title;
    uint32_t types_mask;
    bool show_only_totals;
    char *collection_key;
} screen_energy_sources_table_data_t;

typedef struct {
    char *title;
    char *collection_key;
} screen_energy_distribution_data_t;

typedef struct {
    char *collection_key;
    char *vertical_opening_direction;
    char *opening_direction;
} screen_energy_date_selection_card_data_t;

typedef struct {
    screen_card_type_t type;
    union {
        screen_heading_card_data_t heading;
        screen_tile_card_data_t tile;
        screen_statistics_graph_card_data_t statistics_graph;
        screen_energy_usage_graph_card_data_t energy_usage_graph;
        screen_energy_sources_table_data_t energy_sources_table;
        screen_energy_distribution_data_t energy_distribution;
        screen_energy_date_selection_card_data_t energy_date_selection;
    } data;
} screen_card_config_t;

typedef struct {
    int32_t index;
    char *title;
    char *icon;
    screen_view_type_t type;
    /** Reserved for configuration compatibility; runtime layout ignores it. */
    size_t columns;
    size_t badge_count;
    screen_badge_config_t *badges;
    size_t card_count;
    screen_card_config_t *cards;
} screen_view_t;

typedef struct {
    size_t screen_count;
    screen_view_t *screens;
} screen_config_t;

esp_err_t screen_parse_config(const cJSON *json, screen_config_t *out_config);
cJSON *screen_config_to_json(const screen_config_t *config);
void screen_free_config(screen_config_t *config);
esp_err_t screen_statistics_graph_data_clone(
    screen_statistics_graph_card_data_t *dest,
    const screen_statistics_graph_card_data_t *source);
void screen_statistics_graph_data_free(screen_statistics_graph_card_data_t *data);

#endif // OPEN_NEXTION_MAIN_SCREEN_SCREEN_CONFIG_H

#ifdef __cplusplus
}
#endif
