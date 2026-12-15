#include "ha_energy_store.h"

#include <inttypes.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

#include "cJSON.h"
#include "esp_heap_caps.h"
#include "esp_log.h"
#include "esp_timer.h"
#include "freertos/FreeRTOS.h"
#include "freertos/idf_additions.h"
#include "freertos/queue.h"
#include "freertos/semphr.h"
#include "freertos/task.h"
#include "ha_ws.h"
#include "ha_entity_store.h"
#include "sys_time_api.h"

#define DEFAULT_MAX_SOURCES 24
#define DEFAULT_QUEUE_SIZE 8
#define DEFAULT_WORKER_STACK_SIZE 8192
#define DEFAULT_WORKER_PRIORITY 4
#define MIN_VALID_YEAR 2020
#define ERROR_RETRY_DELAY_US (30ULL * 1000000ULL)
#define MAX_DISTRIBUTION_BUCKETS 48
#define CO2_CANDIDATE_MAX 8
#define METRIC_ENTITY_SLOTS_PER_SOURCE 2

static const char *TAG = "ha_energy_store";

typedef enum {
    REQUEST_NONE = 0,
    REQUEST_PREFERENCES,
    REQUEST_CONFIG,
    REQUEST_REGISTRY,
    REQUEST_REGISTRY_LIST,
    REQUEST_INFO,
    REQUEST_METADATA,
    REQUEST_STATISTICS,
    REQUEST_FOSSIL,
} request_stage_t;

typedef enum {
    MESSAGE_SET_ENABLED,
    MESSAGE_REFRESH,
    MESSAGE_SET_PERIOD,
    MESSAGE_RESULT,
    MESSAGE_ENTITY_CHANGED,
    MESSAGE_STOP,
} message_type_t;

typedef struct {
    message_type_t type;
    bool enabled;
    request_stage_t stage;
    esp_err_t result;
    cJSON *json;
    cJSON *error;
} store_message_t;

struct ha_energy_store {
    ha_ws_client_t *ws_client;
    ha_entity_store_t *entity_store;
    ha_entity_listener_handle_t *entity_listener;
    SemaphoreHandle_t lock;
    QueueHandle_t queue;
    TaskHandle_t worker_task;
    TaskHandle_t stop_waiter;
    esp_timer_handle_t refresh_timer;
    ha_energy_source_t *sources;
    ha_entity_handle_t **soc_handles;
    char (*soc_entity_ids)[HA_ENERGY_STATISTIC_ID_MAX];
    ha_entity_handle_t *co2_handles[CO2_CANDIDATE_MAX];
    char co2_entity_ids[CO2_CANDIDATE_MAX][HA_ENERGY_STATISTIC_ID_MAX];
    size_t co2_candidate_count;
    ha_entity_handle_t **metric_handles;
    char (*metric_entity_ids)[HA_ENERGY_STATISTIC_ID_MAX];
    char co2_statistic_id[HA_ENERGY_STATISTIC_ID_MAX];
    bool has_co2_statistic_id;
    char request_period[8];
    size_t max_sources;
    size_t source_count;
    uint32_t worker_stack_size;
    int worker_priority;
    bool prefer_external_memory;
    bool worker_stack_external;
    bool sources_external;
    bool started;
    bool accept_messages;
    bool enabled;
    bool request_inflight;
    bool refresh_pending;
    bool period_refresh_pending;
    bool request_period_only;
    bool statistics_refreshing;
    bool has_statistics_data;
    bool refresh_initialized;
    bool soc_subscription_sync_pending;
    bool co2_subscription_sync_pending;
    bool metric_subscription_sync_pending;
    bool has_selected_period;
    time_t selected_start;
    time_t selected_end;
    uint32_t selection_revision;
    uint32_t request_selection_revision;
    request_stage_t request_stage;
    ha_energy_store_status_t status;
    esp_err_t last_error;
    uint32_t revision;
    uint32_t updated_at_ms;
    char period_start[32];
    char period_end[32];
    bool period_includes_now;
    char currency[HA_ENERGY_CURRENCY_MAX];
    char location_name[HA_ENERGY_NAME_MAX];
    ha_energy_distribution_snapshot_t distribution;
    ha_energy_store_event_cb_t event_cb;
    void *user_ctx;
};

typedef struct {
    int64_t start;
    double from_grid;
    double to_grid;
    double solar;
    double to_battery;
    double from_battery;
    double home;
    bool has_home;
} energy_distribution_bucket_t;

typedef enum {
    BUCKET_FROM_GRID = 0,
    BUCKET_TO_GRID,
    BUCKET_SOLAR,
    BUCKET_TO_BATTERY,
    BUCKET_FROM_BATTERY,
    BUCKET_HOME,
} energy_bucket_field_t;

static void copy_string(char *destination, size_t size, const char *source)
{
    if (!destination || size == 0) {
        return;
    }
    strlcpy(destination, source ? source : "", size);
}

static void fill_snapshot_locked(const ha_energy_store_t *store,
                                 ha_energy_store_snapshot_t *snapshot)
{
    *snapshot = (ha_energy_store_snapshot_t){
        .status = store->status,
        .last_error = store->last_error,
        .revision = store->revision,
        .updated_at_ms = store->updated_at_ms,
        .statistics_refreshing = store->statistics_refreshing,
        .source_count = store->source_count,
    };
    copy_string(snapshot->period_start, sizeof(snapshot->period_start),
                store->period_start);
    copy_string(snapshot->period_end, sizeof(snapshot->period_end),
                store->period_end);
    copy_string(snapshot->currency, sizeof(snapshot->currency), store->currency);
    copy_string(snapshot->location_name, sizeof(snapshot->location_name),
                store->location_name);
}

static void reset_distribution_locked(ha_energy_store_t *store)
{
    memset(&store->distribution, 0, sizeof(store->distribution));
    copy_string(store->distribution.energy_unit,
                sizeof(store->distribution.energy_unit), "kWh");
}

static void fill_distribution_snapshot_locked(
    const ha_energy_store_t *store,
    ha_energy_distribution_snapshot_t *snapshot)
{
    *snapshot = store->distribution;
    snapshot->status = store->status;
    snapshot->last_error = store->last_error;
    snapshot->revision = store->revision;
    snapshot->updated_at_ms = store->updated_at_ms;
    snapshot->statistics_refreshing = store->statistics_refreshing;
}

static void publish_status(ha_energy_store_t *store,
                           ha_energy_store_status_t status,
                           esp_err_t error,
                           bool data_changed)
{
    ha_energy_store_snapshot_t snapshot;
    ha_energy_store_event_cb_t callback;
    void *user_ctx;

    xSemaphoreTake(store->lock, portMAX_DELAY);
    store->status = status;
    store->last_error = error;
    if (data_changed) {
        store->revision++;
        store->updated_at_ms = (uint32_t)(esp_timer_get_time() / 1000);
    }
    fill_snapshot_locked(store, &snapshot);
    callback = store->event_cb;
    user_ctx = store->user_ctx;
    xSemaphoreGive(store->lock);

    ESP_LOGI(TAG, "State: %s, sources=%u, revision=%" PRIu32 ", error=%s",
             ha_energy_store_status_to_string(status),
             (unsigned)snapshot.source_count,
             snapshot.revision,
             esp_err_to_name(error));
    if (callback) {
        callback(store, &snapshot, user_ctx);
    }
}

static bool error_is_not_found(const cJSON *error)
{
    const cJSON *code = cJSON_GetObjectItemCaseSensitive(error, "code");
    return cJSON_IsString(code) && code->valuestring &&
           strcmp(code->valuestring, "not_found") == 0;
}

static ha_energy_source_type_t source_type_from_string(const char *type,
                                                        bool *valid)
{
    *valid = true;
    if (strcmp(type, "grid") == 0) return HA_ENERGY_SOURCE_GRID;
    if (strcmp(type, "solar") == 0) return HA_ENERGY_SOURCE_SOLAR;
    if (strcmp(type, "battery") == 0) return HA_ENERGY_SOURCE_BATTERY;
    if (strcmp(type, "home") == 0) return HA_ENERGY_SOURCE_HOME;
    if (strcmp(type, "gas") == 0) return HA_ENERGY_SOURCE_GAS;
    if (strcmp(type, "water") == 0) return HA_ENERGY_SOURCE_WATER;
    *valid = false;
    return HA_ENERGY_SOURCE_GRID;
}

static const char *json_string(const cJSON *object, const char *key)
{
    const cJSON *item = cJSON_GetObjectItemCaseSensitive(object, key);
    return cJSON_IsString(item) && item->valuestring ? item->valuestring : NULL;
}

static void initialize_metric(ha_energy_metric_t *metric,
                              const char *statistic_id,
                              const char *cost_statistic_id,
                              const char *default_unit)
{
    copy_string(metric->statistic_id, sizeof(metric->statistic_id), statistic_id);
    copy_string(metric->cost_statistic_id, sizeof(metric->cost_statistic_id),
                cost_statistic_id);
    copy_string(metric->unit, sizeof(metric->unit), default_unit);
}

static esp_err_t parse_preferences(ha_energy_store_t *store, const cJSON *result)
{
    const cJSON *energy_sources =
        cJSON_GetObjectItemCaseSensitive(result, "energy_sources");
    if (!cJSON_IsArray(energy_sources)) {
        return HA_WS_ERR_INVALID_RESPONSE;
    }

    xSemaphoreTake(store->lock, portMAX_DELAY);
    memset(store->sources, 0, store->max_sources * sizeof(*store->sources));
    store->source_count = 0;
    store->has_statistics_data = false;
    store->statistics_refreshing = false;
    store->currency[0] = '\0';
    store->location_name[0] = '\0';
    reset_distribution_locked(store);
    const cJSON *source_json = NULL;
    cJSON_ArrayForEach(source_json, energy_sources) {
        const char *type_name = json_string(source_json, "type");
        bool valid = false;
        if (!type_name) {
            continue;
        }
        ha_energy_source_type_t type = source_type_from_string(type_name, &valid);
        if (!valid) {
            continue;
        }
        if (store->source_count >= store->max_sources) {
            ESP_LOGW(TAG, "Energy source limit reached (%u)",
                     (unsigned)store->max_sources);
            break;
        }

        ha_energy_source_t *source = &store->sources[store->source_count];
        source->type = type;
        copy_string(source->name, sizeof(source->name),
                    json_string(source_json, "name"));
        const char *primary_id = NULL;
        const char *secondary_id = NULL;
        const char *primary_cost = NULL;
        const char *secondary_cost = NULL;
        const char *default_unit = "kWh";

        switch (type) {
        case HA_ENERGY_SOURCE_GRID:
            primary_id = json_string(source_json, "stat_energy_from");
            secondary_id = json_string(source_json, "stat_energy_to");
            primary_cost = json_string(source_json, "stat_cost");
            secondary_cost = json_string(source_json, "stat_compensation");
            break;
        case HA_ENERGY_SOURCE_SOLAR:
            primary_id = json_string(source_json, "stat_energy_from");
            break;
        case HA_ENERGY_SOURCE_BATTERY:
            primary_id = json_string(source_json, "stat_energy_from");
            secondary_id = json_string(source_json, "stat_energy_to");
            copy_string(source->soc_entity_id,
                        sizeof(source->soc_entity_id),
                        json_string(source_json, "stat_soc"));
            source->has_soc_entity = source->soc_entity_id[0] != '\0';
            {
                const cJSON *capacity =
                    cJSON_GetObjectItemCaseSensitive(source_json, "capacity");
                if (cJSON_IsNumber(capacity) &&
                    isfinite(capacity->valuedouble) &&
                    capacity->valuedouble > 0) {
                    source->capacity = capacity->valuedouble;
                    source->has_capacity = true;
                }
            }
            break;
        case HA_ENERGY_SOURCE_HOME:
            primary_id = json_string(source_json, "stat_energy_to");
            break;
        case HA_ENERGY_SOURCE_GAS:
        case HA_ENERGY_SOURCE_WATER:
            primary_id = json_string(source_json, "stat_energy_from");
            primary_cost = json_string(source_json, "stat_cost");
            default_unit = "";
            break;
        }

        source->has_primary = primary_id && primary_id[0];
        source->has_secondary = secondary_id && secondary_id[0];
        if (source->has_primary) {
            initialize_metric(&source->primary, primary_id, primary_cost,
                              default_unit);
        }
        if (source->has_secondary) {
            initialize_metric(&source->secondary, secondary_id, secondary_cost,
                              default_unit);
        }
        if (source->has_primary || source->has_secondary) {
            store->source_count++;
        } else {
            memset(source, 0, sizeof(*source));
        }
    }
    xSemaphoreGive(store->lock);
    return ESP_OK;
}

static esp_err_t apply_cost_sensor_map(ha_energy_store_t *store,
                                       const cJSON *result)
{
    const cJSON *cost_sensors =
        cJSON_GetObjectItemCaseSensitive(result, "cost_sensors");
    if (!cJSON_IsObject(cost_sensors)) {
        return HA_WS_ERR_INVALID_RESPONSE;
    }

    xSemaphoreTake(store->lock, portMAX_DELAY);
    for (size_t i = 0; i < store->source_count; i++) {
        ha_energy_source_t *source = &store->sources[i];
        ha_energy_metric_t *metrics[] = {&source->primary, &source->secondary};
        const bool present[] = {source->has_primary, source->has_secondary};
        for (size_t j = 0; j < 2; j++) {
            ha_energy_metric_t *metric = metrics[j];
            if (!present[j] || metric->cost_statistic_id[0]) {
                continue;
            }
            const cJSON *cost = cJSON_GetObjectItemCaseSensitive(
                cost_sensors, metric->statistic_id);
            if (cJSON_IsString(cost) && cost->valuestring) {
                copy_string(metric->cost_statistic_id,
                            sizeof(metric->cost_statistic_id),
                            cost->valuestring);
            }
        }
    }
    xSemaphoreGive(store->lock);
    return ESP_OK;
}

static esp_err_t apply_config(ha_energy_store_t *store, const cJSON *result)
{
    const char *currency = json_string(result, "currency");
    const char *location_name = json_string(result, "location_name");
    if (!currency || !currency[0]) {
        return HA_WS_ERR_INVALID_RESPONSE;
    }
    xSemaphoreTake(store->lock, portMAX_DELAY);
    copy_string(store->currency, sizeof(store->currency), currency);
    copy_string(store->location_name, sizeof(store->location_name), location_name);
    xSemaphoreGive(store->lock);
    return ESP_OK;
}

static esp_err_t apply_registry(ha_energy_store_t *store, const cJSON *result)
{
    if (!cJSON_IsObject(result)) {
        return HA_WS_ERR_INVALID_RESPONSE;
    }

    size_t precision_count = 0;
    xSemaphoreTake(store->lock, portMAX_DELAY);
    for (size_t i = 0; i < store->source_count; i++) {
        ha_energy_source_t *source = &store->sources[i];
        if (source->type != HA_ENERGY_SOURCE_GAS || !source->has_primary) {
            continue;
        }

        ha_energy_metric_t *metric = &source->primary;
        metric->has_display_precision = false;
        metric->display_precision = 0;
        const cJSON *entry = cJSON_GetObjectItemCaseSensitive(
            result, metric->statistic_id);
        if (!cJSON_IsObject(entry)) {
            continue;
        }
        const cJSON *options = cJSON_GetObjectItemCaseSensitive(entry, "options");
        const cJSON *sensor = cJSON_GetObjectItemCaseSensitive(options, "sensor");
        const cJSON *precision = cJSON_GetObjectItemCaseSensitive(
            sensor, "display_precision");
        if (!cJSON_IsNumber(precision)) {
            precision = cJSON_GetObjectItemCaseSensitive(
                sensor, "suggested_display_precision");
        }
        if (cJSON_IsNumber(precision) && precision->valuedouble >= 0 &&
            precision->valuedouble <= 100 &&
            precision->valuedouble == (double)precision->valueint) {
            metric->has_display_precision = true;
            metric->display_precision = (uint8_t)precision->valueint;
            precision_count++;
        }
    }
    xSemaphoreGive(store->lock);
    ESP_LOGI(TAG, "Loaded Gas display precision for %u source(s)",
             (unsigned)precision_count);
    return ESP_OK;
}

static ha_energy_metric_t *find_metric(ha_energy_store_t *store,
                                       const char *statistic_id)
{
    for (size_t i = 0; i < store->source_count; i++) {
        ha_energy_source_t *source = &store->sources[i];
        if (source->has_primary &&
            strcmp(source->primary.statistic_id, statistic_id) == 0) {
            return &source->primary;
        }
        if (source->has_secondary &&
            strcmp(source->secondary.statistic_id, statistic_id) == 0) {
            return &source->secondary;
        }
    }
    return NULL;
}

static esp_err_t apply_metadata(ha_energy_store_t *store, const cJSON *result)
{
    if (!cJSON_IsArray(result)) {
        return HA_WS_ERR_INVALID_RESPONSE;
    }
    xSemaphoreTake(store->lock, portMAX_DELAY);
    const cJSON *metadata = NULL;
    cJSON_ArrayForEach(metadata, result) {
        const char *statistic_id = json_string(metadata, "statistic_id");
        if (!statistic_id) {
            continue;
        }
        ha_energy_metric_t *metric = find_metric(store, statistic_id);
        if (!metric) {
            continue;
        }
        copy_string(metric->name, sizeof(metric->name),
                    json_string(metadata, "name"));
        const char *unit = json_string(metadata,
                                       "statistics_unit_of_measurement");
        if (unit) {
            copy_string(metric->unit, sizeof(metric->unit), unit);
        }
    }
    xSemaphoreGive(store->lock);
    return ESP_OK;
}

static bool sum_statistic_changes(const cJSON *statistics,
                                  const char *statistic_id,
                                  double *sum_out)
{
    const cJSON *values = cJSON_GetObjectItemCaseSensitive(statistics,
                                                           statistic_id);
    if (!cJSON_IsArray(values)) {
        return false;
    }
    bool found = false;
    double sum = 0;
    const cJSON *value = NULL;
    cJSON_ArrayForEach(value, values) {
        const cJSON *change = cJSON_GetObjectItemCaseSensitive(value, "change");
        if (cJSON_IsNumber(change)) {
            sum += change->valuedouble;
            found = true;
        }
    }
    if (found) {
        *sum_out = sum;
    }
    return found;
}

static bool energy_unit_to_kwh_factor(const char *unit, double *factor_out)
{
    if (!factor_out) {
        return false;
    }
    if (!unit || !unit[0] || strcmp(unit, "kWh") == 0) {
        *factor_out = 1.0;
        return true;
    }
    if (strcmp(unit, "Wh") == 0) {
        *factor_out = 0.001;
        return true;
    }
    if (strcmp(unit, "MWh") == 0) {
        *factor_out = 1000.0;
        return true;
    }
    if (strcmp(unit, "GWh") == 0) {
        *factor_out = 1000000.0;
        return true;
    }
    if (strcmp(unit, "TWh") == 0) {
        *factor_out = 1000000000.0;
        return true;
    }
    return false;
}

static energy_distribution_bucket_t *find_or_add_bucket(
    energy_distribution_bucket_t *buckets,
    size_t *bucket_count,
    int64_t start)
{
    for (size_t i = 0; i < *bucket_count; i++) {
        if (buckets[i].start == start) {
            return &buckets[i];
        }
    }
    if (*bucket_count >= MAX_DISTRIBUTION_BUCKETS) {
        return NULL;
    }
    energy_distribution_bucket_t *bucket = &buckets[(*bucket_count)++];
    bucket->start = start;
    return bucket;
}

static esp_err_t add_metric_to_distribution_buckets(
    const cJSON *statistics,
    const ha_energy_metric_t *metric,
    energy_bucket_field_t field,
    energy_distribution_bucket_t *buckets,
    size_t *bucket_count)
{
    if (!metric || !metric->statistic_id[0]) {
        return ESP_OK;
    }
    const cJSON *values = cJSON_GetObjectItemCaseSensitive(
        statistics, metric->statistic_id);
    if (!cJSON_IsArray(values)) {
        return ESP_OK;
    }

    double factor = 0;
    if (!energy_unit_to_kwh_factor(metric->unit, &factor)) {
        ESP_LOGW(TAG, "Cannot use %s unit '%s' in Energy Distribution",
                 metric->statistic_id, metric->unit);
        return ESP_OK;
    }

    const cJSON *value = NULL;
    cJSON_ArrayForEach(value, values) {
        const cJSON *start = cJSON_GetObjectItemCaseSensitive(value, "start");
        const cJSON *change = cJSON_GetObjectItemCaseSensitive(value, "change");
        if (!cJSON_IsNumber(start) || !cJSON_IsNumber(change) ||
            !isfinite(change->valuedouble)) {
            continue;
        }
        energy_distribution_bucket_t *bucket = find_or_add_bucket(
            buckets, bucket_count, (int64_t)start->valuedouble);
        if (!bucket) {
            ESP_LOGE(TAG, "Energy Distribution bucket limit reached (%u)",
                     (unsigned)MAX_DISTRIBUTION_BUCKETS);
            return ESP_ERR_INVALID_SIZE;
        }
        const double amount = change->valuedouble * factor;
        switch (field) {
        case BUCKET_FROM_GRID: bucket->from_grid += amount; break;
        case BUCKET_TO_GRID: bucket->to_grid += amount; break;
        case BUCKET_SOLAR: bucket->solar += amount; break;
        case BUCKET_TO_BATTERY: bucket->to_battery += amount; break;
        case BUCKET_FROM_BATTERY: bucket->from_battery += amount; break;
        case BUCKET_HOME:
            bucket->home += amount;
            bucket->has_home = true;
            break;
        }
    }
    return ESP_OK;
}

static void compute_distribution_bucket(
    const energy_distribution_bucket_t *bucket,
    ha_energy_distribution_snapshot_t *distribution)
{
    double to_grid = fmax(bucket->to_grid, 0);
    double to_battery = fmax(bucket->to_battery, 0);
    double solar = fmax(bucket->solar, 0);
    double from_grid = fmax(bucket->from_grid, 0);
    double from_battery = fmax(bucket->from_battery, 0);
    const double calculated_home =
        from_grid + solar + from_battery - to_grid - to_battery;
    double home_remaining = fmax(calculated_home, 0);

    const double grid_to_battery_first = fmax(
        0, fmin(to_battery, from_grid - home_remaining));
    double grid_to_battery = grid_to_battery_first;
    to_battery -= grid_to_battery_first;
    from_grid -= grid_to_battery_first;

    const double solar_to_battery = fmin(solar, to_battery);
    to_battery -= solar_to_battery;
    solar -= solar_to_battery;

    const double solar_to_grid = fmin(solar, to_grid);
    to_grid -= solar_to_grid;
    solar -= solar_to_grid;

    const double battery_to_grid = fmin(from_battery, to_grid);
    from_battery -= battery_to_grid;

    const double grid_to_battery_second = fmin(from_grid, to_battery);
    grid_to_battery += grid_to_battery_second;
    from_grid -= grid_to_battery_second;

    const double solar_to_home = fmin(home_remaining, solar);
    home_remaining -= solar_to_home;
    const double battery_to_home = fmin(from_battery, home_remaining);
    home_remaining -= battery_to_home;
    const double grid_to_home = fmin(home_remaining, from_grid);

    distribution->grid_to_battery += grid_to_battery;
    distribution->battery_to_grid += battery_to_grid;
    distribution->solar_to_battery += solar_to_battery;
    distribution->solar_to_grid += solar_to_grid;
    distribution->solar_to_home += solar_to_home;
    distribution->battery_to_home += battery_to_home;
    distribution->grid_to_home += grid_to_home;
    distribution->home_total += bucket->has_home
                                    ? fmax(bucket->home, 0)
                                    : fmax(calculated_home, 0);
}

static esp_err_t compute_distribution_locked(
    ha_energy_store_t *store,
    const cJSON *statistics,
    energy_distribution_bucket_t *buckets)
{
    size_t bucket_count = 0;
    reset_distribution_locked(store);

    for (size_t i = 0; i < store->source_count; i++) {
        const ha_energy_source_t *source = &store->sources[i];
        esp_err_t err = ESP_OK;
        double factor = 1.0;
        switch (source->type) {
        case HA_ENERGY_SOURCE_GRID:
            store->distribution.has_grid = true;
            if (source->has_primary &&
                energy_unit_to_kwh_factor(source->primary.unit, &factor)) {
                store->distribution.grid_import += source->primary.value * factor;
                err = add_metric_to_distribution_buckets(
                    statistics, &source->primary, BUCKET_FROM_GRID,
                    buckets, &bucket_count);
            }
            if (err == ESP_OK && source->has_secondary &&
                energy_unit_to_kwh_factor(source->secondary.unit, &factor)) {
                store->distribution.grid_export += source->secondary.value * factor;
                err = add_metric_to_distribution_buckets(
                    statistics, &source->secondary, BUCKET_TO_GRID,
                    buckets, &bucket_count);
            }
            break;
        case HA_ENERGY_SOURCE_SOLAR:
            store->distribution.has_solar = true;
            if (source->has_primary &&
                energy_unit_to_kwh_factor(source->primary.unit, &factor)) {
                store->distribution.solar_production += source->primary.value * factor;
                err = add_metric_to_distribution_buckets(
                    statistics, &source->primary, BUCKET_SOLAR,
                    buckets, &bucket_count);
            }
            break;
        case HA_ENERGY_SOURCE_BATTERY:
            store->distribution.has_battery = true;
            if (source->has_primary &&
                energy_unit_to_kwh_factor(source->primary.unit, &factor)) {
                store->distribution.battery_out += source->primary.value * factor;
                err = add_metric_to_distribution_buckets(
                    statistics, &source->primary, BUCKET_FROM_BATTERY,
                    buckets, &bucket_count);
            }
            if (err == ESP_OK && source->has_secondary &&
                energy_unit_to_kwh_factor(source->secondary.unit, &factor)) {
                store->distribution.battery_in += source->secondary.value * factor;
                err = add_metric_to_distribution_buckets(
                    statistics, &source->secondary, BUCKET_TO_BATTERY,
                    buckets, &bucket_count);
            }
            break;
        case HA_ENERGY_SOURCE_HOME:
            store->distribution.has_home = true;
            if (!store->distribution.home_name[0]) {
                copy_string(store->distribution.home_name,
                            sizeof(store->distribution.home_name), source->name);
            }
            if (source->has_primary) {
                err = add_metric_to_distribution_buckets(
                    statistics, &source->primary, BUCKET_HOME,
                    buckets, &bucket_count);
            }
            break;
        case HA_ENERGY_SOURCE_GAS:
            store->distribution.has_gas = true;
            /* 单位来自统计量元数据，与所选时间段内是否有数据无关：数值缺失时
             * 也要保留单位，否则圆环内只显示 0。 */
            if (source->has_primary && !store->distribution.gas_unit[0]) {
                copy_string(store->distribution.gas_unit,
                            sizeof(store->distribution.gas_unit),
                            source->primary.unit);
            }
            if (source->has_primary && source->primary.has_value) {
                store->distribution.gas_usage += source->primary.value;
                if (source->primary.has_display_precision &&
                    strcmp(store->distribution.gas_unit,
                           source->primary.unit) == 0 &&
                    (!store->distribution.has_gas_display_precision ||
                     source->primary.display_precision >
                         store->distribution.gas_display_precision)) {
                    store->distribution.has_gas_display_precision = true;
                    store->distribution.gas_display_precision =
                        source->primary.display_precision;
                }
            }
            break;
        case HA_ENERGY_SOURCE_WATER:
            store->distribution.has_water = true;
            if (source->has_primary && !store->distribution.water_unit[0]) {
                copy_string(store->distribution.water_unit,
                            sizeof(store->distribution.water_unit),
                            source->primary.unit);
            }
            if (source->has_primary && source->primary.has_value) {
                store->distribution.water_usage += source->primary.value;
            }
            break;
        }
        if (err != ESP_OK) {
            return err;
        }
    }

    for (size_t i = 0; i < bucket_count; i++) {
        compute_distribution_bucket(&buckets[i], &store->distribution);
    }
    store->distribution.home_to_grid = fmax(
        store->distribution.grid_export -
            store->distribution.solar_to_grid -
            store->distribution.battery_to_grid,
        0);
    return ESP_OK;
}

static esp_err_t apply_statistics(ha_energy_store_t *store,
                                  const cJSON *result,
                                  bool *selection_changed)
{
    if (selection_changed) {
        *selection_changed = false;
    }
    if (!cJSON_IsObject(result)) {
        return HA_WS_ERR_INVALID_RESPONSE;
    }
    energy_distribution_bucket_t *buckets = heap_caps_calloc(
        MAX_DISTRIBUTION_BUCKETS, sizeof(*buckets),
        MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
    if (!buckets) {
        buckets = calloc(MAX_DISTRIBUTION_BUCKETS, sizeof(*buckets));
    }
    if (!buckets) {
        return ESP_ERR_NO_MEM;
    }
    ha_energy_source_t *staged_sources = heap_caps_calloc(
        store->max_sources, sizeof(*staged_sources),
        MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
    if (!staged_sources) {
        staged_sources = calloc(store->max_sources, sizeof(*staged_sources));
    }
    if (!staged_sources) {
        free(buckets);
        return ESP_ERR_NO_MEM;
    }

    xSemaphoreTake(store->lock, portMAX_DELAY);
    if (store->request_selection_revision != store->selection_revision) {
        if (selection_changed) {
            *selection_changed = true;
        }
        xSemaphoreGive(store->lock);
        free(buckets);
        free(staged_sources);
        return ESP_OK;
    }
    memcpy(staged_sources, store->sources,
           store->max_sources * sizeof(*staged_sources));
    ha_energy_store_t staged_store = *store;
    staged_store.sources = staged_sources;
    reset_distribution_locked(&staged_store);
    for (size_t i = 0; i < staged_store.source_count; i++) {
        ha_energy_source_t *source = &staged_store.sources[i];
        ha_energy_metric_t *metrics[] = {&source->primary, &source->secondary};
        const bool present[] = {source->has_primary, source->has_secondary};
        for (size_t j = 0; j < 2; j++) {
            ha_energy_metric_t *metric = metrics[j];
            metric->has_value = present[j] &&
                sum_statistic_changes(result, metric->statistic_id,
                                      &metric->value);
            metric->has_cost = present[j] && metric->cost_statistic_id[0] &&
                sum_statistic_changes(result, metric->cost_statistic_id,
                                      &metric->cost);
            /* 所选时间段内没有该统计量时清零，否则会沿用上一时间段的值，
             * 导致数据为 0 的时间段仍显示旧数据、流动点继续移动。 */
            if (!metric->has_value) metric->value = 0;
            if (!metric->has_cost) metric->cost = 0;
        }
    }
    esp_err_t err = compute_distribution_locked(&staged_store, result, buckets);
    const ha_energy_distribution_snapshot_t distribution =
        staged_store.distribution;
    if (err == ESP_OK) {
        memcpy(store->sources, staged_sources,
               store->max_sources * sizeof(*staged_sources));
        store->distribution = staged_store.distribution;
        store->has_statistics_data = true;
        store->statistics_refreshing = false;
    }
    xSemaphoreGive(store->lock);
    free(buckets);
    free(staged_sources);
    if (err == ESP_OK) {
        ESP_LOGI(TAG,
                 "Distribution: grid=%.3f/%.3f solar=%.3f battery=%.3f/%.3f "
                 "home=%.3f flows[g=%.3f s=%.3f b=%.3f] kWh",
                 distribution.grid_import,
                 distribution.grid_export,
                 distribution.solar_production,
                 distribution.battery_in,
                 distribution.battery_out,
                 distribution.home_total,
                 distribution.grid_to_home,
                 distribution.solar_to_home,
                 distribution.battery_to_home);
    }
    return err;
}

static bool add_unique_statistic_id(cJSON *ids, const char *statistic_id)
{
    if (!statistic_id || !statistic_id[0]) {
        return true;
    }
    const cJSON *existing = NULL;
    cJSON_ArrayForEach(existing, ids) {
        if (cJSON_IsString(existing) && existing->valuestring &&
            strcmp(existing->valuestring, statistic_id) == 0) {
            return true;
        }
    }
    cJSON *item = cJSON_CreateString(statistic_id);
    if (!item || !cJSON_AddItemToArray(ids, item)) {
        cJSON_Delete(item);
        return false;
    }
    return true;
}

static cJSON *create_statistic_ids(ha_energy_store_t *store)
{
    cJSON *ids = cJSON_CreateArray();
    if (!ids) {
        return NULL;
    }
    xSemaphoreTake(store->lock, portMAX_DELAY);
    bool ok = true;
    for (size_t i = 0; ok && i < store->source_count; i++) {
        const ha_energy_source_t *source = &store->sources[i];
        const ha_energy_metric_t *metrics[] = {&source->primary,
                                               &source->secondary};
        const bool present[] = {source->has_primary, source->has_secondary};
        for (size_t j = 0; ok && j < 2; j++) {
            if (!present[j]) {
                continue;
            }
            ok = add_unique_statistic_id(ids, metrics[j]->statistic_id) &&
                 add_unique_statistic_id(ids, metrics[j]->cost_statistic_id);
        }
    }
    xSemaphoreGive(store->lock);
    if (!ok) {
        cJSON_Delete(ids);
        return NULL;
    }
    return ids;
}

static cJSON *create_gas_entity_ids(ha_energy_store_t *store)
{
    cJSON *ids = cJSON_CreateArray();
    if (!ids) {
        return NULL;
    }
    xSemaphoreTake(store->lock, portMAX_DELAY);
    bool ok = true;
    for (size_t i = 0; ok && i < store->source_count; i++) {
        const ha_energy_source_t *source = &store->sources[i];
        if (source->type == HA_ENERGY_SOURCE_GAS && source->has_primary) {
            ok = add_unique_statistic_id(ids, source->primary.statistic_id);
        }
    }
    xSemaphoreGive(store->lock);
    if (!ok) {
        cJSON_Delete(ids);
        return NULL;
    }
    return ids;
}

static void release_battery_soc_handles(ha_energy_store_t *store)
{
    if (!store->soc_handles) {
        return;
    }
    for (size_t i = 0; i < store->max_sources; i++) {
        if (store->soc_handles[i]) {
            ha_entity_store_release(store->soc_handles[i]);
            store->soc_handles[i] = NULL;
        }
        if (store->soc_entity_ids) {
            store->soc_entity_ids[i][0] = '\0';
        }
    }
}

static bool battery_soc_id_exists(
    const char (*ids)[HA_ENERGY_STATISTIC_ID_MAX], size_t count,
    const char *entity_id)
{
    for (size_t i = 0; i < count; i++) {
        if (strcmp(ids[i], entity_id) == 0) return true;
    }
    return false;
}

static void sync_battery_soc_subscriptions(ha_energy_store_t *store)
{
    if (!store->entity_store || !store->soc_handles ||
        !store->soc_entity_ids) {
        return;
    }

    char (*desired_ids)[HA_ENERGY_STATISTIC_ID_MAX] = heap_caps_calloc(
        store->max_sources, sizeof(*desired_ids),
        MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
    if (!desired_ids) {
        desired_ids = calloc(store->max_sources, sizeof(*desired_ids));
    }
    if (!desired_ids) {
        ESP_LOGW(TAG, "Cannot reconcile battery SOC subscriptions: no memory");
        return;
    }

    size_t desired_count = 0;
    xSemaphoreTake(store->lock, portMAX_DELAY);
    for (size_t i = 0; i < store->source_count; i++) {
        const ha_energy_source_t *source = &store->sources[i];
        if (!source->has_soc_entity || !source->soc_entity_id[0] ||
            battery_soc_id_exists(desired_ids, desired_count,
                                  source->soc_entity_id)) {
            continue;
        }
        copy_string(desired_ids[desired_count],
                    sizeof(desired_ids[desired_count]),
                    source->soc_entity_id);
        desired_count++;
    }
    xSemaphoreGive(store->lock);

    size_t current_count = 0;
    for (size_t i = 0; i < store->max_sources; i++) {
        if (store->soc_handles[i] && store->soc_entity_ids[i][0]) {
            current_count++;
        }
    }
    bool unchanged = current_count == desired_count;
    for (size_t i = 0; unchanged && i < desired_count; i++) {
        unchanged = battery_soc_id_exists(store->soc_entity_ids,
                                          store->max_sources,
                                          desired_ids[i]);
    }
    if (unchanged) {
        if (store->soc_subscription_sync_pending) {
            esp_err_t sync_err = ha_entity_store_sync(store->entity_store);
            store->soc_subscription_sync_pending = sync_err != ESP_OK;
            if (sync_err != ESP_OK && sync_err != ESP_ERR_INVALID_STATE) {
                ESP_LOGW(TAG, "Cannot retry battery SOC synchronization: %s",
                         esp_err_to_name(sync_err));
            }
        }
        ESP_LOGI(TAG, "Battery SOC subscriptions unchanged: %u%s",
                 (unsigned)desired_count,
                 store->soc_subscription_sync_pending
                     ? " (synchronization pending)"
                     : "");
        free(desired_ids);
        return;
    }

    ha_entity_handle_t **next_handles =
        calloc(store->max_sources, sizeof(*next_handles));
    bool *reused = calloc(store->max_sources, sizeof(*reused));
    bool *newly_acquired = calloc(store->max_sources,
                                  sizeof(*newly_acquired));
    if (!next_handles || !reused || !newly_acquired) {
        free(newly_acquired);
        free(reused);
        free(next_handles);
        free(desired_ids);
        ESP_LOGW(TAG, "Cannot reconcile battery SOC subscriptions: no memory");
        return;
    }

    esp_err_t reconcile_err = ESP_OK;
    for (size_t i = 0; i < desired_count; i++) {
        for (size_t j = 0; j < store->max_sources; j++) {
            if (!reused[j] && store->soc_handles[j] &&
                strcmp(store->soc_entity_ids[j], desired_ids[i]) == 0) {
                next_handles[i] = store->soc_handles[j];
                reused[j] = true;
                break;
            }
        }
        if (next_handles[i]) continue;

        esp_err_t err = ha_entity_store_acquire(
            store->entity_store, desired_ids[i], HA_ENTITY_FIELD_STATE,
            &next_handles[i]);
        if (err != ESP_OK) {
            ESP_LOGW(TAG, "Cannot subscribe to battery SOC %s: %s",
                     desired_ids[i], esp_err_to_name(err));
            reconcile_err = err;
            break;
        }
        newly_acquired[i] = true;
    }

    if (reconcile_err != ESP_OK) {
        for (size_t i = 0; i < desired_count; i++) {
            if (newly_acquired[i] && next_handles[i]) {
                ha_entity_store_release(next_handles[i]);
            }
        }
        free(newly_acquired);
        free(reused);
        free(next_handles);
        free(desired_ids);
        return;
    }

    for (size_t i = 0; i < store->max_sources; i++) {
        if (store->soc_handles[i] && !reused[i]) {
            ha_entity_store_release(store->soc_handles[i]);
        }
        store->soc_handles[i] = NULL;
        store->soc_entity_ids[i][0] = '\0';
    }
    for (size_t i = 0; i < desired_count; i++) {
        store->soc_handles[i] = next_handles[i];
        copy_string(store->soc_entity_ids[i],
                    sizeof(store->soc_entity_ids[i]), desired_ids[i]);
    }

    esp_err_t sync_err = ha_entity_store_sync(store->entity_store);
    store->soc_subscription_sync_pending = sync_err != ESP_OK;
    if (sync_err != ESP_OK && sync_err != ESP_ERR_INVALID_STATE) {
        ESP_LOGW(TAG, "Cannot synchronize battery SOC entities: %s",
                 esp_err_to_name(sync_err));
    }
    ESP_LOGI(TAG, "Battery SOC subscriptions updated: %u -> %u",
             (unsigned)current_count, (unsigned)desired_count);
    free(newly_acquired);
    free(reused);
    free(next_handles);
    free(desired_ids);
}

static size_t metric_entity_slot_count(const ha_energy_store_t *store)
{
    return store->max_sources * METRIC_ENTITY_SLOTS_PER_SOURCE;
}

static void release_metric_handles(ha_energy_store_t *store)
{
    if (!store->metric_handles) {
        return;
    }
    const size_t slots = metric_entity_slot_count(store);
    for (size_t i = 0; i < slots; i++) {
        if (store->metric_handles[i]) {
            ha_entity_store_release(store->metric_handles[i]);
            store->metric_handles[i] = NULL;
        }
        if (store->metric_entity_ids) {
            store->metric_entity_ids[i][0] = '\0';
        }
    }
}

static bool metric_id_exists(const char (*ids)[HA_ENERGY_STATISTIC_ID_MAX],
                             size_t count, const char *entity_id)
{
    for (size_t i = 0; i < count; i++) {
        if (strcmp(ids[i], entity_id) == 0) return true;
    }
    return false;
}

/* Subscribe every primary/secondary energy metric statistic_id (which equals
 * the source entity_id) so its attributes are synced locally and the source
 * table can resolve each entity's default friendly_name. */
static void sync_metric_subscriptions(ha_energy_store_t *store)
{
    if (!store->entity_store || !store->metric_handles ||
        !store->metric_entity_ids) {
        return;
    }

    const size_t slots = metric_entity_slot_count(store);
    char (*desired_ids)[HA_ENERGY_STATISTIC_ID_MAX] = heap_caps_calloc(
        slots, sizeof(*desired_ids),
        MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
    if (!desired_ids) {
        desired_ids = calloc(slots, sizeof(*desired_ids));
    }
    if (!desired_ids) {
        ESP_LOGW(TAG, "Cannot reconcile energy metric subscriptions: no memory");
        return;
    }

    size_t desired_count = 0;
    xSemaphoreTake(store->lock, portMAX_DELAY);
    for (size_t i = 0; i < store->source_count; i++) {
        const ha_energy_source_t *source = &store->sources[i];
        const ha_energy_metric_t *metrics[] = {&source->primary,
                                               &source->secondary};
        const bool present[] = {source->has_primary, source->has_secondary};
        for (size_t j = 0; j < 2; j++) {
            if (!present[j] || !metrics[j]->statistic_id[0] ||
                metric_id_exists(desired_ids, desired_count,
                                 metrics[j]->statistic_id)) {
                continue;
            }
            copy_string(desired_ids[desired_count],
                        sizeof(desired_ids[desired_count]),
                        metrics[j]->statistic_id);
            desired_count++;
        }
    }
    xSemaphoreGive(store->lock);

    size_t current_count = 0;
    for (size_t i = 0; i < slots; i++) {
        if (store->metric_handles[i] && store->metric_entity_ids[i][0]) {
            current_count++;
        }
    }
    bool unchanged = current_count == desired_count;
    for (size_t i = 0; unchanged && i < desired_count; i++) {
        unchanged = metric_id_exists(store->metric_entity_ids, slots,
                                     desired_ids[i]);
    }
    if (unchanged) {
        if (store->metric_subscription_sync_pending) {
            esp_err_t sync_err = ha_entity_store_sync(store->entity_store);
            store->metric_subscription_sync_pending = sync_err != ESP_OK;
            if (sync_err != ESP_OK && sync_err != ESP_ERR_INVALID_STATE) {
                ESP_LOGW(TAG, "Cannot retry energy metric synchronization: %s",
                         esp_err_to_name(sync_err));
            }
        }
        free(desired_ids);
        return;
    }

    ha_entity_handle_t **next_handles = calloc(slots, sizeof(*next_handles));
    bool *reused = calloc(slots, sizeof(*reused));
    bool *newly_acquired = calloc(slots, sizeof(*newly_acquired));
    if (!next_handles || !reused || !newly_acquired) {
        free(newly_acquired);
        free(reused);
        free(next_handles);
        free(desired_ids);
        ESP_LOGW(TAG, "Cannot reconcile energy metric subscriptions: no memory");
        return;
    }

    esp_err_t reconcile_err = ESP_OK;
    for (size_t i = 0; i < desired_count; i++) {
        for (size_t j = 0; j < slots; j++) {
            if (!reused[j] && store->metric_handles[j] &&
                strcmp(store->metric_entity_ids[j], desired_ids[i]) == 0) {
                next_handles[i] = store->metric_handles[j];
                reused[j] = true;
                break;
            }
        }
        if (next_handles[i]) continue;

        esp_err_t err = ha_entity_store_acquire(
            store->entity_store, desired_ids[i],
            HA_ENTITY_FIELD_STATE | HA_ENTITY_FIELD_ATTRIBUTES,
            &next_handles[i]);
        if (err != ESP_OK) {
            ESP_LOGW(TAG, "Cannot subscribe to energy metric %s: %s",
                     desired_ids[i], esp_err_to_name(err));
            reconcile_err = err;
            break;
        }
        newly_acquired[i] = true;
    }

    if (reconcile_err != ESP_OK) {
        for (size_t i = 0; i < desired_count; i++) {
            if (newly_acquired[i] && next_handles[i]) {
                ha_entity_store_release(next_handles[i]);
            }
        }
        free(newly_acquired);
        free(reused);
        free(next_handles);
        free(desired_ids);
        return;
    }

    for (size_t i = 0; i < slots; i++) {
        if (store->metric_handles[i] && !reused[i]) {
            ha_entity_store_release(store->metric_handles[i]);
        }
        store->metric_handles[i] = NULL;
        store->metric_entity_ids[i][0] = '\0';
    }
    for (size_t i = 0; i < desired_count; i++) {
        store->metric_handles[i] = next_handles[i];
        copy_string(store->metric_entity_ids[i],
                    sizeof(store->metric_entity_ids[i]), desired_ids[i]);
    }

    esp_err_t sync_err = ha_entity_store_sync(store->entity_store);
    store->metric_subscription_sync_pending = sync_err != ESP_OK;
    if (sync_err != ESP_OK && sync_err != ESP_ERR_INVALID_STATE) {
        ESP_LOGW(TAG, "Cannot synchronize energy metric entities: %s",
                 esp_err_to_name(sync_err));
    }
    ESP_LOGI(TAG, "Energy metric subscriptions updated: %u -> %u",
             (unsigned)current_count, (unsigned)desired_count);
    free(newly_acquired);
    free(reused);
    free(next_handles);
    free(desired_ids);
}

static void release_co2_handles(ha_energy_store_t *store)
{
    for (size_t i = 0; i < CO2_CANDIDATE_MAX; i++) {
        if (store->co2_handles[i]) {
            ha_entity_store_release(store->co2_handles[i]);
            store->co2_handles[i] = NULL;
        }
        store->co2_entity_ids[i][0] = '\0';
    }
    xSemaphoreTake(store->lock, portMAX_DELAY);
    store->co2_candidate_count = 0;
    store->has_co2_statistic_id = false;
    store->co2_statistic_id[0] = '\0';
    xSemaphoreGive(store->lock);
}

static bool co2_id_exists(const char ids[][HA_ENERGY_STATISTIC_ID_MAX],
                          size_t count, const char *entity_id)
{
    for (size_t i = 0; i < count; i++) {
        if (strcmp(ids[i], entity_id) == 0) return true;
    }
    return false;
}

/* integration_entities() renders a Python list. Depending on the HA version
 * this may arrive as JSON (double quotes) or as Python repr (single quotes).
 * Extract every quoted token so either spelling is handled. */
static size_t extract_quoted_ids(const char *text,
                                 char out[][HA_ENERGY_STATISTIC_ID_MAX],
                                 size_t max)
{
    size_t count = 0;
    if (!text) {
        return 0;
    }
    for (const char *p = text; *p && count < max;) {
        if (*p != '"' && *p != '\'') {
            p++;
            continue;
        }
        char quote = *p++;
        const char *start = p;
        while (*p && *p != quote) {
            p++;
        }
        size_t len = (size_t)(p - start);
        if (len > 0 && len < HA_ENERGY_STATISTIC_ID_MAX) {
            memcpy(out[count], start, len);
            out[count][len] = '\0';
            count++;
        }
        if (*p == quote) {
            p++;
        }
    }
    return count;
}

static void sync_co2_subscriptions(ha_energy_store_t *store)
{
    if (!store->entity_store) {
        return;
    }

    char (*desired_ids)[HA_ENERGY_STATISTIC_ID_MAX] = heap_caps_calloc(
        CO2_CANDIDATE_MAX, sizeof(*desired_ids),
        MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
    if (!desired_ids) {
        desired_ids = calloc(CO2_CANDIDATE_MAX, sizeof(*desired_ids));
    }
    if (!desired_ids) {
        ESP_LOGW(TAG, "Cannot reconcile CO2 subscriptions: no memory");
        return;
    }

    xSemaphoreTake(store->lock, portMAX_DELAY);
    size_t desired_count = store->co2_candidate_count;
    for (size_t i = 0; i < desired_count && i < CO2_CANDIDATE_MAX; i++) {
        copy_string(desired_ids[i], sizeof(desired_ids[i]),
                    store->co2_entity_ids[i]);
    }
    xSemaphoreGive(store->lock);

    size_t current_count = 0;
    for (size_t i = 0; i < CO2_CANDIDATE_MAX; i++) {
        if (store->co2_handles[i] && store->co2_entity_ids[i][0]) {
            current_count++;
        }
    }
    bool unchanged = current_count == desired_count;
    for (size_t i = 0; unchanged && i < desired_count; i++) {
        unchanged = co2_id_exists(store->co2_entity_ids, CO2_CANDIDATE_MAX,
                                  desired_ids[i]);
    }
    if (unchanged) {
        if (store->co2_subscription_sync_pending) {
            esp_err_t sync_err = ha_entity_store_sync(store->entity_store);
            store->co2_subscription_sync_pending = sync_err != ESP_OK;
            if (sync_err != ESP_OK && sync_err != ESP_ERR_INVALID_STATE) {
                ESP_LOGW(TAG, "Cannot retry CO2 synchronization: %s",
                         esp_err_to_name(sync_err));
            }
        }
        free(desired_ids);
        return;
    }

    ha_entity_handle_t *next_handles[CO2_CANDIDATE_MAX] = {0};
    bool reused[CO2_CANDIDATE_MAX] = {0};
    bool newly_acquired[CO2_CANDIDATE_MAX] = {0};

    esp_err_t reconcile_err = ESP_OK;
    for (size_t i = 0; i < desired_count; i++) {
        for (size_t j = 0; j < CO2_CANDIDATE_MAX; j++) {
            if (!reused[j] && store->co2_handles[j] &&
                strcmp(store->co2_entity_ids[j], desired_ids[i]) == 0) {
                next_handles[i] = store->co2_handles[j];
                reused[j] = true;
                break;
            }
        }
        if (next_handles[i]) continue;

        esp_err_t err = ha_entity_store_acquire(
            store->entity_store, desired_ids[i],
            HA_ENTITY_FIELD_STATE | HA_ENTITY_FIELD_ATTRIBUTES,
            &next_handles[i]);
        if (err != ESP_OK) {
            ESP_LOGW(TAG, "Cannot subscribe to CO2 signal %s: %s",
                     desired_ids[i], esp_err_to_name(err));
            reconcile_err = err;
            break;
        }
        newly_acquired[i] = true;
    }

    if (reconcile_err != ESP_OK) {
        for (size_t i = 0; i < desired_count; i++) {
            if (newly_acquired[i] && next_handles[i]) {
                ha_entity_store_release(next_handles[i]);
            }
        }
        free(desired_ids);
        return;
    }

    for (size_t i = 0; i < CO2_CANDIDATE_MAX; i++) {
        if (store->co2_handles[i] && !reused[i]) {
            ha_entity_store_release(store->co2_handles[i]);
        }
        store->co2_handles[i] = NULL;
        store->co2_entity_ids[i][0] = '\0';
    }
    for (size_t i = 0; i < desired_count; i++) {
        store->co2_handles[i] = next_handles[i];
        copy_string(store->co2_entity_ids[i],
                    sizeof(store->co2_entity_ids[i]), desired_ids[i]);
    }

    esp_err_t sync_err = ha_entity_store_sync(store->entity_store);
    store->co2_subscription_sync_pending = sync_err != ESP_OK;
    if (sync_err != ESP_OK && sync_err != ESP_ERR_INVALID_STATE) {
        ESP_LOGW(TAG, "Cannot synchronize CO2 entities: %s",
                 esp_err_to_name(sync_err));
    }
    ESP_LOGI(TAG, "CO2 subscriptions updated: %u -> %u",
             (unsigned)current_count, (unsigned)desired_count);
    free(desired_ids);
}

static esp_err_t apply_registry_list(ha_energy_store_t *store,
                                     const cJSON *result)
{
    /* render_template responses differ across HA versions:
     *   - { "result": <text>, "listeners": {...} }   (recent, wrapped)
     *   - <text>                                     (older, bare string)
     *   - [ "sensor.a", ... ]                        (already-parsed array)
     * <text> may be JSON (double quotes) or Python repr (single quotes). */
    const cJSON *list = NULL;
    const char *rendered_text = NULL;
    cJSON *parsed = NULL;

    if (cJSON_IsObject(result)) {
        const cJSON *inner = cJSON_GetObjectItemCaseSensitive(result, "result");
        if (cJSON_IsArray(inner)) {
            list = inner;
        } else if (cJSON_IsString(inner) && inner->valuestring) {
            rendered_text = inner->valuestring;
        } else if (cJSON_GetObjectItemCaseSensitive(result, "error")) {
            /* report_errors=true returns { "error": ..., "level": ... }. */
            const char *err_text = json_string(result, "error");
            ESP_LOGW(TAG, "CO2 Signal template error: %s",
                     err_text ? err_text : "(unknown)");
            return ESP_OK;
        }
    } else if (cJSON_IsArray(result)) {
        list = result;
    } else if (cJSON_IsString(result) && result->valuestring) {
        rendered_text = result->valuestring;
    } else {
        return HA_WS_ERR_INVALID_RESPONSE;
    }

    if (rendered_text) {
        parsed = cJSON_Parse(rendered_text);
        if (parsed && cJSON_IsArray(parsed)) {
            list = parsed;
        } else if (parsed) {
            cJSON_Delete(parsed);
            parsed = NULL;
        }
    }

    char discovered[CO2_CANDIDATE_MAX][HA_ENERGY_STATISTIC_ID_MAX];
    size_t discovered_count = 0;
    const cJSON *entry = NULL;
    if (cJSON_IsArray(list)) {
        cJSON_ArrayForEach(entry, list) {
            const char *entity_id = cJSON_IsString(entry)
                                        ? entry->valuestring
                                        : NULL;
            if (!entity_id || !entity_id[0] ||
                co2_id_exists(discovered, discovered_count, entity_id)) {
                continue;
            }
            if (discovered_count >= CO2_CANDIDATE_MAX) {
                ESP_LOGW(TAG, "CO2 signal candidate limit reached (%u)",
                         (unsigned)CO2_CANDIDATE_MAX);
                break;
            }
            copy_string(discovered[discovered_count],
                        sizeof(discovered[discovered_count]), entity_id);
            discovered_count++;
        }
    } else if (rendered_text) {
        /* Not valid JSON; fall back to extracting quoted tokens (handles
         * Python repr such as ['sensor.a', 'sensor.b']). */
        char raw[CO2_CANDIDATE_MAX][HA_ENERGY_STATISTIC_ID_MAX];
        size_t raw_count = extract_quoted_ids(rendered_text, raw,
                                              CO2_CANDIDATE_MAX);
        for (size_t i = 0; i < raw_count && discovered_count < CO2_CANDIDATE_MAX;
             i++) {
            if (co2_id_exists(discovered, discovered_count, raw[i])) {
                continue;
            }
            copy_string(discovered[discovered_count],
                        sizeof(discovered[discovered_count]), raw[i]);
            discovered_count++;
        }
    } else {
        ESP_LOGW(TAG, "CO2 signal template returned no entity list");
    }
    cJSON_Delete(parsed);

    bool changed = false;
    xSemaphoreTake(store->lock, portMAX_DELAY);
    changed = store->co2_candidate_count != discovered_count;
    if (!changed) {
        for (size_t i = 0; i < discovered_count; i++) {
            if (strcmp(store->co2_entity_ids[i], discovered[i]) != 0) {
                changed = true;
                break;
            }
        }
    }
    if (changed) {
        store->co2_candidate_count = discovered_count;
        for (size_t i = 0; i < discovered_count; i++) {
            copy_string(store->co2_entity_ids[i],
                        sizeof(store->co2_entity_ids[i]), discovered[i]);
        }
        for (size_t i = discovered_count; i < CO2_CANDIDATE_MAX; i++) {
            store->co2_entity_ids[i][0] = '\0';
        }
        store->has_co2_statistic_id = false;
        store->co2_statistic_id[0] = '\0';
    }
    xSemaphoreGive(store->lock);

    if (changed) {
        sync_co2_subscriptions(store);
    }
    ESP_LOGI(TAG, "Discovered %u CO2 signal candidate(s)",
             (unsigned)discovered_count);
    return ESP_OK;
}

static const char *determine_co2_statistic_id(ha_energy_store_t *store)
{
    xSemaphoreTake(store->lock, portMAX_DELAY);
    if (store->has_co2_statistic_id) {
        const char *existing = store->co2_statistic_id[0]
                                   ? store->co2_statistic_id
                                   : NULL;
        xSemaphoreGive(store->lock);
        return existing;
    }
    xSemaphoreGive(store->lock);

    if (!store->entity_store) {
        return NULL;
    }

    for (size_t i = 0; i < store->co2_candidate_count &&
                        i < CO2_CANDIDATE_MAX; i++) {
        char entity_id[HA_ENERGY_STATISTIC_ID_MAX];
        xSemaphoreTake(store->lock, portMAX_DELAY);
        copy_string(entity_id, sizeof(entity_id), store->co2_entity_ids[i]);
        xSemaphoreGive(store->lock);
        if (!entity_id[0]) {
            continue;
        }

        ha_entity_snapshot_t entity = {0};
        if (ha_entity_store_get(store->entity_store, entity_id, &entity) !=
            ESP_OK) {
            continue;
        }
        if (entity.has_unit_of_measurement &&
            strcmp(entity.unit_of_measurement, "%") == 0) {
            xSemaphoreTake(store->lock, portMAX_DELAY);
            copy_string(store->co2_statistic_id,
                        sizeof(store->co2_statistic_id), entity_id);
            store->has_co2_statistic_id = true;
            xSemaphoreGive(store->lock);
            ESP_LOGI(TAG, "Selected CO2 signal entity: %s", entity_id);
            return store->co2_statistic_id;
        }
    }
    return NULL;
}

static cJSON *create_grid_from_ids(ha_energy_store_t *store)
{
    cJSON *ids = cJSON_CreateArray();
    if (!ids) {
        return NULL;
    }
    xSemaphoreTake(store->lock, portMAX_DELAY);
    bool ok = true;
    for (size_t i = 0; ok && i < store->source_count; i++) {
        const ha_energy_source_t *source = &store->sources[i];
        if (source->type == HA_ENERGY_SOURCE_GRID && source->has_primary) {
            ok = add_unique_statistic_id(ids, source->primary.statistic_id);
        }
    }
    xSemaphoreGive(store->lock);
    if (!ok) {
        cJSON_Delete(ids);
        return NULL;
    }
    return ids;
}

static cJSON *create_simple_command(const char *type);
static esp_err_t send_command(ha_energy_store_t *store,
                              request_stage_t stage, cJSON *message);
static void fail_request(ha_energy_store_t *store, esp_err_t error);

static esp_err_t request_fossil(ha_energy_store_t *store)
{
    const char *co2_id = determine_co2_statistic_id(store);
    cJSON *ids = create_grid_from_ids(store);
    if (!ids) {
        return ESP_ERR_NO_MEM;
    }
    if (!co2_id || cJSON_GetArraySize(ids) == 0) {
        cJSON_Delete(ids);
        return ESP_ERR_NOT_FOUND;
    }

    cJSON *message = create_simple_command(
        "energy/fossil_energy_consumption");
    if (!message) {
        cJSON_Delete(ids);
        return ESP_ERR_NO_MEM;
    }

    xSemaphoreTake(store->lock, portMAX_DELAY);
    char start[32];
    char end[32];
    char period[8];
    copy_string(start, sizeof(start), store->period_start);
    copy_string(end, sizeof(end), store->period_end);
    copy_string(period, sizeof(period), store->request_period);
    xSemaphoreGive(store->lock);

    bool ok = cJSON_AddStringToObject(message, "start_time", start) &&
              cJSON_AddStringToObject(message, "end_time", end) &&
              cJSON_AddStringToObject(message, "period", period) &&
              cJSON_AddItemToObject(message, "energy_statistic_ids", ids);
    if (!ok) {
        cJSON_Delete(ids);
        cJSON_Delete(message);
        return ESP_ERR_NO_MEM;
    }
    ids = NULL;
    if (!cJSON_AddStringToObject(message, "co2_statistic_id", co2_id)) {
        cJSON_Delete(message);
        return ESP_ERR_NO_MEM;
    }
    return send_command(store, REQUEST_FOSSIL, message);
}

static esp_err_t apply_fossil(ha_energy_store_t *store, const cJSON *result)
{
    if (!cJSON_IsObject(result)) {
        return HA_WS_ERR_INVALID_RESPONSE;
    }

    /* Result maps each grid statistic_id to its fossil energy consumption. */
    double fossil_energy = 0;
    for (const cJSON *child = result->child; child; child = child->next) {
        if (cJSON_IsNumber(child) && isfinite(child->valuedouble)) {
            fossil_energy += child->valuedouble;
        }
    }

    xSemaphoreTake(store->lock, portMAX_DELAY);
    const double grid_import = fmax(store->distribution.grid_import, 0);
    const double grid_to_home = fmax(store->distribution.grid_to_home, 0);
    const double low_carbon = grid_import - fossil_energy;
    const double used_fossil = grid_import > 0
                                   ? fossil_energy * grid_to_home / grid_import
                                   : 0;
    const double used_high_carbon = fmin(grid_to_home,
                                         fmax(0, used_fossil));
    store->distribution.has_low_carbon = true;
    store->distribution.low_carbon_energy = low_carbon;
    store->distribution.used_high_carbon = used_high_carbon;
    store->distribution.used_low_carbon = fmax(0, grid_to_home -
                                                  used_high_carbon);
    xSemaphoreGive(store->lock);

    ESP_LOGI(TAG,
             "Fossil energy consumption: %.3f kWh; low-carbon=%.3f kWh "
             "(used low-carbon=%.3f high-carbon=%.3f kWh)",
             fossil_energy, low_carbon,
             grid_to_home > used_high_carbon ? grid_to_home - used_high_carbon
                                             : 0,
             used_high_carbon);
    return ESP_OK;
}

typedef struct {
    double soc;
    double capacity;
    bool has_capacity;
} battery_soc_sample_t;

static void update_battery_soc(ha_energy_store_t *store)
{
    if (!store->entity_store) {
        return;
    }
    xSemaphoreTake(store->lock, portMAX_DELAY);
    const size_t source_count = store->source_count;
    const bool period_includes_now = store->period_includes_now;
    xSemaphoreGive(store->lock);

    battery_soc_sample_t *samples = heap_caps_calloc(
        source_count, sizeof(*samples), MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
    if (!samples && source_count > 0) {
        samples = calloc(source_count, sizeof(*samples));
    }
    if (!samples && source_count > 0) {
        return;
    }
    size_t sample_count = 0;
    for (size_t i = 0; i < source_count; i++) {
        char entity_id[HA_ENERGY_STATISTIC_ID_MAX];
        double capacity = 0;
        bool has_capacity = false;
        xSemaphoreTake(store->lock, portMAX_DELAY);
        const ha_energy_source_t *source = &store->sources[i];
        copy_string(entity_id, sizeof(entity_id),
                    source->has_soc_entity ? source->soc_entity_id : NULL);
        capacity = source->capacity;
        has_capacity = source->has_capacity;
        xSemaphoreGive(store->lock);
        if (!entity_id[0] || !period_includes_now) {
            continue;
        }

        ha_entity_snapshot_t entity = {0};
        if (ha_entity_store_get(store->entity_store, entity_id, &entity) != ESP_OK) {
            continue;
        }
        char *end = NULL;
        const double soc = strtod(entity.state, &end);
        if (end == entity.state || *end != '\0' || !isfinite(soc)) {
            continue;
        }
        samples[sample_count++] = (battery_soc_sample_t){
            .soc = soc,
            .capacity = capacity,
            .has_capacity = has_capacity && capacity > 0,
        };
    }

    double capacity_sum = 0;
    size_t capacity_count = 0;
    for (size_t i = 0; i < sample_count; i++) {
        if (samples[i].has_capacity) {
            capacity_sum += samples[i].capacity;
            capacity_count++;
        }
    }
    const double default_capacity = capacity_count > 0
                                        ? capacity_sum / capacity_count
                                        : 1.0;
    double weighted_soc = 0;
    double weight_sum = 0;
    for (size_t i = 0; i < sample_count; i++) {
        const double weight = samples[i].has_capacity
                                  ? samples[i].capacity
                                  : default_capacity;
        weighted_soc += samples[i].soc * weight;
        weight_sum += weight;
    }
    free(samples);

    xSemaphoreTake(store->lock, portMAX_DELAY);
    store->distribution.has_battery_soc = sample_count > 0 && weight_sum > 0;
    store->distribution.battery_soc = store->distribution.has_battery_soc
                                          ? weighted_soc / weight_sum
                                          : 0;
    xSemaphoreGive(store->lock);
}

static void entity_changed_callback(ha_entity_store_t *entity_store,
                                    const ha_entity_changed_event_t *event,
                                    void *user_ctx)
{
    (void)entity_store;
    ha_energy_store_t *store = user_ctx;
    if (!store || !event || !event->entity_id[0]) {
        return;
    }

    bool relevant = false;
    xSemaphoreTake(store->lock, portMAX_DELAY);
    if (store->accept_messages) {
        for (size_t i = 0; i < store->source_count; i++) {
            const ha_energy_source_t *source = &store->sources[i];
            if (source->has_soc_entity &&
                strcmp(source->soc_entity_id, event->entity_id) == 0) {
                relevant = true;
                break;
            }
        }
        if (!relevant) {
            for (size_t i = 0; i < store->co2_candidate_count &&
                                i < CO2_CANDIDATE_MAX; i++) {
                if (store->co2_entity_ids[i][0] &&
                    strcmp(store->co2_entity_ids[i], event->entity_id) == 0) {
                    relevant = true;
                    break;
                }
            }
        }
    }
    xSemaphoreGive(store->lock);
    if (!relevant) {
        return;
    }

    const store_message_t message = {.type = MESSAGE_ENTITY_CHANGED};
    if (xQueueSend(store->queue, &message, 0) != pdTRUE) {
        ESP_LOGW(TAG, "Entity update already pending");
    }
}

static void request_pending_fossil(ha_energy_store_t *store)
{
    xSemaphoreTake(store->lock, portMAX_DELAY);
    const bool ready = store->status == HA_ENERGY_STORE_READY;
    const bool inflight = store->request_inflight;
    const bool has_data = store->has_statistics_data;
    const bool has_low_carbon = store->distribution.has_low_carbon;
    const size_t candidate_count = store->co2_candidate_count;
    xSemaphoreGive(store->lock);

    /* Only retry the optional fossil request once the store has finished its
     * first statistics pass and a CO2 Signal candidate became available. */
    if (!ready || inflight || !has_data || has_low_carbon ||
        candidate_count == 0) {
        return;
    }

    esp_err_t err = request_fossil(store);
    if (err != ESP_OK && err != ESP_ERR_NOT_FOUND) {
        fail_request(store, err);
    }
}

static bool format_period_time(time_t local_wall_time, bool end_of_day,
                               char *out, size_t size);

static bool build_today_period(char *start_out, size_t start_size,
                               char *end_out, size_t end_size,
                               bool *includes_now_out)
{
    const time_t now = time(NULL);
    time_t local_wall = 0;
    struct tm local_tm;
    if (now <= 0 || !sys_time_utc_to_local_wall(now, &local_wall) ||
        !gmtime_r(&local_wall, &local_tm) ||
        local_tm.tm_year + 1900 < MIN_VALID_YEAR) {
        return false;
    }
    const bool use_yesterday = local_tm.tm_hour < 1;
    if (includes_now_out) {
        *includes_now_out = !use_yesterday;
    }

    /* Keep wall-clock calendar values encoded as time_t, matching the date
     * selector. HA requests a complete local day; using `now` as end_time can
     * omit the current hourly statistics bucket until the picker is changed. */
    const time_t seconds_since_midnight =
        (time_t)local_tm.tm_hour * 60 * 60 +
        (time_t)local_tm.tm_min * 60 + local_tm.tm_sec;
    const time_t today_start = local_wall - seconds_since_midnight;
    const time_t start = use_yesterday ? today_start - 24 * 60 * 60
                                       : today_start;
    const time_t end = use_yesterday ? today_start - 1
                                     : today_start + 24 * 60 * 60 - 1;
    return format_period_time(start, false, start_out, start_size) &&
           format_period_time(end, true, end_out, end_size);
}

static bool format_period_time(time_t local_wall_time, bool end_of_day,
                               char *out, size_t size)
{
    /* Default and date-selector ranges use calendar wall times encoded in
     * time_t. Convert both paths with the device timezone before requesting
     * Recorder statistics. */
    struct tm local_wall;
    if (!gmtime_r(&local_wall_time, &local_wall)) return false;
    time_t utc_time;
    if (!sys_time_local_wall_to_utc(local_wall_time, &utc_time)) return false;
    struct tm utc;
    if (utc_time < 0 || !gmtime_r(&utc_time, &utc)) return false;
    char timestamp[32];
    size_t length = strftime(timestamp, sizeof(timestamp),
                             "%Y-%m-%dT%H:%M:%S", &utc);
    if (length == 0) return false;
    const int milliseconds = end_of_day && local_wall.tm_hour == 23 &&
                             local_wall.tm_min == 59 && local_wall.tm_sec == 59
                                 ? 999 : 0;
    int written = snprintf(out, size, "%s.%03dZ", timestamp, milliseconds);
    return written > 0 && (size_t)written < size;
}

static const char *statistics_period_for_range(time_t start, time_t end)
{
    time_t day_difference = (end - start) / (24 * 60 * 60);
    struct tm first, last;
    if (day_difference > 35 && localtime_r(&start, &first) &&
        localtime_r(&end, &last) && first.tm_mday == 1) {
        struct tm next_month = {
            .tm_year = last.tm_year,
            .tm_mon = last.tm_mon + 1,
            .tm_mday = 1,
            .tm_isdst = -1,
        };
        time_t last_month_end = mktime(&next_month) - 1;
        struct tm expected_last;
        if (localtime_r(&last_month_end, &expected_last) &&
            last.tm_mday == expected_last.tm_mday) {
            return "month";
        }
    }
    return day_difference > 2 ? "day" : "hour";
}

static void result_callback(ha_ws_client_t *client, int id, esp_err_t err,
                            const cJSON *result, const cJSON *error,
                            void *user_ctx)
{
    (void)client;
    (void)id;
    ha_energy_store_t *store = user_ctx;
    if (!store) {
        return;
    }

    xSemaphoreTake(store->lock, portMAX_DELAY);
    bool accepting = store->accept_messages;
    request_stage_t stage = store->request_stage;
    xSemaphoreGive(store->lock);
    if (!accepting) {
        return;
    }

    store_message_t message = {
        .type = MESSAGE_RESULT,
        .stage = stage,
        .result = err,
        .json = result ? cJSON_Duplicate(result, true) : NULL,
        .error = error ? cJSON_Duplicate(error, true) : NULL,
    };
    if ((result && !message.json) || (error && !message.error)) {
        cJSON_Delete(message.json);
        cJSON_Delete(message.error);
        message.json = NULL;
        message.error = NULL;
        message.result = ESP_ERR_NO_MEM;
    }
    if (xQueueSendToFront(store->queue, &message, 0) != pdTRUE) {
        cJSON_Delete(message.json);
        cJSON_Delete(message.error);
        ESP_LOGE(TAG, "Failed to queue HA Energy response");
    }
}

static void template_result_callback(ha_ws_client_t *client, int id,
                                     esp_err_t err, const cJSON *result,
                                     const cJSON *error, void *user_ctx)
{
    /* render_template first acknowledges the subscription. The actual rendered
     * value is delivered separately to template_event_callback(). */
    if (err != ESP_OK) {
        result_callback(client, id, err, result, error, user_ctx);
    }
}

static void template_event_callback(ha_ws_client_t *client, int subscription_id,
                                    const cJSON *event, void *user_ctx)
{
    ha_energy_store_t *store = user_ctx;
    if (!store) {
        return;
    }

    xSemaphoreTake(store->lock, portMAX_DELAY);
    bool accepting = store->accept_messages;
    xSemaphoreGive(store->lock);
    if (accepting) {
        store_message_t message = {
            .type = MESSAGE_RESULT,
            .stage = REQUEST_REGISTRY_LIST,
            .result = ESP_OK,
            .json = event ? cJSON_Duplicate(event, true) : NULL,
        };
        if (event && !message.json) {
            message.result = ESP_ERR_NO_MEM;
        }
        if (xQueueSendToFront(store->queue, &message, 0) != pdTRUE) {
            cJSON_Delete(message.json);
            cJSON_Delete(message.error);
            ESP_LOGE(TAG, "Failed to queue CO2 Signal template event");
        }
    }

    /* Entity discovery only needs the initial value; stop the live template
     * listener as soon as it arrives. */
    esp_err_t err = ha_ws_unsubscribe_events(client, subscription_id,
                                             NULL, NULL, NULL);
    if (err != ESP_OK && err != ESP_ERR_NOT_FOUND) {
        ESP_LOGW(TAG, "Cannot stop CO2 Signal template subscription: %s",
                 esp_err_to_name(err));
    }
}

static void cancel_template_subscription(ha_energy_store_t *store)
{
    esp_err_t err = ha_ws_unsubscribe_events_by_callback(
        store->ws_client, template_event_callback, store);
    if (err != ESP_OK && err != ESP_ERR_NOT_FOUND) {
        ESP_LOGW(TAG, "Cannot cancel CO2 Signal template subscription: %s",
                 esp_err_to_name(err));
    }
}

static esp_err_t send_command(ha_energy_store_t *store,
                              request_stage_t stage,
                              cJSON *message)
{
    if (!message) {
        return ESP_ERR_NO_MEM;
    }
    xSemaphoreTake(store->lock, portMAX_DELAY);
    store->request_stage = stage;
    store->request_inflight = true;
    xSemaphoreGive(store->lock);
    esp_err_t err = ha_ws_send_command(store->ws_client, message,
                                       result_callback, store, NULL);
    cJSON_Delete(message);
    if (err != ESP_OK) {
        xSemaphoreTake(store->lock, portMAX_DELAY);
        store->request_stage = REQUEST_NONE;
        store->request_inflight = false;
        store->request_period_only = false;
        xSemaphoreGive(store->lock);
    }
    return err;
}

static cJSON *create_simple_command(const char *type)
{
    cJSON *message = cJSON_CreateObject();
    if (!message || !cJSON_AddStringToObject(message, "type", type)) {
        cJSON_Delete(message);
        return NULL;
    }
    return message;
}

static esp_err_t request_preferences(ha_energy_store_t *store)
{
    publish_status(store, HA_ENERGY_STORE_LOADING_PREFERENCES, ESP_OK, false);
    return send_command(store, REQUEST_PREFERENCES,
                        create_simple_command("energy/get_prefs"));
}

static esp_err_t request_info(ha_energy_store_t *store)
{
    publish_status(store, HA_ENERGY_STORE_LOADING_INFO, ESP_OK, false);
    return send_command(store, REQUEST_INFO,
                        create_simple_command("energy/info"));
}

static esp_err_t request_config(ha_energy_store_t *store)
{
    return send_command(store, REQUEST_CONFIG,
                        create_simple_command("get_config"));
}

static esp_err_t request_registry(ha_energy_store_t *store)
{
    cJSON *ids = create_gas_entity_ids(store);
    if (!ids) {
        return ESP_ERR_NO_MEM;
    }
    if (cJSON_GetArraySize(ids) == 0) {
        cJSON_Delete(ids);
        return request_info(store);
    }
    cJSON *message = create_simple_command(
        "config/entity_registry/get_entries");
    if (!message || !cJSON_AddItemToObject(message, "entity_ids", ids)) {
        cJSON_Delete(ids);
        cJSON_Delete(message);
        return ESP_ERR_NO_MEM;
    }
    return send_command(store, REQUEST_REGISTRY, message);
}

static esp_err_t request_registry_list(ha_energy_store_t *store)
{
    /* The full entity registry can exceed the ESP32 receive limit, so query
     * CO2 Signal entities directly via a server-side Jinja template. */
    xSemaphoreTake(store->lock, portMAX_DELAY);
    store->request_stage = REQUEST_REGISTRY_LIST;
    store->request_inflight = true;
    xSemaphoreGive(store->lock);

    esp_err_t err = ha_ws_subscribe_template(
        store->ws_client, "{{ integration_entities('co2signal') }}", 3, true,
        template_event_callback, template_result_callback, store, NULL);
    if (err != ESP_OK) {
        xSemaphoreTake(store->lock, portMAX_DELAY);
        store->request_stage = REQUEST_NONE;
        store->request_inflight = false;
        store->request_period_only = false;
        xSemaphoreGive(store->lock);
    }
    return err;
}

static esp_err_t request_metadata(ha_energy_store_t *store)
{
    cJSON *ids = create_statistic_ids(store);
    if (!ids) {
        return ESP_ERR_NO_MEM;
    }
    if (cJSON_GetArraySize(ids) == 0) {
        cJSON_Delete(ids);
        return ESP_ERR_NOT_FOUND;
    }
    cJSON *message = create_simple_command("recorder/get_statistics_metadata");
    if (!message || !cJSON_AddItemToObject(message, "statistic_ids", ids)) {
        cJSON_Delete(ids);
        cJSON_Delete(message);
        return ESP_ERR_NO_MEM;
    }
    publish_status(store, HA_ENERGY_STORE_LOADING_METADATA, ESP_OK, false);
    return send_command(store, REQUEST_METADATA, message);
}

static esp_err_t request_statistics(ha_energy_store_t *store,
                                    bool preserve_previous_data)
{
    cJSON *ids = create_statistic_ids(store);
    cJSON *types = cJSON_CreateArray();
    cJSON *message = create_simple_command("recorder/statistics_during_period");
    char start[32];
    char end[32];
    bool period_includes_now = false;
    const char *period = "hour";
    xSemaphoreTake(store->lock, portMAX_DELAY);
    bool selected = store->has_selected_period;
    time_t selected_start = store->selected_start;
    time_t selected_end = store->selected_end;
    uint32_t selected_revision = store->selection_revision;
    xSemaphoreGive(store->lock);
    bool valid_period = selected
        ? format_period_time(selected_start, false, start, sizeof(start)) &&
          format_period_time(selected_end, true, end, sizeof(end))
        : build_today_period(start, sizeof(start), end, sizeof(end),
                             &period_includes_now);
    if (selected) {
        period = statistics_period_for_range(selected_start, selected_end);
        time_t local_now = 0;
        period_includes_now =
            sys_time_utc_to_local_wall(time(NULL), &local_now) &&
            selected_start <= local_now && selected_end >= local_now;
    }
    if (!ids || !types || !message || !valid_period) {
        cJSON_Delete(ids);
        cJSON_Delete(types);
        cJSON_Delete(message);
        return ESP_ERR_INVALID_STATE;
    }
    timezone_info_t timezone = {0};
    (void)sys_time_get_time_info(&timezone);
    ESP_LOGI(TAG,
             "Statistics range: start=%s end=%s period=%s selected=%d "
             "timezone=%s offset=%" PRId32,
             start, end, period, selected, timezone.timezone,
             timezone.utc_office);
    if (cJSON_GetArraySize(ids) == 0) {
        xSemaphoreTake(store->lock, portMAX_DELAY);
        copy_string(store->period_start, sizeof(store->period_start), start);
        copy_string(store->period_end, sizeof(store->period_end), end);
        copy_string(store->request_period, sizeof(store->request_period),
                    period);
        store->period_includes_now = period_includes_now;
        store->request_selection_revision = selected_revision;
        store->request_period_only = false;
        store->statistics_refreshing = false;
        if (store->selection_revision == selected_revision) {
            store->period_refresh_pending = false;
        }
        xSemaphoreGive(store->lock);
        cJSON_Delete(ids);
        cJSON_Delete(types);
        cJSON_Delete(message);
        return ESP_ERR_NOT_FOUND;
    }
    cJSON *change = cJSON_CreateString("change");
    if (!change || !cJSON_AddItemToArray(types, change)) {
        cJSON_Delete(change);
        cJSON_Delete(ids);
        cJSON_Delete(types);
        cJSON_Delete(message);
        return ESP_ERR_NO_MEM;
    }
    if (!cJSON_AddStringToObject(message, "start_time", start) ||
        !cJSON_AddStringToObject(message, "end_time", end) ||
        !cJSON_AddStringToObject(message, "period", period)) {
        cJSON_Delete(ids);
        cJSON_Delete(types);
        cJSON_Delete(message);
        return ESP_ERR_NO_MEM;
    }
    if (!cJSON_AddItemToObject(message, "statistic_ids", ids)) {
        cJSON_Delete(ids);
        cJSON_Delete(types);
        cJSON_Delete(message);
        return ESP_ERR_NO_MEM;
    }
    ids = NULL;
    if (!cJSON_AddItemToObject(message, "types", types)) {
        cJSON_Delete(types);
        cJSON_Delete(message);
        return ESP_ERR_NO_MEM;
    }
    types = NULL;

    xSemaphoreTake(store->lock, portMAX_DELAY);
    copy_string(store->period_start, sizeof(store->period_start), start);
    copy_string(store->period_end, sizeof(store->period_end), end);
    copy_string(store->request_period, sizeof(store->request_period), period);
    store->period_includes_now = period_includes_now;
    store->request_selection_revision = selected_revision;
    store->request_period_only = preserve_previous_data;
    store->statistics_refreshing = preserve_previous_data;
    if (store->selection_revision == selected_revision) {
        store->period_refresh_pending = false;
    }
    xSemaphoreGive(store->lock);
    publish_status(store, preserve_previous_data
                             ? HA_ENERGY_STORE_READY
                             : HA_ENERGY_STORE_LOADING_STATISTICS,
                   ESP_OK, false);
    return send_command(store, REQUEST_STATISTICS, message);
}

static void timer_callback(void *arg)
{
    ha_energy_store_t *store = arg;
    if (!store) {
        return;
    }
    store_message_t message = {.type = MESSAGE_REFRESH};
    if (xQueueSend(store->queue, &message, 0) != pdTRUE) {
        ESP_LOGW(TAG, "Hourly Energy refresh was already pending");
    }
}

static void schedule_hourly_refresh(ha_energy_store_t *store)
{
    time_t now = time(NULL);
    struct tm next;
    if (now <= 0 || !localtime_r(&now, &next) ||
        next.tm_year + 1900 < MIN_VALID_YEAR) {
        return;
    }
    if (next.tm_hour < 1) {
        next.tm_hour = 1;
        next.tm_min = 0;
    } else if (next.tm_min >= 20) {
        next.tm_hour++;
        next.tm_min = 20;
    } else {
        next.tm_min = 20;
    }
    next.tm_sec = 0;
    next.tm_isdst = -1;
    time_t next_refresh = mktime(&next);
    if (next_refresh <= now) {
        return;
    }
    esp_timer_stop(store->refresh_timer);
    esp_timer_start_once(store->refresh_timer,
                         (uint64_t)(next_refresh - now) * 1000000ULL);
}

static void finish_ready(ha_energy_store_t *store)
{
    xSemaphoreTake(store->lock, portMAX_DELAY);
    const bool schedule_full_refresh = !store->refresh_initialized;
    store->refresh_initialized = true;
    store->statistics_refreshing = false;
    store->request_period_only = false;
    if (store->request_selection_revision == store->selection_revision) {
        store->period_refresh_pending = false;
    }
    xSemaphoreGive(store->lock);
    publish_status(store, HA_ENERGY_STORE_READY, ESP_OK, true);
    if (schedule_full_refresh) {
        schedule_hourly_refresh(store);
    }
}

static void fail_request(ha_energy_store_t *store, esp_err_t error)
{
    xSemaphoreTake(store->lock, portMAX_DELAY);
    store->statistics_refreshing = false;
    store->request_period_only = false;
    store->refresh_initialized = false;
    store->period_refresh_pending = false;
    xSemaphoreGive(store->lock);
    publish_status(store, HA_ENERGY_STORE_ERROR,
                   error == ESP_OK ? ESP_FAIL : error, false);
    esp_timer_stop(store->refresh_timer);
    esp_timer_start_once(store->refresh_timer, ERROR_RETRY_DELAY_US);
}

static void fail_period_refresh(ha_energy_store_t *store, esp_err_t error)
{
    xSemaphoreTake(store->lock, portMAX_DELAY);
    bool has_statistics_data = store->has_statistics_data;
    store->statistics_refreshing = false;
    store->request_period_only = false;
    xSemaphoreGive(store->lock);

    if (!has_statistics_data) {
        fail_request(store, error);
        return;
    }

    /* Keep the last successful period visible when this selection fails. */
    publish_status(store, HA_ENERGY_STORE_READY,
                   error == ESP_OK ? ESP_FAIL : error, false);
    esp_timer_stop(store->refresh_timer);
    esp_timer_start_once(store->refresh_timer, ERROR_RETRY_DELAY_US);
}

static void begin_refresh(ha_energy_store_t *store)
{
    xSemaphoreTake(store->lock, portMAX_DELAY);
    bool enabled = store->enabled;
    bool inflight = store->request_inflight;
    if (inflight) {
        store->refresh_pending = true;
    } else {
        store->refresh_pending = false;
    }
    xSemaphoreGive(store->lock);
    if (!enabled) {
        xSemaphoreTake(store->lock, portMAX_DELAY);
        store->period_refresh_pending = false;
        store->statistics_refreshing = false;
        xSemaphoreGive(store->lock);
        publish_status(store, HA_ENERGY_STORE_DISABLED, ESP_OK, false);
        return;
    }
    if (inflight) {
        return;
    }
    if (!ha_ws_is_authenticated(store->ws_client)) {
        publish_status(store, HA_ENERGY_STORE_OFFLINE,
                       HA_WS_ERR_NOT_AUTHENTICATED, false);
        return;
    }
    xSemaphoreTake(store->lock, portMAX_DELAY);
    store->refresh_initialized = false;
    store->statistics_refreshing = false;
    store->request_period_only = false;
    xSemaphoreGive(store->lock);
    esp_err_t err = request_preferences(store);
    if (err != ESP_OK) {
        fail_request(store, err);
    }
}

static void request_selected_period(ha_energy_store_t *store)
{
    xSemaphoreTake(store->lock, portMAX_DELAY);
    bool enabled = store->enabled;
    bool inflight = store->request_inflight;
    bool full_refresh_pending = store->refresh_pending;
    bool initialized = store->refresh_initialized;
    bool has_statistics_data = store->has_statistics_data;
    xSemaphoreGive(store->lock);

    if (!enabled) {
        xSemaphoreTake(store->lock, portMAX_DELAY);
        store->period_refresh_pending = false;
        xSemaphoreGive(store->lock);
        publish_status(store, HA_ENERGY_STORE_DISABLED, ESP_OK, false);
        return;
    }
    if (inflight) {
        return;
    }
    if (full_refresh_pending) {
        begin_refresh(store);
        return;
    }
    if (!initialized) {
        xSemaphoreTake(store->lock, portMAX_DELAY);
        store->period_refresh_pending = false;
        xSemaphoreGive(store->lock);
        begin_refresh(store);
        return;
    }

    xSemaphoreTake(store->lock, portMAX_DELAY);
    store->period_refresh_pending = false;
    xSemaphoreGive(store->lock);
    esp_err_t err = request_statistics(store, has_statistics_data);
    if (err == ESP_ERR_NOT_FOUND) {
        finish_ready(store);
    } else if (err != ESP_OK) {
        if (has_statistics_data) {
            fail_period_refresh(store, err);
        } else {
            fail_request(store, err);
        }
    }
}

static void handle_result(ha_energy_store_t *store, store_message_t *message)
{
    xSemaphoreTake(store->lock, portMAX_DELAY);
    store->request_inflight = false;
    store->request_stage = REQUEST_NONE;
    bool enabled = store->enabled;
    bool request_period_only = store->request_period_only;
    bool full_refresh_pending = store->refresh_pending;
    bool period_refresh_pending = message->stage == REQUEST_STATISTICS &&
        (store->request_selection_revision != store->selection_revision ||
         store->period_refresh_pending);
    bool restart = full_refresh_pending || period_refresh_pending;
    bool has_statistics_data = store->has_statistics_data;
    store->refresh_pending = false;
    store->request_period_only = false;
    if (period_refresh_pending && !full_refresh_pending) {
        store->period_refresh_pending = false;
    }
    xSemaphoreGive(store->lock);

    if (!enabled) {
        publish_status(store, HA_ENERGY_STORE_DISABLED, ESP_OK, false);
        return;
    }
    if (restart) {
        if (full_refresh_pending) {
            begin_refresh(store);
        } else {
            esp_err_t err = request_statistics(store, has_statistics_data);
            if (err == ESP_ERR_NOT_FOUND) {
                finish_ready(store);
            } else if (err != ESP_OK) {
                if (has_statistics_data) {
                    fail_period_refresh(store, err);
                } else {
                    fail_request(store, err);
                }
            }
        }
        return;
    }
    if (message->result != ESP_OK) {
        if (message->stage == REQUEST_REGISTRY) {
            ESP_LOGW(TAG,
                     "Gas display precision unavailable; using default formatting: %s",
                     esp_err_to_name(message->result));
            esp_err_t fallback_err = request_registry_list(store);
            if (fallback_err != ESP_OK) {
                fail_request(store, fallback_err);
            }
            return;
        }
        if (message->stage == REQUEST_REGISTRY_LIST) {
            /* CO2 Signal discovery is optional; continue without low-carbon. */
            ESP_LOGW(TAG,
                     "CO2 Signal template unavailable; skipping low-carbon: %s",
                     esp_err_to_name(message->result));
            esp_err_t fallback_err = request_info(store);
            if (fallback_err != ESP_OK) {
                fail_request(store, fallback_err);
            }
            return;
        }
        if (message->stage == REQUEST_FOSSIL) {
            /* Low-carbon is optional; finish with the electricity-only data. */
            ESP_LOGW(TAG,
                     "Fossil energy consumption unavailable; skipping low-carbon: %s",
                     esp_err_to_name(message->result));
            finish_ready(store);
            return;
        }
        if (message->stage == REQUEST_PREFERENCES &&
            error_is_not_found(message->error)) {
            release_battery_soc_handles(store);
            release_co2_handles(store);
            release_metric_handles(store);
            if (store->entity_store) {
                (void)ha_entity_store_sync(store->entity_store);
            }
            xSemaphoreTake(store->lock, portMAX_DELAY);
            memset(store->sources, 0,
                   store->max_sources * sizeof(*store->sources));
            store->source_count = 0;
            store->location_name[0] = '\0';
            reset_distribution_locked(store);
            store->has_statistics_data = false;
            xSemaphoreGive(store->lock);
            finish_ready(store);
            return;
        }
        if (message->stage == REQUEST_STATISTICS && request_period_only) {
            fail_period_refresh(store, message->result);
        } else {
            fail_request(store, message->result);
        }
        return;
    }

    esp_err_t err = ESP_OK;
    switch (message->stage) {
    case REQUEST_PREFERENCES:
        err = parse_preferences(store, message->json);
        if (err == ESP_OK) {
            sync_battery_soc_subscriptions(store);
            sync_metric_subscriptions(store);
            err = request_config(store);
        }
        break;
    case REQUEST_CONFIG:
        err = apply_config(store, message->json);
        if (err == ESP_OK) err = request_registry(store);
        break;
    case REQUEST_REGISTRY:
        err = apply_registry(store, message->json);
        if (err != ESP_OK) {
            ESP_LOGW(TAG,
                     "Invalid Gas display precision response; using default formatting");
        }
        err = request_registry_list(store);
        if (err != ESP_OK) {
            ESP_LOGW(TAG,
                     "CO2 Signal template unavailable; skipping low-carbon: %s",
                     esp_err_to_name(err));
            err = request_info(store);
        }
        break;
    case REQUEST_REGISTRY_LIST:
        err = apply_registry_list(store, message->json);
        if (err != ESP_OK) {
            ESP_LOGW(TAG,
                     "Invalid CO2 Signal template response; skipping low-carbon");
        }
        err = request_info(store);
        break;
    case REQUEST_INFO:
        err = apply_cost_sensor_map(store, message->json);
        if (err == ESP_OK) err = request_metadata(store);
        if (err == ESP_ERR_NOT_FOUND) {
            finish_ready(store);
            err = ESP_OK;
        }
        break;
    case REQUEST_METADATA:
        err = apply_metadata(store, message->json);
        if (err == ESP_OK) err = request_statistics(store, false);
        break;
    case REQUEST_STATISTICS:
        {
            bool selection_changed = false;
            err = apply_statistics(store, message->json, &selection_changed);
            if (err == ESP_OK && selection_changed) {
                xSemaphoreTake(store->lock, portMAX_DELAY);
                request_period_only = store->has_statistics_data;
                xSemaphoreGive(store->lock);
                err = request_statistics(store, request_period_only);
                if (err == ESP_ERR_NOT_FOUND) {
                    finish_ready(store);
                    err = ESP_OK;
                }
            } else if (err == ESP_OK) {
                update_battery_soc(store);
                err = request_fossil(store);
                if (err == ESP_ERR_NOT_FOUND) {
                    finish_ready(store);
                    err = ESP_OK;
                }
            }
        }
        break;
    case REQUEST_FOSSIL:
        err = apply_fossil(store, message->json);
        if (err == ESP_OK) {
            finish_ready(store);
        }
        break;
    default:
        err = HA_WS_ERR_INVALID_RESPONSE;
        break;
    }
    if (err != ESP_OK) {
        if (message->stage == REQUEST_STATISTICS && request_period_only) {
            fail_period_refresh(store, err);
        } else {
            fail_request(store, err);
        }
    }
}

static void drain_message(store_message_t *message)
{
    cJSON_Delete(message->json);
    cJSON_Delete(message->error);
    message->json = NULL;
    message->error = NULL;
}

static void worker_task(void *arg)
{
    ha_energy_store_t *store = arg;
    store_message_t message;
    bool stopping = false;
    while (!stopping && xQueueReceive(store->queue, &message,
                                      portMAX_DELAY) == pdTRUE) {
        switch (message.type) {
        case MESSAGE_SET_ENABLED:
            xSemaphoreTake(store->lock, portMAX_DELAY);
            store->enabled = message.enabled;
            xSemaphoreGive(store->lock);
            if (!message.enabled) {
                esp_timer_stop(store->refresh_timer);
                cancel_template_subscription(store);
                ha_ws_cancel_pending_by_context(store->ws_client, store);
                xSemaphoreTake(store->lock, portMAX_DELAY);
                store->request_inflight = false;
                store->request_stage = REQUEST_NONE;
                store->refresh_pending = false;
                store->period_refresh_pending = false;
                store->request_period_only = false;
                store->statistics_refreshing = false;
                store->has_statistics_data = false;
                store->refresh_initialized = false;
                store->source_count = 0;
                store->currency[0] = '\0';
                store->location_name[0] = '\0';
                store->period_includes_now = false;
                reset_distribution_locked(store);
                memset(store->sources, 0,
                       store->max_sources * sizeof(*store->sources));
                xSemaphoreGive(store->lock);
                release_battery_soc_handles(store);
                release_co2_handles(store);
                release_metric_handles(store);
                if (store->entity_store) {
                    (void)ha_entity_store_sync(store->entity_store);
                }
                publish_status(store, HA_ENERGY_STORE_DISABLED, ESP_OK, true);
            } else {
                begin_refresh(store);
            }
            break;
        case MESSAGE_REFRESH:
            begin_refresh(store);
            break;
        case MESSAGE_SET_PERIOD: {
            request_selected_period(store);
            break;
        }
        case MESSAGE_RESULT:
            handle_result(store, &message);
            break;
        case MESSAGE_ENTITY_CHANGED:
            update_battery_soc(store);
            request_pending_fossil(store);
            xSemaphoreTake(store->lock, portMAX_DELAY);
            const bool ready = store->status == HA_ENERGY_STORE_READY;
            xSemaphoreGive(store->lock);
            if (ready) {
                publish_status(store, HA_ENERGY_STORE_READY, ESP_OK, true);
            }
            break;
        case MESSAGE_STOP:
            stopping = true;
            break;
        }
        drain_message(&message);
        /* A selection may arrive while the queue is full. The existing queued
         * message still wakes the worker, so consume that pending refresh. */
        xSemaphoreTake(store->lock, portMAX_DELAY);
        bool full_pending = store->refresh_pending &&
                            !store->request_inflight;
        bool period_pending = store->period_refresh_pending &&
                              !store->request_inflight && !full_pending;
        xSemaphoreGive(store->lock);
        if (full_pending && !stopping) {
            begin_refresh(store);
        } else if (period_pending && !stopping) {
            request_selected_period(store);
        }
    }

    while (xQueueReceive(store->queue, &message, 0) == pdTRUE) {
        drain_message(&message);
    }
    xSemaphoreTake(store->lock, portMAX_DELAY);
    TaskHandle_t waiter = store->stop_waiter;
    bool external = store->worker_stack_external;
    store->worker_task = NULL;
    store->worker_stack_external = false;
    store->started = false;
    xSemaphoreGive(store->lock);
    if (waiter) {
        xTaskNotifyGive(waiter);
    }
    if (external) {
        vTaskDeleteWithCaps(NULL);
    } else {
        vTaskDelete(NULL);
    }
}

esp_err_t ha_energy_store_create(const ha_energy_store_config_t *config,
                                 ha_energy_store_t **out_store)
{
    if (!config || !config->ws_client || !out_store) {
        return ESP_ERR_INVALID_ARG;
    }
    ha_energy_store_t *store = calloc(1, sizeof(*store));
    if (!store) {
        return ESP_ERR_NO_MEM;
    }
    store->ws_client = config->ws_client;
    store->entity_store = config->entity_store;
    store->max_sources = config->max_sources ? config->max_sources
                                             : DEFAULT_MAX_SOURCES;
    store->worker_stack_size = config->worker_stack_size
                                   ? config->worker_stack_size
                                   : DEFAULT_WORKER_STACK_SIZE;
    store->worker_priority = config->worker_priority
                                 ? config->worker_priority
                                 : DEFAULT_WORKER_PRIORITY;
    store->prefer_external_memory = config->prefer_external_memory;
    store->event_cb = config->event_cb;
    store->user_ctx = config->user_ctx;
    store->status = HA_ENERGY_STORE_DISABLED;

    if (store->prefer_external_memory) {
        store->sources = heap_caps_calloc(store->max_sources,
                                          sizeof(*store->sources),
                                          MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
        store->sources_external = store->sources != NULL;
    }
    if (!store->sources) {
        store->sources = calloc(store->max_sources, sizeof(*store->sources));
    }
    store->soc_handles = calloc(store->max_sources, sizeof(*store->soc_handles));
    if (store->prefer_external_memory) {
        store->soc_entity_ids = heap_caps_calloc(
            store->max_sources, sizeof(*store->soc_entity_ids),
            MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
    }
    if (!store->soc_entity_ids) {
        store->soc_entity_ids = calloc(store->max_sources,
                                       sizeof(*store->soc_entity_ids));
    }
    store->metric_handles = calloc(metric_entity_slot_count(store),
                                   sizeof(*store->metric_handles));
    if (store->prefer_external_memory) {
        store->metric_entity_ids = heap_caps_calloc(
            metric_entity_slot_count(store),
            sizeof(*store->metric_entity_ids),
            MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
    }
    if (!store->metric_entity_ids) {
        store->metric_entity_ids = calloc(metric_entity_slot_count(store),
                                          sizeof(*store->metric_entity_ids));
    }
    store->lock = xSemaphoreCreateMutex();
    store->queue = xQueueCreate(config->event_queue_size
                                    ? config->event_queue_size
                                    : DEFAULT_QUEUE_SIZE,
                                sizeof(store_message_t));
    const esp_timer_create_args_t timer_args = {
        .callback = timer_callback,
        .arg = store,
        .dispatch_method = ESP_TIMER_TASK,
        .name = "ha_energy_refresh",
        .skip_unhandled_events = true,
    };
    if (!store->sources || !store->soc_handles || !store->soc_entity_ids ||
        !store->metric_handles || !store->metric_entity_ids ||
        !store->lock || !store->queue ||
        esp_timer_create(&timer_args, &store->refresh_timer) != ESP_OK) {
        if (store->queue) vQueueDelete(store->queue);
        if (store->lock) vSemaphoreDelete(store->lock);
        free(store->metric_entity_ids);
        free(store->metric_handles);
        free(store->soc_entity_ids);
        free(store->soc_handles);
        free(store->sources);
        free(store);
        return ESP_ERR_NO_MEM;
    }
    reset_distribution_locked(store);
    if (store->entity_store) {
        esp_err_t listener_err = ha_entity_store_add_listener(
            store->entity_store, entity_changed_callback, store,
            &store->entity_listener);
        if (listener_err != ESP_OK) {
            esp_timer_delete(store->refresh_timer);
            vQueueDelete(store->queue);
            vSemaphoreDelete(store->lock);
            free(store->metric_entity_ids);
            free(store->metric_handles);
            free(store->soc_entity_ids);
            free(store->soc_handles);
            free(store->sources);
            free(store);
            return listener_err;
        }
    }
    *out_store = store;
    return ESP_OK;
}

esp_err_t ha_energy_store_start(ha_energy_store_t *store)
{
    if (!store) return ESP_ERR_INVALID_ARG;
    xSemaphoreTake(store->lock, portMAX_DELAY);
    if (store->started) {
        xSemaphoreGive(store->lock);
        return ESP_OK;
    }
    store->accept_messages = true;
    store->stop_waiter = NULL;
    BaseType_t created = pdFAIL;
    if (store->prefer_external_memory) {
        created = xTaskCreateWithCaps(worker_task, "ha_energy_store",
                                      store->worker_stack_size, store,
                                      store->worker_priority,
                                      &store->worker_task,
                                      MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
        store->worker_stack_external = created == pdPASS;
    }
    if (created != pdPASS) {
        created = xTaskCreate(worker_task, "ha_energy_store",
                              store->worker_stack_size, store,
                              store->worker_priority, &store->worker_task);
        store->worker_stack_external = false;
    }
    if (created != pdPASS) {
        store->accept_messages = false;
        xSemaphoreGive(store->lock);
        return ESP_ERR_NO_MEM;
    }
    store->started = true;
    xSemaphoreGive(store->lock);
    ESP_LOGI(TAG, "Worker started: stack=%u memory=%s sources=%s",
             (unsigned)store->worker_stack_size,
             store->worker_stack_external ? "PSRAM" : "internal",
             store->sources_external ? "PSRAM" : "internal");
    return ESP_OK;
}

esp_err_t ha_energy_store_stop(ha_energy_store_t *store)
{
    if (!store) return ESP_ERR_INVALID_ARG;
    xSemaphoreTake(store->lock, portMAX_DELAY);
    if (!store->started) {
        xSemaphoreGive(store->lock);
        return ESP_OK;
    }
    if (xTaskGetCurrentTaskHandle() == store->worker_task) {
        xSemaphoreGive(store->lock);
        return ESP_ERR_INVALID_STATE;
    }
    store->accept_messages = false;
    store->stop_waiter = xTaskGetCurrentTaskHandle();
    xSemaphoreGive(store->lock);
    esp_timer_stop(store->refresh_timer);
    cancel_template_subscription(store);
    ha_ws_cancel_pending_by_context(store->ws_client, store);
    store_message_t message = {.type = MESSAGE_STOP};
    if (xQueueSendToFront(store->queue, &message, portMAX_DELAY) != pdTRUE) {
        return ESP_FAIL;
    }
    ulTaskNotifyTake(pdTRUE, portMAX_DELAY);
    return ESP_OK;
}

esp_err_t ha_energy_store_destroy(ha_energy_store_t *store)
{
    if (!store) return ESP_ERR_INVALID_ARG;
    esp_err_t err = ha_energy_store_stop(store);
    if (err != ESP_OK) return err;
    if (store->entity_listener) {
        ha_entity_store_remove_listener(store->entity_listener);
        store->entity_listener = NULL;
    }
    release_battery_soc_handles(store);
    release_co2_handles(store);
    release_metric_handles(store);
    esp_timer_delete(store->refresh_timer);
    vQueueDelete(store->queue);
    vSemaphoreDelete(store->lock);
    free(store->metric_entity_ids);
    free(store->metric_handles);
    free(store->soc_entity_ids);
    free(store->soc_handles);
    free(store->sources);
    free(store);
    return ESP_OK;
}

esp_err_t ha_energy_store_set_enabled(ha_energy_store_t *store, bool enabled)
{
    if (!store) return ESP_ERR_INVALID_ARG;
    xSemaphoreTake(store->lock, portMAX_DELAY);
    bool started = store->started && store->accept_messages;
    xSemaphoreGive(store->lock);
    if (!started) return ESP_ERR_INVALID_STATE;
    store_message_t message = {
        .type = MESSAGE_SET_ENABLED,
        .enabled = enabled,
    };
    return xQueueSend(store->queue, &message, 0) == pdTRUE
               ? ESP_OK
               : ESP_ERR_TIMEOUT;
}

esp_err_t ha_energy_store_refresh(ha_energy_store_t *store)
{
    if (!store) return ESP_ERR_INVALID_ARG;
    xSemaphoreTake(store->lock, portMAX_DELAY);
    bool started = store->started && store->accept_messages;
    xSemaphoreGive(store->lock);
    if (!started) return ESP_ERR_INVALID_STATE;
    store_message_t message = {.type = MESSAGE_REFRESH};
    return xQueueSend(store->queue, &message, 0) == pdTRUE
               ? ESP_OK
               : ESP_ERR_TIMEOUT;
}

esp_err_t ha_energy_store_set_period(ha_energy_store_t *store,
                                     time_t start, time_t end)
{
    if (!store || start < 0 || end < start) return ESP_ERR_INVALID_ARG;
    xSemaphoreTake(store->lock, portMAX_DELAY);
    bool started = store->started && store->accept_messages;
    if (started) {
        store->selected_start = start;
        store->selected_end = end;
        store->has_selected_period = true;
        store->selection_revision++;
        store->period_refresh_pending = true;
    }
    xSemaphoreGive(store->lock);
    if (!started) return ESP_ERR_INVALID_STATE;
    store_message_t message = {.type = MESSAGE_SET_PERIOD};
    /* When full, another message is already scheduled and the worker's
     * pending-refresh check will pick up this selection. */
    (void)xQueueSend(store->queue, &message, 0);
    return ESP_OK;
}

bool ha_energy_store_get_period(ha_energy_store_t *store,
                                time_t *start, time_t *end)
{
    if (!store || !start || !end) return false;
    xSemaphoreTake(store->lock, portMAX_DELAY);
    bool selected = store->has_selected_period;
    if (selected) {
        *start = store->selected_start;
        *end = store->selected_end;
    }
    xSemaphoreGive(store->lock);
    return selected;
}

esp_err_t ha_energy_store_get_snapshot(ha_energy_store_t *store,
                                       ha_energy_store_snapshot_t *out_snapshot)
{
    if (!store || !out_snapshot) return ESP_ERR_INVALID_ARG;
    xSemaphoreTake(store->lock, portMAX_DELAY);
    fill_snapshot_locked(store, out_snapshot);
    xSemaphoreGive(store->lock);
    return ESP_OK;
}

esp_err_t ha_energy_store_get_source(ha_energy_store_t *store,
                                     size_t index,
                                     ha_energy_source_t *out_source)
{
    if (!store || !out_source) return ESP_ERR_INVALID_ARG;
    xSemaphoreTake(store->lock, portMAX_DELAY);
    if (index >= store->source_count) {
        xSemaphoreGive(store->lock);
        return ESP_ERR_NOT_FOUND;
    }
    *out_source = store->sources[index];
    xSemaphoreGive(store->lock);
    return ESP_OK;
}

esp_err_t ha_energy_store_get_distribution_snapshot(
    ha_energy_store_t *store,
    ha_energy_distribution_snapshot_t *out_snapshot)
{
    if (!store || !out_snapshot) return ESP_ERR_INVALID_ARG;
    xSemaphoreTake(store->lock, portMAX_DELAY);
    fill_distribution_snapshot_locked(store, out_snapshot);
    xSemaphoreGive(store->lock);
    return ESP_OK;
}

const char *ha_energy_store_status_to_string(ha_energy_store_status_t status)
{
    switch (status) {
    case HA_ENERGY_STORE_DISABLED: return "disabled";
    case HA_ENERGY_STORE_OFFLINE: return "offline";
    case HA_ENERGY_STORE_IDLE: return "idle";
    case HA_ENERGY_STORE_LOADING_PREFERENCES: return "loading_preferences";
    case HA_ENERGY_STORE_LOADING_INFO: return "loading_info";
    case HA_ENERGY_STORE_LOADING_METADATA: return "loading_metadata";
    case HA_ENERGY_STORE_LOADING_STATISTICS: return "loading_statistics";
    case HA_ENERGY_STORE_READY: return "ready";
    case HA_ENERGY_STORE_ERROR: return "error";
    default: return "unknown";
    }
}
