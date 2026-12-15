#include "ha_statistics_graph_card.h"

#include "ha_statistics_chart.h"
#include "app.h"
#include "bsp_lcd.h"
#include "esp_lvgl_port.h"
#include "esp_heap_caps.h"
#include "esp_log.h"
#include "freertos/task.h"
#include "ha_entity_store.h"
#include "ha_ui_font.h"
#include "ui_i18n.h"
#include "i18n.h"
#include "screen_theme.h"

#include <stdlib.h>
#include <stdio.h>
#include <string.h>
#include <time.h>
#include <math.h>

#define GRAPH_MAX_ENTITIES 12
#define GRAPH_DEFAULT_COLOR_COUNT 54
#define GRAPH_TARGET_ROWS_PER_CHUNK 400
#define GRAPH_REQUEST_TIMEOUT_MS 45000
#define GRAPH_QUEUE_RETRY_MS 100
#define GRAPH_NEXT_CHUNK_MS 250
#define GRAPH_MIN_VALID_EPOCH 1577836800 /* 2020-01-01 UTC */
#define GRAPH_HEADER_HORIZONTAL_PADDING 16
#define GRAPH_HEADER_VERTICAL_PADDING 6

typedef struct {
    lv_obj_t *root;
    lv_obj_t *chart_root;
    lv_timer_t *timer;
    lv_timer_t *live_timer;
    screen_statistics_graph_card_data_t config;
    cJSON *metadata;
    char *selected_unit_class;
    char *selected_unit;
    bool metadata_loaded;
    ha_entity_store_t *store;
    ha_entity_handle_t *entity_handles[GRAPH_MAX_ENTITIES];
    ha_statistics_bucket_t *buckets[GRAPH_MAX_ENTITIES];
    size_t bucket_counts[GRAPH_MAX_ENTITIES];
    ha_statistics_bucket_t *staging[GRAPH_MAX_ENTITIES];
    size_t staging_counts[GRAPH_MAX_ENTITIES];
    size_t staging_capacity[GRAPH_MAX_ENTITIES];
    size_t staging_total;
    int64_t staging_latest_start_ms;
    size_t total_points;
    int64_t latest_start_ms;
    uint32_t last_fetch_tick;
    uint32_t fetch_count;
    uint32_t normal_refresh_ms;
    uint8_t failure_count;
    uint8_t empty_retry_count;
    bool pending;
    bool waiting_for_clock;
    int request_id;
    time_t range_start;
    time_t range_end;
    time_t next_start;
    time_t chunk_end;
    uint16_t hidden_entity_mask;
    uint32_t hidden_stat_type_mask;
    lv_indev_t *legend_indev;
    bool legend_solo_latched;
    bool legend_released_since_solo;
} graph_card_t;

/* These buffers are needed only while rebuilding a chart. Keeping the full
 * 12-entity capacity on the callback task's stack leaves too little room for
 * the nested LVGL chart creation calls. */
typedef struct {
    ha_statistics_chart_entity_t entities[GRAPH_MAX_ENTITIES];
    char names[GRAPH_MAX_ENTITIES][HA_ENTITY_STORE_FRIENDLY_NAME_MAX];
    char units[GRAPH_MAX_ENTITIES][HA_ENTITY_STORE_UNIT_MAX];
    double current_values[GRAPH_MAX_ENTITIES];
    bool current_valid[GRAPH_MAX_ENTITIES];
    ha_entity_snapshot_t snapshot;
} graph_render_work_t;

static const char *TAG = "statistics_graph_card";
static graph_card_t *s_request_owner;
static void graph_render(graph_card_t *card);
static bool graph_legend_toggle(void *user_data, size_t entity_index,
                                uint32_t stat_type, uint32_t available_mask,
                                bool solo);
static void graph_legend_indev_cb(lv_event_t *event);
static const char *const default_types[] = {
    "change", "state", "sum", "min", "max", "mean"
};
static const uint32_t type_bits[] = {
    HA_STAT_CHANGE, HA_STAT_STATE, HA_STAT_SUM,
    HA_STAT_MIN, HA_STAT_MAX, HA_STAT_MEAN,
};
/* .frontend/src/resources/theme/color/color.globals.ts --color-1..54. */
static const uint32_t colors[GRAPH_DEFAULT_COLOR_COUNT] = {
    0x4269D0, 0xF4BD4A, 0xFF725C, 0x6CC5B0, 0xA463F2, 0xFF8AB7,
    0x9C6B4E, 0x97BBF5, 0x01AB63, 0x094BAD, 0xC99000, 0xD84F3E,
    0x49A28F, 0x048732, 0xD96895, 0x8043CE, 0x7599D1, 0x7A4C31,
    0x6989F4, 0xFFD444, 0xFF957C, 0x8FE9D3, 0x62CC71, 0xFFADDA,
    0xC884FF, 0xBADEFF, 0xBF8B6D, 0x927ACC, 0x97EE3F, 0xBF3947,
    0x9F5B00, 0xF48758, 0x8CAED6, 0xF2B94F, 0xEFF26E, 0xE43872,
    0xD9B100, 0x9D7A00, 0x698CFF, 0x00D27E, 0xD06800, 0x009F82,
    0xC49200, 0xCBE8FF, 0xFECDDF, 0xC27EB6, 0x8CD2CE, 0xC4B8D9,
    0xF883B0, 0xA49100, 0xF48800, 0x27D0DF, 0xA04A9B, 0x4269D0,
};

static const char *string_field(const cJSON *data, const char *key)
{
    if (!data) return NULL;
    const cJSON *field = cJSON_GetObjectItemCaseSensitive(data, key);
    return cJSON_IsString(field) ? field->valuestring : NULL;
}

static uint32_t requested_types(const screen_statistics_graph_card_data_t *data)
{
    if (!data->has_stat_types) return HA_STAT_ALL_TYPES;
    uint32_t bits = 0;
    for (size_t j = 0; j < data->stat_type_count; j++) {
        for (size_t i = 0; i < 6; i++) {
            if (strcmp(data->stat_types[j], default_types[i]) == 0)
                bits |= type_bits[i];
        }
    }
    return bits;
}

static size_t requested_type_order(const screen_statistics_graph_card_data_t *data,
                                   uint32_t order[6])
{
    if (!data->has_stat_types) {
        memcpy(order, type_bits, sizeof(type_bits));
        return 6;
    }
    size_t count = 0;
    for (size_t j = 0; j < data->stat_type_count && count < 6; j++) {
        for (size_t i = 0; i < 6; i++) {
            if (strcmp(data->stat_types[j], default_types[i]) == 0) {
                order[count++] = type_bits[i];
                break;
            }
        }
    }
    return count;
}

static int32_t graph_header_height(const char *title)
{
    return title && title[0] ? GRAPH_HEADER_VERTICAL_PADDING * 2 +
        lv_font_get_line_height(ha_ui_font_regular(20)) : 0;
}

int32_t ha_statistics_graph_card_height(const screen_statistics_graph_card_data_t *data)
{
    size_t entity_count = data ? data->entity_count : 0;
    uint32_t order[6];
    int type_count = data ? (int)requested_type_order(data, order) : 0;
    int legend = data && data->hide_legend ? 0 :
        (entity_count > 1 ? (int)entity_count : type_count);
    int height = bsp_lcd_is_landscape()
        ? HA_STAT_CHART_HEIGHT_LANDSCAPE : HA_STAT_CHART_HEIGHT_PORTRAIT;
    /* Initial placeholder size only; the rendered chart grows to fit every row. */
    int legend_rows = legend < 3 ? legend : 3;
    return height + graph_header_height(data ? data->title : NULL) -
           ha_statistics_chart_legend_gap_reduction() +
           legend_rows * 24 + 8;
}

void ha_statistics_graph_card_apply_theme(lv_obj_t *root)
{
    if (!root) return;
    const bool light = screen_theme_get() == SCREEN_THEME_LIGHT;
    const lv_color_t text_color = lv_color_hex(light ? 0x333333 : 0xE1E1E1);
    lv_obj_set_style_radius(root, 12, 0);
    lv_obj_set_style_border_width(root, 1, 0);
    lv_obj_set_style_border_color(root,
        lv_color_hex(light ? 0x000000 : 0xE1E1E1), 0);
    lv_obj_set_style_border_opa(root, 31, 0);
    lv_obj_set_style_bg_color(root,
        lv_color_hex(light ? 0xFFFFFF : 0x1C1C1C), 0);
    lv_obj_set_style_bg_opa(root, LV_OPA_COVER, 0);
    lv_obj_set_style_text_color(root, text_color, 0);
    if (lv_obj_get_child_count(root))
        lv_obj_set_style_text_color(lv_obj_get_child(root, 0), text_color, 0);
    graph_card_t *card = lv_obj_get_user_data(root);
    if (card && card->chart_root)
        ha_statistics_chart_apply_theme(card->chart_root);
}

static void graph_clear_history(graph_card_t *card)
{
    for (size_t i = 0; i < GRAPH_MAX_ENTITIES; i++) {
        heap_caps_free(card->buckets[i]);
        card->buckets[i] = NULL;
        card->bucket_counts[i] = 0;
    }
    card->total_points = 0;
    card->latest_start_ms = INT64_MIN;
}

static void graph_clear_staging(graph_card_t *card)
{
    for (size_t i = 0; i < GRAPH_MAX_ENTITIES; i++) {
        heap_caps_free(card->staging[i]);
        card->staging[i] = NULL;
        card->staging_counts[i] = 0;
        card->staging_capacity[i] = 0;
    }
    card->staging_total = 0;
    card->staging_latest_start_ms = INT64_MIN;
}

static void graph_commit_staging(graph_card_t *card)
{
    graph_clear_history(card);
    for (size_t i = 0; i < GRAPH_MAX_ENTITIES; i++) {
        card->buckets[i] = card->staging[i];
        card->bucket_counts[i] = card->staging_counts[i];
        card->staging[i] = NULL;
        card->staging_counts[i] = 0;
        card->staging_capacity[i] = 0;
    }
    card->total_points = card->staging_total;
    card->latest_start_ms = card->staging_latest_start_ms;
    card->staging_total = 0;
    card->staging_latest_start_ms = INT64_MIN;
}

static void graph_release_entities(graph_card_t *card)
{
    for (size_t i = 0; i < GRAPH_MAX_ENTITIES; i++) {
        ha_entity_store_release(card->entity_handles[i]);
        card->entity_handles[i] = NULL;
    }
    card->store = NULL;
}

static void graph_free(graph_card_t *card)
{
    if (!card) return;
    if (card->legend_indev)
        lv_indev_remove_event_cb_with_user_data(card->legend_indev,
            graph_legend_indev_cb, card);
    if (s_request_owner == card) s_request_owner = NULL;
    graph_release_entities(card);
    graph_clear_history(card);
    graph_clear_staging(card);
    screen_statistics_graph_data_free(&card->config);
    cJSON_Delete(card->metadata);
    free(card->selected_unit_class);
    free(card->selected_unit);
    free(card);
}

static void graph_delete_cb(lv_event_t *event)
{
    graph_card_t *card = lv_event_get_user_data(event);
    if (card->legend_indev) {
        lv_indev_remove_event_cb_with_user_data(card->legend_indev,
            graph_legend_indev_cb, card);
        card->legend_indev = NULL;
    }
    card->root = NULL;
    if (card->pending) app_ha_cancel_statistics(card->request_id);
    graph_release_entities(card);
    lv_obj_set_user_data(lv_event_get_target_obj(event), NULL);
    if (card->timer) { lv_timer_delete(card->timer); card->timer = NULL; }
    if (card->live_timer) { lv_timer_delete(card->live_timer); card->live_timer = NULL; }
    if (!card->pending) graph_free(card);
}

static void graph_message(graph_card_t *card, const char *message)
{
    if (!card->root) return;
    card->chart_root = NULL;
    lv_obj_clean(card->root);
    lv_obj_t *label = lv_label_create(card->root);
    if (!label) return;
    lv_obj_set_style_text_font(label, ha_ui_font_regular(14), 0);
    lv_obj_set_width(label, LV_PCT(100));
    lv_obj_set_style_pad_hor(label, 10, 0);
    lv_label_set_long_mode(label, LV_LABEL_LONG_MODE_WRAP);
    lv_obj_set_style_text_align(label, LV_TEXT_ALIGN_CENTER, 0);
    ui_i18n_label_set_text(label, message);
    lv_obj_update_layout(label);
    lv_obj_align(label, LV_ALIGN_CENTER, 0, 0);
}

static uint32_t graph_schedule_next(graph_card_t *card, bool success)
{
    if (success) card->failure_count = 0;
    else if (card->failure_count < 4) card->failure_count++;
    static const uint32_t retry_ms[] = {5000, 15000, 30000, 60000};
    uint32_t delay = success ? card->normal_refresh_ms :
        retry_ms[card->failure_count - 1];
    if (!card->timer) return delay;
    lv_timer_set_period(card->timer, delay);
    lv_timer_reset(card->timer);
    lv_timer_resume(card->timer);
    return delay;
}

static void graph_finish_fetch(graph_card_t *card)
{
    if (!card->staging_total && !card->total_points &&
        card->empty_retry_count < 2) {
        card->empty_retry_count++;
        graph_clear_staging(card);
        card->range_end = 0;
        uint32_t delay = card->empty_retry_count == 1 ? 5000 : 15000;
        ESP_LOGW(TAG, "card=%p statistics returned no rows; retry %u/2 in %lu ms",
                 (void *)card, card->empty_retry_count, (unsigned long)delay);
        lv_timer_set_period(card->timer, delay);
        lv_timer_reset(card->timer);
        lv_timer_resume(card->timer);
        return;
    }
    if (card->staging_total) card->empty_retry_count = 0;
    graph_commit_staging(card);
    card->range_end = 0;
    graph_render(card);
    graph_schedule_next(card, true);
}

static bool graph_number(const cJSON *row, const char *name, double *value)
{
    const cJSON *item = cJSON_GetObjectItemCaseSensitive(row, name);
    if (!cJSON_IsNumber(item)) return false;
    *value = item->valuedouble;
    return true;
}

static const cJSON *graph_metadata_for_id(const graph_card_t *card,
                                           const char *entity_id)
{
    const cJSON *entry = NULL;
    cJSON_ArrayForEach(entry, card->metadata) {
        const char *id = string_field(entry, "statistic_id");
        if (id && strcmp(id, entity_id) == 0) return entry;
    }
    return NULL;
}

static const char *graph_display_unit(const graph_card_t *card,
                                      const cJSON *metadata,
                                      ha_entity_snapshot_t *snapshot)
{
    const char *id = string_field(metadata, "statistic_id");
    if (id && card->store &&
        ha_entity_store_get(card->store, id, snapshot) == ESP_OK &&
        snapshot->has_unit_of_measurement)
        return snapshot->unit_of_measurement;
    return string_field(metadata, "statistics_unit_of_measurement");
}

/* Match the card's unit selection before requesting recorder data. Recorder
 * applies the conversion to every series sharing the selected unit class. */
static bool graph_select_unit(graph_card_t *card)
{
    const char *selected_class = NULL;
    const char *selected_unit = NULL;
    const char *explicit_unit = card->config.unit;
    const cJSON *entry = NULL;
    if (explicit_unit) {
        cJSON_ArrayForEach(entry, card->metadata) {
            ha_entity_snapshot_t snapshot = {0};
            const char *display = graph_display_unit(card, entry, &snapshot);
            if (display && strcmp(display, explicit_unit) == 0) {
                selected_class = string_field(entry, "unit_class");
                selected_unit = explicit_unit;
                break;
            }
        }
    }
    if (!selected_class) {
        const cJSON *metadata = card->config.entity_count
            ? graph_metadata_for_id(card, card->config.entities[0]) : NULL;
        selected_class = string_field(metadata, "unit_class");
        if (selected_class) {
            ha_entity_snapshot_t snapshot = {0};
            selected_unit = graph_display_unit(card, metadata, &snapshot);
        } else {
            selected_unit = NULL;
        }
    }
    char *new_class = selected_class ? strdup(selected_class) : NULL;
    char *new_unit = selected_unit ? strdup(selected_unit) : NULL;
    if ((selected_class && !new_class) || (selected_unit && !new_unit)) {
        free(new_class);
        free(new_unit);
        return false;
    }
    free(card->selected_unit_class);
    free(card->selected_unit);
    card->selected_unit_class = new_class;
    card->selected_unit = new_unit;
    ESP_LOGI(TAG, "card=%p statistics unit: class=%s target=%s",
             (void *)card, new_class ? new_class : "(none)",
             new_unit ? new_unit : "(none)");
    return true;
}

static bool graph_append_history(graph_card_t *card, const cJSON *result)
{
    const size_t entity_count = card->config.entity_count;
    for (size_t i = 0; i < entity_count; i++) {
        const char *id = card->config.entities[i];
        const cJSON *rows = cJSON_GetObjectItemCaseSensitive(result, id);
        const size_t row_count = cJSON_IsArray(rows) ? cJSON_GetArraySize(rows) : 0;
        if (!row_count) continue;
        if (row_count > SIZE_MAX / sizeof(*card->staging[i]) -
            card->staging_counts[i]) return false;
        const size_t needed = card->staging_counts[i] + row_count;
        if (needed > card->staging_capacity[i]) {
            ha_statistics_bucket_t *grown = heap_caps_realloc(card->staging[i],
                needed * sizeof(*grown), MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
            if (!grown) return false;
            card->staging[i] = grown;
            card->staging_capacity[i] = needed;
        }
        const cJSON *row = NULL;
        cJSON_ArrayForEach(row, rows) {
            ha_statistics_bucket_t bucket = {0};
            double start, end;
            if (!graph_number(row, "start", &start) ||
                !graph_number(row, "end", &end) || !isfinite(start) ||
                !isfinite(end) || end <= start) continue;
            bucket.start_ms = (int64_t)start;
            bucket.end_ms = (int64_t)end;
            bucket.has_stat_change = graph_number(row, "change", &bucket.stat_change);
            bucket.has_stat_state = graph_number(row, "state", &bucket.stat_state);
            bucket.has_stat_sum = graph_number(row, "sum", &bucket.stat_sum);
            bucket.has_stat_min = graph_number(row, "min", &bucket.stat_min);
            bucket.has_stat_max = graph_number(row, "max", &bucket.stat_max);
            bucket.has_stat_mean = graph_number(row, "mean", &bucket.stat_mean);
            size_t count = card->staging_counts[i];
            if (count && bucket.start_ms < card->staging[i][count - 1].start_ms)
                continue;
            if (count && bucket.start_ms == card->staging[i][count - 1].start_ms)
                card->staging[i][count - 1] = bucket;
            else {
                card->staging[i][count] = bucket;
                card->staging_counts[i]++;
                card->staging_total++;
            }
            if (bucket.start_ms > card->staging_latest_start_ms)
                card->staging_latest_start_ms = bucket.start_ms;
        }
    }
    return true;
}

static void graph_render(graph_card_t *card)
{
    if (!card->root) return;
    if (!card->total_points) {
        graph_message(card, i18n_get(I18N_STATISTICS_NO_STATISTICS_FOUND));
        return;
    }
    const size_t count = card->config.entity_count;
    ESP_LOGI(TAG, "card=%p render stack minimum free at entry=%u bytes task=%s",
             (void *)card, (unsigned)uxTaskGetStackHighWaterMark(NULL),
             pcTaskGetName(NULL));
    graph_render_work_t *work = heap_caps_calloc(1, sizeof(*work),
        MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
    if (!work) {
        ESP_LOGE(TAG, "card=%p cannot allocate %u-byte render workspace in PSRAM",
                 (void *)card, (unsigned)sizeof(*work));
        if (!lv_obj_get_child_count(card->root))
            graph_message(card, i18n_get(I18N_HISTORY_UNAVAILABLE));
        return;
    }
    ha_statistics_chart_entity_t *entities = work->entities;
    char (*names)[HA_ENTITY_STORE_FRIENDLY_NAME_MAX] = work->names;
    char (*units)[HA_ENTITY_STORE_UNIT_MAX] = work->units;
    double *current_values = work->current_values;
    bool *current_valid = work->current_valid;
    ha_entity_store_t *store = card->store;
    const time_t now = time(NULL);
    const bool live_recent = card->latest_start_ms != INT64_MIN &&
        (int64_t)now * 1000 - card->latest_start_ms <= 600000;

    size_t color_index = 0;
    for (size_t i = 0; i < count; i++) {
        const char *id = card->config.entities[i];
        entities[i].id = id;
        entities[i].name = id;
        entities[i].color = lv_color_hex(colors[color_index % GRAPH_DEFAULT_COLOR_COUNT]);
        entities[i].points = card->buckets[i];
        entities[i].point_count = card->bucket_counts[i];
        if (entities[i].point_count) color_index++;
        const cJSON *metadata = graph_metadata_for_id(card, id);
        const char *metadata_unit = string_field(metadata,
                                                 "statistics_unit_of_measurement");
        if (metadata_unit)
            snprintf(units[i], sizeof(units[i]), "%s", metadata_unit);
        const char *metadata_name = string_field(metadata, "name");
        if (metadata_name && metadata_name[0]) {
            snprintf(names[i], sizeof(names[i]), "%s", metadata_name);
            entities[i].name = names[i];
        }
        if (!store) continue;
        ha_entity_snapshot_t *snapshot = &work->snapshot;
        if (ha_entity_store_get(store, id, snapshot) != ESP_OK) continue;
        if (snapshot->friendly_name[0]) {
            snprintf(names[i], sizeof(names[i]), "%s", snapshot->friendly_name);
            entities[i].name = names[i];
        }
        entities[i].has_display_precision = snapshot->has_display_precision;
        entities[i].display_precision = snapshot->display_precision;
        entities[i].integer_step_and_state = snapshot->integer_step_and_state;
        if (snapshot->has_unit_of_measurement)
            snprintf(units[i], sizeof(units[i]), "%s",
                     snapshot->unit_of_measurement);
        char *end = NULL;
        const double value = strtod(snapshot->state, &end);
        if (end != snapshot->state && isfinite(value)) {
            current_values[i] = value;
            current_valid[i] = true;
        }
    }

    const char *type = card->config.chart_type;
    const char *period = card->config.period;
    const char *axis_period = period && strcmp(period, "year") == 0
        ? "month" : period;
    const char *unit = card->selected_unit;
    const bool stacked = type &&
        (strcmp(type, "line-stack") == 0 || strcmp(type, "bar-stack") == 0);
    size_t live_count = 0;
    const uint32_t live_types = requested_types(&card->config) &
        (HA_STAT_STATE | HA_STAT_MIN | HA_STAT_MAX | HA_STAT_MEAN);
    if (live_recent && !stacked && live_types) {
        for (size_t i = 0; i < count; i++) {
            if (!current_valid[i] ||
                (unit && unit[0] && units[i][0] &&
                 strcmp(unit, units[i]) != 0)) continue;
            entities[i].has_current_state = true;
            entities[i].current_state = current_values[i];
            live_count++;
        }
    }
    ESP_LOGI(TAG, "card=%p render: recorder_points=%u live_entities=%u latest_age_s=%lld",
             (void *)card, (unsigned)card->total_points, (unsigned)live_count,
             card->latest_start_ms == INT64_MIN ? -1LL :
             (long long)(((int64_t)now * 1000 - card->latest_start_ms) / 1000));
    uint32_t stat_order[6];
    size_t stat_order_count = requested_type_order(&card->config, stat_order);
    int64_t bar_view_end_ms = card->chart_root
        ? ha_statistics_chart_bar_view_end_ms(card->chart_root) : 0;
    ha_statistics_chart_config_t options = {
        .unit = unit,
        .period = axis_period,
        .entities = entities,
        .entity_count = count,
        .chart_type = type && strcmp(type, "line-stack") == 0
            ? HA_STAT_CHART_LINE_STACK : type && strcmp(type, "bar") == 0
            ? HA_STAT_CHART_BAR : type && strcmp(type, "bar-stack") == 0
            ? HA_STAT_CHART_BAR_STACK : HA_STAT_CHART_LINE,
        .stat_types = requested_types(&card->config),
        .stat_type_order = stat_order,
        .stat_type_count = stat_order_count,
        .end_time = now,
        .statistics_end_ms = card->latest_start_ms > 0
            ? card->latest_start_ms : 0,
        .has_min_y_axis = card->config.has_min_y_axis,
        .has_max_y_axis = card->config.has_max_y_axis,
        .min_y_axis = card->config.min_y_axis,
        .max_y_axis = card->config.max_y_axis,
        .fit_y_data = card->config.fit_y_data,
        .logarithmic_scale = card->config.logarithmic_scale,
        .hide_legend = card->config.hide_legend,
        .show_all_legend = true,
        .hidden_entity_mask = card->hidden_entity_mask,
        .hidden_stat_type_mask = card->hidden_stat_type_mask,
        .legend_toggle = graph_legend_toggle,
        .legend_user_data = card,
        .bar_view_end_ms = bar_view_end_ms,
    };
    card->chart_root = NULL;
    lv_obj_clean(card->root);
    const int32_t header_height = graph_header_height(card->config.title);
    if (header_height) {
        lv_obj_t *title = lv_label_create(card->root);
        if (title) {
            ui_i18n_label_set_text(title, card->config.title);
            const lv_font_t *title_font = ha_ui_font_regular(20);
            lv_obj_set_style_text_font(title, title_font, 0);
            lv_obj_set_size(title,
                lv_obj_get_width(card->root) - GRAPH_HEADER_HORIZONTAL_PADDING * 2,
                lv_font_get_line_height(title_font));
            lv_label_set_long_mode(title, LV_LABEL_LONG_MODE_DOTS);
            lv_obj_set_pos(title, GRAPH_HEADER_HORIZONTAL_PADDING,
                           GRAPH_HEADER_VERTICAL_PADDING);
        }
    }
    ESP_LOGI(TAG, "card=%p render stack minimum free before chart=%u bytes",
             (void *)card, (unsigned)uxTaskGetStackHighWaterMark(NULL));
    lv_obj_t *chart_root = ha_statistics_chart_create(card->root, &options);
    ESP_LOGI(TAG, "card=%p render stack minimum free after chart=%u bytes",
             (void *)card, (unsigned)uxTaskGetStackHighWaterMark(NULL));
    if (!chart_root)
        graph_message(card, i18n_get(I18N_HISTORY_UNAVAILABLE));
    else {
        card->chart_root = chart_root;
        lv_obj_align(chart_root, LV_ALIGN_TOP_MID, 0,
                     header_height ? header_height : 4);
        lv_obj_update_layout(chart_root);
        lv_obj_set_height(card->root,
                          header_height + lv_obj_get_height(chart_root) + 8);
        lv_obj_update_layout(card->root);
    }
    heap_caps_free(work);
}

void ha_statistics_graph_card_refresh_language(lv_obj_t *root)
{
    graph_card_t *card = root ? lv_obj_get_user_data(root) : NULL;
    if (card && card->total_points) graph_render(card);
}

static void graph_live_timer_cb(lv_timer_t *timer)
{
    graph_card_t *card = lv_timer_get_user_data(timer);
    lv_timer_pause(timer);
    lv_timer_set_period(timer, 100);
    if (card->root && card->total_points)
        graph_render(card);
}

static bool graph_legend_toggle(void *user_data, size_t entity_index,
                                uint32_t stat_type, uint32_t available_mask,
                                bool solo)
{
    graph_card_t *card = user_data;
    if (!card || !card->root || entity_index >= GRAPH_MAX_ENTITIES) return false;
    if (card->legend_solo_latched) return false;
    if (solo) {
        card->legend_solo_latched = true;
        card->legend_released_since_solo = false;
    }
    uint32_t clicked = stat_type ? stat_type : 1u << entity_index;
    if (stat_type) {
        if (!solo) card->hidden_stat_type_mask ^= clicked;
        else if ((card->hidden_stat_type_mask & available_mask) ==
                 (available_mask & ~clicked))
            card->hidden_stat_type_mask &= ~available_mask;
        else
            card->hidden_stat_type_mask =
                (card->hidden_stat_type_mask & ~available_mask) |
                (available_mask & ~clicked);
    } else {
        if (!solo) card->hidden_entity_mask ^= (uint16_t)clicked;
        else if ((card->hidden_entity_mask & available_mask) ==
                 (available_mask & ~clicked))
            card->hidden_entity_mask &= (uint16_t)~available_mask;
        else
            card->hidden_entity_mask =
                (uint16_t)((card->hidden_entity_mask & ~available_mask) |
                           (available_mask & ~clicked));
    }
    if (!card->live_timer || !card->total_points) return false;
    lv_timer_set_period(card->live_timer, 1);
    lv_timer_reset(card->live_timer);
    lv_timer_resume(card->live_timer);
    return true;
}

static void graph_legend_indev_cb(lv_event_t *event)
{
    graph_card_t *card = lv_event_get_user_data(event);
    if (!card || !card->legend_solo_latched) return;
    const lv_event_code_t code = lv_event_get_code(event);
    if (code == LV_EVENT_RELEASED) {
        card->legend_released_since_solo = true;
    } else if (code == LV_EVENT_PRESSED &&
               card->legend_released_since_solo) {
        card->legend_solo_latched = false;
        card->legend_released_since_solo = false;
    }
}

void ha_statistics_graph_card_refresh_entity(lv_obj_t *root,
                                              const char *entity_id)
{
    if (!root || !entity_id) return;
    graph_card_t *card = lv_obj_get_user_data(root);
    if (!card || !card->root || !card->total_points) return;
    for (size_t i = 0; i < card->config.entity_count; i++) {
        if (strcmp(card->config.entities[i], entity_id) == 0) {
            if (card->live_timer) {
                lv_timer_reset(card->live_timer);
                lv_timer_resume(card->live_timer);
            } else {
                graph_render(card);
            }
            return;
        }
    }
}

size_t ha_statistics_graph_card_set_entity_store(lv_obj_t *root,
                                                ha_entity_store_t *store)
{
    if (!root) return 0;
    graph_card_t *card = lv_obj_get_user_data(root);
    if (!card || card->root != root) return 0;
    graph_release_entities(card);
    if (!store) return 0;

    card->store = store;
    size_t acquired = 0;
    for (size_t i = 0; i < card->config.entity_count && i < GRAPH_MAX_ENTITIES; i++) {
        const char *id = card->config.entities[i];
        if (!id || !id[0]) continue;
        esp_err_t err = ha_entity_store_acquire(store, id,
            HA_ENTITY_FIELD_STATE | HA_ENTITY_FIELD_ATTRIBUTES,
            &card->entity_handles[i]);
        if (err == ESP_OK) acquired++;
        else ESP_LOGW(TAG, "Cannot track statistics entity %s: %s",
                      id, esp_err_to_name(err));
    }
    if (acquired && card->total_points && card->live_timer) {
        lv_timer_reset(card->live_timer);
        lv_timer_resume(card->live_timer);
    }
    return acquired;
}

static void graph_metadata_cb(int request_id, esp_err_t err,
                              const cJSON *result, const cJSON *error,
                              void *user_ctx)
{
    (void)error;
    graph_card_t *card = user_ctx;
    lvgl_port_lock(0);
    if (s_request_owner == card) s_request_owner = NULL;
    card->pending = false;
    card->request_id = 0;
    if (!card->root) {
        graph_free(card);
        lvgl_port_unlock();
        return;
    }
    cJSON *metadata = err == ESP_OK && cJSON_IsArray(result)
        ? cJSON_Duplicate(result, true) : NULL;
    if (metadata) {
        cJSON_Delete(card->metadata);
        card->metadata = metadata;
        card->metadata_loaded = true;
        lv_timer_set_period(card->timer, GRAPH_NEXT_CHUNK_MS);
        lv_timer_reset(card->timer);
        lv_timer_resume(card->timer);
    } else {
        uint32_t delay = graph_schedule_next(card, false);
        ESP_LOGW(TAG, "Statistics metadata id=%d failed: %s; retry in %lu ms",
                 request_id,
                 esp_err_to_name(err == ESP_OK ? ESP_ERR_NO_MEM : err),
                 (unsigned long)delay);
    }
    lvgl_port_unlock();
}

static void graph_result_cb(int request_id, esp_err_t err,
                            const cJSON *result, const cJSON *error,
                            void *user_ctx)
{
    (void)error;
    graph_card_t *card = user_ctx;
    lvgl_port_lock(0);
    if (s_request_owner == card) s_request_owner = NULL;
    card->pending = false;
    card->request_id = 0;
    if (!card->root) {
        graph_free(card);
        lvgl_port_unlock();
        return;
    }
    bool success = err == ESP_OK && cJSON_IsObject(result) &&
        graph_append_history(card, result);
    if (success) {
        ESP_LOGI(TAG, "card=%p statistics chunk complete: collected=%u end=%lld/%lld",
                 (void *)card, (unsigned)card->staging_total,
                 (long long)card->chunk_end, (long long)card->range_end);
        card->next_start = card->chunk_end;
        if (card->next_start < card->range_end) {
            lv_timer_set_period(card->timer, GRAPH_NEXT_CHUNK_MS);
            lv_timer_reset(card->timer);
            lv_timer_resume(card->timer);
        } else {
            graph_finish_fetch(card);
        }
    } else {
        graph_clear_staging(card);
        card->range_end = 0;
        if (!card->total_points)
            graph_message(card, i18n_get(I18N_HISTORY_UNAVAILABLE));
        uint32_t delay = graph_schedule_next(card, false);
        ESP_LOGW(TAG, "Statistics response id=%d failed: %s; retry in %lu ms",
                 request_id,
                 esp_err_to_name(err == ESP_OK ? ESP_FAIL : err),
                 (unsigned long)delay);
    }
    lvgl_port_unlock();
}

static time_t graph_period_seconds(const char *period)
{
    if (strcmp(period, "5minute") == 0) return 300;
    if (strcmp(period, "hour") == 0) return 3600;
    if (strcmp(period, "day") == 0) return 86400;
    if (strcmp(period, "week") == 0) return 7 * 86400;
    return 30LL * 86400;
}

static time_t graph_chunk_seconds(const char *period, size_t entity_count)
{
    size_t buckets = GRAPH_TARGET_ROWS_PER_CHUNK /
        (entity_count ? entity_count : 1);
    if (!buckets) buckets = 1;
    return graph_period_seconds(period) * (time_t)buckets;
}

static void graph_fetch(graph_card_t *card)
{
    if (!card || !card->root || card->pending) return;
    if (s_request_owner && s_request_owner != card) {
        if (card->timer) {
            lv_timer_set_period(card->timer, GRAPH_QUEUE_RETRY_MS);
            lv_timer_reset(card->timer);
            lv_timer_resume(card->timer);
        }
        return;
    }
    size_t count = card->config.entity_count;
    const char *ids[GRAPH_MAX_ENTITIES];
    for (size_t i = 0; i < count; i++)
        ids[i] = card->config.entities[i];
    if (!card->metadata_loaded) {
        card->pending = true;
        s_request_owner = card;
        int request_id;
        esp_err_t err = app_ha_get_statistics_metadata(ids, count,
            graph_metadata_cb, card, &request_id);
        if (err != ESP_OK) {
            card->pending = false;
            s_request_owner = NULL;
            uint32_t delay = graph_schedule_next(card, false);
            ESP_LOGW(TAG, "Statistics metadata request failed: %s; retry in %lu ms",
                     esp_err_to_name(err), (unsigned long)delay);
        } else {
            card->request_id = request_id;
            lv_timer_set_period(card->timer, GRAPH_REQUEST_TIMEOUT_MS);
            lv_timer_reset(card->timer);
            lv_timer_resume(card->timer);
        }
        return;
    }
    const char *types[6];
    size_t type_count = 0;
    const uint32_t bits = requested_types(&card->config);
    for (size_t i = 0; i < 6; i++)
        if (bits & type_bits[i]) types[type_count++] = default_types[i];
    const char *period = card->config.period;
    const char *request_period = !period || strcmp(period, "auto") == 0 ? "hour" :
        strcmp(period, "year") == 0 ? "month" : period;
    if (!card->range_end) {
        const time_t now = time(NULL);
        if (now < GRAPH_MIN_VALID_EPOCH) {
            if (!card->waiting_for_clock)
                ESP_LOGI(TAG, "card=%p waiting for system time before statistics request",
                         (void *)card);
            card->waiting_for_clock = true;
            lv_timer_set_period(card->timer, 1000);
            lv_timer_reset(card->timer);
            lv_timer_resume(card->timer);
            return;
        }
        card->waiting_for_clock = false;
        if (!graph_select_unit(card)) {
            graph_schedule_next(card, false);
            return;
        }
        const double days = card->config.has_days_to_show
            ? card->config.days_to_show
            : period && strcmp(period, "year") == 0 ? 365 : 30;
        /* Preserve the configured fractional duration; only the WS timestamp
         * is rounded to seconds. A window is split into bounded responses. */
        const double start_seconds = (double)now - days * 86400.0 - 3600.0;
        if (start_seconds > (double)(INT64_MAX / 1000)) {
            ESP_LOGW(TAG, "Statistics start_time is outside the supported timestamp range");
            if (!card->total_points)
                graph_message(card, i18n_get(I18N_HISTORY_UNAVAILABLE));
            graph_schedule_next(card, false);
            return;
        }
        graph_clear_staging(card);
        card->next_start = start_seconds > 0 ? (time_t)floor(start_seconds) : 0;
        card->range_start = card->next_start;
        card->range_end = now;
        const uint32_t tick = lv_tick_get();
        ESP_LOGI(TAG, "card=%p fetch #%lu: period=%s since_previous=%lu ms start=%lld end=%lld",
                 (void *)card, (unsigned long)(card->fetch_count + 1),
                 request_period,
                 (unsigned long)(card->fetch_count ? tick - card->last_fetch_tick : 0),
                 (long long)card->next_start, (long long)card->range_end);
        card->last_fetch_tick = tick;
        card->fetch_count++;
    }
    if (card->next_start >= card->range_end) {
        graph_finish_fetch(card);
        return;
    }
    const time_t chunk_span = graph_chunk_seconds(request_period, count);
    card->chunk_end = card->range_end - card->next_start < chunk_span
        ? card->range_end : card->next_start + chunk_span;
    time_t query_start = card->next_start;
    if (query_start > card->range_start) {
        time_t overlap = strcmp(request_period, "month") == 0
            ? 62LL * 86400 : graph_period_seconds(request_period);
        query_start = query_start - card->range_start < overlap
            ? card->range_start : query_start - overlap;
    }
    ESP_LOGI(TAG, "card=%p statistics chunk: start=%lld end=%lld",
             (void *)card, (long long)query_start,
             (long long)card->chunk_end);
    card->pending = true;
    int request_id;
    s_request_owner = card;
    esp_err_t err = app_ha_get_statistics(ids, count, query_start,
        card->chunk_end,
        request_period, types, type_count,
        card->selected_unit_class, card->selected_unit,
        graph_result_cb, card, &request_id);
    if (err != ESP_OK) {
        card->pending = false;
        s_request_owner = NULL;
        graph_clear_staging(card);
        card->range_end = 0;
        if (!card->total_points)
            graph_message(card, i18n_get(I18N_HISTORY_UNAVAILABLE));
        uint32_t delay = graph_schedule_next(card, false);
        ESP_LOGW(TAG, "Statistics request failed: %s; retry in %lu ms",
                 esp_err_to_name(err), (unsigned long)delay);
    } else {
        card->request_id = request_id;
        if (card->timer) {
            lv_timer_set_period(card->timer, GRAPH_REQUEST_TIMEOUT_MS);
            lv_timer_reset(card->timer);
            lv_timer_resume(card->timer);
        }
    }
}

static void graph_timer_cb(lv_timer_t *timer)
{
    lv_timer_pause(timer);
    graph_card_t *card = lv_timer_get_user_data(timer);
    if (card->pending) {
        ESP_LOGW(TAG, "Statistics request id=%d timed out", card->request_id);
        esp_err_t err = app_ha_cancel_statistics(card->request_id);
        if (err != ESP_OK) {
            lv_timer_set_period(timer, 5000);
            lv_timer_reset(timer);
            lv_timer_resume(timer);
        }
    } else {
        graph_fetch(card);
    }
}

lv_obj_t *ha_statistics_graph_card_create(lv_obj_t *parent,
    const screen_statistics_graph_card_data_t *data)
{
    if (!parent || !data || !data->entities || !data->entity_count ||
        data->entity_count > GRAPH_MAX_ENTITIES) return NULL;
    graph_card_t *card = calloc(1, sizeof(*card));
    if (!card) return NULL;
    if (screen_statistics_graph_data_clone(&card->config, data) != ESP_OK) {
        free(card);
        return NULL;
    }
    card->root = lv_obj_create(parent);
    if (!card->root) { graph_free(card); return NULL; }
    lv_obj_set_size(card->root,
        bsp_lcd_is_landscape() ? HA_STAT_CHART_WIDTH_LANDSCAPE :
                                 HA_STAT_CHART_WIDTH_PORTRAIT,
        ha_statistics_graph_card_height(data));
    lv_obj_set_style_pad_all(card->root, 0, 0);
    ha_statistics_graph_card_apply_theme(card->root);
    lv_obj_remove_flag(card->root, LV_OBJ_FLAG_SCROLLABLE);
    lv_obj_set_user_data(card->root, card);
    lv_obj_add_event_cb(card->root, graph_delete_cb, LV_EVENT_DELETE, card);
    lv_indev_t *indev = lv_indev_get_next(NULL);
    while (indev) {
        if (lv_indev_get_type(indev) == LV_INDEV_TYPE_POINTER) {
            card->legend_indev = indev;
            lv_indev_add_event_cb(indev, graph_legend_indev_cb,
                                  LV_EVENT_PRESSED, card);
            lv_indev_add_event_cb(indev, graph_legend_indev_cb,
                                  LV_EVENT_RELEASED, card);
            break;
        }
        indev = lv_indev_get_next(indev);
    }
    graph_message(card, i18n_get(I18N_STATISTICS_LOADING_STATISTICS));
    const char *period = data->period;
    card->normal_refresh_ms = period && strcmp(period, "5minute") == 0
        ? 5 * 60 * 1000 : 60 * 60 * 1000;
    card->timer = lv_timer_create(graph_timer_cb, card->normal_refresh_ms, card);
    if (!card->timer) {
        graph_message(card, i18n_get(I18N_HISTORY_UNAVAILABLE));
        return card->root;
    }
    lv_timer_pause(card->timer);
    card->live_timer = lv_timer_create(graph_live_timer_cb, 100, card);
    if (card->live_timer) lv_timer_pause(card->live_timer);
    graph_fetch(card);
    return card->root;
}
