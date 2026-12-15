#include "ui_i18n.h"
#include "ha_ui_font.h"
#include "energy_date_selection_detail.h"

#include <stdint.h>
#include <stdio.h>
#include <string.h>
#include <time.h>

#include "assets/mdi_symbol_def.h"
#include "assets/ha_ui_assets.h"
#include "bsp_lcd.h"
#include "ha_energy_date_selection_card.h"
#include "i18n.h"
#include "lvgl.h"
#include "screen_ui.h"
#include "screen_theme.h"
#include "sys_time_api.h"

#define DETAIL_BLUE 0x0177FD
#define DETAIL_SEPARATOR 0x969696
#define DETAIL_PRESET_BORDER 0xD4D4D4
#define DETAIL_TAP_COLOR 0x999999
#define DETAIL_NAV_BUTTON_SIZE 30
#define DETAIL_NAV_HIT_TARGET_SIZE 35
#define DETAIL_BACK_SWIPE_EDGE_WIDTH 32

static const char *const s_preset_keys[9] = {
    "energy_date.today", "energy_date.yesterday", "energy_date.this_week",
    "energy_date.this_month", "energy_date.this_quarter", "energy_date.this_year",
    "energy_date.last_7_days", "energy_date.last_30_days",
    "energy_date.last_12_months",
};

static const char *const s_weekday_keys[7] = {
    "energy_date.weekday_sun", "energy_date.weekday_mon",
    "energy_date.weekday_tue", "energy_date.weekday_wed",
    "energy_date.weekday_thu", "energy_date.weekday_fri",
    "energy_date.weekday_sat",
};

static const i18n_key_t s_month_keys[12] = {
    I18N_DATE_MONTH_1, I18N_DATE_MONTH_2, I18N_DATE_MONTH_3,
    I18N_DATE_MONTH_4, I18N_DATE_MONTH_5, I18N_DATE_MONTH_6,
    I18N_DATE_MONTH_7, I18N_DATE_MONTH_8, I18N_DATE_MONTH_9,
    I18N_DATE_MONTH_10, I18N_DATE_MONTH_11, I18N_DATE_MONTH_12,
};

typedef struct {
    lv_obj_t *screen;
    lv_obj_t *previous_screen;
    lv_obj_t *overlay;
    lv_indev_t *gesture_indev;
    lv_point_t gesture_press_point;
    lv_obj_t *card;
    lv_obj_t *preset_buttons[9];
    lv_obj_t *preset_labels[9];
    lv_obj_t *weekday_labels[7];
    lv_obj_t *month_label;
    lv_obj_t *calendar_icon;
    lv_obj_t *day_buttons[42];
    lv_obj_t *day_cap_fill[42];
    lv_obj_t *day_labels[42];
    lv_obj_t *save_button;
    lv_obj_t *save_label;
    lv_obj_t *cancel_label;
    int calendar_x;
    int calendar_y;
    int calendar_width;
    int calendar_height;
    time_t day_values[42];
    time_t range_start;
    time_t range_end;
    int displayed_year;
    int displayed_month;
    int selected_preset;
    bool selecting_end;
    bool closing;
    bool rotation_prepared;
} energy_date_selection_detail_t;

static energy_date_selection_detail_t s_detail;
static void detail_close_event_cb(lv_event_t *event);
static void detail_back_swipe_indev_pressed_cb(lv_event_t *event);
static void detail_back_swipe_indev_gesture_cb(lv_event_t *event);

static int detail_days_in_month(int year, int month)
{
    static const int days[12] = {
        31, 28, 31, 30, 31, 30, 31, 31, 30, 31, 30, 31
    };
    if (month != 1) return days[month];
    int full_year = year + 1900;
    bool leap = full_year % 4 == 0 &&
                (full_year % 100 != 0 || full_year % 400 == 0);
    return leap ? 29 : 28;
}

/* Normalize cross-month dates before handing valid fields to mktime. */
static void detail_normalize_date(int *year, int *month, int *day)
{
    while (*month < 0) {
        *month += 12;
        --*year;
    }
    while (*month >= 12) {
        *month -= 12;
        ++*year;
    }
    while (*day < 1) {
        --*month;
        if (*month < 0) {
            *month = 11;
            --*year;
        }
        *day += detail_days_in_month(*year, *month);
    }
    while (*day > detail_days_in_month(*year, *month)) {
        *day -= detail_days_in_month(*year, *month);
        ++*month;
        if (*month >= 12) {
            *month = 0;
            ++*year;
        }
    }
}

static time_t detail_midnight(int year, int month, int day)
{
    detail_normalize_date(&year, &month, &day);
    struct tm date = {.tm_year = year, .tm_mon = month,
                      .tm_mday = day, .tm_isdst = -1};
    return mktime(&date);
}

static time_t detail_day_end(int year, int month, int day)
{
    return detail_midnight(year, month, day + 1) - 1;
}

static void detail_today(struct tm *today)
{
    struct tm *device_now = sys_time_get_local_time();
    if (device_now) {
        *today = *device_now;
    } else {
        time_t now = time(NULL);
        if (!localtime_r(&now, today)) {
            *today = (struct tm){.tm_year = 70, .tm_mon = 0, .tm_mday = 1};
        }
    }
}

/* First day of the week follows the locale rule: Sunday-first for
 * en/ko/pt-BR, Monday-first for every other supported language. */
static bool detail_week_starts_sunday(void)
{
    const char *locale = i18n_get_locale();
    return locale != NULL &&
           (strcmp(locale, "en") == 0 ||
            strcmp(locale, "ko") == 0 ||
            strcmp(locale, "pt-BR") == 0);
}

static void detail_preset_range(int preset, time_t *start, time_t *end)
{
    struct tm now;
    detail_today(&now);
    const int year = now.tm_year;
    const int month = now.tm_mon;
    const int day = now.tm_mday;
    switch (preset) {
    case 0: /* Today */
        *start = detail_midnight(year, month, day);
        *end = detail_day_end(year, month, day);
        break;
    case 1: /* Yesterday */
        *start = detail_midnight(year, month, day - 1);
        *end = detail_day_end(year, month, day - 1);
        break;
    case 2: { /* This week: Sunday-Saturday or Monday-Sunday per locale. */
        const int first_offset = detail_week_starts_sunday()
                                     ? now.tm_wday
                                     : (now.tm_wday + 6) % 7;
        *start = detail_midnight(year, month, day - first_offset);
        *end = detail_day_end(year, month, day - first_offset + 6);
        break;
    }
    case 3:
        *start = detail_midnight(year, month, 1);
        *end = detail_day_end(year, month + 1, 0);
        break;
    case 4:
        *start = detail_midnight(year, (month / 3) * 3, 1);
        *end = detail_day_end(year, (month / 3) * 3 + 3, 0);
        break;
    case 5:
        *start = detail_midnight(year, 0, 1);
        *end = detail_day_end(year, 12, 0);
        break;
    case 6: { /* HA normalizes this to 8 inclusive calendar days. */
        *start = detail_midnight(year, month, day - 7);
        *end = detail_day_end(year, month, day);
        break;
    }
    case 7: { /* Thirty calendar days including today. */
        *start = detail_midnight(year, month, day - 30);
        *end = detail_day_end(year, month, day);
        break;
    }
    default: /* Twelve calendar months including the current month. */
        *start = detail_midnight(year, month - 11, 1);
        *end = detail_day_end(year, month + 1, 0);
        break;
    }
}

static lv_obj_t *detail_box(lv_obj_t *parent, int x, int y, int w, int h)
{
    lv_obj_t *obj = lv_obj_create(parent);
    lv_obj_remove_style_all(obj);
    lv_obj_remove_flag(obj, LV_OBJ_FLAG_SCROLLABLE | LV_OBJ_FLAG_CLICKABLE);
    lv_obj_set_pos(obj, x, y);
    lv_obj_set_size(obj, w, h);
    return obj;
}

static lv_obj_t *detail_label(lv_obj_t *parent, const char *text,
                              const lv_font_t *font, uint32_t color)
{
    lv_obj_t *label = lv_label_create(parent);
    lv_obj_remove_flag(label, LV_OBJ_FLAG_CLICKABLE);
    lv_obj_set_style_text_font(label, font, 0);
    lv_obj_set_style_text_color(label, lv_color_hex(color), 0);
    ui_i18n_label_set_text(label, text);
    lv_obj_center(label);
    return label;
}

static void detail_style_tap_target(lv_obj_t *obj)
{
    lv_obj_set_style_radius(obj, LV_RADIUS_CIRCLE, 0);
    lv_obj_set_style_bg_color(obj, lv_color_hex(DETAIL_TAP_COLOR),
                              LV_STATE_PRESSED);
    lv_obj_set_style_bg_opa(obj, LV_OPA_TRANSP, 0);
    lv_obj_set_style_bg_opa(obj, LV_OPA_20, LV_STATE_PRESSED);
}

static void detail_nav_feedback_event_cb(lv_event_t *event)
{
    lv_obj_t *visual = lv_event_get_user_data(event);
    const lv_event_code_t code = lv_event_get_code(event);
    if (code == LV_EVENT_PRESSED) {
        lv_obj_add_state(visual, LV_STATE_PRESSED);
    } else if (code == LV_EVENT_RELEASED || code == LV_EVENT_PRESS_LOST) {
        lv_obj_clear_state(visual, LV_STATE_PRESSED);
    }
}

static void detail_separator(lv_obj_t *parent, int x, int y, int w, int h)
{
    lv_obj_t *line = detail_box(parent, x, y, w, h);
    lv_obj_set_style_bg_color(line, lv_color_hex(DETAIL_SEPARATOR), 0);
    lv_obj_set_style_bg_opa(line, LV_OPA_20, 0);
}

static void detail_render_calendar(void);
static void detail_update_selection(void);

static void detail_day_event_cb(lv_event_t *event)
{
    int index = (int)(intptr_t)lv_event_get_user_data(event) - 1;
    if (index < 0 || index >= 42) return;
    time_t day = s_detail.day_values[index];
    struct tm date;
    if (!localtime_r(&day, &date)) return;
    if (!s_detail.selecting_end) {
        s_detail.range_start = day;
        s_detail.range_end = detail_day_end(date.tm_year, date.tm_mon,
                                            date.tm_mday);
        s_detail.selecting_end = true;
    } else {
        if (day < s_detail.range_start) {
            struct tm previous_start;
            if (!localtime_r(&s_detail.range_start, &previous_start)) return;
            s_detail.range_end = detail_day_end(previous_start.tm_year,
                                                previous_start.tm_mon,
                                                previous_start.tm_mday);
            s_detail.range_start = day;
        } else {
            s_detail.range_end = detail_day_end(date.tm_year, date.tm_mon,
                                                date.tm_mday);
        }
        s_detail.selecting_end = false;
    }
    s_detail.selected_preset = -1;
    struct tm selected;
    if (localtime_r(&day, &selected) &&
        (selected.tm_year != s_detail.displayed_year ||
         selected.tm_mon != s_detail.displayed_month)) {
        s_detail.displayed_year = selected.tm_year;
        s_detail.displayed_month = selected.tm_mon;
    }
    detail_update_selection();
}

static void detail_preset_event_cb(lv_event_t *event)
{
    int preset = (int)(intptr_t)lv_event_get_user_data(event) - 1;
    if (preset < 0 || preset >= 9) return;
    detail_preset_range(preset, &s_detail.range_start, &s_detail.range_end);
    s_detail.selected_preset = preset;
    s_detail.selecting_end = false;
    struct tm today;
    detail_today(&today);
    s_detail.displayed_year = today.tm_year;
    s_detail.displayed_month = today.tm_mon;
    if (preset == 1) {
        struct tm yesterday;
        if (localtime_r(&s_detail.range_start, &yesterday)) {
            s_detail.displayed_year = yesterday.tm_year;
            s_detail.displayed_month = yesterday.tm_mon;
        }
    }
    detail_update_selection();
}

static void detail_month_event_cb(lv_event_t *event)
{
    int direction = (int)(intptr_t)lv_event_get_user_data(event);
    int day = 1;
    s_detail.displayed_month += direction;
    detail_normalize_date(&s_detail.displayed_year,
                          &s_detail.displayed_month, &day);
    detail_render_calendar();
}

static void detail_today_event_cb(lv_event_t *event)
{
    (void)event;
    struct tm today;
    detail_today(&today);
    s_detail.displayed_year = today.tm_year;
    s_detail.displayed_month = today.tm_mon;
    detail_render_calendar();
}

static void detail_save_event_cb(lv_event_t *event)
{
    (void)event;
    if (!s_detail.card || !lv_obj_is_valid(s_detail.card)) return;
    ha_energy_date_selection_card_select_range(s_detail.card,
                                            s_detail.range_start,
                                            s_detail.range_end);
    ha_energy_date_selection_card_set_selected_preset(s_detail.card,
                                            s_detail.selected_preset);
    energy_date_selection_detail_close();
}

static void detail_render_calendar(void)
{
    if (!s_detail.month_label) return;
    char month_title[64];
    snprintf(month_title, sizeof(month_title), "%s %d",
             i18n_get(s_month_keys[s_detail.displayed_month]),
             s_detail.displayed_year + 1900);
    lv_label_set_text(s_detail.month_label, month_title);
    lv_obj_update_layout(s_detail.month_label);
    if (s_detail.calendar_icon) {
        lv_obj_align_to(s_detail.calendar_icon, s_detail.month_label,
                        LV_ALIGN_OUT_RIGHT_MID, 8, 0);
    }

    const bool light = screen_theme_get() == SCREEN_THEME_LIGHT;
    time_t first = detail_midnight(s_detail.displayed_year,
                                   s_detail.displayed_month, 1);
    struct tm first_date;
    if (!localtime_r(&first, &first_date)) return;
    const int offset = first_date.tm_wday;
    const int days = detail_days_in_month(s_detail.displayed_year,
                                          s_detail.displayed_month);
    int rows = (offset + days + 6) / 7;
    if (rows < 5) rows = 5;
    const int pitch = s_detail.calendar_height / rows;
    const int cell_height = pitch >= 32 ? 32 : pitch;

    struct tm start_date;
    struct tm end_date;
    if (!localtime_r(&s_detail.range_start, &start_date) ||
        !localtime_r(&s_detail.range_end, &end_date)) return;
    const time_t start_day = detail_midnight(start_date.tm_year,
                                              start_date.tm_mon,
                                              start_date.tm_mday);
    const time_t end_day = detail_midnight(end_date.tm_year,
                                            end_date.tm_mon,
                                            end_date.tm_mday);
    struct tm today;
    detail_today(&today);
    const time_t today_day = detail_midnight(today.tm_year, today.tm_mon,
                                              today.tm_mday);
    for (int i = 0; i < 42; ++i) {
        lv_obj_t *button = s_detail.day_buttons[i];
        lv_obj_t *cap_fill = s_detail.day_cap_fill[i];
        lv_obj_t *label = s_detail.day_labels[i];
        if (i >= rows * 7) {
            lv_obj_add_flag(button, LV_OBJ_FLAG_HIDDEN);
            continue;
        }
        lv_obj_remove_flag(button, LV_OBJ_FLAG_HIDDEN);
        const int col = i % 7;
        const int row = i / 7;
        const int cell_x = s_detail.calendar_x +
                           col * s_detail.calendar_width / 7;
        const int next_x = s_detail.calendar_x +
                            (col + 1) * s_detail.calendar_width / 7;
        const int cell_w = next_x - cell_x;
        const int cell_y = s_detail.calendar_y + row * pitch +
                           (pitch - cell_height) / 2;
        time_t date = detail_midnight(s_detail.displayed_year,
                                      s_detail.displayed_month,
                                      1 + i - offset);
        s_detail.day_values[i] = date;
        struct tm cell_date;
        if (!localtime_r(&date, &cell_date)) continue;
        char day_text[4];
        snprintf(day_text, sizeof(day_text), "%d", cell_date.tm_mday);
        lv_label_set_text(label, day_text);
        const bool in_month = cell_date.tm_year == s_detail.displayed_year &&
                              cell_date.tm_mon == s_detail.displayed_month;
        const bool selected = date >= start_day && date <= end_day;
        const bool single = start_day == end_day;
        const bool is_start = date == start_day;
        const bool is_end = date == end_day;
        const int width = selected && single && cell_w > 32 ? 32 : cell_w;
        lv_obj_set_pos(button, cell_x + (cell_w - width) / 2, cell_y);
        lv_obj_set_size(button, width, cell_height);
        lv_obj_set_style_radius(button,
                                selected && (is_start || is_end) ? 16 : 0, 0);
        lv_obj_set_style_bg_color(button, lv_color_hex(DETAIL_BLUE), 0);
        lv_obj_set_style_bg_opa(button, selected ? LV_OPA_COVER : LV_OPA_TRANSP, 0);
        if (selected && !single && (is_start || is_end)) {
            const int fill_x = is_start ? width / 2 - 1 : 0;
            lv_obj_set_pos(cap_fill, fill_x, 0);
            lv_obj_set_size(cap_fill,
                            is_start ? width - fill_x : width / 2 + 1,
                            cell_height);
            lv_obj_remove_flag(cap_fill, LV_OBJ_FLAG_HIDDEN);
        } else {
            lv_obj_add_flag(cap_fill, LV_OBJ_FLAG_HIDDEN);
        }
        lv_obj_set_style_text_color(label,
                                    lv_color_hex(selected ? 0xFFFFFF :
                                                 date == today_day ? DETAIL_BLUE :
                                                 light ? 0x333333 : 0xFFFFFF), 0);
        lv_obj_set_style_text_opa(label,
                                  selected || in_month || date == today_day ?
                                  LV_OPA_COVER : LV_OPA_50,
                                  0);
        lv_obj_center(label);
    }
}

static void detail_update_selection(void)
{
    const bool light = screen_theme_get() == SCREEN_THEME_LIGHT;
    for (int i = 0; i < 9; ++i) {
        lv_obj_t *button = s_detail.preset_buttons[i];
        lv_obj_t *label = s_detail.preset_labels[i];
        const bool selected = i == s_detail.selected_preset;
        lv_obj_set_style_bg_color(button, lv_color_hex(DETAIL_BLUE), 0);
        lv_obj_set_style_bg_opa(button, selected ? LV_OPA_20 : LV_OPA_TRANSP, 0);
        lv_obj_set_style_border_color(button,
            lv_color_hex(selected ? DETAIL_BLUE : DETAIL_PRESET_BORDER), 0);
        lv_obj_set_style_border_opa(button,
            selected || light ? LV_OPA_COVER : LV_OPA_50, 0);
        lv_obj_set_style_text_color(label,
            lv_color_hex(selected ? DETAIL_BLUE :
                         light ? 0x333333 : 0xFFFFFF), 0);
    }
    detail_render_calendar();
}

static void detail_layout_presets(int margin, int gap, int row_pitch,
                                  int chip_height)
{
    int x = margin;
    for (int i = 0; i < 9; ++i) {
        if (i % 3 == 0) x = margin;
        lv_obj_t *label = s_detail.preset_labels[i];
        lv_obj_t *button = s_detail.preset_buttons[i];
        lv_obj_update_layout(label);
        const int width = lv_obj_get_width(label) + 14;
        lv_obj_set_pos(button, x, margin + (i / 3) * row_pitch);
        lv_obj_set_size(button, width, chip_height);
        lv_obj_center(label);
        x += width + gap;
    }
}

static void detail_build_picker(void)
{
    lv_display_t *display = lv_display_get_default();
    const int screen_w = lv_display_get_horizontal_resolution(display);
    const int screen_h = lv_display_get_vertical_resolution(display);
    const bool landscape = bsp_lcd_is_landscape();
    const bool light = screen_theme_get() == SCREEN_THEME_LIGHT;
    const int body_h = screen_h;
    lv_obj_t *body = detail_box(s_detail.screen, 0, 0, screen_w, body_h);
    lv_obj_set_style_bg_color(body,
                              lv_color_hex(light ? 0xFAFBFF : 0x090909), 0);
    lv_obj_set_style_bg_opa(body, LV_OPA_COVER, 0);

    const int side_w = landscape ? screen_w / 3 : screen_w;
    const int right_x = landscape ? side_w : 0;
    const int right_w = screen_w - right_x;
    int nav_y;
    if (landscape) {
        detail_separator(body, side_w, 0, 1, body_h);
        const int preset_h = body_h / 9;
        for (int i = 0; i < 9; ++i) {
            int y = i * preset_h;
            int h = i == 8 ? body_h - y : preset_h;
            lv_obj_t *button = detail_box(body, 0, y, side_w, h);
            lv_obj_add_flag(button, LV_OBJ_FLAG_CLICKABLE);
            lv_obj_add_event_cb(button, detail_preset_event_cb,
                                LV_EVENT_PRESSED, (void *)(intptr_t)(i + 1));
            lv_obj_t *label = detail_label(button, i18n_find(s_preset_keys[i]),
                                           ha_ui_font_medium(12), 0xFFFFFF);
            lv_obj_align(label, LV_ALIGN_LEFT_MID, 16, 0);
            s_detail.preset_buttons[i] = button;
            s_detail.preset_labels[i] = label;
        }
        nav_y = 0;
    } else {
        const int gap = 4;
        const int margin = 10;
        const int chip_height = 28;
        const int row_pitch = 32;
        for (int i = 0; i < 9; ++i) {
            lv_obj_t *button = detail_box(body, 0, 0, 1, chip_height);
            lv_obj_add_flag(button, LV_OBJ_FLAG_CLICKABLE);
            lv_obj_set_style_radius(button, 12, 0);
            lv_obj_set_style_border_width(button, 1, 0);
            lv_obj_add_event_cb(button, detail_preset_event_cb,
                                LV_EVENT_PRESSED, (void *)(intptr_t)(i + 1));
            s_detail.preset_buttons[i] = button;
            s_detail.preset_labels[i] = detail_label(button,
                i18n_find(s_preset_keys[i]), ha_ui_font_medium(12), 0x333333);
        }
        detail_layout_presets(margin, gap, row_pitch, chip_height);
        nav_y = 112;
        detail_separator(body, 0, nav_y, screen_w, 1);
    }

    const int nav_h = landscape ? 40 : 44;
    const int weekdays_h = landscape ? 32 : 32;
    const int footer_h = 56;
    const int footer_y = body_h - footer_h;
    const int nav_button_size = DETAIL_NAV_BUTTON_SIZE;
    const int nav_hit_target_size = DETAIL_NAV_HIT_TARGET_SIZE;
    const int nav_visual_y = nav_y + (nav_h - nav_button_size) / 2;
    const int nav_hit_target_inset =
        (nav_hit_target_size - nav_button_size) / 2;
    lv_obj_t *prev = detail_box(body, right_x + 3,
        nav_visual_y - nav_hit_target_inset,
        nav_hit_target_size, nav_hit_target_size);
    lv_obj_add_flag(prev, LV_OBJ_FLAG_CLICKABLE);
    lv_obj_t *prev_visual = detail_box(prev,
        nav_hit_target_inset, nav_hit_target_inset,
        nav_button_size, nav_button_size);
    detail_style_tap_target(prev_visual);
    lv_obj_add_event_cb(prev, detail_nav_feedback_event_cb,
                        LV_EVENT_PRESSED, prev_visual);
    lv_obj_add_event_cb(prev, detail_nav_feedback_event_cb,
                        LV_EVENT_RELEASED, prev_visual);
    lv_obj_add_event_cb(prev, detail_nav_feedback_event_cb,
                        LV_EVENT_PRESS_LOST, prev_visual);
    detail_label(prev_visual, MDI_SYMBOL_CHEVRON_LEFT, &ha_font_mdi_26,
                 light ? 0x333333 : 0xFFFFFF);
    lv_obj_add_event_cb(prev, detail_month_event_cb, LV_EVENT_CLICKED,
                        (void *)(intptr_t)-1);
    const int next_visual_x = right_x + right_w - 35;
    lv_obj_t *next = detail_box(body,
        next_visual_x - nav_hit_target_inset,
        nav_visual_y - nav_hit_target_inset,
        nav_hit_target_size, nav_hit_target_size);
    lv_obj_add_flag(next, LV_OBJ_FLAG_CLICKABLE);
    lv_obj_t *next_visual = detail_box(next,
        nav_hit_target_inset, nav_hit_target_inset,
        nav_button_size, nav_button_size);
    detail_style_tap_target(next_visual);
    lv_obj_add_event_cb(next, detail_nav_feedback_event_cb,
                        LV_EVENT_PRESSED, next_visual);
    lv_obj_add_event_cb(next, detail_nav_feedback_event_cb,
                        LV_EVENT_RELEASED, next_visual);
    lv_obj_add_event_cb(next, detail_nav_feedback_event_cb,
                        LV_EVENT_PRESS_LOST, next_visual);
    detail_label(next_visual, MDI_SYMBOL_CHEVRON_RIGHT, &ha_font_mdi_26,
                 light ? 0x333333 : 0xFFFFFF);
    lv_obj_add_event_cb(next, detail_month_event_cb, LV_EVENT_CLICKED,
                        (void *)(intptr_t)1);
    lv_obj_t *month_box = detail_box(body, right_x + 40,
                                      nav_y, right_w - 80, nav_h);
    s_detail.month_label = detail_label(month_box, "",
        ha_ui_font_medium(16), light ? 0x333333 : 0xFFFFFF);
    s_detail.calendar_icon = detail_box(month_box, 0, 0,
                                        DETAIL_NAV_BUTTON_SIZE,
                                        DETAIL_NAV_BUTTON_SIZE);
    lv_obj_add_flag(s_detail.calendar_icon, LV_OBJ_FLAG_CLICKABLE);
    detail_style_tap_target(s_detail.calendar_icon);
    detail_label(s_detail.calendar_icon, MDI_SYMBOL_CALENDAR_TODAY,
        &ha_font_mdi_20, light ? 0x333333 : 0xFFFFFF);
    lv_obj_add_event_cb(s_detail.calendar_icon, detail_today_event_cb,
                        LV_EVENT_CLICKED, NULL);

    const int weekdays_y = nav_y + nav_h;
    for (int col = 0; col < 7; ++col) {
        int x = right_x + col * right_w / 7;
        int w = right_x + (col + 1) * right_w / 7 - x;
        lv_obj_t *weekday = detail_box(body, x, weekdays_y, w, weekdays_h);
        s_detail.weekday_labels[col] = detail_label(weekday,
            i18n_find(s_weekday_keys[col]), ha_ui_font_regular(16), 0x999999);
    }
    s_detail.calendar_x = right_x;
    s_detail.calendar_y = weekdays_y + weekdays_h;
    s_detail.calendar_width = right_w;
    s_detail.calendar_height = footer_y - s_detail.calendar_y;
    for (int i = 0; i < 42; ++i) {
        lv_obj_t *button = detail_box(body, 0, 0, 1, 1);
        lv_obj_add_flag(button, LV_OBJ_FLAG_CLICKABLE);
        lv_obj_add_event_cb(button, detail_day_event_cb,
                            LV_EVENT_PRESSED, (void *)(intptr_t)(i + 1));
        s_detail.day_buttons[i] = button;
        s_detail.day_cap_fill[i] = detail_box(button, 0, 0, 1, 1);
        lv_obj_remove_flag(s_detail.day_cap_fill[i], LV_OBJ_FLAG_CLICKABLE);
        lv_obj_set_style_bg_color(s_detail.day_cap_fill[i],
                                  lv_color_hex(DETAIL_BLUE), 0);
        lv_obj_set_style_bg_opa(s_detail.day_cap_fill[i], LV_OPA_COVER, 0);
        lv_obj_add_flag(s_detail.day_cap_fill[i], LV_OBJ_FLAG_HIDDEN);
        s_detail.day_labels[i] = detail_label(button, "",
            ha_ui_font_regular(16), light ? 0x333333 : 0xFFFFFF);
    }

    detail_separator(body, right_x, footer_y, right_w, 1);
    const int save_w = 130;
    const int footer_button_h = 40;
    const int footer_button_y = footer_y + (footer_h - footer_button_h) / 2;
    lv_obj_t *cancel = detail_box(body,
        right_x + right_w - save_w * 2 - 28,
        footer_button_y, save_w, footer_button_h);
    lv_obj_add_flag(cancel, LV_OBJ_FLAG_CLICKABLE);
    s_detail.cancel_label = detail_label(cancel, i18n_get(I18N_COMMON_CANCEL),
                 ha_ui_font_medium(20), DETAIL_BLUE);
    lv_obj_add_event_cb(cancel, detail_close_event_cb, LV_EVENT_CLICKED, NULL);
    s_detail.save_button = detail_box(body,
        right_x + right_w - save_w - 14, footer_button_y,
        save_w, footer_button_h);
    lv_obj_add_flag(s_detail.save_button, LV_OBJ_FLAG_CLICKABLE);
    lv_obj_set_style_bg_color(s_detail.save_button,
                              lv_color_hex(DETAIL_BLUE), 0);
    lv_obj_set_style_bg_opa(s_detail.save_button, LV_OPA_COVER, 0);
    lv_obj_set_style_radius(s_detail.save_button, 12, 0);
    s_detail.save_label = detail_label(s_detail.save_button,
        i18n_find("common.save"), ha_ui_font_medium(20), 0xFFFFFF);
    lv_obj_add_event_cb(s_detail.save_button, detail_save_event_cb,
                        LV_EVENT_CLICKED, NULL);
    detail_update_selection();
}

static void detail_close_event_cb(lv_event_t *event)
{
    (void)event;
    energy_date_selection_detail_close();
}

static void detail_back_swipe_indev_pressed_cb(lv_event_t *event)
{
    lv_indev_t *indev = lv_event_get_current_target(event);
    if (!indev) {
        return;
    }
    lv_indev_get_point(indev, &s_detail.gesture_press_point);
}

static void detail_back_swipe_indev_gesture_cb(lv_event_t *event)
{
    lv_indev_t *indev = lv_event_get_current_target(event);
    if (!indev || !energy_date_selection_detail_is_open() ||
        s_detail.rotation_prepared) {
        return;
    }

    const lv_dir_t direction = lv_indev_get_gesture_dir(indev);
    if (direction != LV_DIR_LEFT && direction != LV_DIR_RIGHT) {
        return;
    }

    lv_display_t *display = lv_display_get_default();
    const int screen_w = lv_display_get_horizontal_resolution(display);
    const int press_x = s_detail.gesture_press_point.x;
    if (direction == LV_DIR_RIGHT) {
        if (press_x > DETAIL_BACK_SWIPE_EDGE_WIDTH) {
            return;
        }
    }
    else if (press_x < screen_w - DETAIL_BACK_SWIPE_EDGE_WIDTH) {
        return;
    }

    lv_indev_wait_release(indev);
    energy_date_selection_detail_close();
}

static void detail_back_swipe_register(void)
{
    lv_indev_t *indev = lv_indev_get_next(NULL);
    while (indev) {
        if (lv_indev_get_type(indev) == LV_INDEV_TYPE_POINTER) {
            s_detail.gesture_indev = indev;
            lv_indev_add_event_cb(indev,
                                  detail_back_swipe_indev_pressed_cb,
                                  LV_EVENT_PRESSED, NULL);
            lv_indev_add_event_cb(indev,
                                  detail_back_swipe_indev_gesture_cb,
                                  LV_EVENT_GESTURE, NULL);
            break;
        }
        indev = lv_indev_get_next(indev);
    }
}

static void detail_back_swipe_unregister(void)
{
    if (!s_detail.gesture_indev) {
        return;
    }
    lv_indev_remove_event_cb_with_user_data(s_detail.gesture_indev,
                                            detail_back_swipe_indev_pressed_cb,
                                            NULL);
    lv_indev_remove_event_cb_with_user_data(s_detail.gesture_indev,
                                            detail_back_swipe_indev_gesture_cb,
                                            NULL);
    s_detail.gesture_indev = NULL;
}

static void detail_build(void)
{
    lv_obj_t *screen = s_detail.screen;
    lv_obj_remove_flag(screen, LV_OBJ_FLAG_SCROLLABLE);
    const screen_theme_palette_t *palette = screen_theme_get_palette();
    lv_obj_set_style_bg_color(screen, lv_color_hex(palette->page_bg), 0);
    lv_obj_set_style_bg_opa(screen, LV_OPA_COVER, 0);
    lv_obj_set_style_border_width(screen, 0, 0);
    lv_obj_set_style_pad_all(screen, 0, 0);
    lv_obj_set_size(screen, LV_PCT(100), LV_PCT(100));

    detail_build_picker();
}

static void detail_lifecycle_event_cb(lv_event_t *event)
{
    if (lv_event_get_target_obj(event) != s_detail.screen) {
        return;
    }

    const lv_event_code_t code = lv_event_get_code(event);
    if (code == LV_EVENT_SCREEN_LOADED) {
        if (s_detail.overlay && lv_obj_is_valid(s_detail.overlay)) {
            lv_obj_remove_flag(s_detail.overlay, LV_OBJ_FLAG_HIDDEN);
            lv_obj_move_to_index(s_detail.overlay, -1);
        }
    }
    else if (code == LV_EVENT_SCREEN_UNLOAD_START) {
        if (s_detail.overlay && lv_obj_is_valid(s_detail.overlay)) {
            lv_obj_add_flag(s_detail.overlay, LV_OBJ_FLAG_HIDDEN);
        }
    }
    else if (code == LV_EVENT_SCREEN_UNLOADED) {
        lv_obj_t *screen = s_detail.screen;
        lv_obj_t *previous_screen = s_detail.previous_screen;
        lv_obj_t *overlay = s_detail.overlay;
        const bool returning = s_detail.closing;
        detail_back_swipe_unregister();
        memset(&s_detail, 0, sizeof(s_detail));
        screen_ui_refresh_device_info_gesture_area();
        if (overlay && lv_obj_is_valid(overlay)) {
            lv_obj_delete_async(overlay);
        }
        if (!returning && previous_screen && lv_obj_is_valid(previous_screen)) {
            lv_obj_delete_async(previous_screen);
        }
        lv_obj_delete_async(screen);
    }
    else if (code == LV_EVENT_DELETE) {
        lv_obj_t *overlay = s_detail.overlay;
        detail_back_swipe_unregister();
        memset(&s_detail, 0, sizeof(s_detail));
        screen_ui_refresh_device_info_gesture_area();
        if (overlay && lv_obj_is_valid(overlay)) {
            lv_obj_delete_async(overlay);
        }
    }
}

bool energy_date_selection_detail_open(lv_obj_t *card)
{
    if (s_detail.screen || !card || !lv_obj_is_valid(card)) {
        return false;
    }

    lv_obj_t *previous_screen = lv_screen_active();
    lv_obj_t *screen = lv_obj_create(NULL);
    if (!previous_screen || !screen) {
        if (screen) {
            lv_obj_delete(screen);
        }
        return false;
    }

    memset(&s_detail, 0, sizeof(s_detail));
    s_detail.screen = screen;
    s_detail.previous_screen = previous_screen;
    s_detail.card = card;
    if (!ha_energy_date_selection_card_get_range(card, &s_detail.range_start,
                                                   &s_detail.range_end)) {
        detail_preset_range(0, &s_detail.range_start, &s_detail.range_end);
    }
    struct tm selected;
    if (!localtime_r(&s_detail.range_end, &selected)) {
        detail_preset_range(0, &s_detail.range_start, &s_detail.range_end);
        localtime_r(&s_detail.range_end, &selected);
    }
    s_detail.displayed_year = selected.tm_year;
    s_detail.displayed_month = selected.tm_mon;
    /* Prefer the preset committed on save: several presets can resolve to the
     * same range (e.g. "Last 12 months" and "This year" in December), so
     * matching by range alone would highlight the wrong one. */
    s_detail.selected_preset =
        ha_energy_date_selection_card_get_selected_preset(card);
    if (s_detail.selected_preset < 0 || s_detail.selected_preset >= 9) {
        s_detail.selected_preset = HA_ENERGY_DATE_SELECTION_CARD_NO_PRESET;
        for (int i = 0; i < 9; ++i) {
            time_t start, end;
            detail_preset_range(i, &start, &end);
            if (start == s_detail.range_start && end == s_detail.range_end) {
                s_detail.selected_preset = i;
                break;
            }
        }
    }

    s_detail.overlay = lv_obj_create(lv_layer_top());
    lv_obj_remove_style_all(s_detail.overlay);
    lv_obj_remove_flag(s_detail.overlay, LV_OBJ_FLAG_SCROLLABLE);
    lv_obj_remove_flag(s_detail.overlay, LV_OBJ_FLAG_CLICKABLE);
    lv_obj_set_size(s_detail.overlay, LV_PCT(100), LV_PCT(100));
    lv_obj_align(s_detail.overlay, LV_ALIGN_TOP_LEFT, 0, 0);
    lv_obj_add_flag(s_detail.overlay, LV_OBJ_FLAG_HIDDEN);
    lv_obj_move_to_index(s_detail.overlay, -1);

    detail_build();
    detail_back_swipe_register();
    screen_ui_refresh_device_info_gesture_area();
    lv_obj_add_event_cb(screen,
                        detail_lifecycle_event_cb,
                        LV_EVENT_ALL,
                        NULL);
    lv_screen_load(screen);
    return true;
}

void energy_date_selection_detail_close(void)
{
    if (!s_detail.screen || !s_detail.previous_screen || s_detail.closing ||
        !lv_obj_is_valid(s_detail.previous_screen)) {
        return;
    }

    s_detail.closing = true;
    lv_screen_load(s_detail.previous_screen);
}

bool energy_date_selection_detail_is_open(void)
{
    return s_detail.screen != NULL && !s_detail.closing;
}

bool energy_date_selection_detail_refresh_theme(void)
{
    if (!s_detail.screen) {
        return true;
    }
    if (s_detail.closing) {
        return false;
    }
    if (s_detail.rotation_prepared) {
        return true;
    }

    lv_obj_clean(s_detail.screen);
    if (s_detail.overlay && lv_obj_is_valid(s_detail.overlay)) {
        lv_obj_clean(s_detail.overlay);
    }
    detail_build();
    return true;
}

void energy_date_selection_detail_refresh_language(void)
{
    if (energy_date_selection_detail_is_open() &&
        !s_detail.rotation_prepared && s_detail.month_label) {
        for (int i = 0; i < 9; ++i) {
            ui_i18n_label_set_text(s_detail.preset_labels[i],
                                   i18n_find(s_preset_keys[i]));
        }
        for (int i = 0; i < 7; ++i) {
            ui_i18n_label_set_text(s_detail.weekday_labels[i],
                                   i18n_find(s_weekday_keys[i]));
        }
        ui_i18n_label_set_text(s_detail.cancel_label,
                               i18n_get(I18N_COMMON_CANCEL));
        ui_i18n_label_set_text(s_detail.save_label, i18n_find("common.save"));
        if (!bsp_lcd_is_landscape()) {
            detail_layout_presets(10, 4, 32, 28);
        }
        detail_render_calendar();
    }
}

bool energy_date_selection_detail_prepare_for_rotation(void)
{
    if (!energy_date_selection_detail_is_open() ||
        !lv_obj_is_valid(s_detail.screen) ||
        !s_detail.overlay ||
        !lv_obj_is_valid(s_detail.overlay) ||
        lv_screen_active() != s_detail.screen) {
        return false;
    }

    lv_obj_clean(s_detail.screen);
    lv_obj_clean(s_detail.overlay);
    s_detail.rotation_prepared = true;
    lv_obj_invalidate(s_detail.screen);
    return true;
}

bool energy_date_selection_detail_complete_rotation(void)
{
    if (!s_detail.rotation_prepared || !energy_date_selection_detail_is_open()) {
        return false;
    }

    s_detail.rotation_prepared = false;
    detail_build();
    return true;
}
