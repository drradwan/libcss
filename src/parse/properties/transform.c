/*
 * This file is part of LibCSS.
 * Licensed under the MIT License,
 *                http://www.opensource.org/licenses/mit-license.php
 */

/**
 * \file
 * The properties transform and transform-origin (CSS Transforms 1 and 2)
 *
 * Their values are kept as interned strings, see select/transform.h.
 */

#include <stdlib.h>

#include "bytecode/bytecode.h"
#include "bytecode/opcodes.h"
#include "parse/properties/properties.h"
#include "parse/properties/stored.h"
#include "parse/properties/utils.h"
#include "select/grid.h"
#include "select/transform.h"

/**
 * What the words of a calc() come to (Values 4, 10.9): 'N'umber, 'A'ngle,
 * 'L'ength, 'P'ercentage, 'B'oth of those, or 0 if they do not go together
 */
static char calc_kind(const uint32_t *words, size_t n)
{
	/* No more is on the stack than there are words */
	char *kinds = malloc(n + 1), kind = 0;
	size_t i = 0, count = 0;

	if (kinds == NULL)
		return 0;
	while (i < n && words[i] != CALC_FINISH) {
		char a, b;

		switch (words[i]) {
		case CALC_PUSH_VALUE:
			kinds[count++] = (words[i + 2] & UNIT_ANGLE) != 0 ?
					'A' : words[i + 2] == UNIT_PCT ? 'P' :
					'L';
			i += 3;
			continue;
		case CALC_PUSH_NUMBER:
			kinds[count++] = 'N';
			i += 2;
			continue;
		}
		if (count < 2)
			break;
		b = kinds[--count];
		a = kinds[count - 1];
		if (words[i] == CALC_MULTIPLY || words[i] == CALC_DIVIDE) {
			if (b != 'N' && (a != 'N' || words[i] == CALC_DIVIDE))
				break;
			kinds[count - 1] = a == 'N' ? b : a;
		} else if (a != b) {
			if (a == 'N' || a == 'A' || b == 'N' || b == 'A')
				break;
			kinds[count - 1] = 'B';
		}
		i++;
	}
	if (i < n && words[i] == CALC_FINISH && count == 1)
		kind = kinds[0];
	free(kinds);
	return kind;
}

/** Whether an argument can be what a calc() comes to */
static bool is_allowed(char kind, char is)
{
	switch (kind) {
	case 'N':
	case 'A':
		return is == kind;
	case 'S':
		return is == 'N' || is == 'P';
	case 'P':
		return is == 'L' || is == 'P' || is == 'B';
	default:
		return is == 'L';
	}
}

/**
 * Parse an argument
 *
 * \param kind  What it has to be, see css__transform_functions
 */
static css_error parse_argument(css_language *c,
		const parserutils_vector *vector, int32_t *ctx,
		parserutils_buffer *list, char kind)
{
	const css_token *token = parserutils_vector_iterate(vector, ctx);
	uint32_t words[3] = { CSS_GRID_SIZE_LENGTH, 0, UNIT_PX };
	bool number = kind == 'N' || kind == 'S';
	size_t used = 0;
	css_fixed value;
	css_error error;

	if (is_word(token, CSS_TOKEN_FUNCTION, "calc")) {
		uint32_t count = 0;
		size_t at;

		error = add_word(list, CSS_GRID_SIZE_CALC);
		if (error != CSS_OK)
			return error;
		at = list->length;
		error = add_word(list, count);
		if (error == CSS_OK)
			error = css__parse_calc_words(c, CSS_PROP_TRANSFORM,
					vector, ctx, list);
		if (error != CSS_OK)
			return error;
		count = (list->length - at) / sizeof(count) - 1;
		memcpy(list->data + at, &count, sizeof(count));
		consumeWhitespace(vector, ctx);
		if (list->length > MAX_LIST_BYTES || is_allowed(kind,
				calc_kind((const uint32_t *) (const void *)
				(list->data + at) + 1, count)) == false)
			return CSS_INVALID;
		return CSS_OK;
	}

	if (kind == 'D' && is_ident(token, "none")) {
		consumeWhitespace(vector, ctx);
		return add_word(list, CSS_GRID_SIZE_AUTO);
	}
	if (token == NULL || (token->type != CSS_TOKEN_NUMBER &&
			token->type != CSS_TOKEN_DIMENSION &&
			token->type != CSS_TOKEN_PERCENTAGE))
		return CSS_INVALID;

	value = css__number_from_lwc_string(token->idata, false, &used);
	if (token->type == CSS_TOKEN_DIMENSION) {
		error = css__parse_unit_keyword(lwc_string_data(token->idata) +
				used, lwc_string_length(token->idata) - used,
				&words[2]);
		if (error != CSS_OK)
			return error;
		if (number || (words[2] & (kind == 'A' ? UNIT_ANGLE :
				UNIT_LENGTH)) == 0)
			return CSS_INVALID;
	} else if (used != lwc_string_length(token->idata)) {
		return CSS_INVALID;
	} else if (token->type == CSS_TOKEN_PERCENTAGE) {
		if (kind == 'S') {
			words[0] = CSS_GRID_SIZE_NUMBER;
			value /= 100;
		} else if (kind == 'P') {
			words[2] = UNIT_PCT;
		} else {
			return CSS_INVALID;
		}
	} else if (number) {
		words[0] = CSS_GRID_SIZE_NUMBER;
	} else if (value != 0) {
		return CSS_INVALID;
	} else if (kind == 'A') {
		words[2] = UNIT_DEG;
	}
	if (kind == 'D' && value < 0)
		return CSS_INVALID;

	words[1] = (uint32_t) value;
	consumeWhitespace(vector, ctx);
	return add_bytes(list, words, (words[0] == CSS_GRID_SIZE_NUMBER ? 2 :
			3) * sizeof(words[0]));
}

static css_error parse_function(css_language *c,
		const parserutils_vector *vector, int32_t *ctx,
		parserutils_buffer *list)
{
	const css_token *token = parserutils_vector_iterate(vector, ctx);
	const struct css__transform_function *f = css__transform_functions;
	uint32_t type, n = 0;
	size_t at = list->length;
	css_error error;

	for (type = 0; type < CSS_TRANSFORM_FUNCTIONS; type++) {
		if (is_word(token, CSS_TOKEN_FUNCTION, f[type].name))
			break;
	}
	if (type == CSS_TRANSFORM_FUNCTIONS)
		return CSS_INVALID;
	f += type;
	consumeWhitespace(vector, ctx);
	error = add_word(list, 0);
	if (error != CSS_OK)
		return error;
	while (true) {
		error = parse_argument(c, vector, ctx, list,
				f->arguments[n]);
		if (error != CSS_OK)
			return error;
		n++;
		if (take_char(vector, ctx, ')'))
			break;
		if (f->arguments[n] == '\0' ||
				take_char(vector, ctx, ',') == false)
			return CSS_INVALID;
	}
	if (n < f->least)
		return CSS_INVALID;
	type |= n << 8;
	memcpy(list->data + at, &type, sizeof(type));
	return CSS_OK;
}

css_error css__parse_transform(css_language *c,
		const parserutils_vector *vector, int32_t *ctx,
		css_style *result)
{
	static const enum css_properties_e property = CSS_PROP_TRANSFORM;
	int32_t orig_ctx = *ctx;
	parserutils_buffer *list;
	css_error error;

	if (all_flags(c, vector, ctx, result, &property, 1, &error))
		return error;
	if (parserutils_buffer_create(&list) != PARSERUTILS_OK)
		return CSS_NOMEM;
	consumeWhitespace(vector, ctx);
	if (is_ident(parserutils_vector_peek(vector, *ctx), "none")) {
		parserutils_vector_iterate(vector, ctx);
		consumeWhitespace(vector, ctx);
		error = CSS_OK;
	} else {
		do {
			error = parse_function(c, vector, ctx, list);
		} while (error == CSS_OK && at_end(vector, *ctx) == false);
	}
	if (error == CSS_OK)
		error = add_buffer(result, property, list);
	parserutils_buffer_destroy(list);
	if (error != CSS_OK)
		*ctx = orig_ctx;
	return error;
}

/** Parse one of the values of a position
 *
 * \param axis  Updated to 'x' or 'y' for a keyword that is for one of them,
 *              'c' for center, and 'l' for a length
 */
static css_error parse_position(css_language *c,
		const parserutils_vector *vector, int32_t *ctx,
		parserutils_buffer *value, char *axis)
{
	static const struct {
		const char *name;
		char axis;
		int percent;
	} keywords[] = { { "left", 'x', 0 }, { "right", 'x', 100 },
		{ "top", 'y', 0 }, { "bottom", 'y', 100 },
		{ "center", 'c', 50 } };
	const css_token *token = parserutils_vector_peek(vector, *ctx);
	size_t i;

	for (i = 0; i < sizeof(keywords) / sizeof(keywords[0]); i++) {
		if (is_ident(token, keywords[i].name)) {
			uint32_t words[3] = { CSS_GRID_SIZE_LENGTH,
					INTTOFIX(keywords[i].percent),
					UNIT_PCT };

			parserutils_vector_iterate(vector, ctx);
			consumeWhitespace(vector, ctx);
			*axis = keywords[i].axis;
			return add_bytes(value, words, sizeof(words));
		}
	}
	*axis = 'l';
	return parse_argument(c, vector, ctx, value, 'P');
}

static css_error parse_origin(css_language *c,
		const parserutils_vector *vector, int32_t *ctx,
		parserutils_buffer *value[2], parserutils_buffer *list)
{
	const uint32_t half[3] = { CSS_GRID_SIZE_LENGTH, INTTOFIX(50),
			UNIT_PCT }, zero[3] = { CSS_GRID_SIZE_LENGTH, 0,
			UNIT_PX };
	char axis[2] = { 'c', 'c' };
	bool swap, depth = false;
	css_error error;

	consumeWhitespace(vector, ctx);
	error = parse_position(c, vector, ctx, value[0], &axis[0]);
	if (error != CSS_OK)
		return error;
	if (at_end(vector, *ctx)) {
		error = add_bytes(value[1], half, sizeof(half));
	} else {
		error = parse_position(c, vector, ctx, value[1], &axis[1]);
		depth = at_end(vector, *ctx) == false;
	}
	if (error != CSS_OK)
		return error;

	swap = axis[0] == 'y' || axis[1] == 'x';
	if (swap && (axis[0] == 'x' || axis[1] == 'y' || axis[0] == 'l' ||
			axis[1] == 'l'))
		return CSS_INVALID;
	error = add_bytes(list, value[swap]->data, value[swap]->length);
	if (error == CSS_OK)
		error = add_bytes(list, value[!swap]->data,
				value[!swap]->length);
	if (error != CSS_OK)
		return error;
	if (depth == false)
		return add_bytes(list, zero, sizeof(zero));
	error = parse_argument(c, vector, ctx, list, 'L');
	return error == CSS_OK && at_end(vector, *ctx) == false ? CSS_INVALID :
			error;
}

css_error css__parse_transform_origin(css_language *c,
		const parserutils_vector *vector, int32_t *ctx,
		css_style *result)
{
	static const enum css_properties_e property =
			CSS_PROP_TRANSFORM_ORIGIN;
	int32_t orig_ctx = *ctx;
	parserutils_buffer *buffers[3] = { NULL, NULL, NULL };
	css_error error = CSS_OK;
	int i;

	if (all_flags(c, vector, ctx, result, &property, 1, &error))
		return error;
	for (i = 0; i < 3 && error == CSS_OK; i++) {
		if (parserutils_buffer_create(&buffers[i]) != PARSERUTILS_OK)
			error = CSS_NOMEM;
	}
	if (error == CSS_OK)
		error = parse_origin(c, vector, ctx, buffers, buffers[2]);
	if (error == CSS_OK)
		error = add_buffer(result, property, buffers[2]);
	for (i = 0; i < 3; i++) {
		if (buffers[i] != NULL)
			parserutils_buffer_destroy(buffers[i]);
	}
	if (error != CSS_OK)
		*ctx = orig_ctx;
	return error;
}
