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

		/* a mask has no colour and is not fixed */
		if (to_mask(&op)) {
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
MASK(mask, background)
