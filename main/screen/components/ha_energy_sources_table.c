#include "ha_energy_sources_table.h"

#include <math.h>
#include <stdio.h>
#include <string.h>

#include "app.h"
#include "assets/ha_ui_assets.h"
#include "ha_entity_store.h"
#include "ha_ui_font.h"
#include "i18n.h"
#include "lvgl_private.h"
#include "screen_theme.h"

#define MY_CLASS (&ha_energy_sources_table_class)

#define ENERGY_TABLE_MAX_ROWS 40U
#define ENERGY_TABLE_TITLE_PAD_TOP 16
#define ENERGY_TABLE_HEADER_HEIGHT 56
#define ENERGY_TABLE_ROW_HEIGHT 52
#define ENERGY_TABLE_BULLET_CELL_WIDTH 48
#define ENERGY_TABLE_BULLET_WIDTH 32
#define ENERGY_TABLE_BULLET_HEIGHT 16
#define ENERGY_TABLE_SOURCE_MIN_WIDTH 100
#define ENERGY_TABLE_NUMERIC_MIN_WIDTH 64
#define ENERGY_TABLE_CELL_PADDING 16
#define ENERGY_TABLE_MAX_FRACTION_DIGITS 2
#define ENERGY_TABLE_TITLE_COLOR_LIGHT 0x141414
#define ENERGY_TABLE_TITLE_COLOR_DARK 0xE1E1E1
#define ENERGY_TABLE_HEADER_COLOR_LIGHT 0x141414
#define ENERGY_TABLE_HEADER_COLOR_DARK 0xE1E1E1
#define ENERGY_TABLE_BODY_COLOR_LIGHT 0x141414
#define ENERGY_TABLE_BODY_COLOR_DARK 0xE1E1E1

typedef struct {
    lv_obj_t obj;
    const screen_energy_sources_table_data_t *config;
    lv_obj_t *title;
    lv_obj_t *table_viewport;
    lv_obj_t *body;
    lv_obj_t *last_row;
    bool last_row_is_total;
    int32_t energy_column_width;
    int32_t cost_column_width;
    int32_t table_min_width;
    int32_t natural_height;
    char currency[HA_ENERGY_CURRENCY_MAX];
} ha_energy_sources_table_t;

typedef struct {
    double primary_value;
    double secondary_value;
    double primary_cost;
    double secondary_cost;
    size_t source_count;
    bool has_primary;
    bool has_secondary;
    bool has_primary_cost;
    bool has_secondary_cost;
    bool has_display_precision;
    uint8_t display_precision;
    char primary_unit[HA_ENERGY_UNIT_MAX];
    char secondary_unit[HA_ENERGY_UNIT_MAX];
} energy_type_total_t;

static void energy_table_constructor(const lv_obj_class_t *class_p, lv_obj_t *obj);
static void energy_table_clear_style(lv_obj_t *obj);
static void energy_table_update_content_width(ha_energy_sources_table_t *table);
static void energy_table_viewport_size_changed_cb(lv_event_t *event);
static uint32_t energy_table_type_mask(ha_energy_source_type_t type);
static const char *energy_table_type_name(ha_energy_source_type_t type);
static lv_color_t energy_table_type_color(ha_energy_source_type_t type,
                                          bool secondary,
                                          size_t color_index);
static void energy_table_format_metric(char *output, size_t output_size,
                                       double value, const char *unit,
                                       bool has_display_precision,
                                       uint8_t display_precision);
static void energy_table_format_cost(char *output, size_t output_size,
                                     double value, const char *currency);
static lv_obj_t *energy_table_create_text(lv_obj_t *parent, const char *text,
                                          const lv_font_t *font,
                                          lv_color_t color);
static int32_t energy_table_measure_numeric_column(const char *text,
                                                   const lv_font_t *font);
static void energy_table_apply_numeric_column_widths(
    ha_energy_sources_table_t *table, size_t row_count, bool show_cost);
static void energy_table_add_row(ha_energy_sources_table_t *table,
                                 const char *name,
                                 ha_energy_source_type_t type,
                                 bool secondary,
                                 size_t color_index,
                                 bool has_value,
                                 double value,
                                 const char *unit,
                                 bool has_display_precision,
                                 uint8_t display_precision,
                                 bool has_cost,
                                 double cost,
                                 bool show_cost,
                                 bool show_bullet,
                                 bool is_total,
                                 size_t *row_count);
static void energy_table_render(ha_energy_sources_table_t *table,
                                ha_energy_store_t *store);

const lv_obj_class_t ha_energy_sources_table_class = {
    .constructor_cb = energy_table_constructor,
    .width_def = 280,
    .height_def = 144,
    .instance_size = sizeof(ha_energy_sources_table_t),
    .base_class = &lv_obj_class,
    .name = "ha_energy_sources_table",
};

lv_obj_t *ha_energy_sources_table_create(
    lv_obj_t *parent, const screen_energy_sources_table_data_t *config)
{
    if (!parent || !config) {
        return NULL;
    }

    lv_obj_t *obj = lv_obj_class_create_obj(MY_CLASS, parent);
    if (!obj) {
        return NULL;
    }
    lv_obj_class_init_obj(obj);
    ((ha_energy_sources_table_t *)obj)->config = config;
    ha_energy_sources_table_update(obj, NULL);
    return obj;
}

void ha_energy_sources_table_update(lv_obj_t *obj, ha_energy_store_t *store)
{
    LV_ASSERT_OBJ(obj, MY_CLASS);
    energy_table_render((ha_energy_sources_table_t *)obj, store);
}

void ha_energy_sources_table_apply_theme(lv_obj_t *obj)
{
    LV_ASSERT_OBJ(obj, MY_CLASS);
    ha_energy_sources_table_t *table = (ha_energy_sources_table_t *)obj;
    const screen_theme_palette_t *palette = screen_theme_get_palette();
    lv_obj_set_style_bg_color(obj, lv_color_hex(palette->surface), 0);
    lv_obj_set_style_border_color(obj, lv_color_hex(palette->border), 0);
    if (table->table_viewport) {
        lv_obj_set_style_bg_color(table->table_viewport,
                                  lv_color_hex(palette->text_secondary),
                                  LV_PART_SCROLLBAR);
        lv_obj_set_style_bg_opa(table->table_viewport, LV_OPA_40,
                                LV_PART_SCROLLBAR);
        lv_obj_set_style_width(table->table_viewport, 3, LV_PART_SCROLLBAR);
        lv_obj_set_style_radius(table->table_viewport, 2, LV_PART_SCROLLBAR);
        lv_obj_set_style_pad_left(table->table_viewport, 12, LV_PART_SCROLLBAR);
        lv_obj_set_style_pad_right(table->table_viewport, 12, LV_PART_SCROLLBAR);
        lv_obj_set_style_pad_bottom(table->table_viewport, 5, LV_PART_SCROLLBAR);
    }
}

int32_t ha_energy_sources_table_get_natural_height(lv_obj_t *obj)
{
    LV_ASSERT_OBJ(obj, MY_CLASS);
    return ((ha_energy_sources_table_t *)obj)->natural_height;
}

static void energy_table_constructor(const lv_obj_class_t *class_p, lv_obj_t *obj)
{
    LV_UNUSED(class_p);
    ha_energy_sources_table_t *table = (ha_energy_sources_table_t *)obj;
    table->natural_height = 144;
    table->energy_column_width = ENERGY_TABLE_NUMERIC_MIN_WIDTH;
    table->cost_column_width = ENERGY_TABLE_NUMERIC_MIN_WIDTH;
    table->table_min_width = ENERGY_TABLE_BULLET_CELL_WIDTH +
                             ENERGY_TABLE_SOURCE_MIN_WIDTH +
                             table->energy_column_width;

    lv_obj_remove_flag(obj, LV_OBJ_FLAG_SCROLLABLE | LV_OBJ_FLAG_CLICKABLE);
    lv_obj_set_width(obj, LV_PCT(100));
    lv_obj_set_style_radius(obj, 12, 0);
    lv_obj_set_style_border_width(obj, 1, 0);
    lv_obj_set_style_bg_opa(obj, LV_OPA_COVER, 0);
    lv_obj_set_style_pad_all(obj, 0, 0);
    lv_obj_set_layout(obj, LV_LAYOUT_FLEX);
    lv_obj_set_flex_flow(obj, LV_FLEX_FLOW_COLUMN);
    lv_obj_set_flex_align(obj, LV_FLEX_ALIGN_START,
                          LV_FLEX_ALIGN_START, LV_FLEX_ALIGN_START);
    lv_obj_set_style_pad_row(obj, 0, 0);

    table->title = lv_label_create(obj);
    lv_obj_add_flag(table->title, LV_OBJ_FLAG_HIDDEN);
    lv_obj_remove_flag(table->title, LV_OBJ_FLAG_CLICKABLE | LV_OBJ_FLAG_SCROLLABLE);
    lv_label_set_long_mode(table->title, LV_LABEL_LONG_DOT);
    lv_obj_set_width(table->title, LV_PCT(100));

    table->table_viewport = lv_obj_create(obj);
    energy_table_clear_style(table->table_viewport);
    lv_obj_set_width(table->table_viewport, LV_PCT(100));
    lv_obj_set_height(table->table_viewport, 42);
    lv_obj_set_scroll_dir(table->table_viewport, LV_DIR_HOR);
    lv_obj_set_scrollbar_mode(table->table_viewport, LV_SCROLLBAR_MODE_AUTO);
    /* CLICKABLE is required for LVGL pointer hit testing. It does not make
     * the read-only card actionable because no click callback is installed;
     * it only allows this viewport to become the horizontal scroll object. */
    lv_obj_add_flag(table->table_viewport,
                    LV_OBJ_FLAG_CLICKABLE |
                        LV_OBJ_FLAG_SCROLLABLE |
                        LV_OBJ_FLAG_SCROLL_CHAIN_VER);
    lv_obj_remove_flag(table->table_viewport,
                       LV_OBJ_FLAG_SCROLL_ELASTIC |
                           LV_OBJ_FLAG_SCROLL_CHAIN_HOR |
                           LV_OBJ_FLAG_CLICK_FOCUSABLE |
                           LV_OBJ_FLAG_GESTURE_BUBBLE);
    lv_obj_add_event_cb(table->table_viewport,
                        energy_table_viewport_size_changed_cb,
                        LV_EVENT_SIZE_CHANGED,
                        table);

    table->body = lv_obj_create(table->table_viewport);
    energy_table_clear_style(table->body);
    lv_obj_remove_flag(table->body, LV_OBJ_FLAG_SCROLLABLE | LV_OBJ_FLAG_CLICKABLE);
    lv_obj_set_size(table->body, LV_PCT(100), LV_SIZE_CONTENT);
    lv_obj_set_layout(table->body, LV_LAYOUT_FLEX);
    lv_obj_set_flex_flow(table->body, LV_FLEX_FLOW_COLUMN);
    lv_obj_set_flex_align(table->body, LV_FLEX_ALIGN_START,
                         LV_FLEX_ALIGN_START, LV_FLEX_ALIGN_START);
    lv_obj_set_style_pad_row(table->body, 0, 0);

    ha_energy_sources_table_apply_theme(obj);
}

static void energy_table_update_content_width(ha_energy_sources_table_t *table)
{
    if (!table || !table->table_viewport || !table->body) return;

    const int32_t viewport_width =
        lv_obj_get_content_width(table->table_viewport);
    const int32_t content_width = LV_MAX(table->table_min_width,
                                         viewport_width);
    if (content_width > 0 && lv_obj_get_width(table->body) != content_width) {
        lv_obj_set_width(table->body, content_width);
    }
}

static void energy_table_viewport_size_changed_cb(lv_event_t *event)
{
    energy_table_update_content_width(lv_event_get_user_data(event));
}

static void energy_table_clear_style(lv_obj_t *obj)
{
    lv_obj_remove_style_all(obj);
    lv_obj_set_style_bg_opa(obj, LV_OPA_TRANSP, 0);
    lv_obj_set_style_border_width(obj, 0, 0);
    lv_obj_set_style_pad_all(obj, 0, 0);
}

static uint32_t energy_table_type_mask(ha_energy_source_type_t type)
{
    switch (type) {
    case HA_ENERGY_SOURCE_GRID: return SCREEN_ENERGY_TYPE_GRID;
    case HA_ENERGY_SOURCE_SOLAR: return SCREEN_ENERGY_TYPE_SOLAR;
    case HA_ENERGY_SOURCE_BATTERY: return SCREEN_ENERGY_TYPE_BATTERY;
    case HA_ENERGY_SOURCE_HOME: return SCREEN_ENERGY_TYPE_HOME;
    case HA_ENERGY_SOURCE_GAS: return SCREEN_ENERGY_TYPE_GAS;
    case HA_ENERGY_SOURCE_WATER: return SCREEN_ENERGY_TYPE_WATER;
    default: return 0;
    }
}

static const char *energy_table_type_name(ha_energy_source_type_t type)
{
    switch (type) {
    case HA_ENERGY_SOURCE_GRID: return "Grid";
    case HA_ENERGY_SOURCE_SOLAR: return "Solar";
    case HA_ENERGY_SOURCE_BATTERY: return "Battery";
    case HA_ENERGY_SOURCE_HOME: return "Home";
    case HA_ENERGY_SOURCE_GAS: return "Gas";
    case HA_ENERGY_SOURCE_WATER: return "Water";
    default: return "Energy";
    }
}

static lv_color_t energy_table_type_color(ha_energy_source_type_t type,
                                          bool secondary,
                                          size_t color_index)
{
    lv_color_t color;
    switch (type) {
    case HA_ENERGY_SOURCE_GRID:
        color = lv_color_hex(secondary
            ? (screen_theme_get() == SCREEN_THEME_DARK ? 0xA280DB : 0x8353D1)
            : 0x488FC2);
        break;
    case HA_ENERGY_SOURCE_SOLAR:
        color = lv_color_hex(0xFF9800); break;
    case HA_ENERGY_SOURCE_BATTERY:
        color = lv_color_hex(secondary ? 0xF06292 : 0x4DB6AC); break;
    case HA_ENERGY_SOURCE_HOME:
        color = lv_color_hex(0x009AC7); break;
    case HA_ENERGY_SOURCE_GAS:
        color = lv_color_hex(0x8E021B); break;
    case HA_ENERGY_SOURCE_WATER:
        color = lv_color_hex(0x00BCD4); break;
    default:
        color = lv_color_hex(0x9E9E9E); break;
    }
    if (color_index == 0) return color;
    const lv_opa_t amount = (lv_opa_t)LV_MIN(color_index * 18U, 80U);
    return screen_theme_get() == SCREEN_THEME_DARK
        ? lv_color_lighten(color, amount) : lv_color_darken(color, amount);
}

static void energy_table_format_metric(char *output, size_t output_size,
                                       double value, const char *unit,
                                       bool has_display_precision,
                                       uint8_t display_precision)
{
    char number[160] = {0};
    const i18n_number_options_t options = {
        true,
        has_display_precision ? I18N_NUMBER_FRACTION_FIXED
                              : I18N_NUMBER_FRACTION_MAXIMUM,
        has_display_precision ? display_precision
                              : ENERGY_TABLE_MAX_FRACTION_DIGITS
    };
    if (!i18n_format_number_double(number, sizeof(number), value, &options)) {
        snprintf(number, sizeof(number), "%.*f",
                 has_display_precision ? display_precision
                                       : ENERGY_TABLE_MAX_FRACTION_DIGITS,
                 value);
    }
    snprintf(output, output_size, "%s%s%s", number,
             unit && unit[0] ? " " : "", unit && unit[0] ? unit : "");
}

static void energy_table_format_cost(char *output, size_t output_size,
                                     double value, const char *currency)
{
    char number[32] = {0};
    const bool is_cny = currency && strcmp(currency, "CNY") == 0;
    const bool negative = signbit(value);
    const double magnitude = negative ? fabs(value) : value;
    energy_table_format_metric(number, sizeof(number), magnitude, "",
                               is_cny, is_cny ? 2 : 0);
    if (is_cny) {
        /* Intl.NumberFormat's English CNY order is sign, currency, magnitude:
         * -CN¥24.04. U+00A5 is present in the bundled MiSans 14 px fonts. */
        snprintf(output, output_size, "%sCN\xC2\xA5%s",
                 negative ? "-" : "", number);
    } else {
        snprintf(output, output_size, "%s%s%s%s",
                 negative ? "-" : "", number,
                 currency && currency[0] ? " " : "",
                 currency && currency[0] ? currency : "");
    }
}

static lv_obj_t *energy_table_create_text(lv_obj_t *parent, const char *text,
                                          const lv_font_t *font,
                                          lv_color_t color)
{
    lv_obj_t *label = lv_label_create(parent);
    lv_label_set_text(label, text ? text : "");
    lv_obj_set_style_text_font(label, font, 0);
    lv_obj_set_style_text_color(label, color, 0);
    return label;
}

static int32_t energy_table_measure_numeric_column(const char *text,
                                                   const lv_font_t *font)
{
    lv_point_t text_size = {0};
    lv_text_get_size(&text_size, text ? text : "", font, 0, 0,
                     LV_COORD_MAX, LV_TEXT_FLAG_NONE);
    return LV_MAX(ENERGY_TABLE_NUMERIC_MIN_WIDTH,
                  text_size.x + ENERGY_TABLE_CELL_PADDING * 2);
}

static void energy_table_apply_numeric_column_widths(
    ha_energy_sources_table_t *table, size_t row_count, bool show_cost)
{
    if (!table || !table->body) {
        return;
    }

    /* Child 0 is the header; the following children are the rendered rows.
     * Applying one measured width to every row mirrors the browser table
     * algorithm, where nowrap numeric columns use their widest content. */
    for (size_t i = 0; i <= row_count; i++) {
        lv_obj_t *row = lv_obj_get_child(table->body, (int32_t)i);
        if (!row) {
            break;
        }
        lv_obj_t *energy_cell = lv_obj_get_child(row, 2);
        if (energy_cell) {
            lv_obj_set_width(energy_cell, table->energy_column_width);
        }
        if (show_cost) {
            lv_obj_t *cost_cell = lv_obj_get_child(row, 3);
            if (cost_cell) {
                lv_obj_set_width(cost_cell, table->cost_column_width);
            }
        }
    }
}

static void energy_table_add_row(ha_energy_sources_table_t *table,
                                 const char *name,
                                 ha_energy_source_type_t type,
                                 bool secondary,
                                 size_t color_index,
                                 bool has_value,
                                 double value,
                                 const char *unit,
                                 bool has_display_precision,
                                 uint8_t display_precision,
                                 bool has_cost,
                                 double cost,
                                 bool show_cost,
                                 bool show_bullet,
                                 bool is_total,
                                 size_t *row_count)
{
    if (!table || !row_count || *row_count >= ENERGY_TABLE_MAX_ROWS ||
        (!has_value && !has_cost)) {
        return;
    }
    const screen_theme_palette_t *palette = screen_theme_get_palette();
    const lv_color_t body_text_color = lv_color_hex(
        screen_theme_get() == SCREEN_THEME_LIGHT
            ? ENERGY_TABLE_BODY_COLOR_LIGHT
            : ENERGY_TABLE_BODY_COLOR_DARK);
    lv_obj_t *row = lv_obj_create(table->body);
    energy_table_clear_style(row);
    lv_obj_remove_flag(row, LV_OBJ_FLAG_SCROLLABLE | LV_OBJ_FLAG_CLICKABLE);
    lv_obj_set_size(row, LV_PCT(100), ENERGY_TABLE_ROW_HEIGHT);
    lv_obj_set_layout(row, LV_LAYOUT_FLEX);
    lv_obj_set_flex_flow(row, LV_FLEX_FLOW_ROW);
    lv_obj_set_flex_align(row, LV_FLEX_ALIGN_START,
                          LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
    lv_obj_set_style_pad_column(row, 0, 0);
    lv_obj_set_style_border_width(row, 1, 0);
    lv_obj_set_style_border_color(row, lv_color_hex(palette->divider), 0);
    lv_obj_set_style_border_side(
        row, is_total ? (LV_BORDER_SIDE_TOP | LV_BORDER_SIDE_BOTTOM)
                      : LV_BORDER_SIDE_BOTTOM, 0);

    lv_obj_t *bullet_cell = lv_obj_create(row);
    energy_table_clear_style(bullet_cell);
    lv_obj_remove_flag(bullet_cell, LV_OBJ_FLAG_SCROLLABLE | LV_OBJ_FLAG_CLICKABLE);
    lv_obj_set_size(bullet_cell, ENERGY_TABLE_BULLET_CELL_WIDTH,
                    ENERGY_TABLE_ROW_HEIGHT);
    if (show_bullet) {
        lv_obj_t *bullet = lv_obj_create(bullet_cell);
        energy_table_clear_style(bullet);
        lv_obj_remove_flag(bullet, LV_OBJ_FLAG_SCROLLABLE | LV_OBJ_FLAG_CLICKABLE);
        lv_obj_set_size(bullet, ENERGY_TABLE_BULLET_WIDTH, ENERGY_TABLE_BULLET_HEIGHT);
        const lv_color_t bullet_color = energy_table_type_color(
            type, secondary, color_index);
        lv_obj_set_style_radius(bullet, 4, 0);
        lv_obj_set_style_border_width(bullet, 1, 0);
        lv_obj_set_style_border_color(bullet, bullet_color, 0);
        lv_obj_set_style_bg_opa(bullet, LV_OPA_50, 0);
        lv_obj_set_style_bg_color(bullet, bullet_color, 0);
        lv_obj_align(bullet, LV_ALIGN_LEFT_MID, ENERGY_TABLE_CELL_PADDING, 0);
    }

    lv_obj_t *name_label = energy_table_create_text(
        row, name, is_total ? ha_ui_font_medium(14) : ha_ui_font_regular(14),
        body_text_color);
    lv_obj_set_width(name_label, ENERGY_TABLE_SOURCE_MIN_WIDTH);
    lv_obj_set_flex_grow(name_label, 1);
    lv_label_set_long_mode(name_label, LV_LABEL_LONG_DOT);
    lv_obj_set_height(name_label, lv_font_get_line_height(ha_ui_font_regular(14)));
    lv_obj_set_style_pad_left(name_label, ENERGY_TABLE_CELL_PADDING, 0);

    char value_text[192] = {0};
    if (has_value) {
        energy_table_format_metric(value_text, sizeof(value_text), value, unit,
                                   has_display_precision, display_precision);
    }
    const lv_font_t *row_font = is_total ? ha_ui_font_medium(14)
                                         : ha_ui_font_regular(14);
    table->energy_column_width = LV_MAX(
        table->energy_column_width,
        energy_table_measure_numeric_column(value_text, row_font));
    lv_obj_t *value_label = energy_table_create_text(
        row, value_text, row_font, body_text_color);
    lv_obj_set_width(value_label, table->energy_column_width);
    lv_obj_set_style_pad_right(value_label, ENERGY_TABLE_CELL_PADDING, 0);
    lv_obj_set_style_text_align(value_label, LV_TEXT_ALIGN_RIGHT, 0);
    lv_label_set_long_mode(value_label, LV_LABEL_LONG_DOT);

    if (show_cost) {
        char cost_text[48] = {0};
        if (has_cost) {
            energy_table_format_cost(cost_text, sizeof(cost_text), cost,
                                     table->currency);
        }
        table->cost_column_width = LV_MAX(
            table->cost_column_width,
            energy_table_measure_numeric_column(cost_text, row_font));
        lv_obj_t *cost_label = energy_table_create_text(
            row, cost_text, row_font, body_text_color);
        lv_obj_set_width(cost_label, table->cost_column_width);
        lv_obj_set_style_pad_right(cost_label, ENERGY_TABLE_CELL_PADDING, 0);
        lv_obj_set_style_text_align(cost_label, LV_TEXT_ALIGN_RIGHT, 0);
        lv_label_set_long_mode(cost_label, LV_LABEL_LONG_DOT);
    }

    table->last_row = row;
    table->last_row_is_total = is_total;
    (*row_count)++;
}

static bool energy_table_has_cost(ha_energy_store_t *store,
                                  const screen_energy_sources_table_data_t *config,
                                  size_t source_count)
{
    for (size_t i = 0; store && i < source_count; i++) {
        ha_energy_source_t source = {0};
        if (ha_energy_store_get_source(store, i, &source) == ESP_OK &&
            (config->types_mask & energy_table_type_mask(source.type)) != 0 &&
            ((source.has_primary && source.primary.has_cost) ||
             (source.has_secondary && source.secondary.has_cost))) {
            return true;
        }
    }
    return false;
}

static void energy_table_accumulate(energy_type_total_t *total,
                                    const ha_energy_source_t *source)
{
    total->source_count++;
    if (source->has_primary && source->primary.has_value) {
        total->primary_value += source->primary.value;
        total->has_primary = true;
        if (!total->primary_unit[0]) {
            strlcpy(total->primary_unit, source->primary.unit,
                    sizeof(total->primary_unit));
        }
    }
    if (source->has_primary && source->primary.has_cost) {
        total->primary_cost += source->primary.cost;
        total->has_primary_cost = true;
    }
    if (source->has_primary && source->primary.has_display_precision) {
        if (!total->has_display_precision ||
            source->primary.display_precision > total->display_precision) {
            total->display_precision = source->primary.display_precision;
        }
        total->has_display_precision = true;
    }
    if (source->has_secondary && source->secondary.has_value) {
        total->secondary_value += source->secondary.value;
        total->has_secondary = true;
        if (!total->secondary_unit[0]) {
            strlcpy(total->secondary_unit, source->secondary.unit,
                    sizeof(total->secondary_unit));
        }
    }
    if (source->has_secondary && source->secondary.has_cost) {
        total->secondary_cost += source->secondary.cost;
        total->has_secondary_cost = true;
    }
}

static void energy_table_metric_name(char *output, size_t output_size,
                                     ha_entity_store_t *entity_store,
                                     const char *home_name,
                                     const ha_energy_source_t *source,
                                     bool secondary)
{
    const ha_energy_metric_t *metric = secondary ? &source->secondary : &source->primary;
    char friendly_name[HA_ENERGY_NAME_MAX] = {0};
    if (entity_store && metric->statistic_id[0]) {
        ha_entity_snapshot_t snapshot = {0};
        if (ha_entity_store_get(entity_store, metric->statistic_id,
                                &snapshot) == ESP_OK &&
            snapshot.friendly_name[0]) {
            strlcpy(friendly_name, snapshot.friendly_name,
                    sizeof(friendly_name));
        }
    }
    const char *fallback = energy_table_type_name(source->type);
    if (source->type == HA_ENERGY_SOURCE_HOME && metric->statistic_id[0]) {
        fallback = metric->statistic_id;
    }
    const char *base = source->name;
    if (!base[0] && source->type == HA_ENERGY_SOURCE_HOME &&
        home_name && home_name[0]) {
        base = home_name;
    }
    if (!base[0] && friendly_name[0]) base = friendly_name;
    if (!base[0] && metric->name[0]) base = metric->name;
    if (!base[0]) base = fallback;
    if (source->type == HA_ENERGY_SOURCE_GRID) {
        snprintf(output, output_size, "%s %s", base,
                 secondary ? "return" : "consumption");
    } else if (source->type == HA_ENERGY_SOURCE_BATTERY) {
        snprintf(output, output_size, "%s %s", base,
                 secondary ? "charged" : "discharged");
    } else {
        strlcpy(output, base, output_size);
    }
}

static void energy_table_add_total_rows(ha_energy_sources_table_t *table,
                                        ha_energy_source_type_t type,
                                        const energy_type_total_t *total,
                                        bool show_cost,
                                        size_t *row_count)
{
    char name[64] = {0};
    snprintf(name, sizeof(name), "%s total", energy_table_type_name(type));
    const bool net_total = type == HA_ENERGY_SOURCE_GRID ||
                           type == HA_ENERGY_SOURCE_BATTERY;
    const double energy = total->primary_value -
                          (net_total ? total->secondary_value : 0.0);
    const double cost = total->primary_cost -
                        (type == HA_ENERGY_SOURCE_GRID ? total->secondary_cost : 0.0);
    const bool has_energy = total->has_primary || (net_total && total->has_secondary);
    const bool has_cost = total->has_primary_cost ||
                          (type == HA_ENERGY_SOURCE_GRID && total->has_secondary_cost);
    const char *unit = total->primary_unit[0]
        ? total->primary_unit : total->secondary_unit;
    energy_table_add_row(table, name, type, false, 0, has_energy, energy, unit,
                         type == HA_ENERGY_SOURCE_GAS &&
                             total->has_display_precision,
                         total->display_precision,
                         has_cost, cost, show_cost,
                         table->config->show_only_totals, true, row_count);
}

static void energy_table_render_ready(ha_energy_sources_table_t *table,
                                      ha_energy_store_t *store,
                                      ha_entity_store_t *entity_store,
                                      const ha_energy_store_snapshot_t *snapshot,
                                      bool show_cost,
                                      size_t *row_count)
{
    static const ha_energy_source_type_t type_order[] = {
        HA_ENERGY_SOURCE_HOME,
        HA_ENERGY_SOURCE_SOLAR,
        HA_ENERGY_SOURCE_BATTERY,
        HA_ENERGY_SOURCE_GRID,
        HA_ENERGY_SOURCE_GAS,
        HA_ENERGY_SOURCE_WATER,
    };
    double combined_cost = 0.0;
    size_t cost_category_count = 0;
    char home_name[HA_ENERGY_NAME_MAX] = {0};
    strlcpy(home_name, snapshot->location_name, sizeof(home_name));
    for (size_t i = 0; i < snapshot->source_count; i++) {
        ha_energy_source_t source = {0};
        if (ha_energy_store_get_source(store, i, &source) == ESP_OK &&
            source.type == HA_ENERGY_SOURCE_HOME) {
            if (source.name[0]) {
                strlcpy(home_name, source.name, sizeof(home_name));
            }
            break;
        }
    }
    for (size_t type_index = 0;
         type_index < sizeof(type_order) / sizeof(type_order[0]); type_index++) {
        const ha_energy_source_type_t type = type_order[type_index];
        if ((table->config->types_mask & energy_table_type_mask(type)) == 0) {
            continue;
        }

        energy_type_total_t total = {0};
        size_t color_index = 0;
        for (size_t i = 0; i < snapshot->source_count; i++) {
            ha_energy_source_t source = {0};
            if (ha_energy_store_get_source(store, i, &source) != ESP_OK ||
                source.type != type) {
                continue;
            }
            energy_table_accumulate(&total, &source);
            if (table->config->show_only_totals &&
                type != HA_ENERGY_SOURCE_HOME) {
                continue;
            }

            char name[HA_ENERGY_NAME_MAX + 24] = {0};
            energy_table_metric_name(name, sizeof(name), entity_store,
                                     home_name, &source, false);
            energy_table_add_row(table, name, type, false, color_index,
                                 source.has_primary && source.primary.has_value,
                                 source.primary.value, source.primary.unit,
                                 source.primary.has_display_precision,
                                 source.primary.display_precision,
                                 source.primary.has_cost, source.primary.cost,
                                 show_cost, true, false, row_count);
            if (source.has_secondary) {
                energy_table_metric_name(name, sizeof(name), entity_store,
                                         home_name, &source, true);
                const bool negative = type == HA_ENERGY_SOURCE_GRID ||
                                      type == HA_ENERGY_SOURCE_BATTERY;
                energy_table_add_row(table, name, type, true, color_index,
                                     source.secondary.has_value,
                                     negative ? -source.secondary.value
                                              : source.secondary.value,
                                     source.secondary.unit,
                                     false, 0,
                                     source.secondary.has_cost,
                                     negative ? -source.secondary.cost
                                              : source.secondary.cost,
                                     show_cost, true, false, row_count);
            }
            color_index++;
        }

        if (total.source_count > 0 && type != HA_ENERGY_SOURCE_HOME) {
            energy_table_add_total_rows(table, type, &total, show_cost, row_count);
        }
        if (type == HA_ENERGY_SOURCE_GRID &&
            (total.has_primary_cost || total.has_secondary_cost)) {
            combined_cost += total.primary_cost - total.secondary_cost;
            cost_category_count++;
        } else if ((type == HA_ENERGY_SOURCE_GAS ||
                    type == HA_ENERGY_SOURCE_WATER) && total.has_primary_cost) {
            combined_cost += total.primary_cost;
            cost_category_count++;
        }
    }
    if (show_cost && cost_category_count > 1) {
        energy_table_add_row(table, "Total costs", HA_ENERGY_SOURCE_HOME,
                             false, 0, false, 0.0, "", false, 0,
                             true, combined_cost,
                             true, false, true, row_count);
    }
}

static void energy_table_render(ha_energy_sources_table_t *table,
                                ha_energy_store_t *store)
{
    if (!table || !table->body || !table->config) {
        return;
    }

    lv_obj_clean(table->body);
    table->last_row = NULL;
    table->last_row_is_total = false;
    ha_energy_sources_table_apply_theme(&table->obj);
    const screen_theme_palette_t *palette = screen_theme_get_palette();
    int32_t title_height = 0;
    int32_t table_height = 0;

    if (table->config->title && table->config->title[0]) {
        const lv_font_t *title_font = ha_ui_font_regular(20);
        /* The title area only takes up the "top padding + line height" of the text, with no space between the title and the content;
        * The line height itself already accounts for descenders like g/y, so they won’t be cut off. */
        title_height = ENERGY_TABLE_TITLE_PAD_TOP +
                       lv_font_get_line_height(title_font);
        lv_obj_remove_flag(table->title, LV_OBJ_FLAG_HIDDEN);
        lv_label_set_text(table->title, table->config->title);
        lv_obj_set_height(table->title, title_height);
        lv_obj_set_style_text_font(table->title, title_font, 0);
        lv_obj_set_style_text_color(
            table->title,
            lv_color_hex(screen_theme_get() == SCREEN_THEME_LIGHT
                             ? ENERGY_TABLE_TITLE_COLOR_LIGHT
                             : ENERGY_TABLE_TITLE_COLOR_DARK),
            0);
        lv_obj_set_style_pad_hor(table->title, ENERGY_TABLE_CELL_PADDING, 0);
        lv_obj_set_style_pad_top(table->title,
                                 ENERGY_TABLE_TITLE_PAD_TOP, 0);
        lv_obj_set_style_pad_bottom(table->title, 0, 0);
    } else {
        lv_obj_add_flag(table->title, LV_OBJ_FLAG_HIDDEN);
    }

    ha_energy_store_snapshot_t snapshot = {
        .status = HA_ENERGY_STORE_OFFLINE,
    };
    if (store) {
        (void)ha_energy_store_get_snapshot(store, &snapshot);
    }
    strlcpy(table->currency, snapshot.currency, sizeof(table->currency));

    if (snapshot.status != HA_ENERGY_STORE_READY) {
        const char *message = "Loading energy data...";
        if (!store || snapshot.status == HA_ENERGY_STORE_OFFLINE) {
            message = "Home Assistant unavailable";
        } else if (snapshot.status == HA_ENERGY_STORE_ERROR) {
            message = "Unable to load energy data";
        } else if (snapshot.status == HA_ENERGY_STORE_DISABLED) {
            message = "Energy data unavailable";
        }
        lv_obj_t *status = energy_table_create_text(
            table->body, message, ha_ui_font_regular(14),
            lv_color_hex(palette->text_secondary));
        lv_obj_set_width(status, LV_PCT(100));
        lv_obj_set_height(status, 42);
        lv_obj_set_style_text_align(status, LV_TEXT_ALIGN_CENTER, 0);
        lv_obj_set_style_pad_top(status, 12, 0);
        table_height = 42;
        lv_obj_set_height(table->body, table_height);
        table->table_min_width = ENERGY_TABLE_BULLET_CELL_WIDTH +
                                 ENERGY_TABLE_SOURCE_MIN_WIDTH +
                                 ENERGY_TABLE_NUMERIC_MIN_WIDTH;
        energy_table_update_content_width(table);
        lv_obj_set_height(table->table_viewport, table_height);
        table->natural_height = title_height + table_height;
        lv_obj_set_height(&table->obj, table->natural_height);
        return;
    }

    const bool show_cost = energy_table_has_cost(
        store, table->config, snapshot.source_count);
    table->energy_column_width = energy_table_measure_numeric_column(
        "Energy", ha_ui_font_medium(14));
    table->cost_column_width = energy_table_measure_numeric_column(
        "Cost", ha_ui_font_medium(14));
    lv_obj_t *header = lv_obj_create(table->body);
    energy_table_clear_style(header);
    lv_obj_remove_flag(header, LV_OBJ_FLAG_SCROLLABLE | LV_OBJ_FLAG_CLICKABLE);
    lv_obj_set_size(header, LV_PCT(100), ENERGY_TABLE_HEADER_HEIGHT);
    lv_obj_set_layout(header, LV_LAYOUT_FLEX);
    lv_obj_set_flex_flow(header, LV_FLEX_FLOW_ROW);
    lv_obj_set_flex_align(header, LV_FLEX_ALIGN_START,
                          LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
    lv_obj_set_style_pad_column(header, 0, 0);
    lv_obj_set_style_border_width(header, 1, 0);
    lv_obj_set_style_border_color(header, lv_color_hex(palette->divider), 0);
    lv_obj_set_style_border_side(header, LV_BORDER_SIDE_BOTTOM, 0);

    const lv_color_t header_text_color = lv_color_hex(
        screen_theme_get() == SCREEN_THEME_LIGHT
            ? ENERGY_TABLE_HEADER_COLOR_LIGHT
            : ENERGY_TABLE_HEADER_COLOR_DARK);

    lv_obj_t *bullet_header = lv_obj_create(header);
    energy_table_clear_style(bullet_header);
    lv_obj_remove_flag(bullet_header, LV_OBJ_FLAG_SCROLLABLE | LV_OBJ_FLAG_CLICKABLE);
    lv_obj_set_size(bullet_header, ENERGY_TABLE_BULLET_CELL_WIDTH,
                    ENERGY_TABLE_HEADER_HEIGHT);

    lv_obj_t *source_header = energy_table_create_text(
        header, "Source", ha_ui_font_medium(14),
        header_text_color);
    lv_obj_set_width(source_header, ENERGY_TABLE_SOURCE_MIN_WIDTH);
    lv_obj_set_style_pad_left(source_header, ENERGY_TABLE_CELL_PADDING, 0);
    lv_obj_set_flex_grow(source_header, 1);
    lv_obj_t *energy_header = energy_table_create_text(
        header, "Energy", ha_ui_font_medium(14),
        header_text_color);
    lv_obj_set_width(energy_header, table->energy_column_width);
    lv_obj_set_style_pad_right(energy_header, ENERGY_TABLE_CELL_PADDING, 0);
    lv_obj_set_style_text_align(energy_header, LV_TEXT_ALIGN_RIGHT, 0);
    if (show_cost) {
        lv_obj_t *cost_header = energy_table_create_text(
            header, "Cost", ha_ui_font_medium(14),
            header_text_color);
        lv_obj_set_width(cost_header, table->cost_column_width);
        lv_obj_set_style_pad_right(cost_header, ENERGY_TABLE_CELL_PADDING, 0);
        lv_obj_set_style_text_align(cost_header, LV_TEXT_ALIGN_RIGHT, 0);
    }
    table_height += ENERGY_TABLE_HEADER_HEIGHT;

    size_t row_count = 0;
    energy_table_render_ready(table, store, app_get_ha_entity_store(),
                              &snapshot, show_cost, &row_count);
    if (table->last_row) {
            lv_obj_set_style_border_side(
                table->last_row,
                table->last_row_is_total ? LV_BORDER_SIDE_TOP : LV_BORDER_SIDE_NONE,
                0);
        }
        table_height += (int32_t)row_count * ENERGY_TABLE_ROW_HEIGHT;
        if (row_count >= ENERGY_TABLE_MAX_ROWS) {
            lv_obj_t *more = energy_table_create_text(
                table->body, "More sources are available", ha_ui_font_regular(12),
                lv_color_hex(palette->text_secondary));
            lv_obj_set_size(more, LV_PCT(100), 22);
            lv_obj_set_style_text_align(more, LV_TEXT_ALIGN_CENTER, 0);
            table_height += 22;
        }

    energy_table_apply_numeric_column_widths(table, row_count, show_cost);
    table->table_min_width = ENERGY_TABLE_BULLET_CELL_WIDTH +
                             ENERGY_TABLE_SOURCE_MIN_WIDTH +
                             table->energy_column_width +
                             (show_cost ? table->cost_column_width : 0);
    lv_obj_set_height(table->body, table_height);
    energy_table_update_content_width(table);
    lv_obj_set_height(table->table_viewport, table_height);
    table->natural_height = title_height + table_height;
    lv_obj_set_height(&table->obj, table->natural_height);
}
