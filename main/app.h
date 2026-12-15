#pragma once

#include <stdbool.h>
#include <stdint.h>
#include <stddef.h>
#include <time.h>

#include "cJSON.h"
#include "esp_err.h"
#include "ha_entity_store_type.h"
#include "ha_energy_store.h"
#include "ha_ws_types.h"
#include "common/ha_history_stream/ha_history_stream.h"

#ifdef __cplusplus
extern "C" {
#endif

void app_init(void);

/**
 * Lock or unlock Web UI operations for a screen-initiated firmware update.
 * The lock remains active across download, verification, activation and reboot.
 */
void app_set_manual_ota_web_lock(bool locked);

/** Borrow the application-owned Entity Store. May return NULL when HA is not configured. */
ha_entity_store_t *app_get_ha_entity_store(void);
/** Borrow the application-owned Energy Store. May return NULL when HA is unavailable. */
ha_energy_store_t *app_get_ha_energy_store(void);
/** Borrow the Energy Store for a collection key; an omitted key uses the default. */
ha_energy_store_t *app_get_ha_energy_store_for_key(const char *collection_key);
/** Refresh every configured Energy Store after clock or timezone changes. */
void app_ha_energy_refresh_all(void);

/** Call a Home Assistant service for one entity through the app-owned client. */
esp_err_t app_ha_call_entity_service(const char *domain,
                                     const char *service,
                                     const char *entity_id);
/** Call a service with optional service_data. The payload is copied. */
esp_err_t app_ha_call_entity_service_data(const char *domain,
                                          const char *service,
                                          const char *entity_id,
                                          const cJSON *service_data);

/** Call a Home Assistant service with optional service_data for one entity. */
esp_err_t app_ha_call_entity_service_data(const char *domain,
                                          const char *service,
                                          const char *entity_id,
                                          const cJSON *service_data);

typedef void (*app_ha_history_result_cb_t)(int request_id,
                                           esp_err_t err,
                                           const cJSON *result,
                                           const cJSON *error,
                                           void *user_ctx);

/**
 * Fetch recorder history for one entity. The callback runs outside the HA
 * WebSocket lock and may safely acquire the LVGL lock.
 */
esp_err_t app_ha_get_entity_history(const char *entity_id,
                                    time_t start_time,
                                    time_t end_time,
                                    app_ha_history_result_cb_t callback,
                                    void *user_ctx,
                                    int *request_id_out);

/** Subscribe to More Info state history for a moving time window. */
esp_err_t app_ha_subscribe_entity_history(
    const char *entity_id, unsigned hours_to_show,
    ha_history_stream_cb_t callback, void *user_ctx,
    ha_history_stream_t **stream_out, int *subscription_id_out);
void app_ha_unsubscribe_entity_history(ha_history_stream_t *stream);

esp_err_t app_ha_subscribe_trend_history(const char *entity_id,
                                         unsigned hours_to_show,
                                         ha_ws_event_cb_t event_cb,
                                         ha_ws_result_cb_t result_cb,
                                         void *user_ctx,
                                         int *subscription_id_out);
esp_err_t app_ha_unsubscribe_trend_history(ha_ws_event_cb_t event_cb,
                                           void *user_ctx);
bool app_ha_trend_history_connected(void);

/** Fetch the statistics metadata array for one sensor. */
esp_err_t app_ha_get_entity_statistics_metadata(
    const char *entity_id, app_ha_history_result_cb_t callback,
    void *user_ctx, int *request_id_out);

/** Fetch statistics metadata for a statistics-graph card. */
esp_err_t app_ha_get_statistics_metadata(
    const char *const *entity_ids, size_t entity_count,
    app_ha_history_result_cb_t callback, void *user_ctx,
    int *request_id_out);

/** Fetch 5-minute recorder statistics starting at start_time. */
esp_err_t app_ha_get_entity_statistics(
    const char *entity_id, time_t start_time,
    app_ha_history_result_cb_t callback, void *user_ctx,
    int *request_id_out);

/** Fetch recorder statistics for a standalone statistics-graph card. */
esp_err_t app_ha_get_statistics(const char *const *entity_ids,
                                size_t entity_count, time_t start_time,
                                time_t end_time,
                                const char *period,
                                const char *const *types, size_t type_count,
                                const char *unit_class, const char *unit,
                                app_ha_history_result_cb_t callback,
                                void *user_ctx, int *request_id_out);

/** Fetch Energy preferences and cost mappings for an Energy Usage Graph. */
esp_err_t app_ha_get_energy_preferences(app_ha_history_result_cb_t callback,
                                        void *user_ctx, int *request_id_out);
esp_err_t app_ha_get_energy_info(app_ha_history_result_cb_t callback,
                                 void *user_ctx, int *request_id_out);
esp_err_t app_ha_get_energy_config(app_ha_history_result_cb_t callback,
                                   void *user_ctx, int *request_id_out);
esp_err_t app_ha_cancel_statistics(int request_id);

#ifdef __cplusplus
}
#endif
