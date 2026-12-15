#include "ha_statistics_chart.h"
#include "system_status_bar.h"
#include "ha_ui_font.h"
#include "assets/ha_ui_assets.h"
#include "assets/mdi_symbol_def.h"
#include "ui_i18n.h"
#include "i18n.h"
#include "sys_time_api.h"
#include "bsp_lcd.h"
#include "entity_handlers/light/components/light_detail_theme.h"
#include "esp_heap_caps.h"
#include "esp_log.h"

#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define STAT_MAX_ENTITIES 24
#define STAT_MAX_SERIES (STAT_MAX_ENTITIES * 6)
#define STAT_LOG_MAX_TICKS 7
#define STAT_MAX_TICKS 102 /* web-ui: endpoints plus up to 100 inner ticks */
#define STAT_MAX_X_TICKS 12
#define STAT_LINE_BATCH_POINTS 256
#define STAT_FILL_BATCH_COLUMNS 80
#define STAT_BAR_VISIBLE_GROUPS_LANDSCAPE 8
#define STAT_BAR_VISIBLE_GROUPS_PORTRAIT 5
#define STAT_TOOLTIP_ROW_HEIGHT 22
#define STAT_TOOLTIP_LABEL_HEIGHT 18
#define STAT_TOOLTIP_MAX_HEIGHT 200
#define STAT_TOOLTIP_DRAG_THRESHOLD 8
#define STAT_TITLE_LEFT 10
/* Fixed positions for the 16 px title and 14 px unit labels. */
#define STAT_TITLE_LABEL_Y (-1)
#define STAT_UNIT_LABEL_Y_WITH_TITLE 17
#define STAT_UNIT_LABEL_Y_NO_TITLE (-2)
#define STAT_PLOT_TOP_WITH_HEADER 35
#define STAT_PLOT_TOP_UNIT_ONLY 16
#define STAT_PLOT_TOP_TITLE_ONLY 22
#define STAT_PLOT_TOP_NO_HEADER 15
#define STAT_LEGEND_ROW_HEIGHT 24
#define STAT_LEGEND_MIN_HIT_WIDTH 88
#define STAT_LEGEND_MAX_ROWS 3
#define STAT_LEGEND_SIDE_PADDING 12
#define STAT_LEGEND_ITEM_GAP 8
#define STAT_LEGEND_CONTROL_PADDING 10
#define STAT_LEGEND_CONTROL_ICON_WIDTH 14
#define STAT_LEGEND_CONTROL_ICON_GAP 4
#define STAT_LEGEND_PENDING_TEXT_COLOR 0x0177FD

static const char *TAG = "statistics_chart";

typedef struct {
    int64_t x;
    double y;
    double base;
    bool valid;
} stat_sample_t;

typedef struct stat_vector_node stat_vector_node_t;
typedef struct stat_line_work stat_line_work_t;

typedef struct {
    stat_sample_t *samples;
    size_t count;
    size_t capacity;
    size_t entity;
    uint32_t type;
    lv_color_t color;
    bool band_top;
    bool band_bottom;
    bool hidden;
    lv_opa_t line_opa;
    stat_vector_node_t *vector_nodes;
    size_t vector_count;
    size_t vector_capacity;
} stat_series_t;

typedef struct {
    uint8_t entity_index;
    uint32_t stat_type; /* zero: toggle the whole entity */
    size_t series_index;
    bool suppress_click;
    lv_obj_t *label;
} stat_legend_item_t;

typedef struct {
    lv_obj_t *plot;
    lv_obj_t *scroll_extent;
    lv_obj_t *unit_label;
    lv_obj_t *empty_label;
    lv_obj_t *x_labels[STAT_MAX_X_TICKS];
    char period[12];
    int64_t full_x_min;
    int64_t full_x_max;
    int64_t visible_span;
    int64_t *bar_times;
    int64_t *bar_starts;
    int64_t *bar_ends;
    size_t bar_time_count;
    size_t bar_visible_groups;
    double x_tick_bar_positions[STAT_MAX_X_TICKS];
    int32_t bar_stride_px;
    double bar_anchor_index;
    int32_t bar_right_padding_px;
    int32_t bar_scroll_max;
    int32_t plot_left;
    int32_t plot_top;
    int32_t plot_bottom;
    bool updating_y_axis;
    int32_t tooltip_anchor_y;
    stat_line_work_t *line_work;
    stat_series_t *series;
    size_t series_count;
    size_t entity_count;
    char *entity_names[STAT_MAX_ENTITIES];
    bool entity_has_precision[STAT_MAX_ENTITIES];
    uint8_t entity_precision[STAT_MAX_ENTITIES];
    bool entity_integer_step[STAT_MAX_ENTITIES];
    char *unit;
    lv_obj_t *tooltip;
    lv_obj_t *tooltip_indicator;
    lv_point_precise_t tooltip_indicator_points[2];
    lv_indev_t *tooltip_indev;
    lv_area_t tooltip_plot_area;
    lv_point_t tooltip_press_point;
    bool tooltip_plot_pressed;
    stat_legend_item_t legend_items[STAT_MAX_SERIES];
    size_t legend_count;
    lv_obj_t *legend_rows[STAT_MAX_SERIES];
    int32_t legend_widths[STAT_MAX_SERIES];
    lv_obj_t *legend_more;
    lv_obj_t *legend_less;
    lv_obj_t *root;
    int32_t legend_start;
    bool legend_expanded;
    bool show_all_legend;
    uint32_t hidden_entity_mask;
    uint32_t hidden_stat_type_mask;
    ha_statistics_legend_toggle_cb_t legend_toggle;
    void *legend_user_data;
    ha_stat_chart_type_t chart_type;
    int64_t x_min;
    int64_t x_max;
    double y_min;
    double y_max;
    double y_ticks[STAT_MAX_TICKS];
    size_t y_tick_count;
    lv_obj_t *y_labels[STAT_MAX_TICKS];
    int y_digits;
    bool has_min_y_axis;
    bool has_max_y_axis;
    bool below_y_axis_minimum;
    bool all_series_hidden;
    double min_y_axis;
    double max_y_axis;
    size_t y_window_first;
    size_t y_window_last;
    bool y_window_valid;
    bool logarithmic;
    bool raw_mode;
    bool empty_mode;
    bool center_bars;
    int64_t x_ticks[STAT_MAX_X_TICKS];
    int64_t x_tick_label_times[STAT_MAX_X_TICKS];
    bool x_tick_visible[STAT_MAX_X_TICKS];
    size_t x_tick_count;
} stat_chart_t;

static const uint32_t stat_type_order[] = {
    HA_STAT_CHANGE, HA_STAT_STATE, HA_STAT_SUM,
    HA_STAT_MIN, HA_STAT_MAX, HA_STAT_MEAN,
};

static bool stat_is_line(ha_stat_chart_type_t type)
{
    return type == HA_STAT_CHART_LINE || type == HA_STAT_CHART_LINE_STACK;
}

static bool stat_is_stacked(ha_stat_chart_type_t type)
{
    return type == HA_STAT_CHART_LINE_STACK || type == HA_STAT_CHART_BAR_STACK;
}

int32_t ha_statistics_chart_legend_gap_reduction(void)
{
    /* X-axis labels begin four pixels below the plot. Halve only the empty
     * space after their text, leaving the labels clear of the legend. */
    int32_t reserved = bsp_lcd_is_landscape() ? 33 : 32;
    int32_t empty = reserved - 4 -
                    lv_font_get_line_height(ha_ui_font_regular(12));
    return empty > 0 ? (empty + 1) / 2 : 0;
}

static void stat_header_layout(bool has_title, bool has_unit,
                               int32_t *title_y, int32_t *unit_y,
                               int32_t *plot_top)
{
    *title_y = STAT_TITLE_LABEL_Y;
    *unit_y = has_title ? STAT_UNIT_LABEL_Y_WITH_TITLE :
                          STAT_UNIT_LABEL_Y_NO_TITLE;
    *plot_top = has_title && has_unit ? STAT_PLOT_TOP_WITH_HEADER :
                has_unit ? STAT_PLOT_TOP_UNIT_ONLY :
                has_title ? STAT_PLOT_TOP_TITLE_ONLY :
                            STAT_PLOT_TOP_NO_HEADER;
}

static bool stat_point_value(const ha_statistics_bucket_t *p, uint32_t type,
                             double *value)
{
    switch (type) {
    case HA_STAT_CHANGE: *value = p->stat_change; return p->has_stat_change;
    case HA_STAT_STATE:  *value = p->stat_state; return p->has_stat_state;
    case HA_STAT_SUM:    *value = p->stat_sum; return p->has_stat_sum;
    case HA_STAT_MIN:    *value = p->stat_min; return p->has_stat_min;
    case HA_STAT_MAX:    *value = p->stat_max; return p->has_stat_max;
    case HA_STAT_MEAN:   *value = p->stat_mean; return p->has_stat_mean;
    default: return false;
    }
}

static bool stat_push(stat_series_t *series, int64_t x, double y, bool valid)
{
    if (series->count == series->capacity) {
        size_t next = series->capacity ? series->capacity * 2 : 16;
        if (next < series->capacity || next > SIZE_MAX / sizeof(stat_sample_t))
            return false;
        stat_sample_t *grown = heap_caps_realloc(series->samples,
            next * sizeof(*grown), MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
        if (!grown) return false;
        series->samples = grown;
        series->capacity = next;
    }
    series->samples[series->count++] = (stat_sample_t){
        .x = x, .y = y, .valid = valid && isfinite(y),
    };
    return true;
}

static void stat_tooltip_indev_pressed_cb(lv_event_t *event);

static void stat_tooltip_hide(stat_chart_t *chart)
{
    if (!chart || !chart->tooltip) return;
    lv_obj_add_flag(chart->tooltip, LV_OBJ_FLAG_HIDDEN);
    if (chart->tooltip_indicator)
        lv_obj_add_flag(chart->tooltip_indicator, LV_OBJ_FLAG_HIDDEN);
}

static void stat_tooltip_delete_cb(lv_event_t *event)
{
    stat_chart_t *chart = lv_event_get_user_data(event);
    if (chart) chart->tooltip = NULL;
}

static void stat_free(stat_chart_t *chart)
{
    if (!chart) return;
    if (chart->tooltip) lv_obj_delete(chart->tooltip);
    if (chart->tooltip_indev)
        lv_indev_remove_event_cb_with_user_data(chart->tooltip_indev,
            stat_tooltip_indev_pressed_cb, chart);
    for (size_t i = 0; i < STAT_MAX_ENTITIES; i++)
        free(chart->entity_names[i]);
    free(chart->unit);
    heap_caps_free(chart->line_work);
    heap_caps_free(chart->bar_times);
    heap_caps_free(chart->bar_starts);
    heap_caps_free(chart->bar_ends);
    for (size_t i = 0; i < chart->series_count; i++) {
        heap_caps_free(chart->series[i].samples);
        heap_caps_free(chart->series[i].vector_nodes);
    }
    heap_caps_free(chart->series);
    free(chart);
}

static void stat_delete_cb(lv_event_t *event)
{
    stat_free(lv_event_get_user_data(event));
}

static void stat_legend_toggle_cb(lv_event_t *event)
{
    lv_obj_t *row = lv_event_get_target(event);
    stat_chart_t *chart = lv_obj_get_user_data(lv_obj_get_parent(row));
    stat_legend_item_t *item = lv_event_get_user_data(event);
    if (!chart || !item || !chart->legend_toggle) return;
    const lv_event_code_t code = lv_event_get_code(event);
    if (code == LV_EVENT_RELEASED) return;
    if (code != LV_EVENT_CLICKED && code != LV_EVENT_LONG_PRESSED) return;
    if (code == LV_EVENT_CLICKED && item->suppress_click) return;
    uint32_t available = 0;
    for (size_t i = 0; i < chart->legend_count; i++) {
        const stat_legend_item_t *other = &chart->legend_items[i];
        available |= other->stat_type ? other->stat_type :
            1u << other->entity_index;
    }
    if (code == LV_EVENT_LONG_PRESSED) item->suppress_click = true;
    if (chart->legend_toggle(chart->legend_user_data, item->entity_index,
                             item->stat_type, available,
                             code == LV_EVENT_LONG_PRESSED) && item->label) {
        /* The rebuild recreates the row with the normal legend color. */
        lv_obj_set_style_text_color(item->label,
            lv_color_hex(STAT_LEGEND_PENDING_TEXT_COLOR), 0);
    }
}

/* Keep duplicate timestamps: the gap marker and the prior segment's endpoint
 * occupy separate slots in the frontend's alignStackedLines algorithm. */
static bool stat_align_lines(stat_chart_t *chart)
{
    if (chart->series_count < 2) return true;
    stat_series_t *aligned = heap_caps_calloc(chart->series_count,
        sizeof(*aligned), MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
    size_t *cursor = calloc(chart->series_count, sizeof(*cursor));
    if (!aligned || !cursor) { heap_caps_free(aligned); free(cursor); return false; }
    bool ok = true;
    for (;;) {
        int64_t x = INT64_MAX;
        for (size_t i = 0; i < chart->series_count; i++) {
            const stat_series_t *s = &chart->series[i];
            if (cursor[i] < s->count && s->samples[cursor[i]].x < x)
                x = s->samples[cursor[i]].x;
        }
        if (x == INT64_MAX) break;
        size_t slots = 1;
        for (size_t i = 0; i < chart->series_count; i++) {
            size_t count = 0;
            const stat_series_t *s = &chart->series[i];
            while (cursor[i] + count < s->count &&
                   s->samples[cursor[i] + count].x == x) count++;
            if (count > slots) slots = count;
        }
        for (size_t i = 0; i < chart->series_count && ok; i++) {
            const stat_series_t *s = &chart->series[i];
            size_t count = 0;
            while (cursor[i] + count < s->count &&
                   s->samples[cursor[i] + count].x == x) count++;
            for (size_t slot = 0; slot < slots && ok; slot++) {
                const stat_sample_t *source = count
                    ? &s->samples[cursor[i] + (slot < count ? slot : count - 1)]
                    : NULL;
                ok = stat_push(&aligned[i], x, source ? source->y : 0,
                               source && source->valid);
            }
            cursor[i] += count;
        }
        if (!ok) break;
    }
    if (ok) {
        for (size_t i = 0; i < chart->series_count; i++) {
            heap_caps_free(chart->series[i].samples);
            chart->series[i].samples = aligned[i].samples;
            chart->series[i].count = aligned[i].count;
            chart->series[i].capacity = aligned[i].capacity;
        }
    } else {
        for (size_t i = 0; i < chart->series_count; i++)
            heap_caps_free(aligned[i].samples);
    }
    heap_caps_free(aligned);
    free(cursor);
    return ok;
}

static bool stat_transform_entity(stat_chart_t *chart,
                                  const ha_statistics_chart_entity_t *entity,
                                  size_t entity_index, uint32_t requested,
                                  const uint32_t *requested_order,
                                  size_t requested_count,
                                  int64_t statistics_end_ms, int64_t now_ms,
                                  bool hide_legend)
{
    bool has[6] = {0};
    for (size_t p = 0; p < entity->point_count; p++) {
        for (size_t t = 0; t < 6; t++) {
            double value = 0;
            if ((requested & stat_type_order[t]) &&
                stat_point_value(&entity->points[p], stat_type_order[t], &value))
                has[t] = true;
        }
    }
    const bool bands = !stat_is_stacked(chart->chart_type) &&
        ((int)has[3] + (int)has[4] + (int)has[5] > 1);
    const uint32_t bottom = has[3] ? HA_STAT_MIN : HA_STAT_MEAN;
    const uint32_t top = has[4] ? HA_STAT_MAX : HA_STAT_MEAN;
    size_t begin = chart->series_count;
    uint32_t draw_order[6];
    size_t draw_count = 0;
    /* ECharts keeps the configured order except for a min/max band, where
     * min moves first and max last. Include duplicates as the frontend does. */
    for (size_t pass = 0; pass < (bands ? 3u : 1u); pass++) {
        for (size_t i = 0; i < requested_count && draw_count < 6; i++) {
            uint32_t type = requested_order[i];
            if (bands && ((pass == 0 && type != HA_STAT_MIN) ||
                          (pass == 1 && (type == HA_STAT_MIN ||
                                         type == HA_STAT_MAX)) ||
                          (pass == 2 && type != HA_STAT_MAX))) continue;
            for (size_t t = 0; t < 6; t++) {
                if (stat_type_order[t] == type && has[t]) {
                    draw_order[draw_count++] = type;
                    break;
                }
            }
        }
    }
    for (size_t pass = 0; pass < draw_count; pass++) {
        size_t t = 0;
        while (t < 6 && stat_type_order[t] != draw_order[pass]) t++;
        if (t == 6) continue;
        if (chart->series_count >= STAT_MAX_SERIES) return false;
        stat_series_t *s = &chart->series[chart->series_count++];
        bool muted = (bands && has[3] && has[4] && has[5] &&
                      (stat_type_order[t] == bottom ||
                       stat_type_order[t] == top)) ||
                     (has[1] && (stat_type_order[t] == HA_STAT_CHANGE ||
                                 stat_type_order[t] == HA_STAT_SUM));
        *s = (stat_series_t){
            .entity = entity_index, .type = stat_type_order[t],
            .color = entity->color,
            .band_bottom = bands && stat_type_order[t] == bottom,
            .band_top = bands && stat_type_order[t] == top,
            .hidden = ((chart->hidden_entity_mask >> entity_index) & 1u) != 0,
            .line_opa = muted ? (hide_legend ? LV_OPA_TRANSP : 127)
                              : LV_OPA_COVER,
        };
    }
    int64_t previous_start = INT64_MIN;
    int64_t previous_end = 0;
    double first_sum = 0;
    bool have_first_sum = false;
    for (size_t p = 0; p < entity->point_count; p++) {
        const ha_statistics_bucket_t *point = &entity->points[p];
        int64_t start = point->start_ms;
        int64_t end = point->end_ms;
        int64_t raw_end = end;
        if (start == previous_start) continue;
        previous_start = start;
        if (start > statistics_end_ms) continue;
        if (end > statistics_end_ms) end = statistics_end_ms;
        bool gap = stat_is_line(chart->chart_type) && previous_end &&
                   previous_end != start;
        for (size_t i = begin; i < chart->series_count; i++) {
            stat_series_t *s = &chart->series[i];
            double value = 0;
            bool valid = stat_point_value(point, s->type, &value);
            if (s->type == HA_STAT_SUM) {
                if (!have_first_sum) {
                    if (valid) {
                        first_sum = value;
                        have_first_sum = true;
                    }
                    value = 0;
                } else {
                    value = (valid ? value : 0) - first_sum;
                }
                valid = true;
            }
            if (s->band_top) {
                double lower = 0, upper = 0;
                stat_point_value(point, bottom, &lower);
                stat_point_value(point, top, &upper);
                value = lower + fabs(upper - lower);
                valid = true;
            }
            if (gap) {
                stat_sample_t *last = s->count ? &s->samples[s->count - 1] : NULL;
                if (!stat_push(s, previous_end, last ? last->y : 0,
                               last && last->valid) ||
                    !stat_push(s, previous_end, 0, false)) return false;
            }
            int64_t x = !stat_is_line(chart->chart_type) && chart->center_bars
                        ? (start + raw_end) / 2 : start;
            if (!stat_is_line(chart->chart_type) && x >= now_ms)
                x = now_ms - 1;
            if (!stat_push(s, x, value, valid)) return false;
        }
        previous_end = end;
    }
    if (stat_is_line(chart->chart_type) && previous_end) {
        for (size_t i = begin; i < chart->series_count; i++) {
            stat_series_t *s = &chart->series[i];
            stat_sample_t *last = s->count ? &s->samples[s->count - 1] : NULL;
            if (last && !stat_push(s, previous_end, last->y, last->valid))
                return false;
        }
    }
    /* HA adds a replaceable current-state endpoint after the recorder rows.
     * Cumulative sum/change values have no direct state equivalent. */
    if (entity->has_current_state && !stat_is_stacked(chart->chart_type)) {
        for (size_t i = begin; i < chart->series_count; i++) {
            stat_series_t *s = &chart->series[i];
            if (s->type == HA_STAT_SUM || s->type == HA_STAT_CHANGE) continue;
            if (!stat_push(s, now_ms, entity->current_state, true)) return false;
        }
    }
    return true;
}

static int stat_sample_cmp(const void *a, const void *b)
{
    const int64_t x = ((const stat_sample_t *)a)->x;
    const int64_t y = ((const stat_sample_t *)b)->x;
    return (x > y) - (x < y);
}

static bool stat_align_bars(stat_chart_t *chart)
{
    size_t total = 0;
    for (size_t i = 0; i < chart->series_count; i++) {
        if (chart->series[i].count > SIZE_MAX / sizeof(stat_sample_t) - total)
            return false;
        total += chart->series[i].count;
    }
    if (!total) return true;
    stat_sample_t *buckets = heap_caps_malloc(total * sizeof(*buckets),
        MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
    if (!buckets) return false;
    size_t used = 0;
    for (size_t i = 0; i < chart->series_count; i++) {
        const stat_series_t *s = &chart->series[i];
        for (size_t j = 0; j < s->count; j++) buckets[used++] = s->samples[j];
    }
    qsort(buckets, used, sizeof(*buckets), stat_sample_cmp);
    size_t unique = 0;
    for (size_t j = 0; j < used; j++) {
        if (!unique || buckets[j].x != buckets[unique - 1].x)
            buckets[unique++] = buckets[j];
    }
    bool ok = true;
    for (size_t i = 0; i < chart->series_count && ok; i++) {
        stat_series_t *s = &chart->series[i];
        stat_series_t aligned = {0};
        size_t cursor = 0;
        int64_t last_x = s->count ? s->samples[s->count - 1].x : INT64_MIN;
        for (size_t j = 0; j < unique && ok; j++) {
            while (cursor < s->count && s->samples[cursor].x < buckets[j].x)
                cursor++;
            const bool found = cursor < s->count &&
                               s->samples[cursor].x == buckets[j].x;
            ok = stat_push(&aligned, buckets[j].x,
                           found ? s->samples[cursor].y : 0,
                           found || buckets[j].x <= last_x);
            if (found) cursor++;
        }
        if (ok) {
            heap_caps_free(s->samples);
            s->samples = aligned.samples;
            s->count = aligned.count;
            s->capacity = aligned.capacity;
        } else heap_caps_free(aligned.samples);
    }
    heap_caps_free(buckets);
    return ok;
}

static double stat_nice(double value)
{
    if (!isfinite(value) || value <= 0) return 1;
    double power = pow(10, floor(log10(value)));
    double scaled = value / power;
    double digit = scaled < 1.5 ? 1 : scaled < 2.5 ? 2 :
                   scaled < 4 ? 3 : scaled < 7 ? 5 : 10;
    return digit * power;
}

static int stat_axis_month_days(int year, int month)
{
    static const int days[] = {31, 28, 31, 30, 31, 30,
                               31, 31, 30, 31, 30, 31};
    return days[month - 1] + (month == 2 && year % 4 == 0 &&
           (year % 100 != 0 || year % 400 == 0));
}

static time_t stat_axis_wall_to_utc(int64_t wall, time_t reference)
{
    return sys_time_local_wall_to_utc_near((time_t)wall, reference);
}

static void stat_format_time(char *output, size_t size, int64_t epoch_ms,
                             int64_t span_ms, const char *period,
                             bool raw_mode);

/* First day of the week follows the locale rule: Sunday-first for
 * en/ko/pt-BR, Monday-first for every other supported language. */
static bool stat_week_starts_sunday(void)
{
    const char *locale = i18n_get_locale();
    return locale != NULL &&
           (strcmp(locale, "en") == 0 ||
            strcmp(locale, "ko") == 0 ||
            strcmp(locale, "pt-BR") == 0);
}

/* Energy usage graph axis: the label density follows the displayed range.
 * hour: 1 day -> every 6 hours, 2 days -> every day.
 * day:  3-7 days -> every day, 8-16 days -> every 4 days, else every 7 days.
 * week: every 14 days.
 * month: < 180 days -> every month, >= 180 days -> every 2 months,
 *        >= 365 days -> every 6 months.
 * year: every year.
 * Labels count back from the last included local date; dates before the
 * range start are dropped (a partial leading bucket is labeled at its start). */
static void stat_energy_time_ticks(stat_chart_t *chart, const char *period)
{
    const int64_t hour = 3600000LL;
    const int64_t day = 86400000LL;
    const int64_t start = chart->x_min, end = chart->x_max;
    if (end <= start) return;
    const int64_t span = end - start;
    /* x_max is exclusive for energy ranges. Anchor calendar ticks to the
     * final included millisecond so a range ending at midnight still gets a
     * label for its last selected day. */
    time_t end_utc = (time_t)((end - 1) / 1000);
    time_t wall_end = end_utc + sys_time_get_utc_offset_at(end_utc);
    struct tm last;
    if (!gmtime_r(&wall_end, &last)) return;
    const int64_t day_start = (int64_t)wall_end -
        (last.tm_hour * 3600 + last.tm_min * 60 + last.tm_sec);
    int64_t reversed[STAT_MAX_X_TICKS];
    size_t count = 0;

    if (strcmp(period, "month") == 0 || strcmp(period, "year") == 0) {
        const bool yearly = strcmp(period, "year") == 0;
        const int step = yearly ? 12 :
            (span >= 365 * day - hour ? 6 : span >= 180 * day - hour ? 2 : 1);
        int year = last.tm_year + 1900;
        int month = last.tm_mon + 1;
        int64_t wall = day_start - (int64_t)(last.tm_mday - 1) * 86400;
        if (yearly) {
            for (int m = month - 1; m >= 1; m--)
                wall -= (int64_t)stat_axis_month_days(year, m) * 86400;
            month = 1;
        }
        /* The range end is exclusive: keep the last boundary inside it. */
        if ((int64_t)stat_axis_wall_to_utc(wall, end_utc) * 1000 >= end) {
            for (int n = 0; n < (yearly ? 12 : 1); n++) {
                if (--month == 0) { month = 12; year--; }
                wall -= (int64_t)stat_axis_month_days(year, month) * 86400;
            }
        }
        for (int guard = 0; guard < 1000 && count < STAT_MAX_X_TICKS; guard++) {
            int64_t stamp =
                (int64_t)stat_axis_wall_to_utc(wall, end_utc) * 1000;
            if (stamp < start) {
                break;
            }
            reversed[count++] = stamp;
            for (int n = 0; n < step; n++) {
                if (--month == 0) { month = 12; year--; }
                wall -= (int64_t)stat_axis_month_days(year, month) * 86400;
            }
        }
    } else {
        int64_t step = day;
        if (strcmp(period, "hour") == 0)
            step = span <= day + hour ? 6 * hour : day;
        else if (strcmp(period, "week") == 0)
            step = 14 * day;
        else if (span > 16 * day + hour)
            step = 7 * day;
        else if (span > 7 * day + hour)
            step = 4 * day;

        int64_t wall = day_start;
        if (strcmp(period, "week") == 0) {
            /* Anchor weekly ticks to the first day of the week containing
             * the last selected day, matching the weekly bar buckets. */
            const int week_offset = stat_week_starts_sunday()
                ? last.tm_wday : (last.tm_wday + 6) % 7;
            wall -= (int64_t)week_offset * 86400;
        }
        if (step < day)
            wall += ((int64_t)wall_end - day_start) / (step / 1000) * (step / 1000);
        if ((int64_t)stat_axis_wall_to_utc(wall, end_utc) * 1000 >= end)
            wall -= step < day ? step / 1000 : 86400;
        for (int guard = 0; guard < 1000 && count < STAT_MAX_X_TICKS; guard++) {
            int64_t stamp =
                (int64_t)stat_axis_wall_to_utc(wall, end_utc) * 1000;
            if (stamp < start) break;
            reversed[count++] = stamp;
            wall -= step / 1000;
        }
    }

    for (size_t i = 0; i < count; i++)
        chart->x_ticks[chart->x_tick_count++] = reversed[count - 1 - i];
}

static bool stat_energy_local_day_bounds(int64_t time_ms,
                                         int64_t *start_ms,
                                         int64_t *end_ms)
{
    time_t utc = (time_t)(time_ms / 1000);
    time_t wall = utc + sys_time_get_utc_offset_at(utc);
    struct tm local;
    if (!gmtime_r(&wall, &local) || local.tm_hour || local.tm_min ||
        local.tm_sec) return false;
    int64_t midnight = (int64_t)wall -
        (local.tm_hour * 3600 + local.tm_min * 60 + local.tm_sec);
    time_t day_start = stat_axis_wall_to_utc(midnight, utc);
    time_t day_end = stat_axis_wall_to_utc(midnight + 86400,
                                          day_start + 86400);
    if (day_end <= day_start) return false;
    *start_ms = (int64_t)day_start * 1000;
    *end_ms = (int64_t)day_end * 1000;
    return true;
}

/* Keep the date represented by each tick, while placing its gridline and
 * label at the center of the matching energy bucket. On multi-day hourly
 * charts, midnight ticks represent all hourly bars in that local day. */
static void stat_center_energy_time_ticks(stat_chart_t *chart,
                                          const char *period)
{
    for (size_t tick_index = 0; tick_index < chart->x_tick_count;
         tick_index++) {
        const int64_t label_time = chart->x_ticks[tick_index];
        chart->x_tick_label_times[tick_index] = label_time;
        chart->x_tick_bar_positions[tick_index] = -1.0;
        int64_t match_start = label_time, match_end = label_time;
        bool day_group = strcmp(period, "hour") == 0 &&
            chart->x_max - chart->x_min > 25LL * 3600000 &&
            stat_energy_local_day_bounds(label_time, &match_start,
                                         &match_end);
        int64_t first = INT64_MAX, last = INT64_MIN;
        size_t first_bar = SIZE_MAX, last_bar = SIZE_MAX;
        bool found = false;
        for (size_t bar_index = 0; bar_index < chart->bar_time_count;
             bar_index++) {
            int64_t bar_start = chart->bar_starts[bar_index];
            int64_t bar_end = chart->bar_ends[bar_index];
            if (bar_start <= 0) bar_start = chart->bar_times[bar_index];
            if (bar_end <= bar_start) bar_end = bar_start + 1;
            if (day_group) {
                if (bar_start >= match_end || bar_end <= match_start)
                    continue;
            } else if (label_time < bar_start || label_time >= bar_end) {
                continue;
            }
            if (bar_start < chart->x_min) bar_start = chart->x_min;
            if (bar_end > chart->x_max) bar_end = chart->x_max;
            if (bar_end <= bar_start) continue;
            if (!day_group) {
                first = bar_start;
                last = bar_end;
                first_bar = last_bar = bar_index;
                found = true;
                break;
            }
            if (bar_start < first) first = bar_start;
            if (bar_end > last) last = bar_end;
            if (first_bar == SIZE_MAX) first_bar = bar_index;
            last_bar = bar_index;
            found = true;
        }
        if (found) {
            chart->x_ticks[tick_index] = first + (last - first) / 2;
            chart->x_tick_bar_positions[tick_index] =
                ((double)first_bar + (double)last_bar) / 2.0;
        }
    }
}

/* Port of web-ui statisticsTimeAxis.computeStatisticsTimeTicks(). */
static void stat_time_ticks(stat_chart_t *chart, const char *period)
{
    chart->x_tick_count = 0;
    if (chart->raw_mode && period) {
        stat_energy_time_ticks(chart, period);
        if (!chart->x_tick_count)
            chart->x_ticks[chart->x_tick_count++] = chart->x_min;
        stat_center_energy_time_ticks(chart, period);
        return;
    }
    const int64_t day = 86400000LL;
    const int64_t start = chart->x_min, end = chart->x_max;
    if (end < start) return;
    int32_t plot_width = chart->plot ? lv_obj_get_width(chart->plot) :
        (bsp_lcd_is_landscape() ? HA_STAT_CHART_WIDTH_LANDSCAPE - 60 :
                                   HA_STAT_CHART_WIDTH_PORTRAIT - 60);
    int budget = plot_width / (12 * 5 + 12) + 1;
    if (budget < 2) budget = 2;
    if (budget > 12) budget = 12;
    int intervals = budget - 1;
    int64_t span = end - start;
    time_t start_utc = (time_t)(start / 1000);
    time_t wall_start = start_utc + sys_time_get_utc_offset_at(start_utc);
    time_t end_utc = (time_t)(end / 1000);
    time_t wall_end = end_utc + sys_time_get_utc_offset_at(end_utc);
    struct tm first, last;
    if (!gmtime_r(&wall_start, &first) || !gmtime_r(&wall_end, &last)) return;
    int64_t wall = (int64_t)wall_start -
        first.tm_hour * 3600 - first.tm_min * 60 - first.tm_sec;
    bool monthly = (period && strcmp(period, "month") == 0) ||
                   span >= 88 * day;
    if (monthly) {
        int month_diff = (last.tm_year - first.tm_year) * 12 +
                         last.tm_mon - first.tm_mon;
        int wanted = (month_diff + intervals - 1) / intervals;
        if (wanted < 1) wanted = 1;
        static const int choices[] = {1, 2, 3, 6, 12};
        int step = ((wanted + 11) / 12) * 12;
        for (size_t i = 0; i < sizeof(choices) / sizeof(choices[0]); i++)
            if (choices[i] >= wanted) { step = choices[i]; break; }
        wall -= (int64_t)(first.tm_mday - 1) * 86400;
        int year = first.tm_year + 1900, month = first.tm_mon + 1;
        time_t tick = stat_axis_wall_to_utc(wall, start_utc);
        if ((int64_t)tick * 1000 < start) {
            wall += (int64_t)stat_axis_month_days(year, month) * 86400;
            if (++month == 13) { month = 1; year++; }
        }
        for (int guard = 0; guard < 1000 &&
             chart->x_tick_count < STAT_MAX_X_TICKS; guard++) {
            tick = stat_axis_wall_to_utc(wall, start_utc);
            if ((int64_t)tick * 1000 > end) break;
            chart->x_ticks[chart->x_tick_count++] = (int64_t)tick * 1000;
            for (int n = 0; n < step; n++) {
                wall += (int64_t)stat_axis_month_days(year, month) * 86400;
                if (++month == 13) { month = 1; year++; }
            }
        }
    } else if (span >= 2 * day) {
        double wanted = (double)span / day / intervals;
        static const int day_steps[] = {1, 2, 3, 7, 14, 30, 60};
        static const int week_steps[] = {7, 14, 28, 56};
        bool weekly = period && strcmp(period, "week") == 0;
        const int *choices = weekly ? week_steps : day_steps;
        size_t count = weekly ? 4 : 7;
        int step = (int)ceil(wanted);
        for (size_t i = 0; i < count; i++)
            if (choices[i] >= wanted) { step = choices[i]; break; }
        if (weekly) wall += (8 - first.tm_wday) % 7 * 86400LL;
        time_t tick = stat_axis_wall_to_utc(wall, start_utc);
        if ((int64_t)tick * 1000 < start)
            wall += (weekly ? 7LL : 1LL) * 86400;
        for (int guard = 0; guard < 1000 &&
             chart->x_tick_count < STAT_MAX_X_TICKS; guard++) {
            tick = stat_axis_wall_to_utc(wall, start_utc);
            if ((int64_t)tick * 1000 > end) break;
            chart->x_ticks[chart->x_tick_count++] = (int64_t)tick * 1000;
            wall += (int64_t)step * 86400;
        }
    } else {
        static const int64_t steps[] = {60000, 300000, 600000, 900000,
            1800000, 3600000, 7200000, 10800000, 14400000,
            21600000, 43200000};
        double wanted = (double)span / intervals;
        int64_t step = day;
        for (size_t i = 0; i < sizeof(steps) / sizeof(steps[0]); i++)
            if (steps[i] >= wanted) { step = steps[i]; break; }
        int64_t midnight = (int64_t)stat_axis_wall_to_utc(wall, start_utc) * 1000;
        int64_t tick = midnight + (int64_t)ceil((double)(start - midnight) /
                                               step) * step;
        for (; tick <= end && chart->x_tick_count < STAT_MAX_X_TICKS;
             tick += step)
            chart->x_ticks[chart->x_tick_count++] = tick;
    }
    if (!chart->x_tick_count) chart->x_ticks[chart->x_tick_count++] = start;
    if (chart->x_tick_count == 1 && end > start) {
        char first_label[48], last_label[48];
        stat_format_time(first_label, sizeof(first_label), chart->x_ticks[0],
                         span, period, chart->raw_mode);
        stat_format_time(last_label, sizeof(last_label), end, span,
                         period, chart->raw_mode);
        if (strcmp(first_label, last_label) != 0)
            chart->x_ticks[chart->x_tick_count++] = end;
    }
}

/* Merge the already sorted series into one ordered list of bar groups. The
 * live endpoint is just another group, so its changing timestamp never
 * changes its spacing from its neighbors. */
static bool stat_collect_bar_times(stat_chart_t *chart)
{
    size_t cursors[STAT_MAX_SERIES] = {0};
    size_t capacity = 0;
    const bool keep_energy_axis = chart->raw_mode && chart->all_series_hidden;
    for (;;) {
        int64_t next = INT64_MAX;
        for (size_t i = 0; i < chart->series_count; i++) {
            const stat_series_t *s = &chart->series[i];
            if (s->hidden && !keep_energy_axis) continue;
            if (cursors[i] < s->count && s->samples[cursors[i]].x < next)
                next = s->samples[cursors[i]].x;
        }
        if (next == INT64_MAX) return true;
        if (chart->bar_time_count == capacity) {
            size_t grown = capacity ? capacity * 2 : 32;
            if (grown < capacity || grown > SIZE_MAX / sizeof(int64_t))
                return false;
            int64_t *times = heap_caps_realloc(chart->bar_times,
                grown * sizeof(*times), MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
            if (!times) return false;
            chart->bar_times = times;
            capacity = grown;
        }
        chart->bar_times[chart->bar_time_count++] = next;
        for (size_t i = 0; i < chart->series_count; i++) {
            const stat_series_t *s = &chart->series[i];
            if (s->hidden && !keep_energy_axis) continue;
            while (cursors[i] < s->count && s->samples[cursors[i]].x == next)
                cursors[i]++;
        }
    }
}

static bool stat_collect_bar_ranges(stat_chart_t *chart,
                                    const ha_statistics_chart_config_t *config,
                                    int64_t now_ms)
{
    size_t count = chart->bar_time_count;
    if (!count) return true;
    chart->bar_starts = heap_caps_malloc(count * sizeof(int64_t),
        MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
    chart->bar_ends = heap_caps_malloc(count * sizeof(int64_t),
        MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
    if (!chart->bar_starts || !chart->bar_ends) return false;
    for (size_t j = 0; j < count; j++) {
        chart->bar_starts[j] = chart->bar_times[j];
        chart->bar_ends[j] = 0;
    }
    for (size_t i = 0; i < config->entity_count; i++) {
        const ha_statistics_chart_entity_t *entity = &config->entities[i];
        for (size_t p = 0; p < entity->point_count; p++) {
            const ha_statistics_bucket_t *bucket = &entity->points[p];
            int64_t x = chart->center_bars
                ? (bucket->start_ms + bucket->end_ms) / 2
                : bucket->start_ms;
            if (x >= now_ms) x = now_ms - 1;
            size_t low = 0, high = count;
            while (low < high) {
                size_t mid = low + (high - low) / 2;
                if (chart->bar_times[mid] < x) low = mid + 1;
                else high = mid;
            }
            if (low < count && chart->bar_times[low] == x &&
                !chart->bar_ends[low]) {
                chart->bar_starts[low] = bucket->start_ms;
                chart->bar_ends[low] = bucket->end_ms;
            }
        }
    }
    return true;
}

/* Reserve missing recorder buckets between real bar groups. These slots have
 * zero height, so the existing drawing path simply leaves them empty. */
static int64_t stat_next_bar_bucket(int64_t start_ms, const char *period)
{
    if (!period || strcmp(period, "auto") == 0 ||
        strcmp(period, "hour") == 0) return start_ms + 3600000;
    if (strcmp(period, "5minute") == 0) return start_ms + 300000;
    if (strcmp(period, "day") != 0 && strcmp(period, "week") != 0 &&
        strcmp(period, "month") != 0) return 0;

    time_t utc = (time_t)(start_ms / 1000);
    time_t wall = utc + sys_time_get_utc_offset_at(utc);
    if (strcmp(period, "month") == 0) {
        struct tm local;
        if (!gmtime_r(&wall, &local)) return 0;
        wall += (int64_t)stat_axis_month_days(local.tm_year + 1900,
                                               local.tm_mon + 1) * 86400;
    } else {
        wall += (strcmp(period, "week") == 0 ? 7LL : 1LL) * 86400;
    }
    return (int64_t)stat_axis_wall_to_utc(wall, utc) * 1000 +
           start_ms % 1000;
}

static bool stat_fill_bar_gaps(stat_chart_t *chart, const char *period)
{
    if (chart->bar_time_count < 2) return true;
    size_t extra = 0;
    for (size_t i = 0; i + 1 < chart->bar_time_count; i++) {
        int64_t start = chart->bar_ends[i];
        int64_t limit = chart->bar_starts[i + 1];
        while (start > 0 && start < limit) {
            int64_t end = stat_next_bar_bucket(start, period);
            if (end <= start || end > limit) break;
            if (extra >= 10000) return false;
            extra++;
            start = end;
        }
    }
    if (!extra) return true;
    size_t count = chart->bar_time_count + extra;
    if (count < extra || count > SIZE_MAX / sizeof(int64_t)) return false;
    int64_t *times = heap_caps_malloc(count * sizeof(*times),
        MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
    int64_t *starts = heap_caps_malloc(count * sizeof(*starts),
        MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
    int64_t *ends = heap_caps_malloc(count * sizeof(*ends),
        MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
    if (!times || !starts || !ends) {
        heap_caps_free(times);
        heap_caps_free(starts);
        heap_caps_free(ends);
        return false;
    }
    size_t out = 0;
    for (size_t i = 0; i < chart->bar_time_count; i++) {
        times[out] = chart->bar_times[i];
        starts[out] = chart->bar_starts[i];
        ends[out++] = chart->bar_ends[i];
        if (i + 1 == chart->bar_time_count) break;
        int64_t start = chart->bar_ends[i];
        int64_t limit = chart->bar_starts[i + 1];
        while (start > 0 && start < limit) {
            int64_t end = stat_next_bar_bucket(start, period);
            if (end <= start || end > limit) break;
            times[out] = chart->center_bars ? start + (end - start) / 2 : start;
            starts[out] = start;
            ends[out++] = end;
            start = end;
        }
    }
    heap_caps_free(chart->bar_times);
    heap_caps_free(chart->bar_starts);
    heap_caps_free(chart->bar_ends);
    chart->bar_times = times;
    chart->bar_starts = starts;
    chart->bar_ends = ends;
    chart->bar_time_count = out;
    return true;
}

static double stat_bar_time_position(const stat_chart_t *chart, int64_t time_ms)
{
    if (!chart->bar_time_count) return 0;
    size_t low = 0, high = chart->bar_time_count;
    while (low < high) {
        size_t mid = low + (high - low) / 2;
        if (chart->bar_times[mid] < time_ms) low = mid + 1;
        else high = mid;
    }
    if (low == chart->bar_time_count)
        return (double)(chart->bar_time_count - 1);
    if (chart->bar_times[low] == time_ms || low == 0) return (double)low;
    int64_t left = chart->bar_times[low - 1];
    int64_t right = chart->bar_times[low];
    return (double)(low - 1) + (double)(time_ms - left) / (right - left);
}

static int32_t stat_bar_category_x(const stat_chart_t *chart,
                                   const lv_area_t *area,
                                   double category_position)
{
    if (!chart->bar_time_count) return area->x1;
    const double band_width = (double)lv_area_get_width(area) /
                              chart->bar_time_count;
    return area->x1 + (int32_t)lround(
        (category_position + 0.5) * band_width);
}

static double stat_round_14(double value);
static int stat_decimal_precision(double value);

static void stat_axis_legacy(stat_chart_t *chart,
                             const ha_statistics_chart_config_t *config,
                             int *digits, double *step)
{
    double min = INFINITY, max = -INFINITY;
    int64_t first = INT64_MAX;
    for (size_t i = 0; i < chart->series_count; i++) {
        const stat_series_t *s = &chart->series[i];
        for (size_t j = 0; j < s->count; j++) {
            const stat_sample_t *p = &s->samples[j];
            if (!p->valid) continue;
            if (p->x < first) first = p->x;
            if (s->hidden) continue;
            double value = p->y;
            if (stat_is_stacked(chart->chart_type))
                value += p->base;
            if (value < min) min = value;
            if (value > max) max = value;
        }
    }
    if (!isfinite(min) || !isfinite(max)) { min = 0; max = 1; }
    bool negligible_range = stat_is_line(chart->chart_type) && max - min <=
        fmax(fabs(min), fabs(max)) * 1e-10;
    bool anchor_zero = !stat_is_line(chart->chart_type) &&
                       !config->logarithmic_scale &&
                       !config->has_min_y_axis && !config->has_max_y_axis;
    if (anchor_zero) { min = fmin(min, 0); max = fmax(max, 0); }
    if (config->has_min_y_axis)
        min = config->fit_y_data ? fmin(floor(min), config->min_y_axis)
                                 : config->min_y_axis;
    if (config->has_max_y_axis)
        max = config->fit_y_data ? fmax(ceil(max), config->max_y_axis)
                                 : config->max_y_axis;
    if (config->logarithmic_scale) {
        if (!config->has_min_y_axis) {
            double value = min > 0 ? min * 0.95 : min * 1.05;
            min = fabs(value) < 1 ? value : floor(value);
        }
        if (!config->has_max_y_axis) {
            double value = max > 0 ? max * 1.05 : max * 0.95;
            max = fabs(value) < 1 ? value : ceil(value);
        }
        min = fmax(min, 2.220446049250313e-16);
        max = fmax(max, min * 10);
    } else if (min == max) {
        double flat_value = min;
        if (min == 0) {
            if (!config->has_max_y_axis) max = 1;
        } else {
            double span = fabs(min) * 0.5;
            if (!config->has_min_y_axis) min -= span;
            if (!config->has_max_y_axis) max += span;
        }
        if (!config->has_max_y_axis && config->unit &&
            strcmp(config->unit, "%") == 0 && flat_value <= 100)
            max = fmin(max, 100);
    } else if (!anchor_zero) {
        double gap = (max - min) * 0.02;
        if (!config->has_min_y_axis)
            min = min >= 0 && min < gap ? 0 : min - gap;
        if (!config->has_max_y_axis)
            max = config->unit && strcmp(config->unit, "%") == 0 &&
                  max <= 100 && 100 - max < gap ? 100 : max + gap;
    }
    if (max <= min) max = min + 1;
    *step = stat_round_14(stat_nice((max - min) / 5));
    if (!chart->logarithmic) {
        if (!config->has_min_y_axis)
            min = stat_round_14(floor(min / *step) * *step);
        if (!config->has_max_y_axis)
            max = stat_round_14(ceil(max / *step) * *step);
    }
    *digits = negligible_range ? 1 :
        LV_MIN(14, LV_MAX(stat_decimal_precision(*step),
            LV_MAX(config->has_min_y_axis ? stat_decimal_precision(min) : 0,
                   config->has_max_y_axis ? stat_decimal_precision(max) : 0)));
    chart->y_min = min;
    chart->y_max = max;
    if (chart->logarithmic) {
        int first_power = (int)ceil(log10(min));
        int last_power = (int)floor(log10(max));
        int power_step = (last_power - first_power) /
            (STAT_LOG_MAX_TICKS - 1) + 1;
        if (power_step < 1) power_step = 1;
        for (int power = first_power; power <= last_power &&
             chart->y_tick_count < STAT_LOG_MAX_TICKS; power += power_step)
            chart->y_ticks[chart->y_tick_count++] = pow(10, power);
        if (!chart->y_tick_count) {
            chart->y_ticks[chart->y_tick_count++] = min;
            if (max != min) chart->y_ticks[chart->y_tick_count++] = max;
        }
    } else {
        chart->y_ticks[chart->y_tick_count++] = min;
        double first_tick = ceil(min / *step);
        for (int index = 0; index < 100; index++) {
            double value = stat_round_14((first_tick + index) * *step);
            if (value >= max) break;
            if (value > min) chart->y_ticks[chart->y_tick_count++] = value;
        }
        if (chart->y_ticks[chart->y_tick_count - 1] != max &&
            chart->y_tick_count < STAT_MAX_TICKS)
            chart->y_ticks[chart->y_tick_count++] = max;
    }
    chart->x_min = config->start_time > 0 ? (int64_t)config->start_time * 1000
                                          : first;
    chart->x_max = config->end_time > 0 ? (int64_t)config->end_time * 1000
                                        : (int64_t)time(NULL) * 1000;
    if (chart->x_min == INT64_MAX) chart->x_min = chart->x_max - 86400000;
    if (chart->x_max <= chart->x_min) chart->x_max = chart->x_min + 1000;
}

static double stat_round_14(double value)
{
    char text[48];
    snprintf(text, sizeof(text), "%.14g", value);
    double rounded = strtod(text, NULL);
    return rounded == 0 ? 0 : rounded;
}

static int stat_decimal_precision(double value)
{
    char text[48];
    snprintf(text, sizeof(text), "%.15g", value);
    const char *dot = strchr(text, '.');
    const char *exponent = strchr(text, 'e');
    int decimals = dot ? (int)((exponent ? exponent : text + strlen(text)) -
                               dot - 1) : 0;
    int power = exponent ? atoi(exponent + 1) : 0;
    return LV_MAX(0, decimals - power);
}

/* Match web-ui statisticsYAxis.ts for statistics-graph only. */
static bool stat_axis_web(stat_chart_t *chart)
{
    const bool bar = !stat_is_line(chart->chart_type);
    const bool fixed_min = chart->has_min_y_axis && isfinite(chart->min_y_axis);
    const bool fixed_max = chart->has_max_y_axis && isfinite(chart->max_y_axis);
    const bool include_zero = bar && !fixed_min && !fixed_max;
    int64_t first_x = INT64_MIN, last_x = INT64_MAX;
    size_t first_index = 0, last_index = 0;
    if (bar && chart->bar_time_count) {
        last_index = (size_t)ceil(chart->bar_anchor_index);
        if (last_index >= chart->bar_time_count)
            last_index = chart->bar_time_count - 1;
        first_index = (size_t)floor(chart->bar_anchor_index);
        if (first_index + 1 > chart->bar_visible_groups)
            first_index -= chart->bar_visible_groups - 1;
        else first_index = 0;
        first_x = chart->bar_times[first_index];
        last_x = chart->bar_times[last_index];
    }
    if (bar && chart->y_window_valid &&
        first_index == chart->y_window_first &&
        last_index == chart->y_window_last) return false;
    double data_min = 0, data_max = 1;
    bool found = false;
    for (size_t i = 0; i < chart->series_count; i++) {
        const stat_series_t *series = &chart->series[i];
        if (series->hidden) continue;
        size_t begin = 0;
        if (bar) {
            size_t high = series->count;
            while (begin < high) {
                size_t mid = begin + (high - begin) / 2;
                if (series->samples[mid].x < first_x) begin = mid + 1;
                else high = mid;
            }
        }
        for (size_t j = begin; j < series->count; j++) {
            const stat_sample_t *sample = &series->samples[j];
            if (bar && sample->x > last_x) break;
            if (!sample->valid || !isfinite(sample->y) ||
                sample->x < first_x || sample->x > last_x) continue;
            if (!found) {
                data_min = data_max = sample->y;
                found = true;
            } else {
                data_min = fmin(data_min, sample->y);
                data_max = fmax(data_max, sample->y);
            }
        }
    }
    chart->below_y_axis_minimum =
        chart->all_series_hidden ||
        (fixed_min && found && data_max < chart->min_y_axis);
    double min = fixed_min ? chart->min_y_axis :
        include_zero ? fmin(data_min, 0) : data_min;
    double max = fixed_max ? chart->max_y_axis :
        include_zero ? fmax(data_max, 0) : data_max;
    if (max - min <= fmax(fabs(min), fabs(max)) * 1e-10) {
        double padding = fabs(min != 0 ? min : max) / 2;
        if (padding == 0) padding = 1;
        if (!fixed_min) min = include_zero && min == 0 ? 0 :
                              fmin(min, max) - padding;
        if (!fixed_max) max = fmax(min, max) + padding;
    } else if (!include_zero) {
        double gap = (max - min) * 0.02;
        if (!fixed_min) min = data_min >= 0 ? fmax(0, min - gap) : min - gap;
        if (!fixed_max) max = data_max <= 0 ? fmin(0, max + gap) : max + gap;
    }
    if (max <= min) max = min + (fabs(min) > 0 ? fabs(min) : 1);
    double interval = stat_round_14(stat_nice((max - min) / 5));
    if (!fixed_min) min = stat_round_14(floor(min / interval) * interval);
    if (!fixed_max) max = stat_round_14(ceil(max / interval) * interval);
    if (!fixed_max && !include_zero && chart->unit &&
        strcmp(chart->unit, "%") == 0 && data_max <= 100)
        max = fmin(max, 100);
    chart->y_min = min;
    chart->y_max = max;
    chart->y_tick_count = 0;
    chart->y_ticks[chart->y_tick_count++] = min;
    double first_tick = ceil(min / interval);
    for (int index = 0; index < 100; index++) {
        double tick = stat_round_14((first_tick + index) * interval);
        if (tick >= max) break;
        if (tick > min) chart->y_ticks[chart->y_tick_count++] = tick;
    }
    if (chart->y_ticks[chart->y_tick_count - 1] != max &&
        chart->y_tick_count < STAT_MAX_TICKS)
        chart->y_ticks[chart->y_tick_count++] = max;
    chart->y_digits = LV_MIN(14, LV_MAX(stat_decimal_precision(interval),
        LV_MAX(fixed_min ? stat_decimal_precision(min) : 0,
               fixed_max ? stat_decimal_precision(max) : 0)));
    if (bar) {
        chart->y_window_first = first_index;
        chart->y_window_last = last_index;
        chart->y_window_valid = true;
    }
    return true;
}

static void stat_axis(stat_chart_t *chart,
                      const ha_statistics_chart_config_t *config,
                      int *digits, double *step)
{
    if (chart->raw_mode) {
        stat_axis_legacy(chart, config, digits, step);
        return;
    }
    stat_axis_web(chart);
    *digits = chart->y_digits;
    *step = stat_nice((chart->y_max - chart->y_min) / 5);
    int64_t first = INT64_MAX;
    for (size_t i = 0; i < chart->series_count; i++)
        for (size_t j = 0; j < chart->series[i].count; j++)
            if (chart->series[i].samples[j].valid &&
                chart->series[i].samples[j].x < first)
                first = chart->series[i].samples[j].x;
    chart->x_min = config->start_time > 0 ? (int64_t)config->start_time * 1000
                                          : first;
    chart->x_max = config->end_time > 0 ? (int64_t)config->end_time * 1000
                                        : (int64_t)time(NULL) * 1000;
    if (chart->x_min == INT64_MAX) chart->x_min = chart->x_max - 86400000;
    if (chart->x_max <= chart->x_min) chart->x_max = chart->x_min + 1000;
}

/* web-ui getStatisticsLineRange uses actual plotted point starts, and only
 * extends a single point to its bucket end. The transformed series also
 * contain synthetic gap and trailing points, so read the source buckets. */
static void stat_line_time_range(stat_chart_t *chart,
                                 const ha_statistics_chart_config_t *config,
                                 int64_t now_ms)
{
    if (!stat_is_line(chart->chart_type)) return;
    int64_t first = INT64_MAX, last = INT64_MIN, single_end = INT64_MIN;
    for (size_t i = 0; i < config->entity_count; i++) {
        const ha_statistics_chart_entity_t *entity = &config->entities[i];
        bool plotted = false, current_plotted = false;
        for (size_t s = 0; s < chart->series_count; s++) {
            const stat_series_t *series = &chart->series[s];
            if (series->entity != i) continue;
            plotted = true;
            if (series->type != HA_STAT_SUM &&
                series->type != HA_STAT_CHANGE)
                current_plotted = true;
        }
        if (!plotted) continue;
        for (size_t p = 0; p < entity->point_count; p++) {
            const ha_statistics_bucket_t *point = &entity->points[p];
            if (point->start_ms > now_ms) continue;
            bool has_value = false;
            for (size_t s = 0; s < chart->series_count; s++) {
                const stat_series_t *series = &chart->series[s];
                double value;
                if (series->entity == i &&
                    stat_point_value(point, series->type, &value)) {
                    has_value = true;
                    break;
                }
            }
            if (!has_value) continue;
            if (point->start_ms < first) first = point->start_ms;
            if (point->start_ms > last) last = point->start_ms;
            if (point->end_ms > single_end) single_end = point->end_ms;
        }
        if (entity->has_current_state && current_plotted) {
            if (now_ms < first) first = now_ms;
            if (now_ms > last) last = now_ms;
        }
    }
    if (first == INT64_MAX) return;
    if (first == last) {
        if (single_end > first) last = single_end;
        else if (config->period && strcmp(config->period, "5minute") == 0)
            last = first + 300000;
        else if (config->period &&
                 (strcmp(config->period, "day") == 0 ||
                  strcmp(config->period, "week") == 0 ||
                  strcmp(config->period, "month") == 0)) {
            time_t utc = (time_t)(first / 1000);
            time_t wall = utc + sys_time_get_utc_offset_at(utc);
            if (strcmp(config->period, "month") == 0) {
                struct tm local;
                if (gmtime_r(&wall, &local))
                    wall += (int64_t)stat_axis_month_days(
                        local.tm_year + 1900, local.tm_mon + 1) * 86400;
            } else {
                wall += strcmp(config->period, "week") == 0
                    ? 7 * 86400 : 86400;
            }
            last = (int64_t)stat_axis_wall_to_utc(wall, utc) * 1000 +
                   first % 1000;
        } else last = first + 3600000;
    }
    chart->x_min = first;
    chart->x_max = last;
}

static int32_t stat_x(const stat_chart_t *chart, const lv_area_t *area, int64_t x)
{
    if (!stat_is_line(chart->chart_type) && chart->raw_mode &&
        chart->bar_time_count)
        return stat_bar_category_x(chart, area,
                                   stat_bar_time_position(chart, x));
    if (!stat_is_line(chart->chart_type) && !chart->raw_mode &&
        chart->bar_stride_px > 0 &&
        chart->bar_time_count) {
        double position = stat_bar_time_position(chart, x);
        return area->x2 - chart->bar_right_padding_px + (int32_t)lround(
            (position - chart->bar_anchor_index) * chart->bar_stride_px);
    }
    double t = ((double)(x - chart->x_min)) / (chart->x_max - chart->x_min);
    int32_t width = area->x2 - area->x1;
    if (!stat_is_line(chart->chart_type) && !chart->raw_mode)
        width -= chart->bar_right_padding_px;
    return area->x1 + (int32_t)lround(t * width);
}

static int32_t stat_x_tick(const stat_chart_t *chart, const lv_area_t *area,
                           size_t tick_index)
{
    if (!stat_is_line(chart->chart_type) && chart->raw_mode &&
        tick_index < chart->x_tick_count &&
        chart->x_tick_bar_positions[tick_index] >= 0.0)
        return stat_bar_category_x(chart, area,
            chart->x_tick_bar_positions[tick_index]);
    return stat_x(chart, area, chart->x_ticks[tick_index]);
}

static bool stat_x_tick_has_bar_position(const stat_chart_t *chart,
                                         size_t tick_index)
{
    return stat_is_line(chart->chart_type) || !chart->raw_mode ||
        (tick_index < chart->x_tick_count &&
         chart->x_tick_bar_positions[tick_index] >= 0.0);
}

static int32_t stat_y(const stat_chart_t *chart, const lv_area_t *area, double y)
{
    double lo = chart->y_min, hi = chart->y_max;
    if (chart->logarithmic) {
        y = log10(fmax(y, lo)); lo = log10(lo); hi = log10(hi);
    }
    double span = hi - lo;
    double t = (y - lo) / (span != 0 ? span : 1);
    return area->y2 - (int32_t)lround(t * (area->y2 - area->y1));
}

static void stat_line(lv_layer_t *layer, int32_t x1, int32_t y1,
                      int32_t x2, int32_t y2, lv_color_t color,
                      lv_opa_t opacity, int width)
{
    const lv_area_t *clip = &layer->_clip_area;
    const int32_t margin = width + 1;
    if (LV_MAX(x1, x2) + margin < clip->x1 ||
        LV_MIN(x1, x2) - margin > clip->x2 ||
        LV_MAX(y1, y2) + margin < clip->y1 ||
        LV_MIN(y1, y2) - margin > clip->y2) return;
    lv_draw_line_dsc_t d;
    lv_draw_line_dsc_init(&d);
    d.p1 = (lv_point_precise_t){ .x = x1, .y = y1 };
    d.p2 = (lv_point_precise_t){ .x = x2, .y = y2 };
    d.color = color; d.opa = opacity; d.width = width;
    lv_draw_line(layer, &d);
}

static void stat_rect(lv_layer_t *layer, int32_t x1, int32_t y1,
                      int32_t x2, int32_t y2, lv_color_t color,
                      lv_opa_t opacity, lv_opa_t border_opa)
{
    if (x2 < x1 || y2 < y1) return;
    const lv_area_t *clip = &layer->_clip_area;
    if (x2 < clip->x1 || x1 > clip->x2 ||
        y2 < clip->y1 || y1 > clip->y2) return;
    lv_area_t area = { .x1 = x1, .y1 = y1, .x2 = x2, .y2 = y2 };
    lv_draw_rect_dsc_t d;
    lv_draw_rect_dsc_init(&d);
    d.bg_color = color; d.bg_opa = opacity;
    d.radius = 0;
    d.border_color = color;
    d.border_width = 1;
    d.border_opa = border_opa;
    lv_draw_rect(layer, &d, &area);
}

static double stat_smooth(double y0, double y1, double y2, double y3,
                          int32_t x0, int32_t x1, int32_t x2, int32_t x3,
                          double t)
{
    double dx = x2 - x1;
    if (dx <= 0) return y2;
    double m1 = x2 != x0 ? (y2 - y0) / (x2 - x0) : (y2 - y1) / dx;
    double m2 = x3 != x1 ? (y3 - y1) / (x3 - x1) : (y2 - y1) / dx;
    double low = fmin(y1, y2), high = fmax(y1, y2);
    double c1 = fmax(low, fmin(high, y1 + m1 * dx * 0.4));
    double c2 = fmax(low, fmin(high, y2 - m2 * dx * 0.4));
    double r = 1.0 - t;
    return r * r * r * y1 + 3 * r * r * t * c1 +
           3 * r * t * t * c2 + t * t * t * y2;
}

struct stat_vector_node {
    int32_t x;
    int32_t y;
    int32_t base;
    bool valid;
    bool break_before;
};

struct stat_line_work {
    lv_point_precise_t line[STAT_LINE_BATCH_POINTS];
    lv_point_precise_t fill[STAT_FILL_BATCH_COLUMNS * 3];
};

static bool stat_append_node(stat_series_t *series, stat_vector_node_t node)
{
    if (series->vector_count == series->vector_capacity) {
        size_t capacity = series->vector_capacity ? series->vector_capacity * 2 : 32;
        if (capacity < series->vector_capacity ||
            capacity > SIZE_MAX / sizeof(*series->vector_nodes)) return false;
        stat_vector_node_t *nodes = heap_caps_realloc(series->vector_nodes,
            capacity * sizeof(*nodes), MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
        if (!nodes) return false;
        series->vector_nodes = nodes;
        series->vector_capacity = capacity;
    }
    series->vector_nodes[series->vector_count++] = node;
    return true;
}

static stat_vector_node_t stat_project_sample(const stat_chart_t *chart,
                                               const stat_sample_t *sample,
                                               const lv_area_t *area)
{
    return (stat_vector_node_t){
        .x = stat_x(chart, area, sample->x),
        .y = stat_y(chart, area, stat_is_stacked(chart->chart_type)
            ? sample->base + sample->y : sample->y),
        .base = stat_y(chart, area, sample->base),
        .valid = sample->valid,
    };
}

static bool stat_prepare_vectors(stat_chart_t *chart)
{
    const int32_t width = lv_obj_get_width(chart->plot);
    const int32_t height = lv_obj_get_height(chart->plot);
    if (width < 2 || height < 2) {
        ESP_LOGE(TAG, "chart=%p invalid plot size before vector projection: %ldx%ld",
                 (void *)chart, (long)width, (long)height);
        return false;
    }
    const lv_area_t local = { .x1 = 0, .y1 = 0,
        .x2 = width - 1, .y2 = height - 1 };
    for (size_t i = 0; i < chart->series_count; i++) {
        stat_series_t *series = &chart->series[i];
        series->vector_count = 0;
        if (series->hidden) continue;
        for (size_t j = 0; j < series->count; j++) {
            const stat_sample_t *sample = &series->samples[j];
            stat_vector_node_t current = stat_project_sample(chart, sample, &local);
            if (j) {
                const stat_sample_t *previous_sample = &series->samples[j - 1];
                stat_vector_node_t previous = stat_project_sample(chart,
                    previous_sample, &local);
                current.break_before = !previous.valid ||
                    sample->x < previous_sample->x;
                if (current.valid && previous.valid &&
                    !current.break_before && current.x > previous.x + 1) {
                    stat_vector_node_t prior = j > 1 &&
                        series->samples[j - 2].valid
                        ? stat_project_sample(chart, &series->samples[j - 2], &local)
                        : previous;
                    stat_vector_node_t next = j + 1 < series->count &&
                        series->samples[j + 1].valid
                        ? stat_project_sample(chart, &series->samples[j + 1], &local)
                        : current;
                    int32_t start = previous.x + 1;
                    int32_t end = current.x - 1;
                    if (start < local.x1) start = local.x1;
                    if (end > local.x2) end = local.x2;
                    for (int32_t x = start; x <= end; x++) {
                        const double t = (double)(x - previous.x) /
                                         (current.x - previous.x);
                        stat_vector_node_t smooth = {
                            .x = x,
                            .y = (int32_t)lround(stat_smooth(prior.y,
                                previous.y, current.y, next.y, prior.x,
                                previous.x, current.x, next.x, t)),
                            .base = (int32_t)lround(stat_smooth(prior.base,
                                previous.base, current.base, next.base,
                                prior.x, previous.x, current.x, next.x, t)),
                            .valid = true,
                        };
                        if (!stat_append_node(series, smooth)) return false;
                    }
                }
            }
            if (!stat_append_node(series, current)) return false;
        }
    }
    return true;
}

static void stat_draw_line_batch(lv_layer_t *layer,
                                 const stat_series_t *series,
                                 lv_point_precise_t *points, size_t count)
{
    if (count < 2) return;
    lv_draw_line_dsc_t d;
    lv_draw_line_dsc_init(&d);
    d.points = points;
    d.point_cnt = count;
    d.color = series->color;
    d.opa = series->line_opa;
    d.width = 2;
    lv_draw_line(layer, &d);
}

static void stat_draw_fill_batch(lv_layer_t *layer,
                                 const stat_series_t *series,
                                 lv_point_precise_t *points, size_t count)
{
    if (!count) return;
    lv_draw_line_dsc_t d;
    lv_draw_line_dsc_init(&d);
    d.points = points;
    d.point_cnt = count;
    d.color = series->color;
    d.opa = 63;
    d.width = 1;
    lv_draw_line(layer, &d);
}

static void stat_draw_lines(stat_chart_t *chart, lv_layer_t *layer,
                            const lv_area_t *area)
{
    if (!chart->line_work) return;
    lv_point_precise_t *points = chart->line_work->line;
    lv_point_precise_t *fill_points = chart->line_work->fill;
    for (size_t i = 0; i < chart->series_count; i++) {
        const stat_series_t *series = &chart->series[i];
        if (series->hidden) continue;
        bool draw_fill = series->band_top || stat_is_stacked(chart->chart_type);
        if (series->band_top && !stat_is_stacked(chart->chart_type)) {
            for (size_t k = 0; k < chart->series_count; k++) {
                const stat_series_t *bottom = &chart->series[k];
                if (bottom->entity == series->entity &&
                    bottom->band_bottom && bottom->hidden)
                    draw_fill = false;
            }
        }
        if (draw_fill) {
            size_t fill_count = 0;
            for (size_t j = 0; j < series->vector_count; j++) {
                const stat_vector_node_t *node = &series->vector_nodes[j];
                const bool connected_before = j > 0 &&
                    series->vector_nodes[j - 1].valid && !node->break_before;
                const bool connected_after = j + 1 < series->vector_count &&
                    series->vector_nodes[j + 1].valid &&
                    !series->vector_nodes[j + 1].break_before;
                if (!node->valid || node->x < 0 ||
                    node->x >= lv_area_get_width(area) ||
                    (!connected_before && !connected_after)) continue;
                if (fill_count == STAT_FILL_BATCH_COLUMNS * 3) {
                    stat_draw_fill_batch(layer, series, fill_points, fill_count);
                    fill_count = 0;
                }
                fill_points[fill_count++] = (lv_point_precise_t){
                    .x = area->x1 + node->x, .y = area->y1 + node->y,
                };
                fill_points[fill_count++] = (lv_point_precise_t){
                    .x = area->x1 + node->x, .y = area->y1 + node->base,
                };
                fill_points[fill_count++] = (lv_point_precise_t){
                    .x = LV_DRAW_LINE_POINT_NONE,
                    .y = LV_DRAW_LINE_POINT_NONE,
                };
            }
            stat_draw_fill_batch(layer, series, fill_points, fill_count);
        }
        if (series->line_opa == LV_OPA_TRANSP) continue;
        size_t count = 0;
        for (size_t j = 0; j < series->vector_count; j++) {
            const stat_vector_node_t *node = &series->vector_nodes[j];
            if (!node->valid || node->break_before) {
                stat_draw_line_batch(layer, series, points, count);
                count = 0;
                if (!node->valid) continue;
            }
            if (count == STAT_LINE_BATCH_POINTS) {
                stat_draw_line_batch(layer, series, points, count);
                points[0] = points[count - 1];
                count = 1;
            }
            points[count++] = (lv_point_precise_t){
                .x = area->x1 + node->x, .y = area->y1 + node->y,
            };
        }
        stat_draw_line_batch(layer, series, points, count);
    }
}

typedef struct {
    int bar_width;
    int total_width;
    int drawn_width;
    int stride;
    int right_reach;
    int column_gap;
} stat_bar_geometry_t;

static stat_bar_geometry_t stat_bar_geometry(const stat_chart_t *chart,
                                            int32_t plot_width)
{
    const bool stacked = stat_is_stacked(chart->chart_type);
    const int columns = stacked ? 1 : (int)chart->series_count;
    size_t visible = chart->bar_visible_groups ? chart->bar_visible_groups : 1;
    if (!visible) visible = 1;
    /* statistics-chart-data.ts leaves barWidth/barGap/categoryGap unset.
     * ECharts 6 defaults to a 10% barGap and a category gap of
     * max(35 - 4 * stack count, 15)% of the band width. All series share
     * one stack in bar-stack, so it occupies one column. */
    const double band_width = (double)plot_width / visible;
    const int category_gap_percent = (int)fmax(35 - columns * 4, 15);
    const double auto_width = band_width *
        (100 - category_gap_percent) /
        (100.0 * (columns + (columns - 1) * 0.1));
    int bar_width = (int)lround(auto_width);
    if (bar_width < 1) bar_width = 1; /* ECharts barMinWidth default */
    int column_step = (int)lround(auto_width * 1.1);
    if (column_step < bar_width) column_step = bar_width;
    const int total_width = bar_width + (columns - 1) * column_step;
    int drawn_width = total_width;
    return (stat_bar_geometry_t){
        .bar_width = bar_width,
        .total_width = total_width,
        .drawn_width = drawn_width,
        .stride = (int)fmax(1, lround(band_width)),
        .right_reach = drawn_width - 1 - total_width / 2,
        .column_gap = column_step - bar_width,
    };
}

static void stat_draw_bars(stat_chart_t *chart, lv_layer_t *layer,
                           const lv_area_t *area)
{
    if (!chart->series_count || !chart->bar_time_count) return;
    bool stacked = stat_is_stacked(chart->chart_type);
    stat_bar_geometry_t geometry = stat_bar_geometry(chart,
        lv_area_get_width(area));
    int bar_width = geometry.bar_width;
    int total_width = geometry.total_width;
    double anchor = chart->bar_anchor_index;
    size_t last_index = (size_t)ceil(anchor);
    if (last_index >= chart->bar_time_count)
        last_index = chart->bar_time_count - 1;
    size_t first_index = (size_t)floor(anchor);
    if (first_index + 1 > chart->bar_visible_groups)
        first_index -= chart->bar_visible_groups - 1;
    else first_index = 0;
    int64_t first_x = chart->bar_times[first_index];
    int64_t last_x = chart->bar_times[last_index];
    const lv_area_t *clip = &layer->_clip_area;
    for (size_t i = 0; i < chart->series_count; i++) {
        const stat_series_t *s = &chart->series[i];
        if (s->hidden) continue;
        size_t low = 0, high = s->count;
        while (low < high) {
            size_t mid = low + (high - low) / 2;
            if (s->samples[mid].x < first_x) low = mid + 1;
            else high = mid;
        }
        size_t group_index = first_index;
        for (size_t j = low; j < s->count && s->samples[j].x <= last_x; j++) {
            const stat_sample_t *p = &s->samples[j];
            if (!p->valid || p->y == 0) continue;
            /* Both arrays are sorted. Walk the visible group indices once per
             * series instead of binary-searching all groups for every bar. */
            while (group_index < last_index &&
                   chart->bar_times[group_index] < p->x) group_index++;
            int32_t center = chart->raw_mode ? stat_x(chart, area, p->x) :
                chart->bar_times[group_index] == p->x
                ? area->x2 - chart->bar_right_padding_px + (int32_t)lround(
                    ((double)group_index - anchor) * chart->bar_stride_px)
                : stat_x(chart, area, p->x);
            int32_t x = center - total_width / 2;
            if (!stacked)
                x += (int32_t)i * (bar_width + geometry.column_gap);
            int32_t x_end = x + bar_width - 1;
            if (x_end < clip->x1 || x > clip->x2) continue;
            int32_t y1 = stat_y(chart, area, stacked ? p->base : 0);
            int32_t y2 = stat_y(chart, area,
                                stacked ? p->base + p->y : p->y);
            stat_rect(layer, x, y1 < y2 ? y1 : y2,
                      x_end, y1 > y2 ? y1 : y2,
                      s->color, s->band_top || s->band_bottom ? 63 : 127,
                      s->line_opa);
        }
    }
}

static void stat_draw_content(stat_chart_t *chart, lv_layer_t *layer,
                              const lv_area_t *area)
{
    const lv_color_t grid = lv_color_hex(light_detail_theme_color(
        0x4D5157, LIGHT_DETAIL_LIGHT_DIVIDER));
    if (chart->below_y_axis_minimum) {
        stat_line(layer, area->x1, area->y1, area->x1, area->y2,
                  grid, LV_OPA_COVER, 1);
        return;
    }
    if (!chart->empty_mode && !chart->all_series_hidden) {
        for (size_t i = 0; i < chart->y_tick_count; i++) {
            double tick = chart->y_ticks[i];
            int32_t y = stat_y(chart, area, tick);
            stat_line(layer, area->x1, y, area->x2, y, grid, LV_OPA_COVER, 1);
        }
    }
    for (size_t i = 0; i < chart->x_tick_count; i++) {
        if (!chart->x_tick_visible[i] ||
            !stat_x_tick_has_bar_position(chart, i)) continue;
        int32_t x = stat_x_tick(chart, area, i);
        stat_line(layer, x, area->y1, x, area->y2, grid, LV_OPA_COVER, 1);
    }
    if (chart->empty_mode || (chart->raw_mode && chart->all_series_hidden)) {
        stat_line(layer, area->x1, area->y1, area->x1, area->y2,
                  grid, LV_OPA_COVER, 1);
        stat_line(layer, area->x1, area->y2, area->x2, area->y2,
                  grid, LV_OPA_COVER, 1);
        return;
    }
    if (stat_is_line(chart->chart_type)) stat_draw_lines(chart, layer, area);
    else stat_draw_bars(chart, layer, area);
}

static void stat_draw_cb(lv_event_t *event)
{
    stat_chart_t *chart = lv_event_get_user_data(event);
    if (!chart) return;
    lv_layer_t *layer = lv_event_get_layer(event);
    if (!layer) return;
    lv_area_t area;
    lv_obj_get_coords(chart->plot, &area);
    stat_draw_content(chart, layer, &area);
}

static void stat_stack(stat_chart_t *chart)
{
    for (size_t i = 0; i < chart->series_count; i++) {
        stat_series_t *s = &chart->series[i];
        if (s->hidden && stat_is_stacked(chart->chart_type)) continue;
        for (size_t j = 0; j < s->count; j++) {
            stat_sample_t *p = &s->samples[j];
            if (!p->valid) continue;
            double base = 0;
            if (stat_is_stacked(chart->chart_type)) {
                for (size_t k = 0; k < i; k++) {
                    const stat_series_t *prior = &chart->series[k];
                    if (prior->hidden || j >= prior->count ||
                        !prior->samples[j].valid) continue;
                    double value = prior->samples[j].y;
                    if ((value >= 0) == (p->y >= 0)) base += value;
                }
            } else if (s->band_top) {
                for (size_t k = 0; k < i; k++) {
                    const stat_series_t *prior = &chart->series[k];
                    if (prior->entity == s->entity && prior->band_bottom &&
                        j < prior->count && prior->samples[j].valid)
                        base = prior->samples[j].y;
                }
            }
            p->base = base;
            if (s->band_top) p->y = base + fabs(p->y - base);
        }
    }
}

static void stat_format_number(char *output, size_t size, double value, int digits)
{
    i18n_number_options_t options = {
        .use_grouping = true,
        .fraction_mode = I18N_NUMBER_FRACTION_FIXED,
        .fraction_digits = digits,
    };
    if (!i18n_format_number_double(output, size, value, &options))
        snprintf(output, size, "%.*f", digits, value);
}

static bool stat_y_bounds_overlap(const stat_chart_t *chart,
                                  double first, double second)
{
    /* The compact web-ui preview uses a 131/105 CSS px chart in portrait/
     * landscape, a 32/49-high plot, and 9 px Y labels. Compare in those
     * coordinates so the boundary label appears at the same value. */
    const double preview_height = bsp_lcd_is_landscape() ? 105.0 : 131.0;
    const double span = chart->y_max - chart->y_min;
    if (span <= 0) return false;
    const double distance = fabs(first - second) / span *
                            (preview_height * 32.0 / 49.0);
    return distance < 9.0 - 0.1;
}

static int32_t stat_update_y_labels(stat_chart_t *chart)
{
    if (chart->empty_mode) return 0;
    int32_t label_width = 0;
    if (chart->below_y_axis_minimum) {
        for (size_t i = 0; i < STAT_MAX_TICKS; i++)
            if (chart->y_labels[i])
                lv_obj_add_flag(chart->y_labels[i], LV_OBJ_FLAG_HIDDEN);
        return 0;
    }
    char buffer[96];
    lv_color_t axis_text = lv_color_hex(light_detail_theme_color(
        0xAAB0B5, LIGHT_DETAIL_LIGHT_TEXT_SECONDARY));
    for (size_t i = 0; i < chart->y_tick_count; i++) {
        lv_obj_t *label = chart->y_labels[i];
        if (!label) {
            label = lv_label_create(chart->root);
            if (!label) return label_width;
            chart->y_labels[i] = label;
            lv_obj_set_style_text_font(label, ha_ui_font_regular(12), 0);
            lv_obj_set_style_text_color(label, axis_text, 0);
        }
        double value = chart->y_ticks[i];
        stat_format_number(buffer, sizeof(buffer), value,
            value == 0 ? 0 : chart->y_digits);
        lv_obj_set_width(label, LV_SIZE_CONTENT);
        ui_i18n_label_set_text(label, buffer);
        lv_obj_remove_flag(label, LV_OBJ_FLAG_HIDDEN);
        lv_obj_update_layout(label);
        label_width = LV_MAX(label_width, lv_obj_get_width(label));
        double ratio = chart->logarithmic
            ? (log10(value) - log10(chart->y_min)) /
              (log10(chart->y_max) - log10(chart->y_min))
            : (value - chart->y_min) /
              (chart->y_max != chart->y_min
                   ? chart->y_max - chart->y_min : 1);
        int32_t y = chart->plot_bottom - (int32_t)lround(
            ratio * (chart->plot_bottom - chart->plot_top));
        lv_obj_set_pos(label, 4, y - lv_obj_get_height(label) / 2);
    }
    for (size_t i = 0; i < STAT_MAX_TICKS; i++) {
        lv_obj_t *label = chart->y_labels[i];
        if (!label) continue;
        if (i >= chart->y_tick_count) {
            lv_obj_add_flag(label, LV_OBJ_FLAG_HIDDEN);
            continue;
        }
        lv_obj_set_width(label, label_width);
        lv_obj_set_style_text_align(label, LV_TEXT_ALIGN_RIGHT, 0);
    }
    if (!chart->raw_mode && chart->y_tick_count >= 2) {
        size_t last = chart->y_tick_count - 1;
        bool hide_min = stat_y_bounds_overlap(chart, chart->y_ticks[0],
                                              chart->y_ticks[1]);
        if (hide_min)
            lv_obj_add_flag(chart->y_labels[0], LV_OBJ_FLAG_HIDDEN);
        if (!(hide_min && last == 1) &&
            stat_y_bounds_overlap(chart, chart->y_ticks[last],
                                  chart->y_ticks[last - 1]))
            lv_obj_add_flag(chart->y_labels[last], LV_OBJ_FLAG_HIDDEN);
    }
    /* Keep the measured width so energy's X-axis geometry stays unchanged. */
    if (chart->raw_mode && chart->all_series_hidden)
        for (size_t i = 0; i < STAT_MAX_TICKS; i++)
            if (chart->y_labels[i])
                lv_obj_add_flag(chart->y_labels[i], LV_OBJ_FLAG_HIDDEN);
    return label_width;
}

static void stat_format_time(char *output, size_t size, int64_t epoch_ms,
                             int64_t span_ms, const char *period,
                             bool raw_mode)
{
    char iso[40] = {0};
    unsigned year, month, day, hour, minute, second;
    if (epoch_ms < 0 || sys_time_format_iso8601_time_by_utc_ms(
            (uint64_t)epoch_ms, iso, sizeof(iso)) != 0 ||
        sscanf(iso, "%4u-%2u-%2uT%2u:%2u:%2u",
               &year, &month, &day, &hour, &minute, &second) != 6 ||
        month < 1 || month > 12) {
        snprintf(output, size, "--");
        return;
    }
    const bool monthly = period && strcmp(period, "month") == 0;
    if (period && strcmp(period, "year") == 0) {
        char year_text[12];
        snprintf(year_text, sizeof(year_text), "%u", year);
        const i18n_arg_t args[] = {{"year", year_text}};
        if (!i18n_format(output, size, i18n_get(I18N_DATE_AXIS_YEAR),
                         args, 1)) snprintf(output, size, "--");
        return;
    }
    /* Energy ticks follow their period, so a long week range keeps day
     * labels instead of falling back to month names. */
    if (monthly || (!raw_mode && span_ms >= 88LL * 86400000)) {
        char key[32];
        snprintf(key, sizeof(key), "date.month_short_%u", month);
        const char *month_name = i18n_find(key);
        if (month == 1) {
            char year_text[12];
            snprintf(year_text, sizeof(year_text), "%u", year);
            const i18n_arg_t args[] = {
                {"month", month_name}, {"year", year_text}};
            if (!i18n_format(output, size,
                             i18n_get(I18N_DATE_AXIS_MONTH_YEAR), args, 2))
                snprintf(output, size, "--");
        } else {
            i18n_copy(output, size, month_name);
        }
        return;
    }
    if (span_ms >= 2LL * 86400000 ||
        (hour == 0 && minute == 0)) {
        char key[40], day_text[8];
        snprintf(key, sizeof(key), "date.month_short_%u", month);
        snprintf(day_text, sizeof(day_text), "%u", day);
        const i18n_arg_t args[] = {
            {"month", i18n_find(key)}, {"day", day_text}};
        if (!i18n_format(output, size,
                         i18n_get(I18N_DATE_AXIS_SHORT_DATE), args, 2))
            snprintf(output, size, "--");
        return;
    }
    snprintf(output, size, "%02u:%02u", hour, minute);
}

/* Port of web-ui layoutStatisticsTimeLabels for line charts. */
static void stat_layout_x_labels(stat_chart_t *chart)
{
    memset(chart->x_tick_visible, 0, sizeof(chart->x_tick_visible));
    if (!chart->plot || !chart->x_tick_count) return;
    int32_t plot_width = lv_obj_get_width(chart->plot);
    if (plot_width <= 0) return;
    int32_t lefts[STAT_MAX_X_TICKS], rights[STAT_MAX_X_TICKS];
    bool eligible[STAT_MAX_X_TICKS] = {0};
    bool bar = !stat_is_line(chart->chart_type) && !chart->raw_mode;
    lv_area_t area = {.x1 = chart->plot_left,
                      .x2 = chart->plot_left + plot_width - 1};
    if (chart->raw_mode) {
        int32_t last_right = chart->plot_left - 100;
        int32_t right_limit = lv_obj_get_width(
            lv_obj_get_parent(chart->plot)) - 4;
        for (size_t i = 0; i < chart->x_tick_count; i++) {
            lv_obj_t *label = chart->x_labels[i];
            if (!label) continue;
            if (!stat_x_tick_has_bar_position(chart, i)) {
                lv_obj_add_flag(label, LV_OBJ_FLAG_HIDDEN);
                continue;
            }
            int32_t left = stat_x_tick(chart, &area, i) -
                           lv_obj_get_width(label) / 2;
            if (left + lv_obj_get_width(label) > right_limit)
                left = right_limit - lv_obj_get_width(label);
            if (left < 4) left = 4;
            if (left <= last_right + 4) {
                lv_obj_add_flag(label, LV_OBJ_FLAG_HIDDEN);
                continue;
            }
            last_right = left + lv_obj_get_width(label);
            chart->x_tick_visible[i] = true;
            lv_obj_set_pos(label, left, chart->plot_bottom + 4);
            lv_obj_remove_flag(label, LV_OBJ_FLAG_HIDDEN);
        }
        return;
    }
    if (bar) {
        const int32_t plot_right = chart->plot_left + plot_width;
        const int32_t label_height =
            lv_font_get_line_height(ha_ui_font_regular(12));
        for (size_t i = 0; i < chart->x_tick_count; i++) {
            lv_obj_t *label = chart->x_labels[i];
            if (!label) continue;
            int32_t center = stat_x(chart, &area, chart->x_ticks[i]);
            int32_t left = i ? (stat_x(chart, &area,
                chart->x_ticks[i - 1]) + center) / 2 : chart->plot_left;
            int32_t right = i + 1 < chart->x_tick_count ?
                (center + stat_x(chart, &area,
                 chart->x_ticks[i + 1])) / 2 : plot_right;
            left = LV_MAX(chart->plot_left, left) + 1;
            right = LV_MIN(plot_right, right) - 1;
            if (center < chart->plot_left || center >= plot_right ||
                right <= left) {
                lv_obj_add_flag(label, LV_OBJ_FLAG_HIDDEN);
                continue;
            }
            lv_obj_set_width(label, LV_SIZE_CONTENT);
            lv_obj_update_layout(label);
            int32_t width = LV_MIN(lv_obj_get_width(label), right - left);
            int32_t label_left = LV_CLAMP(left, center - width / 2,
                                          right - width);
            lv_obj_set_size(label, width, label_height);
            chart->x_tick_visible[i] = true;
            lv_obj_set_pos(label, label_left, chart->plot_bottom + 4);
            lv_obj_remove_flag(label, LV_OBJ_FLAG_HIDDEN);
        }
        return;
    }
    int first = -1, last = -1;
    for (size_t i = 0; i < chart->x_tick_count; i++) {
        lv_obj_t *label = chart->x_labels[i];
        if (!label) continue;
        int32_t width = lv_obj_get_width(label);
        int32_t pos = stat_x(chart, &area, chart->x_ticks[i]);
        pos = LV_MAX(chart->plot_left + width / 2,
                     LV_MIN(chart->plot_left + plot_width - width / 2, pos));
        lefts[i] = pos - width / 2;
        rights[i] = lefts[i] + width;
        if (lefts[i] < chart->plot_left ||
            rights[i] > chart->plot_left + plot_width) {
            lv_obj_add_flag(label, LV_OBJ_FLAG_HIDDEN);
            continue;
        }
        eligible[i] = true;
        if (first < 0) first = (int)i;
        last = (int)i;
    }
    if (first < 0) return;
    bool reserve_last = last > first &&
        lefts[last] >= rights[first] + 12;
    int selected = first;
    for (int i = first; i <= last; i++) {
        lv_obj_t *label = chart->x_labels[i];
        if (!label || !eligible[i]) continue;
        bool show = i == first ||
            (i == last ? reserve_last :
             lefts[i] >= rights[selected] + 12 &&
             (!reserve_last || rights[i] + 12 <= lefts[last]));
        if (show) {
            chart->x_tick_visible[i] = true;
            selected = i;
            lv_obj_set_pos(label, lefts[i], chart->plot_bottom + 4);
            lv_obj_remove_flag(label, LV_OBJ_FLAG_HIDDEN);
        } else {
            lv_obj_add_flag(label, LV_OBJ_FLAG_HIDDEN);
        }
    }
}

static void stat_tooltip_date(char *output, size_t size, int64_t epoch_ms,
                              bool with_time)
{
    char iso[40] = {0};
    unsigned year, month, day, hour, minute, second;
    if (epoch_ms < 0 || sys_time_format_iso8601_time_by_utc_ms(
            (uint64_t)epoch_ms, iso, sizeof(iso)) != 0 ||
        sscanf(iso, "%4u-%2u-%2uT%2u:%2u:%2u",
               &year, &month, &day, &hour, &minute, &second) != 6) {
        snprintf(output, size, "--");
        return;
    }
    char date[96];
    if (!i18n_format_date(date, sizeof(date), year, month, day, false))
        snprintf(date, sizeof(date), "%04u-%02u-%02u", year, month, day);
    if (with_time)
        snprintf(output, size, "%s %02u:%02u:%02u",
                 date, hour, minute, second);
    else
        snprintf(output, size, "%s", date);
}

static bool stat_tooltip_energy_time(int64_t epoch_ms,
                                     char *output, size_t size)
{
    char iso[40] = {0};
    unsigned hour, minute;
    if (epoch_ms < 0 || sys_time_format_iso8601_time_by_utc_ms(
            (uint64_t)epoch_ms, iso, sizeof(iso)) != 0 ||
        sscanf(iso + 11, "%2u:%2u", &hour, &minute) != 2) return false;
    return i18n_format_time(output, size, hour, minute, NULL);
}

static void stat_tooltip_time(const stat_chart_t *chart, size_t bar_index,
                              int64_t time_ms, char *output, size_t size)
{
    const bool bar = !stat_is_line(chart->chart_type);
    const bool date_only = bar &&
        (strcmp(chart->period, "day") == 0 ||
         strcmp(chart->period, "week") == 0 ||
         strcmp(chart->period, "month") == 0 ||
         strcmp(chart->period, "year") == 0);
    int64_t start = bar && bar_index < chart->bar_time_count
        ? chart->bar_starts[bar_index] : time_ms;
    int64_t end = bar && bar_index < chart->bar_time_count
        ? chart->bar_ends[bar_index] : 0;
    if (chart->raw_mode && bar &&
        strcmp(chart->period, "hour") == 0) {
        char start_text[64], end_text[64];
        if (stat_tooltip_energy_time(start, start_text,
                                     sizeof(start_text)) &&
            stat_tooltip_energy_time(start + 3600000,
                                     end_text, sizeof(end_text))) {
            snprintf(output, size, "%s - %s", start_text, end_text);
            return;
        }
    }
    stat_tooltip_date(output, size, start, !date_only);
    if (!bar || !end || strcmp(chart->period, "day") == 0) return;
    char end_text[128];
    if (date_only) {
        /* Bucket ends are exclusive; format the last included instant so a
         * week or month spanning a DST change still shows the right date. */
        stat_tooltip_date(end_text, sizeof(end_text), end - 1, false);
    } else {
        char iso[40] = {0};
        if (end >= 0 && sys_time_format_iso8601_time_by_utc_ms(
                (uint64_t)end, iso, sizeof(iso)) == 0 &&
            strlen(iso) >= 19)
            snprintf(end_text, sizeof(end_text), "%.8s", iso + 11);
        else
            snprintf(end_text, sizeof(end_text), "--");
    }
    size_t used = strlen(output);
    if (used < size)
        snprintf(output + used, size - used, " - %s", end_text);
}

static void stat_tooltip_number(const stat_chart_t *chart,
                                const stat_series_t *series,
                                double value, char *output, size_t size)
{
    size_t entity = series->entity;
    bool fixed = !chart->raw_mode && chart->entity_has_precision[entity];
    uint8_t digits = chart->raw_mode ? (value < 0.1 ? 3 : 2) :
        fixed ? chart->entity_precision[entity] :
        chart->entity_integer_step[entity] ? 0 : 2;
    if (digits > 100) digits = 100;
    i18n_number_options_t options = {
        .use_grouping = true,
        .fraction_mode = fixed ? I18N_NUMBER_FRACTION_FIXED :
                                 I18N_NUMBER_FRACTION_MAXIMUM,
        .fraction_digits = digits,
    };
    if (!i18n_format_number_double(output, size, value, &options))
        snprintf(output, size, "%.*f", digits > 12 ? 12 : digits, value);
}

static void stat_tooltip_append_unit(char *output, size_t size,
                                     const char *unit)
{
    if (unit && unit[0]) {
        size_t used = strlen(output);
        if (used < size)
            snprintf(output + used, size - used, "%s%s",
                     strcmp(unit, "%") == 0 ||
                     strcmp(unit, "°") == 0 ? "" : " ", unit);
    }
}

static void stat_tooltip_value(const stat_chart_t *chart,
                               const stat_series_t *series,
                               double value, char *output, size_t size)
{
    stat_tooltip_number(chart, series, value, output, size);
    stat_tooltip_append_unit(output, size, chart->unit);
}

static void stat_update_bar_window(stat_chart_t *chart, bool invalidate_plot)
{
    int64_t previous_x_min = chart->x_min;
    int64_t label_span = chart->visible_span;
    int32_t scroll = lv_obj_get_scroll_x(chart->plot);
    if (scroll < 0) scroll = 0;
    if (scroll > chart->bar_scroll_max) scroll = chart->bar_scroll_max;
    if (stat_is_line(chart->chart_type) || chart->raw_mode) {
        int64_t travel = chart->full_x_max - chart->full_x_min -
                         chart->visible_span;
        int64_t offset = chart->bar_scroll_max > 0
            ? (int64_t)llround((double)travel * scroll /
                               chart->bar_scroll_max) : 0;
        if (scroll >= chart->bar_scroll_max - 1) offset = travel;
        chart->x_min = chart->full_x_min + offset;
        chart->x_max = chart->x_min + chart->visible_span;
        stat_time_ticks(chart, chart->period);
    } else if (chart->bar_time_count) {
        size_t base = chart->bar_visible_groups - 1;
        if (base >= chart->bar_time_count)
            base = chart->bar_time_count - 1;
        size_t travel = chart->bar_time_count - 1 - base;
        chart->bar_anchor_index = base + (chart->bar_scroll_max > 0
            ? (double)travel * scroll / chart->bar_scroll_max : travel);
        if (scroll >= chart->bar_scroll_max - 1)
            chart->bar_anchor_index = chart->bar_time_count - 1;
        size_t last = (size_t)ceil(chart->bar_anchor_index);
        if (last >= chart->bar_time_count) last = chart->bar_time_count - 1;
        size_t first = (size_t)floor(chart->bar_anchor_index);
        if (first + 1 > chart->bar_visible_groups)
            first -= chart->bar_visible_groups - 1;
        else first = 0;
        chart->x_min = chart->bar_times[first];
        chart->x_max = chart->bar_times[last];
        chart->visible_span = chart->x_max > chart->x_min
            ? chart->x_max - chart->x_min : 1;
        int64_t range_start = chart->bar_starts[first] > 0
            ? chart->bar_starts[first] : chart->bar_times[first];
        int64_t range_end = chart->bar_ends[last] > 0
            ? chart->bar_ends[last] : chart->bar_times[last];
        label_span = range_end > range_start
            ? range_end - range_start : chart->visible_span;
        chart->x_tick_count = 0;
        for (size_t i = first; i <= last &&
             chart->x_tick_count < STAT_MAX_X_TICKS; i++) {
            size_t tick_index = chart->x_tick_count++;
            chart->x_ticks[tick_index] = chart->bar_times[i];
            chart->x_tick_label_times[tick_index] =
                chart->bar_starts[i] > 0 ?
                chart->bar_starts[i] : chart->bar_times[i];
        }
    }

    char buffer[48];
    for (size_t i = 0; i < STAT_MAX_X_TICKS; i++) {
        lv_obj_t *label = chart->x_labels[i];
        if (!label) continue;
        if (i >= chart->x_tick_count) {
            lv_obj_add_flag(label, LV_OBJ_FLAG_HIDDEN);
            continue;
        }
        int64_t tick = chart->x_ticks[i];
        int64_t label_time = chart->x_tick_label_times[i];
        if (chart->raw_mode && strcmp(chart->period, "hour") == 0) {
            /* Day ticks keep the "Nov 5" form; the rest show the hour. */
            char iso[40] = {0};
            unsigned hour = 0, minute = 0;
            if (sys_time_format_iso8601_time_by_utc_ms(
                    (uint64_t)label_time, iso, sizeof(iso)) == 0 &&
                strlen(iso) >= 16 &&
                sscanf(iso + 11, "%2u:%2u", &hour, &minute) == 2 &&
                (hour || minute))
                snprintf(buffer, sizeof(buffer), "%u:%02u", hour, minute);
            else
                stat_format_time(buffer, sizeof(buffer), label_time, label_span,
                                 chart->period, chart->raw_mode);
        } else
            stat_format_time(buffer, sizeof(buffer),
                             chart->raw_mode ? label_time :
                             !stat_is_line(chart->chart_type) ?
                                 chart->x_tick_label_times[i] : tick,
                             label_span, chart->period, chart->raw_mode);
        ui_i18n_label_set_text(label, buffer);
        lv_obj_set_style_text_font(label, ha_ui_font_regular(12), 0);
        lv_obj_update_layout(label);
    }
    stat_layout_x_labels(chart);
    if (!stat_is_line(chart->chart_type) && !chart->raw_mode &&
        stat_axis_web(chart)) {
        int32_t label_width = stat_update_y_labels(chart);
        int32_t new_left = chart->below_y_axis_minimum ? 6 :
            label_width + 10;
        if (new_left != chart->plot_left) {
            const int32_t plot_right = lv_obj_get_width(chart->root) - 12;
            if (new_left >= plot_right) new_left = plot_right - 1;
            int32_t new_width = plot_right - new_left;
            if (new_width < 1) new_width = 1;
            const int32_t old_max = chart->bar_scroll_max;
            const double scroll_fraction = old_max > 0
                ? (double)scroll / old_max : 0;
            chart->updating_y_axis = true;
            chart->plot_left = new_left;
            lv_obj_set_pos(chart->plot, new_left, chart->plot_top);
            lv_obj_set_width(chart->plot, new_width);
            lv_obj_set_x(chart->tooltip_indicator, new_left);
            if (chart->unit_label) {
                lv_obj_set_x(chart->unit_label, new_left);
                lv_obj_set_width(chart->unit_label,
                    lv_obj_get_width(chart->root) - new_left - 12);
            }
            if (chart->scroll_extent) {
                stat_bar_geometry_t geometry = stat_bar_geometry(chart,
                    new_width);
                chart->bar_stride_px = geometry.stride;
                int32_t padding = geometry.right_reach + 1;
                chart->bar_right_padding_px = LV_MAX(0,
                    padding < new_width - 2 ? padding : new_width - 2);
                size_t travel = chart->bar_time_count -
                                chart->bar_visible_groups;
                int32_t content_width = (int32_t)fmin(30000,
                    (double)new_width + (double)travel * chart->bar_stride_px);
                if (content_width <= new_width) content_width = new_width + 1;
                chart->bar_scroll_max = content_width - new_width;
                lv_obj_set_x(chart->scroll_extent, content_width - 1);
                lv_obj_scroll_to_x(chart->plot, (int32_t)lround(
                    scroll_fraction * chart->bar_scroll_max), LV_ANIM_OFF);
            }
            lv_obj_update_layout(chart->plot);
            chart->updating_y_axis = false;
            stat_layout_x_labels(chart);
        }
    }
    if (chart->below_y_axis_minimum) {
        for (size_t i = 0; i < STAT_MAX_X_TICKS; i++)
            if (chart->x_labels[i])
                lv_obj_add_flag(chart->x_labels[i], LV_OBJ_FLAG_HIDDEN);
        stat_tooltip_hide(chart);
    }
    if (stat_is_line(chart->chart_type) && chart->x_min != previous_x_min &&
        !stat_prepare_vectors(chart))
        ESP_LOGW(TAG, "Cannot update line geometry after scrolling");
    if (invalidate_plot) lv_obj_invalidate(chart->plot);
}

static void stat_bar_scroll_cb(lv_event_t *event)
{
    stat_chart_t *chart = lv_event_get_user_data(event);
    /* LVGL invalidates the scrolled object after LV_EVENT_SCROLL. */
    if (chart && !chart->updating_y_axis) {
        stat_tooltip_hide(chart);
        stat_update_bar_window(chart, false);
    }
}

static const char *stat_type_name(uint32_t type)
{
    switch (type) {
    case HA_STAT_CHANGE: return i18n_get(I18N_STATISTICS_TYPE_CHANGE);
    case HA_STAT_STATE: return i18n_get(I18N_STATISTICS_TYPE_STATE);
    case HA_STAT_SUM: return i18n_get(I18N_STATISTICS_TYPE_SUM);
    case HA_STAT_MIN: return i18n_get(I18N_STATISTICS_TYPE_MIN);
    case HA_STAT_MAX: return i18n_get(I18N_STATISTICS_TYPE_MAX);
    case HA_STAT_MEAN: return i18n_get(I18N_STATISTICS_TYPE_MEAN);
    default: return "";
    }
}

static const stat_sample_t *stat_tooltip_sample(const stat_series_t *series,
                                                int64_t time_ms)
{
    size_t low = 0, high = series->count;
    while (low < high) {
        size_t mid = low + (high - low) / 2;
        if (series->samples[mid].x < time_ms) low = mid + 1;
        else high = mid;
    }
    for (size_t i = low; i < series->count &&
         series->samples[i].x == time_ms; i++)
        if (series->samples[i].valid) return &series->samples[i];
    return NULL;
}

static bool stat_tooltip_sample_visible(const stat_chart_t *chart,
                                         const stat_series_t *series,
                                         const stat_sample_t *sample)
{
    if (!sample) return false;
    if (!chart->raw_mode) return true;
    char number[64];
    stat_tooltip_number(chart, series, sample->y, number, sizeof(number));
    return strcmp(number, "0") != 0;
}

static void stat_tooltip_indev_pressed_cb(lv_event_t *event)
{
    stat_chart_t *chart = lv_event_get_user_data(event);
    if (!chart || !chart->tooltip ||
        lv_obj_has_flag(chart->tooltip, LV_OBJ_FLAG_HIDDEN)) return;
    lv_point_t point;
    lv_indev_get_point(chart->tooltip_indev, &point);
    lv_area_t plot, tooltip;
    lv_obj_get_coords(chart->plot, &plot);
    lv_obj_get_coords(chart->tooltip, &tooltip);
    if (plot.x1 != chart->tooltip_plot_area.x1 ||
        plot.y1 != chart->tooltip_plot_area.y1 ||
        plot.x2 != chart->tooltip_plot_area.x2 ||
        plot.y2 != chart->tooltip_plot_area.y2) {
        stat_tooltip_hide(chart);
        return;
    }
    bool in_plot = point.x >= plot.x1 && point.x <= plot.x2 &&
                   point.y >= plot.y1 && point.y <= plot.y2;
    bool in_tooltip = point.x >= tooltip.x1 && point.x <= tooltip.x2 &&
                      point.y >= tooltip.y1 && point.y <= tooltip.y2;
    if (!in_plot && !in_tooltip) {
        chart->tooltip_plot_pressed = false;
        stat_tooltip_hide(chart);
    }
}

static void stat_tooltip_plot_press_cb(lv_event_t *event)
{
    stat_chart_t *chart = lv_event_get_user_data(event);
    lv_indev_t *indev = lv_event_get_indev(event);
    if (!chart || !indev || !chart->tooltip) return;
    const lv_event_code_t code = lv_event_get_code(event);
    if (code == LV_EVENT_PRESSED) {
        chart->tooltip_plot_pressed =
            !lv_obj_has_flag(chart->tooltip, LV_OBJ_FLAG_HIDDEN);
        if (chart->tooltip_plot_pressed)
            lv_indev_get_point(indev, &chart->tooltip_press_point);
        return;
    }
    if (code != LV_EVENT_PRESSING || !chart->tooltip_plot_pressed) return;
    lv_point_t point;
    lv_indev_get_point(indev, &point);
    int32_t dx = point.x - chart->tooltip_press_point.x;
    int32_t dy = point.y - chart->tooltip_press_point.y;
    if (abs(dy) >= STAT_TOOLTIP_DRAG_THRESHOLD && abs(dy) > abs(dx)) {
        chart->tooltip_plot_pressed = false;
        stat_tooltip_hide(chart);
    }
}

/* Keep even unusually long formatted numbers visible in a full-width row.
 * LVGL's default text wrapping does not split an unbroken numeric string. */
static void stat_tooltip_wrap_value(char *output, size_t capacity,
                                    const char *input, const lv_font_t *font,
                                    int32_t max_width)
{
    size_t written = 0, line_start = 0;
    while (*input && written + 5 < capacity) {
        unsigned char first = (unsigned char)*input;
        size_t bytes = first < 0x80 ? 1 : first < 0xE0 ? 2 :
                       first < 0xF0 ? 3 : 4;
        size_t available = strlen(input);
        if (bytes > available) bytes = available;
        memcpy(output + written, input, bytes);
        written += bytes;
        output[written] = '\0';
        lv_point_t size;
        lv_text_get_size(&size, output + line_start, font, 0, 0,
                         LV_COORD_MAX, LV_TEXT_FLAG_NONE);
        if (size.x > max_width && written - line_start > bytes) {
            written -= bytes;
            output[written++] = '\n';
            line_start = written;
            memcpy(output + written, input, bytes);
            written += bytes;
            output[written] = '\0';
        }
        input += bytes;
    }
    output[written] = '\0';
}

static int32_t stat_tooltip_preferred_width(const stat_chart_t *chart,
                                             int64_t time_ms,
                                             const char *time_text)
{
    const lv_font_t *font = ha_ui_font_regular(12);
    lv_point_t size;
    lv_text_get_size(&size, time_text, font, 0, 0,
                     LV_COORD_MAX, LV_TEXT_FLAG_NONE);
    int32_t preferred = LV_MAX(120, size.x + 16);
    double positive_total = 0;
    size_t positive_count = 0;
    for (size_t i = 0; i < chart->series_count; i++) {
        const stat_series_t *series = &chart->series[i];
        if (series->hidden) continue;
        const stat_sample_t *sample = stat_tooltip_sample(series, time_ms);
        if (!stat_tooltip_sample_visible(chart, series, sample)) continue;
        if (chart->raw_mode && sample->y > 0) {
            positive_total += sample->y;
            positive_count++;
        }
        const char *name = chart->entity_names[series->entity];
        char type_text[64];
        if (chart->raw_mode) snprintf(type_text, sizeof(type_text), ": ");
        else snprintf(type_text, sizeof(type_text), "(%s): ",
                      stat_type_name(series->type));
        char value_text[192];
        stat_tooltip_value(chart, series, sample->y,
                           value_text, sizeof(value_text));
        lv_point_t name_size, type_size, value_size;
        lv_text_get_size(&name_size, name, font, 0, 0,
                         LV_COORD_MAX, LV_TEXT_FLAG_NONE);
        lv_text_get_size(&type_size, type_text, font, 0, 0,
                         LV_COORD_MAX, LV_TEXT_FLAG_NONE);
        lv_text_get_size(&value_size, value_text, font, 0, 0,
                         LV_COORD_MAX, LV_TEXT_FLAG_NONE);
        preferred = LV_MAX(preferred, 50 + name_size.x + type_size.x +
                                     value_size.x);
    }
    if (chart->raw_mode && positive_count > 1 && positive_total != 0) {
        char number[128], quantity[160], total_text[208];
        const i18n_number_options_t format = {
            true, I18N_NUMBER_FRACTION_MAXIMUM, 2
        };
        if (!i18n_format_number_double(number, sizeof(number),
                                       positive_total, &format))
            snprintf(number, sizeof(number), "%.2f", positive_total);
        snprintf(quantity, sizeof(quantity), "%s", number);
        stat_tooltip_append_unit(quantity, sizeof(quantity), chart->unit);
        const i18n_arg_t args[] = {{"num", quantity}};
        if (i18n_format(total_text, sizeof(total_text),
                        i18n_get(I18N_ENERGY_TOTAL_CONSUMED), args, 1)) {
            lv_text_get_size(&size, total_text, ha_ui_font_regular(14),
                             0, 0, LV_COORD_MAX, LV_TEXT_FLAG_NONE);
            preferred = LV_MAX(preferred, size.x + 40);
        }
    }
    return preferred;
}

static lv_opa_t stat_series_marker_opa(const stat_series_t *series,
                                        bool bar_chart)
{
    return bar_chart ? (series->band_top || series->band_bottom ? 63 : 127)
                     : series->line_opa;
}

static void stat_tooltip_show(stat_chart_t *chart, int64_t time_ms,
                              size_t bar_index)
{
    if (chart->below_y_axis_minimum) return;
    lv_obj_t *tooltip = chart->tooltip;
    if (!tooltip) return;
    size_t rows = 0;
    for (size_t i = 0; i < chart->series_count; i++)
        if (!chart->series[i].hidden &&
            stat_tooltip_sample_visible(chart, &chart->series[i],
                stat_tooltip_sample(&chart->series[i], time_ms))) rows++;
    if (!rows) { stat_tooltip_hide(chart); return; }
    lv_color_t primary = lv_color_hex(light_detail_theme_color(
        0xFFFFFF, LIGHT_DETAIL_LIGHT_TEXT_PRIMARY));
    lv_color_t secondary = lv_color_hex(light_detail_theme_color(
        0xCBD0D5, LIGHT_DETAIL_LIGHT_TEXT_SECONDARY));
    lv_obj_set_style_bg_color(tooltip, lv_color_hex(light_detail_theme_color(
        0x4A4D52, LIGHT_DETAIL_LIGHT_BG)), 0);
    lv_obj_set_style_border_width(tooltip, light_detail_is_light_theme() ? 1 : 0, 0);
    lv_obj_set_style_border_color(tooltip,
        lv_color_hex(LIGHT_DETAIL_LIGHT_DIVIDER), 0);
    char time_text[256];
    stat_tooltip_time(chart, bar_index, time_ms,
                      time_text, sizeof(time_text));
    lv_obj_t *screen = lv_obj_get_screen(tooltip);
    int32_t screen_width = lv_obj_get_width(screen);
    int32_t card_width = lv_obj_get_width(lv_obj_get_parent(chart->root));
    if (card_width <= 0) card_width = lv_obj_get_width(chart->root);
    int32_t max_width = LV_MIN(card_width, screen_width - 8);
    int32_t box_width = LV_MIN(max_width,
        stat_tooltip_preferred_width(chart, time_ms, time_text));
    lv_obj_set_width(tooltip, box_width);
    lv_obj_clean(tooltip);
    lv_obj_t *date = lv_label_create(tooltip);
    if (!date) return;
    ui_i18n_label_set_text(date, time_text);
    lv_obj_set_width(date, box_width - 16);
    lv_label_set_long_mode(date, LV_LABEL_LONG_WRAP);
    lv_obj_set_pos(date, 8, 6);
    lv_obj_set_style_text_font(date, ha_ui_font_regular(12), 0);
    lv_obj_set_style_text_color(date, secondary, 0);
    if (chart->raw_mode)
        lv_obj_set_style_text_align(date, LV_TEXT_ALIGN_CENTER, 0);
    lv_obj_remove_flag(tooltip, LV_OBJ_FLAG_HIDDEN);
    lv_obj_update_layout(date);
    int32_t body_y = 12 + lv_obj_get_height(date);
    int32_t body_width = box_width - 12;
    lv_area_t root_area;
    lv_obj_get_coords(lv_obj_get_parent(chart->plot), &root_area);
    int32_t screen_height = lv_obj_get_height(screen);
    int32_t tooltip_y = root_area.y1 + chart->tooltip_anchor_y;
    if (tooltip_y < 4) tooltip_y = 4;
    int32_t below_space = screen_height - tooltip_y - 4;
    int32_t above_space = root_area.y1 - SYSTEM_STATUS_BAR_HEIGHT / 2 - 4;
    bool place_above = above_space > below_space;
    int32_t max_height = LV_MIN(STAT_TOOLTIP_MAX_HEIGHT,
                                place_above ? above_space : below_space);
    if (max_height <= body_y + 6) {
        stat_tooltip_hide(chart);
        return;
    }
    lv_obj_t *body = lv_obj_create(tooltip);
    if (!body) {
        stat_tooltip_hide(chart);
        return;
    }
    lv_obj_set_pos(body, 8, body_y);
    lv_obj_set_size(body, body_width, 1);
    lv_obj_set_style_pad_all(body, 0, 0);
    lv_obj_set_style_border_width(body, 0, 0);
    lv_obj_set_style_radius(body, 0, 0);
    lv_obj_set_style_bg_opa(body, LV_OPA_TRANSP, 0);
    lv_obj_set_style_shadow_width(body, 0, 0);
    lv_obj_set_scroll_dir(body, LV_DIR_VER);
    lv_obj_set_scrollbar_mode(body, LV_SCROLLBAR_MODE_AUTO);
    lv_obj_remove_flag(body, LV_OBJ_FLAG_SCROLL_CHAIN_VER);
    lv_obj_set_style_width(body, 4, LV_PART_SCROLLBAR);
    lv_obj_set_style_bg_color(body, lv_color_hex(light_detail_theme_color(
        0xB8BDC2, LIGHT_DETAIL_LIGHT_NEUTRAL)), LV_PART_SCROLLBAR);
    lv_obj_set_style_bg_opa(body, LV_OPA_COVER, LV_PART_SCROLLBAR);
    const lv_font_t *font = ha_ui_font_regular(12);
    int32_t label_height = LV_MAX(STAT_TOOLTIP_LABEL_HEIGHT,
                                  lv_font_get_line_height(font) + 1);
    int32_t row_height = LV_MAX(STAT_TOOLTIP_ROW_HEIGHT,
                                label_height + 2);
    int32_t content_height = 0;
    double positive_total = 0;
    size_t positive_count = 0;
    const stat_series_t *total_series = NULL;
    for (size_t i = 0; i < chart->series_count; i++) {
        const stat_series_t *series = &chart->series[i];
        if (series->hidden) continue;
        const stat_sample_t *sample = stat_tooltip_sample(series, time_ms);
        if (!stat_tooltip_sample_visible(chart, series, sample)) continue;
        if (chart->raw_mode && sample->y > 0) {
            positive_total += sample->y;
            positive_count++;
            total_series = series;
        }
        int32_t y = content_height;
        lv_obj_t *marker = lv_obj_create(body);
        lv_obj_t *name = lv_label_create(body);
        lv_obj_t *type = lv_label_create(body);
        lv_obj_t *value = lv_label_create(body);
        if (!marker || !name || !type || !value) break;
        lv_obj_remove_style_all(marker);
        lv_obj_set_size(marker, 8, 8);
        lv_obj_set_pos(marker, 0, y + (row_height - 8) / 2);
        lv_obj_set_style_radius(marker, LV_RADIUS_CIRCLE, 0);
        lv_obj_set_style_bg_color(marker, series->color, 0);
        lv_obj_set_style_bg_opa(marker,
            stat_series_marker_opa(series, !stat_is_line(chart->chart_type)), 0);
        lv_obj_remove_flag(marker, LV_OBJ_FLAG_CLICKABLE);
        lv_obj_set_style_text_font(type, font, 0);
        if (chart->raw_mode) lv_label_set_text(type, ": ");
        else lv_label_set_text_fmt(type, "(%s): ",
                                   stat_type_name(series->type));
        char value_text[192];
        stat_tooltip_value(chart, series, sample->y,
                           value_text, sizeof(value_text));
        lv_point_t type_size, value_size;
        lv_text_get_size(&type_size, lv_label_get_text(type), font, 0, 0,
                         LV_COORD_MAX, LV_TEXT_FLAG_NONE);
        lv_text_get_size(&value_size, value_text, font, 0, 0,
                         LV_COORD_MAX, LV_TEXT_FLAG_NONE);
        int32_t value_width = value_size.x + 2;
        int32_t value_x = body_width - 16 - value_width;
        int32_t type_x_limit = value_x - 4 - type_size.x;
        bool value_second_line = type_x_limit < 16;
        if (value_second_line)
            type_x_limit = body_width - 16 - type_size.x;
        const char *entity_name = chart->entity_names[series->entity];
        lv_point_t name_size;
        lv_text_get_size(&name_size, entity_name, font, 0, 0,
                         LV_COORD_MAX, LV_TEXT_FLAG_NONE);
        int32_t name_width = LV_MIN(name_size.x + 2,
                                    LV_MAX(1, type_x_limit - 16));
        int32_t type_x = 16 + name_width;
        lv_obj_set_size(name, name_width, label_height);
        lv_obj_set_style_text_font(name, font, 0);
        lv_label_set_long_mode(name, LV_LABEL_LONG_MODE_DOTS);
        ui_i18n_label_set_text(name, entity_name);
        lv_obj_set_pos(name, 12, y);
        lv_obj_set_pos(type, type_x, y);
        if (value_second_line) {
            int32_t full_width = body_width - 28;
            char wrapped[384];
            stat_tooltip_wrap_value(wrapped, sizeof(wrapped), value_text,
                                    font, full_width);
            lv_obj_set_style_text_font(value, font, 0);
            lv_obj_set_width(value, full_width);
            lv_label_set_long_mode(value, LV_LABEL_LONG_WRAP);
            ui_i18n_label_set_text(value, wrapped);
            lv_obj_set_style_text_align(value, LV_TEXT_ALIGN_RIGHT, 0);
            lv_obj_set_pos(value, 12, y + row_height);
            lv_obj_update_layout(value);
            content_height += row_height +
                              lv_obj_get_height(value) + 4;
        } else {
            lv_obj_set_style_text_font(value, font, 0);
            lv_obj_set_size(value, value_width, label_height);
            lv_label_set_long_mode(value, LV_LABEL_LONG_WRAP);
            ui_i18n_label_set_text(value, value_text);
            lv_obj_set_pos(value, value_x, y);
            content_height += row_height;
        }
        lv_obj_set_style_text_color(name, primary, 0);
        lv_obj_set_style_text_color(type, primary, 0);
        lv_obj_set_style_text_color(value, primary, 0);
    }
    if (chart->raw_mode && positive_count > 1 && positive_total != 0 &&
        total_series) {
        char number[128];
        char total_text[208];
        const i18n_number_options_t format = {
            true, I18N_NUMBER_FRACTION_MAXIMUM, 2
        };
        if (!i18n_format_number_double(number, sizeof(number),
                                       positive_total, &format))
            snprintf(number, sizeof(number), "%.2f", positive_total);
        char quantity[160];
        snprintf(quantity, sizeof(quantity), "%s", number);
        stat_tooltip_append_unit(quantity, sizeof(quantity), chart->unit);
        const i18n_arg_t args[] = {{"num", quantity}};
        if (!i18n_format(total_text, sizeof(total_text),
                         i18n_get(I18N_ENERGY_TOTAL_CONSUMED), args, 1))
            total_text[0] = '\0';
        lv_obj_t *total = lv_label_create(body);
        if (total) {
            lv_obj_set_style_text_font(total, ha_ui_font_regular(14), 0);
            lv_obj_set_style_text_color(total, primary, 0);
            lv_obj_set_width(total, body_width - 28);
            lv_label_set_long_mode(total, LV_LABEL_LONG_WRAP);
            ui_i18n_label_set_text(total, total_text);
            lv_obj_set_pos(total, 12, content_height + 4);
            lv_obj_update_layout(total);
            content_height += lv_obj_get_height(total) + 8;
        }
    }
    int32_t body_height = LV_MIN(content_height,
                                 max_height - body_y - 6);
    if (body_height < 1) body_height = 1;
    lv_obj_set_height(body, body_height);
    int32_t height = body_y + body_height + 6;
    lv_obj_set_height(tooltip, height);
    lv_obj_update_layout(body);
    lv_obj_scroll_to_y(body, 0, LV_ANIM_OFF);
    int32_t x = root_area.x1 +
                (lv_area_get_width(&root_area) - box_width) / 2;
    x = LV_CLAMP(4, x, screen_width - box_width - 4);
    if (place_above) tooltip_y = root_area.y1 - height - 4;
    lv_obj_set_pos(tooltip, x, tooltip_y);
    lv_obj_get_coords(chart->plot, &chart->tooltip_plot_area);
    lv_obj_remove_flag(tooltip, LV_OBJ_FLAG_HIDDEN);
    lv_obj_move_foreground(tooltip);
    if (chart->tooltip_indicator) {
        const lv_area_t *area = &chart->tooltip_plot_area;
        int32_t indicator_x = (stat_is_line(chart->chart_type) ||
            chart->raw_mode)
            ? stat_x(chart, area, time_ms)
            : area->x2 - chart->bar_right_padding_px +
              (int32_t)lround(((double)bar_index -
                               chart->bar_anchor_index) * chart->bar_stride_px);
        indicator_x = LV_CLAMP(area->x1, indicator_x, area->x2);
        lv_obj_set_pos(chart->tooltip_indicator,
                       indicator_x - root_area.x1 - 1,
                       area->y1 - root_area.y1);
        lv_obj_remove_flag(chart->tooltip_indicator, LV_OBJ_FLAG_HIDDEN);
    }
}

static void stat_tooltip_click_cb(lv_event_t *event)
{
    stat_chart_t *chart = lv_event_get_user_data(event);
    lv_indev_t *indev = lv_event_get_indev(event);
    if (!chart || !indev || !chart->tooltip) return;
    lv_point_t point;
    lv_indev_get_point(indev, &point);
    lv_area_t area;
    lv_obj_get_coords(chart->plot, &area);
    if (point.x < area.x1 || point.x > area.x2) return;
    if (!stat_is_line(chart->chart_type)) {
        if (!chart->bar_time_count) return;
        size_t last = (size_t)ceil(chart->bar_anchor_index);
        if (last >= chart->bar_time_count) last = chart->bar_time_count - 1;
        size_t first = (size_t)floor(chart->bar_anchor_index);
        if (first + 1 > chart->bar_visible_groups)
            first -= chart->bar_visible_groups - 1;
        else first = 0;
        size_t selected = first;
        int32_t best = INT32_MAX;
        for (size_t i = first; i <= last; i++) {
            int32_t center = chart->raw_mode
                ? stat_x(chart, &area, chart->bar_times[i])
                : area.x2 - chart->bar_right_padding_px +
                  (int32_t)lround(((double)i - chart->bar_anchor_index) *
                                  chart->bar_stride_px);
            int32_t distance = abs(point.x - center);
            if (distance < best) { best = distance; selected = i; }
        }
        stat_tooltip_show(chart, chart->bar_times[selected], selected);
        return;
    }
    int32_t width = area.x2 - area.x1;
    if (width <= 0 || chart->x_max <= chart->x_min) return;
    int64_t target = chart->x_min + (int64_t)llround(
        (double)(point.x - area.x1) / width * (chart->x_max - chart->x_min));
    int64_t selected = 0, best = INT64_MAX;
    for (size_t i = 0; i < chart->series_count; i++) {
        const stat_series_t *series = &chart->series[i];
        if (series->hidden) continue;
        size_t low = 0, high = series->count;
        while (low < high) {
            size_t mid = low + (high - low) / 2;
            if (series->samples[mid].x < target) low = mid + 1;
            else high = mid;
        }
        for (size_t j = low > 0 ? low - 1 : low;
             j < series->count && j <= low + 1; j++) {
            const stat_sample_t *sample = &series->samples[j];
            if (!sample->valid) continue;
            int64_t distance = llabs(sample->x - target);
            if (distance < best) { best = distance; selected = sample->x; }
        }
    }
    if (best != INT64_MAX)
        stat_tooltip_show(chart, selected, SIZE_MAX);
}

static void stat_build_legend(stat_chart_t *chart,
                              const ha_statistics_chart_config_t *config)
{
    if (config->hide_legend) return;
    if (chart->entity_count == 1 && !chart->raw_mode) {
        for (size_t i = 0; i < chart->series_count; i++) {
            chart->legend_items[chart->legend_count++] = (stat_legend_item_t){
                .entity_index = (uint8_t)chart->series[i].entity,
                .stat_type = chart->series[i].type,
                .series_index = i,
            };
        }
        return;
    }
    for (size_t entity = 0; entity < config->entity_count; entity++) {
        size_t chosen = SIZE_MAX;
        for (size_t i = 0; i < chart->series_count; i++) {
            if (chart->series[i].entity != entity) continue;
            if (chosen == SIZE_MAX || chart->series[i].type == HA_STAT_MEAN)
                chosen = i;
            if (chart->series[i].type == HA_STAT_MEAN) break;
        }
        if (chosen == SIZE_MAX) continue;
        chart->legend_items[chart->legend_count++] = (stat_legend_item_t){
            .entity_index = (uint8_t)entity,
            .stat_type = 0,
            .series_index = chosen,
        };
    }
}

static int32_t stat_legend_control_width(const char *text, int32_t usable)
{
    lv_point_t size;
    lv_text_get_size(&size, text, ha_ui_font_regular(12), 0, 0,
                     LV_COORD_MAX, LV_TEXT_FLAG_NONE);
    int32_t width = size.x + 2 * STAT_LEGEND_CONTROL_PADDING +
                    STAT_LEGEND_CONTROL_ICON_WIDTH +
                    STAT_LEGEND_CONTROL_ICON_GAP;
    return width < usable ? width : usable;
}

static void stat_legend_place_row(stat_chart_t *chart, size_t first,
                                  size_t end, size_t visible_count,
                                  int row, int32_t used,
                                  int32_t usable, int32_t control_width,
                                  lv_obj_t *control)
{
    int32_t x = STAT_LEGEND_SIDE_PADDING + (usable - used) / 2;
    for (size_t i = first; i < end; i++) {
        lv_obj_t *obj = i < visible_count ?
                        chart->legend_rows[i] : control;
        int32_t width = i < visible_count ?
                        chart->legend_widths[i] : control_width;
        if (width > usable) width = usable;
        if (obj) lv_obj_set_pos(obj, x,
            chart->legend_start + row * STAT_LEGEND_ROW_HEIGHT);
        x += width + STAT_LEGEND_ITEM_GAP;
    }
}

static int stat_legend_rows_for(stat_chart_t *chart, size_t count,
                                int32_t control_width, lv_obj_t *control,
                                bool place)
{
    int32_t usable = lv_obj_get_width(chart->root) -
                     2 * STAT_LEGEND_SIDE_PADDING;
    int32_t x = STAT_LEGEND_SIDE_PADDING;
    int row = 0;
    size_t row_start = 0;
    size_t total = count + (control_width > 0 ? 1u : 0u);
    for (size_t i = 0; i < total; i++) {
        int32_t width = i < count ? chart->legend_widths[i] : control_width;
        if (width > usable) width = usable;
        if (x > STAT_LEGEND_SIDE_PADDING &&
            x + width > STAT_LEGEND_SIDE_PADDING + usable) {
            if (place) stat_legend_place_row(chart, row_start, i, count, row,
                x - STAT_LEGEND_SIDE_PADDING - STAT_LEGEND_ITEM_GAP,
                usable, control_width, control);
            row++;
            x = STAT_LEGEND_SIDE_PADDING;
            row_start = i;
        }
        x += width + STAT_LEGEND_ITEM_GAP;
    }
    if (!total) return 0;
    if (place) stat_legend_place_row(chart, row_start, total, count, row,
        x - STAT_LEGEND_SIDE_PADDING - STAT_LEGEND_ITEM_GAP,
        usable, control_width, control);
    return row + 1;
}

static void stat_legend_more_text(char *output, size_t size, size_t hidden)
{
    snprintf(output, size, "%s (%u)",
             i18n_get(I18N_CHART_LEGEND_MORE), (unsigned)hidden);
}

static void stat_legend_layout(stat_chart_t *chart, bool update_parent)
{
    /* LVGL applies size changes during layout. Read the actual chart width
     * before fitting rows, and commit the new height before the card reads it. */
    lv_obj_update_layout(chart->root);
    int32_t usable = lv_obj_get_width(chart->root) -
                     2 * STAT_LEGEND_SIDE_PADDING;
    int full_rows = stat_legend_rows_for(chart, chart->legend_count,
                                         0, NULL, false);
    bool overflow = !chart->show_all_legend &&
                    full_rows > STAT_LEGEND_MAX_ROWS;
    size_t visible = chart->legend_count;
    char text[96];
    int32_t control_width = 0;
    lv_obj_t *control = NULL;
    if (overflow && !chart->legend_expanded) {
        for (size_t candidate = chart->legend_count; candidate > 0;) {
            candidate--;
            stat_legend_more_text(text, sizeof(text),
                                  chart->legend_count - candidate);
            int32_t width = stat_legend_control_width(text, usable);
            if (stat_legend_rows_for(chart, candidate, width, NULL, false) <=
                STAT_LEGEND_MAX_ROWS) {
                visible = candidate;
                control_width = width;
                control = chart->legend_more;
                break;
            }
        }
        lv_obj_t *label = lv_obj_get_child(chart->legend_more, 0);
        ui_i18n_label_set_text(label, text);
    } else if (overflow) {
        control_width = stat_legend_control_width(
            i18n_get(I18N_CHART_LEGEND_LESS), usable);
        control = chart->legend_less;
    }
    for (size_t i = 0; i < chart->legend_count; i++) {
        if (i < visible) lv_obj_remove_flag(chart->legend_rows[i],
                                            LV_OBJ_FLAG_HIDDEN);
        else lv_obj_add_flag(chart->legend_rows[i], LV_OBJ_FLAG_HIDDEN);
    }
    if (chart->legend_more)
        lv_obj_add_flag(chart->legend_more, LV_OBJ_FLAG_HIDDEN);
    if (chart->legend_less)
        lv_obj_add_flag(chart->legend_less, LV_OBJ_FLAG_HIDDEN);
    if (control) {
        lv_obj_set_width(control, control_width);
        lv_obj_t *label = lv_obj_get_child(control, 0);
        lv_obj_set_width(label, control_width -
            2 * STAT_LEGEND_CONTROL_PADDING -
            STAT_LEGEND_CONTROL_ICON_WIDTH -
            STAT_LEGEND_CONTROL_ICON_GAP);
        lv_obj_set_pos(label, STAT_LEGEND_CONTROL_PADDING,
            (STAT_LEGEND_ROW_HEIGHT -
             lv_font_get_line_height(ha_ui_font_regular(12))) / 2);
        lv_obj_t *icon = lv_obj_get_child(control, 1);
        lv_obj_set_pos(icon,
            control_width - STAT_LEGEND_CONTROL_PADDING -
                            STAT_LEGEND_CONTROL_ICON_WIDTH,
            (STAT_LEGEND_ROW_HEIGHT -
             lv_font_get_line_height(&ha_font_mdi_14)) / 2);
        lv_obj_remove_flag(control, LV_OBJ_FLAG_HIDDEN);
    }
    int rows = stat_legend_rows_for(chart, visible, control_width,
                                    control, true);
    int32_t old_height = lv_obj_get_height(chart->root);
    int32_t new_height = chart->legend_start +
                         rows * STAT_LEGEND_ROW_HEIGHT;
    lv_obj_set_height(chart->root, new_height);
    lv_obj_update_layout(chart->root);
    if (update_parent && old_height != new_height) {
        lv_obj_t *parent = lv_obj_get_parent(chart->root);
        if (parent) {
            lv_obj_update_layout(parent);
            lv_obj_set_height(parent, lv_obj_get_height(parent) +
                                     new_height - old_height);
            lv_obj_update_layout(parent);
        }
    }
}

static void stat_legend_expand_cb(lv_event_t *event)
{
    stat_chart_t *chart = lv_event_get_user_data(event);
    if (!chart) return;
    chart->legend_expanded = !chart->legend_expanded;
    stat_legend_layout(chart, true);
}

static lv_obj_t *stat_legend_control_create(stat_chart_t *chart,
                                             const char *text,
                                             const char *symbol,
                                             lv_color_t color)
{
    lv_obj_t *button = lv_obj_create(chart->root);
    if (!button) return NULL;
    lv_obj_remove_style_all(button);
    lv_obj_set_height(button, STAT_LEGEND_ROW_HEIGHT);
    lv_obj_set_style_radius(button, STAT_LEGEND_ROW_HEIGHT / 2, 0);
    lv_obj_set_style_bg_color(button, color, 0);
    lv_obj_set_style_bg_opa(button, LV_OPA_20, 0);
    lv_obj_add_flag(button, LV_OBJ_FLAG_CLICKABLE);
    lv_obj_add_event_cb(button, stat_legend_expand_cb, LV_EVENT_CLICKED, chart);
    lv_obj_t *label = lv_label_create(button);
    if (!label) return NULL;
    ui_i18n_label_set_text(label, text);
    lv_obj_set_style_text_font(label, ha_ui_font_regular(12), 0);
    lv_obj_set_style_text_color(label, color, 0);
    lv_obj_remove_flag(label, LV_OBJ_FLAG_CLICKABLE);
    lv_obj_t *icon = lv_label_create(button);
    if (!icon) return NULL;
    lv_label_set_text(icon, symbol);
    lv_obj_set_size(icon, STAT_LEGEND_CONTROL_ICON_WIDTH,
                    lv_font_get_line_height(&ha_font_mdi_14));
    lv_obj_set_style_text_font(icon, &ha_font_mdi_14, 0);
    lv_obj_set_style_text_color(icon, color, 0);
    lv_obj_remove_flag(icon, LV_OBJ_FLAG_CLICKABLE);
    return button;
}

lv_obj_t *ha_statistics_chart_create(lv_obj_t *parent,
                                     const ha_statistics_chart_config_t *config)
{
    if (!parent || !config || !config->entities || !config->entity_count ||
        config->entity_count > STAT_MAX_ENTITIES) return NULL;
    stat_chart_t *chart = calloc(1, sizeof(*chart));
    if (!chart) return NULL;
    chart->series = heap_caps_calloc(STAT_MAX_SERIES,
        sizeof(*chart->series), MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
    if (stat_is_line(config->chart_type))
        chart->line_work = heap_caps_malloc(sizeof(*chart->line_work),
            MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
    if (!chart->series || (stat_is_line(config->chart_type) &&
                           !chart->line_work)) {
        stat_free(chart);
        return NULL;
    }
    chart->chart_type = config->chart_type;
    chart->entity_count = config->entity_count;
    for (size_t i = 0; i < config->entity_count; i++) {
        const ha_statistics_chart_entity_t *entity = &config->entities[i];
        const char *name = entity->name ? entity->name : entity->id;
        chart->entity_names[i] = strdup(name ? name : "");
        if (!chart->entity_names[i]) { stat_free(chart); return NULL; }
        chart->entity_has_precision[i] = entity->has_display_precision;
        chart->entity_precision[i] = entity->display_precision;
        chart->entity_integer_step[i] = entity->integer_step_and_state;
    }
    if (config->unit) {
        chart->unit = strdup(config->unit);
        if (!chart->unit) { stat_free(chart); return NULL; }
    }
    chart->hidden_entity_mask = config->hidden_entity_mask;
    chart->hidden_stat_type_mask = config->hidden_stat_type_mask;
    chart->legend_toggle = config->legend_toggle;
    chart->legend_user_data = config->legend_user_data;
    chart->logarithmic = config->raw_mode && config->logarithmic_scale;
    chart->raw_mode = config->raw_mode;
    chart->empty_mode = config->empty_text != NULL;
    chart->has_min_y_axis = config->has_min_y_axis;
    chart->has_max_y_axis = config->has_max_y_axis;
    chart->min_y_axis = config->min_y_axis;
    chart->max_y_axis = config->max_y_axis;
    chart->center_bars = chart->raw_mode || !config->period ||
        strcmp(config->period, "5minute") == 0 ||
        strcmp(config->period, "hour") == 0;
    uint32_t types = config->stat_types ? config->stat_types : HA_STAT_ALL_TYPES;
    int64_t now_ms = config->end_time > 0 ? (int64_t)config->end_time * 1000
                                          : (int64_t)time(NULL) * 1000;
    int64_t statistics_end_ms = config->statistics_end_ms > 0
        ? config->statistics_end_ms : now_ms;
    if (statistics_end_ms > now_ms) statistics_end_ms = now_ms;
    bool ok = true;
    const uint32_t *type_order = config->stat_type_order
        ? config->stat_type_order : stat_type_order;
    size_t type_count = config->stat_type_order
        ? config->stat_type_count : 6;
    if (type_count > 6) type_count = 6;
    for (size_t i = 0; i < config->entity_count && ok; i++) {
        const ha_statistics_chart_entity_t *entity = &config->entities[i];
        if (entity->point_count && !entity->points) { ok = false; break; }
        ok = stat_transform_entity(chart, entity, i, types,
                                   type_order, type_count,
                                   statistics_end_ms, now_ms,
                                   config->hide_legend);
    }
    size_t populated_entities = 0;
    size_t last_entity = SIZE_MAX;
    for (size_t i = 0; i < chart->series_count; i++) {
        stat_series_t *series = &chart->series[i];
        if (series->entity != last_entity) {
            populated_entities++;
            last_entity = series->entity;
        }
    }
    chart->entity_count = populated_entities;
    if (populated_entities == 1) {
        for (size_t i = 0; i < chart->series_count; i++) {
            stat_series_t *series = &chart->series[i];
            series->hidden |= (chart->hidden_stat_type_mask & series->type) != 0;
        }
    }
    chart->all_series_hidden = chart->series_count > 0;
    for (size_t i = 0; i < chart->series_count; i++)
        if (!chart->series[i].hidden) {
            chart->all_series_hidden = false;
            break;
        }
    if (ok && chart->series_count > 1 &&
        chart->chart_type == HA_STAT_CHART_LINE_STACK)
        ok = stat_align_lines(chart);
    if (ok && chart->series_count && chart->chart_type == HA_STAT_CHART_BAR_STACK)
        ok = stat_align_bars(chart);
    if (!ok) { stat_free(chart); return NULL; }
    stat_stack(chart);
    stat_build_legend(chart, config);
    if (!stat_is_line(chart->chart_type) && !stat_collect_bar_times(chart)) {
        stat_free(chart);
        return NULL;
    }
    if (!stat_is_line(chart->chart_type) &&
        !stat_collect_bar_ranges(chart, config, now_ms)) {
        stat_free(chart);
        return NULL;
    }
    if (chart->chart_type == HA_STAT_CHART_BAR && !chart->raw_mode &&
        !stat_fill_bar_gaps(chart, config->period)) {
        stat_free(chart);
        return NULL;
    }
    const bool landscape = bsp_lcd_is_landscape();
    const bool bar_chart = !stat_is_line(chart->chart_type);
    if (bar_chart) {
        size_t max_visible_groups = landscape
            ? STAT_BAR_VISIBLE_GROUPS_LANDSCAPE
            : STAT_BAR_VISIBLE_GROUPS_PORTRAIT;
        chart->bar_visible_groups = chart->raw_mode ? chart->bar_time_count :
            chart->bar_time_count < max_visible_groups ? chart->bar_time_count :
            max_visible_groups;
        if (!chart->bar_visible_groups) chart->bar_visible_groups = 1;
        if (chart->bar_time_count)
            chart->bar_anchor_index = chart->bar_time_count - 1;
    }
    int digits = 1;
    double step = 1;
    stat_axis(chart, config, &digits, &step);
    stat_line_time_range(chart, config, now_ms);

    snprintf(chart->period, sizeof(chart->period), "%s",
             config->period ? config->period : "");
    chart->full_x_min = chart->x_min;
    chart->full_x_max = chart->x_max;
    chart->visible_span = chart->full_x_max - chart->full_x_min;
    /* The initial bar window and its Y range both start at the newest group. */
    int width = landscape ? HA_STAT_CHART_WIDTH_LANDSCAPE
                          : HA_STAT_CHART_WIDTH_PORTRAIT;
    int height = landscape ? HA_STAT_CHART_HEIGHT_LANDSCAPE
                           : HA_STAT_CHART_HEIGHT_PORTRAIT;
    bool has_title = config->title && config->title[0];
    bool has_unit = config->unit && config->unit[0];
    int32_t title_y, unit_y, plot_top;
    stat_header_layout(has_title, has_unit,
                       &title_y, &unit_y, &plot_top);
    size_t legend_count = chart->legend_count;
    int base_height = height;
    int legend_start = base_height -
                       ha_statistics_chart_legend_gap_reduction();
    chart->tooltip_anchor_y = legend_start;
    height = legend_start;
    lv_obj_t *root = lv_obj_create(parent);
    if (!root) { stat_free(chart); return NULL; }
    chart->root = root;
    chart->legend_start = legend_start;
    chart->legend_expanded = config->expand_legend;
    chart->show_all_legend = config->show_all_legend;
    lv_obj_set_size(root, width, height);
    lv_obj_set_style_pad_all(root, 0, 0);
    lv_obj_set_style_border_width(root, 0, 0);
    lv_obj_set_style_bg_opa(root, LV_OPA_TRANSP, 0);
    lv_obj_set_style_text_color(root, lv_color_hex(light_detail_theme_color(
        0xE1E1E1, LIGHT_DETAIL_LIGHT_TEXT_PRIMARY)), 0);
    lv_obj_remove_flag(root, LV_OBJ_FLAG_SCROLLABLE);
    lv_obj_set_user_data(root, chart);
    lv_obj_add_event_cb(root, stat_delete_cb, LV_EVENT_DELETE, chart);
    lv_obj_t *title = NULL;
    if (has_title) {
        title = lv_label_create(root);
        if (!title) { lv_obj_delete(root); return NULL; }
        ui_i18n_label_set_text(title, config->title);
        lv_obj_set_style_text_font(title, ha_ui_font_regular(16), 0);
        lv_obj_set_size(title, width - STAT_TITLE_LEFT - 12,
                        lv_font_get_line_height(ha_ui_font_regular(16)));
        lv_label_set_long_mode(title, LV_LABEL_LONG_MODE_DOTS);
        lv_obj_set_pos(title, STAT_TITLE_LEFT, title_y);
    }

    int plot_bottom = base_height - (landscape ? 33 : 32);
    lv_color_t axis_text = lv_color_hex(light_detail_theme_color(
        0xAAB0B5, LIGHT_DETAIL_LIGHT_TEXT_SECONDARY));
    chart->plot_top = plot_top;
    chart->plot_bottom = plot_bottom;
    chart->y_digits = digits;
    int label_width = stat_update_y_labels(chart);
    if (!label_width && !chart->below_y_axis_minimum && !chart->empty_mode) {
        lv_obj_delete(root);
        return NULL;
    }
    int plot_left = chart->empty_mode || chart->below_y_axis_minimum
        ? 6 : label_width + 10;
    int plot_right = width - 12;
    if (bar_chart && chart->bar_time_count && chart->series_count &&
        !chart->raw_mode) {
        int32_t plot_width = plot_right - plot_left;
        for (int attempt = 0; attempt < 32; attempt++) {
            stat_bar_geometry_t geometry = stat_bar_geometry(chart, plot_width);
            size_t fit = geometry.drawn_width < plot_width
                ? 1 + (plot_width - geometry.drawn_width) / geometry.stride : 1;
            if (fit >= chart->bar_visible_groups) break;
            chart->bar_visible_groups = fit;
        }
        chart->bar_stride_px = stat_bar_geometry(chart, plot_width).stride;
    }
    lv_obj_t *plot = lv_obj_create(root);
    if (!plot) { lv_obj_delete(root); return NULL; }
    chart->plot = plot;
    chart->plot_left = plot_left;
    chart->plot_bottom = plot_bottom;
    lv_obj_remove_style_all(plot);
    lv_obj_set_pos(plot, plot_left, plot_top);
    lv_obj_set_size(plot, plot_right - plot_left, plot_bottom - plot_top);
    lv_obj_t *indicator = lv_line_create(root);
    if (!indicator) { lv_obj_delete(root); return NULL; }
    chart->tooltip_indicator = indicator;
    chart->tooltip_indicator_points[0] =
        (lv_point_precise_t){ .x = 1, .y = 0 };
    chart->tooltip_indicator_points[1] =
        (lv_point_precise_t){ .x = 1, .y = plot_bottom - plot_top - 1 };
    lv_line_set_points(indicator, chart->tooltip_indicator_points, 2);
    lv_obj_set_pos(indicator, plot_left, plot_top);
    lv_obj_set_size(indicator, 2, plot_bottom - plot_top);
    lv_obj_set_style_line_color(indicator, lv_color_hex(0x4269D0), 0);
    lv_obj_set_style_line_width(indicator, 2, 0);
    lv_obj_set_style_line_dash_width(indicator, 4, 0);
    lv_obj_set_style_line_dash_gap(indicator, 4, 0);
    lv_obj_set_style_line_opa(indicator, LV_OPA_COVER, 0);
    lv_obj_remove_flag(indicator, LV_OBJ_FLAG_CLICKABLE |
                                LV_OBJ_FLAG_SCROLLABLE);
    lv_obj_add_flag(indicator, LV_OBJ_FLAG_HIDDEN);
    if (bar_chart ? chart->bar_time_count > chart->bar_visible_groups :
        chart->visible_span < chart->full_x_max - chart->full_x_min) {
        lv_obj_add_flag(plot, LV_OBJ_FLAG_SCROLLABLE | LV_OBJ_FLAG_CLICKABLE);
        lv_obj_set_scroll_dir(plot, LV_DIR_HOR);
        lv_obj_set_scrollbar_mode(plot, LV_SCROLLBAR_MODE_OFF);
        lv_obj_remove_flag(plot, LV_OBJ_FLAG_SCROLL_ELASTIC);
        int32_t plot_width = plot_right - plot_left;
        int32_t content_width;
        if (bar_chart) {
            size_t travel = chart->bar_time_count - chart->bar_visible_groups;
            content_width = (int32_t)fmin(30000,
                (double)plot_width + (double)travel * chart->bar_stride_px);
        } else {
            int64_t full_span = chart->full_x_max - chart->full_x_min;
            double ratio = (double)full_span / chart->visible_span;
            content_width = (int32_t)fmin(30000,
                ceil(plot_width * ratio));
        }
        if (content_width <= plot_width) content_width = plot_width + 1;
        chart->bar_scroll_max = content_width - plot_width;
        lv_obj_t *extent = lv_obj_create(plot);
        if (!extent) { lv_obj_delete(root); return NULL; }
        chart->scroll_extent = extent;
        lv_obj_remove_style_all(extent);
        lv_obj_set_size(extent, 1, 1);
        lv_obj_set_pos(extent, content_width - 1, 0);
        lv_obj_remove_flag(extent, LV_OBJ_FLAG_SCROLLABLE | LV_OBJ_FLAG_CLICKABLE);
    } else {
        lv_obj_remove_flag(plot, LV_OBJ_FLAG_SCROLLABLE | LV_OBJ_FLAG_CLICKABLE);
    }
    lv_obj_add_event_cb(plot, stat_draw_cb, LV_EVENT_DRAW_MAIN, chart);
    if (!chart->empty_mode) {
        lv_obj_add_flag(plot, LV_OBJ_FLAG_CLICKABLE);
        lv_obj_add_event_cb(plot, stat_tooltip_plot_press_cb, LV_EVENT_PRESSED, chart);
        lv_obj_add_event_cb(plot, stat_tooltip_plot_press_cb, LV_EVENT_PRESSING, chart);
        lv_obj_add_event_cb(plot, stat_tooltip_click_cb, LV_EVENT_CLICKED, chart);
    }
    /* set_size updates styles first; coordinates become current after layout. */
    lv_obj_update_layout(plot);
    if (!bar_chart) stat_time_ticks(chart, chart->period);
    if (bar_chart && !chart->raw_mode && chart->series_count &&
        lv_obj_get_width(plot) > 2) {
        stat_bar_geometry_t geometry = stat_bar_geometry(chart,
            lv_obj_get_width(plot));
        chart->bar_stride_px = geometry.stride;
        /* Keep the rightmost group completely inside the plot. */
        int32_t padding = geometry.right_reach + 1;
        chart->bar_right_padding_px = padding < lv_obj_get_width(plot) - 2
            ? padding : lv_obj_get_width(plot) - 2;
    }
    if (stat_is_line(chart->chart_type) && !stat_prepare_vectors(chart)) {
        lv_obj_delete(root);
        return NULL;
    }
    const bool dynamic_x_axis = chart->visible_span <
        chart->full_x_max - chart->full_x_min || bar_chart;
    char buffer[48];
    for (size_t i = 0; i < (dynamic_x_axis ? STAT_MAX_X_TICKS : chart->x_tick_count); i++) {
        if (dynamic_x_axis) {
            lv_obj_t *label = lv_label_create(root);
            if (!label) { lv_obj_delete(root); return NULL; }
            chart->x_labels[i] = label;
            lv_obj_set_style_text_font(label, ha_ui_font_regular(12), 0);
            lv_obj_set_style_text_color(label, axis_text, 0);
            if (bar_chart && !chart->raw_mode) {
                lv_label_set_long_mode(label, LV_LABEL_LONG_MODE_DOTS);
                lv_obj_set_style_text_align(label, LV_TEXT_ALIGN_CENTER, 0);
            }
            lv_obj_add_flag(label, LV_OBJ_FLAG_HIDDEN);
            continue;
        }
        int64_t t = chart->x_ticks[i];
        stat_format_time(buffer, sizeof(buffer), t,
                         chart->x_max - chart->x_min, config->period,
                         chart->raw_mode);
        lv_obj_t *label = lv_label_create(root);
        if (!label) { lv_obj_delete(root); return NULL; }
        chart->x_labels[i] = label;
        ui_i18n_label_set_text(label, buffer);
        lv_obj_set_style_text_font(label, ha_ui_font_regular(12), 0);
        lv_obj_set_style_text_color(label, axis_text, 0);
        lv_obj_update_layout(label);
    }
    if (!dynamic_x_axis) {
        stat_layout_x_labels(chart);
        if (chart->below_y_axis_minimum)
            for (size_t i = 0; i < STAT_MAX_X_TICKS; i++)
                if (chart->x_labels[i])
                    lv_obj_add_flag(chart->x_labels[i], LV_OBJ_FLAG_HIDDEN);
    }
    if (dynamic_x_axis) {
        if (chart->bar_scroll_max) {
            lv_obj_add_event_cb(plot, stat_bar_scroll_cb, LV_EVENT_SCROLL, chart);
            lv_obj_update_layout(plot);
            int32_t initial_scroll;
            if (bar_chart) {
                size_t base = chart->bar_visible_groups - 1;
                size_t travel = chart->bar_time_count - 1 - base;
                double desired = chart->bar_time_count - 1;
                if (config->bar_view_end_ms > 0)
                    desired = stat_bar_time_position(chart,
                                                     config->bar_view_end_ms);
                if (desired < base) desired = base;
                initial_scroll = travel ? (int32_t)lround(
                    (desired - base) / travel * chart->bar_scroll_max) : 0;
            } else {
                int64_t travel = chart->full_x_max - chart->full_x_min -
                                 chart->visible_span;
                initial_scroll = travel > 0 ? (int32_t)llround(
                    (double)(chart->x_min - chart->full_x_min) /
                    travel * chart->bar_scroll_max) : 0;
            }
            lv_obj_scroll_to_x(plot, initial_scroll, LV_ANIM_OFF);
        }
        stat_update_bar_window(chart, true);
    }
    if (has_unit) {
        lv_obj_t *unit = lv_label_create(root);
        if (!unit) { lv_obj_delete(root); return NULL; }
        chart->unit_label = unit;
        ui_i18n_label_set_text(unit, config->unit);
        lv_obj_set_style_text_font(unit, ha_ui_font_regular(14), 0);
        lv_obj_set_style_text_color(unit, axis_text, 0);
        lv_obj_set_pos(unit, chart->plot_left, unit_y);
        lv_obj_set_size(unit, width - chart->plot_left - 12,
                        lv_font_get_line_height(ha_ui_font_regular(14)));
        lv_label_set_long_mode(unit, LV_LABEL_LONG_MODE_DOTS);
    }
    if (chart->empty_mode) {
        lv_obj_t *empty = lv_label_create(root);
        if (!empty) { lv_obj_delete(root); return NULL; }
        chart->empty_label = empty;
        lv_obj_set_width(empty, (plot_right - plot_left) * 4 / 5);
        lv_label_set_long_mode(empty, LV_LABEL_LONG_WRAP);
        lv_obj_set_style_text_font(empty, ha_ui_font_regular(14), 0);
        lv_obj_set_style_text_color(empty, axis_text, 0);
        lv_obj_set_style_text_align(empty, LV_TEXT_ALIGN_LEFT, 0);
        ui_i18n_label_set_text(empty, config->empty_text);
        lv_obj_update_layout(empty);
        lv_obj_set_pos(empty,
            plot_left + (plot_right - plot_left - lv_obj_get_width(empty)) / 2,
            plot_top + (plot_bottom - plot_top - lv_obj_get_height(empty)) / 2);
    }
    for (size_t i = 0; i < legend_count; i++) {
        stat_legend_item_t *item = &chart->legend_items[i];
        size_t entity_index = item->entity_index;
        const ha_statistics_chart_entity_t *entity = &config->entities[entity_index];
        const stat_series_t *series = &chart->series[item->series_index];
        bool hidden = item->stat_type == 0
            ? (chart->hidden_entity_mask & (1u << entity_index)) != 0
            : series->hidden;
        lv_obj_t *row = lv_obj_create(root);
        if (!row) { lv_obj_delete(root); return NULL; }
        chart->legend_rows[i] = row;
        lv_obj_remove_style_all(row);
        lv_obj_set_height(row, STAT_LEGEND_ROW_HEIGHT);
        lv_obj_add_flag(row, LV_OBJ_FLAG_CLICKABLE);
        lv_obj_remove_flag(row, LV_OBJ_FLAG_SCROLLABLE);
        lv_obj_add_event_cb(row, stat_legend_toggle_cb, LV_EVENT_CLICKED,
                            item);
        lv_obj_add_event_cb(row, stat_legend_toggle_cb,
                            LV_EVENT_LONG_PRESSED, item);
        lv_obj_add_event_cb(row, stat_legend_toggle_cb,
                            LV_EVENT_RELEASED, item);
        lv_obj_t *toggle = lv_obj_create(row);
        lv_obj_t *label = lv_label_create(row);
        if (!toggle || !label) { lv_obj_delete(root); return NULL; }
        item->label = label;
        lv_obj_remove_style_all(toggle);
        lv_obj_set_size(toggle, 22, 22);
        lv_obj_set_pos(toggle, 0, 1);
        lv_obj_remove_flag(toggle, LV_OBJ_FLAG_CLICKABLE);
        lv_obj_t *icon = lv_obj_create(toggle);
        if (!icon) { lv_obj_delete(root); return NULL; }
        lv_obj_remove_style_all(icon);
        lv_obj_set_size(icon, 16, 16);
        lv_obj_center(icon);
        lv_obj_set_style_radius(icon, LV_RADIUS_CIRCLE, 0);
        lv_obj_set_style_border_width(icon, hidden ? 2 : 0, 0);
        lv_obj_set_style_border_color(icon, axis_text, 0);
        lv_obj_set_style_bg_color(icon, series->color, 0);
        lv_obj_set_style_bg_opa(icon, hidden ? LV_OPA_TRANSP :
            stat_series_marker_opa(series, bar_chart), 0);
        lv_obj_remove_flag(icon, LV_OBJ_FLAG_CLICKABLE);
        if (!hidden) {
            lv_obj_t *check = lv_label_create(toggle);
            if (!check) { lv_obj_delete(root); return NULL; }
            lv_label_set_text(check, LV_SYMBOL_OK);
            lv_obj_set_style_text_color(check,
                lv_color_hex(light_detail_theme_color(0x1C1C1C, 0xFFFFFF)), 0);
            lv_obj_center(check);
            lv_obj_remove_flag(check, LV_OBJ_FLAG_CLICKABLE);
        }
        if (chart->entity_count == 1 && !chart->raw_mode) {
            lv_label_set_text_fmt(label, "%s (%s)",
                entity->name ? entity->name : entity->id,
                stat_type_name(item->stat_type));
        } else {
            ui_i18n_label_set_text(label,
                entity->name ? entity->name : entity->id);
        }
        lv_obj_set_style_text_font(label, ha_ui_font_regular(12), 0);
        lv_obj_set_style_text_color(label, axis_text, 0);
        lv_obj_set_style_text_opa(label, hidden ? LV_OPA_50 : LV_OPA_COVER, 0);
        lv_obj_update_layout(label);
        int natural_width = lv_obj_get_width(label);
        int row_width = natural_width + 26;
        int max_width = width - 2 * STAT_LEGEND_SIDE_PADDING;
        if (row_width < STAT_LEGEND_MIN_HIT_WIDTH)
            row_width = STAT_LEGEND_MIN_HIT_WIDTH;
        if (row_width > max_width) row_width = max_width;
        int label_width = row_width - 26;
        if (label_width < 1) label_width = 1;
        lv_obj_set_size(label, label_width,
                        lv_font_get_line_height(ha_ui_font_regular(12)));
        lv_label_set_long_mode(label, LV_LABEL_LONG_MODE_DOTS);
        lv_obj_set_pos(label, 26, 3);
        lv_obj_remove_flag(label, LV_OBJ_FLAG_CLICKABLE);
        lv_obj_set_width(row, row_width);
        chart->legend_widths[i] = row_width;
    }
    if (!chart->show_all_legend) {
        char more_text[96];
        stat_legend_more_text(more_text, sizeof(more_text), 0);
        chart->legend_more = stat_legend_control_create(chart,
            more_text, MDI_SYMBOL_CHEVRON_DOWN, axis_text);
        chart->legend_less = stat_legend_control_create(chart,
            i18n_get(I18N_CHART_LEGEND_LESS), MDI_SYMBOL_CHEVRON_UP, axis_text);
        if (!chart->legend_more || !chart->legend_less) {
            lv_obj_delete(root);
            return NULL;
        }
    }
    stat_legend_layout(chart, false);
    if (chart->empty_mode) return root;
    lv_obj_t *tooltip = lv_obj_create(lv_obj_get_screen(root));
    if (!tooltip) { lv_obj_delete(root); return NULL; }
    chart->tooltip = tooltip;
    lv_obj_add_event_cb(tooltip, stat_tooltip_delete_cb, LV_EVENT_DELETE,
                        chart);
    int32_t screen_width = lv_obj_get_width(lv_obj_get_screen(root));
    int32_t card_width = lv_obj_get_width(parent);
    if (card_width <= 0) card_width = lv_obj_get_width(root);
    lv_obj_set_size(tooltip, LV_MIN(card_width, screen_width - 8), 50);
    lv_obj_set_style_pad_all(tooltip, 0, 0);
    lv_obj_set_style_border_width(tooltip, 0, 0);
    lv_obj_set_style_radius(tooltip, 8, 0);
    lv_obj_set_style_bg_color(tooltip, lv_color_hex(light_detail_theme_color(
        0x4A4D52, LIGHT_DETAIL_LIGHT_BG)), 0);
    lv_obj_set_style_bg_opa(tooltip, LV_OPA_COVER, 0);
    lv_obj_set_style_shadow_width(tooltip, 0, 0);
    lv_obj_remove_flag(tooltip, LV_OBJ_FLAG_SCROLLABLE);
    lv_obj_set_scrollbar_mode(tooltip, LV_SCROLLBAR_MODE_OFF);
    lv_obj_add_flag(tooltip, LV_OBJ_FLAG_HIDDEN);
    lv_indev_t *indev = lv_indev_get_next(NULL);
    while (indev) {
        if (lv_indev_get_type(indev) == LV_INDEV_TYPE_POINTER) {
            chart->tooltip_indev = indev;
            lv_indev_add_event_cb(indev, stat_tooltip_indev_pressed_cb,
                                  LV_EVENT_PRESSED, chart);
            break;
        }
        indev = lv_indev_get_next(indev);
    }
    return root;
}

void ha_statistics_chart_apply_theme(lv_obj_t *chart_root)
{
    if (!chart_root) return;
    stat_chart_t *chart = lv_obj_get_user_data(chart_root);
    if (!chart || chart->root != chart_root) return;

    lv_color_t primary = lv_color_hex(light_detail_theme_color(
        0xE1E1E1, LIGHT_DETAIL_LIGHT_TEXT_PRIMARY));
    lv_color_t secondary = lv_color_hex(light_detail_theme_color(
        0xAAB0B5, LIGHT_DETAIL_LIGHT_TEXT_SECONDARY));
    lv_color_t check_color = lv_color_hex(light_detail_theme_color(
        0x1C1C1C, 0xFFFFFF));
    lv_obj_set_style_text_color(chart_root, primary, 0);
    if (chart->unit_label)
        lv_obj_set_style_text_color(chart->unit_label, secondary, 0);
    if (chart->empty_label)
        lv_obj_set_style_text_color(chart->empty_label, secondary, 0);
    for (size_t i = 0; i < STAT_MAX_TICKS; i++)
        if (chart->y_labels[i])
            lv_obj_set_style_text_color(chart->y_labels[i], secondary, 0);
    for (size_t i = 0; i < STAT_MAX_X_TICKS; i++)
        if (chart->x_labels[i])
            lv_obj_set_style_text_color(chart->x_labels[i], secondary, 0);

    for (size_t i = 0; i < chart->legend_count; i++) {
        lv_obj_t *row = chart->legend_rows[i];
        if (!row) continue;
        if (chart->legend_items[i].label)
            lv_obj_set_style_text_color(chart->legend_items[i].label,
                                        secondary, 0);
        lv_obj_t *toggle = lv_obj_get_child(row, 0);
        if (!toggle) continue;
        lv_obj_t *marker = lv_obj_get_child(toggle, 0);
        if (marker) lv_obj_set_style_border_color(marker, secondary, 0);
        lv_obj_t *check = lv_obj_get_child(toggle, 1);
        if (check) lv_obj_set_style_text_color(check, check_color, 0);
    }
    lv_obj_t *controls[] = {chart->legend_more, chart->legend_less};
    for (size_t i = 0; i < sizeof(controls) / sizeof(controls[0]); i++) {
        lv_obj_t *control = controls[i];
        if (!control) continue;
        lv_obj_set_style_bg_color(control, secondary, 0);
        for (uint32_t j = 0; j < lv_obj_get_child_count(control); j++)
            lv_obj_set_style_text_color(lv_obj_get_child(control, j),
                                        secondary, 0);
    }
    if (chart->tooltip) stat_tooltip_hide(chart);
    if (chart->plot) lv_obj_invalidate(chart->plot);
}

int64_t ha_statistics_chart_bar_view_end_ms(const lv_obj_t *chart_root)
{
    if (!chart_root) return 0;
    const stat_chart_t *chart = lv_obj_get_user_data((lv_obj_t *)chart_root);
    if (!chart) return 0;
    if (!stat_is_line(chart->chart_type)) {
        if (!chart->bar_time_count || chart->bar_anchor_index >=
            (double)(chart->bar_time_count - 1) - 0.001) return 0;
        size_t index = (size_t)floor(chart->bar_anchor_index);
        if (index + 1 >= chart->bar_time_count)
            return chart->bar_times[index];
        double fraction = chart->bar_anchor_index - index;
        return chart->bar_times[index] + (int64_t)llround(fraction *
            (chart->bar_times[index + 1] - chart->bar_times[index]));
    }
    if (chart->x_max >= chart->full_x_max) return 0;
    return chart->x_max;
}

bool ha_statistics_chart_legend_expanded(const lv_obj_t *chart_root)
{
    if (!chart_root) return false;
    const stat_chart_t *chart = lv_obj_get_user_data((lv_obj_t *)chart_root);
    return chart && chart->legend_expanded;
}
