/*
 * This file is part of LibCSS.
 * Licensed under the MIT License,
 *		  http://www.opensource.org/licenses/mit-license.php
 */

#include <assert.h>
#include <string.h>

#include "bytecode/bytecode.h"
#include "bytecode/opcodes.h"
#include "parse/properties/properties.h"
#include "parse/properties/utils.h"

css_error css__parse_gap(css_language *c,
		const parserutils_vector *vector, int32_t *ctx,
		css_style *result)
{
	int32_t orig_ctx = *ctx;
	css_error error;
	const css_token *first_token;
	const css_token *token;

	first_token = parserutils_vector_peek(vector, *ctx);

	error = css__parse_row_gap(c, vector, ctx, result);
	if (error == CSS_OK) {
		consumeWhitespace(vector, ctx);

		token = parserutils_vector_peek(vector, *ctx);
		if (token == NULL) {
			*ctx = orig_ctx;
			error = css__parse_column_gap(c, vector, ctx, result);
		} else {
			enum flag_value flag_value;

			flag_value = get_css_flag_value(c, token);

			if (flag_value != FLAG_VALUE__NONE) {
				error = CSS_INVALID;
			} else {
				error = css__parse_column_gap(c, vector, ctx,
						result);
				if (error == CSS_OK) {
					flag_value = get_css_flag_value(c,
							first_token);

					if (flag_value != FLAG_VALUE__NONE) {
						error = CSS_INVALID;
					}
				} else {
					*ctx = orig_ctx;
					error = css__parse_column_gap(c,
							vector, ctx, result);
				}
			}
		}
	}

	if (error != CSS_OK)
		*ctx = orig_ctx;

	return error;
}
