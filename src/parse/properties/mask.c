/*
 * This file is part of LibCSS.
 * Licensed under the MIT License,
 *                http://www.opensource.org/licenses/mit-license.php
 */

/**
 * \file
 * mask and its longhands (CSS Masking 1, 4), as far as they are like those of
 * a background: they are parsed as those, and then belong to a mask
 */

#include "bytecode/bytecode.h"
#include "bytecode/opcodes.h"
#include "parse/properties/properties.h"
#include "parse/properties/stored.h"
#include "parse/properties/utils.h"

static bool to_mask(opcode_t *op)
{
	switch (*op) {
	case CSS_PROP_BACKGROUND_IMAGE:
		*op = CSS_PROP_MASK_IMAGE;
		return true;
	case CSS_PROP_BACKGROUND_POSITION:
		*op = CSS_PROP_MASK_POSITION;
		return true;
	case CSS_PROP_BACKGROUND_REPEAT:
		*op = CSS_PROP_MASK_REPEAT;
		return true;
	case CSS_PROP_BACKGROUND_SIZE:
		*op = CSS_PROP_MASK_SIZE;
		return true;
	default:
		return false;
	}
}

/** How many words are behind the one of a background's property */
static uint32_t operands(opcode_t op, css_code_t opv)
{
	const uint32_t value = getValue(opv);

	if (hasFlagValue(opv))
		return 0;
	switch (op) {
	case CSS_PROP_BACKGROUND_COLOR:
		return value == BACKGROUND_COLOR_SET ? 1 : 0;
	case CSS_PROP_BACKGROUND_IMAGE:
		return value == BACKGROUND_IMAGE_URI ? 1 : 0;
	case CSS_PROP_BACKGROUND_SIZE:
		return value == BACKGROUND_SIZE_SET ? 4 : 0;
	case CSS_PROP_BACKGROUND_POSITION:
		return ((value & 0xf0) == BACKGROUND_POSITION_HORZ_SET ? 2 :
				0) + ((value & 0x0f) ==
				BACKGROUND_POSITION_VERT_SET ? 2 : 0);
	default:
		return 0;
	}
}

/** Whether a word of the shorthand is of a longhand that we do not have
 * \todo mask-mode, mask-composite, mask-origin and mask-clip */
static bool is_other_word(const css_token *token)
{
	static const char *const words[] = { "alpha", "luminance",
			"match-source", "add", "subtract", "intersect",
			"exclude", "border-box", "padding-box", "content-box",
			"no-clip" };
	size_t i;

	for (i = 0; i < sizeof(words) / sizeof(words[0]); i++)
		if (is_ident(token, words[i]))
			return true;
	return false;
}

static css_error parse_as(css_error (*parse)(css_language *,
			const parserutils_vector *, int32_t *, css_style *),
		css_language *c, const parserutils_vector *vector,
		int32_t *ctx, css_style *result)
{
	const int32_t orig = *ctx;
	css_style *style;
	uint32_t at = 0;
	css_error error = css__stylesheet_style_create(c->sheet, &style);

	if (error != CSS_OK)
		return error;
	error = parse(c, vector, ctx, style);
	while (error == CSS_OK && at < style->used) {
		const css_code_t opv = style->bytecode[at];
		opcode_t op = getOpcode(opv);
		uint32_t n = operands(op, opv);

		if (op == CSS_PROP_BACKGROUND_COLOR && !hasFlagValue(opv) &&
				getValue(opv) != BACKGROUND_COLOR_TRANSPARENT) {
			error = CSS_INVALID;	/* a mask has none */
		} else if (to_mask(&op)) {
			error = css__stylesheet_style_append(result, buildOPV(
					op, getFlags(opv), getValue(opv)));
			while (error == CSS_OK && n-- > 0)
				error = css__stylesheet_style_append(result,
						style->bytecode[++at]);
			at++;
		} else {
			at += 1 + n;
		}
	}
	css__stylesheet_style_destroy(style);
	if (error != CSS_OK)
		*ctx = orig;
	return error;
}

#define MASK(name, as) \
	css_error css__parse_##name(css_language *c, \
			const parserutils_vector *vector, int32_t *ctx, \
			css_style *result) \
	{ \
		return parse_as(css__parse_##as, c, vector, ctx, result); \
	}
MASK(mask_image, background_image)
MASK(mask_position, background_position)
MASK(mask_repeat, background_repeat)
MASK(mask_size, background_size)

css_error css__parse_mask(css_language *c,
		const parserutils_vector *vector, int32_t *ctx,
		css_style *result)
{
	const int32_t orig = *ctx;
	parserutils_vector *rest;
	const css_token *token;
	int32_t at = 0, left = 0;
	css_error error;

	/* The same without the words that a background has not */
	if (parserutils_vector_create(sizeof(css_token), 16, &rest) !=
			PARSERUTILS_OK)
		return CSS_NOMEM;
	while ((token = parserutils_vector_iterate(vector, ctx)) != NULL)
		if (is_other_word(token) == false &&
				parserutils_vector_append(rest,
				(void *) token) != PARSERUTILS_OK)
			break;
	error = token != NULL ? CSS_NOMEM : parse_as(css__parse_background, c,
			rest, &at, result);
	while (error == CSS_OK && parserutils_vector_iterate(rest, &at) != NULL)
		left++;
	/* go on where that ended: what is left has none of those words */
	*ctx = orig;
	if (error == CSS_OK) {
		int32_t end = orig;

		while (parserutils_vector_iterate(vector, &end) != NULL)
			;
		while (parserutils_vector_peek(vector, end) == NULL && end > 0)
			end--;
		*ctx = end + 1 - left;
	}
	parserutils_vector_destroy(rest);
	return error;
}
