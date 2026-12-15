/*******************************************************************************
 * Size: 12 px
 * Bpp: 4
 * Opts: --bpp 4 --size 12 --no-compress --stride 1 --align 1 --font materialdesignicons-webfont.ttf --range 983109,983117,983124,983133 --format lvgl -o ha_font_mdi_12.c
 ******************************************************************************/

#ifdef __has_include
    #if __has_include("lvgl.h")
        #ifndef LV_LVGL_H_INCLUDE_SIMPLE
            #define LV_LVGL_H_INCLUDE_SIMPLE
        #endif
    #endif
#endif

#ifdef LV_LVGL_H_INCLUDE_SIMPLE
    #include "lvgl.h"
#else
    #include "lvgl/lvgl.h"
#endif



#ifndef HA_FONT_MDI_12
#define HA_FONT_MDI_12 1
#endif

#if HA_FONT_MDI_12

/*-----------------
 *    BITMAPS
 *----------------*/

/*Store the image of the glyphs*/
static LV_ATTRIBUTE_LARGE_CONST const uint8_t glyph_bitmap[] = {
    /* U+F0045 "󰁅" */
    0x0, 0x2, 0x50, 0x0, 0x0, 0x0, 0x4b, 0x0,
    0x0, 0x0, 0x4, 0xb0, 0x0, 0x0, 0x0, 0x4b,
    0x0, 0x10, 0x7b, 0x4, 0xb0, 0x4d, 0x0, 0xab,
    0x4b, 0x4e, 0x30, 0x0, 0xae, 0xee, 0x30, 0x0,
    0x0, 0xae, 0x30, 0x0, 0x0, 0x0, 0x20, 0x0,
    0x0,

    /* U+F004D "󰁍" */
    0x0, 0x1, 0x20, 0x0, 0x0, 0x1, 0xd6, 0x0,
    0x0, 0x1, 0xd7, 0x0, 0x0, 0x1, 0xd8, 0x0,
    0x0, 0x0, 0xaf, 0xff, 0xff, 0xff, 0x1, 0xd8,
    0x0, 0x0, 0x0, 0x1, 0xd8, 0x0, 0x0, 0x0,
    0x1, 0xd7, 0x0, 0x0, 0x0, 0x1, 0x10, 0x0,
    0x0,

    /* U+F0054 "󰁔" */
    0x0, 0x2, 0x10, 0x0, 0x0, 0x6, 0xd1, 0x0,
    0x0, 0x0, 0x7d, 0x10, 0x0, 0x0, 0x7, 0xd1,
    0xff, 0xff, 0xff, 0xfa, 0x0, 0x0, 0x8, 0xd1,
    0x0, 0x0, 0x8d, 0x10, 0x0, 0x7, 0xd1, 0x0,
    0x0, 0x1, 0x10, 0x0,

    /* U+F005D "󰁝" */
    0x0, 0x0, 0x20, 0x0, 0x0, 0x0, 0xaf, 0x30,
    0x0, 0x0, 0xad, 0xee, 0x30, 0x0, 0xab, 0x4b,
    0x4e, 0x30, 0x7b, 0x4, 0xb0, 0x4d, 0x0, 0x0,
    0x4b, 0x0, 0x10, 0x0, 0x4, 0xb0, 0x0, 0x0,
    0x0, 0x4b, 0x0, 0x0, 0x0, 0x2, 0x50, 0x0,
    0x0
};


/*---------------------
 *  GLYPH DESCRIPTION
 *--------------------*/

static const lv_font_fmt_txt_glyph_dsc_t glyph_dsc[] = {
    {.bitmap_index = 0, .adv_w = 0, .box_w = 0, .box_h = 0, .ofs_x = 0, .ofs_y = 0} /* id = 0 reserved */,
    {.bitmap_index = 0, .adv_w = 192, .box_w = 9, .box_h = 9, .ofs_x = 2, .ofs_y = 0},
    {.bitmap_index = 41, .adv_w = 192, .box_w = 9, .box_h = 9, .ofs_x = 2, .ofs_y = 0},
    {.bitmap_index = 82, .adv_w = 192, .box_w = 8, .box_h = 9, .ofs_x = 2, .ofs_y = 0},
    {.bitmap_index = 118, .adv_w = 192, .box_w = 9, .box_h = 9, .ofs_x = 2, .ofs_y = 0}
};

/*---------------------
 *  CHARACTER MAPPING
 *--------------------*/

static const uint16_t unicode_list_0[] = {
    0x0, 0x8, 0xf, 0x18
};

/*Collect the unicode lists and glyph_id offsets*/
static const lv_font_fmt_txt_cmap_t cmaps[] =
{
    {
        .range_start = 983109, .range_length = 25, .glyph_id_start = 1,
        .unicode_list = unicode_list_0, .glyph_id_ofs_list = NULL, .list_length = 4, .type = LV_FONT_FMT_TXT_CMAP_SPARSE_TINY
    }
};



/*--------------------
 *  ALL CUSTOM DATA
 *--------------------*/

#if LVGL_VERSION_MAJOR == 8
/*Store all the custom data of the font*/
static  lv_font_fmt_txt_glyph_cache_t cache;
#endif

#if LVGL_VERSION_MAJOR >= 8
static const lv_font_fmt_txt_dsc_t font_dsc = {
#else
static lv_font_fmt_txt_dsc_t font_dsc = {
#endif
    .glyph_bitmap = glyph_bitmap,
    .glyph_dsc = glyph_dsc,
    .cmaps = cmaps,
    .kern_dsc = NULL,
    .kern_scale = 0,
    .cmap_num = 1,
    .bpp = 4,
    .kern_classes = 0,
    .bitmap_format = 0,
#if LVGL_VERSION_MAJOR == 8
    .cache = &cache
#endif

};



/*-----------------
 *  PUBLIC FONT
 *----------------*/

/*Initialize a public general font descriptor*/
#if LVGL_VERSION_MAJOR >= 8
const lv_font_t ha_font_mdi_12 = {
#else
lv_font_t ha_font_mdi_12 = {
#endif
    .get_glyph_dsc = lv_font_get_glyph_dsc_fmt_txt,    /*Function pointer to get glyph's data*/
    .get_glyph_bitmap = lv_font_get_bitmap_fmt_txt,    /*Function pointer to get glyph's bitmap*/
    .line_height = 9,          /*The maximum line height required by the font*/
    .base_line = 0,             /*Baseline measured from the bottom of the line*/
#if !(LVGL_VERSION_MAJOR == 6 && LVGL_VERSION_MINOR == 0)
    .subpx = LV_FONT_SUBPX_NONE,
#endif
#if LV_VERSION_CHECK(7, 4, 0) || LVGL_VERSION_MAJOR >= 8
    .underline_position = 0,
    .underline_thickness = 0,
#endif
    .static_bitmap = 0,
    .dsc = &font_dsc,          /*The custom font data. Will be accessed by `get_glyph_bitmap/dsc` */
#if LV_VERSION_CHECK(8, 2, 0) || LVGL_VERSION_MAJOR >= 9
    .fallback = NULL,
#endif
    .user_data = NULL,
};



#endif /*#if HA_FONT_MDI_12*/
