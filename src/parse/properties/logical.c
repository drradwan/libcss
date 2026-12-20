/*
 * This file is part of LibCSS.
 * Licensed under the MIT License,
 *                http://www.opensource.org/licenses/mit-license.php
 */

/**
 * \file
 * The sides of CSS Logical Properties 1, and inset
 *
 * They are taken for those of text from left to right in lines from top to
 * bottom. Where direction is rtl, start and end are the wrong way round.
 */

#include "bytecode/bytecode.h"
#include "bytecode/opcodes.h"
#include "parse/properties/properties.h"
#include "parse/properties/utils.h"

typedef css_error (*parse_fn)(css_language *c,
		const parserutils_vector *vector, int32_t *ctx,
		css_style *result);

/** Parse up to four values; one that is left out is that of the other side */
static css_error parse_sides(css_language *c, const parserutils_vector *vector,
		int32_t *ctx, css_style *result, const parse_fn *sides, int n)
{
	const int32_t orig_ctx = *ctx;
	int32_t from[4] = { *ctx, *ctx, *ctx, *ctx };
	css_error error = CSS_OK;
	int i, given = 0;

	for (i = 0; i < n && error == CSS_OK; i++) {
		const css_token *token = parserutils_vector_peek(vector, *ctx);

		if (token == NULL || tokenIsChar(token, '!')) {
			int32_t again = from[i == 3 && given > 1 ? 1 :
					i >= 2 ? i - 2 : 0];

			from[i] = again;
			error = sides[i](c, vector, &again, result);
		} else {
			/* "inherit" and the like only for all at once */
			if (given > 0 && (get_css_flag_value(c, token) !=
					FLAG_VALUE__NONE ||
					get_css_flag_value(c,
					parserutils_vector_peek(vector,
					orig_ctx)) != FLAG_VALUE__NONE)) {
				error = CSS_INVALID;
				break;
			}
			from[i] = *ctx;
			given++;
			error = sides[i](c, vector, ctx, result);
			consumeWhitespace(vector, ctx);
		}
	}
	if (error != CSS_OK)
		*ctx = orig_ctx;
	return error;
}

#define SIDES(name, ...) \
	css_error css__parse_##name(css_language *c, \
			const parserutils_vector *vector, int32_t *ctx, \
			css_style *result) \
	{ \
		static const parse_fn sides[] = { __VA_ARGS__ }; \
	\
		return parse_sides(c, vector, ctx, result, sides, \
				sizeof(sides) / sizeof(sides[0])); \
	}
SIDES(inset, css__parse_top, css__parse_right, css__parse_bottom,
		css__parse_left)
SIDES(margin_block_start, css__parse_margin_top)
SIDES(margin_block_end, css__parse_margin_bottom)
SIDES(margin_inline_start, css__parse_margin_left)
SIDES(margin_inline_end, css__parse_margin_right)
SIDES(padding_block_start, css__parse_padding_top)
SIDES(padding_block_end, css__parse_padding_bottom)
SIDES(padding_inline_start, css__parse_padding_left)
SIDES(padding_inline_end, css__parse_padding_right)
SIDES(inset_block_start, css__parse_top)
SIDES(inset_block_end, css__parse_bottom)
SIDES(inset_inline_start, css__parse_left)
SIDES(inset_inline_end, css__parse_right)
SIDES(block_size, css__parse_height)
SIDES(inline_size, css__parse_width)
SIDES(max_block_size, css__parse_max_height)
SIDES(max_inline_size, css__parse_max_width)
SIDES(min_block_size, css__parse_min_height)
SIDES(min_inline_size, css__parse_min_width)
SIDES(margin_block, css__parse_margin_top,
		css__parse_margin_bottom)
SIDES(margin_inline, css__parse_margin_left,
		css__parse_margin_right)
SIDES(padding_block, css__parse_padding_top,
		css__parse_padding_bottom)
SIDES(padding_inline, css__parse_padding_left,
		css__parse_padding_right)
SIDES(inset_block, css__parse_top,
		css__parse_bottom)
SIDES(inset_inline, css__parse_left,
		css__parse_right)
