/*******************************************************************************
 * Size: 24 px
 * Bpp: 4
 * Opts: --font Roboto.ttf -r 0xB0,0xB7,0x2013,0x2014,0x2018,0x2019,0x201C,0x201D,0x2022,0x2026 --size 24 --format lvgl --bpp 4 --no-compress -o font_trip_sym_24.c --lv-include lvgl.h
 ******************************************************************************/

#include "lvgl.h"

#ifndef FONT_TRIP_SYM_24
#define FONT_TRIP_SYM_24 1
#endif

#if FONT_TRIP_SYM_24

/*-----------------
 *    BITMAPS
 *----------------*/

/*Store the image of the glyphs*/
static LV_ATTRIBUTE_LARGE_CONST const uint8_t glyph_bitmap[] = {
    /* U+00B0 "°" */
    0x2, 0xbf, 0xc3, 0x1, 0xef, 0xbe, 0xf2, 0x6f,
    0x40, 0x2f, 0x86, 0xf4, 0x2, 0xf8, 0x1f, 0xfb,
    0xef, 0x30, 0x3c, 0xfd, 0x40,

    /* U+00B7 "·" */
    0x0, 0x10, 0x1e, 0xfa, 0x4f, 0xfe, 0xc, 0xf7,

    /* U+2013 "–" */
    0x4, 0x44, 0x44, 0x44, 0x44, 0x44, 0x32, 0xff,
    0xff, 0xff, 0xff, 0xff, 0xfc, 0x2f, 0xff, 0xff,
    0xff, 0xff, 0xff, 0xc0,

    /* U+2014 "—" */
    0x24, 0x44, 0x44, 0x44, 0x44, 0x44, 0x44, 0x44,
    0x27, 0xff, 0xff, 0xff, 0xff, 0xff, 0xff, 0xff,
    0xf6, 0x7f, 0xff, 0xff, 0xff, 0xff, 0xff, 0xff,
    0xff, 0x60,

    /* U+2018 "‘" */
    0x3, 0xc3, 0xd, 0xf7, 0x6f, 0xf0, 0xbf, 0xb0,
    0xdf, 0xa0, 0xdf, 0xa0,

    /* U+2019 "’" */
    0x5, 0xff, 0x30, 0x5f, 0xf2, 0x6, 0xff, 0x10,
    0x9f, 0xc0, 0x1f, 0xf4, 0x1, 0xb8, 0x0, 0x0,
    0x0, 0x0,

    /* U+201C "“" */
    0x2, 0xc4, 0x2, 0xc3, 0xc, 0xf8, 0xd, 0xf7,
    0x4f, 0xf1, 0x5f, 0xf0, 0x9f, 0xd0, 0xaf, 0xc0,
    0xbf, 0xc0, 0xcf, 0xb0, 0xbf, 0xc0, 0xcf, 0xb0,

    /* U+201D "”" */
    0x2, 0xff, 0x54, 0xff, 0x40, 0x2f, 0xf5, 0x4f,
    0xf3, 0x3, 0xff, 0x35, 0xff, 0x20, 0x7f, 0xe0,
    0x8f, 0xd0, 0xd, 0xf7, 0xe, 0xf5, 0x0, 0x9b,
    0x1, 0xaa, 0x0, 0x0, 0x0, 0x0, 0x0, 0x0,

    /* U+2022 "•" */
    0x0, 0x67, 0x30, 0xd, 0xff, 0xf4, 0x5f, 0xff,
    0xfb, 0x6f, 0xff, 0xfc, 0x2f, 0xff, 0xf8, 0x6,
    0xef, 0xa0,

    /* U+2026 "…" */
    0x0, 0x10, 0x0, 0x1, 0x0, 0x0, 0x10, 0x1,
    0xef, 0x90, 0xa, 0xfd, 0x0, 0x7f, 0xe2, 0x5f,
    0xfe, 0x0, 0xff, 0xf4, 0xc, 0xff, 0x61, 0xcf,
    0x70, 0x8, 0xfc, 0x0, 0x6f, 0xd1
};


/*---------------------
 *  GLYPH DESCRIPTION
 *--------------------*/

static const lv_font_fmt_txt_glyph_dsc_t glyph_dsc[] = {
    {.bitmap_index = 0, .adv_w = 0, .box_w = 0, .box_h = 0, .ofs_x = 0, .ofs_y = 0} /* id = 0 reserved */,
    {.bitmap_index = 0, .adv_w = 146, .box_w = 7, .box_h = 6, .ofs_x = 1, .ofs_y = 11},
    {.bitmap_index = 21, .adv_w = 108, .box_w = 4, .box_h = 4, .ofs_x = 1, .ofs_y = 7},
    {.bitmap_index = 29, .adv_w = 248, .box_w = 13, .box_h = 3, .ofs_x = 1, .ofs_y = 7},
    {.bitmap_index = 49, .adv_w = 297, .box_w = 17, .box_h = 3, .ofs_x = 1, .ofs_y = 7},
    {.bitmap_index = 75, .adv_w = 84, .box_w = 4, .box_h = 6, .ofs_x = 1, .ofs_y = 12},
    {.bitmap_index = 87, .adv_w = 83, .box_w = 5, .box_h = 7, .ofs_x = 0, .ofs_y = 11},
    {.bitmap_index = 105, .adv_w = 148, .box_w = 8, .box_h = 6, .ofs_x = 1, .ofs_y = 12},
    {.bitmap_index = 129, .adv_w = 149, .box_w = 9, .box_h = 7, .ofs_x = 0, .ofs_y = 11},
    {.bitmap_index = 161, .adv_w = 134, .box_w = 6, .box_h = 6, .ofs_x = 1, .ofs_y = 6},
    {.bitmap_index = 179, .adv_w = 271, .box_w = 15, .box_h = 4, .ofs_x = 1, .ofs_y = 0}
};

/*---------------------
 *  CHARACTER MAPPING
 *--------------------*/

static const uint16_t unicode_list_0[] = {
    0x0, 0x7, 0x1f63, 0x1f64, 0x1f68, 0x1f69, 0x1f6c, 0x1f6d,
    0x1f72, 0x1f76
};

/*Collect the unicode lists and glyph_id offsets*/
static const lv_font_fmt_txt_cmap_t cmaps[] =
{
    {
        .range_start = 176, .range_length = 8055, .glyph_id_start = 1,
        .unicode_list = unicode_list_0, .glyph_id_ofs_list = NULL, .list_length = 10, .type = LV_FONT_FMT_TXT_CMAP_SPARSE_TINY
    }
};

/*-----------------
 *    KERNING
 *----------------*/


/*Map glyph_ids to kern left classes*/
static const uint8_t kern_left_class_mapping[] =
{
    0, 0, 0, 0, 0, 1, 1, 1,
    1, 0, 2
};

/*Map glyph_ids to kern right classes*/
static const uint8_t kern_right_class_mapping[] =
{
    0, 0, 0, 0, 0, 1, 1, 1,
    1, 0, 0
};

/*Kern values between classes*/
static const int8_t kern_class_values[] =
{
    -7, -53
};


/*Collect the kern class' data in one place*/
static const lv_font_fmt_txt_kern_classes_t kern_classes =
{
    .class_pair_values   = kern_class_values,
    .left_class_mapping  = kern_left_class_mapping,
    .right_class_mapping = kern_right_class_mapping,
    .left_class_cnt      = 2,
    .right_class_cnt     = 1,
};

/*--------------------
 *  ALL CUSTOM DATA
 *--------------------*/


static const lv_font_fmt_txt_dsc_t font_dsc = {
    .glyph_bitmap = glyph_bitmap,
    .glyph_dsc = glyph_dsc,
    .cmaps = cmaps,
    .kern_dsc = &kern_classes,
    .kern_scale = 16,
    .cmap_num = 1,
    .bpp = 4,
    .kern_classes = 1,
    .bitmap_format = 0,
};



/*-----------------
 *  PUBLIC FONT
 *----------------*/

/*Initialize a public general font descriptor*/
const lv_font_t font_trip_sym_24 = {
    .get_glyph_dsc = lv_font_get_glyph_dsc_fmt_txt,    /*Function pointer to get glyph's data*/
    .get_glyph_bitmap = lv_font_get_bitmap_fmt_txt,    /*Function pointer to get glyph's bitmap*/
    .line_height = 18,          /*The maximum line height required by the font*/
    .base_line = 0,             /*Baseline measured from the bottom of the line*/
    .subpx = LV_FONT_SUBPX_NONE,
    .release_glyph = NULL,
    .kerning = 0,
    .static_bitmap = 0,
    .underline_position = -2,
    .underline_thickness = 1,
    .dsc = &font_dsc,          /*The custom font data. Will be accessed by `get_glyph_bitmap/dsc` */
    .fallback = NULL,
    .user_data = NULL,
};



#endif /*#if FONT_TRIP_SYM_24*/

