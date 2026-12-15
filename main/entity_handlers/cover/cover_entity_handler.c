#include "cover_entity_handler.h"
#include "cover_feature_handler.h"
#include "cover_favorite_positions_store.h"
#include "ha_ui_font.h"

#include <stdint.h>
#include <stdio.h>
#include <string.h>
#include <time.h>

#include "app.h"
#include "assets/ha_ui_assets.h"
#include "assets/mdi_symbol_def.h"
#include "entity_handlers/ha_datetime_format.h"
#include "esp_log.h"
#include "screen/components/ha_relative_time_label.h"
#include "screen/components/more_info_screen.h"
#include "bsp_lcd.h"
#include "common/ha_control_button_group/ha_control_button_group.h"
#include "screen_theme.h"

static const char *TAG = "cover_entity_handler";

#define COVER_FEATURE_OPEN          (1U << 0)
#define COVER_FEATURE_CLOSE         (1U << 1)
#define COVER_FEATURE_SET_POSITION  (1U << 2)
#define COVER_FEATURE_STOP          (1U << 3)
#define COVER_FEATURE_OPEN_TILT      (1U << 4)
#define COVER_FEATURE_CLOSE_TILT     (1U << 5)
#define COVER_FEATURE_STOP_TILT      (1U << 6)
#define COVER_FEATURE_SET_TILT_POS   (1U << 7)

#define COVER_DETAIL_WIDTH          280
#define COVER_CONTROL_HEIGHT_PORTRAIT 230
#define COVER_CONTROL_HEIGHT_LANDSCAPE 166
#define COVER_BUTTON_WIDTH_PORTRAIT    82
#define COVER_BUTTON_WIDTH_LANDSCAPE   70
#define COVER_BUTTON_HEIGHT_PORTRAIT   70
#define COVER_BUTTON_HEIGHT_LANDSCAPE  50
#define COVER_LANDSCAPE_CONTROL_X      ((LCD_V_RES - COVER_BUTTON_WIDTH_LANDSCAPE) / 2)
#define COVER_LANDSCAPE_MODE_X         305
#define COVER_LANDSCAPE_MODE_Y         34
#define COVER_LANDSCAPE_PRESETS_WIDTH  302
#define COVER_LANDSCAPE_PRESETS_Y      38
#define COVER_BUTTON_RADIUS         20
#define COVER_MODE_WIDTH            104
#define COVER_MODE_HEIGHT           48
#define COVER_PRESET_HEIGHT         40
#define COVER_PRESET_GAP            12
#define COVER_PAGER_GESTURE_RELEASE_POLL_MS 20

#define COVER_BG                    0x010203
#define COVER_CONTROL_BG            0x1F1F1F
#define COVER_CONTROL_PRESSED       0x353535
#define COVER_DISABLED_BG           0x999999
#define COVER_DISABLED_FG           0x666666
#define COVER_POSITION_TRACK        0x999999
#define COVER_POSITION_ACTIVE       0x9065CC
#define COVER_POSITION_WIDTH_PORTRAIT   80
#define COVER_POSITION_WIDTH_LANDSCAPE  COVER_BUTTON_WIDTH_LANDSCAPE
#define COVER_POSITION_HEIGHT_PORTRAIT  COVER_CONTROL_HEIGHT_PORTRAIT
#define COVER_POSITION_HEIGHT_LANDSCAPE COVER_CONTROL_HEIGHT_LANDSCAPE
#define COVER_POSITION_INNER_RADIUS     12
#define COVER_POSITION_KNOB_WIDTH   52
#define COVER_POSITION_KNOB_HEIGHT  4
#define COVER_POSITION_KNOB_MARGIN  10
#define COVER_POSITION_ANIMATION_MS 180
#define COVER_POSITION_MIN_VALUE    ((2 * COVER_POSITION_KNOB_MARGIN) + \
                                     COVER_POSITION_KNOB_HEIGHT)
#define COVER_TOGGLE_TRACK_WIDTH     88
#define COVER_TOGGLE_TRACK_HEIGHT_PORTRAIT  230
#define COVER_TOGGLE_TRACK_HEIGHT_LANDSCAPE 170
#define COVER_TOGGLE_KNOB_WIDTH      76
#define COVER_TOGGLE_KNOB_HEIGHT_PORTRAIT  109
#define COVER_TOGGLE_KNOB_HEIGHT_LANDSCAPE 79
#define COVER_TOGGLE_INSET           6
#define COVER_TOGGLE_RADIUS          20
#define COVER_TOGGLE_OPEN            0x9065CC
#define COVER_TOGGLE_CLOSED          0xA6A6A6
#define COVER_TOGGLE_DISABLED_TRACK  0x242424
#define COVER_TOGGLE_DISABLED_KNOB   0x555555
#define COVER_TOGGLE_TRACK_OPA       51
#define COVER_TOGGLE_PRESSED_OPA     102
#define COVER_TOGGLE_ANIMATION_MS     180
#define COVER_TOGGLE_TOP_Y            COVER_TOGGLE_INSET
#define COVER_TOGGLE_BOTTOM_Y_PORTRAIT       (COVER_TOGGLE_TRACK_HEIGHT_PORTRAIT - \
                                       COVER_TOGGLE_KNOB_HEIGHT_PORTRAIT - \
                                       COVER_TOGGLE_INSET)
#define COVER_TOGGLE_BOTTOM_Y_LANDSCAPE (COVER_TOGGLE_TRACK_HEIGHT_LANDSCAPE - \
                                       COVER_TOGGLE_KNOB_HEIGHT_LANDSCAPE - \
                                       COVER_TOGGLE_INSET)

#define COVER_LIGHT_BG                 0xF4F5F7
#define COVER_LIGHT_TEXT_PRIMARY       0x333333
#define COVER_LIGHT_TEXT_SECONDARY     0x666666
#define COVER_LIGHT_SURFACE            0xFFFFFF
#define COVER_LIGHT_DISABLED           0xBDBDBD
#define COVER_LIGHT_STATE_ACTIVE       0x926BC7
#define COVER_LIGHT_STATE_INACTIVE     0x9E9E9E
#define COVER_LIGHT_MODE_GROUP         0x8B9197
#define COVER_LIGHT_DISABLED_FG        0xBDBDBD
#define COVER_LIGHT_POSITION_DISABLED  0xBDBDBD
#define COVER_LIGHT_DOT_INACTIVE       0xBDBDBD
#define COVER_TILE_ICON_UNAVAILABLE_DARK 0x6F6F6F
#define COVER_TILE_ICON_UNAVAILABLE_LIGHT 0xBDBDBD

static bool s_cover_detail_light_theme;

static bool cover_light_theme(void)
{
    return s_cover_detail_light_theme;
}

static uint32_t cover_theme_color(uint32_t dark_color,
                                  uint32_t light_color)
{
    return cover_light_theme() ? light_color : dark_color;
}

typedef enum {
    COVER_DETAIL_MODE_BUTTONS = 0,
    COVER_DETAIL_MODE_POSITION,
} cover_detail_mode_t;

typedef enum {
    COVER_ACTION_OPEN = 0,
    COVER_ACTION_STOP,
    COVER_ACTION_CLOSE,
} cover_action_t;

typedef struct {
    lv_obj_t *active_bar;
    lv_obj_t *knob;
    lv_obj_t *value_label;
    int32_t visual_value;
    int32_t last_drag_value;
    bool has_last_drag_value;
    int32_t position_height;
    int32_t position_width;
} cover_position_view_t;

static char s_cover_detail_entity_id[HA_ENTITY_STORE_ENTITY_ID_MAX];
static cover_detail_mode_t s_cover_detail_mode = COVER_DETAIL_MODE_BUTTONS;
static lv_obj_t *s_cover_detail_screen;
static bool s_cover_toggle_visual_valid;
static bool s_cover_toggle_visual_on;
static bool s_cover_position_visual_valid;
static int32_t s_cover_position_visual_value;
static bool s_cover_detail_landscape;
static uint8_t s_cover_detail_page;

typedef struct {
    lv_obj_t *pages[2];
    lv_obj_t *dots[2];
    lv_timer_t *gesture_release_timer;
    lv_indev_t *gesture_indev;
    bool gesture_handled;
} cover_pager_t;

static void cover_toggle_set_knob_y(void *object, int32_t y);
static void cover_toggle_animate_knob(lv_obj_t *knob, int32_t target_y);

/* Keep this mapping aligned with Home Assistant's cover entity-component icon
 * resources. HA uses the device-class default for open/unknown/unavailable and
 * only replaces it when the current state has an explicit icon entry. */
typedef struct {
    const char *device_class;
    const char *icon_default;
    const char *icon_closed;
    const char *icon_closing;
    const char *icon_opening;
} cover_tile_icons_t;

static const cover_tile_icons_t COVER_TILE_DEFAULT_ICONS = {
    .icon_default = MDI_SYMBOL_WINDOW_OPEN,
    .icon_closed = MDI_SYMBOL_WINDOW_CLOSED,
    .icon_closing = MDI_SYMBOL_ARROW_DOWN_BOX,
    .icon_opening = MDI_SYMBOL_ARROW_UP_BOX,
};

static const cover_tile_icons_t COVER_TILE_ICONS[] = {
    /* HA Core has no entity_component icon entry for awning. It therefore
     * intentionally falls through to COVER_TILE_DEFAULT_ICONS. */
    {
        .device_class = "blind",
        .icon_default = MDI_SYMBOL_BLINDS_HORIZONTAL,
        .icon_closed = MDI_SYMBOL_BLINDS_HORIZONTAL_CLOSED,
        .icon_closing = MDI_SYMBOL_ARROW_DOWN_BOX,
        .icon_opening = MDI_SYMBOL_ARROW_UP_BOX,
    },
    {
        .device_class = "curtain",
        .icon_default = MDI_SYMBOL_CURTAINS,
        .icon_closed = MDI_SYMBOL_CURTAINS_CLOSED,
        .icon_closing = MDI_SYMBOL_ARROW_COLLAPSE_HORIZONTAL,
        .icon_opening = MDI_SYMBOL_ARROW_SPLIT_VERTICAL,
    },
    {
        .device_class = "damper",
        .icon_default = MDI_SYMBOL_CIRCLE,
        .icon_closed = MDI_SYMBOL_CIRCLE_SLICE_8,
    },
    {
        .device_class = "door",
        .icon_default = MDI_SYMBOL_DOOR_OPEN,
        .icon_closed = MDI_SYMBOL_DOOR_CLOSED,
    },
    {
        .device_class = "garage",
        .icon_default = MDI_SYMBOL_GARAGE_OPEN,
        .icon_closed = MDI_SYMBOL_GARAGE,
        .icon_closing = MDI_SYMBOL_ARROW_DOWN_BOX,
        .icon_opening = MDI_SYMBOL_ARROW_UP_BOX,
    },
    {
        .device_class = "gate",
        .icon_default = MDI_SYMBOL_GATE_OPEN,
        .icon_closed = MDI_SYMBOL_GATE,
        .icon_closing = MDI_SYMBOL_ARROW_RIGHT,
        .icon_opening = MDI_SYMBOL_ARROW_RIGHT,
    },
    {
        .device_class = "shade",
        .icon_default = MDI_SYMBOL_ROLLER_SHADE,
        .icon_closed = MDI_SYMBOL_ROLLER_SHADE_CLOSED,
        .icon_closing = MDI_SYMBOL_ARROW_DOWN_BOX,
        .icon_opening = MDI_SYMBOL_ARROW_UP_BOX,
    },
    {
        .device_class = "shutter",
        .icon_default = MDI_SYMBOL_WINDOW_SHUTTER_OPEN,
        .icon_closed = MDI_SYMBOL_WINDOW_SHUTTER,
        .icon_closing = MDI_SYMBOL_ARROW_DOWN_BOX,
        .icon_opening = MDI_SYMBOL_ARROW_UP_BOX,
    },
    {
        .device_class = "window",
        .icon_default = MDI_SYMBOL_WINDOW_OPEN,
        .icon_closed = MDI_SYMBOL_WINDOW_CLOSED,
        .icon_closing = MDI_SYMBOL_ARROW_DOWN_BOX,
        .icon_opening = MDI_SYMBOL_ARROW_UP_BOX,
    },
};

static const cover_tile_icons_t *cover_find_tile_icons(
    const ha_entity_snapshot_t *snapshot)
{
    if (!snapshot || !snapshot->device_class[0]) {
        return &COVER_TILE_DEFAULT_ICONS;
    }

    for (size_t i = 0;
         i < sizeof(COVER_TILE_ICONS) / sizeof(COVER_TILE_ICONS[0]);
         i++) {
        if (strcmp(snapshot->device_class,
                   COVER_TILE_ICONS[i].device_class) == 0) {
            return &COVER_TILE_ICONS[i];
        }
    }
    return &COVER_TILE_DEFAULT_ICONS;
}

static const char *cover_resolve_state_icon(
    const ha_entity_snapshot_t *snapshot,
    const char *state)
{
    const cover_tile_icons_t *icons = cover_find_tile_icons(snapshot);
    if (strcmp(state, "closed") == 0 && icons->icon_closed) {
        return icons->icon_closed;
    }
    if (strcmp(state, "closing") == 0 && icons->icon_closing) {
        return icons->icon_closing;
    }
    if (strcmp(state, "opening") == 0 && icons->icon_opening) {
        return icons->icon_opening;
    }
    return icons->icon_default;
}

static const char *cover_resolve_tile_icon(
    const ha_entity_snapshot_t *snapshot)
{
    if (!snapshot) {
        return COVER_TILE_DEFAULT_ICONS.icon_default;
    }
    return cover_resolve_state_icon(snapshot, snapshot->state);
}

static bool cover_handle_action(const entity_action_context_t *context)
{
    if (entity_handler_handle_more_info_action(context)) {
        return true;
    }

    if (!context || !context->entity_id || !context->entity_id[0]) {
        return false;
    }

    const screen_action_t *action = entity_handler_get_action(context);
    if (!action || action->action != SCREEN_ACTION_TOGGLE) {
        return false;
    }

    ha_entity_store_t *store = app_get_ha_entity_store();
    ha_entity_snapshot_t snapshot = {0};
    if (!store ||
        ha_entity_store_get(store, context->entity_id, &snapshot) != ESP_OK ||
        strcmp(snapshot.state, "unavailable") == 0 ||
        strcmp(snapshot.state, "unknown") == 0) {
        ESP_LOGW(TAG,
                 "Cannot toggle %s without an available state",
                 context->entity_id);
        return true;
    }

    const char *service = NULL;
    if (strcmp(snapshot.state, "open") == 0 ||
        strcmp(snapshot.state, "opening") == 0) {
        service = "close_cover";
    }
    else if (strcmp(snapshot.state, "closed") == 0) {
        service = "open_cover";
    }

    if (!service) {
        ESP_LOGW(TAG,
                 "Cannot toggle %s in state %s",
                 context->entity_id,
                 snapshot.state);
        return true;
    }

    esp_err_t err = app_ha_call_entity_service("cover",
                                               service,
                                               context->entity_id);
    if (err != ESP_OK) {
        ESP_LOGW(TAG,
                 "cover.%s for %s failed to send: %s",
                 service,
                 context->entity_id,
                 esp_err_to_name(err));
    }
    return true;
}

static uint32_t cover_get_supported_features(
    const entity_more_info_context_t *context)
{
    double value = 0;
    if (!context || !context->store ||
        ha_entity_store_get_attr_number(context->store,
                                        context->snapshot.entity_id,
                                        "supported_features",
                                        &value) != ESP_OK ||
        value < 0) {
        return 0;
    }
    return (uint32_t)value;
}

/* HA treats unknown differently from unavailable for an open/close-only
 * cover: unknown falls back to two explicit buttons, while unavailable makes
 * whichever control is shown inert. The shared entity helper intentionally
 * groups both states for tile rendering, so the detail page needs this narrower
 * predicate. */
static bool cover_snapshot_is_unavailable(
    const ha_entity_snapshot_t *snapshot)
{
    return !snapshot || snapshot->sync_status == HA_ENTITY_SYNC_REMOVED ||
           strcmp(snapshot->state, "unavailable") == 0;
}

static bool cover_get_assumed_state(
    const entity_more_info_context_t *context)
{
    bool assumed_state = false;
    return context && context->store &&
           ha_entity_store_get_attr_bool(context->store,
                                         context->snapshot.entity_id,
                                         "assumed_state",
                                         &assumed_state) == ESP_OK &&
           assumed_state;
}

static bool cover_supports_open_close_only(uint32_t features)
{
    const uint32_t excluded = COVER_FEATURE_STOP |
                              COVER_FEATURE_SET_POSITION |
                              COVER_FEATURE_OPEN_TILT |
                              COVER_FEATURE_CLOSE_TILT |
                              COVER_FEATURE_STOP_TILT |
                              COVER_FEATURE_SET_TILT_POS;
    return (features & (COVER_FEATURE_OPEN | COVER_FEATURE_CLOSE)) ==
               (COVER_FEATURE_OPEN | COVER_FEATURE_CLOSE) &&
           (features & excluded) == 0;
}

static bool cover_get_position(const entity_more_info_context_t *context,
                               int *position_out)
{
    double value = 0;
    if (!context || !context->store || !position_out ||
        ha_entity_store_get_attr_number(context->store,
                                        context->snapshot.entity_id,
                                        "current_position",
                                        &value) != ESP_OK) {
        return false;
    }
    if (value < 0) {
        value = 0;
    }
    else if (value > 100) {
        value = 100;
    }
    *position_out = (int)(value + 0.5);
    return true;
}

static bool cover_is_horizontal(const ha_entity_snapshot_t *snapshot)
{
    if (!snapshot) {
        return false;
    }
    return strcmp(snapshot->device_class, "awning") == 0 ||
           strcmp(snapshot->device_class, "curtain") == 0 ||
           strcmp(snapshot->device_class, "door") == 0 ||
           strcmp(snapshot->device_class, "gate") == 0;
}

static void cover_call_service(const entity_more_info_context_t *context,
                               const char *service,
                               int position)
{
    if (!context || !service || !context->snapshot.entity_id[0]) {
        return;
    }

    cJSON *service_data = NULL;
    if (position >= 0) {
        service_data = cJSON_CreateObject();
        if (!service_data ||
            !cJSON_AddNumberToObject(service_data, "position", position)) {
            cJSON_Delete(service_data);
            ESP_LOGE(TAG, "Unable to allocate cover service data");
            return;
        }
    }

    esp_err_t err = app_ha_call_entity_service_data("cover",
                                                    service,
                                                    context->snapshot.entity_id,
                                                    service_data);
    cJSON_Delete(service_data);
    if (err != ESP_OK) {
        ESP_LOGW(TAG,
                 "cover.%s for %s failed to send: %s",
                 service,
                 context->snapshot.entity_id,
                 esp_err_to_name(err));
    }
    else if (position >= 0) {
        ESP_LOGI(TAG,
                 "cover.%s sent for %s: position=%d",
                 service,
                 context->snapshot.entity_id,
                 position);
    }
    else {
        ESP_LOGI(TAG,
                 "cover.%s sent for %s",
                 service,
                 context->snapshot.entity_id);
    }
}

static void cover_action_event_cb(lv_event_t *event)
{
    const entity_more_info_context_t *context = lv_event_get_user_data(event);
    lv_obj_t *button = lv_event_get_current_target_obj(event);
    if (!context || !button ||
        cover_snapshot_is_unavailable(&context->snapshot)) {
        return;
    }

    const cover_action_t action =
        (cover_action_t)(uintptr_t)lv_obj_get_user_data(button);
    switch (action) {
    case COVER_ACTION_OPEN:
        cover_call_service(context, "open_cover", -1);
        break;
    case COVER_ACTION_STOP:
        cover_call_service(context, "stop_cover", -1);
        break;
    case COVER_ACTION_CLOSE:
        cover_call_service(context, "close_cover", -1);
        break;
    default:
        break;
    }
}

static bool cover_snapshot_is_on(const ha_entity_snapshot_t *snapshot)
{
    return snapshot &&
           (strcmp(snapshot->state, "open") == 0 ||
            strcmp(snapshot->state, "opening") == 0 ||
            strcmp(snapshot->state, "closing") == 0);
}

static void cover_toggle_event_cb(lv_event_t *event)
{
    const entity_more_info_context_t *context = lv_event_get_user_data(event);
    lv_obj_t *track = lv_event_get_current_target_obj(event);
    if (!context || !track ||
        cover_snapshot_is_unavailable(&context->snapshot)) {
        return;
    }

    lv_obj_t *knob = lv_obj_get_user_data(track);
    const bool current_on = s_cover_toggle_visual_valid
                                ? s_cover_toggle_visual_on
                                : cover_snapshot_is_on(&context->snapshot);
    const bool target_on = !current_on;
    int32_t bottom_y = bsp_lcd_is_landscape() ? COVER_TOGGLE_BOTTOM_Y_LANDSCAPE : COVER_TOGGLE_BOTTOM_Y_PORTRAIT;
    cover_toggle_animate_knob(knob,
                             target_on ? COVER_TOGGLE_TOP_Y
                                       : bottom_y);
    s_cover_toggle_visual_valid = true;
    s_cover_toggle_visual_on = target_on;

    cover_call_service(context,
                       target_on ? "open_cover" : "close_cover",
                       -1);
}

static int cover_position_to_slider_value(int position,
                                          int position_height)
{
    if (position < 0) {
        position = 0;
    }
    else if (position > 100) {
        position = 100;
    }

    const int travel = position_height - COVER_POSITION_MIN_VALUE;
    return position_height -
           ((position * travel + 50) / 100);
}

static int cover_slider_value_to_position(const lv_obj_t *slider,
                                          int position_height)
{
    const int travel = position_height - COVER_POSITION_MIN_VALUE;
    int position = ((position_height - lv_slider_get_value(slider)) *
                    100 + (travel / 2)) /
                   travel;
    if (position < 0) {
        return 0;
    }
    if (position > 100) {
        return 100;
    }
    return position;
}

static int cover_position_hint_y_from_visual(int32_t visual_value,
                                            int position_height)
{
    const int control_height = bsp_lcd_is_landscape() ? COVER_CONTROL_HEIGHT_LANDSCAPE : COVER_CONTROL_HEIGHT_PORTRAIT;
    const int slider_top = (control_height - position_height) / 2;
    const int handle_center = visual_value -
                              COVER_POSITION_KNOB_MARGIN -
                              (COVER_POSITION_KNOB_HEIGHT / 2);
    return slider_top + handle_center - 12;
}

static int cover_position_hint_x(int position_width)
{
    if (!bsp_lcd_is_landscape()) {
        return 42;
    }
    /* The landscape hint belongs to the tile page, not the narrow control. */
    const int track_center = COVER_LANDSCAPE_CONTROL_X +
                             COVER_BUTTON_WIDTH_LANDSCAPE / 2;
    return track_center - (position_width / 2) - 58;
}

static void cover_position_set_visual(void *object, int32_t visual_value)
{
    cover_position_view_t *view = object;
    if (!view) {
        return;
    }

    if (visual_value < COVER_POSITION_MIN_VALUE) {
        visual_value = COVER_POSITION_MIN_VALUE;
    }
    else if (visual_value > view->position_height) {
        visual_value = view->position_height;
    }
    view->visual_value = visual_value;

    if (view->active_bar && lv_obj_is_valid(view->active_bar)) {
        lv_obj_set_height(view->active_bar, visual_value);
    }
    if (view->knob && lv_obj_is_valid(view->knob)) {
        lv_obj_set_y(view->knob,
                     visual_value - COVER_POSITION_KNOB_MARGIN -
                         COVER_POSITION_KNOB_HEIGHT);
    }
    if (view->value_label && lv_obj_is_valid(view->value_label)) {
        int32_t hint_y = cover_position_hint_y_from_visual(
            visual_value, view->position_height);
        if (bsp_lcd_is_landscape()) {
            const int32_t max_y = view->position_height -
                                  lv_obj_get_height(view->value_label);
            hint_y = LV_CLAMP(0, hint_y, max_y);
        }
        lv_obj_align(view->value_label,
                     LV_ALIGN_TOP_LEFT,
                     cover_position_hint_x(view->position_width),
                     hint_y);
    }
}

static void cover_position_animate_visual(cover_position_view_t *view,
                                          int32_t target_value)
{
    if (!view) {
        return;
    }

    if (target_value < COVER_POSITION_MIN_VALUE) {
        target_value = COVER_POSITION_MIN_VALUE;
    }
    else if (target_value > view->position_height) {
        target_value = view->position_height;
    }

    lv_anim_delete(view, cover_position_set_visual);
    if (view->visual_value == target_value) {
        cover_position_set_visual(view, target_value);
        return;
    }

    lv_anim_t animation;
    lv_anim_init(&animation);
    lv_anim_set_var(&animation, view);
    lv_anim_set_exec_cb(&animation, cover_position_set_visual);
    lv_anim_set_values(&animation, view->visual_value, target_value);
    lv_anim_set_duration(&animation, COVER_POSITION_ANIMATION_MS);
    lv_anim_set_path_cb(&animation, lv_anim_path_ease_in_out);
    lv_anim_start(&animation);
}

static void cover_position_view_delete_event_cb(lv_event_t *event)
{
    cover_position_view_t *view = lv_event_get_user_data(event);
    if (!view) {
        return;
    }

    lv_anim_delete(view, cover_position_set_visual);
    lv_free(view);
}

static void cover_position_event_cb(lv_event_t *event)
{
    const entity_more_info_context_t *context = lv_event_get_user_data(event);
    lv_obj_t *slider = lv_event_get_current_target_obj(event);
    cover_position_view_t *view = slider ? lv_obj_get_user_data(slider)
                                         : NULL;

    /* LVGL samples the pointer once more while processing RELEASED. A
     * capacitive touch point can drift as the finger leaves the glass, so use
     * the last value observed during PRESSING as the committed position. */
    if (slider && view && view->has_last_drag_value) {
        lv_slider_set_value(slider, view->last_drag_value, LV_ANIM_OFF);
        lv_anim_delete(view, cover_position_set_visual);
        cover_position_set_visual(view, view->last_drag_value);
        s_cover_position_visual_valid = true;
        s_cover_position_visual_value = view->last_drag_value;
        view->has_last_drag_value = false;
    }
    if (view && view->value_label &&
        lv_obj_is_valid(view->value_label)) {
        lv_obj_add_flag(view->value_label, LV_OBJ_FLAG_HIDDEN);
    }
    if (!context || !slider || !view ||
        cover_snapshot_is_unavailable(&context->snapshot)) {
        return;
    }
    const int position = cover_slider_value_to_position(slider,
                                                        view->position_height);
    cover_call_service(context, "set_cover_position", position);
}

static void cover_position_cancel_event_cb(lv_event_t *event)
{
    lv_obj_t *slider = lv_event_get_current_target_obj(event);
    if (!slider) {
        return;
    }

    cover_position_view_t *view = lv_obj_get_user_data(slider);
    if (view && view->value_label && lv_obj_is_valid(view->value_label)) {
        lv_obj_add_flag(view->value_label, LV_OBJ_FLAG_HIDDEN);
    }
    if (view) {
        view->has_last_drag_value = false;
    }
}

static void cover_position_drag_sample_event_cb(lv_event_t *event)
{
    lv_obj_t *slider = lv_event_get_current_target_obj(event);
    cover_position_view_t *view = slider ? lv_obj_get_user_data(slider)
                                         : NULL;
    if (!slider || !view) {
        return;
    }

    if (lv_event_get_code(event) == LV_EVENT_PRESSED) {
        view->has_last_drag_value = false;
    }
    else if (lv_slider_is_dragged(slider)) {
        view->last_drag_value = lv_slider_get_value(slider);
        view->has_last_drag_value = true;
    }
}

static void cover_position_value_event_cb(lv_event_t *event)
{
    lv_obj_t *slider = lv_event_get_current_target_obj(event);
    if (!slider) {
        return;
    }

    /* Pointer coordinates cover the complete LVGL track, but HA reserves the
     * top handle spacing. Clamp that small dead zone so the active segment and
     * handle remain visible at 100%. */
    if (lv_slider_get_value(slider) < COVER_POSITION_MIN_VALUE) {
        lv_slider_set_value(slider,
                            COVER_POSITION_MIN_VALUE,
                            LV_ANIM_OFF);
    }

    cover_position_view_t *view = lv_obj_get_user_data(slider);
    if (!view || !view->value_label ||
        !lv_obj_is_valid(view->value_label)) {
        return;
    }

    lv_obj_remove_flag(view->value_label, LV_OBJ_FLAG_HIDDEN);
    const int position = cover_slider_value_to_position(slider,
                                                        view->position_height);
    char value_text[16];
    snprintf(value_text, sizeof(value_text), "%d%%", position);
    lv_label_set_text(view->value_label, value_text);

    const int32_t visual_value = lv_slider_get_value(slider);
    if (lv_slider_is_dragged(slider)) {
        /* Pointer updates must track the finger directly. Restarting the
         * 180 ms easing animation for every value event makes the handle lag
         * behind continuous touch input. */
        lv_anim_delete(view, cover_position_set_visual);
        cover_position_set_visual(view, visual_value);
    }
    else {
        cover_position_animate_visual(view, visual_value);
    }
    s_cover_position_visual_valid = true;
    s_cover_position_visual_value = visual_value;
}

static void cover_preset_event_cb(lv_event_t *event)
{
    const entity_more_info_context_t *context = lv_event_get_user_data(event);
    lv_obj_t *button = lv_event_get_current_target_obj(event);
    if (!context || !button ||
        cover_snapshot_is_unavailable(&context->snapshot)) {
        return;
    }
    int position = (int)(uintptr_t)lv_obj_get_user_data(button);
    cover_call_service(context, "set_cover_position", position);
}

static void cover_refresh_async(void *user_data)
{
    const entity_more_info_context_t *context = user_data;
    if (context && context->store && context->snapshot.entity_id[0]) {
        more_info_screen_refresh_entity(context->store,
                                        context->snapshot.entity_id);
    }
}

static void cover_mode_event_cb(lv_event_t *event)
{
    const entity_more_info_context_t *context = lv_event_get_user_data(event);
    lv_obj_t *button = lv_event_get_current_target_obj(event);
    if (!context || !button) {
        return;
    }
    cover_detail_mode_t mode =
        (cover_detail_mode_t)(uintptr_t)lv_obj_get_user_data(button);
    if (mode == s_cover_detail_mode) {
        return;
    }
    s_cover_detail_mode = mode;
    lv_async_call(cover_refresh_async, (void *)context);
}

static lv_obj_t *cover_more_info_build_page(
    const entity_more_info_context_t *context)
{
    lv_obj_t *content = lv_obj_create(context->body);
    lv_obj_remove_style_all(content);
    lv_obj_remove_flag(content, LV_OBJ_FLAG_SCROLLABLE);
    lv_obj_set_width(content, bsp_lcd_is_landscape() ? LV_PCT(100)
                                                      : COVER_DETAIL_WIDTH);
    lv_obj_set_flex_grow(content, 1);
    lv_obj_set_layout(content, LV_LAYOUT_FLEX);
    lv_obj_set_flex_flow(content, LV_FLEX_FLOW_COLUMN);
    lv_obj_set_flex_align(content,
                          LV_FLEX_ALIGN_START,
                          LV_FLEX_ALIGN_CENTER,
                          LV_FLEX_ALIGN_CENTER);
    lv_obj_set_style_pad_hor(content, 0, 0);
    lv_obj_set_style_pad_top(content, 4, 0);
    lv_obj_set_style_pad_bottom(content, 8, 0);
    lv_obj_set_style_pad_gap(content, 8, 0);
    return content;
}

static void cover_build_state_block(
    lv_obj_t *parent,
    const entity_more_info_context_t *context)
{
    lv_obj_t *block = lv_obj_create(parent);
    lv_obj_remove_style_all(block);
    lv_obj_remove_flag(block, LV_OBJ_FLAG_SCROLLABLE);
    lv_obj_set_size(block, LV_PCT(100), LV_SIZE_CONTENT);
    lv_obj_set_layout(block, LV_LAYOUT_FLEX);
    lv_obj_set_flex_flow(block, LV_FLEX_FLOW_COLUMN);
    lv_obj_set_flex_align(block,
                          LV_FLEX_ALIGN_START,
                          LV_FLEX_ALIGN_CENTER,
                          LV_FLEX_ALIGN_CENTER);
    lv_obj_set_style_pad_all(block, 0, 0);
    lv_obj_set_style_pad_gap(block, 2, 0);

    char state_text[64] = {0};
    entity_handler_copy_snapshot_state(state_text,
                                       sizeof(state_text),
                                       &context->snapshot);
    int position = 0;
    if (!cover_snapshot_is_unavailable(&context->snapshot) &&
        strcmp(context->snapshot.state, "unknown") != 0 &&
        cover_get_position(context, &position) &&
        position > 0 && position < 100) {
        size_t used = strlen(state_text);
        snprintf(state_text + used,
                 sizeof(state_text) - used,
                 " · %d%%",
                 position);
    }

    lv_obj_t *state = lv_label_create(block);
    lv_label_set_text(state, state_text);
    lv_obj_set_style_text_font(state, ha_ui_font_medium(20), 0);
    lv_obj_set_style_text_color(
        state,
        lv_color_hex(cover_theme_color(0xFFFFFF,
                                       COVER_LIGHT_TEXT_PRIMARY)),
        0);
    lv_obj_set_style_text_align(state, LV_TEXT_ALIGN_CENTER, 0);
    lv_obj_set_size(state,
                    LV_PCT(100),
                    lv_font_get_line_height(ha_ui_font_medium(20)));

    char time_text[48] = {0};
    time_t changed_epoch = 0;
    const bool has_time =
        context->snapshot.last_changed[0] &&
        ha_datetime_format_relative_now(context->snapshot.last_changed,
                                        time_text,
                                        sizeof(time_text)) == ESP_OK &&
        ha_datetime_parse_epoch(context->snapshot.last_changed,
                                &changed_epoch) == ESP_OK;
    lv_obj_t *time_label = lv_label_create(block);
    lv_label_set_text(time_label, has_time ? time_text : "");
    lv_obj_set_style_text_font(time_label, ha_ui_font_regular(16), 0);
    lv_obj_set_style_text_color(
        time_label,
        lv_color_hex(cover_theme_color(0x666666,
                                       COVER_LIGHT_TEXT_SECONDARY)),
        0);
    lv_obj_set_style_text_align(time_label, LV_TEXT_ALIGN_CENTER, 0);
    lv_obj_set_size(time_label,
                    LV_PCT(100),
                    lv_font_get_line_height(ha_ui_font_regular(16)));
    if (has_time) {
        ha_relative_time_label_bind(time_label, changed_epoch);
    }
    else {
        lv_obj_add_flag(time_label, LV_OBJ_FLAG_HIDDEN);
    }
}

static bool cover_action_is_enabled(
    const entity_more_info_context_t *context,
    cover_action_t action)
{
    if (cover_snapshot_is_unavailable(&context->snapshot)) {
        return false;
    }
    if (action == COVER_ACTION_STOP) {
        return true;
    }

    if (cover_get_assumed_state(context)) {
        return true;
    }

    int position = 0;
    const bool has_position = cover_get_position(context, &position);
    if (action == COVER_ACTION_OPEN) {
        return strcmp(context->snapshot.state, "opening") != 0 &&
               !(has_position ? position >= 100
                              : strcmp(context->snapshot.state, "open") == 0);
    }
    return strcmp(context->snapshot.state, "closing") != 0 &&
           !(has_position ? position <= 0
                          : strcmp(context->snapshot.state, "closed") == 0);
}

static void cover_build_action_button(
    lv_obj_t *parent,
    const entity_more_info_context_t *context,
    cover_action_t action,
    const char *icon)
{
    const bool enabled = cover_action_is_enabled(context, action);
    lv_obj_t *button = lv_button_create(parent);
    lv_obj_set_user_data(button, (void *)(uintptr_t)action);
    lv_obj_set_size(button,
                    bsp_lcd_is_landscape() ? COVER_BUTTON_WIDTH_LANDSCAPE : COVER_BUTTON_WIDTH_PORTRAIT,
                    bsp_lcd_is_landscape() ? COVER_BUTTON_HEIGHT_LANDSCAPE : COVER_BUTTON_HEIGHT_PORTRAIT);
    lv_obj_set_style_radius(button, COVER_BUTTON_RADIUS, 0);
    lv_obj_set_style_radius(button,
                            COVER_BUTTON_RADIUS,
                            LV_STATE_PRESSED);
    lv_obj_set_style_transform_width(button, 0, LV_STATE_PRESSED);
    lv_obj_set_style_transform_height(button, 0, LV_STATE_PRESSED);
    lv_obj_set_style_border_width(button, 0, 0);
    lv_obj_set_style_shadow_width(button, 0, 0);
    lv_obj_set_style_bg_color(
        button,
        lv_color_hex(cover_theme_color(COVER_CONTROL_BG,
                                       COVER_LIGHT_DISABLED)),
        0);
    lv_obj_set_style_bg_opa(button,
                            cover_light_theme() ? LV_OPA_20 : LV_OPA_COVER,
                            0);
    lv_obj_set_style_bg_color(button,
                              lv_color_hex(cover_theme_color(
                                  COVER_CONTROL_PRESSED,
                                  COVER_LIGHT_DISABLED)),
                              LV_STATE_PRESSED);
    lv_obj_set_style_bg_opa(button,
                            cover_light_theme() ? LV_OPA_40 : LV_OPA_COVER,
                            LV_STATE_PRESSED);
    lv_obj_set_style_bg_color(button,
                              lv_color_hex(cover_theme_color(
                                  COVER_DISABLED_BG,
                                  COVER_LIGHT_DISABLED)),
                              LV_STATE_DISABLED);
    lv_obj_set_style_bg_opa(button,
                            LV_OPA_20,
                            LV_STATE_DISABLED);
    lv_obj_add_event_cb(button,
                        cover_action_event_cb,
                        LV_EVENT_CLICKED,
                        (void *)context);
    if (!enabled) {
        lv_obj_add_state(button, LV_STATE_DISABLED);
    }

    lv_obj_t *label = lv_label_create(button);
    lv_label_set_text(label, icon);
    lv_obj_set_style_text_font(label, &ha_font_mdi_20, 0);
    lv_obj_set_style_text_color(
        label,
        enabled
            ? lv_color_hex(cover_theme_color(0xFFFFFF,
                                             COVER_LIGHT_TEXT_PRIMARY))
            : lv_color_hex(cover_theme_color(0x8F8F8F,
                                             COVER_LIGHT_DISABLED_FG)),
        0);
    lv_obj_set_style_text_color(label,
                                lv_color_hex(cover_theme_color(
                                    0x8F8F8F,
                                    COVER_LIGHT_DISABLED_FG)),
                                LV_STATE_DISABLED);
    lv_obj_center(label);
    // if (!enabled) {
    //     lv_obj_set_style_text_color(label,
    //                                 lv_color_hex(COVER_DISABLED_FG),
    //                                 0);
    // }
}

static void cover_build_button_control(
    lv_obj_t *parent,
    const entity_more_info_context_t *context,
    uint32_t features)
{
    lv_obj_t *group = lv_obj_create(parent);
    lv_obj_remove_style_all(group);
    lv_obj_remove_flag(group, LV_OBJ_FLAG_SCROLLABLE);
    lv_obj_set_size(group,
                    bsp_lcd_is_landscape() ? COVER_BUTTON_WIDTH_LANDSCAPE : COVER_BUTTON_WIDTH_PORTRAIT,
                    bsp_lcd_is_landscape() ? COVER_CONTROL_HEIGHT_LANDSCAPE : COVER_CONTROL_HEIGHT_PORTRAIT);
    lv_obj_set_layout(group, LV_LAYOUT_FLEX);
    lv_obj_set_flex_flow(group, LV_FLEX_FLOW_COLUMN);
    lv_obj_set_flex_align(group,
                          LV_FLEX_ALIGN_CENTER,
                          LV_FLEX_ALIGN_CENTER,
                          LV_FLEX_ALIGN_CENTER);
    lv_obj_set_style_pad_all(group, 0, 0);
    lv_obj_set_style_pad_gap(group, bsp_lcd_is_landscape() ? 8 : 10, 0);

    const bool horizontal = cover_is_horizontal(&context->snapshot);
    if (features & COVER_FEATURE_OPEN) {
        cover_build_action_button(group,
                                  context,
                                  COVER_ACTION_OPEN,
                                  horizontal ? MDI_SYMBOL_ARROW_EXPAND_HORIZONTAL
                                             : MDI_SYMBOL_ARROW_UP);
    }
    if (features & COVER_FEATURE_STOP) {
        cover_build_action_button(group,
                                  context,
                                  COVER_ACTION_STOP,
                                  MDI_SYMBOL_STOP);
    }
    if (features & COVER_FEATURE_CLOSE) {
        cover_build_action_button(group,
                                  context,
                                  COVER_ACTION_CLOSE,
                                  horizontal ? MDI_SYMBOL_ARROW_COLLAPSE_HORIZONTAL
                                             : MDI_SYMBOL_ARROW_DOWN);
    }
}

/* Home Assistant uses a reversed vertical switch when OPEN and CLOSE are the
 * only supported Cover features. Open/opening/closing park the knob at the top;
 * closed parks it at the bottom. Its web component updates checked immediately
 * and transitions the knob for 180 ms; Entity Store updates remain authoritative
 * and also animate when the state was changed by another client. */
static void cover_toggle_set_knob_y(void *object, int32_t y)
{
    lv_obj_t *knob = object;
    if (knob && lv_obj_is_valid(knob)) {
        lv_obj_set_y(knob, y);
    }
}

static void cover_toggle_animate_knob(lv_obj_t *knob, int32_t target_y)
{
    if (!knob || !lv_obj_is_valid(knob)) {
        return;
    }

    const int32_t current_y = lv_obj_get_y(knob);
    if (current_y == target_y) {
        return;
    }

    lv_anim_delete(knob, cover_toggle_set_knob_y);
    lv_anim_t animation;
    lv_anim_init(&animation);
    lv_anim_set_var(&animation, knob);
    lv_anim_set_exec_cb(&animation, cover_toggle_set_knob_y);
    lv_anim_set_values(&animation, current_y, target_y);
    lv_anim_set_duration(&animation, COVER_TOGGLE_ANIMATION_MS);
    lv_anim_set_path_cb(&animation, lv_anim_path_ease_in_out);
    lv_anim_start(&animation);
}

static void cover_build_open_close_toggle(
    lv_obj_t *parent,
    const entity_more_info_context_t *context)
{
    const bool unavailable = cover_snapshot_is_unavailable(&context->snapshot);
    const bool is_on = cover_snapshot_is_on(&context->snapshot);
    const bool animate = !unavailable && s_cover_toggle_visual_valid &&
                         s_cover_toggle_visual_on != is_on;
    const bool initial_on = animate ? s_cover_toggle_visual_on : is_on;
    if (bsp_lcd_is_landscape()) {
        const int32_t initial_y = initial_on ? COVER_TOGGLE_TOP_Y
                                         : COVER_TOGGLE_BOTTOM_Y_LANDSCAPE;
        const int32_t target_y = is_on ? COVER_TOGGLE_TOP_Y
                                        : COVER_TOGGLE_BOTTOM_Y_LANDSCAPE;
        const uint32_t state_color =
            is_on
                ? cover_theme_color(COVER_TOGGLE_OPEN,
                                    COVER_LIGHT_STATE_ACTIVE)
                : cover_theme_color(COVER_TOGGLE_CLOSED,
                                    COVER_LIGHT_STATE_INACTIVE);
        lv_obj_t *track = lv_obj_create(parent);
        lv_obj_remove_style_all(track);
        lv_obj_remove_flag(track, LV_OBJ_FLAG_SCROLLABLE);
        lv_obj_set_size(track,
                        COVER_TOGGLE_TRACK_WIDTH,
                        COVER_TOGGLE_TRACK_HEIGHT_LANDSCAPE);
        lv_obj_set_style_radius(track, COVER_TOGGLE_RADIUS, 0);
        lv_obj_set_style_border_width(track, 0, 0);
        lv_obj_set_style_pad_all(track, 0, 0);
        lv_obj_set_style_bg_color(track,
                                lv_color_hex(unavailable
                                                ? cover_theme_color(
                                                      COVER_TOGGLE_DISABLED_TRACK,
                                                      COVER_LIGHT_STATE_INACTIVE)
                                                : state_color),
                                0);
        lv_obj_set_style_bg_opa(track,
                                unavailable && cover_light_theme()
                                    ? LV_OPA_20
                                    : unavailable ? LV_OPA_COVER
                                            : COVER_TOGGLE_TRACK_OPA,
                                0);
        if (unavailable && cover_light_theme()) {
            lv_obj_set_style_opa(track, LV_OPA_50, 0);
        }
        lv_obj_set_style_bg_opa(track,
                                unavailable ? LV_OPA_COVER
                                            : COVER_TOGGLE_PRESSED_OPA,
                                LV_STATE_PRESSED);
        if (unavailable) {
        lv_obj_remove_flag(track, LV_OBJ_FLAG_CLICKABLE);
        lv_obj_add_state(track, LV_STATE_DISABLED);
        }else {
            lv_obj_add_flag(track, LV_OBJ_FLAG_CLICKABLE);
            lv_obj_add_event_cb(track,
                                cover_toggle_event_cb,
                                LV_EVENT_CLICKED,
                                (void *)context);
        }
        lv_obj_t *knob = lv_obj_create(track);
        lv_obj_remove_style_all(knob);
        lv_obj_remove_flag(knob, LV_OBJ_FLAG_SCROLLABLE | LV_OBJ_FLAG_CLICKABLE);
        lv_obj_set_size(knob,
                        COVER_TOGGLE_KNOB_WIDTH,
                        COVER_TOGGLE_KNOB_HEIGHT_LANDSCAPE);
        lv_obj_set_style_radius(knob, COVER_TOGGLE_RADIUS, 0);
        lv_obj_set_style_border_width(knob, 0, 0);
        lv_obj_set_style_bg_color(knob,
                                lv_color_hex(unavailable
                                                ? cover_theme_color(
                                                      COVER_TOGGLE_DISABLED_KNOB,
                                                      COVER_LIGHT_STATE_INACTIVE)
                                                : state_color),
                                0);
        lv_obj_set_style_bg_opa(knob, LV_OPA_COVER, 0);
        lv_obj_set_pos(knob, COVER_TOGGLE_INSET, initial_y);
        lv_obj_set_user_data(track, knob);
        const cover_tile_icons_t *icons = cover_find_tile_icons(&context->snapshot);
        const char *icon = is_on || !icons->icon_closed
                            ? icons->icon_default
                            : icons->icon_closed;
        lv_obj_t *icon_label = lv_label_create(knob);
        lv_label_set_text(icon_label, icon);
        lv_obj_set_style_text_font(icon_label, &ha_font_mdi_20, 0);
        lv_obj_set_style_text_color(icon_label,
                                    lv_color_hex(
                                        unavailable
                                            ? cover_theme_color(
                                                  0x999999,
                                                  0xFFFFFF)
                                            : 0xFFFFFF),
                                    0);
        lv_obj_center(icon_label);

        if (animate) {
            lv_obj_update_layout(track);
            cover_toggle_animate_knob(knob, target_y);
        }

        s_cover_toggle_visual_valid = !unavailable;
        s_cover_toggle_visual_on = is_on;
    }else {
        /* 竖屏布局 */
        const int32_t initial_y = initial_on ? COVER_TOGGLE_TOP_Y
                                         : COVER_TOGGLE_BOTTOM_Y_PORTRAIT;
        const int32_t target_y = is_on ? COVER_TOGGLE_TOP_Y
                                        : COVER_TOGGLE_BOTTOM_Y_PORTRAIT;
        const uint32_t state_color =
            is_on
                ? cover_theme_color(COVER_TOGGLE_OPEN,
                                    COVER_LIGHT_STATE_ACTIVE)
                : cover_theme_color(COVER_TOGGLE_CLOSED,
                                    COVER_LIGHT_STATE_INACTIVE);
        lv_obj_t *track = lv_obj_create(parent);
        lv_obj_remove_style_all(track);
        lv_obj_remove_flag(track, LV_OBJ_FLAG_SCROLLABLE);
        lv_obj_set_size(track,
                        COVER_TOGGLE_TRACK_WIDTH,
                        COVER_TOGGLE_TRACK_HEIGHT_PORTRAIT);
        lv_obj_set_style_radius(track, COVER_TOGGLE_RADIUS, 0);
        lv_obj_set_style_border_width(track, 0, 0);
        lv_obj_set_style_pad_all(track, 0, 0);
        lv_obj_set_style_bg_color(track,
                                lv_color_hex(unavailable
                                                ? cover_theme_color(
                                                      COVER_TOGGLE_DISABLED_TRACK,
                                                      COVER_LIGHT_STATE_INACTIVE)
                                                : state_color),
                                0);
        lv_obj_set_style_bg_opa(track,
                                unavailable && cover_light_theme()
                                    ? LV_OPA_20
                                    : unavailable ? LV_OPA_COVER
                                            : COVER_TOGGLE_TRACK_OPA,
                                0);
        if (unavailable && cover_light_theme()) {
            lv_obj_set_style_opa(track, LV_OPA_50, 0);
        }
        lv_obj_set_style_bg_opa(track,
                                unavailable ? LV_OPA_COVER
                                            : COVER_TOGGLE_PRESSED_OPA,
                                LV_STATE_PRESSED);
        if (unavailable) {
        lv_obj_remove_flag(track, LV_OBJ_FLAG_CLICKABLE);
        lv_obj_add_state(track, LV_STATE_DISABLED);
        }else {
        lv_obj_add_flag(track, LV_OBJ_FLAG_CLICKABLE);
        lv_obj_add_event_cb(track,
                            cover_toggle_event_cb,
                            LV_EVENT_CLICKED,
                            (void *)context);
        }
        lv_obj_t *knob = lv_obj_create(track);
        lv_obj_remove_style_all(knob);
        lv_obj_remove_flag(knob, LV_OBJ_FLAG_SCROLLABLE | LV_OBJ_FLAG_CLICKABLE);
        lv_obj_set_size(knob,
                        COVER_TOGGLE_KNOB_WIDTH,
                        COVER_TOGGLE_KNOB_HEIGHT_PORTRAIT);
        lv_obj_set_style_radius(knob, COVER_TOGGLE_RADIUS, 0);
        lv_obj_set_style_border_width(knob, 0, 0);
        lv_obj_set_style_bg_color(knob,
                                lv_color_hex(unavailable
                                                ? cover_theme_color(
                                                      COVER_TOGGLE_DISABLED_KNOB,
                                                      COVER_LIGHT_STATE_INACTIVE)
                                                : state_color),
                                0);
        lv_obj_set_style_bg_opa(knob, LV_OPA_COVER, 0);
        lv_obj_set_pos(knob, COVER_TOGGLE_INSET, initial_y);
        lv_obj_set_user_data(track, knob);
        const cover_tile_icons_t *icons = cover_find_tile_icons(&context->snapshot);
        const char *icon = is_on || !icons->icon_closed
                            ? icons->icon_default
                            : icons->icon_closed;
        lv_obj_t *icon_label = lv_label_create(knob);
        lv_label_set_text(icon_label, icon);
        lv_obj_set_style_text_font(icon_label, &ha_font_mdi_20, 0);
        lv_obj_set_style_text_color(icon_label,
                                    lv_color_hex(
                                        unavailable
                                            ? cover_theme_color(
                                                  0x999999,
                                                  0xFFFFFF)
                                            : 0xFFFFFF),
                                    0);
        lv_obj_center(icon_label);

        if (animate) {
            lv_obj_update_layout(track);
            cover_toggle_animate_knob(knob, target_y);
        }

        s_cover_toggle_visual_valid = !unavailable;
        s_cover_toggle_visual_on = is_on;
    }
}

static void cover_build_position_control(
    lv_obj_t *parent,
    const entity_more_info_context_t *context)
{
    const bool unavailable = cover_snapshot_is_unavailable(
        &context->snapshot);
    int position = 0;
    cover_get_position(context, &position);

    lv_obj_t *control = lv_obj_create(parent);
    lv_obj_remove_style_all(control);
    lv_obj_remove_flag(control, LV_OBJ_FLAG_SCROLLABLE);
    lv_obj_add_flag(control, LV_OBJ_FLAG_OVERFLOW_VISIBLE);
    const bool landscape = bsp_lcd_is_landscape();
    const int position_height = landscape ? COVER_POSITION_HEIGHT_LANDSCAPE
                                          : COVER_POSITION_HEIGHT_PORTRAIT;
    const int position_width = landscape ? COVER_POSITION_WIDTH_LANDSCAPE
                                         : COVER_POSITION_WIDTH_PORTRAIT;
    lv_obj_set_size(control, LV_PCT(100), position_height);

    cover_position_view_t *view = lv_malloc(sizeof(*view));
    if (!view) {
        ESP_LOGE(TAG, "Failed to allocate cover position view");
        lv_obj_delete(control);
        return;
    }
    memset(view, 0, sizeof(*view));
    view->position_height = position_height;
    view->position_width = position_width;
    lv_obj_add_event_cb(control,
                        cover_position_view_delete_event_cb,
                        LV_EVENT_DELETE,
                        view);

    const int32_t target_visual = cover_position_to_slider_value(position,
                                                                 position_height);
    const bool animate_from_previous = !unavailable &&
                                       s_cover_position_visual_valid &&
                                       s_cover_position_visual_value !=
                                           target_visual;
    const int32_t initial_visual = animate_from_previous
                                       ? s_cover_position_visual_value
                                       : target_visual;

    /* These ordinary objects render the control without LVGL's bar masking.
     * Keeping the actual slider transparent avoids the large ARGB8888 layer
     * otherwise created when inner and outer radii are different. */
    lv_obj_t *track = lv_obj_create(control);
    lv_obj_remove_style_all(track);
    lv_obj_remove_flag(track,
                       LV_OBJ_FLAG_SCROLLABLE | LV_OBJ_FLAG_CLICKABLE);
    lv_obj_set_size(track, position_width, position_height);
    lv_obj_align(track, LV_ALIGN_CENTER, 0, 0);
    lv_obj_set_style_radius(track, 20, 0);
    /* Clip only the small top/bottom corner strips to the 20 px outer radius.
     * This preserves the track outline when the 12 px active bar is full,
     * without recreating the former full-height ARGB8888 layer. */
    lv_obj_set_style_clip_corner(track, true, 0);
    lv_obj_set_style_bg_color(track,
                              lv_color_hex(cover_theme_color(
                                  COVER_POSITION_TRACK,
                                  unavailable
                                      ? COVER_LIGHT_POSITION_DISABLED
                                      : COVER_LIGHT_STATE_ACTIVE)),
                              0);
    lv_obj_set_style_bg_opa(track, LV_OPA_20, 0);

    view->active_bar = lv_obj_create(track);
    lv_obj_remove_style_all(view->active_bar);
    lv_obj_remove_flag(view->active_bar,
                       LV_OBJ_FLAG_SCROLLABLE | LV_OBJ_FLAG_CLICKABLE);
    lv_obj_set_pos(view->active_bar, 0, 0);
    lv_obj_set_width(view->active_bar, LV_PCT(100));
    lv_obj_set_style_radius(view->active_bar,
                            COVER_POSITION_INNER_RADIUS,
                            0);
    lv_obj_set_style_bg_color(
        view->active_bar,
        lv_color_hex(
            unavailable
                ? cover_theme_color(0x404040,
                                    COVER_LIGHT_POSITION_DISABLED)
                : cover_theme_color(COVER_POSITION_ACTIVE,
                                    COVER_LIGHT_STATE_ACTIVE)),
        0);
    lv_obj_set_style_bg_opa(view->active_bar, LV_OPA_COVER, 0);

    view->knob = lv_obj_create(track);
    lv_obj_remove_style_all(view->knob);
    lv_obj_remove_flag(view->knob,
                       LV_OBJ_FLAG_SCROLLABLE | LV_OBJ_FLAG_CLICKABLE);
    lv_obj_set_size(view->knob,
                    COVER_POSITION_KNOB_WIDTH,
                    COVER_POSITION_KNOB_HEIGHT);
    lv_obj_set_x(view->knob,
                 (position_width - COVER_POSITION_KNOB_WIDTH) / 2);
    lv_obj_set_style_radius(view->knob, 2, 0);
    lv_obj_set_style_bg_color(view->knob,
                              lv_color_hex(0xFFFFFF),
                              0);
    lv_obj_set_style_bg_opa(view->knob, LV_OPA_COVER, 0);

    char value_text[16];
    snprintf(value_text, sizeof(value_text), "%d%%", position);
    /* A negative x inside the 70 px control is clipped during redraw. Keep
     * the landscape hint inside the full-width tile page instead. */
    lv_obj_t *hint_parent = landscape ? lv_obj_get_parent(parent) : control;
    lv_obj_t *value_label = lv_label_create(hint_parent);
    lv_label_set_text(value_label, value_text);
    lv_obj_set_style_text_font(value_label, ha_ui_font_regular(16), 0);
    lv_obj_set_style_text_color(value_label,
                                lv_color_hex(
                                    unavailable
                                        ? cover_theme_color(
                                              COVER_DISABLED_FG,
                                              COVER_LIGHT_DISABLED_FG)
                                        : cover_theme_color(
                                              0xDADADA,
                                              COVER_LIGHT_TEXT_PRIMARY)),
                                0);
    lv_obj_set_style_bg_color(
        value_label,
        lv_color_hex(cover_theme_color(0x252525,
                                       COVER_LIGHT_SURFACE)),
        0);
    lv_obj_set_style_bg_opa(value_label, LV_OPA_COVER, 0);
    lv_obj_set_style_radius(value_label, 8, 0);
    lv_obj_set_style_pad_hor(value_label, 6, 0);
    lv_obj_set_style_pad_ver(value_label, 3, 0);
    lv_obj_update_layout(value_label);
    lv_obj_add_flag(value_label, LV_OBJ_FLAG_HIDDEN);
    view->value_label = value_label;
    view->visual_value = initial_visual;
    cover_position_set_visual(view, initial_visual);

    lv_obj_t *slider = lv_slider_create(control);
    lv_obj_remove_style_all(slider);
    lv_obj_set_size(slider, position_width, position_height);
    lv_obj_align(slider, LV_ALIGN_CENTER, 0, 0);
    lv_obj_add_flag(slider, LV_OBJ_FLAG_CLICKABLE);
    lv_obj_remove_flag(slider, LV_OBJ_FLAG_SCROLLABLE);
    lv_slider_set_orientation(slider, LV_SLIDER_ORIENTATION_VERTICAL);
    lv_slider_set_range(slider, position_height, 0);
    lv_slider_set_value(slider, target_visual, LV_ANIM_OFF);
    /* Explicit transparent styles also keep all slider parts at radius zero,
     * preventing LVGL from creating a masked intermediate layer. */
    lv_obj_set_style_radius(slider, 0, LV_PART_MAIN);
    lv_obj_set_style_radius(slider, 0, LV_PART_INDICATOR);
    lv_obj_set_style_bg_opa(slider, LV_OPA_TRANSP, LV_PART_MAIN);
    lv_obj_set_style_bg_opa(slider, LV_OPA_TRANSP, LV_PART_INDICATOR);
    lv_obj_set_style_bg_opa(slider, LV_OPA_TRANSP, LV_PART_KNOB);
    if (unavailable) {
        lv_obj_add_state(slider, LV_STATE_DISABLED);
    }

    lv_obj_set_user_data(slider, view);
    lv_obj_add_event_cb(slider,
                        cover_position_drag_sample_event_cb,
                        LV_EVENT_PRESSED,
                        NULL);
    lv_obj_add_event_cb(slider,
                        cover_position_drag_sample_event_cb,
                        LV_EVENT_PRESSING,
                        NULL);
    lv_obj_add_event_cb(slider,
                        cover_position_value_event_cb,
                        LV_EVENT_VALUE_CHANGED,
                        NULL);
    lv_obj_add_event_cb(slider,
                        cover_position_event_cb,
                        LV_EVENT_RELEASED,
                        (void *)context);
    lv_obj_add_event_cb(slider,
                        cover_position_cancel_event_cb,
                        LV_EVENT_PRESS_LOST,
                        NULL);

    if (animate_from_previous) {
        cover_position_animate_visual(view, target_visual);
    }
    s_cover_position_visual_valid = !unavailable;
    s_cover_position_visual_value = target_visual;
}

static lv_obj_t *cover_build_mode_button(
    lv_obj_t *parent,
    const entity_more_info_context_t *context,
    cover_detail_mode_t mode,
    const char *icon)
{
    const bool selected = s_cover_detail_mode == mode;
    const bool light = cover_light_theme();
    const uint32_t background_color =
        light ? (selected ? COVER_LIGHT_TEXT_PRIMARY
                          : COVER_LIGHT_MODE_GROUP)
              : (selected ? 0xFFFFFF : COVER_CONTROL_BG);
    const lv_opa_t background_opa =
        light ? (selected ? LV_OPA_COVER : LV_OPA_TRANSP)
              : LV_OPA_COVER;
    const lv_opa_t pressed_opa =
        light ? (selected ? LV_OPA_COVER : LV_OPA_10)
              : LV_OPA_COVER;
    lv_obj_t *button = lv_button_create(parent);
    lv_obj_set_user_data(button, (void *)(uintptr_t)mode);
    lv_obj_set_size(button, 48, 48);
    lv_obj_set_style_radius(button, LV_RADIUS_CIRCLE, 0);
    lv_obj_set_style_border_width(button, 0, 0);
    lv_obj_set_style_shadow_width(button, 0, 0);
    lv_obj_set_style_bg_color(button,
                              lv_color_hex(background_color),
                              0);
    lv_obj_set_style_bg_opa(button, background_opa, 0);
    lv_obj_set_style_bg_color(button,
                              lv_color_hex(cover_theme_color(
                                  COVER_CONTROL_PRESSED,
                                  COVER_LIGHT_TEXT_PRIMARY)),
                              LV_STATE_PRESSED);
    lv_obj_set_style_bg_opa(button, pressed_opa, LV_STATE_PRESSED);
    lv_obj_add_event_cb(button,
                        cover_mode_event_cb,
                        LV_EVENT_CLICKED,
                        (void *)context);

    lv_obj_t *label = lv_label_create(button);
    lv_label_set_text(label, icon);
    lv_obj_set_style_text_font(label, &ha_font_mdi_20, 0);
    lv_obj_set_style_text_color(label,
                                lv_color_hex(
                                    selected
                                        ? cover_theme_color(
                                              0x202020,
                                              COVER_LIGHT_BG)
                                        : cover_theme_color(
                                              0xC8C8C8,
                                              COVER_LIGHT_TEXT_PRIMARY)),
                                0);
    lv_obj_center(label);
    return button;
}

static void cover_build_mode_switch(
    lv_obj_t *parent,
    const entity_more_info_context_t *context)
{
    const bool landscape = bsp_lcd_is_landscape();
    lv_obj_t *group = lv_obj_create(parent);
    lv_obj_remove_style_all(group);
    lv_obj_remove_flag(group, LV_OBJ_FLAG_SCROLLABLE);
    lv_obj_set_size(group,
                    landscape ? COVER_MODE_HEIGHT : COVER_MODE_WIDTH,
                    landscape ? 2 * COVER_MODE_HEIGHT + 2 : COVER_MODE_HEIGHT);
    lv_obj_set_style_radius(group, COVER_MODE_HEIGHT / 2, 0);
    lv_obj_set_style_bg_color(
        group,
        lv_color_hex(cover_theme_color(COVER_CONTROL_BG,
                                       COVER_LIGHT_MODE_GROUP)),
        0);
    lv_obj_set_style_bg_opa(group,
                            cover_light_theme() ? LV_OPA_10 : LV_OPA_COVER,
                            0);
    lv_obj_set_layout(group, LV_LAYOUT_FLEX);
    lv_obj_set_flex_flow(group,
                         landscape ? LV_FLEX_FLOW_COLUMN : LV_FLEX_FLOW_ROW);
    lv_obj_set_flex_align(group,
                          LV_FLEX_ALIGN_CENTER,
                          LV_FLEX_ALIGN_CENTER,
                          LV_FLEX_ALIGN_CENTER);
    lv_obj_set_style_pad_all(group, 0, 0);
    lv_obj_set_style_pad_gap(group, landscape ? 2 : 4, 0);
    if (landscape) {
        lv_obj_set_pos(group, COVER_LANDSCAPE_MODE_X,
                       COVER_LANDSCAPE_MODE_Y);
    }
    cover_build_mode_button(group,
                            context,
                            COVER_DETAIL_MODE_POSITION,
                            MDI_SYMBOL_MENU);
    cover_build_mode_button(group,
                            context,
                            COVER_DETAIL_MODE_BUTTONS,
                            MDI_SYMBOL_SWAP_VERTICAL);
}

static void cover_build_presets(
    lv_obj_t *parent,
    const entity_more_info_context_t *context)
{
    uint8_t positions[COVER_FAVORITE_POSITION_MAX];
    size_t count = cover_favorite_positions_store_resolve(
                       context->snapshot.entity_id,
                       positions,
                       COVER_FAVORITE_POSITION_MAX);
    /* The detail page renders at most the first four favorite positions. */
    if (count > 4) {
        count = 4;
    }
    if (count == 0) {
        return;
    }

    const bool unavailable = cover_snapshot_is_unavailable(
        &context->snapshot);
    int current_position = -1;
    cover_get_position(context, &current_position);

    lv_obj_t *row = lv_obj_create(parent);
    lv_obj_remove_style_all(row);
    lv_obj_remove_flag(row, LV_OBJ_FLAG_SCROLLABLE);
    if (bsp_lcd_is_landscape()) {
        lv_obj_set_size(row, COVER_LANDSCAPE_PRESETS_WIDTH,
                        COVER_PRESET_HEIGHT);
        lv_obj_align(row,
                     LV_ALIGN_TOP_MID,
                     0,
                     COVER_LANDSCAPE_PRESETS_Y);
    }
    else {
        lv_obj_set_size(row, LV_PCT(100), COVER_PRESET_HEIGHT);
    }
    lv_obj_set_layout(row, LV_LAYOUT_FLEX);
    lv_obj_set_flex_flow(row, LV_FLEX_FLOW_ROW);
    lv_obj_set_flex_align(row,
                          count == 4 ? LV_FLEX_ALIGN_SPACE_BETWEEN
                                     : LV_FLEX_ALIGN_CENTER,
                          LV_FLEX_ALIGN_CENTER,
                          LV_FLEX_ALIGN_CENTER);
    lv_obj_set_style_pad_all(row, 0, 0);
    if (count < 4) {
        lv_obj_set_style_pad_gap(row, COVER_PRESET_GAP, 0);
    }

    for (size_t i = 0; i < count; i++) {
        const bool selected = !unavailable && current_position == positions[i];
        const bool light = cover_light_theme();
        const uint32_t background_color =
            light ? (selected ? COVER_LIGHT_STATE_ACTIVE
                              : COVER_LIGHT_DISABLED)
                  : (selected ? 0xFFFFFF : COVER_CONTROL_BG);
        const uint32_t pressed_color =
            light ? (selected ? COVER_LIGHT_STATE_ACTIVE
                              : COVER_LIGHT_DISABLED)
                  : COVER_CONTROL_PRESSED;
        const uint32_t label_color =
            unavailable
                ? cover_theme_color(COVER_DISABLED_FG,
                                    COVER_LIGHT_DISABLED_FG)
                : light ? COVER_LIGHT_TEXT_PRIMARY
                        : (selected ? 0x202020 : 0xDADADA);
        lv_obj_t *button = lv_button_create(row);
        lv_obj_set_user_data(button, (void *)(uintptr_t)positions[i]);
        lv_obj_set_size(button, 62, COVER_PRESET_HEIGHT);
        lv_obj_set_style_radius(button, COVER_PRESET_HEIGHT / 2, 0);
        lv_obj_set_style_radius(button,
                                COVER_PRESET_HEIGHT / 2,
                                LV_STATE_PRESSED);
        lv_obj_set_style_transform_width(button, 0, LV_STATE_PRESSED);
        lv_obj_set_style_transform_height(button, 0, LV_STATE_PRESSED);
        lv_obj_set_style_border_width(button, 0, 0);
        lv_obj_set_style_shadow_width(button, 0, 0);
        lv_obj_set_style_bg_color(button,
                                  lv_color_hex(background_color),
                                  0);
        lv_obj_set_style_bg_opa(button,
                                light ? LV_OPA_20 : LV_OPA_COVER,
                                0);
        lv_obj_set_style_bg_color(button,
                                  lv_color_hex(pressed_color),
                                  LV_STATE_PRESSED);
        lv_obj_set_style_bg_opa(button,
                                light ? LV_OPA_40 : LV_OPA_COVER,
                                LV_STATE_PRESSED);
        lv_obj_add_event_cb(button,
                            cover_preset_event_cb,
                            LV_EVENT_CLICKED,
                            (void *)context);
        if (unavailable) {
            lv_obj_add_state(button, LV_STATE_DISABLED);
            lv_obj_set_style_bg_color(button,                      
                              lv_color_hex(cover_theme_color(
                                  COVER_DISABLED_BG,
                                  COVER_LIGHT_DISABLED)),
                              LV_STATE_DISABLED);
            lv_obj_set_style_bg_opa(button, LV_OPA_20, LV_STATE_DISABLED);
        }

        char text[8];
        snprintf(text, sizeof(text), "%d%%", positions[i]);
        lv_obj_t *label = lv_label_create(button);
        lv_label_set_text(label, text);
        lv_obj_set_style_text_font(label, ha_ui_font_regular(16), 0);
        lv_obj_set_style_text_color(label,
                                    lv_color_hex(label_color),
                                    0);
        lv_obj_center(label);
    }
}

static void cover_pager_update_dots(cover_pager_t *pager, lv_obj_t *tileview)
{
    if (!pager || !tileview) {
        return;
    }
    lv_obj_t *active = lv_tileview_get_tile_active(tileview);
    for (size_t i = 0; i < 2; i++) {
        const bool selected = active == pager->pages[i];
        lv_obj_set_style_bg_color(pager->dots[i],
                                  lv_color_hex(
                                      selected
                                          ? cover_theme_color(
                                                0xE1E1E1,
                                                COVER_LIGHT_TEXT_PRIMARY)
                                          : cover_theme_color(
                                                0x5C5C5C,
                                                COVER_LIGHT_DOT_INACTIVE)),
                                  0);
        lv_obj_set_style_bg_opa(pager->dots[i], LV_OPA_COVER, 0);
        if (selected) {
            s_cover_detail_page = (uint8_t)i;
        }
    }
}

static void cover_tileview_event_cb(lv_event_t *event)
{
    cover_pager_update_dots(lv_event_get_user_data(event),
                            lv_event_get_current_target_obj(event));
}

static void cover_tileview_gesture_cb(lv_event_t *event)
{
    cover_pager_t *pager = lv_event_get_user_data(event);
    lv_indev_t *indev = lv_indev_active();
    if (!pager || !indev || pager->gesture_handled) {
        return;
    }

    const lv_dir_t direction = lv_indev_get_gesture_dir(indev);
    uint32_t next_page;
    if (direction == LV_DIR_LEFT) {
        next_page = 1;
    }
    else if (direction == LV_DIR_RIGHT) {
        next_page = 0;
    }
    else {
        return;
    }

    if (pager->gesture_release_timer) {
        pager->gesture_handled = true;
        pager->gesture_indev = indev;
        lv_timer_reset(pager->gesture_release_timer);
        lv_timer_resume(pager->gesture_release_timer);
    }
    lv_indev_wait_release(indev);

    lv_obj_t *tileview = lv_event_get_current_target_obj(event);
    if (lv_tileview_get_tile_active(tileview) == pager->pages[next_page]) {
        return;
    }
    lv_tileview_set_tile_by_index(tileview, next_page, 0, LV_ANIM_OFF);
    cover_pager_update_dots(pager, tileview);
}

static void cover_pager_gesture_release_timer_cb(lv_timer_t *timer)
{
    cover_pager_t *pager = lv_timer_get_user_data(timer);
    if (!pager->gesture_indev ||
        lv_indev_get_state(pager->gesture_indev) != LV_INDEV_STATE_RELEASED) {
        return;
    }

    pager->gesture_handled = false;
    pager->gesture_indev = NULL;
    lv_timer_pause(timer);
}

static void cover_pager_delete_event_cb(lv_event_t *event)
{
    cover_pager_t *pager = lv_event_get_user_data(event);
    if (pager->gesture_release_timer) {
        lv_timer_delete(pager->gesture_release_timer);
    }
    lv_free(pager);
}

static void cover_build_landscape_pages(
    lv_obj_t *content,
    const entity_more_info_context_t *context,
    uint32_t features,
    bool supports_buttons)
{
    cover_pager_t *pager = lv_malloc(sizeof(*pager));
    if (!pager) {
        ESP_LOGE(TAG, "Failed to allocate cover page controls");
        return;
    }
    memset(pager, 0, sizeof(*pager));
    lv_obj_add_event_cb(content,
                        cover_pager_delete_event_cb,
                        LV_EVENT_DELETE,
                        pager);

    lv_obj_t *tileview = lv_tileview_create(content);
    lv_obj_set_size(tileview, LCD_V_RES, COVER_CONTROL_HEIGHT_LANDSCAPE);
    lv_obj_set_style_bg_opa(tileview, LV_OPA_TRANSP, 0);
    lv_obj_set_style_border_width(tileview, 0, 0);
    lv_obj_set_style_pad_all(tileview, 0, 0);
    lv_obj_set_scrollbar_mode(tileview, LV_SCROLLBAR_MODE_OFF);
    /* Recognize the swipe without moving the pages with the finger. */
    lv_obj_remove_flag(tileview,
                       LV_OBJ_FLAG_SCROLLABLE |
                           LV_OBJ_FLAG_SCROLL_MOMENTUM |
                           LV_OBJ_FLAG_SCROLL_ELASTIC |
                           LV_OBJ_FLAG_GESTURE_BUBBLE);
    pager->pages[0] = lv_tileview_add_tile(tileview, 0, 0, LV_DIR_RIGHT);
    pager->pages[1] = lv_tileview_add_tile(tileview, 1, 0, LV_DIR_LEFT);
    for (size_t i = 0; i < 2; i++) {
        lv_obj_set_style_bg_opa(pager->pages[i], LV_OPA_TRANSP, 0);
        lv_obj_set_style_border_width(pager->pages[i], 0, 0);
        lv_obj_set_style_pad_all(pager->pages[i], 0, 0);
        lv_obj_remove_flag(pager->pages[i], LV_OBJ_FLAG_SCROLLABLE);
        lv_obj_add_flag(pager->pages[i], LV_OBJ_FLAG_OVERFLOW_VISIBLE);
    }

    lv_obj_t *control_host = lv_obj_create(pager->pages[0]);
    lv_obj_remove_style_all(control_host);
    lv_obj_remove_flag(control_host, LV_OBJ_FLAG_SCROLLABLE);
    lv_obj_add_flag(control_host, LV_OBJ_FLAG_OVERFLOW_VISIBLE);
    lv_obj_set_size(control_host,
                    COVER_BUTTON_WIDTH_LANDSCAPE,
                    COVER_CONTROL_HEIGHT_LANDSCAPE);
    lv_obj_set_pos(control_host, COVER_LANDSCAPE_CONTROL_X, 0);
    if (s_cover_detail_mode == COVER_DETAIL_MODE_POSITION ||
        !supports_buttons) {
        cover_build_position_control(control_host, context);
    }
    else {
        cover_build_button_control(control_host, context, features);
    }
    if (supports_buttons) {
        cover_build_mode_switch(pager->pages[0], context);
    }
    cover_build_presets(pager->pages[1], context);

    lv_obj_t *dots_host = lv_obj_create(content);
    lv_obj_remove_style_all(dots_host);
    lv_obj_remove_flag(dots_host, LV_OBJ_FLAG_SCROLLABLE);
    lv_obj_set_size(dots_host, 24, 8);
    lv_obj_set_layout(dots_host, LV_LAYOUT_FLEX);
    lv_obj_set_flex_flow(dots_host, LV_FLEX_FLOW_ROW);
    lv_obj_set_flex_align(dots_host,
                          LV_FLEX_ALIGN_START,
                          LV_FLEX_ALIGN_CENTER,
                          LV_FLEX_ALIGN_CENTER);
    lv_obj_set_style_pad_all(dots_host, 0, 0);
    lv_obj_set_style_pad_gap(dots_host, 8, 0);
    lv_obj_set_style_translate_y(dots_host, 5, 0);
    for (size_t i = 0; i < 2; i++) {
        pager->dots[i] = lv_obj_create(dots_host);
        lv_obj_remove_style_all(pager->dots[i]);
        lv_obj_remove_flag(pager->dots[i],
                           LV_OBJ_FLAG_SCROLLABLE | LV_OBJ_FLAG_CLICKABLE);
        lv_obj_set_size(pager->dots[i], 8, 8);
        lv_obj_set_style_radius(pager->dots[i], LV_RADIUS_CIRCLE, 0);
    }
    lv_obj_add_event_cb(tileview,
                        cover_tileview_event_cb,
                        LV_EVENT_VALUE_CHANGED,
                        pager);
    lv_obj_add_event_cb(tileview,
                        cover_tileview_gesture_cb,
                        LV_EVENT_GESTURE,
                        pager);
    pager->gesture_release_timer =
        lv_timer_create(cover_pager_gesture_release_timer_cb,
                        COVER_PAGER_GESTURE_RELEASE_POLL_MS,
                        pager);
    if (pager->gesture_release_timer) {
        lv_timer_pause(pager->gesture_release_timer);
    }
    else {
        ESP_LOGW(TAG, "Failed to create cover More Info gesture release timer");
    }
    lv_tileview_set_tile_by_index(tileview,
                                  s_cover_detail_page == 1 ? 1 : 0,
                                  0,
                                  LV_ANIM_OFF);
    cover_pager_update_dots(pager, tileview);
}

static esp_err_t cover_render_tile(ha_entity_store_t *store,
                                   const ha_entity_snapshot_t *snapshot,
                                   entity_display_model_t *model)
{
    if (!store || !snapshot || !model) {
        return ESP_ERR_INVALID_ARG;
    }

    entity_handler_apply_friendly_name(snapshot, model);
    model->icon = cover_resolve_tile_icon(snapshot);
    model->background_color = lv_color_hex(0x1E2228);
    model->title_color = lv_color_hex(0xFFFFFF);
    model->icon_color = lv_color_hex(0x9E9E9E);
    model->icon_circle_background_color = model->icon_color;
    model->icon_circle_background_color_light = model->icon_color;
    model->icon_circle_background_opa = LV_OPA_20;

    if (entity_handler_snapshot_is_unavailable(snapshot)) {
        entity_handler_copy_snapshot_state(model->state_text,
                                           sizeof(model->state_text),
                                           snapshot);
        const uint32_t unavailable_color =
            screen_theme_get() == SCREEN_THEME_LIGHT
                ? COVER_TILE_ICON_UNAVAILABLE_LIGHT
                : COVER_TILE_ICON_UNAVAILABLE_DARK;
        model->icon_color = lv_color_hex(unavailable_color);
        model->icon_circle_background_color = model->icon_color;
        model->icon_circle_background_color_light = model->icon_color;
        return ESP_OK;
    }

    if (strcmp(snapshot->state, "closed") != 0) {
        model->icon_color = lv_color_hex(0x926BC7);
        model->icon_circle_background_color = model->icon_color;
        model->icon_circle_background_color_light = model->icon_color;
    }

    double position = 0;
    if (ha_entity_store_get_attr_number(store,
                                        snapshot->entity_id,
                                        "current_position",
                                        &position) == ESP_OK) {
        if (position < 0) {
            position = 0;
        }
        else if (position > 100) {
            position = 100;
        }

        char state_text[HA_ENTITY_STORE_STATE_MAX] = {0};
        entity_handler_copy_state_text(state_text,
                                       sizeof(state_text),
                                       snapshot->state);
        if (strcmp(snapshot->state, "closed") == 0) {
            snprintf(model->state_text,
                 sizeof(model->state_text),
                 "%s",
                 state_text);
            return ESP_OK;
        }
        snprintf(model->state_text,
                 sizeof(model->state_text),
                 "%s · %.0f%%",
                 state_text,
                 position);
        return ESP_OK;
    }

    entity_handler_copy_snapshot_state(model->state_text,
                                       sizeof(model->state_text),
                                       snapshot);
    return ESP_OK;
}

static void cover_assumed_power_changed(bool on, void *user_data)
{
    const entity_more_info_context_t *context = user_data;
    if (!context || !context->snapshot.entity_id[0]) {
        ESP_LOGW(TAG, "assumed power button tapped but context/entity_id is empty");
        return;
    }
    cover_call_service(context, on ? "open_cover" : "close_cover", -1);
}

static void cover_build_assumed_power_buttons(
    lv_obj_t *parent,
    const entity_more_info_context_t *context,
    bool state_unknown)
{
    const bool unavailable = cover_snapshot_is_unavailable(
        &context->snapshot);
    const bool is_on = !unavailable && cover_snapshot_is_on(&context->snapshot);

    const ha_control_button_group_config_t config = {
        .on_symbol = cover_resolve_state_icon(&context->snapshot, "open"),
        .off_symbol = cover_resolve_state_icon(&context->snapshot, "closed"),
        .on_active_color = COVER_TOGGLE_OPEN,
    };
    lv_obj_t *control = ha_control_button_group_create(parent, &config);
    if (!control) {
        return;
    }
    if (bsp_lcd_is_landscape()) {
        ha_control_button_group_set_height(control,
                                            COVER_CONTROL_HEIGHT_LANDSCAPE);
    }
    ha_control_button_group_set_state(control, !state_unknown, is_on);
    ha_control_button_group_set_disabled(control, unavailable);
    ha_control_button_group_set_change_cb(control,
                                           cover_assumed_power_changed,
                                           (void *)context);
}

static esp_err_t cover_render_more_info(
    const entity_more_info_context_t *context)
{
    if (!context || !context->screen || !context->overlay ||
        !context->store || !context->close) {
        return ESP_ERR_INVALID_ARG;
    }

    s_cover_detail_light_theme =
        screen_theme_get() == SCREEN_THEME_LIGHT;
    lv_obj_set_style_bg_color(
        context->screen,
        lv_color_hex(cover_theme_color(COVER_BG, COVER_LIGHT_BG)),
        0);
    lv_obj_set_style_bg_opa(context->screen, LV_OPA_COVER, 0);

    const uint32_t features = cover_get_supported_features(context);
    const bool supports_position = features & COVER_FEATURE_SET_POSITION;
    const bool supports_buttons = features & (COVER_FEATURE_OPEN |
                                               COVER_FEATURE_CLOSE |
                                               COVER_FEATURE_STOP);
    const bool supports_open_close_only =
        cover_supports_open_close_only(features);
    const bool state_unknown =
        strcmp(context->snapshot.state, "unknown") == 0;
    const bool assumed_state = cover_get_assumed_state(context);
    const bool use_open_close_toggle =
        supports_open_close_only && !assumed_state && !state_unknown;
    const bool use_assumed_power =
        supports_open_close_only && (assumed_state || state_unknown);
    const bool landscape = bsp_lcd_is_landscape();

    if (strcmp(s_cover_detail_entity_id,
               context->snapshot.entity_id) != 0) {
        s_cover_toggle_visual_valid = false;
        s_cover_position_visual_valid = false;
        s_cover_detail_screen = context->screen;
        snprintf(s_cover_detail_entity_id,
                 sizeof(s_cover_detail_entity_id),
                 "%s",
                 context->snapshot.entity_id);
        s_cover_detail_mode = supports_buttons
                                  ? COVER_DETAIL_MODE_BUTTONS
                                  : COVER_DETAIL_MODE_POSITION;
        s_cover_detail_page = 0;
    }
    else if (s_cover_detail_landscape != landscape) {
        /* Slider animation coordinates depend on the control's height. */
        s_cover_toggle_visual_valid = false;
        s_cover_position_visual_valid = false;
    }
    s_cover_detail_landscape = landscape;
    if (!supports_position) {
        s_cover_detail_mode = COVER_DETAIL_MODE_BUTTONS;
    }
    else if (!supports_buttons) {
        s_cover_detail_mode = COVER_DETAIL_MODE_POSITION;
    }
    if (!use_open_close_toggle) {
        s_cover_toggle_visual_valid = false;
    }

    lv_obj_t *content = cover_more_info_build_page(context);
    cover_build_state_block(content, context);

    if (landscape && supports_position) {
        cover_build_landscape_pages(content, context, features,
                                    supports_buttons);
    }
    else if (s_cover_detail_mode == COVER_DETAIL_MODE_POSITION &&
             supports_position) {
        cover_build_position_control(content, context);
    }
    else if (use_open_close_toggle) {
        cover_build_open_close_toggle(content, context);
    }
    else if (use_assumed_power) {
        cover_build_assumed_power_buttons(content, context, state_unknown);
    }
    else if (supports_buttons) {
        cover_build_button_control(content, context, features);
    }

    if (!landscape && supports_position && supports_buttons) {
        cover_build_mode_switch(content, context);
    }
    if (!landscape && supports_position) {
        cover_build_presets(content, context);
    }

    return ESP_OK;
}

const entity_handler_t cover_entity_handler = {
    .domain = "cover",
    .required_fields = HA_ENTITY_FIELD_ALL,
    .refresh_changes = ENTITY_HANDLER_REFRESH_CHANGES,
    .initial_icon = MDI_SYMBOL_WINDOW_OPEN,
    .default_action_config = {
        .has_tap_action = true,
        .tap_action = { .action = SCREEN_ACTION_MORE_INFO },
        .has_hold_action = true,
        .hold_action = { .action = SCREEN_ACTION_NOTHING },
        .has_icon_tap_action = true,
        .icon_tap_action = { .action = SCREEN_ACTION_NOTHING },
    },
    .handle_action = cover_handle_action,
    .render_tile = cover_render_tile,
    .feature_handler = &cover_feature_handler,
    .render_more_info = cover_render_more_info,
};
