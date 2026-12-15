#include "ha_ui_font.h"

#include <stdatomic.h>

#include "assets/ha_ui_assets.h"
#include "esp_log.h"
#include "font_render_worker.h"

#define HA_UI_TTF_PATH "/Littlefs/fonts/NotoSansKR-Regular.ttf"

typedef struct {
    uint32_t size;
    lv_font_t *regular;
    lv_font_t *medium;
} ha_ui_ttf_entry_t;

static ha_ui_ttf_entry_t s_ttf_fonts[] = {
    {.size = 12}, {.size = 14}, {.size = 16}, {.size = 20},
    {.size = 24}, {.size = 30}, {.size = 36},
};

/* The TTF is installed and preloaded by a low-priority task. Keep FreeType
 * away from the path until that task has published a complete file. */
static atomic_bool s_ttf_available = ATOMIC_VAR_INIT(false);
static atomic_bool s_ttf_refresh_pending = ATOMIC_VAR_INIT(false);

typedef struct {
    uint32_t size;
    bool medium;
    const lv_font_t *source;
    lv_font_t font;
    bool initialized;
} ha_ui_bitmap_entry_t;

/* Match the generated font's size and weight exactly. Missing combinations
 * continue to use FreeType directly. */
static ha_ui_bitmap_entry_t s_bitmap_fonts[] = {
    {.size = 12, .medium = false, .source = &ha_font_misan_regular_12},
    {.size = 14, .medium = false, .source = &ha_font_misan_regular_14},
    {.size = 16, .medium = false, .source = &ha_font_misan_regular_16},
    {.size = 20, .medium = false, .source = &ha_font_misan_regular_20},
    {.size = 24, .medium = false, .source = &ha_font_misan_regular_24},
    {.size = 12, .medium = true, .source = &ha_font_misan_medium_12},
    {.size = 14, .medium = true, .source = &ha_font_misan_medium_14},
    {.size = 16, .medium = true, .source = &ha_font_misan_medium_16},
    {.size = 20, .medium = true, .source = &ha_font_misan_medium_20},
    {.size = 24, .medium = true, .source = &ha_font_misan_medium_24},
    {.size = 30, .medium = true, .source = &ha_font_misan_medium_30},
    {.size = 36, .medium = true, .source = &ha_font_misan_medium_36},
};

static lv_font_t *ha_ui_ttf_get(uint32_t size, bool medium)
{
    if (!atomic_load_explicit(&s_ttf_available, memory_order_acquire)) {
        return NULL;
    }

    for (size_t i = 0; i < sizeof(s_ttf_fonts) / sizeof(s_ttf_fonts[0]); i++) {
        ha_ui_ttf_entry_t *entry = &s_ttf_fonts[i];
        if (entry->size != size) continue;

        lv_font_t **slot = medium ? &entry->medium : &entry->regular;
        if (!*slot) {
            /* Only a Regular TTF is bundled; bold emulates Medium. */
            *slot = lv_freetype_font_create(HA_UI_TTF_PATH,
                                            LV_FREETYPE_FONT_RENDER_MODE_BITMAP,
                                            size,
                                            medium ? LV_FREETYPE_FONT_STYLE_BOLD
                                                   : LV_FREETYPE_FONT_STYLE_NORMAL);
            if (*slot && !ha_font_render_worker_attach(*slot)) {
                lv_freetype_font_delete(*slot);
                *slot = NULL;
            }
            if (!*slot) {
                ESP_LOGE("ha_ui_font", "Unable to create %s %u px TTF font",
                         medium ? "medium" : "regular", (unsigned)size);
            }
        }
        return *slot;
    }

    ESP_LOGE("ha_ui_font", "Unsupported TTF font size: %u", (unsigned)size);
    return NULL;
}

static const lv_font_t *ha_ui_bitmap_get(ha_ui_bitmap_entry_t *entry)
{
    if (!entry->initialized) {
        /* Generated fonts are const, so copy the descriptor before setting
         * LVGL's per-glyph fallback. Glyph data remains shared in flash. */
        entry->font = *entry->source;
        entry->initialized = true;
    }
    if (!entry->font.fallback) {
        entry->font.fallback = ha_ui_ttf_get(entry->size, entry->medium);
    }
    return &entry->font;
}

static const lv_font_t *ha_ui_font_get(uint32_t size, bool medium)
{
    for (size_t i = 0; i < sizeof(s_bitmap_fonts) / sizeof(s_bitmap_fonts[0]); i++) {
        ha_ui_bitmap_entry_t *entry = &s_bitmap_fonts[i];
        if (entry->size == size && entry->medium == medium) {
            return ha_ui_bitmap_get(entry);
        }
    }

    lv_font_t *font = ha_ui_ttf_get(size, medium);
    return font ? font : LV_FONT_DEFAULT;
}

const lv_font_t *ha_ui_font_regular(uint32_t size)
{
    return ha_ui_font_get(size, false);
}

const lv_font_t *ha_ui_font_medium(uint32_t size)
{
    return ha_ui_font_get(size, true);
}

void ha_ui_font_set_ttf_available(bool available)
{
    atomic_store_explicit(&s_ttf_available, available, memory_order_release);
    atomic_store_explicit(&s_ttf_refresh_pending, available, memory_order_release);
}

bool ha_ui_font_refresh_fallbacks(void)
{
    if (!atomic_exchange_explicit(&s_ttf_refresh_pending, false,
                                  memory_order_acq_rel)) {
        return false;
    }

    bool changed = false;
    for (size_t i = 0; i < sizeof(s_bitmap_fonts) / sizeof(s_bitmap_fonts[0]); ++i) {
        ha_ui_bitmap_entry_t *entry = &s_bitmap_fonts[i];
        if (!entry->initialized || entry->font.fallback) continue;

        lv_font_t *fallback = ha_ui_ttf_get(entry->size, entry->medium);
        if (fallback) {
            entry->font.fallback = fallback;
            changed = true;
        }
    }
    return changed;
}
