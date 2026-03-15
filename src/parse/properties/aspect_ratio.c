/*
 * Licensed under the MIT License,
 *		  http://www.opensource.org/licenses/mit-license.php
 */

#include <assert.h>
#include <string.h>

#include "bytecode/bytecode.h"
#include "bytecode/opcodes.h"
#include "parse/properties/properties.h"
#include "parse/properties/utils.h"

css_error css__parse_aspect_ratio(css_language *c,
		const parserutils_vector *vector, int32_t *ctx,
		css_style *result)
{
	int32_t orig_ctx = *ctx;
	css_error error;
	const css_token *token;
	enum flag_value flag_value;
	bool match;

	token = parserutils_vector_iterate(vector, ctx);
	if (token == NULL) {
		*ctx = orig_ctx;
		return CSS_INVALID;
	}

	if (token->type == CSS_TOKEN_IDENT) {
		flag_value = get_css_flag_value(c, token);

		if (flag_value != FLAG_VALUE__NONE) {
			error = css_stylesheet_style_flag_value(result,
					flag_value, CSS_PROP_ASPECT_RATIO);
			if (error != CSS_OK)
				*ctx = orig_ctx;
			return error;
		}

		if ((lwc_string_caseless_isequal(token->idata,
				c->strings[AUTO], &match) == lwc_error_ok &&
				match)) {
			error = css__stylesheet_style_appendOPV(result,
					CSS_PROP_ASPECT_RATIO, 0,
					ASPECT_RATIO_AUTO);
			if (error != CSS_OK)
				*ctx = orig_ctx;
			return error;
		}

		*ctx = orig_ctx;
		return CSS_INVALID;
	}

	if (token->type == CSS_TOKEN_NUMBER) {
		css_fixed num_w = 0;
		css_fixed num_h = INTTOFIX(1);
		size_t consumed = 0;

		num_w = css__number_from_lwc_string(token->idata,
				false, &consumed);
		if (consumed != lwc_string_length(token->idata)) {
			*ctx = orig_ctx;
			return CSS_INVALID;
		}

		consumeWhitespace(vector, ctx);

		token = parserutils_vector_peek(vector, *ctx);
		if (token != NULL && tokenIsChar(token, '/')) {
			parserutils_vector_iterate(vector, ctx);

			consumeWhitespace(vector, ctx);

			token = parserutils_vector_iterate(vector, ctx);
			if (token == NULL ||
					token->type != CSS_TOKEN_NUMBER) {
				*ctx = orig_ctx;
				return CSS_INVALID;
			}

			consumed = 0;
			num_h = css__number_from_lwc_string(token->idata,
					false, &consumed);
			if (consumed != lwc_string_length(token->idata)) {
				*ctx = orig_ctx;
				return CSS_INVALID;
			}
		}

		error = css__stylesheet_style_appendOPV(result,
				CSS_PROP_ASPECT_RATIO, 0,
				ASPECT_RATIO_SET);
		if (error != CSS_OK) {
			*ctx = orig_ctx;
			return error;
		}

		error = css__stylesheet_style_append(result, num_w);
		if (error != CSS_OK) {
			*ctx = orig_ctx;
			return error;
		}

		error = css__stylesheet_style_append(result, num_h);
		if (error != CSS_OK) {
			*ctx = orig_ctx;
			return error;
		}

		return CSS_OK;
	}

	*ctx = orig_ctx;
	return CSS_INVALID;
}
