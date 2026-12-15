#include "ha_energy_usage_graph_card.h"

#include "app.h"
#include "bsp_lcd.h"
#include "esp_heap_caps.h"
#include "esp_log.h"
#include "esp_lvgl_port.h"
#include "ha_entity_store.h"
#include "ha_statistics_chart.h"
#include "ha_ui_font.h"
#include "i18n.h"
#include "screen_theme.h"
#include "sys_time_api.h"
#include "ui_i18n.h"

#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

#define ENERGY_MAX_IDS 96
#define ENERGY_MAX_SERIES 24
#define ENERGY_MAX_BUCKETS 64
#define ENERGY_TIMEOUT_MS 45000
#define ENERGY_HOUR_MS 3600000LL
#define ENERGY_HEADER_HORIZONTAL_PADDING 16
#define ENERGY_HEADER_VERTICAL_PADDING 6
#define ENERGY_HEADER_GAP 2
#define ENERGY_CHIP_HORIZONTAL_PADDING 8
#define ENERGY_CHIP_VERTICAL_PADDING 4

typedef enum {
    ENERGY_REQ_PREFS, ENERGY_REQ_INFO, ENERGY_REQ_CONFIG,
    ENERGY_REQ_METADATA, ENERGY_REQ_STATS
} energy_request_t;

typedef enum {
    ENERGY_TO_BATTERY, ENERGY_TO_GRID, ENERGY_USED_SOLAR,
    ENERGY_FROM_BATTERY, ENERGY_USED_BATTERY,
    ENERGY_FROM_GRID, ENERGY_USED_GRID, ENERGY_USED_HOME
} energy_series_kind_t;

typedef struct {
    char name[128];
    char id[128];
    energy_series_kind_t kind;
    uint32_t color;
    ha_statistics_bucket_t points[ENERGY_MAX_BUCKETS];
    bool any;
} energy_series_t;

typedef struct {
    int64_t starts[ENERGY_MAX_BUCKETS];
    int64_t ends[ENERGY_MAX_BUCKETS];
    /* Statistics are summed over these bounds; a bar clipped to the selected
     * range can still cover a whole fetched period. */
    int64_t value_starts[ENERGY_MAX_BUCKETS];
    int64_t value_ends[ENERGY_MAX_BUCKETS];
    size_t bucket_count;
    energy_series_t series[ENERGY_MAX_SERIES];
    size_t series_count;
    double total;
    double cost;
    bool has_cost;
} energy_model_t;

typedef struct {
    lv_obj_t *root;
    lv_obj_t *chart;
    bool empty_chart;
    lv_timer_t *timer;
    lv_timer_t *render_timer;
    screen_energy_usage_graph_card_data_t config;
    cJSON *prefs;
    cJSON *info;
    cJSON *hass_config;
    cJSON *metadata;
    cJSON *stats;
    bool stats_stale;
    bool reset_bar_view;
    char *ids[ENERGY_MAX_IDS];
    ha_entity_handle_t *entity_handles[ENERGY_MAX_IDS];
    bool entities_tracked;
    uint8_t name_retry_count;
    size_t id_count;
    energy_request_t stage;
    int request_id;
    bool pending;
    bool has_period;
    time_t period_start;
    time_t period_end;
    uint32_t hidden_mask;
    int64_t bar_view_end_ms;
    bool legend_expanded;
    time_t request_start;
    time_t request_end;
    uint32_t store_revision;
    uint32_t request_store_revision;
    bool has_store_revision;
    bool store_ready;
    bool refresh_after_pending;
    uint8_t failure_count;
    uint8_t empty_retry_count;
} energy_graph_t;

static const char *TAG = "energy_usage_graph";
static void energy_fetch(energy_graph_t *card);
static void energy_render(energy_graph_t *card);
static bool energy_names_ready(const energy_graph_t *card);
static bool energy_is_usage_statistic(const energy_graph_t *card, const char *id);

static const char *str(const cJSON *obj, const char *key)
{
    if (!obj || !key) return NULL;
    const cJSON *item = cJSON_GetObjectItemCaseSensitive(obj, key);
    return cJSON_IsString(item) ? item->valuestring : NULL;
}

static const cJSON *sources(const energy_graph_t *card)
{
    return cJSON_GetObjectItemCaseSensitive(card->prefs, "energy_sources");
}

static void energy_release_entities(energy_graph_t *card)
{
    if (!card) return;
    for (size_t i = 0; i < ENERGY_MAX_IDS; i++) {
        ha_entity_store_release(card->entity_handles[i]);
        card->entity_handles[i] = NULL;
    }
    card->entities_tracked = false;
}

static void energy_free(energy_graph_t *card)
{
    if (!card) return;
    cJSON_Delete(card->prefs);
    cJSON_Delete(card->info);
    cJSON_Delete(card->hass_config);
    cJSON_Delete(card->metadata);
    cJSON_Delete(card->stats);
    energy_release_entities(card);
    for (size_t i = 0; i < card->id_count; i++) free(card->ids[i]);
    free(card->config.title);
    free(card->config.collection_key);
    free(card);
}

static void energy_delete_cb(lv_event_t *event)
{
    energy_graph_t *card = lv_event_get_user_data(event);
    card->root = NULL;
    if (card->timer) lv_timer_delete(card->timer);
    if (card->render_timer) lv_timer_delete(card->render_timer);
    if (card->pending) app_ha_cancel_statistics(card->request_id);
    else energy_free(card);
}

void ha_energy_usage_graph_card_apply_theme(lv_obj_t *root)
{
    if (!root) return;
    bool light = screen_theme_get() == SCREEN_THEME_LIGHT;
    lv_obj_set_style_radius(root, 12, 0);
    lv_obj_set_style_border_width(root, 1, 0);
    lv_obj_set_style_border_color(root,
        lv_color_hex(light ? 0x000000 : 0xE1E1E1), 0);
    lv_obj_set_style_border_opa(root, 31, 0);
    lv_obj_set_style_bg_color(root,
        lv_color_hex(light ? 0xFFFFFF : 0x1C1C1C), 0);
    lv_obj_set_style_bg_opa(root, LV_OPA_COVER, 0);
    lv_obj_set_style_text_color(root,
        lv_color_hex(light ? 0x333333 : 0xE1E1E1), 0);
    energy_graph_t *card = lv_obj_get_user_data(root);
    if (card && (card->stats || card->empty_chart)) energy_render(card);
    else if (lv_obj_get_child_count(root) == 1)
        lv_obj_set_style_text_color(lv_obj_get_child(root, 0),
            lv_color_hex(light ? 0x333333 : 0xE1E1E1), 0);
    if (card && card->chart)
        ha_statistics_chart_apply_theme(card->chart);
}

static void energy_message(energy_graph_t *card, const char *message)
{
    if (!card->root) return;
    lv_obj_clean(card->root);
    card->chart = NULL;
    card->empty_chart = false;
    lv_obj_t *label = lv_label_create(card->root);
    if (!label) return;
    lv_obj_set_style_text_font(label, ha_ui_font_regular(14), 0);
    lv_obj_set_width(label, LV_PCT(100));
    lv_obj_set_style_pad_hor(label, 10, 0);
    lv_label_set_long_mode(label, LV_LABEL_LONG_WRAP);
    lv_obj_set_style_text_color(label, lv_color_hex(
        screen_theme_get() == SCREEN_THEME_LIGHT ? 0x333333 : 0xE1E1E1), 0);
    lv_obj_set_style_text_opa(label, LV_OPA_COVER, 0);
    lv_obj_set_style_text_align(label, LV_TEXT_ALIGN_CENTER, 0);
    ui_i18n_label_set_text(label, message);
    lv_obj_update_layout(label);
    lv_obj_align(label, LV_ALIGN_CENTER, 0, 0);
}

static bool energy_add_id(energy_graph_t *card, const char *id)
{
    if (!id || !id[0]) return true;
    for (size_t i = 0; i < card->id_count; i++)
        if (strcmp(card->ids[i], id) == 0) return true;
    if (card->id_count == ENERGY_MAX_IDS) return false;
    card->ids[card->id_count] = strdup(id);
    if (!card->ids[card->id_count]) return false;
    card->id_count++;
    return true;
}

static bool energy_collect_ids(energy_graph_t *card)
{
    for (size_t i = 0; i < card->id_count; i++) free(card->ids[i]);
    card->id_count = 0;
    const cJSON *source = NULL;
    cJSON_ArrayForEach(source, sources(card)) {
        const char *type = str(source, "type");
        if (!type) continue;
        if (strcmp(type, "grid") == 0) {
            const char *from = str(source, "stat_energy_from");
            const char *to = str(source, "stat_energy_to");
            const cJSON *cost_sensors = cJSON_GetObjectItemCaseSensitive(card->info, "cost_sensors");
            if (!energy_add_id(card, from) || !energy_add_id(card, to) ||
                !energy_add_id(card, str(source, "stat_cost")) ||
                !energy_add_id(card, str(source, "stat_compensation")) ||
                !energy_add_id(card, str(cost_sensors, from)) ||
                !energy_add_id(card, str(cost_sensors, to))) return false;
        } else if (strcmp(type, "solar") == 0) {
            if (!energy_add_id(card, str(source, "stat_energy_from"))) return false;
        } else if (strcmp(type, "home") == 0) {
            if (!energy_add_id(card, str(source, "stat_energy_to"))) return false;
        } else if (strcmp(type, "battery") == 0) {
            const char *keys[] = {"stat_energy_from", "stat_energy_to",
                "stat_energy_from_grid", "stat_energy_from_solar",
                "stat_energy_to_home", "stat_energy_to_grid"};
            for (size_t k = 0; k < 6; k++)
                if (!energy_add_id(card, str(source, keys[k]))) return false;
        }
    }
    const cJSON *fixed = NULL;
    const cJSON *fixed_costs = cJSON_GetObjectItemCaseSensitive(
        card->prefs, "fixed_costs");
    const cJSON *fixed_sensors = cJSON_GetObjectItemCaseSensitive(
        card->info, "fixed_cost_sensors");
    cJSON_ArrayForEach(fixed, fixed_costs) {
        const char *type = str(fixed, "type");
        if (!type || strcmp(type, "grid") != 0) continue;
        if (!energy_add_id(card, str(fixed_sensors, str(fixed, "id"))))
            return false;
    }
    return true;
}

static size_t energy_track_entities(energy_graph_t *card,
                                    ha_entity_store_t *store)
{
    if (!card || card->entities_tracked || !store) return 0;
    card->entities_tracked = true;
    size_t acquired = 0;
    for (size_t i = 0; i < card->id_count; i++) {
        /* External statistic IDs do not correspond to Home Assistant entities. */
        if (!strchr(card->ids[i], '.') || strchr(card->ids[i], ':') ||
            !energy_is_usage_statistic(card, card->ids[i])) continue;
        if (ha_entity_store_acquire(store, card->ids[i],
                HA_ENTITY_FIELD_STATE | HA_ENTITY_FIELD_ATTRIBUTES,
                &card->entity_handles[i]) == ESP_OK)
            acquired++;
    }
    if (acquired) {
        esp_err_t err = ha_entity_store_sync(store);
        if (err != ESP_OK)
            ESP_LOGW(TAG, "Failed to sync energy entity names: %s",
                     esp_err_to_name(err));
    }
    return acquired;
}

static bool today_range(time_t *start, time_t *end)
{
    time_t now = time(NULL);
    if (now < 1577836800) return false;
    time_t local_now = now + sys_time_get_utc_offset_at(now);
    struct tm local;
    if (!gmtime_r(&local_now, &local)) return false;
    time_t wall_midnight = local_now -
        (local.tm_hour * 3600 + local.tm_min * 60 + local.tm_sec);
    *start = sys_time_local_wall_to_utc_near(wall_midnight, now);
    *end = sys_time_local_wall_to_utc_near(
        wall_midnight + 86400, *start + 86400) - 1;
    return *start > 0 && *end > *start;
}

static bool energy_whole_months(time_t start, time_t end, int months)
{
    struct tm first, last;
    if (!gmtime_r(&start, &first) || !gmtime_r(&end, &last) ||
        first.tm_mday != 1 || first.tm_hour || first.tm_min || first.tm_sec ||
        last.tm_hour != 23 || last.tm_min != 59 || last.tm_sec != 59)
        return false;
    int month_span = (last.tm_year - first.tm_year) * 12 +
                     last.tm_mon - first.tm_mon + 1;
    if (month_span != months) return false;
    struct tm next_day;
    time_t after = end + 1;
    return gmtime_r(&after, &next_day) && next_day.tm_mday == 1 &&
           next_day.tm_hour == 0 && next_day.tm_min == 0 &&
           next_day.tm_sec == 0;
}

static bool energy_whole_two_years(time_t start, time_t end)
{
    struct tm first;
    return energy_whole_months(start, end, 24) &&
           gmtime_r(&start, &first) && first.tm_mon == 0;
}

static const char *energy_statistics_period(time_t start, time_t end)
{
    time_t duration = end - start;
    if (duration <= 2 * 86400) return "hour";
    if (duration <= 30 * 86400 || energy_whole_months(start, end, 1))
        return "day";
    if (duration <= 90 * 86400 || energy_whole_months(start, end, 3))
        return "week";
    if (duration <= 730 * 86400 || energy_whole_two_years(start, end))
        return "month";
    return "year";
}

/* First day of the week follows the locale rule: Sunday-first for
 * en/ko/pt-BR, Monday-first for every other supported language. */
static bool energy_week_starts_sunday(void)
{
    const char *locale = i18n_get_locale();
    return locale != NULL &&
           (strcmp(locale, "en") == 0 ||
            strcmp(locale, "ko") == 0 ||
            strcmp(locale, "pt-BR") == 0);
}

/* HA period endpoints align to calendar boundaries. Request daily rows for
 * coarser views so selected edge buckets can be clipped exactly. */
static const char *energy_fetch_period(const char *period)
{
    return period && (strcmp(period, "week") == 0 ||
                      strcmp(period, "month") == 0) ? "day" : period;
}

static bool energy_range(const energy_graph_t *card, time_t *start, time_t *end,
                         const char **period)
{
    if (!card->has_period) {
        *period = "hour";
        return today_range(start, end);
    }
    *period = energy_statistics_period(card->period_start, card->period_end);
    time_t wall_start = card->period_start;
    if (strcmp(*period, "year") == 0) {
        struct tm first;
        if (!gmtime_r(&wall_start, &first)) return false;
        wall_start -= first.tm_hour * 3600 + first.tm_min * 60 + first.tm_sec;
        wall_start -= first.tm_yday * 86400;
    }
    return sys_time_local_wall_to_utc(wall_start, start) &&
           sys_time_local_wall_to_utc(card->period_end, end);
}

static const char *energy_empty_text(const energy_graph_t *card)
{
    if (!card->has_period) return i18n_get(I18N_ENERGY_NO_DATA);
    time_t now = time(NULL);
    if (now < 1577836800) return i18n_get(I18N_ENERGY_NO_DATA_PERIOD);
    time_t local_now = now + sys_time_get_utc_offset_at(now);
    struct tm today, selected;
    if (gmtime_r(&local_now, &today) &&
        gmtime_r(&card->period_start, &selected) &&
        today.tm_year == selected.tm_year &&
        today.tm_yday == selected.tm_yday)
        return i18n_get(I18N_ENERGY_NO_DATA);
    return i18n_get(I18N_ENERGY_NO_DATA_PERIOD);
}

static void energy_schedule(energy_graph_t *card, bool success)
{
    if (!card->timer) return;
    if (success) {
        card->failure_count = 0;
        /* The collection Store owns periodic refreshes. */
        lv_timer_pause(card->timer);
        return;
    }
    if (card->failure_count < 4) card->failure_count++;
    static const uint32_t retry_ms[] = {5000, 15000, 30000, 60000};
    uint32_t delay = retry_ms[card->failure_count - 1];
    lv_timer_set_period(card->timer, delay);
    lv_timer_reset(card->timer);
    lv_timer_resume(card->timer);
}

static void energy_result_cb(int request_id, esp_err_t err,
    const cJSON *result, const cJSON *error, void *user_ctx)
{
    (void)request_id;
    (void)error;
    energy_graph_t *card = user_ctx;
    lvgl_port_lock(0);
    card->pending = false;
    card->request_id = 0;
    if (!card->root) {
        energy_free(card);
        lvgl_port_unlock();
        return;
    }
    bool valid = err == ESP_OK && result;
    cJSON *copy = valid ? cJSON_Duplicate(result, true) : NULL;
    if (!copy) valid = false;
    if (card->stage == ENERGY_REQ_STATS) {
        time_t current_start, current_end;
        const char *period;
        bool range_valid = energy_range(card, &current_start,
                                        &current_end, &period);
        bool stale = card->refresh_after_pending || !range_valid ||
            current_start != card->request_start ||
            current_end != card->request_end ||
            (card->has_store_revision &&
             card->request_store_revision != card->store_revision);
        if (stale) {
            cJSON_Delete(copy);
            if (card->store_ready) {
                card->refresh_after_pending = false;
                card->stage = ENERGY_REQ_STATS;
                energy_fetch(card);
            } else {
                card->refresh_after_pending = true;
                energy_schedule(card, true);
            }
            lvgl_port_unlock();
            return;
        }
    }
    if (valid) {
        cJSON **destination = card->stage == ENERGY_REQ_PREFS ? &card->prefs :
            card->stage == ENERGY_REQ_INFO ? &card->info :
            card->stage == ENERGY_REQ_CONFIG ? &card->hass_config :
            card->stage == ENERGY_REQ_METADATA ? &card->metadata : &card->stats;
        cJSON_Delete(*destination);
        *destination = copy;
        if (card->stage == ENERGY_REQ_STATS) {
            card->stats_stale = false;
            energy_render(card);
            if ((!card->chart || card->empty_chart) &&
                card->empty_retry_count < 2) {
                card->empty_retry_count++;
                lv_timer_set_period(card->timer,
                    card->empty_retry_count == 1 ? 5000 : 15000);
                lv_timer_reset(card->timer);
                lv_timer_resume(card->timer);
                lvgl_port_unlock();
                return;
            }
            if (card->chart && !card->empty_chart)
                card->empty_retry_count = 0;
            if (card->render_timer && !energy_names_ready(card)) {
                card->name_retry_count = 10;
                lv_timer_set_period(card->render_timer, 1000);
                lv_timer_reset(card->render_timer);
                lv_timer_resume(card->render_timer);
            }
            energy_schedule(card, true);
            lvgl_port_unlock();
            return;
        }
        card->stage++;
        energy_fetch(card);
    } else {
        cJSON_Delete(copy);
        if (!card->chart) energy_message(card, energy_empty_text(card));
        energy_schedule(card, false);
    }
    lvgl_port_unlock();
}

static void energy_fetch(energy_graph_t *card)
{
    if (!card->root || card->pending) return;
    int id = 0;
    esp_err_t err = ESP_FAIL;
    if (card->stage == ENERGY_REQ_PREFS)
        err = app_ha_get_energy_preferences(energy_result_cb, card, &id);
    else if (card->stage == ENERGY_REQ_INFO)
        err = app_ha_get_energy_info(energy_result_cb, card, &id);
    else if (card->stage == ENERGY_REQ_CONFIG)
        err = app_ha_get_energy_config(energy_result_cb, card, &id);
    else if (card->stage == ENERGY_REQ_METADATA || card->stage == ENERGY_REQ_STATS) {
        if (!energy_collect_ids(card)) err = ESP_ERR_NO_MEM;
        else if (!card->id_count) {
            cJSON_Delete(card->stats);
            card->stats = NULL;
            card->stats_stale = false;
            card->stage = ENERGY_REQ_STATS;
            energy_render(card);
            energy_schedule(card, true);
            return;
        } else if (card->stage == ENERGY_REQ_METADATA) {
            energy_track_entities(card, app_get_ha_entity_store());
            err = app_ha_get_statistics_metadata((const char *const *)card->ids,
                card->id_count, energy_result_cb, card, &id);
        } else {
            time_t start, end;
            const char *period;
            const char *types[] = {"change"};
            if (energy_range(card, &start, &end, &period)) {
                card->request_start = start;
                card->request_end = end;
                card->request_store_revision = card->store_revision;
                err = app_ha_get_statistics((const char *const *)card->ids,
                    card->id_count, start, end, energy_fetch_period(period),
                    types, 1, "energy", "kWh", energy_result_cb, card, &id);
            }
        }
    }
    if (err == ESP_OK) {
        card->pending = true;
        card->request_id = id;
        lv_timer_set_period(card->timer, ENERGY_TIMEOUT_MS);
        lv_timer_reset(card->timer);
        lv_timer_resume(card->timer);
    } else {
        energy_schedule(card, false);
    }
}

static void energy_timer_cb(lv_timer_t *timer)
{
    energy_graph_t *card = lv_timer_get_user_data(timer);
    lv_timer_pause(timer);
    if (card->pending) {
        if (app_ha_cancel_statistics(card->request_id) != ESP_OK) {
            lv_timer_set_period(timer, 5000);
            lv_timer_reset(timer);
            lv_timer_resume(timer);
        }
        return;
    }
    energy_fetch(card);
}

/* Coarser buckets hold multiple statistic rows, so sum every row whose start
 * falls inside the bucket instead of matching one exact timestamp. */
static double stat_change_range(const energy_graph_t *card, const char *id,
                                int64_t start_ms, int64_t end_ms)
{
    if (!id || !card->stats || end_ms <= start_ms) return 0;
    const cJSON *rows = cJSON_GetObjectItemCaseSensitive(card->stats, id);
    const cJSON *row = NULL;
    double sum = 0;
    cJSON_ArrayForEach(row, rows) {
        const cJSON *stamp = cJSON_GetObjectItemCaseSensitive(row, "start");
        if (!cJSON_IsNumber(stamp)) continue;
        const int64_t t = (int64_t)stamp->valuedouble;
        if (t < start_ms || t >= end_ms) continue;
        const cJSON *change = cJSON_GetObjectItemCaseSensitive(row, "change");
        if (cJSON_IsNumber(change) && isfinite(change->valuedouble))
            sum += change->valuedouble;
    }
    return sum;
}

static bool stat_has_change_range(const energy_graph_t *card, const char *id,
                                  int64_t start_ms, int64_t end_ms)
{
    if (!id || !card->stats) return false;
    const cJSON *rows = cJSON_GetObjectItemCaseSensitive(card->stats, id);
    const cJSON *row = NULL;
    cJSON_ArrayForEach(row, rows) {
        const cJSON *stamp = cJSON_GetObjectItemCaseSensitive(row, "start");
        const cJSON *change = cJSON_GetObjectItemCaseSensitive(row, "change");
        if (cJSON_IsNumber(stamp) && cJSON_IsNumber(change) &&
            isfinite(change->valuedouble) &&
            (int64_t)stamp->valuedouble >= start_ms &&
            (int64_t)stamp->valuedouble < end_ms)
            return true;
    }
    return false;
}

static bool stat_growth(const energy_graph_t *card, const char *id,
                        double *growth)
{
    if (!id || !card->stats) return false;
    const cJSON *rows = cJSON_GetObjectItemCaseSensitive(card->stats, id);
    if (!cJSON_IsArray(rows)) return false;
    const cJSON *row = NULL;
    double sum = 0;
    bool found = false;
    cJSON_ArrayForEach(row, rows) {
        const cJSON *change = cJSON_GetObjectItemCaseSensitive(row, "change");
        if (cJSON_IsNumber(change) && isfinite(change->valuedouble)) {
            sum += change->valuedouble;
            found = true;
        }
    }
    if (found && growth) *growth = sum;
    return found;
}

static const char *stat_name(const energy_graph_t *card, const char *id)
{
    const cJSON *entry = NULL;
    cJSON_ArrayForEach(entry, card->metadata) {
        const char *candidate = str(entry, "statistic_id");
        if (candidate && id && strcmp(candidate, id) == 0) {
            const char *name = str(entry, "name");
            return name && name[0] ? name : id;
        }
    }
    return id ? id : i18n_get(I18N_ENERGY_SOURCE);
}

static bool energy_names_ready(const energy_graph_t *card)
{
    ha_entity_store_t *store = app_get_ha_entity_store();
    if (!store) return true;
    for (size_t i = 0; i < card->id_count; i++) {
        if (!card->entity_handles[i]) continue;
        ha_entity_snapshot_t snapshot = {0};
        if (ha_entity_store_get(store, card->ids[i], &snapshot) != ESP_OK ||
            snapshot.sync_status == HA_ENTITY_SYNC_UNKNOWN ||
            snapshot.sync_status == HA_ENTITY_SYNC_SYNCING)
            return false;
    }
    return true;
}

static const char *energy_resolved_stat_name(const energy_graph_t *card,
                                             const char *id,
                                             char *buffer, size_t size)
{
    if (id && strchr(id, '.') && !strchr(id, ':')) {
        ha_entity_store_t *store = app_get_ha_entity_store();
        ha_entity_snapshot_t snapshot = {0};
        if (store && ha_entity_store_get(store, id, &snapshot) == ESP_OK &&
            snapshot.friendly_name[0]) {
            snprintf(buffer, size, "%s", snapshot.friendly_name);
            return buffer;
        }
    }
    return stat_name(card, id);
}

static bool energy_is_usage_statistic(const energy_graph_t *card, const char *id)
{
    if (!id) return false;
    const cJSON *source = NULL;
    cJSON_ArrayForEach(source, sources(card)) {
        const char *type = str(source, "type");
        if (!type || (strcmp(type, "grid") != 0 &&
                      strcmp(type, "solar") != 0 &&
                      strcmp(type, "home") != 0 &&
                      strcmp(type, "battery") != 0))
            continue;
        const char *keys[] = {
            "stat_energy_from", "stat_energy_to", "stat_energy_from_grid",
            "stat_energy_from_solar", "stat_energy_to_home",
            "stat_energy_to_grid"
        };
        for (size_t i = 0; i < sizeof(keys) / sizeof(keys[0]); i++) {
            const char *candidate = str(source, keys[i]);
            if (candidate && strcmp(candidate, id) == 0) return true;
        }
    }
    return false;
}

static int energy_days_in_month(int year, int month)
{
    static const int days[] = {
        31, 28, 31, 30, 31, 30, 31, 31, 30, 31, 30, 31
    };
    if (month < 0 || month >= 12) return 0;
    if (month != 1) return days[month];
    const int full_year = year + 1900;
    const bool leap = full_year % 4 == 0 &&
        (full_year % 100 != 0 || full_year % 400 == 0);
    return leap ? 29 : 28;
}

static bool energy_append_bucket(energy_model_t *model, int64_t start_ms,
                                 int64_t end_ms)
{
    if (end_ms <= start_ms) return true;
    if (model->bucket_count == ENERGY_MAX_BUCKETS) return false;
    const size_t index = model->bucket_count++;
    model->starts[index] = start_ms;
    model->ends[index] = end_ms;
    model->value_starts[index] = start_ms;
    model->value_ends[index] = end_ms;
    return true;
}

static bool energy_collect_hour_buckets(energy_model_t *model,
                                        int64_t range_start_ms,
                                        int64_t range_end_ms)
{
    for (int64_t start = range_start_ms; start < range_end_ms;) {
        int64_t end = start + ENERGY_HOUR_MS;
        if (end > range_end_ms) end = range_end_ms;
        if (!energy_append_bucket(model, start, end)) return false;
        start = end;
    }
    return model->bucket_count > 0;
}

static bool energy_collect_day_buckets(const energy_graph_t *card,
                                       energy_model_t *model,
                                       int64_t range_start_ms,
                                       int64_t range_end_ms)
{
    struct tm first;
    if (!card->has_period || !gmtime_r(&card->period_start, &first))
        return false;
    time_t wall_day = card->period_start - first.tm_hour * 3600 -
        first.tm_min * 60 - first.tm_sec;
    const time_t selection_end_wall = card->period_end + 1;
    while (wall_day < selection_end_wall) {
        const time_t next_wall_day = wall_day + 86400;
        time_t day_start_utc, next_day_utc;
        if (!sys_time_local_wall_to_utc(wall_day, &day_start_utc) ||
            !sys_time_local_wall_to_utc(next_wall_day, &next_day_utc))
            return false;
        const int64_t bucket_start =
            (int64_t)day_start_utc * 1000 > range_start_ms
                ? (int64_t)day_start_utc * 1000 : range_start_ms;
        const int64_t bucket_end =
            (int64_t)next_day_utc * 1000 < range_end_ms
                ? (int64_t)next_day_utc * 1000 : range_end_ms;
        if (!energy_append_bucket(model, bucket_start, bucket_end))
            return false;
        wall_day = next_wall_day;
    }
    return model->bucket_count > 0;
}

static bool energy_collect_week_buckets(const energy_graph_t *card,
                                        energy_model_t *model,
                                        int64_t range_start_ms,
                                        int64_t range_end_ms)
{
    struct tm first;
    if (!card->has_period || !gmtime_r(&card->period_start, &first))
        return false;
    time_t wall_week = card->period_start - first.tm_hour * 3600 -
        first.tm_min * 60 - first.tm_sec;
    const int week_offset = energy_week_starts_sunday()
        ? first.tm_wday : (first.tm_wday + 6) % 7;
    wall_week -= (time_t)week_offset * 86400;
    const time_t selection_end_wall = card->period_end + 1;
    while (wall_week < selection_end_wall) {
        const time_t next_wall_week = wall_week + 7 * 86400;
        time_t week_start_utc, next_week_utc;
        if (!sys_time_local_wall_to_utc(wall_week, &week_start_utc) ||
            !sys_time_local_wall_to_utc(next_wall_week, &next_week_utc))
            return false;
        const int64_t bucket_start =
            (int64_t)week_start_utc * 1000 > range_start_ms
                ? (int64_t)week_start_utc * 1000 : range_start_ms;
        const int64_t bucket_end =
            (int64_t)next_week_utc * 1000 < range_end_ms
                ? (int64_t)next_week_utc * 1000 : range_end_ms;
        if (!energy_append_bucket(model, bucket_start, bucket_end))
            return false;
        wall_week = next_wall_week;
    }
    return model->bucket_count > 0;
}

/* Rebuild month bars from daily statistics. The first and last bars are
 * clipped to the selected date range; intervening bars cover whole months. */
static bool energy_collect_month_buckets(const energy_graph_t *card,
                                         energy_model_t *model,
                                         int64_t range_start_ms,
                                         int64_t range_end_ms)
{
    struct tm first;
    if (!card->has_period || !gmtime_r(&card->period_start, &first))
        return false;

    time_t month_start_wall = card->period_start -
        (first.tm_mday - 1) * 86400 - first.tm_hour * 3600 -
        first.tm_min * 60 - first.tm_sec;
    const time_t selection_end_wall = card->period_end + 1;
    while (month_start_wall < selection_end_wall) {
        struct tm month;
        if (!gmtime_r(&month_start_wall, &month)) return false;
        const int days = energy_days_in_month(month.tm_year, month.tm_mon);
        if (days <= 0) return false;
        const time_t next_month_wall = month_start_wall + days * 86400;
        time_t month_start_utc, next_month_utc;
        if (!sys_time_local_wall_to_utc(month_start_wall, &month_start_utc) ||
            !sys_time_local_wall_to_utc(next_month_wall, &next_month_utc))
            return false;

        const int64_t bucket_start =
            (int64_t)month_start_utc * 1000 > range_start_ms
                ? (int64_t)month_start_utc * 1000 : range_start_ms;
        const int64_t bucket_end =
            (int64_t)next_month_utc * 1000 < range_end_ms
                ? (int64_t)next_month_utc * 1000 : range_end_ms;
        if (!energy_append_bucket(model, bucket_start, bucket_end))
            return false;
        month_start_wall = next_month_wall;
    }
    return model->bucket_count > 0;
}

/* Rebuild year bars from yearly statistics. Every selected year gets a bar,
 * the edge bars are clipped to the selected date range, and their values
 * still cover the whole fetched calendar year. */
static bool energy_collect_year_buckets(const energy_graph_t *card,
                                        energy_model_t *model)
{
    struct tm first;
    if (!card->has_period || !gmtime_r(&card->period_start, &first))
        return false;
    time_t selection_start_utc, selection_end_utc;
    if (!sys_time_local_wall_to_utc(card->period_start, &selection_start_utc) ||
        !sys_time_local_wall_to_utc(card->period_end, &selection_end_utc))
        return false;
    const int64_t selection_start = (int64_t)selection_start_utc * 1000;
    const int64_t selection_end = ((int64_t)selection_end_utc + 1) * 1000;

    time_t year_start_wall = card->period_start - first.tm_yday * 86400 -
        first.tm_hour * 3600 - first.tm_min * 60 - first.tm_sec;
    const time_t selection_end_wall = card->period_end + 1;
    while (year_start_wall < selection_end_wall) {
        struct tm year;
        if (!gmtime_r(&year_start_wall, &year)) return false;
        const int full_year = year.tm_year + 1900;
        const bool leap = full_year % 4 == 0 &&
            (full_year % 100 != 0 || full_year % 400 == 0);
        const time_t next_year_wall = year_start_wall +
            (leap ? 366 : 365) * 86400;
        time_t year_start_utc, next_year_utc;
        if (!sys_time_local_wall_to_utc(year_start_wall, &year_start_utc) ||
            !sys_time_local_wall_to_utc(next_year_wall, &next_year_utc))
            return false;

        const int64_t value_start = (int64_t)year_start_utc * 1000;
        const int64_t value_end = (int64_t)next_year_utc * 1000;
        const int64_t bucket_start = value_start > selection_start
            ? value_start : selection_start;
        const int64_t bucket_end = value_end < selection_end
            ? value_end : selection_end;
        if (bucket_end > bucket_start) {
            if (!energy_append_bucket(model, bucket_start, bucket_end))
                return false;
            model->value_starts[model->bucket_count - 1] = value_start;
            model->value_ends[model->bucket_count - 1] = value_end;
        }
        year_start_wall = next_year_wall;
    }
    return model->bucket_count > 0;
}

static bool energy_collect_buckets(const energy_graph_t *card, energy_model_t *model)
{
    time_t start, end;
    const char *period;
    if (!energy_range(card, &start, &end, &period)) return false;
    const int64_t range_start = (int64_t)start * 1000;
    const int64_t range_end = ((int64_t)end + 1) * 1000;
    if (strcmp(period, "hour") == 0)
        return energy_collect_hour_buckets(model, range_start, range_end);
    if (strcmp(period, "day") == 0)
        return energy_collect_day_buckets(card, model, range_start, range_end);
    if (strcmp(period, "week") == 0)
        return energy_collect_week_buckets(card, model, range_start, range_end);
    if (strcmp(period, "month") == 0)
        return energy_collect_month_buckets(card, model, range_start,
                                            range_end);
    return energy_collect_year_buckets(card, model);
}

static int energy_series(energy_model_t *model, energy_series_kind_t kind,
                         const char *id, const char *name, uint32_t color,
                         bool combine)
{
    if (combine) {
        for (size_t i = 0; i < model->series_count; i++)
            if (model->series[i].kind == kind) return (int)i;
    }
    if (model->series_count >= ENERGY_MAX_SERIES) return -1;
    size_t index = model->series_count++;
    energy_series_t *s = &model->series[index];
    s->kind = kind;
    s->color = color;
    snprintf(s->id, sizeof(s->id), "%s", id ? id : "");
    snprintf(s->name, sizeof(s->name), "%s", name ? name :
             i18n_get(I18N_ENERGY_SOURCE));
    for (size_t b = 0; b < model->bucket_count; b++) {
        s->points[b].start_ms = model->starts[b];
        s->points[b].end_ms = model->ends[b];
    }
    return (int)index;
}

static void energy_mark_series(energy_model_t *model, int series,
                               bool has_points)
{
    if (series >= 0 && has_points) model->series[series].any = true;
}

static void energy_put(energy_model_t *model, int series, size_t bucket, double value)
{
    if (series < 0 || bucket >= model->bucket_count || !isfinite(value)) return;
    energy_series_t *s = &model->series[series];
    ha_statistics_bucket_t *point = &s->points[bucket];
    point->start_ms = model->starts[bucket];
    point->end_ms = model->ends[bucket];
    point->stat_change += value;
    point->has_stat_change = true;
    if (fabs(point->stat_change) > 1e-9) s->any = true;
}

typedef struct {
    const cJSON *source;
    int from;
    int to;
    bool directions;
} energy_binding_t;

typedef struct {
    double used_total, used_grid, used_solar, used_battery;
    double grid_to_battery;
} energy_consumption_t;

/* Port of energy.ts computeConsumptionSingle, restricted to electricity. */
static energy_consumption_t energy_consumption(double grid, double export,
    double solar, double charge, double discharge, double home,
    bool has_home, bool has_grid, bool has_solar, bool has_export,
    bool measured, double grid_to_battery,
    double solar_to_battery, double battery_to_home, double battery_to_grid)
{
    grid = fmax(grid, 0); export = fmax(export, 0);
    solar = fmax(solar, 0); charge = fmax(charge, 0);
    discharge = fmax(discharge, 0);
    grid_to_battery = fmax(grid_to_battery, 0);
    solar_to_battery = fmax(solar_to_battery, 0);
    battery_to_home = fmax(battery_to_home, 0);
    battery_to_grid = fmax(battery_to_grid, 0);
    double total_charge = charge + (measured ?
        (has_grid ? grid_to_battery : 0) +
        (has_solar ? solar_to_battery : 0) : 0);
    double total_discharge = discharge + (measured ? battery_to_home +
        (has_export ? battery_to_grid : 0) : 0);
    double inferred_total = grid + solar + total_discharge - export - total_charge;
    energy_consumption_t out = {.used_total = has_home ? fmax(home, 0) : inferred_total};
    if (measured) {
        grid = fmax(grid - grid_to_battery, 0);
        export = fmax(export - battery_to_grid, 0);
        solar = fmax(solar - solar_to_battery, 0);
        out.grid_to_battery = grid_to_battery;
    }
    double remaining = fmax(inferred_total - (measured ? battery_to_home : 0), 0);
    double excess = fmax(0, fmin(charge, grid - remaining));
    out.grid_to_battery += excess;
    charge -= excess;
    grid -= excess;
    double solar_charge = fmin(solar, charge);
    charge -= solar_charge;
    solar -= solar_charge;
    double solar_export = fmin(solar, export);
    solar -= solar_export;
    export -= solar_export;
    double battery_export = fmin(discharge, export);
    discharge -= battery_export;
    export -= battery_export;
    double grid_charge = fmin(grid, charge);
    out.grid_to_battery += grid_charge;
    grid -= grid_charge;
    out.used_solar = fmin(remaining, solar);
    remaining -= out.used_solar;
    out.used_battery = fmin(remaining, discharge) +
        (measured ? battery_to_home : 0);
    remaining -= fmin(remaining, discharge);
    out.used_grid = fmin(remaining, grid);
    return out;
}

static void energy_named_label(char *output, size_t size, i18n_key_t key,
                               const char *name)
{
    const i18n_arg_t args[] = {{"name", name}};
    if (!i18n_format(output, size, i18n_get(key), args, 1))
        snprintf(output, size, "%s", name ? name : "");
}

static void energy_grid_label(char *output, size_t size,
                              const energy_graph_t *card,
                              const cJSON *source, const char *id,
                              bool combined, bool exported,
                              bool has_opposite_direction)
{
    const char *source_name = str(source, "name");
    const char *name = combined ? i18n_get(I18N_ENERGY_GRID) : source_name;
    char entity_name[128];
    if (!name || !name[0])
        name = energy_resolved_stat_name(card, id, entity_name,
                                         sizeof(entity_name));
    if ((combined || (source_name && source_name[0])) &&
        has_opposite_direction)
        energy_named_label(output, size,
            exported ? I18N_ENERGY_NAMED_GRID_EXPORTED :
                       I18N_ENERGY_NAMED_GRID_CONSUMED, name);
    else snprintf(output, size, "%s", name);
}

static uint32_t energy_variant(uint32_t color, size_t index)
{
    if (!index) return color;
    unsigned amount = index * 18;
    if (amount > 80) amount = 80;
    uint32_t result = 0;
    for (int shift = 0; shift <= 16; shift += 8) {
        unsigned component = (color >> shift) & 0xff;
        component = screen_theme_get() == SCREEN_THEME_DARK
            ? component + (255 - component) * amount / 255
            : component * (255 - amount) / 255;
        result |= component << shift;
    }
    return result;
}

static bool energy_has_usage_points(const energy_graph_t *card,
                                    const energy_model_t *model)
{
    for (size_t i = 0; i < card->id_count; i++) {
        const char *id = card->ids[i];
        if (!energy_is_usage_statistic(card, id)) continue;
        for (size_t b = 0; b < model->bucket_count; b++) {
            if (stat_has_change_range(card, id, model->value_starts[b],
                                      model->value_ends[b])) return true;
        }
    }
    return false;
}

static bool energy_build_model(const energy_graph_t *card, energy_model_t *model)
{
    if (!energy_collect_buckets(card, model)) return false;
    /* Calendar buckets alone are not data: future ranges have no points. */
    if (!energy_has_usage_points(card, model)) return true;
    const cJSON *source = NULL;
    energy_binding_t grid[ENERGY_MAX_SERIES] = {0};
    energy_binding_t battery[ENERGY_MAX_SERIES] = {0};
    size_t grid_count = 0, battery_count = 0;
    bool has_solar = false, has_home = false;
    bool has_grid = false, has_export = false;
    bool has_battery_to_home = false;
    cJSON_ArrayForEach(source, sources(card)) {
        const char *type = str(source, "type");
        if (!type) continue;
        if (strcmp(type, "grid") == 0 && grid_count < ENERGY_MAX_SERIES) {
            grid[grid_count++].source = source;
            has_grid |= str(source, "stat_energy_from") != NULL;
            has_export |= str(source, "stat_energy_to") != NULL;
        }
        else if (strcmp(type, "battery") == 0 && battery_count < ENERGY_MAX_SERIES) {
            battery[battery_count++].source = source;
            has_battery_to_home |= str(source, "stat_energy_to_home") != NULL;
        }
        else if (strcmp(type, "solar") == 0) has_solar = true;
        else if (strcmp(type, "home") == 0) has_home = true;
    }
    bool combine_grid = card->config.combine_sources && grid_count > 1;
    bool combine_battery = card->config.combine_sources && battery_count > 1;
    const uint32_t grid_color = 0x488FC2;
    const uint32_t export_color = screen_theme_get() == SCREEN_THEME_LIGHT
        ? 0x8353D1 : 0xA280DB;
    for (size_t i = 0; i < battery_count; i++) {
        source = battery[i].source;
        const char *id = str(source, "stat_energy_from_grid");
        if (!id) id = str(source, "stat_energy_from_solar");
        if (!id) id = str(source, "stat_energy_to");
        char label[128];
        const char *source_name = str(source, "name");
        bool directions = str(source, "stat_energy_from_grid") ||
            str(source, "stat_energy_from_solar") ||
            str(source, "stat_energy_to_home") ||
            str(source, "stat_energy_to_grid");
        char entity_name[128];
        const char *name = source_name;
        if (!name || !name[0]) {
            const char *primary = str(source, "stat_energy_to_home");
            if (!primary) primary = str(source, "stat_energy_to_grid");
            if (!primary) primary = id;
            name = energy_resolved_stat_name(card, directions ? primary : id,
                                              entity_name, sizeof(entity_name));
        }
        if (combine_battery || (source_name && source_name[0]) || directions) {
            energy_named_label(label, sizeof(label),
                I18N_ENERGY_NAMED_BATTERY_CHARGED,
                combine_battery ? i18n_get(I18N_ENERGY_BATTERY) : name);
            name = label;
        }
        battery[i].to = energy_series(model, ENERGY_TO_BATTERY, id,
            name, energy_variant(0xF06292, combine_battery ? 0 : i),
            combine_battery);
        battery[i].directions = str(source, "stat_energy_from_grid") ||
            str(source, "stat_energy_from_solar") ||
            str(source, "stat_energy_to_home") ||
            str(source, "stat_energy_to_grid");
        energy_mark_series(model, battery[i].to,
            battery[i].directions ?
                stat_growth(card, str(source, "stat_energy_from_grid"), NULL) ||
                stat_growth(card, str(source, "stat_energy_from_solar"), NULL) :
                stat_growth(card, id, NULL));
    }
    for (size_t i = 0; i < grid_count; i++) {
        source = grid[i].source;
        const char *id = str(source, "stat_energy_to");
        char label[128];
        energy_grid_label(label, sizeof(label), card, source, id,
            combine_grid, true, combine_grid ? has_grid :
            str(source, "stat_energy_from") != NULL);
        if (id) grid[i].to = energy_series(model, ENERGY_TO_GRID, id,
            label,
            energy_variant(export_color, combine_grid ? 0 : i), combine_grid);
        else grid[i].to = -1;
        energy_mark_series(model, grid[i].to, stat_growth(card, id, NULL));
    }
    int solar_index = has_solar ? energy_series(model, ENERGY_USED_SOLAR,
        "used_solar", i18n_get(I18N_ENERGY_SOLAR), 0xFF9800, false) : -1;
    energy_mark_series(model, solar_index, model->bucket_count > 0);
    for (size_t i = 0; i < battery_count; i++) {
        source = battery[i].source;
        const char *id = str(source, "stat_energy_to_home");
        if (!id) id = str(source, "stat_energy_to_grid");
        if (!id) id = str(source, "stat_energy_from");
        char label[128];
        const char *source_name = str(source, "name");
        char entity_name[128];
        const char *name = source_name;
        if (!name || !name[0])
            name = energy_resolved_stat_name(card, id, entity_name,
                                              sizeof(entity_name));
        if (combine_battery || (source_name && source_name[0]) ||
            battery[i].directions) {
            energy_named_label(label, sizeof(label),
                I18N_ENERGY_NAMED_BATTERY_DISCHARGED,
                combine_battery ? i18n_get(I18N_ENERGY_BATTERY) : name);
            name = label;
        }
        battery[i].from = energy_series(model, ENERGY_FROM_BATTERY, id,
            name,
            energy_variant(0x4DB6AC, combine_battery ? 0 : i),
            combine_battery);
    }
    int battery_fallback = battery_count ? energy_series(model,
        ENERGY_USED_BATTERY, "used_battery", i18n_get(I18N_ENERGY_BATTERY),
        0x4DB6AC, false) : -1;
    for (size_t i = 0; i < grid_count; i++) {
        source = grid[i].source;
        const char *id = str(source, "stat_energy_from");
        char label[128];
        energy_grid_label(label, sizeof(label), card, source, id,
            combine_grid, false, combine_grid ? has_export :
            str(source, "stat_energy_to") != NULL);
        if (id) grid[i].from = energy_series(model, ENERGY_FROM_GRID, id,
            label,
            energy_variant(grid_color, combine_grid ? 0 : i), combine_grid);
        else grid[i].from = -1;
    }
    int grid_fallback = grid_count ? energy_series(model, ENERGY_USED_GRID,
        "used_grid", i18n_get(I18N_ENERGY_GRID), grid_color, false) : -1;
    const char *home_name = NULL;
    cJSON_ArrayForEach(source, sources(card)) {
        if (str(source, "type") && strcmp(str(source, "type"), "home") == 0) {
            home_name = str(source, "name");
            break;
        }
    }
    if (!home_name || !home_name[0])
        home_name = str(card->hass_config, "location_name");
    if (!home_name || !home_name[0]) home_name = i18n_get(I18N_STATE_HOME);
    int home_index = has_home ? energy_series(model, ENERGY_USED_HOME,
        "used_home", home_name,
        0x03A9F4, false) : -1;
    energy_mark_series(model, home_index, model->bucket_count > 0);
    if (model->series_count == ENERGY_MAX_SERIES &&
        (grid_count + battery_count > ENERGY_MAX_SERIES / 2))
        ESP_LOGW(TAG, "Energy series limit reached");

    for (size_t b = 0; b < model->bucket_count; b++) {
        const int64_t bucket_start = model->value_starts[b];
        const int64_t bucket_end = model->value_ends[b];
        double imported = 0, exported = 0, solar = 0, charge = 0;
        double discharge = 0, home = 0, measured_grid_charge = 0;
        double measured_solar_charge = 0, measured_home = 0;
        double measured_export = 0;
        double grid_values[ENERGY_MAX_SERIES] = {0};
        double battery_values[ENERGY_MAX_SERIES] = {0};
        double directional_home = 0;
        bool measured = false;
        cJSON_ArrayForEach(source, sources(card)) {
            const char *type = str(source, "type");
            if (!type) continue;
            if (strcmp(type, "solar") == 0)
                solar += stat_change_range(card,
                    str(source, "stat_energy_from"), bucket_start, bucket_end);
            else if (strcmp(type, "home") == 0)
                home += stat_change_range(card,
                    str(source, "stat_energy_to"), bucket_start, bucket_end);
        }
        for (size_t i = 0; i < grid_count; i++) {
            source = grid[i].source;
            grid_values[i] = stat_change_range(card,
                str(source, "stat_energy_from"), bucket_start, bucket_end);
            imported += grid_values[i];
            double value = stat_change_range(card,
                str(source, "stat_energy_to"), bucket_start, bucket_end);
            exported += value;
            energy_put(model, grid[i].to, b, -value);
        }
        for (size_t i = 0; i < battery_count; i++) {
            source = battery[i].source;
            double charged = 0;
            if (battery[i].directions) {
                measured = true;
                double gc = stat_change_range(card,
                    str(source, "stat_energy_from_grid"), bucket_start, bucket_end);
                double sc = stat_change_range(card,
                    str(source, "stat_energy_from_solar"), bucket_start, bucket_end);
                double bh = stat_change_range(card,
                    str(source, "stat_energy_to_home"), bucket_start, bucket_end);
                double bg = stat_change_range(card,
                    str(source, "stat_energy_to_grid"), bucket_start, bucket_end);
                charged = gc + sc;
                measured_grid_charge += gc;
                measured_solar_charge += sc;
                measured_home += bh;
                measured_export += bg;
                directional_home += bh;
                battery_values[i] = bh;
            } else {
                charged = stat_change_range(card,
                    str(source, "stat_energy_to"), bucket_start, bucket_end);
                battery_values[i] = stat_change_range(card,
                    str(source, "stat_energy_from"), bucket_start, bucket_end);
                charge += charged;
                discharge += battery_values[i];
            }
            energy_put(model, battery[i].to, b, -charged);
        }
        energy_consumption_t used = energy_consumption(imported, exported,
            solar, charge, discharge, home, has_home, has_grid,
            has_solar, has_export, measured,
            measured_grid_charge, measured_solar_charge,
            measured_home, measured_export);
        model->total += used.used_total;
        energy_put(model, solar_index, b, used.used_solar);
        if (home_index >= 0)
            energy_put(model, home_index, b, fmax(0,
                used.used_total - used.used_grid - used.used_solar -
                used.used_battery));

        double grid_not_used = has_battery_to_home ? imported - used.used_grid :
            used.grid_to_battery;
        double grid_total = 0;
        size_t grid_significant = 0, grid_single = 0;
        for (size_t i = 0; i < grid_count; i++) grid_total += grid_values[i];
        for (size_t i = 0; i < grid_count; i++) {
            if (grid_values[i] > grid_total * 0.01) {
                grid_significant++;
                grid_single = i;
            }
        }
        if (fabs(grid_not_used) >= 0.0005 && grid_count) {
            if (combine_grid) {
                energy_put(model, grid[0].from, b, used.used_grid);
                for (size_t i = 0; i < grid_count; i++)
                    energy_mark_series(model, grid[0].from,
                        stat_has_change_range(card, str(grid[i].source, "stat_energy_from"), bucket_start, bucket_end));
            } else if (grid_significant == 1) {
                energy_put(model, grid[grid_single].from, b, used.used_grid);
                energy_mark_series(model, grid[grid_single].from,
                    stat_has_change_range(card,
                        str(grid[grid_single].source, "stat_energy_from"),
                        bucket_start, bucket_end));
            } else energy_put(model, grid_fallback, b, used.used_grid);
        } else {
            for (size_t i = 0; i < grid_count; i++) {
                energy_put(model, grid[i].from, b, grid_values[i]);
                energy_mark_series(model, grid[i].from,
                    stat_has_change_range(card, str(grid[i].source, "stat_energy_from"), bucket_start, bucket_end));
            }
        }

        if (combine_battery) {
            energy_put(model, battery[0].from, b, used.used_battery);
            for (size_t i = 0; i < battery_count; i++) {
                const cJSON *battery_source = battery[i].source;
                energy_mark_series(model, battery[0].from,
                    stat_has_change_range(card, str(battery_source, "stat_energy_to_home"), bucket_start, bucket_end) ||
                    stat_has_change_range(card, str(battery_source, "stat_energy_to_grid"), bucket_start, bucket_end) ||
                    stat_has_change_range(card, str(battery_source, "stat_energy_from"), bucket_start, bucket_end));
            }
            continue;
        }

        double battery_total = 0;
        size_t battery_significant = 0, battery_single = 0;
        for (size_t i = 0; i < battery_count; i++)
            if (!battery[i].directions) battery_total += battery_values[i];
        for (size_t i = 0; i < battery_count; i++) {
            if (!battery[i].directions &&
                battery_values[i] > battery_total * 0.01) {
                battery_significant++;
                battery_single = i;
            }
        }
        double estimated_used = fmax(0, used.used_battery - directional_home);
        double battery_not_used = battery_total - estimated_used;
        for (size_t i = 0; i < battery_count; i++) {
            if (battery[i].directions) {
                energy_put(model, battery[i].from, b, battery_values[i]);
                energy_mark_series(model, battery[i].from,
                    stat_has_change_range(card,
                        str(battery[i].source, "stat_energy_to_home"),
                        bucket_start, bucket_end));
            }
        }
        if (fabs(battery_not_used) >= 0.0005 && battery_total > 0) {
            if (battery_significant == 1) {
                energy_put(model, battery[battery_single].from, b, estimated_used);
                energy_mark_series(model, battery[battery_single].from,
                    stat_has_change_range(card,
                        str(battery[battery_single].source, "stat_energy_from"),
                        bucket_start, bucket_end));
            } else energy_put(model, battery_fallback, b, estimated_used);
        } else {
            for (size_t i = 0; i < battery_count; i++)
                if (!battery[i].directions) {
                    energy_put(model, battery[i].from, b, battery_values[i]);
                    energy_mark_series(model, battery[i].from,
                        stat_has_change_range(card,
                            str(battery[i].source, "stat_energy_from"),
                            bucket_start, bucket_end));
                }
        }
    }

    const cJSON *cost_sensors = cJSON_GetObjectItemCaseSensitive(card->info, "cost_sensors");
    for (size_t i = 0; i < grid_count; i++) {
        source = grid[i].source;
        const char *from = str(source, "stat_energy_from");
        const char *to = str(source, "stat_energy_to");
        const char *cost = str(source, "stat_cost");
        const char *compensation = str(source, "stat_compensation");
        if (!cost) cost = str(cost_sensors, from);
        if (!compensation) compensation = str(cost_sensors, to);
        double growth = 0;
        if (from && cost &&
            (stat_growth(card, from, NULL) ||
             (stat_growth(card, cost, &growth) && growth != 0))) {
            if (!stat_growth(card, cost, &growth)) growth = 0;
            model->cost += growth;
            model->has_cost = true;
        }
        if (to && compensation &&
            (stat_growth(card, to, NULL) ||
             (stat_growth(card, compensation, &growth) && growth != 0))) {
            if (!stat_growth(card, compensation, &growth)) growth = 0;
            model->cost -= growth;
            model->has_cost = true;
        }
    }
    if (grid_count) {
        const cJSON *fixed_costs = cJSON_GetObjectItemCaseSensitive(
            card->prefs, "fixed_costs");
        const cJSON *fixed_sensors = cJSON_GetObjectItemCaseSensitive(
            card->info, "fixed_cost_sensors");
        const cJSON *fixed = NULL;
        cJSON_ArrayForEach(fixed, fixed_costs) {
            const char *type = str(fixed, "type");
            if (!type || strcmp(type, "grid") != 0) continue;
            double growth = 0;
            if (stat_growth(card,
                    str(fixed_sensors, str(fixed, "id")), &growth)) {
                model->cost += growth;
                model->has_cost = true;
            }
        }
    }
    return true;
}

static bool energy_legend_toggle(void *user_data, size_t entity_index,
    uint32_t stat_type, uint32_t available_mask, bool solo)
{
    (void)stat_type;
    energy_graph_t *card = user_data;
    if (!card || !card->root || entity_index >= ENERGY_MAX_SERIES) return false;
    uint32_t bit = 1u << entity_index;
    if (solo) {
        if ((card->hidden_mask & available_mask) == (available_mask & ~bit))
            card->hidden_mask &= ~available_mask;
        else card->hidden_mask = (card->hidden_mask & ~available_mask) |
            (available_mask & ~bit);
    } else card->hidden_mask ^= bit;
    if (!card->render_timer || !card->stats) return false;
    lv_timer_set_period(card->render_timer, 1);
    lv_timer_reset(card->render_timer);
    lv_timer_resume(card->render_timer);
    return true;
}

static void energy_render_timer_cb(lv_timer_t *timer)
{
    energy_graph_t *card = lv_timer_get_user_data(timer);
    lv_timer_pause(timer);
    bool names_pending = card->name_retry_count && !energy_names_ready(card);
    if (names_pending) card->name_retry_count--;
    else card->name_retry_count = 0;
    energy_render(card);
    if (names_pending && card->name_retry_count) {
        lv_timer_set_period(timer, 1000);
        lv_timer_reset(timer);
        lv_timer_resume(timer);
    }
}

#if 0 /* Temporarily hide the cost chip; keep its formatter for restoration. */
static void energy_format_cost(char *output, size_t output_size,
                               double value, const char *currency)
{
    char number[48];
    const i18n_number_options_t format = {
        true, I18N_NUMBER_FRACTION_FIXED,
        currency && strcmp(currency, "JPY") == 0 ? 0 : 2
    };
    double magnitude = fabs(value);
    if (!i18n_format_number_double(number, sizeof(number), magnitude, &format))
        snprintf(number, sizeof(number), "%.2f", magnitude);
    const char *symbol = currency;
    if (strcmp(currency, "CNY") == 0) symbol = "CN\xC2\xA5";
    else if (strcmp(currency, "USD") == 0) symbol = "$";
    else if (strcmp(currency, "EUR") == 0) symbol = "\xE2\x82\xAC";
    else if (strcmp(currency, "GBP") == 0) symbol = "\xC2\xA3";
    else if (strcmp(currency, "JPY") == 0) symbol = "\xC2\xA5";
    snprintf(output, output_size, "%s%s%s%s", signbit(value) ? "-" : "",
             symbol, symbol == currency ? " " : "", number);
}
#endif

static void energy_render(energy_graph_t *card)
{
    if (!card->root || card->stats_stale) return;
    energy_model_t *model = heap_caps_calloc(1, sizeof(*model),
        MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
    if (!model) model = calloc(1, sizeof(*model));
    if (!model) return;
    if (!energy_build_model(card, model)) {
        heap_caps_free(model);
        energy_message(card, energy_empty_text(card));
        return;
    }
    ha_statistics_chart_entity_t entities[ENERGY_MAX_SERIES] = {0};
    size_t count = 0;
    for (size_t i = 0; i < model->series_count; i++) {
        energy_series_t *s = &model->series[i];
        if (!s->any) continue;
        entities[count++] = (ha_statistics_chart_entity_t){
            .id = s->id, .name = s->name,
            .color = lv_color_hex(s->color),
            .points = s->points, .point_count = model->bucket_count,
        };
    }
    if (card->chart && !card->reset_bar_view)
        card->bar_view_end_ms = ha_statistics_chart_bar_view_end_ms(card->chart);
    if (card->chart)
        card->legend_expanded =
            ha_statistics_chart_legend_expanded(card->chart);
    lv_obj_clean(card->root);
    card->chart = NULL;
    card->empty_chart = false;
    card->reset_bar_view = false;
    const int width = bsp_lcd_is_landscape()
        ? HA_STAT_CHART_WIDTH_LANDSCAPE : HA_STAT_CHART_WIDTH_PORTRAIT;
    int header_height = ENERGY_HEADER_VERTICAL_PADDING;
    if (card->config.title && card->config.title[0]) {
        const lv_font_t *title_font = ha_ui_font_regular(20);
        const lv_font_t *chip_font = ha_ui_font_regular(14);
        const int title_line_height = lv_font_get_line_height(title_font);
        const int chip_line_height = lv_font_get_line_height(chip_font);
        const int chip_height = chip_line_height +
            ENERGY_CHIP_VERTICAL_PADDING * 2 + 2;
        int chip_width = 0;
        lv_obj_t *chip = NULL;
        lv_obj_t *title = lv_label_create(card->root);
        lv_label_set_text(title, card->config.title);
        lv_obj_set_style_text_font(title, title_font, 0);
        if (model->total > 0) {
            char number[48];
            const i18n_number_options_t format = {
                true, I18N_NUMBER_FRACTION_MAXIMUM, 2
            };
            if (!i18n_format_number_double(number, sizeof(number),
                                           model->total, &format))
                snprintf(number, sizeof(number), "%.2f", model->total);
            char quantity[64];
            snprintf(quantity, sizeof(quantity), "%s kWh", number);
            char summary_text[96];
            const i18n_arg_t args[] = {{"num", quantity}};
            if (!i18n_format(summary_text, sizeof(summary_text),
                             i18n_get(I18N_ENERGY_TOTAL_USAGE), args, 1))
                summary_text[0] = '\0';
            lv_point_t summary_size;
            lv_text_get_size(&summary_size, summary_text, chip_font, 0, 0,
                             LV_COORD_MAX, LV_TEXT_FLAG_NONE);
            chip = lv_obj_create(card->root);
            lv_obj_remove_style_all(chip);
            lv_obj_remove_flag(chip, LV_OBJ_FLAG_SCROLLABLE |
                                    LV_OBJ_FLAG_CLICKABLE);
            lv_obj_set_style_bg_opa(chip, LV_OPA_TRANSP, 0);
            lv_obj_set_style_border_width(chip, 1, 0);
            lv_obj_set_style_border_color(chip,
                lv_color_hex(screen_theme_get_palette()->divider), 0);
            lv_obj_set_style_border_opa(chip, LV_OPA_COVER, 0);
            lv_obj_set_style_radius(chip, 8, 0);
            lv_obj_t *summary = lv_label_create(chip);
            lv_label_set_text(summary, summary_text);
            lv_obj_set_style_text_font(summary, chip_font, 0);
            chip_width = summary_size.x +
                ENERGY_CHIP_HORIZONTAL_PADDING * 2 + 2;
            const int max_chip_width = width -
                ENERGY_HEADER_HORIZONTAL_PADDING * 2 -
                ENERGY_HEADER_GAP - 30;
            if (chip_width > max_chip_width)
                chip_width = max_chip_width;
            lv_obj_set_size(chip, chip_width, chip_height);
            lv_obj_set_size(summary, chip_width -
                ENERGY_CHIP_HORIZONTAL_PADDING * 2 - 2,
                chip_line_height);
            lv_label_set_long_mode(summary, LV_LABEL_LONG_DOT);
            lv_obj_set_pos(summary, ENERGY_CHIP_HORIZONTAL_PADDING + 1,
                           ENERGY_CHIP_VERTICAL_PADDING + 1);
        }
#if 0 /* Temporarily hide the cost chip without removing its display code. */
        const char *currency = str(card->hass_config, "currency");
        if (model->has_cost && currency && currency[0]) {
            char cost_text[96];
            energy_format_cost(cost_text, sizeof(cost_text),
                               model->cost, currency);
            lv_obj_t *cost = lv_label_create(card->root);
            lv_label_set_text(cost, cost_text);
            lv_obj_set_style_text_font(cost, ha_ui_font_regular(14), 0);
            lv_obj_align_to(cost, chip, LV_ALIGN_OUT_LEFT_MID, -8, 0);
        }
#endif
        int title_width = width - ENERGY_HEADER_HORIZONTAL_PADDING * 2 -
            (chip_width ? chip_width + ENERGY_HEADER_GAP : 0);
        if (title_width < 30) title_width = 30;
        lv_obj_set_size(title, title_width, title_line_height);
        lv_label_set_long_mode(title, LV_LABEL_LONG_MODE_DOTS);
        lv_obj_set_pos(title, ENERGY_HEADER_HORIZONTAL_PADDING,
                       ENERGY_HEADER_VERTICAL_PADDING);
        header_height = ENERGY_HEADER_VERTICAL_PADDING * 2 +
            (title_line_height > chip_height ? title_line_height : chip_height);
        if (chip) {
            lv_obj_set_pos(chip, width - ENERGY_HEADER_HORIZONTAL_PADDING -
                           chip_width, ENERGY_HEADER_VERTICAL_PADDING +
                           (title_line_height - chip_height) / 2);
        }
    }
    const bool empty = count == 0;
    if (empty) {
        /* Geometry-only buckets retain the usual X-axis tick placement. */
        ha_statistics_bucket_t *points = model->series[0].points;
        for (size_t b = 0; b < model->bucket_count; b++) {
            points[b].start_ms = model->starts[b];
            points[b].end_ms = model->ends[b];
            points[b].has_stat_change = true;
        }
        entities[count++] = (ha_statistics_chart_entity_t){
            .id = "energy_empty", .name = "",
            .points = points, .point_count = model->bucket_count,
        };
    }
    time_t start, end;
    const char *period;
    if (!energy_range(card, &start, &end, &period)) {
        heap_caps_free(model);
        energy_message(card, energy_empty_text(card));
        return;
    }
    /* Keep the chart viewport on the exact selection, even when the fetch
     * period expands to a coarser boundary. */
    time_t view_start = start;
    if (card->has_period &&
        !sys_time_local_wall_to_utc(card->period_start, &view_start))
        view_start = start;
    uint32_t order = HA_STAT_CHANGE;
    ha_statistics_chart_config_t options = {
        .unit = "kWh",
        .period = period,
        .entities = entities,
        .entity_count = count,
        .chart_type = HA_STAT_CHART_BAR_STACK,
        .stat_types = HA_STAT_CHANGE,
        .stat_type_order = &order,
        .stat_type_count = 1,
        .start_time = view_start,
        .end_time = end + 1,
        .statistics_end_ms = (int64_t)(end + 1) * 1000,
        .hide_legend = empty || !card->config.show_legend,
        .empty_text = empty ? energy_empty_text(card) : NULL,
        .raw_mode = true,
        .expand_legend = card->legend_expanded,
        .show_all_legend = empty,
        .hidden_entity_mask = empty ? 0 : card->hidden_mask,
        .legend_toggle = energy_legend_toggle,
        .legend_user_data = card,
        .bar_view_end_ms = card->bar_view_end_ms,
    };
    lv_obj_t *chart = ha_statistics_chart_create(card->root, &options);
    if (chart) {
        card->chart = chart;
        card->empty_chart = empty;
        lv_obj_set_pos(chart, 0, header_height);
        lv_obj_update_layout(chart);
        lv_obj_set_height(card->root, header_height + lv_obj_get_height(chart) + 8);
        lv_obj_update_layout(card->root);
    } else energy_message(card, energy_empty_text(card));
    heap_caps_free(model);
}

lv_obj_t *ha_energy_usage_graph_card_create(lv_obj_t *parent,
    const screen_energy_usage_graph_card_data_t *config)
{
    if (!parent || !config) return NULL;
    energy_graph_t *card = calloc(1, sizeof(*card));
    if (!card) return NULL;
    card->config = *config;
    card->legend_expanded = config->expand_legend;
    card->config.title = config->title ? strdup(config->title) : NULL;
    card->config.collection_key = config->collection_key
        ? strdup(config->collection_key) : NULL;
    if ((config->title && !card->config.title) ||
        (config->collection_key && !card->config.collection_key)) {
        energy_free(card);
        return NULL;
    }
    ha_energy_store_t *store = app_get_ha_energy_store_for_key(
        card->config.collection_key);
    card->has_period = ha_energy_store_get_period(
        store, &card->period_start, &card->period_end);
    card->root = lv_obj_create(parent);
    if (!card->root) { energy_free(card); return NULL; }
    lv_obj_set_size(card->root, bsp_lcd_is_landscape()
        ? HA_STAT_CHART_WIDTH_LANDSCAPE : HA_STAT_CHART_WIDTH_PORTRAIT, 220);
    lv_obj_set_style_pad_all(card->root, 0, 0);
    lv_obj_remove_flag(card->root, LV_OBJ_FLAG_SCROLLABLE);
    lv_obj_set_user_data(card->root, card);
    ha_energy_usage_graph_card_apply_theme(card->root);
    lv_obj_add_event_cb(card->root, energy_delete_cb, LV_EVENT_DELETE, card);
    energy_render(card);
    card->timer = lv_timer_create(energy_timer_cb, 1000, card);
    card->render_timer = lv_timer_create(energy_render_timer_cb, 1, card);
    if (card->render_timer) lv_timer_pause(card->render_timer);
    if (card->timer) {
        lv_timer_pause(card->timer);
        card->stage = ENERGY_REQ_PREFS;
        energy_fetch(card);
    }
    return card->root;
}

void ha_energy_usage_graph_card_set_period(lv_obj_t *root,
                                           time_t start, time_t end)
{
    if (!root || start > end) return;
    energy_graph_t *card = lv_obj_get_user_data(root);
    if (!card || card->root != root) return;
    if (card->has_period && card->period_start == start &&
        card->period_end == end) return;
    card->has_period = true;
    card->period_start = start;
    card->period_end = end;
    card->bar_view_end_ms = 0;
    card->reset_bar_view = true;
    card->empty_retry_count = 0;
    card->failure_count = 0;
    /* Keep the displayed chart until statistics for the new range arrive. */
    card->stats_stale = true;
    if (card->pending) {
        if (card->stage == ENERGY_REQ_STATS)
            card->refresh_after_pending = true;
    } else {
        card->stage = card->metadata ? ENERGY_REQ_STATS : ENERGY_REQ_PREFS;
        energy_fetch(card);
    }
}

size_t ha_energy_usage_graph_card_set_entity_store(lv_obj_t *root,
                                                   ha_entity_store_t *store)
{
    if (!root) return 0;
    energy_graph_t *card = lv_obj_get_user_data(root);
    if (!card || card->root != root) return 0;

    energy_release_entities(card);
    if (!store || card->id_count == 0) return 0;
    return energy_track_entities(card, store);
}

void ha_energy_usage_graph_card_refresh(lv_obj_t *root,
                                       ha_energy_store_t *store)
{
    if (!root || !store) return;
    energy_graph_t *card = lv_obj_get_user_data(root);
    if (!card || card->root != root) return;

    ha_energy_store_snapshot_t snapshot;
    if (ha_energy_store_get_snapshot(store, &snapshot) != ESP_OK) return;

    time_t local_start = 0, local_end = 0;
    bool has_period = ha_energy_store_get_period(store, &local_start,
                                                 &local_end);
    bool period_changed = card->has_period != has_period ||
        (has_period && (card->period_start != local_start ||
                        card->period_end != local_end));
    bool revision_changed = !card->has_store_revision ||
        card->store_revision != snapshot.revision;
    card->has_period = has_period;
    card->period_start = local_start;
    card->period_end = local_end;
    card->store_revision = snapshot.revision;
    card->has_store_revision = true;
    card->store_ready = snapshot.status == HA_ENERGY_STORE_READY;

    if (period_changed) {
        card->bar_view_end_ms = 0;
        card->reset_bar_view = true;
        card->empty_retry_count = 0;
        card->failure_count = 0;
        /* A store period update must not replace the old chart while loading. */
        card->stats_stale = true;
    }

    if (!card->store_ready) {
        if (period_changed && card->pending &&
            card->stage == ENERGY_REQ_STATS)
            card->refresh_after_pending = true;
        return;
    }

    if (!period_changed && !revision_changed &&
        !card->refresh_after_pending) return;
    if (card->pending) {
        if (card->stage == ENERGY_REQ_STATS)
            card->refresh_after_pending = true;
        return;
    }
    if (card->stage == ENERGY_REQ_STATS) {
        card->refresh_after_pending = false;
        energy_fetch(card);
    }
}
