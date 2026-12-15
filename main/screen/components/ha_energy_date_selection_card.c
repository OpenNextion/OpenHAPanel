#include "ui_i18n.h"
#include "ha_ui_font.h"
#include "ha_energy_date_selection_card.h"

#include <stdint.h>
#include <stdio.h>
#include <string.h>
#include <time.h>

#include "assets/ha_ui_assets.h"
#include "assets/mdi_symbol_def.h"
#include "i18n.h"
#include "lvgl_private.h"
#include "screen_theme.h"
#include "sys_time_api.h"

#define MY_CLASS (&ha_energy_date_selection_card_class)
#define CARD_LIGHT_BACKGROUND_COLOR 0xFFFFFF
#define CARD_DARK_BACKGROUND_COLOR 0x1C1C1C
#define CARD_TEXT_COLOR_LIGHT 0x212121
#define CARD_TEXT_COLOR_DARK 0xE1E1E1
#define CARD_SUBTITLE_COLOR_LIGHT 0x727272
#define CARD_SUBTITLE_COLOR_DARK 0x9B9B9B
#define CARD_PRESSED_MIX 31  /* 12% of the surface color */
#define CARD_BORDER_OPA 31    /* 12%, matching Home Assistant cards */
#define CARD_RADIUS 16
/* The chevrons are drawn with the 26 px MDI font; each button keeps a large
 * transparent hit area around the glyph for easier tapping. */
#define ARROW_BUTTON_SIZE 48
/* Two-level title, matching the date selection tile layout. */
#define CARD_TITLE_FONT_SIZE 20
#define CARD_SUBTITLE_FONT_SIZE 16
/* Date ranges use the ASCII hyphen: the bundled fonts do not carry an en
 * dash (U+2013), so the en dash would render as a missing-glyph box. */
#define RANGE_SEPARATOR "-"

typedef enum {
    /* A: month-aligned range (1st 00:00 .. last day 23:59:59). */
    HA_ENERGY_RANGE_SHAPE_WHOLE_MONTH,
    /* B: whole-day range (00:00 .. 23:59:59, may span several days). */
    HA_ENERGY_RANGE_SHAPE_WHOLE_DAY,
    /* C: arbitrary timestamps (e.g. a rolling 24h window). */
    HA_ENERGY_RANGE_SHAPE_ARBITRARY,
} ha_energy_range_shape_t;

typedef struct {
    lv_obj_t obj;
    lv_obj_t *icon_label;
    lv_obj_t *text_container;
    lv_obj_t *title_label;
    lv_obj_t *subtitle_label;
    lv_obj_t *prev_btn;
    lv_obj_t *next_btn;
    lv_obj_t *prev_icon_label;
    lv_obj_t *next_icon_label;
    ha_energy_date_selection_card_body_click_cb_t body_click_cb;
    void *body_click_user_data;
    ha_energy_date_selection_card_range_changed_cb_t range_changed_cb;
    void *range_changed_user_data;
    /* Inclusive local-time range of the current selection. */
    ha_energy_range_shape_t range_shape;
    time_t range_start;
    time_t range_end;
    /* Preset index committed from the detail page, or
     * HA_ENERGY_DATE_SELECTION_CARD_NO_PRESET. */
    int selected_preset;
    bool follows_today;
} ha_energy_date_selection_card_t;

static void ha_energy_date_selection_card_constructor(const lv_obj_class_t *class_p,
                                                      lv_obj_t *obj);
static void ha_energy_date_selection_card_body_region_event_cb(lv_event_t *event);
static void ha_energy_date_selection_card_arrow_event_cb(lv_event_t *event);
static void card_step_range(ha_energy_date_selection_card_t *card, int direction);
static void card_set_whole_day_range(ha_energy_date_selection_card_t *card,
                                     int year, int mon, int day_start, int day_end);

const lv_obj_class_t ha_energy_date_selection_card_class = {
    .constructor_cb = ha_energy_date_selection_card_constructor,
    .width_def = LV_SIZE_CONTENT,
    .height_def = HA_ENERGY_DATE_SELECTION_CARD_HEIGHT,
    .instance_size = sizeof(ha_energy_date_selection_card_t),
    .base_class = &lv_obj_class,
    .name = "ha_energy_date_selection_card",
};

lv_obj_t *ha_energy_date_selection_card_create(lv_obj_t *parent)
{
    lv_obj_t *obj = lv_obj_class_create_obj(MY_CLASS, parent);
    if (obj) {
        lv_obj_class_init_obj(obj);
    }
    return obj;
}

static const i18n_key_t s_month_keys[12] = {
    I18N_DATE_MONTH_1,
    I18N_DATE_MONTH_2,
    I18N_DATE_MONTH_3,
    I18N_DATE_MONTH_4,
    I18N_DATE_MONTH_5,
    I18N_DATE_MONTH_6,
    I18N_DATE_MONTH_7,
    I18N_DATE_MONTH_8,
    I18N_DATE_MONTH_9,
    I18N_DATE_MONTH_10,
    I18N_DATE_MONTH_11,
    I18N_DATE_MONTH_12,
};

static const i18n_key_t s_month_short_keys[12] = {
    I18N_DATE_MONTH_SHORT_1,
    I18N_DATE_MONTH_SHORT_2,
    I18N_DATE_MONTH_SHORT_3,
    I18N_DATE_MONTH_SHORT_4,
    I18N_DATE_MONTH_SHORT_5,
    I18N_DATE_MONTH_SHORT_6,
    I18N_DATE_MONTH_SHORT_7,
    I18N_DATE_MONTH_SHORT_8,
    I18N_DATE_MONTH_SHORT_9,
    I18N_DATE_MONTH_SHORT_10,
    I18N_DATE_MONTH_SHORT_11,
    I18N_DATE_MONTH_SHORT_12,
};

/* Number of days in a month; year is "years since 1900" (struct tm). */
static int card_days_in_month(int year, int mon)
{
    static const int s_days[12] = {31, 28, 31, 30, 31, 30, 31, 31, 30, 31, 30, 31};
    if (mon == 1) {
        int y = year + 1900;
        bool leap = (y % 4 == 0 && y % 100 != 0) || (y % 400 == 0);
        return leap ? 29 : 28;
    }
    return s_days[mon];
}

/* Days since 1970-01-01 for a proleptic Gregorian date, DST-free. */
static int64_t card_day_number(int year, int mon, int day)
{
    int y = year + 1900;
    int m = mon + 1;
    y -= m <= 2;
    int era = (y >= 0 ? y : y - 399) / 400;
    unsigned yoe = (unsigned)(y - era * 400);
    unsigned doy = (153 * (m + (m > 2 ? -3 : 9)) + 2) / 5 + day - 1;
    unsigned doe = yoe * 365 + yoe / 4 - yoe / 100 + doy;
    return (int64_t)era * 146097 + (int64_t)doe - 719468;
}

/* Shift a (years-since-1900, month 0-11) pair by delta months. */
static void card_shift_month(int *year, int *mon, int delta)
{
    int total = *year * 12 + *mon + delta;
    *year = total / 12;
    *mon = total % 12;
    if (*mon < 0) {
        *mon += 12;
        *year -= 1;
    }
}

/* Build a local epoch at a fixed wall-clock time for the given calendar date. */
static time_t card_make_time(int year, int mon, int day, int hour, int min, int sec)
{
    struct tm tm;
    memset(&tm, 0, sizeof(tm));
    tm.tm_year = year;
    tm.tm_mon = mon;
    tm.tm_mday = day;
    tm.tm_hour = hour;
    tm.tm_min = min;
    tm.tm_sec = sec;
    tm.tm_isdst = -1;
    return mktime(&tm);
}

static void card_set_whole_day_range(ha_energy_date_selection_card_t *card,
                                     int year, int mon, int day_start, int day_end)
{
    card->range_shape = HA_ENERGY_RANGE_SHAPE_WHOLE_DAY;
    card->range_start = card_make_time(year, mon, day_start, 0, 0, 0);
    card->range_end = card_make_time(year, mon, day_end, 23, 59, 59);
    card->selected_preset = HA_ENERGY_DATE_SELECTION_CARD_NO_PRESET;
}

/* Step the selection by one range length. The arrows never step a fixed
 * "one day" or "one month"; they translate the whole range by its own span so
 * each step yields an equal-length, non-overlapping range. */
static void card_step_range(ha_energy_date_selection_card_t *card, int direction)
{
    struct tm tm;
    switch (card->range_shape) {
    case HA_ENERGY_RANGE_SHAPE_WHOLE_MONTH:
        if (localtime_r(&card->range_start, &tm)) {
            struct tm end_tm;
            if (!localtime_r(&card->range_end, &end_tm)) break;
            int span_months = (end_tm.tm_year - tm.tm_year) * 12 +
                              end_tm.tm_mon - tm.tm_mon + 1;
            int delta = span_months * direction;
            int start_year = tm.tm_year;
            int start_mon = tm.tm_mon;
            int end_year = end_tm.tm_year;
            int end_mon = end_tm.tm_mon;
            card_shift_month(&start_year, &start_mon, delta);
            card_shift_month(&end_year, &end_mon, delta);
            card->range_start = card_make_time(start_year, start_mon, 1,
                                               0, 0, 0);
            card->range_end = card_make_time(end_year, end_mon,
                                             card_days_in_month(end_year, end_mon),
                                             23, 59, 59);
        }
        break;
    case HA_ENERGY_RANGE_SHAPE_WHOLE_DAY: {
        struct tm st;
        struct tm et;
        if (localtime_r(&card->range_start, &st) &&
            localtime_r(&card->range_end, &et)) {
            int64_t span = card_day_number(et.tm_year, et.tm_mon, et.tm_mday) -
                           card_day_number(st.tm_year, st.tm_mon, st.tm_mday) + 1;
            int delta = (int)(span * direction);
            card->range_start = card_make_time(st.tm_year, st.tm_mon,
                                               st.tm_mday + delta, 0, 0, 0);
            card->range_end = card_make_time(et.tm_year, et.tm_mon,
                                             et.tm_mday + delta, 23, 59, 59);
        }
        break;
    }
    case HA_ENERGY_RANGE_SHAPE_ARBITRARY: {
        time_t start_utc;
        time_t end_utc;
        if (sys_time_local_wall_to_utc(card->range_start, &start_utc) &&
            sys_time_local_wall_to_utc(card->range_end, &end_utc)) {
            const time_t duration = end_utc - start_utc;
            const time_t shifted_start_utc =
                start_utc + (time_t)direction * duration;
            const time_t shifted_end_utc =
                end_utc + (time_t)direction * duration;
            time_t shifted_start;
            time_t shifted_end;
            if (sys_time_utc_to_local_wall(shifted_start_utc,
                                           &shifted_start) &&
                sys_time_utc_to_local_wall(shifted_end_utc, &shifted_end)) {
                card->range_start = shifted_start;
                card->range_end = shifted_end;
            }
        }
        break;
    }
    default:
        break;
    }
}

static bool card_is_quarter(const struct tm *st, const struct tm *et)
{
    static const struct {
        int start_mon;
        int end_mon;
        int end_day;
    } s_quarters[4] = {
        {0, 2, 31},
        {3, 5, 30},
        {6, 8, 30},
        {9, 11, 31},
    };
    if (st->tm_year != et->tm_year || st->tm_mday != 1) {
        return false;
    }
    for (size_t i = 0; i < 4; i++) {
        if (st->tm_mon == s_quarters[i].start_mon &&
            et->tm_mon == s_quarters[i].end_mon &&
            et->tm_mday == s_quarters[i].end_day) {
            return true;
        }
    }
    return false;
}

/* Format the selected range into a two-level title. Only the "day" shape is
 * currently reachable, but the classification below already covers the whole
 * range taxonomy (year / month / quarter / day / arbitrary) so the detail-page
 * period selector can reuse it without reworking the layout. */
static bool card_format_range(const ha_energy_date_selection_card_t *card,
                              char *title, size_t title_size,
                              char *subtitle, size_t subtitle_size)
{
    if (title && title_size) {
        title[0] = '\0';
    }
    if (subtitle && subtitle_size) {
        subtitle[0] = '\0';
    }
    if (!title || title_size == 0) {
        return false;
    }

    struct tm st;
    struct tm et;
    if (!localtime_r(&card->range_start, &st) ||
        !localtime_r(&card->range_end, &et)) {
        return false;
    }

    const char *sm_short = i18n_get(s_month_short_keys[st.tm_mon]);
    const char *em_short = i18n_get(s_month_short_keys[et.tm_mon]);
    const char *sm_full = i18n_get(s_month_keys[st.tm_mon]);
    const unsigned sy = st.tm_year + 1900;
    const unsigned ey = et.tm_year + 1900;

    const bool same_day = st.tm_year == et.tm_year && st.tm_mon == et.tm_mon &&
                          st.tm_mday == et.tm_mday;
    const bool same_month = st.tm_year == et.tm_year && st.tm_mon == et.tm_mon;
    const bool same_year = st.tm_year == et.tm_year;
    const bool whole_month = st.tm_mday == 1 &&
                             et.tm_mday == card_days_in_month(et.tm_year, et.tm_mon) &&
                             st.tm_hour == 0 && st.tm_min == 0 && st.tm_sec == 0 &&
                             et.tm_hour == 23 && et.tm_min == 59 && et.tm_sec == 59;

    if (same_day) {
        /* "day": VeryShort month+day per locale (e.g. "Nov 30", "30. Nov."). */
        char day_text[16];
        snprintf(day_text, sizeof(day_text), "%u", (unsigned)st.tm_mday);
        const i18n_arg_t args[] = {
            {"month", sm_short},
            {"day", day_text},
        };
        return i18n_format(title, title_size, i18n_get(I18N_DATE_DAY_MONTH), args, 2);
    }

    if (same_month && whole_month) {
        /* "month": November (full month name, no year in the title). */
        snprintf(title, title_size, "%s", sm_full);
        return true;
    }

    if (same_year && st.tm_mon == 0 && st.tm_mday == 1 &&
        et.tm_mon == 11 && et.tm_mday == 31) {
        /* "year": 2026. */
        snprintf(title, title_size, "%u", sy);
        return true;
    }

    if (same_year && card_is_quarter(&st, &et)) {
        /* "quarter": Jan–Mar (month abbreviations only). */
        snprintf(title, title_size, "%s" RANGE_SEPARATOR "%s",
                 sm_short, em_short);
        return true;
    }

    if (!same_year && whole_month) {
        /* "months" / "12month": month-aligned span crossing years. The title
         * keeps month abbreviations only; the year span moves to the subtitle
         * so no information is lost. */
        snprintf(title, title_size, "%s" RANGE_SEPARATOR "%s",
                 sm_short, em_short);
        if (subtitle && subtitle_size) {
            snprintf(subtitle, subtitle_size,
                     "%u" RANGE_SEPARATOR "%u", sy, ey);
        }
        return true;
    }

    if (!same_year) {
        /* Arbitrary cross-year range: keep month/day in the title and move the
         * year span to the subtitle so no information is lost. */
        snprintf(title, title_size, "%s %u" RANGE_SEPARATOR "%s %u",
                 sm_short, st.tm_mday, em_short, et.tm_mday);
        if (subtitle && subtitle_size) {
            snprintf(subtitle, subtitle_size,
                     "%u" RANGE_SEPARATOR "%u", sy, ey);
        }
        return true;
    }

    if (same_month) {
        /* Same month, several days: Nov 29–Nov 30. */
        snprintf(title, title_size, "%s %u" RANGE_SEPARATOR "%s %u",
                 sm_short, st.tm_mday, em_short, et.tm_mday);
    } else if (whole_month) {
        /* Same year, several whole months: Feb–Jun. */
        snprintf(title, title_size, "%s" RANGE_SEPARATOR "%s",
                 sm_short, em_short);
    } else {
        /* Same year, arbitrary multi-month span: Nov 30–Dec 1. */
        snprintf(title, title_size, "%s %u" RANGE_SEPARATOR "%s %u",
                 sm_short, st.tm_mday, em_short, et.tm_mday);
    }
    return true;
}

void ha_energy_date_selection_card_set_day(lv_obj_t *obj,
                                           unsigned year,
                                           unsigned month,
                                           unsigned day)
{
    LV_ASSERT_OBJ(obj, MY_CLASS);
    ha_energy_date_selection_card_t *card = (ha_energy_date_selection_card_t *)obj;
    if (year < 1900 || month < 1 || month > 12 || day < 1 || day > 31) {
        return;
    }
    card_set_whole_day_range(card, (int)year - 1900, (int)month - 1,
                             (int)day, (int)day);
    ha_energy_date_selection_card_refresh_date(obj);
}

bool ha_energy_date_selection_card_get_range(lv_obj_t *obj,
                                             time_t *start, time_t *end)
{
    LV_ASSERT_OBJ(obj, MY_CLASS);
    if (!start || !end) {
        return false;
    }
    ha_energy_date_selection_card_t *card = (ha_energy_date_selection_card_t *)obj;
    *start = card->range_start;
    *end = card->range_end;
    return true;
}

void ha_energy_date_selection_card_set_range(lv_obj_t *obj,
                                             time_t start, time_t end)
{
    LV_ASSERT_OBJ(obj, MY_CLASS);
    if (start > end) {
        return;
    }
    ha_energy_date_selection_card_t *card = (ha_energy_date_selection_card_t *)obj;
    struct tm first, last;
    if (localtime_r(&start, &first) && localtime_r(&end, &last) &&
        first.tm_hour == 0 && first.tm_min == 0 && first.tm_sec == 0 &&
        last.tm_hour == 23 && last.tm_min == 59 && last.tm_sec == 59) {
        card->range_shape = first.tm_mday == 1 &&
            last.tm_mday == card_days_in_month(last.tm_year, last.tm_mon)
                ? HA_ENERGY_RANGE_SHAPE_WHOLE_MONTH
                : HA_ENERGY_RANGE_SHAPE_WHOLE_DAY;
    } else {
        card->range_shape = HA_ENERGY_RANGE_SHAPE_ARBITRARY;
    }
    card->range_start = start;
    card->range_end = end;
    card->selected_preset = HA_ENERGY_DATE_SELECTION_CARD_NO_PRESET;
    card->follows_today = false;
    ha_energy_date_selection_card_refresh_date(obj);
}

void ha_energy_date_selection_card_select_range(lv_obj_t *obj,
                                                time_t start, time_t end)
{
    LV_ASSERT_OBJ(obj, MY_CLASS);
    if (start > end) return;
    ha_energy_date_selection_card_set_range(obj, start, end);
    ha_energy_date_selection_card_t *card = (ha_energy_date_selection_card_t *)obj;
    if (card->range_changed_cb) {
        card->range_changed_cb(obj, start, end,
                               card->range_changed_user_data);
    }
}

int ha_energy_date_selection_card_get_selected_preset(lv_obj_t *obj)
{
    LV_ASSERT_OBJ(obj, MY_CLASS);
    return ((ha_energy_date_selection_card_t *)obj)->selected_preset;
}

void ha_energy_date_selection_card_set_selected_preset(lv_obj_t *obj,
                                                       int preset)
{
    LV_ASSERT_OBJ(obj, MY_CLASS);
    ((ha_energy_date_selection_card_t *)obj)->selected_preset = preset;
}

void ha_energy_date_selection_card_set_range_changed_cb(
    lv_obj_t *obj, ha_energy_date_selection_card_range_changed_cb_t callback,
    void *user_data)
{
    LV_ASSERT_OBJ(obj, MY_CLASS);
    ha_energy_date_selection_card_t *card = (ha_energy_date_selection_card_t *)obj;
    card->range_changed_cb = callback;
    card->range_changed_user_data = user_data;
}

void ha_energy_date_selection_card_refresh_date(lv_obj_t *obj)
{
    LV_ASSERT_OBJ(obj, MY_CLASS);
    ha_energy_date_selection_card_t *card = (ha_energy_date_selection_card_t *)obj;
    char title[64];
    char subtitle[32];
    if (card_format_range(card, title, sizeof(title),
                          subtitle, sizeof(subtitle))) {
        lv_label_set_text(card->title_label, title);
        lv_label_set_text(card->subtitle_label, subtitle);
        if (subtitle[0] == '\0') {
            lv_obj_add_flag(card->subtitle_label, LV_OBJ_FLAG_HIDDEN);
        } else {
            lv_obj_remove_flag(card->subtitle_label, LV_OBJ_FLAG_HIDDEN);
        }
    }
}

void ha_energy_date_selection_card_refresh_today(lv_obj_t *obj)
{
    LV_ASSERT_OBJ(obj, MY_CLASS);
    if (!((ha_energy_date_selection_card_t *)obj)->follows_today) {
        return;
    }
    struct tm *now = sys_time_get_local_time();
    if (!now) {
        return;
    }
    ha_energy_date_selection_card_set_day(obj,
                                          now->tm_year + 1900,
                                          now->tm_mon + 1,
                                          now->tm_mday);
}

bool ha_energy_date_selection_card_get_date_text(lv_obj_t *obj,
                                                 char *buf,
                                                 size_t size)
{
    LV_ASSERT_OBJ(obj, MY_CLASS);
    if (!buf || size == 0) {
        return false;
    }
    char title[64];
    char subtitle[32];
    if (!card_format_range((ha_energy_date_selection_card_t *)obj,
                           title, sizeof(title), subtitle, sizeof(subtitle))) {
        return false;
    }
    snprintf(buf, size, "%s", title);
    return true;
}

void ha_energy_date_selection_card_set_body_click_cb(lv_obj_t *obj,
                                                     ha_energy_date_selection_card_body_click_cb_t callback,
                                                     void *user_data)
{
    LV_ASSERT_OBJ(obj, MY_CLASS);
    ha_energy_date_selection_card_t *card = (ha_energy_date_selection_card_t *)obj;
    card->body_click_cb = callback;
    card->body_click_user_data = user_data;
}

void ha_energy_date_selection_card_apply_theme(lv_obj_t *obj)
{
    LV_ASSERT_OBJ(obj, MY_CLASS);
    ha_energy_date_selection_card_t *card = (ha_energy_date_selection_card_t *)obj;
    const bool light = screen_theme_get() == SCREEN_THEME_LIGHT;
    const lv_color_t foreground = lv_color_hex(light ? CARD_TEXT_COLOR_LIGHT
                                                     : CARD_TEXT_COLOR_DARK);
    const lv_color_t subtitle_foreground = lv_color_hex(light ? CARD_SUBTITLE_COLOR_LIGHT
                                                              : CARD_SUBTITLE_COLOR_DARK);
    const lv_color_t background = lv_color_hex(light ? CARD_LIGHT_BACKGROUND_COLOR
                                                     : CARD_DARK_BACKGROUND_COLOR);

    lv_obj_set_style_bg_color(obj, background, 0);
    lv_obj_set_style_bg_color(obj,
                              lv_color_mix(foreground, background, CARD_PRESSED_MIX),
                              LV_STATE_PRESSED);
    lv_obj_set_style_bg_opa(obj, LV_OPA_COVER, 0);
    lv_obj_set_style_border_color(obj,
                                  lv_color_hex(light ? 0x000000 : 0xE1E1E1), 0);
    lv_obj_set_style_border_opa(obj, CARD_BORDER_OPA, 0);

    lv_obj_set_style_text_color(card->icon_label, foreground, 0);
    lv_obj_set_style_text_color(card->title_label, foreground, 0);
    lv_obj_set_style_text_color(card->subtitle_label, subtitle_foreground, 0);
    lv_obj_set_style_text_color(card->prev_icon_label, foreground, 0);
    lv_obj_set_style_text_color(card->next_icon_label, foreground, 0);

    lv_obj_set_style_bg_color(card->prev_btn, foreground, LV_STATE_PRESSED);
    lv_obj_set_style_bg_color(card->next_btn, foreground, LV_STATE_PRESSED);
}

static lv_obj_t *card_arrow_button_create(ha_energy_date_selection_card_t *card,
                                          const char *symbol)
{
    lv_obj_t *btn = lv_obj_create(&card->obj);
    lv_obj_remove_style_all(btn);
    lv_obj_remove_flag(btn, LV_OBJ_FLAG_SCROLLABLE | LV_OBJ_FLAG_EVENT_BUBBLE);
    lv_obj_add_flag(btn, LV_OBJ_FLAG_CLICKABLE);
    lv_obj_set_size(btn, ARROW_BUTTON_SIZE, ARROW_BUTTON_SIZE);
    lv_obj_set_style_radius(btn, LV_RADIUS_CIRCLE, 0);
    lv_obj_set_style_bg_opa(btn, LV_OPA_TRANSP, 0);
    lv_obj_set_style_bg_opa(btn, LV_OPA_10, LV_STATE_PRESSED);
    lv_obj_set_style_pad_all(btn, 0, 0);

    lv_obj_t *label = lv_label_create(btn);
    lv_obj_set_style_text_font(label, &ha_font_mdi_26, 0);
    ui_i18n_label_set_text(label, symbol);
    lv_obj_center(label);

    lv_obj_add_event_cb(btn,
                        ha_energy_date_selection_card_arrow_event_cb,
                        LV_EVENT_CLICKED,
                        card);
    return btn;
}

static void ha_energy_date_selection_card_constructor(const lv_obj_class_t *class_p,
                                                      lv_obj_t *obj)
{
    LV_UNUSED(class_p);
    ha_energy_date_selection_card_t *card = (ha_energy_date_selection_card_t *)obj;
    card->body_click_cb = NULL;
    card->body_click_user_data = NULL;
    card->range_shape = HA_ENERGY_RANGE_SHAPE_WHOLE_DAY;
    card->range_start = 0;
    card->range_end = 0;
    card->selected_preset = HA_ENERGY_DATE_SELECTION_CARD_NO_PRESET;
    card->follows_today = true;

    lv_obj_remove_flag(obj, LV_OBJ_FLAG_SCROLLABLE | LV_OBJ_FLAG_SCROLL_ON_FOCUS);
    lv_obj_set_style_radius(obj, CARD_RADIUS, 0);
    lv_obj_set_style_border_width(obj, 1, 0);
    lv_obj_set_style_bg_color(obj, lv_color_hex(CARD_DARK_BACKGROUND_COLOR), 0);
    lv_obj_set_style_bg_opa(obj, LV_OPA_COVER, 0);
    lv_obj_set_style_pad_all(obj, 0, 0);
    lv_obj_set_style_pad_hor(obj, 12, 0);
    lv_obj_set_style_pad_gap(obj, 8, 0);
    lv_obj_set_layout(obj, LV_LAYOUT_FLEX);
    lv_obj_set_flex_flow(obj, LV_FLEX_FLOW_ROW);
    lv_obj_set_flex_align(obj,
                          LV_FLEX_ALIGN_START,
                          LV_FLEX_ALIGN_CENTER,
                          LV_FLEX_ALIGN_CENTER);

    card->icon_label = lv_label_create(obj);
    lv_obj_set_style_text_font(card->icon_label, &ha_font_mdi_26, 0);
    ui_i18n_label_set_text(card->icon_label, MDI_SYMBOL_CALENDAR);
    lv_obj_add_flag(card->icon_label, LV_OBJ_FLAG_CLICKABLE);
    lv_obj_add_event_cb(card->icon_label,
                        ha_energy_date_selection_card_body_region_event_cb,
                        LV_EVENT_CLICKED,
                        card);

    card->text_container = lv_obj_create(obj);
    lv_obj_remove_style_all(card->text_container);
    lv_obj_remove_flag(card->text_container, LV_OBJ_FLAG_SCROLLABLE);
    lv_obj_add_flag(card->text_container, LV_OBJ_FLAG_CLICKABLE);
    lv_obj_add_event_cb(card->text_container,
                        ha_energy_date_selection_card_body_region_event_cb,
                        LV_EVENT_CLICKED,
                        card);
    lv_obj_set_flex_grow(card->text_container, 1);
    lv_obj_set_layout(card->text_container, LV_LAYOUT_FLEX);
    lv_obj_set_flex_flow(card->text_container, LV_FLEX_FLOW_COLUMN);
    lv_obj_set_flex_align(card->text_container,
                          LV_FLEX_ALIGN_CENTER,
                          LV_FLEX_ALIGN_START,
                          LV_FLEX_ALIGN_CENTER);
    lv_obj_set_style_pad_all(card->text_container, 0, 0);

    const lv_font_t *title_font = ha_ui_font_medium(CARD_TITLE_FONT_SIZE);
    card->title_label = lv_label_create(card->text_container);
    lv_obj_set_style_text_font(card->title_label, title_font, 0);
    lv_obj_set_style_text_align(card->title_label, LV_TEXT_ALIGN_LEFT, 0);
    lv_obj_set_width(card->title_label, LV_PCT(100));
    lv_obj_set_height(card->title_label, lv_font_get_line_height(title_font));
    lv_label_set_long_mode(card->title_label, LV_LABEL_LONG_DOT);

    const lv_font_t *subtitle_font = ha_ui_font_medium(CARD_SUBTITLE_FONT_SIZE);
    card->subtitle_label = lv_label_create(card->text_container);
    lv_obj_set_style_text_font(card->subtitle_label, subtitle_font, 0);
    lv_obj_set_style_text_align(card->subtitle_label, LV_TEXT_ALIGN_LEFT, 0);
    lv_obj_set_width(card->subtitle_label, LV_PCT(100));
    lv_obj_set_height(card->subtitle_label, lv_font_get_line_height(subtitle_font));
    lv_label_set_long_mode(card->subtitle_label, LV_LABEL_LONG_DOT);
    lv_obj_add_flag(card->subtitle_label, LV_OBJ_FLAG_HIDDEN);

    card->prev_btn = card_arrow_button_create(card, MDI_SYMBOL_CHEVRON_LEFT);
    card->next_btn = card_arrow_button_create(card, MDI_SYMBOL_CHEVRON_RIGHT);
    card->prev_icon_label = lv_obj_get_child(card->prev_btn, 0);
    card->next_icon_label = lv_obj_get_child(card->next_btn, 0);

    struct tm *now = sys_time_get_local_time();
    if (now) {
        ha_energy_date_selection_card_set_day(obj,
                                              now->tm_year + 1900,
                                              now->tm_mon + 1,
                                              now->tm_mday);
    } else {
        time_t epoch = time(NULL);
        struct tm fallback;
        if (localtime_r(&epoch, &fallback)) {
            ha_energy_date_selection_card_set_day(obj,
                                                  fallback.tm_year + 1900,
                                                  fallback.tm_mon + 1,
                                                  fallback.tm_mday);
        }
    }

    ha_energy_date_selection_card_apply_theme(obj);
}

static void ha_energy_date_selection_card_body_region_event_cb(lv_event_t *event)
{
    lv_event_stop_bubbling(event);

    ha_energy_date_selection_card_t *card = lv_event_get_user_data(event);
    if (!card || !card->body_click_cb) {
        return;
    }
    card->body_click_cb(&card->obj, card->body_click_user_data);
}

static void ha_energy_date_selection_card_arrow_event_cb(lv_event_t *event)
{
    lv_event_stop_bubbling(event);

    ha_energy_date_selection_card_t *card = lv_event_get_user_data(event);
    if (!card) {
        return;
    }

    const int direction = lv_event_get_target_obj(event) == card->next_btn ? 1 : -1;
    card_step_range(card, direction);
    card->selected_preset = HA_ENERGY_DATE_SELECTION_CARD_NO_PRESET;
    card->follows_today = false;
    ha_energy_date_selection_card_refresh_date(&card->obj);
    if (card->range_changed_cb) {
        card->range_changed_cb(&card->obj, card->range_start,
                               card->range_end, card->range_changed_user_data);
    }
}
