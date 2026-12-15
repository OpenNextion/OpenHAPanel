#ifdef __cplusplus
extern "C" {
#endif

#ifndef OPEN_NEXTION_COMPONENTS_SCREEN_INCLUDE_SCREEN_H
#define OPEN_NEXTION_COMPONENTS_SCREEN_INCLUDE_SCREEN_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include "bsp_lcd.h"
#include "cJSON.h"
#include "esp_err.h"
#include "esp_event.h"

#define SCREEN_CONFIG_FILE_NAME "screen.json"

ESP_EVENT_DECLARE_BASE(SCREEN_EVENT);

typedef enum {
    SCREEN_EVENT_CONFIG_CHANGED,
    SCREEN_EVENT_ORIENTATION_CHANGED,
} screen_event_t;

typedef struct {
    bsp_lcd_rotation_t old_rotation;
    bsp_lcd_rotation_t new_rotation;
    bsp_lcd_orientation_t old_orientation;
    bsp_lcd_orientation_t new_orientation;
    int32_t width;
    int32_t height;
} screen_orientation_changed_event_t;

esp_err_t screen_save_config(const cJSON *config);
cJSON *screen_load_config(void);
/** Reset screen.json to a valid configuration containing no screens. */
esp_err_t screen_reset_config(void);

/**
 * Return the unique entity IDs referenced by all screen badges and tile cards.
 * The caller owns the returned array and must release it with
 * screen_free_entity_ids().
 */
esp_err_t screen_get_configured_entity_ids(char ***entity_ids_out,
                                           size_t *entity_id_count_out);
void screen_free_entity_ids(char **entity_ids, size_t entity_id_count);

/** Return how many Energy Sources Table cards are present in screen.json. */
esp_err_t screen_get_energy_sources_table_card_count(size_t *card_count_out);
/** Return unique collection keys used by Energy data cards. */
esp_err_t screen_get_energy_collection_keys(
    char ***keys_out, size_t *key_count_out);
/** Free keys returned by screen_get_energy_collection_keys. */
void screen_free_energy_collection_keys(char **keys, size_t key_count);

/** Return how many Energy Distribution cards are present in screen.json. */
esp_err_t screen_get_energy_distribution_card_count(size_t *card_count_out);

/**
 * Remove every badge and tile-card reference to any supplied entity ID and
 * persist the updated configuration. A single entity may be removed from
 * multiple split screens. No file write or config-changed event occurs when
 * no matching references exist.
 */
esp_err_t screen_remove_entity_references(const char *const *entity_ids,
                                          size_t entity_id_count,
                                          size_t *removed_reference_count_out);

#endif // OPEN_NEXTION_COMPONENTS_SCREEN_INCLUDE_SCREEN_H

#ifdef __cplusplus
}
#endif
