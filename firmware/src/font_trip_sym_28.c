/*******************************************************************************
 * Size: 28 px
 * Bpp: 4
 * Opts: --font Roboto.ttf -r 0xB0,0xB7,0x2013,0x2014,0x2018,0x2019,0x201C,0x201D,0x2022,0x2026 --size 28 --format lvgl --bpp 4 --no-compress -o font_trip_sym_28.c --lv-include lvgl.h
 ******************************************************************************/

#include "lvgl.h"

#ifndef FONT_TRIP_SYM_28
#define FONT_TRIP_SYM_28 1
#endif

#if FONT_TRIP_SYM_28

/*-----------------
 *    BITMAPS
 *----------------*/

/*Store the image of the glyphs*/
static LV_ATTRIBUTE_LARGE_CONST const uint8_t glyph_bitmap[] = {
    /* U+00B0 "°" */
    0x0, 0x7e, 0xfc, 0x30, 0x8, 0xff, 0xff, 0xf3,
    0x1f, 0xe2, 0x7, 0xfb, 0x3f, 0xb0, 0x0, 0xfe,
    0x1f, 0xe2, 0x6, 0xfb, 0x9, 0xff, 0xff, 0xf4,
    0x0, 0x7e, 0xfc, 0x40,

    /* U+00B7 "·" */
    0x3, 0x98, 0x10, 0xef, 0xfa, 0xf, 0xff, 0xb0,
    0x7f, 0xe3,

    /* U+2013 "–" */
    0x9a, 0xaa, 0xaa, 0xaa, 0xaa, 0xaa, 0xaa, 0xd,
    0xff, 0xff, 0xff, 0xff, 0xff, 0xff, 0xf1, 0xdf,
    0xff, 0xff, 0xff, 0xff, 0xff, 0xff, 0x10,

    /* U+2014 "—" */
    0x2a, 0xaa, 0xaa, 0xaa, 0xaa, 0xaa, 0xaa, 0xaa,
    0xaa, 0xa3, 0x3f, 0xff, 0xff, 0xff, 0xff, 0xff,
    0xff, 0xff, 0xff, 0xf5, 0x3f, 0xff, 0xff, 0xff,
    0xff, 0xff, 0xff, 0xff, 0xff, 0xf5,

    /* U+2018 "‘" */
    0x0, 0x87, 0x0, 0x5f, 0xf5, 0xe, 0xfd, 0x5,
    0xff, 0x70, 0x8f, 0xf4, 0xa, 0xff, 0x40, 0xaf,
    0xf4, 0x0,

    /* U+2019 "’" */
    0x0, 0xff, 0xe0, 0xf, 0xfd, 0x1, 0xff, 0xc0,
    0x3f, 0xf9, 0x8, 0xff, 0x31, 0xff, 0xa0, 0x6,
    0xb0, 0x0,

    /* U+201C "“" */
    0x0, 0x69, 0x0, 0xa, 0x50, 0x4, 0xff, 0x70,
    0xaf, 0xf1, 0xd, 0xfe, 0x3, 0xff, 0x80, 0x3f,
    0xf9, 0xa, 0xff, 0x30, 0x6f, 0xf6, 0xd, 0xff,
    0x0, 0x8f, 0xf6, 0xe, 0xff, 0x0, 0x8f, 0xf6,
    0xe, 0xff, 0x0,

    /* U+201D "”" */
    0x0, 0xdf, 0xf1, 0x4f, 0xfa, 0x0, 0xdf, 0xf0,
    0x4f, 0xf9, 0x0, 0xef, 0xf0, 0x5f, 0xf8, 0x0,
    0xff, 0xc0, 0x7f, 0xf5, 0x5, 0xff, 0x60, 0xcf,
    0xe0, 0xd, 0xfd, 0x4, 0xff, 0x60, 0x4, 0xc2,
    0x0, 0x99, 0x0,

    /* U+2022 "•" */
    0x0, 0x15, 0x40, 0x0, 0x4f, 0xff, 0xe2, 0xe,
    0xff, 0xff, 0xb1, 0xff, 0xff, 0xfe, 0x1f, 0xff,
    0xff, 0xd0, 0xcf, 0xff, 0xf8, 0x1, 0xae, 0xe9,
    0x0,

    /* U+2026 "…" */
    0x3, 0x97, 0x0, 0x1, 0x89, 0x20, 0x1, 0x89,
    0x20, 0xe, 0xff, 0x90, 0xa, 0xff, 0xd0, 0xa,
    0xff, 0xd0, 0xf, 0xff, 0xb0, 0xc, 0xff, 0xf0,
    0xc, 0xff, 0xf0, 0x7, 0xfd, 0x30, 0x4, 0xee,
    0x60, 0x4, 0xee, 0x60
};


/*---------------------
 *  GLYPH DESCRIPTION
 *--------------------*/

static const lv_font_fmt_txt_glyph_dsc_t glyph_dsc[] = {
    {.bitmap_index = 0, .adv_w = 0, .box_w = 0, .box_h = 0, .ofs_x = 0, .ofs_y = 0} /* id = 0 reserved */,
    {.bitmap_index = 0, .adv_w = 170, .box_w = 8, .box_h = 7, .ofs_x = 1, .ofs_y = 13},
    {.bitmap_index = 28, .adv_w = 126, .box_w = 5, .box_h = 4, .ofs_x = 1, .ofs_y = 8},
    {.bitmap_index = 38, .adv_w = 289, .box_w = 15, .box_h = 3, .ofs_x = 2, .ofs_y = 8},
    {.bitmap_index = 61, .adv_w = 347, .box_w = 20, .box_h = 3, .ofs_x = 1, .ofs_y = 8},
    {.bitmap_index = 91, .adv_w = 98, .box_w = 5, .box_h = 7, .ofs_x = 1, .ofs_y = 14},
    {.bitmap_index = 109, .adv_w = 97, .box_w = 5, .box_h = 7, .ofs_x = 0, .ofs_y = 14},
    {.bitmap_index = 127, .adv_w = 172, .box_w = 10, .box_h = 7, .ofs_x = 1, .ofs_y = 14},
    {.bitmap_index = 162, .adv_w = 174, .box_w = 10, .box_h = 7, .ofs_x = 0, .ofs_y = 14},
    {.bitmap_index = 197, .adv_w = 156, .box_w = 7, .box_h = 7, .ofs_x = 1, .ofs_y = 7},
    {.bitmap_index = 222, .adv_w = 316, .box_w = 18, .box_h = 4, .ofs_x = 1, .ofs_y = 0}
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
    -8, -62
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
const lv_font_t font_trip_sym_28 = {
    .get_glyph_dsc = lv_font_get_glyph_dsc_fmt_txt,    /*Function pointer to get glyph's data*/
    .get_glyph_bitmap = lv_font_get_bitmap_fmt_txt,    /*Function pointer to get glyph's bitmap*/
    .line_height = 21,          /*The maximum line height required by the font*/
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



#endif /*#if FONT_TRIP_SYM_28*/

