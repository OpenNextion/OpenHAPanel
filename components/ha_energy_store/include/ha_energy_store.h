#pragma once

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <time.h>

#include "esp_err.h"
#include "ha_entity_store_type.h"
#include "ha_ws_types.h"

#ifdef __cplusplus
extern "C" {
#endif

#define HA_ENERGY_STATISTIC_ID_MAX 128
#define HA_ENERGY_NAME_MAX 128
#define HA_ENERGY_UNIT_MAX 32
#define HA_ENERGY_CURRENCY_MAX 8

typedef struct ha_energy_store ha_energy_store_t;

typedef enum {
    HA_ENERGY_SOURCE_GRID = 0,
    HA_ENERGY_SOURCE_SOLAR,
    HA_ENERGY_SOURCE_BATTERY,
    HA_ENERGY_SOURCE_HOME,
    HA_ENERGY_SOURCE_GAS,
    HA_ENERGY_SOURCE_WATER,
} ha_energy_source_type_t;

typedef enum {
    HA_ENERGY_STORE_DISABLED = 0,
    HA_ENERGY_STORE_OFFLINE,
    HA_ENERGY_STORE_IDLE,
    HA_ENERGY_STORE_LOADING_PREFERENCES,
    HA_ENERGY_STORE_LOADING_INFO,
    HA_ENERGY_STORE_LOADING_METADATA,
    HA_ENERGY_STORE_LOADING_STATISTICS,
    HA_ENERGY_STORE_READY,
    HA_ENERGY_STORE_ERROR,
} ha_energy_store_status_t;

typedef struct {
    char statistic_id[HA_ENERGY_STATISTIC_ID_MAX];
    char cost_statistic_id[HA_ENERGY_STATISTIC_ID_MAX];
    char name[HA_ENERGY_NAME_MAX];
    char unit[HA_ENERGY_UNIT_MAX];
    double value;
    double cost;
    bool has_value;
    bool has_cost;
    bool has_display_precision;
    uint8_t display_precision;
} ha_energy_metric_t;

typedef struct {
    ha_energy_source_type_t type;
    char name[HA_ENERGY_NAME_MAX];
    char soc_entity_id[HA_ENERGY_STATISTIC_ID_MAX];
    ha_energy_metric_t primary;
    ha_energy_metric_t secondary;
    double capacity;
    bool has_primary;
    bool has_secondary;
    bool has_soc_entity;
    bool has_capacity;
} ha_energy_source_t;

typedef struct {
    ha_energy_store_status_t status;
    esp_err_t last_error;
    uint32_t revision;
    uint32_t updated_at_ms;
    /** True while selected-period statistics are refreshing over retained data. */
    bool statistics_refreshing;
    size_t source_count;
    char period_start[32];
    char period_end[32];
    char currency[HA_ENERGY_CURRENCY_MAX];
    char location_name[HA_ENERGY_NAME_MAX];
} ha_energy_store_snapshot_t;

/** Derived, current-period data used by the Energy Distribution card. */
typedef struct {
    ha_energy_store_status_t status;
    esp_err_t last_error;
    uint32_t revision;
    uint32_t updated_at_ms;
    /** True while selected-period statistics are refreshing over retained data. */
    bool statistics_refreshing;
    bool has_grid;
    bool has_solar;
    bool has_battery;
    bool has_home;
    bool has_gas;
    bool has_water;
    bool has_battery_soc;
    bool has_gas_display_precision;
    bool has_low_carbon;
    uint8_t gas_display_precision;
    double grid_import;
    double grid_export;
    double solar_production;
    double battery_in;
    double battery_out;
    double battery_soc;
    double gas_usage;
    double water_usage;
    double home_total;
    double grid_to_home;
    double grid_to_battery;
    double solar_to_home;
    double solar_to_grid;
    double solar_to_battery;
    double battery_to_home;
    double battery_to_grid;
    double home_to_grid;
    /** Low-carbon share derived from CO2 Signal fossil energy consumption. */
    double low_carbon_energy;
    double used_low_carbon;
    double used_high_carbon;
    char home_name[HA_ENERGY_NAME_MAX];
    char energy_unit[HA_ENERGY_UNIT_MAX];
    char gas_unit[HA_ENERGY_UNIT_MAX];
    char water_unit[HA_ENERGY_UNIT_MAX];
} ha_energy_distribution_snapshot_t;

typedef void (*ha_energy_store_event_cb_t)(ha_energy_store_t *store,
                                            const ha_energy_store_snapshot_t *snapshot,
                                            void *user_ctx);

typedef struct {
    ha_ws_client_t *ws_client;
    /** Optional shared Entity Store used for battery SOC subscriptions. */
    ha_entity_store_t *entity_store;
    size_t max_sources;
    size_t event_queue_size;
    uint32_t worker_stack_size;
    int worker_priority;
    bool prefer_external_memory;
    ha_energy_store_event_cb_t event_cb;
    void *user_ctx;
} ha_energy_store_config_t;

esp_err_t ha_energy_store_create(const ha_energy_store_config_t *config,
                                 ha_energy_store_t **out_store);
esp_err_t ha_energy_store_start(ha_energy_store_t *store);
esp_err_t ha_energy_store_stop(ha_energy_store_t *store);
esp_err_t ha_energy_store_destroy(ha_energy_store_t *store);

/** Enable or disable acquisition according to whether a configured card exists. */
esp_err_t ha_energy_store_set_enabled(ha_energy_store_t *store, bool enabled);

/** Refresh preferences, cost mappings, metadata, and the selected statistics period. */
esp_err_t ha_energy_store_refresh(ha_energy_store_t *store);

/** Select an inclusive local-time range; refresh only its statistics once
 * the store is initialized. */
esp_err_t ha_energy_store_set_period(ha_energy_store_t *store,
                                     time_t start, time_t end);
/** Return an explicitly selected range, if one exists. */
bool ha_energy_store_get_period(ha_energy_store_t *store,
                                time_t *start, time_t *end);

esp_err_t ha_energy_store_get_snapshot(ha_energy_store_t *store,
                                       ha_energy_store_snapshot_t *out_snapshot);
esp_err_t ha_energy_store_get_source(ha_energy_store_t *store,
                                     size_t index,
                                     ha_energy_source_t *out_source);
esp_err_t ha_energy_store_get_distribution_snapshot(
    ha_energy_store_t *store,
    ha_energy_distribution_snapshot_t *out_snapshot);

const char *ha_energy_store_status_to_string(ha_energy_store_status_t status);

#ifdef __cplusplus
}
#endif
