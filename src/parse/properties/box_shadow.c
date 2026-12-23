/*
 * This file is part of LibCSS.
 * Licensed under the MIT License,
 *                http://www.opensource.org/licenses/mit-license.php
 */

/**
 * \file
 * box-shadow (CSS Backgrounds 3, 6.1), kept as an interned string of the words
 * that select/grid.h tells of
 */

#include "bytecode/bytecode.h"
#include "bytecode/opcodes.h"
#include "parse/properties/properties.h"
#include "parse/properties/stored.h"
#include "parse/properties/utils.h"
#include "select/grid.h"

/** Whether a length begins here */
static bool is_length(const css_token *token)
{
	return token != NULL && (token->type == CSS_TOKEN_DIMENSION ||
			token->type == CSS_TOKEN_NUMBER || css__is_calc(token));
}

static css_error take_length(css_language *c, const parserutils_vector *vector,
		int32_t *ctx, parserutils_buffer *list, bool can_be_negative)
{
	css_fixed length = 0;
	uint32_t unit = UNIT_PX, words;
	css_error error;

	if (css__is_calc(parserutils_vector_peek(vector, *ctx))) {
		size_t at = list->length + sizeof(uint32_t);

		error = add_word(list, CSS_GRID_SIZE_CALC);
		if (error == CSS_OK)
			error = add_word(list, 0);	/* their number */
		if (error == CSS_OK)
			error = css__parse_calc_whole(c, CSS_PROP_BOX_SHADOW,
					vector, ctx, list);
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
	if ((unit & UNIT_LENGTH) == 0 || (length < 0 && !can_be_negative))
		return CSS_INVALID;
	consumeWhitespace(vector, ctx);
	error = add_word(list, CSS_GRID_SIZE_LENGTH);
	if (error == CSS_OK)
		error = add_word(list, (uint32_t) length);
	return error == CSS_OK ? add_word(list, unit) : error;
}

/** One shadow: its lengths, with a colour and "inset" before or behind them */
static css_error take_shadow(css_language *c, const parserutils_vector *vector,
		int32_t *ctx, parserutils_buffer *list)
{
	const size_t at = list->length;
	uint32_t words[2] = { BOX_SHADOW_OF_TEXT, 0 };
	bool inset = false, coloured = false;
	unsigned int lengths = 0;
	css_error error = add_bytes(list, words, sizeof(words));

	while (error == CSS_OK) {
		const css_token *token = parserutils_vector_peek(vector, *ctx);

		if (token == NULL || tokenIsChar(token, ',') ||
				tokenIsChar(token, '!')) {
			break;
		} else if (is_ident(token, "inset") && !inset) {
			parserutils_vector_iterate(vector, ctx);
			inset = true;
		} else if (is_length(token) && lengths == 0) {
			while (error == CSS_OK && lengths < 4 && is_length(
					parserutils_vector_peek(vector, *ctx)))
				error = take_length(c, vector, ctx, list,
						lengths++ != 2);
			if (error == CSS_OK && lengths < 2)
				error = CSS_INVALID;
		} else if (!coloured) {
			uint16_t value = 0;
			uint32_t colour = 0;

			error = css__parse_colour_specifier(c, vector, ctx,
					&value, &colour);
			if (value != COLOR_CURRENT_COLOR) {
				words[0] &= ~BOX_SHADOW_OF_TEXT;
				words[1] = value == COLOR_SET ? colour : 0;
			}
			coloured = true;
		} else {
			error = CSS_INVALID;
		}
		consumeWhitespace(vector, ctx);
	}
	if (error == CSS_OK && lengths == 0)
		error = CSS_INVALID;
	for (; error == CSS_OK && lengths < 4; lengths++) {
		const uint32_t none[3] = { CSS_GRID_SIZE_LENGTH, 0, UNIT_PX };

		error = add_bytes(list, none, sizeof(none));
	}
	if (inset)
		words[0] |= BOX_SHADOW_INSET;
	if (error == CSS_OK)
		memcpy(list->data + at, words, sizeof(words));
	return error;
}

css_error css__parse_box_shadow(css_language *c,
		const parserutils_vector *vector, int32_t *ctx,
		css_style *result)
{
	static const enum css_properties_e property = CSS_PROP_BOX_SHADOW;
	const int32_t orig = *ctx;
	parserutils_buffer *list;
	css_error error;

	if (all_flags(c, vector, ctx, result, &property, 1, &error))
		return error;
	if (parserutils_buffer_create(&list) != PARSERUTILS_OK)
		return CSS_NOMEM;
	consumeWhitespace(vector, ctx);
	if (is_ident(parserutils_vector_peek(vector, *ctx), "none")) {
		parserutils_vector_iterate(vector, ctx);
		error = CSS_OK;
	} else {
		do {
			error = take_shadow(c, vector, ctx, list);
		} while (error == CSS_OK && take_char(vector, ctx, ','));
	}
	if (error == CSS_OK)
		error = add_buffer(result, property, list);
	parserutils_buffer_destroy(list);
	if (error != CSS_OK)
		*ctx = orig;
	return error;
}
