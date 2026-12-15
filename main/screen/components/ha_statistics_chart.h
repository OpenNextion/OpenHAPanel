#ifndef OPEN_NEXTION_HA_STATISTICS_CHART_H
#define OPEN_NEXTION_HA_STATISTICS_CHART_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <time.h>

#include "lvgl.h"

#define HA_STAT_CHART_WIDTH_PORTRAIT 280
#define HA_STAT_CHART_WIDTH_LANDSCAPE 440
#define HA_STAT_CHART_HEIGHT_PORTRAIT 202
#define HA_STAT_CHART_HEIGHT_LANDSCAPE 164

typedef struct {
    int64_t start_ms;
    int64_t end_ms;
    double stat_change, stat_state, stat_sum, stat_min, stat_max, stat_mean;
    bool has_stat_change, has_stat_state, has_stat_sum;
    bool has_stat_min, has_stat_max, has_stat_mean;
} ha_statistics_bucket_t;

typedef enum {
    HA_STAT_CHART_LINE,
    HA_STAT_CHART_LINE_STACK,
    HA_STAT_CHART_BAR,
    HA_STAT_CHART_BAR_STACK,
} ha_stat_chart_type_t;

typedef enum {
    HA_STAT_CHANGE = 1u << 0,
    HA_STAT_STATE  = 1u << 1,
    HA_STAT_SUM    = 1u << 2,
    HA_STAT_MIN    = 1u << 3,
    HA_STAT_MAX    = 1u << 4,
    HA_STAT_MEAN   = 1u << 5,
} ha_stat_type_t;

#define HA_STAT_ALL_TYPES ((uint32_t)0x3f)

typedef struct {
    const char *id;
    const char *name;
    lv_color_t color;
    const ha_statistics_bucket_t *points;
    size_t point_count;
    bool has_current_state;
    double current_state;
    bool has_display_precision;
    uint8_t display_precision;
    bool integer_step_and_state;
} ha_statistics_chart_entity_t;

/* Returns true when the toggle scheduled a redraw of the chart. */
typedef bool (*ha_statistics_legend_toggle_cb_t)(void *user_data,
                                                 size_t entity_index,
                                                 uint32_t stat_type,
                                                 uint32_t available_mask,
                                                 bool solo);

typedef struct {
    const char *title;
    const char *unit;
    const char *period; /* 5minute, hour, day, week, month, year */
    const ha_statistics_chart_entity_t *entities;
    size_t entity_count;
    ha_stat_chart_type_t chart_type;
    uint32_t stat_types; /* HA_STAT_* bits, zero means the frontend default */
    const uint32_t *stat_type_order; /* preserves stat_types array order for stacks */
    size_t stat_type_count;
    time_t start_time; /* zero: first plotted sample */
    time_t end_time;   /* zero: current time */
    int64_t statistics_end_ms; /* shared latest statistics start; zero: end_time */
    bool has_min_y_axis;
    bool has_max_y_axis;
    double min_y_axis;
    double max_y_axis;
    bool fit_y_data;
    bool logarithmic_scale;
    bool hide_legend;
    const char *empty_text; /* Draw an empty plot with axes but no Y scale or bars. */
    bool raw_mode; /* Each entity is an already-computed energy bar series. */
    bool expand_legend;
    bool show_all_legend; /* Show every row without More/Less controls. */
    uint32_t hidden_entity_mask;
    uint32_t hidden_stat_type_mask;
    ha_statistics_legend_toggle_cb_t legend_toggle;
    void *legend_user_data;
    int64_t bar_view_end_ms; /* zero: newest */
} ha_statistics_chart_config_t;

/* Copies all data needed for drawing and tooltip display. */
lv_obj_t *ha_statistics_chart_create(lv_obj_t *parent,
                                     const ha_statistics_chart_config_t *config);

/* Refresh colors cached on chart children after a screen theme change. */
void ha_statistics_chart_apply_theme(lv_obj_t *chart_root);

/* Pixels removed when halving the free space below the X-axis labels. */
int32_t ha_statistics_chart_legend_gap_reduction(void);

/* Returns zero when the chart follows the newest data. */
int64_t ha_statistics_chart_bar_view_end_ms(const lv_obj_t *chart_root);

/* Preserve the user's legend choice when a card rebuilds its chart. */
bool ha_statistics_chart_legend_expanded(const lv_obj_t *chart_root);

#endif
