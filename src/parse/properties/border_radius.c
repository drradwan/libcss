/*
 * This file is part of LibCSS.
 * Licensed under the MIT License,
 *                http://www.opensource.org/licenses/mit-license.php
 */

/**
 * \file
 * border-radius and that of each corner (CSS Backgrounds 3, 4.1 to 4.3)
 *
 * A corner is kept as an interned string of two sizes, as those of grids:
 * across and down.
 */

#include "bytecode/bytecode.h"
#include "bytecode/opcodes.h"
#include "parse/properties/properties.h"
#include "parse/properties/stored.h"
#include "parse/properties/utils.h"
#include "select/grid.h"

static const enum css_properties_e corners[4] = {
	CSS_PROP_BORDER_TOP_LEFT_RADIUS, CSS_PROP_BORDER_TOP_RIGHT_RADIUS,
	CSS_PROP_BORDER_BOTTOM_RIGHT_RADIUS, CSS_PROP_BORDER_BOTTOM_LEFT_RADIUS
};

/** One radius, which cannot be below 0 */
static css_error take_radius(css_language *c, const parserutils_vector *vector,
		int32_t *ctx, parserutils_buffer *list)
{
	const css_token *token = parserutils_vector_peek(vector, *ctx);
	css_fixed length = 0;
	uint32_t unit = UNIT_PX;
	css_error error;

	if (css__is_calc(token)) {
		size_t at = list->length + sizeof(uint32_t);
		uint32_t words;

		error = add_word(list, CSS_GRID_SIZE_CALC);
		if (error == CSS_OK)
			error = add_word(list, 0);	/* their number */
		if (error == CSS_OK)
			error = css__parse_calc_whole(c, corners[0], vector,
					ctx, list);
		if (error == CSS_OK) {
			words = (list->length - at) / sizeof(words) - 1;
			memcpy(list->data + at, &words, sizeof(words));
		}
		consumeWhitespace(vector, ctx);
		return error;
	}
	error = css__parse_unit_specifier(c, vector, ctx, UNIT_PX, &length,
			&unit);
	if (error != CSS_OK)
		return error;
	if (length < 0 || (unit != UNIT_PCT && (unit & UNIT_LENGTH) == 0))
		return CSS_INVALID;
	consumeWhitespace(vector, ctx);
	error = add_word(list, CSS_GRID_SIZE_LENGTH);
	if (error == CSS_OK)
		error = add_word(list, (uint32_t) length);
	return error == CSS_OK ? add_word(list, unit) : error;
}

static void destroy(parserutils_buffer **list, unsigned int n)
{
	while (n-- > 0)
		if (list[n] != NULL)
			parserutils_buffer_destroy(list[n]);
}

static css_error create(parserutils_buffer **list, unsigned int n)
{
	unsigned int i;

	for (i = 0; i < n; i++)
		list[i] = NULL;
	for (i = 0; i < n; i++)
		if (parserutils_buffer_create(&list[i]) != PARSERUTILS_OK)
			return CSS_NOMEM;
	return CSS_OK;
}

static css_error parse_corner(css_language *c,
		const parserutils_vector *vector, int32_t *ctx,
		css_style *result, enum css_properties_e property)
{
	const int32_t orig = *ctx;
	parserutils_buffer *list[2];
	css_error error;

	if (all_flags(c, vector, ctx, result, &property, 1, &error))
		return error;
	error = create(list, 2);
	if (error == CSS_OK)
		error = take_radius(c, vector, ctx, list[0]);
	if (error == CSS_OK && at_end(vector, *ctx) == false)
		error = take_radius(c, vector, ctx, list[1]);
	else if (error == CSS_OK)
		error = add_bytes(list[1], list[0]->data, list[0]->length);
	if (error == CSS_OK)
		error = add_bytes(list[0], list[1]->data, list[1]->length);
	if (error == CSS_OK)
		error = add_buffer(result, property, list[0]);
	destroy(list, 2);
	if (error != CSS_OK)
		*ctx = orig;
	return error;
}

#define CORNER(name, i) \
	css_error css__parse_##name(css_language *c, \
			const parserutils_vector *vector, int32_t *ctx, \
			css_style *result) \
	{ \
		return parse_corner(c, vector, ctx, result, corners[i]); \
	}
CORNER(border_top_left_radius, 0)
CORNER(border_top_right_radius, 1)
CORNER(border_bottom_right_radius, 2)
CORNER(border_bottom_left_radius, 3)

css_error css__parse_border_radius(css_language *c,
		const parserutils_vector *vector, int32_t *ctx,
		css_style *result)
{
	/* which of the values a corner has if there are less than four */
	static const uint8_t from[4][4] = { { 0, 0, 0, 0 }, { 0, 1, 0, 1 },
			{ 0, 1, 2, 1 }, { 0, 1, 2, 3 } };
	const int32_t orig = *ctx;
	parserutils_buffer *list[8];
	unsigned int n[2] = { 0, 0 }, axis, i;
	css_error error;

	if (all_flags(c, vector, ctx, result, corners, 4, &error))
		return error;
	error = create(list, 8);
	for (axis = 0; axis < 2 && error == CSS_OK; axis++) {
		do {
			error = take_radius(c, vector, ctx,
					list[axis * 4 + n[axis]]);
			n[axis]++;
		} while (error == CSS_OK && n[axis] < 4 &&
				at_end(vector, *ctx) == false);
		if (error == CSS_OK && axis == 0 &&
				take_char(vector, ctx, '/') == false)
			break;
	}
	for (i = 0; i < 4 && error == CSS_OK; i++) {
		parserutils_buffer *corner;
		const parserutils_buffer *across = list[from[n[0] - 1][i]];
		const parserutils_buffer *down = n[1] == 0 ? across :
				list[4 + from[n[1] - 1][i]];

		error = create(&corner, 1);
		if (error == CSS_OK)
			error = add_bytes(corner, across->data,
					across->length);
		if (error == CSS_OK)
			error = add_bytes(corner, down->data, down->length);
		if (error == CSS_OK)
			error = add_buffer(result, corners[i], corner);
		destroy(&corner, 1);
	}
	destroy(list, 8);
	if (error != CSS_OK)
		*ctx = orig;
	return error;
}
