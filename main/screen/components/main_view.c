#include "ui_i18n.h"
#include "ha_ui_font.h"
#include "main_view.h"

#include <string.h>

#include "app.h"
#include "assets/ha_ui_assets.h"
#include "badge_display.h"
#include "bsp_lcd.h"
#include "entity_display.h"
#include "entity_handlers/entity_handler_registry.h"
#include "esp_log.h"
#include "ha_entity_store.h"
#include "ha_badge.h"
#include "ha_energy_distribution_card.h"
#include "ha_energy_sources_table.h"
#include "ha_energy_usage_graph_card.h"
#include "ha_energy_date_selection_card.h"
#include "ha_tile_card.h"
#include "energy_date_selection_detail.h"
#include "ha_statistics_graph_card.h"
#include "more_info_screen.h"
#include "screen_ui.h"

static const char *TAG = "main_view";

#define MAIN_VIEW_CARD_GAP 8
#define MAIN_VIEW_CARD_HEIGHT 68
#define MAIN_VIEW_CARD_SIDE_PADDING 20
#define MAIN_VIEW_CARD_BOTTOM_PADDING 24

typedef struct {
    main_view_t *owner;
    size_t config_index;
    const char *entity_id;
    lv_obj_t *name_label;
    lv_obj_t *state_label;
    lv_obj_t *badge_pill;
    const char *badge_name;
    lv_obj_t *tile_card;
    lv_obj_t *energy_card;
    const char *collection_key;
    ha_entity_handle_t *entity_handle;
    bool icon_clickable;
    bool body_clickable;
    bool body_tap_enabled;
    bool body_hold_enabled;
    bool has_action_config;
    const screen_tile_card_data_t *tile_config;
    screen_action_config_t action_config;
    entity_feature_instance_t *feature_instances;
} main_view_entity_ref_t;

typedef struct {
    lv_obj_t *card;
    screen_card_type_t type;
    const char *collection_key;
} main_view_energy_ref_t;

struct main_view {
    lv_obj_t *container;
    lv_obj_t *cards_container;
    lv_indev_t *pointer_indev;
    lv_indev_t *scroll_interrupted_indev;
    main_view_entity_ref_t *badges;
    size_t badge_count;
    main_view_entity_ref_t *entities;
    size_t entity_count;
    main_view_energy_ref_t *energy_cards;
    size_t energy_card_count;
    int32_t cards_content_width;
    int32_t cards_layout_height;
    const screen_view_t *pending_view;
    const screen_view_t *view;
    size_t next_card_index;
    bool suppress_actions_for_press;
    bool clamping_scroll;
    bool applying_card_layout;
};

static void main_view_energy_update(main_view_energy_ref_t *ref,
                                    ha_energy_store_t *store);

static void main_view_register_energy_card(main_view_t *main_view,
                                           lv_obj_t *card,
                                           screen_card_type_t type,
                                           const char *collection_key)
{
    if (!main_view || !card || !main_view->view ||
        main_view->energy_card_count >= main_view->view->card_count) {
        return;
    }
    main_view_energy_ref_t *ref =
        &main_view->energy_cards[main_view->energy_card_count++];
    ref->card = card;
    ref->type = type;
    ref->collection_key = collection_key && collection_key[0]
                              ? collection_key
                              : "";
    main_view_energy_update(ref,
        app_get_ha_energy_store_for_key(ref->collection_key));
}

static void main_view_apply_container_style(lv_obj_t *container);
static void main_view_scroll_cb(lv_event_t *event);
static void main_view_scroll_end_cb(lv_event_t *event);
static void main_view_indev_pressed_cb(lv_event_t *event);
static bool main_view_action_suppressed(const main_view_entity_ref_t *ref);
static void main_view_clear_refs(main_view_t *main_view);
static void main_view_render_badges(main_view_t *main_view, const screen_view_t *view);
static void main_view_prepare_cards(main_view_t *main_view, const screen_view_t *view);
static void main_view_finish_cards(main_view_t *main_view);
static void main_view_apply_card_layout(main_view_t *main_view);
static void main_view_cards_size_changed_cb(lv_event_t *event);
static void main_view_statistics_size_changed_cb(lv_event_t *event);
static const char *main_view_card_name(const screen_card_config_t *card);
static bool main_view_action_is_enabled(bool has_action,
                                        const screen_action_t *action);
static void main_view_apply_action_config(main_view_entity_ref_t *ref,
                                          const screen_tile_card_data_t *tile);
static bool main_view_update_ref(main_view_entity_ref_t *ref, const char *name, const char *state);
static bool main_view_apply_cached_entity(main_view_entity_ref_t *ref,
                                          ha_entity_store_t *store);
static void main_view_apply_badge_model(main_view_entity_ref_t *ref,
                                        entity_display_model_t *model,
                                        ha_entity_store_t *store);
static void main_view_apply_badge_action_config(main_view_entity_ref_t *ref,
                                                const screen_badge_config_t *badge);
static bool main_view_badge_domain_is(const char *entity_id, const char *domain);
static void main_view_dispatch_badge_action(main_view_entity_ref_t *ref,
                                            entity_action_trigger_t trigger);
static void main_view_apply_display_model(main_view_entity_ref_t *ref,
                                          const entity_display_model_t *model);
static void main_view_sync_features(main_view_entity_ref_t *ref,
                                    ha_entity_store_t *store,
                                    const ha_entity_snapshot_t *snapshot);
static void main_view_tile_icon_click_cb(lv_obj_t *tile_card, void *user_data);
static void main_view_badge_body_click_cb(lv_obj_t *badge_pill, void *user_data);
static void main_view_tile_body_click_cb(lv_obj_t *tile_card, void *user_data);
static void main_view_badge_body_hold_cb(lv_obj_t *badge_pill, void *user_data);
static void main_view_tile_body_hold_cb(lv_obj_t *tile_card, void *user_data);
static int32_t main_view_energy_natural_height(
    const main_view_energy_ref_t *ref);
static void main_view_energy_card_body_click_cb(lv_obj_t *card, void *user_data);
static void main_view_energy_card_range_changed_cb(lv_obj_t *card,
                                                    time_t start, time_t end,
                                                    void *user_data);
static void main_view_dispatch_action(main_view_entity_ref_t *ref,
                                      entity_action_trigger_t trigger);
static void main_view_open_more_info_cb(const char *entity_id,
                                        void *user_data);

static main_view_t *main_view_create_base(lv_obj_t *parent)
{
    if (!parent) {
        return NULL;
    }

    main_view_t *main_view = lv_malloc(sizeof(main_view_t));
    if (!main_view) {
        return NULL;
    }
    memset(main_view, 0, sizeof(main_view_t));
    main_view->cards_content_width = -1;

    main_view->container = lv_obj_create(parent);
    main_view_apply_container_style(main_view->container);
    lv_obj_add_event_cb(main_view->container,
                        main_view_scroll_cb,
                        LV_EVENT_SCROLL,
                        main_view);
    lv_obj_add_event_cb(main_view->container,
                        main_view_scroll_end_cb,
                        LV_EVENT_SCROLL_END,
                        main_view);

    lv_indev_t *indev = lv_indev_get_next(NULL);
    while (indev) {
        if (lv_indev_get_type(indev) == LV_INDEV_TYPE_POINTER) {
            main_view->pointer_indev = indev;
            lv_indev_add_event_cb(indev,
                                  main_view_indev_pressed_cb,
                                  LV_EVENT_PRESSED,
                                  main_view);
            break;
        }
        indev = lv_indev_get_next(indev);
    }
    return main_view;
}

main_view_t *main_view_create(lv_obj_t *parent, const screen_view_t *view)
{
    main_view_t *main_view = main_view_create_base(parent);
    if (main_view) {
        main_view_update(main_view, view);
    }
    return main_view;
}

main_view_t *main_view_create_deferred(lv_obj_t *parent, const screen_view_t *view)
{
    main_view_t *main_view = main_view_create_base(parent);
    if (!main_view || !view) {
        return main_view;
    }
    main_view_render_badges(main_view, view);
    main_view_prepare_cards(main_view, view);
    return main_view;
}

void main_view_destroy(main_view_t *main_view)
{
    if (!main_view) {
        return;
    }

    if (main_view->pointer_indev) {
        lv_indev_remove_event_cb_with_user_data(main_view->pointer_indev,
                                                main_view_indev_pressed_cb,
                                                main_view);
        main_view->pointer_indev = NULL;
    }
    main_view_clear_refs(main_view);
    lv_free(main_view);
}

lv_obj_t *main_view_get_obj(main_view_t *main_view)
{
    return main_view ? main_view->container : NULL;
}

void main_view_update(main_view_t *main_view, const screen_view_t *view)
{
    if (!main_view || !main_view->container || !view) {
        return;
    }

    main_view_clear_refs(main_view);
    lv_obj_clean(main_view->container);
    main_view_render_badges(main_view, view);
    main_view_prepare_cards(main_view, view);
    while (main_view->pending_view) {
        main_view_build_next_card(main_view);
    }

    ha_entity_store_t *store = app_get_ha_entity_store();
    if (store && main_view_set_entity_store(main_view, store) > 0) {
        esp_err_t err = ha_entity_store_sync(store);
        if (err != ESP_OK) {
            ESP_LOGW(TAG, "Failed to request entity state sync: %s", esp_err_to_name(err));
        }
    }
}

void main_view_apply_theme(main_view_t *main_view)
{
    if (!main_view) {
        return;
    }

    ha_entity_store_t *store = app_get_ha_entity_store();
    if (main_view->cards_container && main_view->view) {
        const size_t card_count = lv_obj_get_child_count(main_view->cards_container);
        for (size_t i = 0; i < main_view->view->card_count && i < card_count; i++) {
            if (main_view->view->cards[i].type == SCREEN_CARD_TYPE_STATISTICS_GRAPH)
                ha_statistics_graph_card_apply_theme(
                    lv_obj_get_child(main_view->cards_container, i));
            else if (main_view->view->cards[i].type == SCREEN_CARD_TYPE_ENERGY_USAGE_GRAPH)
                ha_energy_usage_graph_card_apply_theme(
                    lv_obj_get_child(main_view->cards_container, i));
        }
    }
    for (size_t i = 0; i < main_view->badge_count; ++i) {
        main_view_entity_ref_t *badge = &main_view->badges[i];
        if (badge->badge_pill) {
            ha_badge_apply_theme(badge->badge_pill);
        }
        /* Rebuild every badge so theme-dependent colors (including the unified
         * unavailable icon color) refresh regardless of domain. */
        if (store) {
            main_view_apply_cached_entity(badge, store);
        }
    }
    for (size_t i = 0; i < main_view->entity_count; ++i) {
        main_view_entity_ref_t *ref = &main_view->entities[i];
        if (ref->energy_card) {
            ha_energy_date_selection_card_apply_theme(ref->energy_card);
            continue;
        }
        if (!ref->tile_card) {
            continue;
        }

        /* Rebuild every tile's presentation model without rebuilding feature
         * controls so the unified unavailable icon color refreshes. */
        if (store) {
            entity_display_model_t model;
            if (entity_display_build(store, ref->entity_id, &model) == ESP_OK) {
                main_view_apply_display_model(ref, &model);
            }
        }
        ha_tile_card_apply_theme(ref->tile_card);

        if (ref->feature_instances && ref->tile_config &&
            ref->tile_config->feature_count > 0) {
            const entity_handler_t *handler =
                entity_handler_registry_find(ref->entity_id);
            const entity_feature_handler_t *features =
                handler ? handler->feature_handler : NULL;
            if (features && features->apply_theme) {
                for (size_t f = 0; f < ref->tile_config->feature_count; f++) {
                    features->apply_theme(&ref->feature_instances[f]);
                }
            }
        }
    }
    for (size_t i = 0; i < main_view->energy_card_count; ++i) {
        main_view_energy_ref_t *ref = &main_view->energy_cards[i];
        if (ref->card)
            main_view_energy_update(ref,
                app_get_ha_energy_store_for_key(ref->collection_key));
    }
    main_view_apply_card_layout(main_view);
}

size_t main_view_refresh_energy(main_view_t *main_view,
                                ha_energy_store_t *store)
{
    if (!main_view) {
        return 0;
    }

    size_t refreshed = 0;
    for (size_t i = 0; i < main_view->energy_card_count; i++) {
        main_view_energy_ref_t *ref = &main_view->energy_cards[i];
        if (!ref->card) {
            continue;
        }
        main_view_energy_update(ref, store);
        refreshed++;
    }
    if (refreshed > 0) {
        main_view_apply_card_layout(main_view);
    }
    return refreshed;
}

static void main_view_energy_update(main_view_energy_ref_t *ref,
                                    ha_energy_store_t *store)
{
    if (!ref || !ref->card) return;
    switch (ref->type) {
    case SCREEN_CARD_TYPE_ENERGY_USAGE_GRAPH:
        ha_energy_usage_graph_card_refresh(ref->card, store);
        break;
    case SCREEN_CARD_TYPE_ENERGY_DISTRIBUTION:
        ha_energy_distribution_card_update(ref->card, store);
        break;
    case SCREEN_CARD_TYPE_ENERGY_SOURCES_TABLE:
        ha_energy_sources_table_update(ref->card, store);
        break;
    default:
        break;
    }
}

static int32_t main_view_energy_natural_height(
    const main_view_energy_ref_t *ref)
{
    if (!ref || !ref->card) return 0;
    switch (ref->type) {
    case SCREEN_CARD_TYPE_ENERGY_DISTRIBUTION:
        return ha_energy_distribution_card_get_natural_height(ref->card);
    case SCREEN_CARD_TYPE_ENERGY_SOURCES_TABLE:
        return ha_energy_sources_table_get_natural_height(ref->card);
    default:
        return 0;
    }
}

size_t main_view_refresh_energy_collection(main_view_t *main_view,
                                           const char *collection_key,
                                           ha_energy_store_t *store)
{
    if (!main_view || !collection_key) return 0;
    size_t refreshed = 0;
    for (size_t i = 0; i < main_view->energy_card_count; i++) {
        main_view_energy_ref_t *ref = &main_view->energy_cards[i];
        const char *ref_key = ref->collection_key ? ref->collection_key : "";
        if (!ref->card || strcmp(ref_key, collection_key) != 0) {
            continue;
        }
        main_view_energy_update(ref, store);
        refreshed++;
    }
    if (refreshed) main_view_apply_card_layout(main_view);
    return refreshed;
}

void main_view_apply_energy_period(main_view_t *main_view,
                                   const char *collection_key,
                                   time_t start, time_t end)
{
    if (!main_view || !collection_key) return;
    for (size_t i = 0; i < main_view->energy_card_count; i++) {
        main_view_energy_ref_t *ref = &main_view->energy_cards[i];
        const char *key = ref->collection_key ? ref->collection_key : "";
        if (ref->card && ref->type == SCREEN_CARD_TYPE_ENERGY_USAGE_GRAPH &&
            strcmp(key, collection_key) == 0)
            ha_energy_usage_graph_card_set_period(ref->card, start, end);
    }
    for (size_t i = 0; i < main_view->entity_count; i++) {
        main_view_entity_ref_t *ref = &main_view->entities[i];
        if (!ref->energy_card || !ref->collection_key ||
            strcmp(ref->collection_key, collection_key) != 0) {
            continue;
        }
        time_t current_start, current_end;
        if (ha_energy_date_selection_card_get_range(ref->energy_card,
                                                    &current_start,
                                                    &current_end) &&
            current_start == start && current_end == end) {
            continue;
        }
        ha_energy_date_selection_card_set_range(ref->energy_card, start, end);
    }
}

bool main_view_update_badge(main_view_t *main_view,
                            size_t badge_index,
                            const char *name,
                            const char *state)
{
    if (!main_view) {
        return false;
    }

    for (size_t i = 0; i < main_view->badge_count; i++) {
        main_view_entity_ref_t *badge = &main_view->badges[i];
        if (badge->config_index == badge_index) {
            return main_view_update_ref(badge, name, state);
        }
    }

    return false;
}

size_t main_view_update_entity(main_view_t *main_view,
                               const char *entity_id,
                               const char *name,
                               const char *state)
{
    if (!main_view || !entity_id) {
        return 0;
    }

    size_t updated = 0;
    for (size_t i = 0; i < main_view->badge_count; i++) {
        main_view_entity_ref_t *badge = &main_view->badges[i];
        if (badge->entity_id && strcmp(badge->entity_id, entity_id) == 0) {
            updated += main_view_update_ref(badge, name, state) ? 1U : 0U;
        }
    }
    for (size_t i = 0; i < main_view->entity_count; i++) {
        main_view_entity_ref_t *entity = &main_view->entities[i];
        if (entity->entity_id && strcmp(entity->entity_id, entity_id) == 0) {
            updated += main_view_update_ref(entity, name, state) ? 1U : 0U;
        }
    }

    return updated;
}

size_t main_view_refresh_entity(main_view_t *main_view,
                                ha_entity_store_t *store,
                                const char *entity_id)
{
    if (!main_view || !store || !entity_id) {
        return 0;
    }

    size_t refreshed = 0;
    for (size_t i = 0; i < main_view->badge_count; i++) {
        main_view_entity_ref_t *badge = &main_view->badges[i];
        if (badge->entity_id && strcmp(badge->entity_id, entity_id) == 0) {
            refreshed += main_view_apply_cached_entity(badge, store) ? 1U : 0U;
        }
    }
    for (size_t i = 0; i < main_view->entity_count; i++) {
        main_view_entity_ref_t *entity = &main_view->entities[i];
        if (entity->entity_id && strcmp(entity->entity_id, entity_id) == 0) {
            refreshed += main_view_apply_cached_entity(entity, store) ? 1U : 0U;
        }
    }
    if (main_view->view && main_view->cards_container) {
        const size_t card_count = lv_obj_get_child_count(main_view->cards_container);
        for (size_t i = 0; i < main_view->view->card_count && i < card_count; i++) {
            if (main_view->view->cards[i].type == SCREEN_CARD_TYPE_STATISTICS_GRAPH)
                ha_statistics_graph_card_refresh_entity(
                    lv_obj_get_child(main_view->cards_container, i), entity_id);
        }
    }

    return refreshed;
}

size_t main_view_set_entity_store(main_view_t *main_view,
                                  ha_entity_store_t *store)
{
    if (!main_view) {
        return 0;
    }

    size_t acquired = 0;
    for (size_t i = 0; i < main_view->badge_count + main_view->entity_count; i++) {
        main_view_entity_ref_t *ref = i < main_view->badge_count
                                          ? &main_view->badges[i]
                                          : &main_view->entities[i - main_view->badge_count];
        ha_entity_store_release(ref->entity_handle);
        ref->entity_handle = NULL;

        if (!ref->tile_card && !ref->badge_pill) {
            continue;
        }

        entity_display_model_t display_model;
        entity_display_model_init(ref->entity_id, &display_model);
        if (ref->badge_pill) {
            main_view_apply_badge_model(ref, &display_model, NULL);
        } else {
            main_view_apply_display_model(ref, &display_model);
            main_view_sync_features(ref, NULL, NULL);
        }

        if (!store || !ref->entity_id || !ref->entity_id[0]) {
            continue;
        }

        esp_err_t err = ha_entity_store_acquire(store,
                                                ref->entity_id,
                                                entity_display_required_fields(ref->entity_id),
                                                &ref->entity_handle);
        if (err != ESP_OK) {
            ESP_LOGW(TAG,
                     "Failed to acquire entity %s: %s",
                     ref->entity_id,
                     esp_err_to_name(err));
            continue;
        }

        acquired++;
        main_view_apply_cached_entity(ref, store);
    }

    for (size_t i = 0; i < main_view->energy_card_count; i++) {
        main_view_energy_ref_t *ref = &main_view->energy_cards[i];
        if (ref->card && ref->type == SCREEN_CARD_TYPE_ENERGY_USAGE_GRAPH) {
            acquired += ha_energy_usage_graph_card_set_entity_store(ref->card,
                                                                    store);
        }
    }

    if (main_view->view && main_view->cards_container) {
        const size_t card_count = lv_obj_get_child_count(main_view->cards_container);
        for (size_t i = 0; i < main_view->view->card_count && i < card_count; i++) {
            if (main_view->view->cards[i].type == SCREEN_CARD_TYPE_STATISTICS_GRAPH)
                acquired += ha_statistics_graph_card_set_entity_store(
                    lv_obj_get_child(main_view->cards_container, i), store);
        }
    }

    return acquired;
}

static void main_view_apply_container_style(lv_obj_t *container)
{
    lv_obj_set_style_border_width(container, 0, 0);
    lv_obj_set_style_radius(container, 0, 0);
    lv_obj_set_style_bg_opa(container, LV_OPA_TRANSP, 0);
    lv_obj_set_style_pad_all(container, 0, 0);
    lv_obj_set_style_pad_gap(container, 8, 0);
    lv_obj_set_size(container, LV_PCT(100), LV_PCT(100));
    lv_obj_align(container, LV_ALIGN_TOP_MID, 0, 0);
    lv_obj_set_scroll_dir(container, LV_DIR_VER);
    /* Avoid accumulating invisible elastic movement while the scroll event
     * callback clamps the displayed position at either edge. */
    lv_obj_remove_flag(container, LV_OBJ_FLAG_SCROLL_ELASTIC);
    lv_obj_set_layout(container, LV_LAYOUT_FLEX);
    lv_obj_set_flex_flow(container, LV_FLEX_FLOW_COLUMN);
    lv_obj_set_flex_align(container,
                          LV_FLEX_ALIGN_START,
                          LV_FLEX_ALIGN_START,
                          LV_FLEX_ALIGN_START);
}

static void main_view_scroll_cb(lv_event_t *event)
{
    main_view_t *main_view = lv_event_get_user_data(event);
    if (!main_view || main_view->clamping_scroll) {
        return;
    }

    lv_obj_t *container = main_view->container;
    int32_t y = lv_obj_get_scroll_y(container);
    int32_t bottom = lv_obj_get_scroll_bottom(container);
    int32_t max_y = LV_MAX(0, y + bottom);
    int32_t bounded = LV_CLAMP(0, y, max_y);
    if (y != bounded) {
        /* Clamp the absolute position before an overscrolled frame is drawn.
         * Ignore the synchronous scroll events generated by the correction. */
        main_view->clamping_scroll = true;
        lv_obj_scroll_to_y(container, bounded, LV_ANIM_OFF);
        main_view->clamping_scroll = false;
    }
}

static void main_view_scroll_end_cb(lv_event_t *event)
{
    main_view_t *main_view = lv_event_get_user_data(event);
    lv_indev_t *indev = lv_event_get_indev(event);
    if (!main_view || main_view->clamping_scroll || !indev ||
        lv_indev_get_state(indev) != LV_INDEV_STATE_PRESSED) {
        return;
    }

    /* A new press stopped the previous momentum scroll. Treat that entire
     * press cycle as scroll interception, never as a card action. */
    main_view->scroll_interrupted_indev = indev;
}

static void main_view_indev_pressed_cb(lv_event_t *event)
{
    main_view_t *main_view = lv_event_get_user_data(event);
    lv_indev_t *indev = lv_event_get_current_target(event);
    if (!main_view || !indev) {
        return;
    }

    main_view->suppress_actions_for_press =
        main_view->scroll_interrupted_indev == indev;
    main_view->scroll_interrupted_indev = NULL;
}

static bool main_view_action_suppressed(const main_view_entity_ref_t *ref)
{
    /* LVGL can still send CLICKED after a small pointer movement. Gesture and
     * scroll clicks are handled by LVGL and screen_page_gesture_cb. */
    return ref && ref->owner && ref->owner->suppress_actions_for_press;
}

static void main_view_clear_refs(main_view_t *main_view)
{
    if (!main_view) {
        return;
    }

    for (size_t i = 0; i < main_view->badge_count; i++) {
        ha_entity_store_release(main_view->badges[i].entity_handle);
        main_view->badges[i].entity_handle = NULL;
        main_view->badges[i].badge_pill = NULL;
    }
    for (size_t i = 0; i < main_view->entity_count; i++) {
        ha_entity_store_release(main_view->entities[i].entity_handle);
        main_view->entities[i].entity_handle = NULL;
        lv_free(main_view->entities[i].feature_instances);
        main_view->entities[i].feature_instances = NULL;
        main_view->entities[i].tile_card = NULL;
        main_view->entities[i].energy_card = NULL;
    }

    lv_free(main_view->badges);
    lv_free(main_view->entities);
    lv_free(main_view->energy_cards);
    main_view->badges = NULL;
    main_view->badge_count = 0;
    main_view->entities = NULL;
    main_view->entity_count = 0;
    main_view->energy_cards = NULL;
    main_view->energy_card_count = 0;
    main_view->cards_container = NULL;
    main_view->cards_content_width = -1;
    main_view->cards_layout_height = 0;
    main_view->applying_card_layout = false;
    main_view->pending_view = NULL;
    main_view->view = NULL;
    main_view->next_card_index = 0;
}

static void main_view_render_badges(main_view_t *main_view, const screen_view_t *view)
{
    if (!view->badges || view->badge_count == 0) {
        return;
    }

    main_view->badges = lv_malloc(sizeof(main_view_entity_ref_t) * view->badge_count);
    if (!main_view->badges) {
        return;
    }
    memset(main_view->badges, 0, sizeof(main_view_entity_ref_t) * view->badge_count);

    lv_obj_t *badges_row = NULL;

    for (size_t i = 0; i < view->badge_count; i++) {
        const screen_badge_config_t *badge = &view->badges[i];
        if (badge->type != SCREEN_BADGE_TYPE_ENTITY || !badge->has_data ||
            !badge_display_supported(badge->data.entity)) {
            continue;
        }

        if (!badges_row) {
            badges_row = lv_obj_create(main_view->container);
            lv_obj_remove_style_all(badges_row);
            lv_obj_remove_flag(badges_row, LV_OBJ_FLAG_SCROLLABLE);
            lv_obj_set_size(badges_row, LV_PCT(100), LV_SIZE_CONTENT);
            lv_obj_set_layout(badges_row, LV_LAYOUT_FLEX);
            lv_obj_set_flex_flow(badges_row, LV_FLEX_FLOW_ROW_WRAP);
            lv_obj_set_flex_align(badges_row,
                                  LV_FLEX_ALIGN_START,
                                  LV_FLEX_ALIGN_CENTER,
                                  LV_FLEX_ALIGN_CENTER);
            lv_obj_set_style_pad_all(badges_row, 0, 0);
            lv_obj_set_style_pad_hor(badges_row, 20, 0);
            lv_obj_set_style_pad_top(badges_row, 12, 0);
            lv_obj_set_style_pad_column(badges_row, 4, 0);
            lv_obj_set_style_pad_row(badges_row, 4, 0);
        }

        lv_obj_t *pill = ha_badge_create(badges_row);
        if (!pill) {
            ESP_LOGE(TAG, "Failed to create badge for %s", badge->data.entity);
            continue;
        }

        main_view_entity_ref_t *ref = &main_view->badges[main_view->badge_count++];
        ref->owner = main_view;
        ref->config_index = i;
        ref->entity_id = badge->data.entity;
        ref->badge_name = badge->data.name;
        ref->badge_pill = pill;
        main_view_apply_badge_action_config(ref, badge);
        ha_badge_set_body_click_cb(pill,
                                   ref->body_tap_enabled
                                       ? main_view_badge_body_click_cb : NULL,
                                   ref);
        ha_badge_set_body_hold_cb(pill,
                                  ref->body_hold_enabled
                                      ? main_view_badge_body_hold_cb : NULL,
                                  ref);
        ha_badge_set_body_clickable(pill, ref->body_clickable);

        entity_display_model_t model;
        entity_display_model_init(ref->entity_id, &model);
        main_view_apply_badge_model(ref, &model, NULL);
    }
}

static void main_view_prepare_cards(main_view_t *main_view, const screen_view_t *view)
{
    if (!view->cards || view->card_count == 0) {
        return;
    }

    main_view->entities = lv_malloc(sizeof(main_view_entity_ref_t) * view->card_count);
    main_view->energy_cards = lv_malloc(sizeof(main_view_energy_ref_t) * view->card_count);
    if (!main_view->entities || !main_view->energy_cards) {
        lv_free(main_view->entities);
        lv_free(main_view->energy_cards);
        main_view->entities = NULL;
        main_view->energy_cards = NULL;
        return;
    }
    memset(main_view->entities, 0, sizeof(main_view_entity_ref_t) * view->card_count);
    memset(main_view->energy_cards, 0,
           sizeof(main_view_energy_ref_t) * view->card_count);

    lv_obj_t *cards_row = lv_obj_create(main_view->container);
    main_view->cards_container = cards_row;
    lv_obj_remove_style_all(cards_row);
    lv_obj_remove_flag(cards_row, LV_OBJ_FLAG_SCROLLABLE);
    lv_obj_set_size(cards_row, LV_PCT(100), 0);
    lv_obj_set_layout(cards_row, LV_LAYOUT_NONE);
    lv_obj_set_style_pad_all(cards_row, 0, 0);
    lv_obj_set_style_pad_hor(cards_row, MAIN_VIEW_CARD_SIDE_PADDING, 0);
    lv_obj_set_style_pad_gap(cards_row, MAIN_VIEW_CARD_GAP, 0);

    main_view->pending_view = view;
    main_view->view = view;
    main_view->next_card_index = 0;
    lv_obj_add_event_cb(cards_row,
                        main_view_cards_size_changed_cb,
                        LV_EVENT_SIZE_CHANGED,
                        main_view);
}

bool main_view_build_next_card(main_view_t *main_view)
{
    if (!main_view || !main_view->pending_view) {
        return false;
    }

    const screen_view_t *view = main_view->pending_view;
    if (main_view->next_card_index >= view->card_count) {
        main_view_finish_cards(main_view);
        return false;
    }

    lv_obj_t *cards_row = main_view->cards_container;
    const size_t i = main_view->next_card_index++;
    const screen_card_config_t *card_config = &view->cards[i];

    if (card_config->type == SCREEN_CARD_TYPE_STATISTICS_GRAPH) {
        lv_obj_t *graph_card = ha_statistics_graph_card_create(cards_row,
            &card_config->data.statistics_graph);
        if (!graph_card) {
            ESP_LOGE(TAG, "Failed to create statistics-graph card");
            lv_obj_create(cards_row);
        } else
            lv_obj_add_event_cb(graph_card,
                main_view_statistics_size_changed_cb,
                LV_EVENT_SIZE_CHANGED, main_view);
        goto card_done;
    }

    if (card_config->type == SCREEN_CARD_TYPE_ENERGY_USAGE_GRAPH) {
        lv_obj_t *graph_card = ha_energy_usage_graph_card_create(cards_row,
            &card_config->data.energy_usage_graph);
        if (!graph_card) {
            ESP_LOGE(TAG, "Failed to create energy-usage-graph card");
            lv_obj_create(cards_row);
        } else
            lv_obj_add_event_cb(graph_card,
                main_view_statistics_size_changed_cb,
                LV_EVENT_SIZE_CHANGED, main_view);
        if (graph_card) {
            main_view_register_energy_card(main_view, graph_card,
                card_config->type,
                card_config->data.energy_usage_graph.collection_key);
        }
        goto card_done;
    }

    if (card_config->type == SCREEN_CARD_TYPE_TILE) {
        main_view_entity_ref_t *ref = &main_view->entities[main_view->entity_count++];
        ref->owner = main_view;
        ref->config_index = i;
        ref->entity_id = card_config->data.tile.entity;
        main_view_apply_action_config(ref, &card_config->data.tile);

        ref->tile_card = ha_tile_card_create(cards_row);
        if (!ref->tile_card) {
            ESP_LOGE(TAG, "Failed to create tile card for %s",
                     ref->entity_id ? ref->entity_id : "");
            goto card_done;
        }
        if (ref->tile_config->feature_count > 0) {
            ref->feature_instances = lv_calloc(
                ref->tile_config->feature_count,
                sizeof(*ref->feature_instances));
            if (!ref->feature_instances) {
                ESP_LOGE(TAG, "Failed to allocate features for %s", ref->entity_id);
            }
        }
        entity_display_model_t display_model;
        entity_display_model_init(ref->entity_id, &display_model);
        main_view_apply_display_model(ref, &display_model);
        main_view_sync_features(ref, NULL, NULL);

        goto card_done;
    }

    if (card_config->type == SCREEN_CARD_TYPE_ENERGY_SOURCES_TABLE) {
        lv_obj_t *energy_card = ha_energy_sources_table_create(
            cards_row, &card_config->data.energy_sources_table);
        if (!energy_card) {
            ESP_LOGE(TAG, "Failed to create Energy Sources Table card");
            goto card_done;
        }
        main_view_register_energy_card(main_view, energy_card,
            card_config->type,
            card_config->data.energy_sources_table.collection_key);
        goto card_done;
    }

    if (card_config->type == SCREEN_CARD_TYPE_ENERGY_DATE_SELECTION) {
        main_view_entity_ref_t *ref = &main_view->entities[main_view->entity_count++];
        ref->owner = main_view;
        ref->config_index = i;
        const char *configured_key =
            card_config->data.energy_date_selection.collection_key;
        ref->collection_key = configured_key && configured_key[0]
                                  ? configured_key
                                  : "";

        ref->energy_card = ha_energy_date_selection_card_create(cards_row);
        if (!ref->energy_card) {
            ESP_LOGE(TAG, "Failed to create energy date selection card");
            goto card_done;
        }
        ha_energy_date_selection_card_set_body_click_cb(
            ref->energy_card, main_view_energy_card_body_click_cb, ref);
        ha_energy_date_selection_card_set_range_changed_cb(
            ref->energy_card, main_view_energy_card_range_changed_cb, ref);
        ha_energy_store_t *store = app_get_ha_energy_store_for_key(
            ref->collection_key);
        time_t start, end;
        if (ha_energy_store_get_period(store, &start, &end)) {
            ha_energy_date_selection_card_set_range(ref->energy_card,
                                                    start, end);
        }

        goto card_done;
    }

    if (card_config->type == SCREEN_CARD_TYPE_ENERGY_DISTRIBUTION) {
        lv_obj_t *energy_card = ha_energy_distribution_card_create(
            cards_row, &card_config->data.energy_distribution);
        if (!energy_card) {
            ESP_LOGE(TAG, "Failed to create Energy Distribution card");
            goto card_done;
        }
        main_view_register_energy_card(main_view, energy_card,
            card_config->type,
            card_config->data.energy_distribution.collection_key);
        goto card_done;
    }

    lv_obj_t *card = lv_obj_create(cards_row);
    lv_obj_remove_flag(card, LV_OBJ_FLAG_SCROLLABLE);
    lv_obj_set_width(card, LV_PCT(100));
    lv_obj_set_height(card, 54);
    lv_obj_set_style_radius(card, 8, 0);
    lv_obj_set_style_border_width(card, 0, 0);
    lv_obj_set_style_bg_color(card, lv_color_hex(0x242936), 0);
    lv_obj_set_style_bg_opa(card, LV_OPA_COVER, 0);
    lv_obj_set_style_pad_hor(card, 12, 0);
    lv_obj_set_style_pad_ver(card, 8, 0);

    lv_obj_t *name_label = lv_label_create(card);
    ui_i18n_label_set_text(name_label, main_view_card_name(card_config));
    lv_label_set_long_mode(name_label, LV_LABEL_LONG_DOT);
    lv_obj_set_width(name_label, LV_PCT(100));
    lv_obj_align(name_label, LV_ALIGN_LEFT_MID, 0, 0);
    lv_obj_set_style_text_color(name_label, lv_color_hex(0xFFFFFF), 0);
    lv_obj_set_style_text_font(name_label, ha_ui_font_regular(14), 0);

card_done:
    if (main_view->next_card_index >= view->card_count) {
        main_view_finish_cards(main_view);
        return false;
    }
    return true;
}

static void main_view_finish_cards(main_view_t *main_view)
{
    main_view->pending_view = NULL;
    lv_obj_update_layout(main_view->cards_container);
    main_view->cards_content_width = -1;
    main_view->cards_layout_height = 0;
    main_view_apply_card_layout(main_view);
}

static void main_view_apply_card_layout(main_view_t *main_view)
{
    if (!main_view || !main_view->cards_container ||
        main_view->applying_card_layout) {
        return;
    }

    const int32_t cards_width = lv_obj_get_content_width(main_view->cards_container);
    if (cards_width <= 0) {
        return;
    }
    main_view->applying_card_layout = true;
    const bool width_changed = cards_width != main_view->cards_content_width;
    main_view->cards_content_width = cards_width;

    const size_t columns = cards_width >= MAIN_VIEW_CARD_GAP + 2 ? 2 : 1;
    const int32_t column_width = columns == 2
        ? (cards_width - MAIN_VIEW_CARD_GAP) / 2 : cards_width;
    /* Keep each card's natural height and a uniform pixel gap. */
    int32_t column_y[2] = {0, 0};
    int32_t total_height = 0;
    const size_t child_count = lv_obj_get_child_count(main_view->cards_container);

    for (size_t i = 0; i < child_count; i++) {
        lv_obj_t *card = lv_obj_get_child(main_view->cards_container, i);
        const screen_card_config_t *config = main_view->view &&
            i < main_view->view->card_count ? &main_view->view->cards[i] : NULL;
        const bool statistics = config &&
            (config->type == SCREEN_CARD_TYPE_STATISTICS_GRAPH ||
             config->type == SCREEN_CARD_TYPE_ENERGY_USAGE_GRAPH);
        main_view_entity_ref_t *ref = NULL;
        main_view_energy_ref_t *energy_ref = NULL;
        bool date_selection = false;
        for (size_t j = 0; j < main_view->entity_count; j++) {
            if (main_view->entities[j].tile_card == card) {
                ref = &main_view->entities[j];
                break;
            }
            if (main_view->entities[j].energy_card == card) {
                date_selection = true;
            }
        }
        for (size_t j = 0; j < main_view->energy_card_count; j++) {
            if (main_view->energy_cards[j].card == card) {
                energy_ref = &main_view->energy_cards[j];
                break;
            }
        }
        const bool full_width = statistics || energy_ref || !ref ||
                                ref->tile_config->full_width || columns == 1;
        size_t rows = 1;
        int32_t height = MAIN_VIEW_CARD_HEIGHT;
        if (statistics) {
            height = lv_obj_get_height(card);
        } else if (ref) {
            rows += ha_tile_card_get_feature_row_count(card);
            height = (int32_t)(rows * MAIN_VIEW_CARD_HEIGHT +
                               (rows - 1) * MAIN_VIEW_CARD_GAP);
        } else if (energy_ref) {
            height = main_view_energy_natural_height(energy_ref);
            if (height <= 0) height = MAIN_VIEW_CARD_HEIGHT;
        } else if (date_selection) {
            height = HA_ENERGY_DATE_SELECTION_CARD_HEIGHT;
        } else {
            height = 54;
        }
        const int32_t width = full_width ? cards_width : column_width;
        if (width_changed || lv_obj_get_width(card) != width) {
            lv_obj_set_width(card, width);
        }
        if (!statistics && lv_obj_get_height(card) != height) {
            lv_obj_set_height(card, height);
        }

        size_t column = 0;
        int32_t y = column_y[0];
        if (full_width) {
            if (column_y[1] > y) y = column_y[1];
            column_y[0] = y + height + MAIN_VIEW_CARD_GAP;
            column_y[1] = column_y[0];
        } else {
            if (column_y[1] < y) {
                column = 1;
                y = column_y[1];
            }
            column_y[column] = y + height + MAIN_VIEW_CARD_GAP;
        }
        lv_obj_set_pos(card,
                       (int32_t)column * (column_width + MAIN_VIEW_CARD_GAP),
                       y);
        if (y + height > total_height) total_height = y + height;
    }

    /* Extend the scroll content after the last card, not the viewport. */
    const int32_t content_height = total_height +
        (child_count ? MAIN_VIEW_CARD_BOTTOM_PADDING : 0);
    if (width_changed || content_height != main_view->cards_layout_height) {
        main_view->cards_layout_height = content_height;
        lv_obj_set_height(main_view->cards_container, content_height);
    }
    main_view->applying_card_layout = false;
}

static void main_view_cards_size_changed_cb(lv_event_t *event)
{
    main_view_apply_card_layout(lv_event_get_user_data(event));
}

static void main_view_statistics_size_changed_cb(lv_event_t *event)
{
    main_view_apply_card_layout(lv_event_get_user_data(event));
}

static bool main_view_apply_cached_entity(main_view_entity_ref_t *ref,
                                          ha_entity_store_t *store)
{
    if (!ref || !store || !ref->entity_id ||
        (!ref->tile_card && !ref->badge_pill)) {
        return false;
    }

    entity_display_model_t display_model;
    if (entity_display_build(store, ref->entity_id, &display_model) != ESP_OK) {
        return false;
    }

    if (ref->badge_pill) {
        main_view_apply_badge_model(ref, &display_model, store);
    } else {
        main_view_apply_display_model(ref, &display_model);
        ha_entity_snapshot_t snapshot = {0};
        const ha_entity_snapshot_t *snapshot_ptr =
            ha_entity_store_get(store, ref->entity_id, &snapshot) == ESP_OK
                ? &snapshot : NULL;
        main_view_sync_features(ref, store, snapshot_ptr);
    }
    return true;
}

static void main_view_apply_badge_model(main_view_entity_ref_t *ref,
                                        entity_display_model_t *model,
                                        ha_entity_store_t *store)
{
    if (!ref || !ref->badge_pill || !model) {
        return;
    }

    char text[ENTITY_DISPLAY_STATE_TEXT_MAX] = {0};
    badge_display_format(store, ref->entity_id, ref->badge_name,
                          model, text, sizeof(text));
    ha_badge_set_icon(ref->badge_pill, model->icon);

    lv_color_t badge_icon_color = model->icon_color;
    if (!model->unavailable &&
        (main_view_badge_domain_is(ref->entity_id, "sensor") ||
         main_view_badge_domain_is(ref->entity_id, "event") ||
         main_view_badge_domain_is(ref->entity_id, "scene") ||
         main_view_badge_domain_is(ref->entity_id, "button")) &&
        lv_color_eq(badge_icon_color, lv_color_hex(0x44739E))) {
        badge_icon_color = lv_color_hex(0x009AC7);
    }
    ha_badge_set_icon_color(ref->badge_pill, badge_icon_color);

    ha_badge_set_text(ref->badge_pill, text);
    ha_badge_set_unavailable(ref->badge_pill, model->unavailable);
}

static bool main_view_badge_domain_is(const char *entity_id, const char *domain)
{
    const size_t length = strlen(domain);
    return entity_id && strncmp(entity_id, domain, length) == 0 &&
           entity_id[length] == '.';
}

static void main_view_apply_badge_action_config(main_view_entity_ref_t *ref,
                                                const screen_badge_config_t *badge)
{
    if (!ref || !badge) {
        return;
    }

    screen_action_config_t config = {0};
    config.has_tap_action = true;
    if(main_view_badge_domain_is(ref->entity_id, "event"))
    {
        config.tap_action.action = SCREEN_ACTION_MORE_INFO;
        config.has_hold_action = true;
        config.hold_action.action = SCREEN_ACTION_NOTHING;
    }else{
    config.tap_action.action =
        main_view_badge_domain_is(ref->entity_id, "sensor") ||
        main_view_badge_domain_is(ref->entity_id, "binary_sensor")
            ? SCREEN_ACTION_NOTHING : SCREEN_ACTION_TOGGLE;
        config.has_hold_action = true;
        config.hold_action.action = SCREEN_ACTION_MORE_INFO;
    }
    if (badge->data.has_action_config) {
        const screen_action_config_t *override = &badge->data.action_config;
        if (override->has_tap_action) {
            config.tap_action = override->tap_action;
        }
        if (override->has_hold_action) {
            config.hold_action = override->hold_action;
        }
    }

    ref->action_config = config;
    ref->has_action_config = true;
    ref->body_tap_enabled = main_view_action_is_enabled(
        config.has_tap_action, &config.tap_action);
    ref->body_hold_enabled = main_view_action_is_enabled(
        config.has_hold_action, &config.hold_action);
    ref->body_clickable = ref->body_tap_enabled || ref->body_hold_enabled;
}

static void main_view_apply_display_model(main_view_entity_ref_t *ref,
                                          const entity_display_model_t *model)
{
    if (!ref || !ref->tile_card || !model) {
        return;
    }

    lv_obj_t *tile_card = ref->tile_card;
    ha_tile_card_set_title(tile_card, model->title);
    if (model->state_text_type == ENTITY_STATE_TEXT_RELATIVE_TIME &&
        model->state_time > 0) {
        ha_tile_card_set_relative_state_time(tile_card, model->state_time);
    }
    else if (model->state_text_type == ENTITY_STATE_TEXT_ELAPSED_TIME &&
             model->state_time > 0) {
        ha_tile_card_set_elapsed_state_time(tile_card, model->state_time);
    }
    else {
        ha_tile_card_set_state_text(tile_card, model->state_text);
    }
    ha_tile_card_set_icon(tile_card, model->icon);
    ha_tile_card_set_icon_badge(tile_card, model->icon_badge,
                                model->icon_badge_background_color);
    ha_tile_card_set_unavailable(tile_card, model->unavailable);
    ha_tile_card_set_state_icon(tile_card, model->state_icon);
    ha_tile_card_set_state_icon_visible(tile_card, model->show_state_icon);
    ha_tile_card_set_background_color(tile_card, model->background_color);
    ha_tile_card_set_icon_color(tile_card, model->icon_color);
    ha_tile_card_set_icon_circle_background_color(tile_card,
                                                  model->icon_circle_background_color);
    ha_tile_card_set_icon_circle_background_color_light(tile_card,
                                                  model->icon_circle_background_color_light);
    ha_tile_card_set_icon_circle_background_opa(
        tile_card, model->icon_circle_background_opa);
    ha_tile_card_set_title_color(tile_card, model->title_color);
    ha_tile_card_set_icon_click_cb(tile_card,
                                   ref->icon_clickable
                                       ? main_view_tile_icon_click_cb
                                       : NULL,
                                   ref);
    ha_tile_card_set_icon_clickable(tile_card, ref->icon_clickable);
    ha_tile_card_set_body_click_cb(tile_card,
                                   ref->body_tap_enabled
                                       ? main_view_tile_body_click_cb
                                       : NULL,
                                   ref);
    ha_tile_card_set_body_hold_cb(tile_card,
                                  ref->body_hold_enabled
                                      ? main_view_tile_body_hold_cb
                                      : NULL,
                                  ref);
    ha_tile_card_set_body_clickable(tile_card, ref->body_clickable);
}

static void main_view_sync_features(main_view_entity_ref_t *ref,
                                    ha_entity_store_t *store,
                                    const ha_entity_snapshot_t *snapshot)
{
    if (!ref || !ref->tile_card || !ref->tile_config ||
        !ref->feature_instances || ref->tile_config->feature_count == 0) {
        return;
    }
    const char *position = ref->tile_config->features_position
                               ? ref->tile_config->features_position : "bottom";
    const bool inline_features = strcmp(position, "inline") == 0;
    const entity_handler_t *handler = entity_handler_registry_find(ref->entity_id);
    const entity_feature_handler_t *features = handler ? handler->feature_handler : NULL;
    if (!features || !features->supports || !features->create || !features->update) {
        return;
    }
    lv_display_t *display = lv_display_get_default();
    const bool landscape = display &&
        lv_display_get_horizontal_resolution(display) >
        lv_display_get_vertical_resolution(display);
    int32_t below_index = 0;
    for (size_t i = 0; i < ref->tile_config->feature_count; i++) {
        entity_feature_instance_t *instance = &ref->feature_instances[i];
        const screen_feature_config_t *config = &ref->tile_config->features[i];
        const size_t bottom_count = inline_features
            ? ref->tile_config->feature_count - 1 : 0;
        const size_t bottom_index = inline_features && i > 0 ? i - 1 : 0;
        const bool last_odd = bottom_count % 2 != 0 &&
                              bottom_index == bottom_count - 1;
        const bool inline_half = inline_features &&
            (i == 0 || (bottom_count > 1 && !last_odd));
        instance->half_width = inline_half || !ref->tile_config->full_width;
        if (config->type == SCREEN_FEATURE_LIGHT_COLOR_FAVORITES ||
            config->type == SCREEN_FEATURE_COVER_FAVORITE_POSITIONS) {
            bool half_width;
            if (inline_features) {
                if (i == 0) {
                    half_width = true;
                } else {
                    const size_t bottom_count = ref->tile_config->feature_count - 1;
                    const size_t bottom_index = i - 1;
                    const bool last_odd = bottom_count % 2 != 0 &&
                                          bottom_index == bottom_count - 1;
                    half_width = bottom_count > 1 && !last_odd;
                }
            } else {
                half_width = !ref->tile_config->full_width;
            }
            instance->half_width = half_width;
            if (config->type == SCREEN_FEATURE_LIGHT_COLOR_FAVORITES) {
                instance->visible_limit = half_width
                    ? (landscape ? 4 : 3)
                    : (landscape ? 8 : 5);
            } else {
                instance->visible_limit = half_width
                    ? (landscape ? 4 : 3)
                    : (landscape ? 8 : 6);
            }
        }
        const bool supported =
            (!features->supports_config || features->supports_config(config)) &&
            features->supports(store, ref->entity_id, config->type);
        if (!supported) {
            if (instance->host) {
                ha_tile_card_remove_feature_host(ref->tile_card, instance->host);
                instance->host = NULL;
                instance->control = NULL;
            }
            continue;
        }
        if (!instance->host) {
            instance->host = ha_tile_card_add_feature_host(ref->tile_card,
                                                          inline_features && i == 0);
            if (!instance->host) {
                continue;
            }
            if (config->type == SCREEN_FEATURE_TREND_GRAPH) {
                lv_obj_set_height(instance->host, 62);
            }
            instance->entity_id = ref->entity_id;
            instance->config = config;
            if (features->create(instance) != ESP_OK) {
                ha_tile_card_remove_feature_host(ref->tile_card, instance->host);
                instance->host = NULL;
                instance->control = NULL;
                continue;
            }
        }
        if (inline_features && i == 0) {
            lv_obj_move_to_index(instance->host, 2);
        } else {
            lv_obj_move_to_index(instance->host, below_index++);
        }
        features->update(instance, store, snapshot);
    }
    ha_tile_card_update_feature_layout(ref->tile_card, inline_features);
    if (!ref->owner->pending_view) {
        main_view_apply_card_layout(ref->owner);
    }
}

static void main_view_tile_icon_click_cb(lv_obj_t *tile_card, void *user_data)
{
    (void)tile_card;
    main_view_entity_ref_t *ref = user_data;
    if (!main_view_action_suppressed(ref)) {
        main_view_dispatch_action(ref, ENTITY_ACTION_TRIGGER_ICON_TAP);
    }
}

static void main_view_badge_body_click_cb(lv_obj_t *badge_pill, void *user_data)
{
    (void)badge_pill;
    main_view_entity_ref_t *ref = user_data;
    if (!main_view_action_suppressed(ref)) {
        main_view_dispatch_badge_action(ref, ENTITY_ACTION_TRIGGER_TAP);
    }
}

static void main_view_tile_body_click_cb(lv_obj_t *tile_card, void *user_data)
{
    (void)tile_card;
    main_view_entity_ref_t *ref = user_data;
    if (!main_view_action_suppressed(ref)) {
        main_view_dispatch_action(ref, ENTITY_ACTION_TRIGGER_TAP);
    }
}

static void main_view_badge_body_hold_cb(lv_obj_t *badge_pill, void *user_data)
{
    (void)badge_pill;
    main_view_entity_ref_t *ref = user_data;
    if (!main_view_action_suppressed(ref)) {
        main_view_dispatch_badge_action(ref, ENTITY_ACTION_TRIGGER_HOLD);
    }
}

static void main_view_tile_body_hold_cb(lv_obj_t *tile_card, void *user_data)
{
    (void)tile_card;
    main_view_entity_ref_t *ref = user_data;
    if (!main_view_action_suppressed(ref)) {
        main_view_dispatch_action(ref, ENTITY_ACTION_TRIGGER_HOLD);
    }
}

static void main_view_energy_card_body_click_cb(lv_obj_t *card, void *user_data)
{
    (void)card;
    main_view_entity_ref_t *ref = user_data;
    if (!ref || main_view_action_suppressed(ref)) {
        return;
    }

    if (!ref->energy_card || !energy_date_selection_detail_open(ref->energy_card)) {
        ESP_LOGW(TAG, "Failed to open energy date selection detail");
    }
}

static void main_view_energy_card_range_changed_cb(lv_obj_t *card,
                                                    time_t start, time_t end,
                                                    void *user_data)
{
    (void)card;
    main_view_entity_ref_t *ref = user_data;
    if (ref) {
        screen_ui_select_energy_period(ref->collection_key, start, end);
    }
}

static bool main_view_update_ref(main_view_entity_ref_t *ref, const char *name, const char *state)
{
    if (!ref || (!name && !state)) {
        return false;
    }

    if (ref->tile_card || ref->badge_pill) {
        /* Keep the icon, text and colors in sync with the cached entity. */
        ha_entity_store_t *store = app_get_ha_entity_store();
        if (store) {
            return main_view_apply_cached_entity(ref, store);
        }
    }

    if (ref->badge_pill) {
        ha_badge_set_text(ref->badge_pill, state ? state : name);
        return true;
    }

    if (name && ref->name_label) {
        ui_i18n_label_set_text(ref->name_label, name);
    }
    if (state && ref->state_label) {
        ui_i18n_label_set_text(ref->state_label, state);
    }

    return true;
}

static const char *main_view_card_name(const screen_card_config_t *card)
{
    if (!card) {
        return "";
    }

    if (card->type == SCREEN_CARD_TYPE_HEADING) {
        return card->data.heading.heading ? card->data.heading.heading : "";
    }

    if (card->type == SCREEN_CARD_TYPE_TILE) {
        if (card->data.tile.name) {
            return card->data.tile.name;
        }
        return card->data.tile.entity ? card->data.tile.entity : "";
    }

    if (card->type == SCREEN_CARD_TYPE_ENERGY_DATE_SELECTION) {
        return card->data.energy_date_selection.collection_key
                   ? card->data.energy_date_selection.collection_key
                   : "";
    }

    return "";
}

static bool main_view_action_is_enabled(bool has_action,
                                        const screen_action_t *action)
{
    return has_action && action && action->action != SCREEN_ACTION_NOTHING;
}

static void main_view_apply_action_config(main_view_entity_ref_t *ref,
                                          const screen_tile_card_data_t *tile)
{
    if (!ref || !tile) {
        return;
    }

    /* 1. Resolve domain default action configuration for this entity */
    screen_action_config_t effective_config;
    entity_handler_registry_get_default_action_config(ref->entity_id,
                                                      &effective_config);

    /* 2. Override with explicitly configured actions if present */
    if (tile->has_action_config) {
        if (tile->action_config.has_tap_action) {
            effective_config.has_tap_action = true;
            effective_config.tap_action = tile->action_config.tap_action;
        }
        if (tile->action_config.has_hold_action) {
            effective_config.has_hold_action = true;
            effective_config.hold_action = tile->action_config.hold_action;
        }
        if (tile->action_config.has_icon_tap_action) {
            effective_config.has_icon_tap_action = true;
            effective_config.icon_tap_action = tile->action_config.icon_tap_action;
        }
    }

    ref->action_config = effective_config;
    ref->has_action_config = true;
    ref->tile_config = tile;

    const screen_action_config_t *config = &ref->action_config;
    ref->icon_clickable = main_view_action_is_enabled(
        config->has_icon_tap_action,
        &config->icon_tap_action);
    ref->body_tap_enabled = main_view_action_is_enabled(
        config->has_tap_action,
        &config->tap_action);
    ref->body_hold_enabled = main_view_action_is_enabled(
        config->has_hold_action,
        &config->hold_action);
    ref->body_clickable = ref->body_tap_enabled || ref->body_hold_enabled;
}

static void main_view_dispatch_badge_action(main_view_entity_ref_t *ref,
                                            entity_action_trigger_t trigger)
{
    if (!ref || !ref->entity_id || !ref->has_action_config) {
        return;
    }
    const screen_action_t *action = trigger == ENTITY_ACTION_TRIGGER_HOLD
                                        ? &ref->action_config.hold_action
                                        : &ref->action_config.tap_action;
    if (action->action == SCREEN_ACTION_NOTHING) {
        return;
    }
    if (action->action == SCREEN_ACTION_MORE_INFO) {
        main_view_open_more_info_cb(ref->entity_id, ref);
        return;
    }

    /* Cover cards and badges share the domain handler's toggle semantics. */
    if (main_view_badge_domain_is(ref->entity_id, "cover")) {
        main_view_dispatch_action(ref, trigger);
        return;
    }

    const char *domain = NULL;
    const char *service = NULL;
    if (main_view_badge_domain_is(ref->entity_id, "climate")) {
        ha_entity_store_t *store = app_get_ha_entity_store();
        ha_entity_snapshot_t snapshot = {0};
        if (!store || ha_entity_store_get(store, ref->entity_id, &snapshot) != ESP_OK ||
            strcmp(snapshot.state, "unavailable") == 0 ||
            strcmp(snapshot.state, "unknown") == 0) {
            ESP_LOGW(TAG, "Cannot toggle badge %s without an available state",
                     ref->entity_id);
            return;
        }
        domain = "climate";
        service = strcmp(snapshot.state, "off") == 0
                      ? "turn_on" : "turn_off";
    }
    // else if (main_view_badge_domain_is(ref->entity_id, "fan")) {
        // ha_entity_store_t *store = app_get_ha_entity_store();
        // ha_entity_snapshot_t snapshot = {0};
        // if (!store ||
            // ha_entity_store_get(store, ref->entity_id, &snapshot) != ESP_OK ||
            // (strcmp(snapshot.state, "on") != 0 &&
            //  strcmp(snapshot.state, "off") != 0)) {
            // ESP_LOGW(TAG, "Cannot toggle badge %s without an available state",
                    //  ref->entity_id);
            // return;
        // }
        // domain = "fan";
        // service = "toggle";
    // }
    else if (main_view_badge_domain_is(ref->entity_id, "event") ||
               main_view_badge_domain_is(ref->entity_id, "sensor") ||
               main_view_badge_domain_is(ref->entity_id, "binary_sensor")) {
        ESP_LOGW(TAG, "Badge entity %s has no toggle service", ref->entity_id);
        return;
    } else {
        main_view_dispatch_action(ref, trigger);
        return;
    }

    if (!service) {
        ESP_LOGW(TAG, "Cannot toggle badge %s in this state", ref->entity_id);
        return;
    }
    esp_err_t err = app_ha_call_entity_service(domain, service, ref->entity_id);
    if (err != ESP_OK) {
        ESP_LOGW(TAG, "Badge %s.%s for %s failed: %s",
                 domain, service, ref->entity_id, esp_err_to_name(err));
    }
}

static void main_view_dispatch_action(main_view_entity_ref_t *ref,
                                      entity_action_trigger_t trigger)
{
    if (!ref || !ref->entity_id || !ref->has_action_config) {
        return;
    }

    entity_action_context_t context = {
        .entity_id = ref->entity_id,
        .tile_config = ref->tile_config,
        .action_config = &ref->action_config,
        .trigger = trigger,
        .open_more_info = main_view_open_more_info_cb,
        .user_data = ref,
    };

    entity_handler_registry_dispatch_action(&context);
}

static void main_view_open_more_info_cb(const char *entity_id,
                                        void *user_data)
{
    main_view_entity_ref_t *ref = user_data;
    ha_entity_store_t *store = app_get_ha_entity_store();
    if (!ref || !store) {
        ESP_LOGW(TAG, "Cannot open more-info for %s: entity store unavailable",
                 entity_id ? entity_id : "");
        return;
    }
    if (!more_info_screen_open(store, entity_id, ref->tile_config)) {
        ESP_LOGW(TAG, "Failed to open more-info for %s", entity_id);
        return;
    }
}

void main_view_refresh_language(main_view_t *view, ha_entity_store_t *store)
{
    if (!view) return;
    if (store) {
        for (size_t i = 0; i < view->badge_count; ++i)
            main_view_apply_cached_entity(&view->badges[i], store);
    }
    for (size_t i = 0; i < view->entity_count; ++i) {
        main_view_entity_ref_t *ref = &view->entities[i];
        if (ref->energy_card)
            ha_energy_date_selection_card_refresh_date(ref->energy_card);
        else if (store)
            main_view_apply_cached_entity(ref, store);
    }
    if (view->cards_container && view->view) {
        const size_t card_count = lv_obj_get_child_count(view->cards_container);
        for (size_t i = 0; i < view->view->card_count && i < card_count; ++i) {
            if (view->view->cards[i].type == SCREEN_CARD_TYPE_ENERGY_USAGE_GRAPH)
                ha_energy_usage_graph_card_apply_theme(
                    lv_obj_get_child(view->cards_container, i));
            else if (view->view->cards[i].type == SCREEN_CARD_TYPE_STATISTICS_GRAPH)
                ha_statistics_graph_card_refresh_language(
                    lv_obj_get_child(view->cards_container, i));
        }
    }
}

void main_view_refresh_energy_date(main_view_t *view)
{
    if (!view) return;
    for (size_t i = 0; i < view->entity_count; ++i) {
        main_view_entity_ref_t *ref = &view->entities[i];
        if (ref->energy_card)
            ha_energy_date_selection_card_refresh_today(ref->energy_card);
    }
}
