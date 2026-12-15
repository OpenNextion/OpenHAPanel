#include "ha_control_button_group.h"

#include "assets/ha_ui_assets.h"
#include "screen_theme.h"

#define POWER_BUTTONS_WIDTH        76
#define POWER_BUTTONS_HEIGHT       230
#define POWER_BUTTON_HEIGHT        110
#define POWER_BUTTON_GAP           10
#define POWER_BUTTON_GAP_LAND      8
#define POWER_BUTTON_RADIUS        18

#define POWER_BUTTON_INACTIVE           0x999999
#define POWER_BUTTON_OFF_ACTIVE_DARK    0x949494
#define POWER_BUTTON_OFF_ACTIVE_LIGHT   0x9E9E9E
#define POWER_BUTTON_ICON              0xFFFFFF
#define POWER_BUTTON_DETAIL_ICON_INACTIVE_LIGHT 0x333333

/* Tile-feature palette (compact horizontal layout). */
#define POWER_BUTTON_RADIUS_FEATURE         12
#define POWER_BUTTON_GAP_FEATURE            8
#define POWER_BUTTON_FEATURE_OFF_ACTIVE     0x9E9E9E
#define POWER_BUTTON_INACTIVE_DARK          0x464646
#define POWER_BUTTON_INACTIVE_LIGHT         0xE3E3E3
#define POWER_BUTTON_ICON_DISABLED_DARK     0x6F6F6F
#define POWER_BUTTON_ICON_DISABLED_LIGHT    0xBDBDBD
#define POWER_BUTTON_ICON_UNSELECTED_DARK   0xE1E1E1
#define POWER_BUTTON_ICON_UNSELECTED_LIGHT  0x141414

typedef struct {
    lv_obj_t *root;
    lv_obj_t *on_button;
    lv_obj_t *off_button;
    lv_obj_t *on_icon;
    lv_obj_t *off_icon;
    lv_color_t on_active_color;
    bool feature_mode;
    bool known;
    bool on;
    bool disabled;
    ha_control_button_group_change_cb_t callback;
    void *user_data;
} ha_control_button_group_context_t;

static ha_control_button_group_context_t *get_context(lv_obj_t *obj)
{
    return obj ? lv_obj_get_user_data(obj) : NULL;
}

static inline bool power_buttons_light_theme(void)
{
    return screen_theme_get() == SCREEN_THEME_LIGHT;
}

static inline uint32_t power_buttons_theme_color(uint32_t dark_color,
                                                 uint32_t light_color)
{
    return power_buttons_light_theme() ? light_color : dark_color;
}

static void refresh_visual(ha_control_button_group_context_t *context)
{
    if (!context || !context->on_button || !context->off_button) {
        return;
    }

    const bool on_selected = !context->disabled && context->known &&
                             context->on;
    const bool off_selected = !context->disabled && context->known &&
                              !context->on;

    lv_color_t on_color;
    lv_color_t off_color;
    if (context->feature_mode) {
        const lv_color_t inactive = lv_color_hex(
            power_buttons_theme_color(POWER_BUTTON_INACTIVE_DARK,
                                      POWER_BUTTON_INACTIVE_LIGHT));
        on_color = on_selected ? context->on_active_color : inactive;
        off_color = off_selected
                        ? lv_color_hex(POWER_BUTTON_FEATURE_OFF_ACTIVE)
                        : inactive;
    } else {
        on_color = on_selected ? context->on_active_color
                               : lv_color_hex(POWER_BUTTON_INACTIVE);
        off_color = off_selected
                        ? lv_color_hex(power_buttons_theme_color(
                              POWER_BUTTON_OFF_ACTIVE_DARK,
                              POWER_BUTTON_OFF_ACTIVE_LIGHT))
                        : lv_color_hex(POWER_BUTTON_INACTIVE);
    }
    lv_obj_set_style_bg_color(context->on_button, on_color, 0);
    lv_obj_set_style_bg_color(context->off_button, off_color, 0);
    const lv_opa_t unselected_opa = context->feature_mode
                                        ? LV_OPA_COVER
                                        : LV_OPA_20;
    lv_obj_set_style_bg_opa(context->on_button,
                            on_selected ? LV_OPA_COVER : unselected_opa,
                            0);
    lv_obj_set_style_bg_opa(context->off_button,
                            off_selected ? LV_OPA_COVER : unselected_opa,
                            0);

    lv_color_t on_icon_color = lv_color_hex(POWER_BUTTON_ICON);
    lv_color_t off_icon_color = lv_color_hex(POWER_BUTTON_ICON);
    if (context->feature_mode) {
        const lv_color_t disabled_icon =
            lv_color_hex(power_buttons_theme_color(
                POWER_BUTTON_ICON_DISABLED_DARK,
                POWER_BUTTON_ICON_DISABLED_LIGHT));
        const lv_color_t unselected_icon =
            lv_color_hex(power_buttons_theme_color(
                POWER_BUTTON_ICON_UNSELECTED_DARK,
                POWER_BUTTON_ICON_UNSELECTED_LIGHT));
        if (context->disabled) {
            on_icon_color = disabled_icon;
            off_icon_color = disabled_icon;
        } else {
            on_icon_color = on_selected ? lv_color_hex(POWER_BUTTON_ICON)
                                        : unselected_icon;
            off_icon_color = off_selected ? lv_color_hex(POWER_BUTTON_ICON)
                                          : unselected_icon;
        }
    } else if (power_buttons_light_theme()) {
        const lv_color_t inactive_icon =
            lv_color_hex(POWER_BUTTON_DETAIL_ICON_INACTIVE_LIGHT);
        if (context->disabled) {
            on_icon_color = inactive_icon;
            off_icon_color = inactive_icon;
        } else {
            on_icon_color = on_selected ? lv_color_hex(POWER_BUTTON_ICON)
                                        : inactive_icon;
            off_icon_color = off_selected ? lv_color_hex(POWER_BUTTON_ICON)
                                          : inactive_icon;
        }
    }
    if (context->on_icon) {
        lv_obj_set_style_text_color(context->on_icon, on_icon_color, 0);
    }
    if (context->off_icon) {
        lv_obj_set_style_text_color(context->off_icon, off_icon_color, 0);
    }

    lv_obj_set_style_opa(context->root,
                         (!context->feature_mode && context->disabled)
                             ? LV_OPA_50
                             : LV_OPA_COVER,
                         0);
}

static void button_clicked_cb(lv_event_t *event)
{
    ha_control_button_group_context_t *context =
        lv_event_get_user_data(event);
    if (!context || context->disabled) {
        return;
    }

    context->known = true;
    context->on = lv_event_get_target_obj(event) == context->on_button;
    refresh_visual(context);
    if (context->callback) {
        context->callback(context->on, context->user_data);
    }
}

static void root_delete_cb(lv_event_t *event)
{
    lv_free(lv_event_get_user_data(event));
}

static lv_obj_t *create_button(lv_obj_t *parent,
                               ha_control_button_group_context_t *context,
                               const char *symbol,
                               lv_obj_t **icon_out,
                               int32_t width,
                               int32_t height,
                               int32_t radius)
{
    lv_obj_t *button = lv_obj_create(parent);
    if (!button) {
        return NULL;
    }
    if (icon_out) {
        *icon_out = NULL;
    }
    lv_obj_remove_style_all(button);
    lv_obj_remove_flag(button,
                       LV_OBJ_FLAG_SCROLLABLE | LV_OBJ_FLAG_SCROLL_ON_FOCUS);
    lv_obj_add_flag(button, LV_OBJ_FLAG_CLICKABLE | LV_OBJ_FLAG_PRESS_LOCK);
    lv_obj_set_size(button, width, height);
    lv_obj_set_style_radius(button, radius, 0);
    lv_obj_set_style_bg_opa(button, LV_OPA_COVER, 0);
    lv_obj_set_style_opa(button, LV_OPA_70, LV_STATE_PRESSED);
    lv_obj_add_event_cb(button,
                        button_clicked_cb,
                        LV_EVENT_CLICKED,
                        context);

    lv_obj_t *icon = lv_label_create(button);
    if (!icon) {
        lv_obj_delete(button);
        return NULL;
    }
    if (icon_out) {
        *icon_out = icon;
    }
    lv_label_set_text_static(icon, symbol);
    lv_obj_set_style_text_font(icon, &ha_font_mdi_20, 0);
    lv_obj_set_style_text_color(icon, lv_color_hex(POWER_BUTTON_ICON), 0);
    lv_obj_center(icon);
    return button;
}

lv_obj_t *ha_control_button_group_create(
    lv_obj_t *parent,
    const ha_control_button_group_config_t *config)
{
    if (!parent || !config || !config->on_symbol || !config->off_symbol) {
        return NULL;
    }
    ha_control_button_group_context_t *context =
        lv_calloc(1, sizeof(*context));
    if (!context) {
        return NULL;
    }

    lv_obj_t *root = lv_obj_create(parent);
    if (!root) {
        lv_free(context);
        return NULL;
    }
    context->root = root;
    context->on_active_color = lv_color_hex(config->on_active_color);
    context->feature_mode = config->feature_mode;
    lv_obj_set_user_data(root, context);
    lv_obj_add_event_cb(root, root_delete_cb, LV_EVENT_DELETE, context);
    lv_obj_remove_style_all(root);
    lv_obj_remove_flag(root,
                       LV_OBJ_FLAG_CLICKABLE | LV_OBJ_FLAG_SCROLLABLE |
                           LV_OBJ_FLAG_SCROLL_ON_FOCUS);
    lv_obj_set_style_pad_all(root, 0, 0);

    if (context->feature_mode) {
        lv_obj_set_size(root, LV_PCT(100), LV_PCT(100));
        lv_obj_set_layout(root, LV_LAYOUT_FLEX);
        lv_obj_set_flex_flow(root, LV_FLEX_FLOW_ROW);
        lv_obj_set_flex_align(root,
                              LV_FLEX_ALIGN_START,
                              LV_FLEX_ALIGN_CENTER,
                              LV_FLEX_ALIGN_CENTER);
        lv_obj_set_style_pad_gap(root, POWER_BUTTON_GAP_FEATURE, 0);

        /* Off is the first (left) button, on is the second (right). */
        context->off_button = create_button(root, context,
                                            config->off_symbol,
                                            &context->off_icon,
                                            LV_SIZE_CONTENT, LV_PCT(100),
                                            POWER_BUTTON_RADIUS_FEATURE);
        context->on_button = create_button(root, context,
                                           config->on_symbol,
                                           &context->on_icon,
                                           LV_SIZE_CONTENT, LV_PCT(100),
                                           POWER_BUTTON_RADIUS_FEATURE);
        if (context->on_button && context->off_button) {
            lv_obj_set_flex_grow(context->off_button, 1);
            lv_obj_set_flex_grow(context->on_button, 1);
        }
    } else {
        lv_obj_set_size(root, POWER_BUTTONS_WIDTH, POWER_BUTTONS_HEIGHT);
        lv_obj_set_layout(root, LV_LAYOUT_FLEX);
        lv_obj_set_flex_flow(root, LV_FLEX_FLOW_COLUMN);
        lv_obj_set_flex_align(root,
                              LV_FLEX_ALIGN_START,
                              LV_FLEX_ALIGN_CENTER,
                              LV_FLEX_ALIGN_CENTER);
        lv_obj_set_style_pad_gap(root, POWER_BUTTON_GAP, 0);

        context->on_button = create_button(root, context,
                                           config->on_symbol,
                                           &context->on_icon,
                                           POWER_BUTTONS_WIDTH,
                                           POWER_BUTTON_HEIGHT,
                                           POWER_BUTTON_RADIUS);
        context->off_button = create_button(root, context,
                                            config->off_symbol,
                                            &context->off_icon,
                                            POWER_BUTTONS_WIDTH,
                                            POWER_BUTTON_HEIGHT,
                                            POWER_BUTTON_RADIUS);
    }

    if (!context->on_button || !context->off_button) {
        lv_obj_delete(root);
        return NULL;
    }

    refresh_visual(context);
    return root;
}

void ha_control_button_group_set_height(lv_obj_t *obj, int32_t height)
{
    ha_control_button_group_context_t *context = get_context(obj);
    if (!context || height <= POWER_BUTTON_GAP) {
        return;
    }
    const int32_t button_height = (height - POWER_BUTTON_GAP_LAND) / 2;
    lv_obj_set_height(obj, height);
    lv_obj_set_style_pad_gap(obj, POWER_BUTTON_GAP_LAND, 0);
    lv_obj_set_height(context->on_button, button_height);
    lv_obj_set_height(context->off_button, button_height);
}

void ha_control_button_group_set_state(lv_obj_t *obj, bool known, bool on)
{
    ha_control_button_group_context_t *context = get_context(obj);
    if (!context) {
        return;
    }
    context->known = known;
    context->on = on;
    refresh_visual(context);
}

void ha_control_button_group_set_disabled(lv_obj_t *obj, bool disabled)
{
    ha_control_button_group_context_t *context = get_context(obj);
    if (!context) {
        return;
    }
    context->disabled = disabled;
    lv_obj_set_state(context->on_button, LV_STATE_DISABLED, disabled);
    lv_obj_set_state(context->off_button, LV_STATE_DISABLED, disabled);
    refresh_visual(context);
}

void ha_control_button_group_set_active_color(lv_obj_t *obj, lv_color_t color)
{
    ha_control_button_group_context_t *context = get_context(obj);
    if (!context) {
        return;
    }
    context->on_active_color = color;
    refresh_visual(context);
}

void ha_control_button_group_refresh_theme(lv_obj_t *obj)
{
    refresh_visual(get_context(obj));
}

void ha_control_button_group_set_change_cb(
    lv_obj_t *obj,
    ha_control_button_group_change_cb_t callback,
    void *user_data)
{
    ha_control_button_group_context_t *context = get_context(obj);
    if (!context) {
        return;
    }
    context->callback = callback;
    context->user_data = user_data;
}
