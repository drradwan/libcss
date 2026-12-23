/*
 * This file is part of LibCSS
 * Licensed under the MIT License,
 *                http://www.opensource.org/licenses/mit-license.php
 * Copyright 2009 John-Mark Bell <jmb@netsurf-browser.org>
 */

#ifndef libcss_computed_h_
#define libcss_computed_h_

#ifdef __cplusplus
extern "C"
{
#endif

#include <libwapcaplet/libwapcaplet.h>

#include <libcss/errors.h>
#include <libcss/functypes.h>
#include <libcss/properties.h>
#include <libcss/types.h>
#include <libcss/unit.h>

struct css_hint;
struct css_select_handler;

typedef struct css_computed_counter {
	lwc_string *name;
	css_fixed value;
} css_computed_counter;

typedef struct css_computed_clip_rect {
	css_fixed top;
	css_fixed right;
	css_fixed bottom;
	css_fixed left;

	css_unit tunit;
	css_unit runit;
	css_unit bunit;
	css_unit lunit;

	bool top_auto;
	bool right_auto;
	bool bottom_auto;
	bool left_auto;
} css_computed_clip_rect;

enum css_computed_content_type {
	CSS_COMPUTED_CONTENT_NONE		= 0,
	CSS_COMPUTED_CONTENT_STRING		= 1,
	CSS_COMPUTED_CONTENT_URI		= 2,
	CSS_COMPUTED_CONTENT_COUNTER		= 3,
	CSS_COMPUTED_CONTENT_COUNTERS		= 4,
	CSS_COMPUTED_CONTENT_ATTR		= 5,
	CSS_COMPUTED_CONTENT_OPEN_QUOTE		= 6,
	CSS_COMPUTED_CONTENT_CLOSE_QUOTE	= 7,
	CSS_COMPUTED_CONTENT_NO_OPEN_QUOTE	= 8,
	CSS_COMPUTED_CONTENT_NO_CLOSE_QUOTE	= 9
};

typedef struct css_computed_content_item {
	uint8_t type;
	union {
		lwc_string *string;
		lwc_string *uri;
		lwc_string *attr;
		struct {
			lwc_string *name;
			uint8_t style;
		} counter;
		struct {
			lwc_string *name;
			lwc_string *sep;
			uint8_t style;
		} counters;
	} data;
} css_computed_content_item;

css_error css_computed_style_destroy(css_computed_style *style);

css_error css_computed_style_compose(
		const css_computed_style *restrict parent,
		const css_computed_style *restrict child,
		const css_unit_ctx *unit_ctx,
		css_computed_style **restrict result);

/******************************************************************************
 * speciality formatters                                                      *
 ******************************************************************************/

/**
 * Format a value into a text string controled by a list style
 *
 * \param[in] style The computed style to use for formatting
 * \param[in] value The value to format
 * \param[out] buffer The buffer to recive the formatted result
 * \param[in] buffer_length The length of the buffer
 * \param[out] format_length The complete length of the formatted result which
 *                             may exceed buffer_length in which case the
 *                             buffer data will not be complete.
 * \return CSS_OK on success and the buffer and format_length updated
 */
css_error css_computed_format_list_style(
		const css_computed_style *style,
		int value,
		char *buffer,
		size_t buffer_length,
		size_t *format_length);

/******************************************************************************
 * Property accessors                                                         *
 ******************************************************************************/

uint8_t css_computed_letter_spacing(
		const css_computed_style *style,
		css_fixed *length, css_unit *unit);

uint8_t css_computed_outline_color(
		const css_computed_style *style, css_color *color);

uint8_t css_computed_outline_width(
		const css_computed_style *style,
		css_fixed *length, css_unit *unit);

uint8_t css_computed_border_spacing(
		const css_computed_style *style,
		css_fixed *hlength, css_unit *hunit,
		css_fixed *vlength, css_unit *vunit);

uint8_t css_computed_word_spacing(
		const css_computed_style *style,
		css_fixed *length, css_unit *unit);

uint8_t css_computed_counter_increment(
		const css_computed_style *style,
		const css_computed_counter **counters);

uint8_t css_computed_counter_reset(
		const css_computed_style *style,
		const css_computed_counter **counters);

uint8_t css_computed_cursor(
		const css_computed_style *style,
		lwc_string ***urls);

uint8_t css_computed_clip(
		const css_computed_style *style,
		css_computed_clip_rect *rect);

uint8_t css_computed_content(
		const css_computed_style *style,
		const css_computed_content_item **content);

uint8_t css_computed_vertical_align(
		const css_computed_style *style,
		css_fixed *length, css_unit *unit);

uint8_t css_computed_font_size(
		const css_computed_style *style,
		css_fixed *length, css_unit *unit);

uint8_t css_computed_border_top_width(
		const css_computed_style *style,
		css_fixed *length, css_unit *unit);

uint8_t css_computed_border_right_width(
		const css_computed_style *style,
		css_fixed *length, css_unit *unit);

uint8_t css_computed_border_bottom_width(
		const css_computed_style *style,
		css_fixed *length, css_unit *unit);

uint8_t css_computed_border_left_width(
		const css_computed_style *style,
		css_fixed *length, css_unit *unit);

/**
 * Get a top border width in device pixels.
 *
 * \param[in]  style     A computed style.
 * \param[in]  unit_ctx  Unit conversion context.
 * \param[out] px_out    Returns the border width in device pixels if and
 *                       only if the call returns CSS_BORDER_WIDTH_WIDTH.
 * \return CSS_BORDER_WIDTH_WIDTH, or CSS_BORDER_WIDTH_INHERIT for a style
 *         that has not been composed.
 */
uint8_t css_computed_border_top_width_px(
		const css_computed_style *style,
		const css_unit_ctx *unit_ctx,
		int *px_out);

/**
 * Get a right border width in device pixels.
 *
 * \param[in]  style     A computed style.
 * \param[in]  unit_ctx  Unit conversion context.
 * \param[out] px_out    Returns the border width in device pixels if and
 *                       only if the call returns CSS_BORDER_WIDTH_WIDTH.
 * \return CSS_BORDER_WIDTH_WIDTH, or CSS_BORDER_WIDTH_INHERIT for a style
 *         that has not been composed.
 */
uint8_t css_computed_border_right_width_px(
		const css_computed_style *style,
		const css_unit_ctx *unit_ctx,
		int *px_out);

/**
 * Get a bottom border width in device pixels.
 *
 * \param[in]  style     A computed style.
 * \param[in]  unit_ctx  Unit conversion context.
 * \param[out] px_out    Returns the border width in device pixels if and
 *                       only if the call returns CSS_BORDER_WIDTH_WIDTH.
 * \return CSS_BORDER_WIDTH_WIDTH, or CSS_BORDER_WIDTH_INHERIT for a style
 *         that has not been composed.
 */
uint8_t css_computed_border_bottom_width_px(
		const css_computed_style *style,
		const css_unit_ctx *unit_ctx,
		int *px_out);

/**
 * Get a left border width in device pixels.
 *
 * \param[in]  style     A computed style.
 * \param[in]  unit_ctx  Unit conversion context.
 * \param[out] px_out    Returns the border width in device pixels if and
 *                       only if the call returns CSS_BORDER_WIDTH_WIDTH.
 * \return CSS_BORDER_WIDTH_WIDTH, or CSS_BORDER_WIDTH_INHERIT for a style
 *         that has not been composed.
 */
uint8_t css_computed_border_left_width_px(
		const css_computed_style *style,
		const css_unit_ctx *unit_ctx,
		int *px_out);

uint8_t css_computed_background_image(
		const css_computed_style *style,
		lwc_string **url);

uint8_t css_computed_color(
		const css_computed_style *style,
		css_color *color);

uint8_t css_computed_list_style_image(
		const css_computed_style *style,
		lwc_string **url);

uint8_t css_computed_quotes(
		const css_computed_style *style,
		lwc_string ***quotes);

uint8_t css_computed_top(
		const css_computed_style *style,
		css_fixed *length, css_unit *unit);

uint8_t css_computed_right(
		const css_computed_style *style,
		css_fixed *length, css_unit *unit);

uint8_t css_computed_bottom(
		const css_computed_style *style,
		css_fixed *length, css_unit *unit);

uint8_t css_computed_left(
		const css_computed_style *style,
		css_fixed *length, css_unit *unit);

uint8_t css_computed_border_top_color(
		const css_computed_style *style,
		css_color *color);

uint8_t css_computed_border_right_color(
		const css_computed_style *style,
		css_color *color);

uint8_t css_computed_border_bottom_color(
		const css_computed_style *style,
		css_color *color);

uint8_t css_computed_border_left_color(
		const css_computed_style *style,
		css_color *color);

uint8_t css_computed_box_sizing(
		const css_computed_style *style);

uint8_t css_computed_height(
		const css_computed_style *style,
		css_fixed *length, css_unit *unit);

uint8_t css_computed_line_height(
		const css_computed_style *style,
		css_fixed *length, css_unit *unit);

uint8_t css_computed_background_color(
		const css_computed_style *style,
		css_color *color);

uint8_t css_computed_z_index(
		const css_computed_style *style,
		int32_t *z_index);

uint8_t css_computed_margin_top(
		const css_computed_style *style,
		css_fixed *length, css_unit *unit);

uint8_t css_computed_margin_right(
		const css_computed_style *style,
		css_fixed *length, css_unit *unit);

uint8_t css_computed_margin_bottom(
		const css_computed_style *style,
		css_fixed *length, css_unit *unit);

uint8_t css_computed_margin_left(
		const css_computed_style *style,
		css_fixed *length, css_unit *unit);

uint8_t css_computed_background_attachment(
		const css_computed_style *style);

uint8_t css_computed_border_collapse(
		const css_computed_style *style);

uint8_t css_computed_caption_side(
		const css_computed_style *style);

uint8_t css_computed_direction(
		const css_computed_style *style);

uint8_t css_computed_max_height(
		const css_computed_style *style,
		css_fixed *length, css_unit *unit);

uint8_t css_computed_max_width(
		const css_computed_style *style,
		css_fixed *length, css_unit *unit);

/**
 * Get the width property value in device pixels.
 *
 * \note  If available_px is set to a negative number (invalid) then,
 *        if the computation would have required a valid available
 *        width, it will return CSS_WIDTH_AUTO.
 *
 * This will resolve `calc()` expressions to used values.
 *
 * \param[in]  style         A computed style.
 * \param[in]  unit_ctx      Unit conversion context.
 * \param[in]  available_px  The available width in pixels.
 * \param[out] px_out        Returns width in pixels if and only if the
 *                           call returns CSS_WIDTH_SET.
 * \return CSS_WIDTH_SET or CSS_WIDTH_AUTO.
 */
uint8_t css_computed_width_px(
		const css_computed_style *style,
		const css_unit_ctx *unit_ctx,
		int available_px,
		int *px_out);

uint8_t css_computed_width(const css_computed_style *style,
		css_fixed *length, css_unit *unit);

uint8_t css_computed_empty_cells(
		const css_computed_style *style);

uint8_t css_computed_float(
		const css_computed_style *style);

uint8_t css_computed_object_fit(
		const css_computed_style *style);

uint8_t css_computed_writing_mode(
		const css_computed_style *style);

uint8_t css_computed_font_style(
		const css_computed_style *style);

uint8_t css_computed_min_height(
		const css_computed_style *style,
		css_fixed *length, css_unit *unit);

uint8_t css_computed_min_width(
		const css_computed_style *style,
		css_fixed *length, css_unit *unit);

uint8_t css_computed_background_repeat(
		const css_computed_style *style);

uint8_t css_computed_clear(
		const css_computed_style *style);

uint8_t css_computed_padding_top(
		const css_computed_style *style,
		css_fixed *length, css_unit *unit);

uint8_t css_computed_padding_right(
		const css_computed_style *style,
		css_fixed *length, css_unit *unit);

uint8_t css_computed_padding_bottom(
		const css_computed_style *style,
		css_fixed *length, css_unit *unit);

uint8_t css_computed_padding_left(
		const css_computed_style *style,
		css_fixed *length, css_unit *unit);

uint8_t css_computed_overflow_x(
		const css_computed_style *style);

uint8_t css_computed_overflow_y(
		const css_computed_style *style);

uint8_t css_computed_position(
		const css_computed_style *style);

uint8_t css_computed_opacity(
		const css_computed_style *style,
		css_fixed *opacity);

uint8_t css_computed_fill_opacity(
		const css_computed_style *style,
		css_fixed *fill_opacity);

uint8_t css_computed_stroke_opacity(
		const css_computed_style *style,
		css_fixed *stroke_opacity);

uint8_t css_computed_text_transform(
		const css_computed_style *style);

uint8_t css_computed_text_indent(
		const css_computed_style *style,
		css_fixed *length, css_unit *unit);

/**
 * Get the first shadow of a computed text-shadow.
 *
 * Only the first shadow of a list is kept; the rest are discarded.
 * A shadow with no colour has type CSS_TEXT_SHADOW_CURRENT_COLOR until
 * the style is composed, after which the colour is that of the
 * computed 'color' property and the type is CSS_TEXT_SHADOW_SET.
 *
 * \param style   The computed style
 * \param color   Returns the shadow colour (AARRGGBB)
 * \param hlength Returns the horizontal offset
 * \param hunit   Returns the horizontal offset unit
 * \param vlength Returns the vertical offset
 * \param vunit   Returns the vertical offset unit
 * \param blur    Returns the blur radius
 * \param bunit   Returns the blur radius unit
 * \return CSS_TEXT_SHADOW_NONE, CSS_TEXT_SHADOW_SET,
 *         CSS_TEXT_SHADOW_CURRENT_COLOR or CSS_TEXT_SHADOW_INHERIT
 */
uint8_t css_computed_text_shadow(
		const css_computed_style *style,
		css_color *color,
		css_fixed *hlength, css_unit *hunit,
		css_fixed *vlength, css_unit *vunit,
		css_fixed *blur, css_unit *bunit);

uint8_t css_computed_white_space(
		const css_computed_style *style);

uint8_t css_computed_background_position(
		const css_computed_style *style,
		css_fixed *hlength, css_unit *hunit,
		css_fixed *vlength, css_unit *vunit);

uint8_t css_computed_background_size(
		const css_computed_style *style,
		css_fixed *hlength, css_unit *hunit,
		css_fixed *vlength, css_unit *vunit);

uint8_t css_computed_break_after(
		const css_computed_style *style);

uint8_t css_computed_break_before(
		const css_computed_style *style);

uint8_t css_computed_break_inside(
		const css_computed_style *style);

uint8_t css_computed_column_count(
		const css_computed_style *style,
		int32_t *column_count);

uint8_t css_computed_column_fill(
		const css_computed_style *style);

uint8_t css_computed_column_gap(
		const css_computed_style *style,
		css_fixed *length, css_unit *unit);

uint8_t css_computed_row_gap(
		const css_computed_style *style,
		css_fixed *length, css_unit *unit);

uint8_t css_computed_column_rule_color(
		const css_computed_style *style,
		css_color *color);

uint8_t css_computed_column_rule_style(
		const css_computed_style *style);

uint8_t css_computed_column_rule_width(
		const css_computed_style *style,
		css_fixed *length, css_unit *unit);

uint8_t css_computed_column_span(
		const css_computed_style *style);

uint8_t css_computed_column_width(
		const css_computed_style *style,
		css_fixed *length, css_unit *unit);

uint8_t css_computed_display(
		const css_computed_style *style, bool root);

uint8_t css_computed_display_static(
		const css_computed_style *style);

uint8_t css_computed_font_variant(
		const css_computed_style *style);

uint8_t css_computed_text_decoration(
		const css_computed_style *style);

uint8_t css_computed_font_family(
		const css_computed_style *style,
		lwc_string ***names);

uint8_t css_computed_border_top_style(
		const css_computed_style *style);

uint8_t css_computed_border_right_style(
		const css_computed_style *style);

uint8_t css_computed_border_bottom_style(
		const css_computed_style *style);

uint8_t css_computed_border_left_style(
		const css_computed_style *style);

uint8_t css_computed_font_weight(
		const css_computed_style *style);

uint8_t css_computed_list_style_type(
		const css_computed_style *style);

uint8_t css_computed_outline_style(
		const css_computed_style *style);

uint8_t css_computed_table_layout(
		const css_computed_style *style);

uint8_t css_computed_unicode_bidi(
		const css_computed_style *style);

uint8_t css_computed_visibility(
		const css_computed_style *style);

uint8_t css_computed_list_style_position(
		const css_computed_style *style);

uint8_t css_computed_text_align(
		const css_computed_style *style);

uint8_t css_computed_page_break_after(
		const css_computed_style *style);

uint8_t css_computed_page_break_before(
		const css_computed_style *style);

uint8_t css_computed_page_break_inside(
		const css_computed_style *style);

uint8_t css_computed_orphans(
		const css_computed_style *style,
		int32_t *orphans);

uint8_t css_computed_widows(
		const css_computed_style *style,
		int32_t *widows);

uint8_t css_computed_align_content(
		const css_computed_style *style);

uint8_t css_computed_align_items(
		const css_computed_style *style);

uint8_t css_computed_align_self(
		const css_computed_style *style);

uint8_t css_computed_flex_basis(
		const css_computed_style *style,
		css_fixed *length,
		css_unit *unit);

uint8_t css_computed_flex_direction(
		const css_computed_style *style);

uint8_t css_computed_flex_grow(
		const css_computed_style *style,
		css_fixed *number);

uint8_t css_computed_flex_shrink(
		const css_computed_style *style,
		css_fixed *number);

uint8_t css_computed_flex_wrap(
		const css_computed_style *style);

/**
 * The values of the grid properties
 *
 * Each gives CSS_GRID_SET with a string, or CSS_GRID_INITIAL without one.
 * The strings of grid-template-columns, grid-template-rows, grid-auto-columns
 * and grid-auto-rows are for css_grid_next(), that of grid-template-areas for
 * css_grid_find_area(). Those of the lines are text: "[span ][number][ name]".
 */
uint8_t css_computed_grid_template_columns(
		const css_computed_style *style,
		lwc_string **value);

uint8_t css_computed_grid_template_rows(
		const css_computed_style *style,
		lwc_string **value);

uint8_t css_computed_grid_template_areas(
		const css_computed_style *style,
		lwc_string **value);

uint8_t css_computed_grid_auto_columns(
		const css_computed_style *style,
		lwc_string **value);

uint8_t css_computed_grid_auto_rows(
		const css_computed_style *style,
		lwc_string **value);

/** \return enum css_paint_e; color is of CSS_PAINT_COLOR */
uint8_t css_computed_fill(
		const css_computed_style *style,
		css_color *color);
/**
 * Whether a background image is a list with gradients, not one address
 *
 * As in "linear-gradient(90deg, rgb(1, 2, 3) 0%, currentcolor 50px)", with
 * angles in deg; an address may be among them, as url("...").
 */
bool css_is_gradient(const lwc_string *image);

/** Those of a mask are as those of a background, with the same enums */
uint8_t css_computed_mask_image(const css_computed_style *style,
		lwc_string **url);
uint8_t css_computed_mask_position(const css_computed_style *style,
		css_fixed *hlength, css_unit *hunit,
		css_fixed *vlength, css_unit *vunit);
uint8_t css_computed_mask_repeat(const css_computed_style *style);
uint8_t css_computed_mask_size(const css_computed_style *style,
		css_fixed *hlength, css_unit *hunit,
		css_fixed *vlength, css_unit *vunit);
/** One of the shadows of a box (CSS Backgrounds 3, 6.1), in device px */
typedef struct css_box_shadow {
	bool inset;
	css_color color;
	float x, y;
	float blur;		/**< not below 0 */
	float spread;
} css_box_shadow;

/** \param shadows  Updated with them, for css_box_shadow_next()
 * \return whether there are any */
bool css_computed_box_shadow(const css_computed_style *style,
		lwc_string **shadows);

/**
 * The next shadow of a list, whose first one is on top
 *
 * \param pos  Where to go on, 0 at first; updated
 * \return false if there are no more
 */
bool css_box_shadow_next(const css_computed_style *style,
		const css_unit_ctx *unit_ctx, lwc_string *shadows,
		size_t *pos, css_box_shadow *shadow);

/**
 * The radii of the corners of a box, those across and those down, as said:
 * scaled down if they are more than its sides (CSS Backgrounds 3, 4.5)
 *
 * \param width, height  Of its border box, in device px
 * \param radius         Updated: top left, top right, bottom right, bottom
 *                       left; across and down, in device px
 * \return whether there are any
 */
bool css_computed_border_radius(const css_computed_style *style,
		const css_unit_ctx *unit_ctx, int width, int height,
		float radius[4][2]);

uint8_t css_computed_pointer_events(
		const css_computed_style *style);

uint8_t css_computed_stroke(
		const css_computed_style *style,
		css_color *color);

uint8_t css_computed_container_type(
		const css_computed_style *style);

/** \param names  Updated with them, with a space between */
uint8_t css_computed_container_name(
		const css_computed_style *style,
		lwc_string **names);

/** \param functions  Updated with them, for css_transform_next() */
uint8_t css_computed_transform(
		const css_computed_style *style,
		lwc_string **functions);

/** \param origin  Updated with it, for css_transform_origin() */
uint8_t css_computed_transform_origin(
		const css_computed_style *style,
		lwc_string **origin);

uint8_t css_computed_grid_row_start(
		const css_computed_style *style,
		lwc_string **value);

uint8_t css_computed_grid_row_end(
		const css_computed_style *style,
		lwc_string **value);

uint8_t css_computed_grid_column_start(
		const css_computed_style *style,
		lwc_string **value);

uint8_t css_computed_grid_column_end(
		const css_computed_style *style,
		lwc_string **value);

uint8_t css_computed_grid_auto_flow(
		const css_computed_style *style);

typedef enum css_grid_size_e {
	CSS_GRID_SIZE_LENGTH,		/**< also a percentage */
	CSS_GRID_SIZE_CALC,
	CSS_GRID_SIZE_FR,
	CSS_GRID_SIZE_AUTO,
	CSS_GRID_SIZE_MIN_CONTENT,
	CSS_GRID_SIZE_MAX_CONTENT,
	CSS_GRID_SIZE_NUMBER		/**< only in a transform */
} css_grid_size_e;

typedef struct css_grid_size {
	css_grid_size_e type;
	css_fixed value;		/**< of a length or fr */
	css_unit unit;
	const uint32_t *calc;
} css_grid_size;

typedef enum css_grid_entry_e {
	CSS_GRID_TRACK,			/**< min and max are its sizes */
	CSS_GRID_FIT_CONTENT,		/**< max is the limit */
	CSS_GRID_LINE_NAME,		/**< a name of the line here */
	CSS_GRID_REPEAT_FILL,		/**< repeat(auto-fill, begins */
	CSS_GRID_REPEAT_FIT,		/**< repeat(auto-fit, begins */
	CSS_GRID_REPEAT_END
} css_grid_entry_e;

typedef struct css_grid_entry {
	css_grid_entry_e type;
	css_grid_size min, max;
	const char *name;		/**< not ended by a zero */
	size_t name_len;
} css_grid_entry;

/**
 * Read the next entry of a list of tracks
 *
 * \param list   The value of a property
 * \param pos    Where to go on, 0 at first
 * \param entry  Updated to the entry; it points into the list
 * \return false at the end
 */
bool css_grid_next(lwc_string *list, size_t *pos, css_grid_entry *entry);

/**
 * A length, percentage or calc() in pixels of the device
 *
 * \param available  What a percentage is of, in pixels; negative if unknown
 * \return CSS_INVALID for another type, or a percentage of something unknown
 */
css_error css_grid_size_px(const css_computed_style *style,
		const css_unit_ctx *unit_ctx, int available,
		const css_grid_size *size, css_fixed *px);

/** The functions of transform (CSS Transforms 1, 12 and 2, 12) */
typedef enum css_transform_function_e {
	CSS_TRANSFORM_MATRIX,
	CSS_TRANSFORM_MATRIX3D,
	CSS_TRANSFORM_TRANSLATE,
	CSS_TRANSFORM_TRANSLATE_X,
	CSS_TRANSFORM_TRANSLATE_Y,
	CSS_TRANSFORM_TRANSLATE_Z,
	CSS_TRANSFORM_TRANSLATE_3D,
	CSS_TRANSFORM_SCALE,
	CSS_TRANSFORM_SCALE_X,
	CSS_TRANSFORM_SCALE_Y,
	CSS_TRANSFORM_SCALE_Z,
	CSS_TRANSFORM_SCALE_3D,
	CSS_TRANSFORM_ROTATE,
	CSS_TRANSFORM_ROTATE_X,
	CSS_TRANSFORM_ROTATE_Y,
	CSS_TRANSFORM_ROTATE_Z,
	CSS_TRANSFORM_ROTATE_3D,
	CSS_TRANSFORM_SKEW,
	CSS_TRANSFORM_SKEW_X,
	CSS_TRANSFORM_SKEW_Y,
	CSS_TRANSFORM_PERSPECTIVE,

	CSS_TRANSFORM_FUNCTIONS		/**< how many there are */
} css_transform_function_e;

typedef struct css_transform_entry {
	css_transform_function_e type;
	unsigned int n;			/**< how many arguments it has */
	css_grid_size argument[16];
} css_transform_entry;

/**
 * Read the next function of a transform
 *
 * \param list   The value of the property
 * \param pos    Where to go on, 0 at first
 * \param entry  Updated to the function; it points into the list
 * \return false at the end
 */
bool css_transform_next(lwc_string *list, size_t *pos,
		css_transform_entry *entry);

/** Read the x, y and z of a transform-origin */
void css_transform_origin(lwc_string *origin, css_grid_size size[3]);

/**
 * Argument i of a function of a transform: a number, an angle in degrees, or a
 * length in pixels of the device
 *
 * \param available  What a percentage of a length is of, in pixels
 * \return CSS_INVALID for "none"
 */
css_error css_transform_value(const css_computed_style *style,
		const css_unit_ctx *unit_ctx, int available,
		const css_transform_entry *function, unsigned int i,
		css_fixed *value);

typedef struct css_grid_area {
	unsigned int row_start, row_end;	/**< lines, from 0 */
	unsigned int column_start, column_end;
} css_grid_area;

/**
 * Find an area of grid-template-areas
 *
 * \param name  The name, NULL for the whole of all areas
 */
bool css_grid_find_area(const char *areas, size_t areas_len, const char *name,
		size_t name_len, css_grid_area *area);

/** Whether min-width is auto, which css_computed_min_width gives as 0 */
bool css_computed_min_width_is_auto(
		const css_computed_style *style);

uint8_t css_computed_justify_items(
		const css_computed_style *style);

uint8_t css_computed_justify_self(
		const css_computed_style *style);

uint8_t css_computed_justify_content(
		const css_computed_style *style);

uint8_t css_computed_order(
		const css_computed_style *style,
		int32_t *order);

uint8_t css_computed_aspect_ratio(
		const css_computed_style *style,
		css_fixed *ratio_w, css_fixed *ratio_h);

#ifdef __cplusplus
}
#endif

#endif
