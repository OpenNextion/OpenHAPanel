#include <ft2build.h>
#include FT_FREETYPE_H
#include FT_MODULE_H
#include FT_SYSTEM_H

#include <stdio.h>
#include <string.h>

#include "esp_heap_caps.h"
#include "esp_log.h"
#include "freetype_psram.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"

#define HA_UI_TTF_PATH "/Littlefs/fonts/NotoSansKR-Regular.ttf"

/* FT_New_Memory_Face does not copy the data. Keep it until FreeType stops. */
static FT_Byte *s_font_data;
static FT_Long s_font_size;

/* FreeType keeps this allocator pointer for the lifetime of its library. */
static void *ft_psram_alloc(FT_Memory memory, long size)
{
    (void)memory;
    return size > 0 ? heap_caps_malloc((size_t)size,
                                       MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT) : NULL;
}

static void *ft_psram_realloc(FT_Memory memory, long old_size, long new_size, void *block)
{
    (void)memory;
    (void)old_size;
    if (new_size <= 0) {
        heap_caps_free(block);
        return NULL;
    }
    return heap_caps_realloc(block, (size_t)new_size,
                             MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
}

static void ft_psram_free(FT_Memory memory, void *block)
{
    (void)memory;
    heap_caps_free(block);
}

static struct FT_MemoryRec_ s_ft_psram_memory = {
    .user = NULL,
    .alloc = ft_psram_alloc,
    .free = ft_psram_free,
    .realloc = ft_psram_realloc,
};

bool ha_freetype_preload_psram(void)
{
    if (s_font_data) return true;

    FILE *file = fopen(HA_UI_TTF_PATH, "rb");
    if (!file) return false;

    if (fseek(file, 0, SEEK_END) != 0) {
        fclose(file);
        return false;
    }
    long size = ftell(file);
    if (size <= 0 || fseek(file, 0, SEEK_SET) != 0) {
        fclose(file);
        return false;
    }

    FT_Byte *data = heap_caps_malloc((size_t)size,
                                     MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
    if (!data) {
        fclose(file);
        ESP_LOGE("freetype_psram", "No contiguous PSRAM for %ld-byte font", size);
        return false;
    }

    size_t read_size = 0;
    while (read_size < (size_t)size) {
        size_t remaining = (size_t)size - read_size;
        size_t chunk = remaining < 32 * 1024 ? remaining : 32 * 1024;
        size_t count = fread(data + read_size, 1, chunk, file);
        if (count == 0) break;
        read_size += count;
        vTaskDelay(1);
    }
    fclose(file);
    if (read_size != (size_t)size) {
        heap_caps_free(data);
        return false;
    }

    /* Publish the pointer only after the whole file has been read. The font
     * installer publishes its separate ready flag after this function. */
    s_font_data = data;
    s_font_size = size;
    ESP_LOGI("freetype_psram", "TTF preloaded into PSRAM: %ld bytes", size);
    return true;
}

FT_Error ha_freetype_init_psram(FT_Library *library)
{
    FT_Error error = FT_New_Library(&s_ft_psram_memory, library);
    if (error) return error;

    FT_Add_Default_Modules(*library);
    FT_Set_Default_Properties(*library);
    ESP_LOGI("freetype_psram", "FreeType allocations routed to PSRAM");
    return 0;
}

FT_Error ha_freetype_done_psram(FT_Library library)
{
    FT_Error error = FT_Done_Library(library);
    if (!error) {
        heap_caps_free(s_font_data);
        s_font_data = NULL;
        s_font_size = 0;
    }
    return error;
}

FT_Error ha_freetype_new_face_psram(FT_Library library, const char *pathname,
                                    FT_Long face_index, FT_Face *face)
{
    if (!pathname || !face) return FT_Err_Invalid_Argument;

    if (strcmp(pathname, HA_UI_TTF_PATH) != 0) {
        FT_Open_Args args = {
            .flags = FT_OPEN_PATHNAME,
            .pathname = (char *)pathname,
        };
        return FT_Open_Face(library, &args, face_index, face);
    }

    if (!s_font_data) {
        if (!ha_freetype_preload_psram()) return FT_Err_Cannot_Open_Resource;
    }

    return FT_New_Memory_Face(library, s_font_data, s_font_size, face_index, face);
}
