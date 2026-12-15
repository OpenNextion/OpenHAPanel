#include "ha_energy_distribution_card.h"

#include <math.h>
#include <stdio.h>
#include <string.h>

#include "assets/ha_ui_assets.h"
#include "assets/mdi_symbol_def.h"
#include "ha_ui_font.h"
#include "i18n.h"
#include "lvgl_private.h"
#include "screen_theme.h"
#include "ui_i18n.h"

#define MY_CLASS (&ha_energy_distribution_card_class)

#define ENERGY_CARD_TITLE_HEIGHT 49
#define ENERGY_CARD_VERTICAL_PADDING 12
#define ENERGY_CARD_STATUS_HEIGHT 136
#define ENERGY_CARD_NODE_WIDTH 84
#define ENERGY_CARD_NODE_HEIGHT 100
#define ENERGY_CARD_CIRCLE_SIZE 80
#define ENERGY_CARD_TOP_ROW_HEIGHT 130
#define ENERGY_CARD_BOTTOM_ROW_HEIGHT 110
#define ENERGY_CARD_LINE_COUNT 9
#define ENERGY_CARD_LINE_MAX_POINTS 10
#define ENERGY_CARD_ARC_COUNT 4
#define ENERGY_CARD_FLOW_DOT_COUNT 10
#define ENERGY_CARD_RESOURCE_FLOW_DOT_SIZE 6
#define ENERGY_CARD_FLOW_TIMER_PERIOD_MS 50
#define ENERGY_CARD_FLOW_MIN_DURATION_MS 1000
#define ENERGY_CARD_FLOW_MAX_DURATION_MS 6000
#define ENERGY_CARD_RESOURCE_FLOW_DURATION_MS 2000
#define ENERGY_CARD_HA_LINES_HORIZONTAL_PADDING 32
#define ENERGY_CARD_HA_LINES_NODE_SPACE 160
#define ENERGY_CARD_HA_FLOW_MAX_WIDTH 340
#define ENERGY_CARD_HA_FLOW_VIEWBOX_SIZE 100
#define ENERGY_CARD_HA_FLOW_HEIGHT_NORMAL 130
#define ENERGY_CARD_HA_FLOW_HEIGHT_HIGH 140
#define ENERGY_CARD_HA_FLOW_DOT_STROKE_SIZE 4
#define ENERGY_CARD_HA_FLOW_DOT_MAX_SIZE 11
#define ENERGY_CARD_VALUE_TEXT_PAD 4
#define ENERGY_CARD_GAS_EXT_DRAW_SIZE 100

#define ENERGY_COLOR_GRID 0x488FC2
#define ENERGY_COLOR_HOME_RING_DEFAULT 0x009AC7
#define ENERGY_COLOR_RETURN 0x8353D1
#define ENERGY_COLOR_SOLAR 0xFF9800
#define ENERGY_COLOR_BATTERY_IN 0xF06292
#define ENERGY_COLOR_BATTERY_OUT 0x4DB6AC
#define ENERGY_COLOR_GAS 0x8E021B
#define ENERGY_COLOR_WATER 0x00BCD4
#define ENERGY_COLOR_LOW_CARBON 0x4CAF50

typedef enum {
    ENERGY_NODE_GRID = 0,
    ENERGY_NODE_SOLAR,
    ENERGY_NODE_HOME,
    ENERGY_NODE_BATTERY,
    ENERGY_NODE_GAS,
    ENERGY_NODE_WATER,
    ENERGY_NODE_LOW_CARBON,
    ENERGY_NODE_COUNT,
} energy_node_id_t;

typedef struct {
    lv_obj_t *container;
    lv_obj_t *circle;
    lv_obj_t *icon;
    lv_obj_t *icon_aux;
    lv_obj_t *primary_arrow;
    lv_obj_t *secondary_arrow;
    lv_obj_t *value;
    lv_obj_t *secondary;
    lv_obj_t *name;
    int32_t x;
    int32_t y;
    int32_t circle_y;
    bool visible;
} energy_node_t;

typedef struct {
    lv_obj_t *obj;
    uint8_t line_index;
    bool active;
    bool reverse;
    uint8_t size;
    uint32_t duration_ms;
    uint32_t elapsed_ms;
} energy_flow_dot_t;

typedef struct {
    lv_obj_t obj;
    const screen_energy_distribution_data_t *config;
    lv_obj_t *title;
    lv_obj_t *content;
    lv_obj_t *status;
    lv_obj_t *lines[ENERGY_CARD_LINE_COUNT];
    lv_point_precise_t
        line_points[ENERGY_CARD_LINE_COUNT][ENERGY_CARD_LINE_MAX_POINTS];
    uint8_t line_point_counts[ENERGY_CARD_LINE_COUNT];
    float line_segment_lengths[ENERGY_CARD_LINE_COUNT]
                              [ENERGY_CARD_LINE_MAX_POINTS - 1];
    float line_total_lengths[ENERGY_CARD_LINE_COUNT];
    energy_flow_dot_t flow_dots[ENERGY_CARD_FLOW_DOT_COUNT];
    lv_timer_t *flow_timer;
    uint32_t flow_last_tick;
    uint8_t electric_flow_dot_size;
    energy_node_t nodes[ENERGY_NODE_COUNT];
    lv_obj_t *home_arcs[ENERGY_CARD_ARC_COUNT];
    int32_t natural_height;
    bool has_title;
    bool water_at_bottom;
    /* Battery → Grid has flow or not: decides whether the grid↔battery connection should be purple or blue. */
    bool battery_to_grid_active;
} ha_energy_distribution_card_t;

enum {
    ENERGY_LINE_GRID_HOME = 0,
    ENERGY_LINE_SOLAR_HOME,
    ENERGY_LINE_BATTERY_HOME,
    ENERGY_LINE_SOLAR_GRID,
    ENERGY_LINE_SOLAR_BATTERY,
    ENERGY_LINE_GRID_BATTERY,
    ENERGY_LINE_GAS_STUB,
    ENERGY_LINE_WATER_STUB,
    ENERGY_LINE_LOW_CARBON_GRID,
};

enum {
    ENERGY_FLOW_SOLAR_GRID = 0,
    ENERGY_FLOW_SOLAR_HOME,
    ENERGY_FLOW_GRID_HOME,
    ENERGY_FLOW_HOME_GRID,
    ENERGY_FLOW_SOLAR_BATTERY,
    ENERGY_FLOW_BATTERY_HOME,
    ENERGY_FLOW_GRID_BATTERY,
    ENERGY_FLOW_BATTERY_GRID,
    ENERGY_FLOW_GAS,
    ENERGY_FLOW_WATER,
};

static void energy_distribution_constructor(const lv_obj_class_t *class_p,
                                            lv_obj_t *obj);
static void energy_distribution_destructor(const lv_obj_class_t *class_p,
                                           lv_obj_t *obj);
static void energy_distribution_size_changed_cb(lv_event_t *event);
static void energy_distribution_layout(ha_energy_distribution_card_t *card);
static void energy_distribution_render(ha_energy_distribution_card_t *card,
                                       ha_energy_store_t *store);
static void energy_flow_dots_stop(ha_energy_distribution_card_t *card);
static bool energy_flow_is_visible(double value);
static void energy_flow_dots_update(
    ha_energy_distribution_card_t *card,
    const ha_energy_distribution_snapshot_t *snapshot);

static void energy_gas_ext_draw_size_cb(lv_event_t *event)
{
    lv_event_set_ext_draw_size(event, ENERGY_CARD_GAS_EXT_DRAW_SIZE);
}

const lv_obj_class_t ha_energy_distribution_card_class = {
    .constructor_cb = energy_distribution_constructor,
    .destructor_cb = energy_distribution_destructor,
    .width_def = 280,
    .height_def = ENERGY_CARD_STATUS_HEIGHT,
    .instance_size = sizeof(ha_energy_distribution_card_t),
    .base_class = &lv_obj_class,
    .name = "ha_energy_distribution_card",
};

static void energy_clear_style(lv_obj_t *obj)
{
    lv_obj_remove_style_all(obj);
    lv_obj_remove_flag(obj, LV_OBJ_FLAG_SCROLLABLE | LV_OBJ_FLAG_CLICKABLE);
}

static void energy_set_hidden(lv_obj_t *obj, bool hidden)
{
    if (!obj) return;
    if (hidden) lv_obj_add_flag(obj, LV_OBJ_FLAG_HIDDEN);
    else lv_obj_remove_flag(obj, LV_OBJ_FLAG_HIDDEN);
}

static lv_obj_t *energy_create_label(lv_obj_t *parent,
                                     const lv_font_t *font,
                                     lv_text_align_t align)
{
    lv_obj_t *label = lv_label_create(parent);
    energy_clear_style(label);
    lv_obj_set_style_text_font(label, font, 0);
    lv_obj_set_style_text_align(label, align, 0);
    lv_label_set_long_mode(label, LV_LABEL_LONG_DOT);
    return label;
}

static void energy_node_create(ha_energy_distribution_card_t *card,
                               energy_node_id_t id,
                               const char *icon_text,
                               const char *name)
{
    energy_node_t *node = &card->nodes[id];
    node->container = lv_obj_create(card->content);
    energy_clear_style(node->container);
    lv_obj_add_flag(node->container, LV_OBJ_FLAG_OVERFLOW_VISIBLE);
    lv_obj_set_size(node->container, ENERGY_CARD_NODE_WIDTH,
                    ENERGY_CARD_NODE_HEIGHT);

    node->circle = lv_obj_create(node->container);
    lv_obj_remove_flag(node->circle,
                       LV_OBJ_FLAG_SCROLLABLE | LV_OBJ_FLAG_CLICKABLE);
    lv_obj_add_flag(node->circle, LV_OBJ_FLAG_OVERFLOW_VISIBLE);
    lv_obj_set_size(node->circle, ENERGY_CARD_CIRCLE_SIZE,
                    ENERGY_CARD_CIRCLE_SIZE);
    lv_obj_align(node->circle, LV_ALIGN_TOP_MID, 0, 0);
    lv_obj_set_style_radius(node->circle, LV_RADIUS_CIRCLE, 0);
    lv_obj_set_style_border_width(node->circle, 2, 0);
    lv_obj_set_style_pad_all(node->circle, 0, 0);
    node->circle_y = 0;
    if (id == ENERGY_NODE_GAS) {
        /* HA renders the formatted Gas value directly inside the 80 px circle
         * and allows the unbroken text to overflow it. LVGL clips descendants
         * through every parent, so both levels need a larger draw extent. */
        lv_obj_add_event_cb(node->container, energy_gas_ext_draw_size_cb,
                            LV_EVENT_REFR_EXT_DRAW_SIZE, NULL);
        lv_obj_add_event_cb(node->circle, energy_gas_ext_draw_size_cb,
                            LV_EVENT_REFR_EXT_DRAW_SIZE, NULL);
        lv_obj_refresh_ext_draw_size(node->container);
        lv_obj_refresh_ext_draw_size(node->circle);
    }

    node->icon = energy_create_label(node->circle, &ha_font_mdi_20,
                                     LV_TEXT_ALIGN_CENTER);
    lv_label_set_text(node->icon, icon_text);
    lv_obj_set_width(node->icon, LV_PCT(100));
    lv_obj_align(node->icon, LV_ALIGN_TOP_MID, 0, 14);

    node->icon_aux = energy_create_label(node->circle, ha_ui_font_regular(12),
                                         LV_TEXT_ALIGN_LEFT);
    lv_obj_set_width(node->icon_aux, 32);
    lv_obj_align(node->icon_aux, LV_ALIGN_TOP_MID, 18, 14);
    energy_set_hidden(node->icon_aux, true);

    node->primary_arrow = energy_create_label(node->circle,
                                              &ha_font_mdi_12,
                                              LV_TEXT_ALIGN_CENTER);
    lv_obj_set_size(node->primary_arrow, 14, 16);
    energy_set_hidden(node->primary_arrow, true);

    node->secondary_arrow = energy_create_label(node->circle,
                                                &ha_font_mdi_12,
                                                LV_TEXT_ALIGN_CENTER);
    lv_obj_set_size(node->secondary_arrow, 14, 16);
    energy_set_hidden(node->secondary_arrow, true);

    node->value = energy_create_label(node->circle, ha_ui_font_regular(12),
                                      LV_TEXT_ALIGN_CENTER);
    lv_obj_set_width(node->value, LV_PCT(100));
    lv_obj_set_height(node->value, 16);
    lv_label_set_long_mode(node->value, LV_LABEL_LONG_CLIP);
    lv_obj_align(node->value, LV_ALIGN_TOP_MID, 0, 43);

    node->secondary = energy_create_label(node->circle, ha_ui_font_regular(12),
                                          LV_TEXT_ALIGN_CENTER);
    lv_obj_set_width(node->secondary, LV_PCT(100));
    lv_obj_set_height(node->secondary, 16);
    lv_label_set_long_mode(node->secondary, LV_LABEL_LONG_CLIP);
    lv_obj_align(node->secondary, LV_ALIGN_TOP_MID, 0, 57);

    node->name = energy_create_label(node->container, ha_ui_font_regular(12),
                                     LV_TEXT_ALIGN_CENTER);
    ui_i18n_label_set_text(node->name, name);
    lv_obj_set_width(node->name, LV_PCT(100));
    lv_obj_align(node->name, LV_ALIGN_TOP_MID, 0, 82);
}

static void energy_home_arcs_create(ha_energy_distribution_card_t *card)
{
    energy_node_t *home = &card->nodes[ENERGY_NODE_HOME];
    for (size_t i = 0; i < ENERGY_CARD_ARC_COUNT; i++) {
        lv_obj_t *arc = lv_arc_create(home->circle);
        card->home_arcs[i] = arc;
        lv_obj_remove_flag(arc, LV_OBJ_FLAG_CLICKABLE | LV_OBJ_FLAG_SCROLLABLE);
        lv_obj_set_size(arc, ENERGY_CARD_CIRCLE_SIZE, ENERGY_CARD_CIRCLE_SIZE);
        lv_obj_center(arc);
        lv_arc_set_bg_angles(arc, 0, 360);
        lv_obj_set_style_arc_opa(arc, LV_OPA_TRANSP, LV_PART_MAIN);
        lv_obj_set_style_arc_width(arc, 4, LV_PART_INDICATOR);
        lv_obj_set_style_bg_opa(arc, LV_OPA_TRANSP, LV_PART_KNOB);
        lv_obj_set_style_pad_all(arc, 0, LV_PART_KNOB);
        energy_set_hidden(arc, true);
    }
}

static void energy_flow_dot_timer_cb(lv_timer_t *timer);

static void energy_flow_dots_create(ha_energy_distribution_card_t *card)
{
    for (size_t i = 0; i < ENERGY_CARD_FLOW_DOT_COUNT; i++) {
        energy_flow_dot_t *dot = &card->flow_dots[i];
        dot->obj = lv_obj_create(card->content);
        energy_clear_style(dot->obj);
        lv_obj_set_size(dot->obj, ENERGY_CARD_RESOURCE_FLOW_DOT_SIZE,
                        ENERGY_CARD_RESOURCE_FLOW_DOT_SIZE);
        lv_obj_set_style_radius(dot->obj, LV_RADIUS_CIRCLE, 0);
        lv_obj_set_style_bg_opa(dot->obj, LV_OPA_COVER, 0);
        energy_set_hidden(dot->obj, true);
    }

    card->flow_timer = lv_timer_create(energy_flow_dot_timer_cb,
                                       ENERGY_CARD_FLOW_TIMER_PERIOD_MS, card);
    if (card->flow_timer) lv_timer_pause(card->flow_timer);
}

static void energy_distribution_constructor(const lv_obj_class_t *class_p,
                                            lv_obj_t *obj)
{
    LV_UNUSED(class_p);
    ha_energy_distribution_card_t *card =
        (ha_energy_distribution_card_t *)obj;
    card->natural_height = ENERGY_CARD_STATUS_HEIGHT;

    lv_obj_remove_flag(obj, LV_OBJ_FLAG_SCROLLABLE | LV_OBJ_FLAG_CLICKABLE);
    lv_obj_set_width(obj, LV_PCT(100));
    lv_obj_set_style_radius(obj, 12, 0);
    lv_obj_set_style_border_width(obj, 1, 0);
    lv_obj_set_style_bg_opa(obj, LV_OPA_COVER, 0);
    lv_obj_set_style_pad_all(obj, 0, 0);
    lv_obj_add_event_cb(obj, energy_distribution_size_changed_cb,
                        LV_EVENT_SIZE_CHANGED, card);

    card->title = energy_create_label(obj, ha_ui_font_regular(20),
                                      LV_TEXT_ALIGN_LEFT);
    lv_obj_set_pos(card->title, 0, 0);
    lv_obj_set_width(card->title, LV_PCT(100));
    lv_obj_set_height(card->title, ENERGY_CARD_TITLE_HEIGHT);
    lv_obj_set_style_pad_left(card->title, 16, 0);
    lv_obj_set_style_pad_right(card->title, 16, 0);
    lv_obj_set_style_pad_top(card->title, 14, 0);
    energy_set_hidden(card->title, true);

    card->content = lv_obj_create(obj);
    energy_clear_style(card->content);
    lv_obj_set_width(card->content, LV_PCT(100));

    for (size_t i = 0; i < ENERGY_CARD_LINE_COUNT; i++) {
        card->lines[i] = lv_line_create(card->content);
        energy_clear_style(card->lines[i]);
        lv_obj_set_size(card->lines[i], LV_PCT(100), LV_PCT(100));
        lv_obj_set_style_line_width(card->lines[i], 1, 0);
        lv_obj_set_style_line_rounded(card->lines[i], true, 0);
        lv_line_set_points(card->lines[i], card->line_points[i], 2);
        energy_set_hidden(card->lines[i], true);
    }

    /* Keep dots above the lines and below the source circles. */
    energy_flow_dots_create(card);

    energy_node_create(card, ENERGY_NODE_GRID,
                       MDI_SYMBOL_TRANSMISSION_TOWER,
                       i18n_get(I18N_ENERGY_GRID));
    energy_node_create(card, ENERGY_NODE_SOLAR, MDI_SYMBOL_SOLAR_POWER,
                       i18n_get(I18N_ENERGY_SOLAR));
    energy_node_create(card, ENERGY_NODE_HOME, MDI_SYMBOL_HOME, "Home");
    energy_node_create(card, ENERGY_NODE_BATTERY,
                       MDI_SYMBOL_BATTERY_HIGH, i18n_get(I18N_ENERGY_BATTERY));
    energy_node_create(card, ENERGY_NODE_GAS, MDI_SYMBOL_FIRE,
                       i18n_get(I18N_ENERGY_GAS));
    energy_node_create(card, ENERGY_NODE_WATER, MDI_SYMBOL_WATER,
                       i18n_get(I18N_ENERGY_WATER));
    energy_node_create(card, ENERGY_NODE_LOW_CARBON, MDI_SYMBOL_LEAF,
                       i18n_get(I18N_ENERGY_LOW_CARBON));
    energy_home_arcs_create(card);

    card->status = energy_create_label(obj, ha_ui_font_regular(14),
                                       LV_TEXT_ALIGN_CENTER);
    lv_label_set_long_mode(card->status, LV_LABEL_LONG_WRAP);
    lv_obj_set_width(card->status, LV_PCT(100));
    lv_obj_align(card->status, LV_ALIGN_CENTER, 0, 0);

    ha_energy_distribution_card_apply_theme(obj);
}

static void energy_distribution_destructor(const lv_obj_class_t *class_p,
                                           lv_obj_t *obj)
{
    LV_UNUSED(class_p);
    ha_energy_distribution_card_t *card =
        (ha_energy_distribution_card_t *)obj;
    if (card->flow_timer) {
        lv_timer_delete(card->flow_timer);
        card->flow_timer = NULL;
    }
}

lv_obj_t *ha_energy_distribution_card_create(
    lv_obj_t *parent, const screen_energy_distribution_data_t *config)
{
    if (!parent || !config) return NULL;

    lv_obj_t *obj = lv_obj_class_create_obj(MY_CLASS, parent);
    if (!obj) return NULL;
    lv_obj_class_init_obj(obj);

    ha_energy_distribution_card_t *card =
        (ha_energy_distribution_card_t *)obj;
    card->config = config;
    card->has_title = config->title && config->title[0] != '\0';
    if (card->has_title) {
        lv_label_set_text(card->title, config->title);
        energy_set_hidden(card->title, false);
    }
    ha_energy_distribution_card_update(obj, NULL);
    return obj;
}

typedef struct {
    double scale;
    const char *unit;
} energy_display_unit_t;

static energy_display_unit_t energy_select_display_unit(double max_kwh)
{
    if (max_kwh < 1.0) {
        return (energy_display_unit_t){ .scale = 1000.0, .unit = "Wh" };
    }
    if (max_kwh >= 1000000000.0) {
        return (energy_display_unit_t){ .scale = 0.000000001, .unit = "TWh" };
    }
    if (max_kwh >= 1000000.0) {
        return (energy_display_unit_t){ .scale = 0.000001, .unit = "GWh" };
    }
    if (max_kwh >= 1000.0) {
        return (energy_display_unit_t){ .scale = 0.001, .unit = "MWh" };
    }
    return (energy_display_unit_t){ .scale = 1.0, .unit = "kWh" };
}

static uint8_t energy_short_fraction_digits(double value)
{
    const double magnitude = fabs(value);
    if (magnitude < 10.0) return 2;
    if (magnitude < 100.0) return 1;
    return 0;
}

static void energy_format_metric(char *output, size_t output_size,
                                 double value, const char *unit,
                                 bool fixed_precision, uint8_t precision)
{
    char number[48] = {0};
    const uint8_t digits = fixed_precision
                               ? precision
                               : energy_short_fraction_digits(value);
    const i18n_number_options_t options = {
        true,
        fixed_precision ? I18N_NUMBER_FRACTION_FIXED
                        : I18N_NUMBER_FRACTION_MAXIMUM,
        digits,
    };
    if (!i18n_format_number_double(number, sizeof(number), value, &options)) {
        snprintf(number, sizeof(number), "%.*f", digits, value);
    }
    snprintf(output, output_size, "%s%s%s", number,
             unit && unit[0] ? " " : "", unit && unit[0] ? unit : "");
}

static void energy_node_set_single(energy_node_t *node,
                                   double value, const char *unit,
                                   bool fixed_precision, uint8_t precision)
{
    char text[80] = {0};
    energy_format_metric(text, sizeof(text), value, unit,
                         fixed_precision, precision);
    lv_label_set_text(node->value, text);
    lv_label_set_text(node->secondary, "");
    energy_set_hidden(node->primary_arrow, true);
    energy_set_hidden(node->secondary_arrow, true);
    lv_obj_set_width(node->value, 120);
    lv_obj_set_style_text_align(node->value, LV_TEXT_ALIGN_CENTER, 0);
    lv_obj_align(node->icon, LV_ALIGN_TOP_MID, 0, 14);
    lv_obj_align(node->value, LV_ALIGN_TOP_MID, 0, 43);
    energy_set_hidden(node->icon_aux, true);
}

static void energy_node_fit_single_value_right(ha_energy_distribution_card_t *card,
                                                energy_node_t *node)
{
    (void)card;
    const char *text = lv_label_get_text(node->value);
    lv_text_attributes_t attributes;
    lv_text_attributes_init(&attributes);
    const int32_t text_width = lv_text_get_width(text, strlen(text),
                                                 ha_ui_font_regular(12),
                                                 &attributes);
    /* Keep the value inside the Gas circle's object tree, matching HA's
     * `.gas .circle` structure. Anchor its right edge to the circle so the
     * compact ESP layout preserves the complete unit at the card boundary. */
    int32_t width = LV_MAX(ENERGY_CARD_CIRCLE_SIZE,
                           text_width + ENERGY_CARD_VALUE_TEXT_PAD);
    width = LV_MIN(width,
                   ENERGY_CARD_CIRCLE_SIZE + 2 * ENERGY_CARD_GAS_EXT_DRAW_SIZE);
    lv_obj_set_width(node->value, width);
    lv_obj_set_style_text_align(node->value, LV_TEXT_ALIGN_CENTER, 0);
    lv_obj_align(node->value, LV_ALIGN_TOP_RIGHT, 0, 43);
}

static void energy_node_set_pair(energy_node_t *node,
                                 const char *primary_arrow,
                                 double primary,
                                 const char *secondary_arrow,
                                 double secondary,
                                 const char *unit)
{
    char metric[64] = {0};
    energy_format_metric(metric, sizeof(metric), primary, unit, false, 0);
    lv_label_set_text(node->value, metric);
    energy_format_metric(metric, sizeof(metric), secondary, unit, false, 0);
    lv_label_set_text(node->secondary, metric);
    lv_label_set_text(node->primary_arrow, primary_arrow);
    lv_label_set_text(node->secondary_arrow, secondary_arrow);
    energy_set_hidden(node->primary_arrow, false);
    energy_set_hidden(node->secondary_arrow, false);
    lv_obj_set_width(node->value, 64);
    lv_obj_set_width(node->secondary, 64);
    lv_obj_set_style_text_align(node->value, LV_TEXT_ALIGN_LEFT, 0);
    lv_obj_set_style_text_align(node->secondary, LV_TEXT_ALIGN_LEFT, 0);
    lv_obj_align(node->icon, LV_ALIGN_TOP_MID, 0, 6);
    /* The 12 px MDI subset has a 9 px line height while MiSans 12 uses a
     * taller line box. Offset the glyphs so their visual centers align. */
    lv_obj_align(node->primary_arrow, LV_ALIGN_TOP_LEFT, 3, 34);
    lv_obj_align(node->value, LV_ALIGN_TOP_LEFT, 16, 30);
    lv_obj_align(node->secondary_arrow, LV_ALIGN_TOP_LEFT, 3, 51);
    lv_obj_align(node->secondary, LV_ALIGN_TOP_LEFT, 16, 47);
}

static const char *energy_battery_icon_for_soc(double soc)
{
    /* Match Home Assistant's batteryLevelIconPath(): critically low battery
     * uses the alert variant instead of the regular 10% icon. */
    if (soc <= 5.0) {
        return MDI_SYMBOL_BATTERY_ALERT_VARIANT_OUTLINE;
    }

    int level = (int)lround(soc / 10.0) * 10;
    if (level < 10) level = 10;
    if (level > 100) level = 100;
    switch (level) {
    case 10: return MDI_SYMBOL_BATTERY_10;
    case 20: return MDI_SYMBOL_BATTERY_20;
    case 30: return MDI_SYMBOL_BATTERY_30;
    case 40: return MDI_SYMBOL_BATTERY_40;
    case 50: return MDI_SYMBOL_BATTERY_50;
    case 60: return MDI_SYMBOL_BATTERY_60;
    case 70: return MDI_SYMBOL_BATTERY_70;
    case 80: return MDI_SYMBOL_BATTERY_80;
    case 90: return MDI_SYMBOL_BATTERY_90;
    case 100:
    default:
        return MDI_SYMBOL_BATTERY;
    }
}

static void energy_distribution_set_status(
    ha_energy_distribution_card_t *card, const char *text)
{
    energy_flow_dots_stop(card);
    ui_i18n_label_set_text(card->status, text);
    energy_set_hidden(card->status, false);
    energy_set_hidden(card->content, true);
    card->natural_height = ENERGY_CARD_STATUS_HEIGHT +
                           (card->has_title ? ENERGY_CARD_TITLE_HEIGHT : 0);
    lv_obj_set_height((lv_obj_t *)card, card->natural_height);
}

static void energy_node_set_visible(energy_node_t *node, bool visible)
{
    node->visible = visible;
    energy_set_hidden(node->container, !visible);
}

static int32_t energy_normalize_angle(int32_t angle)
{
    while (angle < 0) angle += 360;
    while (angle >= 360) angle -= 360;
    return angle;
}

static void energy_home_arcs_update(ha_energy_distribution_card_t *card,
                                    const ha_energy_distribution_snapshot_t *s)
{
    const double grid_to_home = fmax(0.0, s->grid_to_home);
    double values[ENERGY_CARD_ARC_COUNT] = {
        fmax(0.0, s->solar_to_home),
        fmax(0.0, s->battery_to_home),
        s->has_low_carbon ? fmax(0.0, s->used_low_carbon) : grid_to_home,
        s->has_low_carbon ? fmax(0.0, s->used_high_carbon) : 0.0,
    };
    const uint32_t colors[ENERGY_CARD_ARC_COUNT] = {
        ENERGY_COLOR_SOLAR,
        ENERGY_COLOR_BATTERY_OUT,
        s->has_low_carbon ? ENERGY_COLOR_LOW_CARBON : ENERGY_COLOR_GRID,
        ENERGY_COLOR_GRID,
    };
    /* The stitching order on the ring, with elements being the indices of the arc objects. */
    const uint8_t ring_order[ENERGY_CARD_ARC_COUNT] = { 3, 2, 1, 0 };
    double ring_total = 0.0;
    for (size_t i = 0; i < ENERGY_CARD_ARC_COUNT; i++) {
        if (values[i] <= 0.000001) values[i] = 0.0;
        ring_total += values[i];
    }
    lv_obj_set_style_border_width(card->nodes[ENERGY_NODE_HOME].circle,
                                  ring_total > 0.000001 ? 0 : 2, 0);
    double cumulative = 0.0;
    int32_t previous = 0;
    for (size_t i = 0; i < ENERGY_CARD_ARC_COUNT; i++) {
        const uint8_t index = ring_order[i];
        lv_obj_t *arc = card->home_arcs[index];
        if (ring_total <= 0.000001 || values[index] <= 0.0) {
            energy_set_hidden(arc, true);
            continue;
        }
        cumulative += values[index];
        /* Two adjacent segments share the same rounded boundary, making sure they fit together without gaps or overlaps. */
        const int32_t boundary =
            (int32_t)lround(cumulative * 360.0 / ring_total);
        int32_t start = energy_normalize_angle(previous);
        int32_t end = energy_normalize_angle(boundary);
        if (boundary - previous >= 360) {
            /* For just one segment, the whole circle is drawn. LVGL uses start=0 and end=360 to represent a complete ring. */
            start = 0;
            end = 360;
        } else if (start == end) {
            /* If the arc length is less than 1°, keep it at 1° to prevent LVGL from treating equal start and end angles as an empty arc. */
            end = energy_normalize_angle(end + 1);
        }
        lv_arc_set_angles(arc, start, end);
        lv_obj_set_style_arc_color(arc, lv_color_hex(colors[index]),
                                   LV_PART_INDICATOR);
        energy_set_hidden(arc, false);
        previous = boundary;
    }
}

static void energy_distribution_render(ha_energy_distribution_card_t *card,
                                       ha_energy_store_t *store)
{
    ha_energy_distribution_card_apply_theme((lv_obj_t *)card);
    if (!store) {
        energy_distribution_set_status(card,
                                       i18n_get(I18N_ENERGY_DATA_UNAVAILABLE));
        return;
    }

    ha_energy_distribution_snapshot_t s = {0};
    if (ha_energy_store_get_distribution_snapshot(store, &s) != ESP_OK) {
        energy_distribution_set_status(card,
                                       i18n_get(I18N_ENERGY_LOAD_FAILED));
        return;
    }
    if (s.status == HA_ENERGY_STORE_ERROR) {
        energy_distribution_set_status(card,
                                       i18n_get(I18N_ENERGY_LOAD_FAILED));
        return;
    }
    if (s.status != HA_ENERGY_STORE_READY) {
        energy_distribution_set_status(card, i18n_get(I18N_ENERGY_LOADING));
        return;
    }

    energy_set_hidden(card->status, true);
    energy_set_hidden(card->content, false);
    energy_node_set_visible(&card->nodes[ENERGY_NODE_GRID], s.has_grid);
    energy_node_set_visible(&card->nodes[ENERGY_NODE_SOLAR], s.has_solar);
    energy_node_set_visible(&card->nodes[ENERGY_NODE_HOME], true);
    energy_node_set_visible(&card->nodes[ENERGY_NODE_BATTERY], s.has_battery);
    energy_node_set_visible(&card->nodes[ENERGY_NODE_GAS], s.has_gas);
    energy_node_set_visible(&card->nodes[ENERGY_NODE_WATER], s.has_water);
    energy_node_set_visible(&card->nodes[ENERGY_NODE_LOW_CARBON],
                            s.has_low_carbon);

    const double max_energy = fmax(
        fmax(fmax(s.grid_import, s.grid_export), s.solar_production),
        fmax(fmax(s.home_total, s.battery_in), s.battery_out));
    const double max_energy_with_low_carbon =
        fmax(max_energy, s.has_low_carbon ? s.low_carbon_energy : 0.0);
    const energy_display_unit_t display_unit =
        energy_select_display_unit(max_energy_with_low_carbon);
    energy_node_set_pair(&card->nodes[ENERGY_NODE_GRID], MDI_SYMBOL_ARROW_LEFT,
                         s.grid_export * display_unit.scale,
                         MDI_SYMBOL_ARROW_RIGHT,
                         s.grid_import * display_unit.scale,
                         display_unit.unit);
    energy_node_set_single(&card->nodes[ENERGY_NODE_SOLAR],
                           s.solar_production * display_unit.scale,
                           display_unit.unit, false, 0);
    energy_node_set_single(&card->nodes[ENERGY_NODE_HOME],
                           s.home_total * display_unit.scale,
                           display_unit.unit, false, 0);
    energy_node_set_pair(&card->nodes[ENERGY_NODE_BATTERY],
                         MDI_SYMBOL_ARROW_DOWN,
                         s.battery_in * display_unit.scale,
                         MDI_SYMBOL_ARROW_UP,
                         s.battery_out * display_unit.scale,
                         display_unit.unit);
    energy_node_set_single(&card->nodes[ENERGY_NODE_GAS], s.gas_usage,
                           s.gas_unit, s.has_gas_display_precision,
                           s.gas_display_precision);
    energy_node_fit_single_value_right(card,
                                       &card->nodes[ENERGY_NODE_GAS]);
    energy_node_set_single(&card->nodes[ENERGY_NODE_WATER], s.water_usage,
                           s.water_unit, false, 0);
    energy_node_set_single(&card->nodes[ENERGY_NODE_LOW_CARBON],
                           s.low_carbon_energy * display_unit.scale,
                           display_unit.unit, false, 0);

    if (s.home_name[0]) {
        lv_label_set_text(card->nodes[ENERGY_NODE_HOME].name, s.home_name);
    } else {
        lv_label_set_text(card->nodes[ENERGY_NODE_HOME].name, "Home");
    }
    if (s.has_battery_soc) {
        char soc[24] = {0};
        snprintf(soc, sizeof(soc), "%.0f%%", s.battery_soc);
        energy_node_t *battery = &card->nodes[ENERGY_NODE_BATTERY];
        lv_label_set_text(battery->icon,
                          energy_battery_icon_for_soc(s.battery_soc));
        lv_obj_set_style_text_font(battery->icon, &ha_font_mdi_20, 0);
        lv_obj_set_width(battery->icon, 24);
        lv_obj_align(battery->icon, LV_ALIGN_TOP_MID, -14, 6);
        lv_label_set_text(battery->icon_aux, soc);
        energy_set_hidden(battery->icon_aux, false);
        lv_obj_align(battery->icon_aux, LV_ALIGN_TOP_MID, 13, 8);
    } else {
        energy_node_t *battery = &card->nodes[ENERGY_NODE_BATTERY];
        lv_label_set_text(battery->icon, MDI_SYMBOL_BATTERY_HIGH);
        lv_obj_set_style_text_font(battery->icon, &ha_font_mdi_20, 0);
        lv_obj_set_width(battery->icon, LV_PCT(100));
        lv_obj_align(battery->icon, LV_ALIGN_TOP_MID, 0, 6);
        energy_set_hidden(battery->icon_aux, true);
    }
    energy_home_arcs_update(card, &s);
    card->battery_to_grid_active = energy_flow_is_visible(s.battery_to_grid);
    energy_distribution_layout(card);
    energy_flow_dots_update(card, &s);
}

static void energy_line_hide(ha_energy_distribution_card_t *card,
                             size_t index)
{
    card->line_point_counts[index] = 0;
    card->line_total_lengths[index] = 0.0f;
    energy_set_hidden(card->lines[index], true);
}

static void energy_line_show(ha_energy_distribution_card_t *card,
                             size_t index, size_t point_count,
                             uint32_t color)
{
    if (point_count < 2 || point_count > ENERGY_CARD_LINE_MAX_POINTS) {
        energy_line_hide(card, index);
        return;
    }
    lv_line_set_points(card->lines[index], card->line_points[index],
                       point_count);
    card->line_point_counts[index] = (uint8_t)point_count;
    card->line_total_lengths[index] = 0.0f;
    for (size_t i = 0; i + 1 < point_count; i++) {
        const float dx = (float)(card->line_points[index][i + 1].x -
                                 card->line_points[index][i].x);
        const float dy = (float)(card->line_points[index][i + 1].y -
                                 card->line_points[index][i].y);
        const float length = hypotf(dx, dy);
        card->line_segment_lengths[index][i] = length;
        card->line_total_lengths[index] += length;
    }
    lv_obj_set_style_line_color(card->lines[index], lv_color_hex(color), 0);
    energy_set_hidden(card->lines[index], false);
}

static bool energy_flow_is_visible(double value)
{
    /* Match HA: differences that round to 0 Wh at three decimals are noise. */
    return isfinite(value) && lround(value * 1000.0) > 0;
}

static bool energy_resource_flow_is_visible(double value)
{
    /* HA treats Gas and Water usage as active for any positive value. */
    return isfinite(value) && value > 0.0;
}

static uint32_t energy_flow_duration_ms(double value, double total)
{
    if (!energy_flow_is_visible(value) || total <= 0.0) {
        return ENERGY_CARD_FLOW_MAX_DURATION_MS;
    }
    const double duration = 6000.0 - (value / total) * 5000.0;
    return (uint32_t)lround(fmin((double)ENERGY_CARD_FLOW_MAX_DURATION_MS,
                                fmax((double)ENERGY_CARD_FLOW_MIN_DURATION_MS,
                                     duration)));
}

static void energy_flow_dot_place(ha_energy_distribution_card_t *card,
                                  energy_flow_dot_t *dot)
{
    const size_t line = dot->line_index;
    const size_t point_count = card->line_point_counts[line];
    const float total_length = card->line_total_lengths[line];
    if (!dot->active || point_count < 2 || total_length <= 0.0f ||
        dot->duration_ms == 0) {
        energy_set_hidden(dot->obj, true);
        return;
    }

    float progress = (float)dot->elapsed_ms / (float)dot->duration_ms;
    if (dot->reverse) progress = 1.0f - progress;
    float remaining = progress * total_length;
    size_t segment = 0;
    while (segment + 1 < point_count - 1 &&
           remaining > card->line_segment_lengths[line][segment]) {
        remaining -= card->line_segment_lengths[line][segment];
        segment++;
    }

    const float segment_length =
        card->line_segment_lengths[line][segment];
    const float ratio = segment_length > 0.0f
                            ? fminf(1.0f, remaining / segment_length)
                            : 0.0f;
    const lv_point_precise_t start = card->line_points[line][segment];
    const lv_point_precise_t end = card->line_points[line][segment + 1];
    const float x = (float)start.x + ((float)end.x - (float)start.x) * ratio;
    const float y = (float)start.y + ((float)end.y - (float)start.y) * ratio;
    const int32_t dot_x = (int32_t)lroundf(x) - dot->size / 2;
    const int32_t dot_y = (int32_t)lroundf(y) - dot->size / 2;
    if (lv_obj_get_x(dot->obj) != dot_x || lv_obj_get_y(dot->obj) != dot_y) {
        lv_obj_set_pos(dot->obj, dot_x, dot_y);
    }
    if (lv_obj_has_flag(dot->obj, LV_OBJ_FLAG_HIDDEN)) {
        energy_set_hidden(dot->obj, false);
    }
}

static uint8_t energy_electric_flow_dot_size(int32_t card_width,
                                             bool high_lines)
{
    /* HA uses the SVG path CTM and computes `2 * scale + 4px`. Its main
     * `.lines` box has 16 px horizontal padding, while `.flow` subtracts the
     * two 80 px node columns and is capped at 340 px. The 100x100 viewBox uses
     * `xMidYMid slice`, so the larger axis determines the effective scale. */
    float flow_width = (float)(card_width -
                               ENERGY_CARD_HA_LINES_HORIZONTAL_PADDING -
                               ENERGY_CARD_HA_LINES_NODE_SPACE);
    flow_width = fminf((float)ENERGY_CARD_HA_FLOW_MAX_WIDTH,
                       fmaxf(0.0f, flow_width));
    const float flow_height = high_lines
                                  ? ENERGY_CARD_HA_FLOW_HEIGHT_HIGH
                                  : ENERGY_CARD_HA_FLOW_HEIGHT_NORMAL;
    const float scale = fmaxf(flow_width /
                                  ENERGY_CARD_HA_FLOW_VIEWBOX_SIZE,
                              flow_height /
                                  ENERGY_CARD_HA_FLOW_VIEWBOX_SIZE);
    const int32_t size = (int32_t)lroundf(2.0f * scale) +
                         ENERGY_CARD_HA_FLOW_DOT_STROKE_SIZE;
    return (uint8_t)LV_CLAMP(ENERGY_CARD_RESOURCE_FLOW_DOT_SIZE, size,
                             ENERGY_CARD_HA_FLOW_DOT_MAX_SIZE);
}

static void energy_flow_dots_resize(ha_energy_distribution_card_t *card,
                                    int32_t card_width,
                                    bool high_lines)
{
    const uint8_t size =
        energy_electric_flow_dot_size(card_width, high_lines);
    card->electric_flow_dot_size = size;
    for (size_t i = 0; i < ENERGY_FLOW_GAS; i++) {
        energy_flow_dot_t *dot = &card->flow_dots[i];
        if (dot->size == size) continue;
        dot->size = size;
        lv_obj_set_size(dot->obj, size, size);
        if (dot->active) energy_flow_dot_place(card, dot);
    }
}

static void energy_flow_dot_configure(ha_energy_distribution_card_t *card,
                                      size_t flow_index,
                                      size_t line_index,
                                      bool active,
                                      uint32_t duration_ms,
                                      bool reverse,
                                      uint32_t color)
{
    energy_flow_dot_t *dot = &card->flow_dots[flow_index];
    active = active && card->line_point_counts[line_index] >= 2;
    if (!active) {
        dot->active = false;
        energy_set_hidden(dot->obj, true);
        return;
    }

    const bool same_path = dot->active && dot->line_index == line_index &&
                           dot->reverse == reverse;
    if (same_path && dot->duration_ms > 0 && duration_ms > 0) {
        dot->elapsed_ms = (uint32_t)(((uint64_t)dot->elapsed_ms * duration_ms) /
                                    dot->duration_ms);
    } else {
        dot->elapsed_ms = 0;
    }
    dot->line_index = (uint8_t)line_index;
    dot->reverse = reverse;
    dot->size = line_index >= ENERGY_LINE_GAS_STUB
                    ? ENERGY_CARD_RESOURCE_FLOW_DOT_SIZE
                    : card->electric_flow_dot_size;
    dot->duration_ms = duration_ms;
    dot->active = true;
    lv_obj_set_size(dot->obj, dot->size, dot->size);
    lv_obj_set_style_bg_color(dot->obj, lv_color_hex(color), 0);
    energy_flow_dot_place(card, dot);
}

static void energy_flow_dots_stop(ha_energy_distribution_card_t *card)
{
    for (size_t i = 0; i < ENERGY_CARD_FLOW_DOT_COUNT; i++) {
        card->flow_dots[i].active = false;
        energy_set_hidden(card->flow_dots[i].obj, true);
    }
    card->flow_last_tick = 0;
    if (card->flow_timer) lv_timer_pause(card->flow_timer);
}

static void energy_flow_dots_update(
    ha_energy_distribution_card_t *card,
    const ha_energy_distribution_snapshot_t *s)
{
    const double flows[8] = {
        fmax(0.0, s->solar_to_grid),
        fmax(0.0, s->solar_to_home),
        fmax(0.0, s->grid_to_home),
        fmax(0.0, s->home_to_grid),
        fmax(0.0, s->solar_to_battery),
        fmax(0.0, s->battery_to_home),
        fmax(0.0, s->grid_to_battery),
        fmax(0.0, s->battery_to_grid),
    };
    double total = 0.0;
    for (size_t i = 0; i < 8; i++) total += flows[i];

    energy_flow_dot_configure(card, ENERGY_FLOW_SOLAR_GRID,
                              ENERGY_LINE_SOLAR_GRID,
                              energy_flow_is_visible(flows[0]),
                              energy_flow_duration_ms(flows[0], total), false,
                              ENERGY_COLOR_RETURN);
    energy_flow_dot_configure(card, ENERGY_FLOW_SOLAR_HOME,
                              ENERGY_LINE_SOLAR_HOME,
                              energy_flow_is_visible(flows[1]),
                              energy_flow_duration_ms(flows[1], total), false,
                              ENERGY_COLOR_SOLAR);
    energy_flow_dot_configure(card, ENERGY_FLOW_GRID_HOME,
                              ENERGY_LINE_GRID_HOME,
                              energy_flow_is_visible(flows[2]),
                              energy_flow_duration_ms(flows[2], total), false,
                              ENERGY_COLOR_GRID);
    energy_flow_dot_configure(card, ENERGY_FLOW_HOME_GRID,
                              ENERGY_LINE_GRID_HOME,
                              energy_flow_is_visible(flows[3]),
                              energy_flow_duration_ms(flows[3], total), true,
                              ENERGY_COLOR_RETURN);
    energy_flow_dot_configure(card, ENERGY_FLOW_SOLAR_BATTERY,
                              ENERGY_LINE_SOLAR_BATTERY,
                              energy_flow_is_visible(flows[4]),
                              energy_flow_duration_ms(flows[4], total), false,
                              ENERGY_COLOR_BATTERY_IN);
    energy_flow_dot_configure(card, ENERGY_FLOW_BATTERY_HOME,
                              ENERGY_LINE_BATTERY_HOME,
                              energy_flow_is_visible(flows[5]),
                              energy_flow_duration_ms(flows[5], total), false,
                              ENERGY_COLOR_BATTERY_OUT);
    energy_flow_dot_configure(card, ENERGY_FLOW_GRID_BATTERY,
                              ENERGY_LINE_GRID_BATTERY,
                              energy_flow_is_visible(flows[6]),
                              energy_flow_duration_ms(flows[6], total), false,
                              ENERGY_COLOR_GRID);
    energy_flow_dot_configure(card, ENERGY_FLOW_BATTERY_GRID,
                              ENERGY_LINE_GRID_BATTERY,
                              energy_flow_is_visible(flows[7]),
                              energy_flow_duration_ms(flows[7], total), true,
                              ENERGY_COLOR_RETURN);
    const double gas_usage = fmax(0.0, s->gas_usage);
    energy_flow_dot_configure(card, ENERGY_FLOW_GAS,
                              ENERGY_LINE_GAS_STUB,
                              energy_resource_flow_is_visible(gas_usage),
                              ENERGY_CARD_RESOURCE_FLOW_DURATION_MS, false,
                              ENERGY_COLOR_GAS);
    const double water_usage = fmax(0.0, s->water_usage);
    energy_flow_dot_configure(card, ENERGY_FLOW_WATER,
                              ENERGY_LINE_WATER_STUB,
                              energy_resource_flow_is_visible(water_usage),
                              ENERGY_CARD_RESOURCE_FLOW_DURATION_MS,
                              card->water_at_bottom, ENERGY_COLOR_WATER);

    bool has_active = false;
    for (size_t i = 0; i < ENERGY_CARD_FLOW_DOT_COUNT; i++) {
        if (card->flow_dots[i].active) {
            has_active = true;
            break;
        }
    }
    if (card->flow_timer) {
        if (has_active) {
            card->flow_last_tick = lv_tick_get();
            lv_timer_resume(card->flow_timer);
        } else {
            card->flow_last_tick = 0;
            lv_timer_pause(card->flow_timer);
        }
    }
}

static void energy_flow_dot_timer_cb(lv_timer_t *timer)
{
    ha_energy_distribution_card_t *card = lv_timer_get_user_data(timer);
    if (!card) return;

    const uint32_t now = lv_tick_get();
    uint32_t elapsed = card->flow_last_tick ? now - card->flow_last_tick
                                            : ENERGY_CARD_FLOW_TIMER_PERIOD_MS;
    card->flow_last_tick = now;
    if (!lv_obj_is_visible((lv_obj_t *)card)) return;
    /* Avoid a large visual jump after the LVGL thread was temporarily busy. */
    elapsed = LV_MIN(elapsed, 250U);

    for (size_t i = 0; i < ENERGY_CARD_FLOW_DOT_COUNT; i++) {
        energy_flow_dot_t *dot = &card->flow_dots[i];
        if (!dot->active || dot->duration_ms == 0) continue;
        dot->elapsed_ms = (dot->elapsed_ms + elapsed) % dot->duration_ms;
        energy_flow_dot_place(card, dot);
    }
}

static void energy_node_position(ha_energy_distribution_card_t *card,
                                 energy_node_id_t id,
                                 int32_t x, int32_t y,
                                 bool label_above)
{
    energy_node_t *node = &card->nodes[id];
    node->x = x;
    node->y = y;
    node->circle_y = label_above ? 20 : 0;
    lv_obj_set_pos(node->container, x, y);
    lv_obj_align(node->circle, LV_ALIGN_TOP_MID, 0, node->circle_y);
    lv_obj_align(node->name, LV_ALIGN_TOP_MID, 0,
                 label_above ? 0 : 82);
}

static int32_t energy_node_center_x(const energy_node_t *node)
{
    return node->x + ENERGY_CARD_NODE_WIDTH / 2;
}

static int32_t energy_node_center_y(const energy_node_t *node)
{
    return node->y + node->circle_y + ENERGY_CARD_CIRCLE_SIZE / 2;
}

static int32_t energy_node_circle_left(const energy_node_t *node)
{
    return node->x + (ENERGY_CARD_NODE_WIDTH - ENERGY_CARD_CIRCLE_SIZE) / 2;
}

static int32_t energy_node_circle_right(const energy_node_t *node)
{
    return energy_node_circle_left(node) + ENERGY_CARD_CIRCLE_SIZE;
}

static int32_t energy_node_circle_top(const energy_node_t *node)
{
    return node->y + node->circle_y;
}

static int32_t energy_node_circle_bottom(const energy_node_t *node)
{
    return energy_node_circle_top(node) + ENERGY_CARD_CIRCLE_SIZE;
}

static void energy_append_cubic(lv_point_precise_t *points,
                                size_t *point_count,
                                lv_point_precise_t p0,
                                lv_point_precise_t p1,
                                lv_point_precise_t p2,
                                lv_point_precise_t p3)
{
    const size_t segments = 5;
    for (size_t i = 1; i <= segments &&
                       *point_count < ENERGY_CARD_LINE_MAX_POINTS; i++) {
        const double t = (double)i / (double)segments;
        const double one_minus_t = 1.0 - t;
        const double x = one_minus_t * one_minus_t * one_minus_t * p0.x +
                         3.0 * one_minus_t * one_minus_t * t * p1.x +
                         3.0 * one_minus_t * t * t * p2.x +
                         t * t * t * p3.x;
        const double y = one_minus_t * one_minus_t * one_minus_t * p0.y +
                         3.0 * one_minus_t * one_minus_t * t * p1.y +
                         3.0 * one_minus_t * t * t * p2.y +
                         t * t * t * p3.y;
        points[(*point_count)++] = (lv_point_precise_t){
            .x = (lv_value_precise_t)lround(x),
            .y = (lv_value_precise_t)lround(y),
        };
    }
}

static void energy_distribution_layout_lines(
    ha_energy_distribution_card_t *card, int32_t width, int32_t height,
    bool water_at_bottom)
{
    for (size_t i = 0; i < ENERGY_CARD_LINE_COUNT; i++) {
        lv_obj_set_size(card->lines[i], width, height);
        energy_line_hide(card, i);
    }

    const energy_node_t *grid = &card->nodes[ENERGY_NODE_GRID];
    const energy_node_t *solar = &card->nodes[ENERGY_NODE_SOLAR];
    const energy_node_t *home = &card->nodes[ENERGY_NODE_HOME];
    const energy_node_t *battery = &card->nodes[ENERGY_NODE_BATTERY];
    const energy_node_t *gas = &card->nodes[ENERGY_NODE_GAS];
    const energy_node_t *water = &card->nodes[ENERGY_NODE_WATER];
    const energy_node_t *low_carbon =
        &card->nodes[ENERGY_NODE_LOW_CARBON];

    if (grid->visible && home->visible) {
        card->line_points[ENERGY_LINE_GRID_HOME][0] =
            (lv_point_precise_t){ energy_node_circle_right(grid),
                                  energy_node_center_y(grid) };
        card->line_points[ENERGY_LINE_GRID_HOME][1] =
            (lv_point_precise_t){ energy_node_circle_left(home),
                                  energy_node_center_y(home) };
        energy_line_show(card, ENERGY_LINE_GRID_HOME, 2, ENERGY_COLOR_GRID);
    }

    if (solar->visible && grid->visible) {
        const int32_t sx = energy_node_center_x(solar) - 5;
        const int32_t start_y = energy_node_circle_bottom(solar);
        const int32_t lane_y = energy_node_center_y(grid) - 5;
        lv_point_precise_t *points =
            card->line_points[ENERGY_LINE_SOLAR_GRID];
        size_t count = 0;
        points[count++] = (lv_point_precise_t){ sx, start_y };
        const lv_point_precise_t p0 = { sx, start_y + 15 };
        points[count++] = p0;
        energy_append_cubic(points, &count, p0,
                            (lv_point_precise_t){ sx, lane_y - 8 },
                            (lv_point_precise_t){ sx - 8, lane_y },
                            (lv_point_precise_t){ sx - 28, lane_y });
        points[count++] =
            (lv_point_precise_t){ energy_node_circle_right(grid), lane_y };
        energy_line_show(card, ENERGY_LINE_SOLAR_GRID, count,
                         ENERGY_COLOR_RETURN);
    }

    if (solar->visible && home->visible) {
        const int32_t sx = energy_node_center_x(solar) + 5;
        const int32_t start_y = energy_node_circle_bottom(solar);
        const int32_t lane_y = energy_node_center_y(home) - 5;
        lv_point_precise_t *points =
            card->line_points[ENERGY_LINE_SOLAR_HOME];
        size_t count = 0;
        points[count++] = (lv_point_precise_t){ sx, start_y };
        const lv_point_precise_t p0 = { sx, start_y + 15 };
        points[count++] = p0;
        energy_append_cubic(points, &count, p0,
                            (lv_point_precise_t){ sx, lane_y - 8 },
                            (lv_point_precise_t){ sx + 8, lane_y },
                            (lv_point_precise_t){ sx + 28, lane_y });
        points[count++] =
            (lv_point_precise_t){ energy_node_circle_left(home), lane_y };
        energy_line_show(card, ENERGY_LINE_SOLAR_HOME, count,
                         ENERGY_COLOR_SOLAR);
    }

    if (solar->visible && battery->visible) {
        const int32_t x = energy_node_center_x(solar);
        card->line_points[ENERGY_LINE_SOLAR_BATTERY][0] =
            (lv_point_precise_t){ x, energy_node_circle_bottom(solar) };
        card->line_points[ENERGY_LINE_SOLAR_BATTERY][1] =
            (lv_point_precise_t){ x, energy_node_circle_top(battery) };
        energy_line_show(card, ENERGY_LINE_SOLAR_BATTERY, 2,
                         ENERGY_COLOR_BATTERY_IN);
    }

    if (grid->visible && battery->visible) {
        const int32_t lane_y = energy_node_center_y(grid) + 5;
        const int32_t bx = energy_node_center_x(battery) - 5;
        const int32_t target_y = energy_node_circle_top(battery);
        lv_point_precise_t *points =
            card->line_points[ENERGY_LINE_GRID_BATTERY];
        size_t count = 0;
        points[count++] =
            (lv_point_precise_t){ energy_node_circle_right(grid), lane_y };
        const lv_point_precise_t p0 = { bx - 28, lane_y };
        points[count++] = p0;
        energy_append_cubic(points, &count, p0,
                            (lv_point_precise_t){ bx - 8, lane_y },
                            (lv_point_precise_t){ bx, target_y - 23 },
                            (lv_point_precise_t){ bx, target_y - 15 });
        points[count++] =
            (lv_point_precise_t){ bx, energy_node_circle_top(battery) };
        /* HA path for the grid↔battery is colored based on the */
        energy_line_show(card, ENERGY_LINE_GRID_BATTERY, count,
                         card->battery_to_grid_active ? ENERGY_COLOR_RETURN
                                                      : ENERGY_COLOR_GRID);
    }

    if (battery->visible && home->visible) {
        const int32_t bx = energy_node_center_x(battery) + 5;
        const int32_t start_y = energy_node_circle_top(battery);
        const int32_t lane_y = energy_node_center_y(home) + 5;
        lv_point_precise_t *points =
            card->line_points[ENERGY_LINE_BATTERY_HOME];
        size_t count = 0;
        points[count++] = (lv_point_precise_t){ bx, start_y };
        const lv_point_precise_t p0 = { bx, start_y - 15 };
        points[count++] = p0;
        energy_append_cubic(points, &count, p0,
                            (lv_point_precise_t){ bx, lane_y + 8 },
                            (lv_point_precise_t){ bx + 8, lane_y },
                            (lv_point_precise_t){ bx + 28, lane_y });
        points[count++] =
            (lv_point_precise_t){ energy_node_circle_left(home), lane_y };
        energy_line_show(card, ENERGY_LINE_BATTERY_HOME, count,
                         ENERGY_COLOR_BATTERY_OUT);
    }

    if (gas->visible) {
        const int32_t x = energy_node_center_x(gas);
        card->line_points[ENERGY_LINE_GAS_STUB][0] =
            (lv_point_precise_t){ x, energy_node_circle_bottom(gas) };
        card->line_points[ENERGY_LINE_GAS_STUB][1] =
            (lv_point_precise_t){ x, energy_node_circle_bottom(gas) + 30 };
        energy_line_show(card, ENERGY_LINE_GAS_STUB, 2, ENERGY_COLOR_GAS);
    }

    if (water->visible) {
        const int32_t x = energy_node_center_x(water);
        if (water_at_bottom) {
            card->line_points[ENERGY_LINE_WATER_STUB][0] =
                (lv_point_precise_t){ x, energy_node_circle_top(water) - 30 };
            card->line_points[ENERGY_LINE_WATER_STUB][1] =
                (lv_point_precise_t){ x, energy_node_circle_top(water) };
        } else {
            card->line_points[ENERGY_LINE_WATER_STUB][0] =
                (lv_point_precise_t){ x, energy_node_circle_bottom(water) };
            card->line_points[ENERGY_LINE_WATER_STUB][1] =
                (lv_point_precise_t){ x, energy_node_circle_bottom(water) + 30 };
        }
        energy_line_show(card, ENERGY_LINE_WATER_STUB, 2, ENERGY_COLOR_WATER);
    }

    if (low_carbon->visible && grid->visible) {
        /* Low-carbon shares the Grid column: a static green connector mirrors
         * HA's low-carbon -> grid flow, drawn above the Grid node. */
        const int32_t x = energy_node_center_x(low_carbon);
        card->line_points[ENERGY_LINE_LOW_CARBON_GRID][0] =
            (lv_point_precise_t){ x, energy_node_circle_bottom(low_carbon) };
        card->line_points[ENERGY_LINE_LOW_CARBON_GRID][1] =
            (lv_point_precise_t){ x, energy_node_circle_top(grid) };
        energy_line_show(card, ENERGY_LINE_LOW_CARBON_GRID, 2,
                         ENERGY_COLOR_LOW_CARBON);
    }
}

static void energy_distribution_layout(ha_energy_distribution_card_t *card)
{
    if (lv_obj_has_flag(card->content, LV_OBJ_FLAG_HIDDEN)) return;

    int32_t width = lv_obj_get_content_width((lv_obj_t *)card);
    if (width <= 0) width = 280;
    const int32_t left = 0;
    const int32_t center = (width - ENERGY_CARD_NODE_WIDTH) / 2;
    const int32_t right = width - ENERGY_CARD_NODE_WIDTH;
    const bool has_top = card->nodes[ENERGY_NODE_SOLAR].visible ||
                         card->nodes[ENERGY_NODE_GAS].visible ||
                         card->nodes[ENERGY_NODE_WATER].visible ||
                         card->nodes[ENERGY_NODE_LOW_CARBON].visible;
    const bool water_at_bottom =
        card->nodes[ENERGY_NODE_GAS].visible &&
        card->nodes[ENERGY_NODE_WATER].visible;
    card->water_at_bottom = water_at_bottom;
    const bool has_bottom = card->nodes[ENERGY_NODE_BATTERY].visible ||
                            water_at_bottom;
    const int32_t top_y = 0;
    const int32_t middle_y = has_top ? ENERGY_CARD_TOP_ROW_HEIGHT : 0;
    const int32_t bottom_y = middle_y + ENERGY_CARD_NODE_HEIGHT;

    energy_node_position(card, ENERGY_NODE_GAS, right, top_y, true);
    energy_node_position(card, ENERGY_NODE_SOLAR, center, top_y, true);
    energy_node_position(card, ENERGY_NODE_WATER, right,
                         water_at_bottom ? bottom_y : top_y,
                         !water_at_bottom);
    energy_node_position(card, ENERGY_NODE_LOW_CARBON, left, top_y, true);
    energy_node_position(card, ENERGY_NODE_GRID, left, middle_y, false);
    energy_node_position(card, ENERGY_NODE_HOME, right, middle_y, false);
    energy_node_position(card, ENERGY_NODE_BATTERY, center, bottom_y, false);
    energy_set_hidden(card->nodes[ENERGY_NODE_HOME].name,
                      card->nodes[ENERGY_NODE_HOME].visible &&
                          water_at_bottom);

    int32_t content_height = has_top ? ENERGY_CARD_TOP_ROW_HEIGHT : 0;
    /* The bottom edge of the last row's node container inside the content, used to calculate the bottom padding. */
    int32_t last_row_bottom = has_top ? ENERGY_CARD_NODE_HEIGHT : 0;
    if (card->nodes[ENERGY_NODE_GRID].visible ||
        card->nodes[ENERGY_NODE_HOME].visible) {
        content_height = middle_y + ENERGY_CARD_NODE_HEIGHT;
        last_row_bottom = middle_y + ENERGY_CARD_NODE_HEIGHT;
    }
    if (has_bottom) {
        content_height = bottom_y + ENERGY_CARD_BOTTOM_ROW_HEIGHT;
        last_row_bottom = bottom_y + ENERGY_CARD_NODE_HEIGHT;
    }
    content_height += ENERGY_CARD_VERTICAL_PADDING;
    lv_obj_set_height(card->content, content_height);
    /* When untitled, the content is vertically symmetrical: the blank space above the first line is equal to the blank space below the last line (measured from the card’s outer border). 
    * The content origin is below the top border, and since the card height includes both top and bottom borders, you need to subtract the two borders. */
    const int32_t border_width =
        lv_obj_get_style_border_width((lv_obj_t *)card, LV_PART_MAIN);
    const int32_t content_y =
        card->has_title
            ? ENERGY_CARD_TITLE_HEIGHT
            : content_height - last_row_bottom - 2 * border_width;
    lv_obj_set_pos(card->content, 0, content_y);
    energy_distribution_layout_lines(card, width, content_height,
                                     water_at_bottom);
    energy_flow_dots_resize(card, width, has_bottom);

    card->natural_height = content_y + content_height;
    lv_obj_set_height((lv_obj_t *)card, card->natural_height);
}

static void energy_distribution_size_changed_cb(lv_event_t *event)
{
    ha_energy_distribution_card_t *card = lv_event_get_user_data(event);
    if (card) energy_distribution_layout(card);
}

void ha_energy_distribution_card_update(lv_obj_t *obj,
                                        ha_energy_store_t *store)
{
    LV_ASSERT_OBJ(obj, MY_CLASS);
    energy_distribution_render((ha_energy_distribution_card_t *)obj, store);
}

void ha_energy_distribution_card_apply_theme(lv_obj_t *obj)
{
    LV_ASSERT_OBJ(obj, MY_CLASS);
    ha_energy_distribution_card_t *card =
        (ha_energy_distribution_card_t *)obj;
    const screen_theme_palette_t *palette = screen_theme_get_palette();
    lv_obj_set_style_bg_color(obj, lv_color_hex(palette->surface), 0);
    lv_obj_set_style_border_color(obj, lv_color_hex(palette->border), 0);
    lv_obj_set_style_text_color(card->title,
                                lv_color_hex(screen_theme_get() ==
                                                     SCREEN_THEME_LIGHT
                                                 ? 0x141414
                                                 : 0xE1E1E1),
                                0);
    lv_obj_set_style_text_color(card->status,
                                lv_color_hex(palette->text_secondary), 0);

    const uint32_t node_colors[ENERGY_NODE_COUNT] = {
        ENERGY_COLOR_GRID, ENERGY_COLOR_SOLAR,
        ENERGY_COLOR_HOME_RING_DEFAULT, ENERGY_COLOR_BATTERY_OUT,
        ENERGY_COLOR_GAS, ENERGY_COLOR_WATER,
        ENERGY_COLOR_LOW_CARBON,
    };
    for (size_t i = 0; i < ENERGY_NODE_COUNT; i++) {
        energy_node_t *node = &card->nodes[i];
        lv_obj_set_style_bg_color(node->circle,
                                  lv_color_hex(palette->surface), 0);
        lv_obj_set_style_bg_opa(node->circle, LV_OPA_COVER, 0);
        lv_obj_set_style_border_color(node->circle,
                                      lv_color_hex(node_colors[i]), 0);
        lv_obj_set_style_text_color(node->icon,
                                    lv_color_hex(palette->text_primary), 0);
        lv_obj_set_style_text_color(node->icon_aux,
                                    lv_color_hex(palette->text_primary), 0);
        lv_obj_set_style_text_color(node->primary_arrow,
                                    lv_color_hex(palette->text_primary), 0);
        lv_obj_set_style_text_color(node->secondary_arrow,
                                    lv_color_hex(palette->text_primary), 0);
        lv_obj_set_style_text_color(node->value,
                                    lv_color_hex(palette->text_primary), 0);
        lv_obj_set_style_text_color(node->secondary,
                                    lv_color_hex(palette->text_secondary), 0);
        lv_obj_set_style_text_color(node->name,
                                    lv_color_hex(palette->text_secondary), 0);
    }
    lv_obj_set_style_text_color(card->nodes[ENERGY_NODE_GRID].value,
                                lv_color_hex(ENERGY_COLOR_RETURN), 0);
    lv_obj_set_style_text_color(card->nodes[ENERGY_NODE_GRID].primary_arrow,
                                lv_color_hex(ENERGY_COLOR_RETURN), 0);
    lv_obj_set_style_text_color(card->nodes[ENERGY_NODE_GRID].secondary,
                                lv_color_hex(ENERGY_COLOR_GRID), 0);
    lv_obj_set_style_text_color(card->nodes[ENERGY_NODE_GRID].secondary_arrow,
                                lv_color_hex(ENERGY_COLOR_GRID), 0);
    lv_obj_set_style_text_color(card->nodes[ENERGY_NODE_BATTERY].value,
                                lv_color_hex(ENERGY_COLOR_BATTERY_IN), 0);
    lv_obj_set_style_text_color(card->nodes[ENERGY_NODE_BATTERY].primary_arrow,
                                lv_color_hex(ENERGY_COLOR_BATTERY_IN), 0);
    lv_obj_set_style_text_color(card->nodes[ENERGY_NODE_BATTERY].secondary,
                                lv_color_hex(ENERGY_COLOR_BATTERY_OUT), 0);
    lv_obj_set_style_text_color(card->nodes[ENERGY_NODE_BATTERY].secondary_arrow,
                                lv_color_hex(ENERGY_COLOR_BATTERY_OUT), 0);
    lv_obj_set_style_text_color(card->nodes[ENERGY_NODE_LOW_CARBON].icon,
                                lv_color_hex(ENERGY_COLOR_LOW_CARBON), 0);
    energy_distribution_layout(card);
}

int32_t ha_energy_distribution_card_get_natural_height(lv_obj_t *obj)
{
    LV_ASSERT_OBJ(obj, MY_CLASS);
    return ((ha_energy_distribution_card_t *)obj)->natural_height;
}
