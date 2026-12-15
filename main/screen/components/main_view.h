#ifndef OPEN_NEXTION_MAIN_SCREEN_MAIN_VIEW_H
#define OPEN_NEXTION_MAIN_SCREEN_MAIN_VIEW_H

#ifdef __cplusplus
extern "C" {
#endif

#include "lvgl.h"
#include "screen_config.h"
#include "ha_entity_store_type.h"
#include "ha_energy_store.h"

typedef struct main_view main_view_t;

void main_view_refresh_language(main_view_t *view, ha_entity_store_t *store);
/** Re-select "today" on every energy date selection card in this page. */
void main_view_refresh_energy_date(main_view_t *view);

main_view_t *main_view_create(lv_obj_t *parent, const screen_view_t *view);
/** Create the page structure and badges; leave card creation for later ticks. */
main_view_t *main_view_create_deferred(lv_obj_t *parent, const screen_view_t *view);
/** Build one card. Returns true while more cards remain on this page. */
bool main_view_build_next_card(main_view_t *main_view);
void main_view_destroy(main_view_t *main_view);

lv_obj_t *main_view_get_obj(main_view_t *main_view);
void main_view_update(main_view_t *main_view, const screen_view_t *view);
void main_view_apply_theme(main_view_t *main_view);

/** Refresh every registered Energy card in this view from its shared Store. */
size_t main_view_refresh_energy(main_view_t *main_view,
                                ha_energy_store_t *store);
/** Notify every registered card that subscribes to one Energy collection. */
size_t main_view_refresh_energy_collection(main_view_t *main_view,
                                           const char *collection_key,
                                           ha_energy_store_t *store);
/** Update date selector cards in a collection without firing their callbacks. */
void main_view_apply_energy_period(main_view_t *main_view,
                                   const char *collection_key,
                                   time_t start, time_t end);

/**
 * Update one badge by its position in ScreenView.badges.
 * A NULL name or state keeps the current value unchanged.
 */
bool main_view_update_badge(main_view_t *main_view,
                            size_t badge_index,
                            const char *name,
                            const char *state);

/**
 * Update every badge/tile bound to entity_id in this page.
 * Returns the number of updated UI items.
 */
size_t main_view_update_entity(main_view_t *main_view,
                               const char *entity_id,
                               const char *name,
                               const char *state);

/** Refresh every badge/tile bound to entity_id using the Entity Store cache. */
size_t main_view_refresh_entity(main_view_t *main_view,
                                ha_entity_store_t *store,
                                const char *entity_id);

/** Release old subscriptions and bind badges and tiles to a new Entity Store. */
size_t main_view_set_entity_store(main_view_t *main_view,
                                  ha_entity_store_t *store);

#ifdef __cplusplus
}
#endif

#endif // OPEN_NEXTION_MAIN_SCREEN_MAIN_VIEW_H
