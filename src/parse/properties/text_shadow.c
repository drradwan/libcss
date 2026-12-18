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

/**
 * Parse text-shadow
 *
 * \param c	  Parsing context
 * \param vector  Vector of tokens to process
 * \param ctx	  Pointer to vector iteration context
 * \param result  Pointer to location to receive resulting style
 * \return CSS_OK on success,
 *	   CSS_NOMEM on memory exhaustion,
 *	   CSS_INVALID if the input is not valid
 *
 * Post condition: \a *ctx is updated with the next token to process
 *		   If the input is invalid, then \a *ctx remains unchanged.
 */
css_error css__parse_text_shadow(css_language *c,
		const parserutils_vector *vector, int32_t *ctx,
		css_style *result)
{
	int32_t orig_ctx = *ctx;
	css_error error;
	const css_token *token;
	enum flag_value flag_value;

	/* none | [ <color> && <length>{2,3} ]# | IDENT(inherit, initial,
	 * revert, unset) */
	token = parserutils_vector_peek(vector, *ctx);
	if (token == NULL) {
		*ctx = orig_ctx;
		return CSS_INVALID;
	}

	flag_value = get_css_flag_value(c, token);

	if (flag_value != FLAG_VALUE__NONE) {
		parserutils_vector_iterate(vector, ctx);
		error = css_stylesheet_style_flag_value(result, flag_value,
				CSS_PROP_TEXT_SHADOW);
	} else {
		bool match;
		bool first = true;

		if (token->type == CSS_TOKEN_IDENT &&
				(lwc_string_caseless_isequal(
				token->idata, c->strings[NONE],
				&match) == lwc_error_ok && match)) {
			parserutils_vector_iterate(vector, ctx);
			error = css__stylesheet_style_appendOPV(result,
					CSS_PROP_TEXT_SHADOW, 0,
					TEXT_SHADOW_NONE);
			if (error != CSS_OK) {
				*ctx = orig_ctx;
			}
			return error;
		}

		/* One or more shadows, each the first shadow's value word
		 * carrying the opcode and the rest appended as bare values,
		 * terminated by TEXT_SHADOW_NONE */
		do {
			uint16_t value = TEXT_SHADOW_SET;
			uint32_t colour = 0;
			css_fixed length[3] = { 0, 0, 0 };
			uint32_t unit[3] = { UNIT_PX, UNIT_PX, UNIT_PX };
			int num_lengths = 0;
			bool have_colour = false;

			consumeWhitespace(vector, ctx);

			token = parserutils_vector_peek(vector, *ctx);
			if (token == NULL) {
				*ctx = orig_ctx;
				return CSS_INVALID;
			}

			/* The colour may precede or follow the lengths */
			if (token->type == CSS_TOKEN_IDENT ||
					token->type == CSS_TOKEN_HASH ||
					token->type == CSS_TOKEN_FUNCTION) {
				uint16_t cvalue;

				error = css__parse_colour_specifier(c, vector,
						ctx, &cvalue, &colour);
				if (error != CSS_OK) {
					*ctx = orig_ctx;
					return error;
				}

				/* currentColor is resolved from the computed
				 * 'color' property, so needs no operand */
				if (cvalue != COLOR_CURRENT_COLOR) {
					value |= TEXT_SHADOW_COLOUR;
				}
				have_colour = true;
			}

			/* Two offsets, then an optional blur radius */
			for (num_lengths = 0; num_lengths < 3; num_lengths++) {
				int32_t temp_ctx = *ctx;

				consumeWhitespace(vector, &temp_ctx);

				token = parserutils_vector_peek(vector, temp_ctx);
				if (token == NULL) {
					break;
				}

				/* The blur radius is optional, so anything
				 * that is not plainly a length ends the list
				 * of lengths */
				if (num_lengths == 2 &&
						token->type != CSS_TOKEN_DIMENSION &&
						token->type != CSS_TOKEN_NUMBER) {
					break;
				}

				error = css__parse_unit_specifier(c, vector, ctx,
						UNIT_PX, &length[num_lengths],
						&unit[num_lengths]);
				if (error != CSS_OK) {
					if (num_lengths < 2) {
						*ctx = orig_ctx;
						return error;
					}
					break;
				}

				if ((unit[num_lengths] & UNIT_LENGTH) == 0) {
					*ctx = orig_ctx;
					return CSS_INVALID;
				}
			}

			if (num_lengths < 2) {
				*ctx = orig_ctx;
				return CSS_INVALID;
			}

			/* Negative offsets are allowed, negative blur is not */
			if (num_lengths == 3) {
				if (length[2] < 0) {
					*ctx = orig_ctx;
					return CSS_INVALID;
				}
				value |= TEXT_SHADOW_BLUR;
			}

			if (have_colour == false) {
				consumeWhitespace(vector, ctx);

				token = parserutils_vector_peek(vector, *ctx);
				if (token != NULL &&
						(token->type == CSS_TOKEN_IDENT ||
						token->type == CSS_TOKEN_HASH ||
						token->type == CSS_TOKEN_FUNCTION)) {
					uint16_t cvalue;

					error = css__parse_colour_specifier(c,
							vector, ctx, &cvalue,
							&colour);
					if (error != CSS_OK) {
						*ctx = orig_ctx;
						return error;
					}

					if (cvalue != COLOR_CURRENT_COLOR) {
						value |= TEXT_SHADOW_COLOUR;
					}
				}
			}

			if (first) {
				error = css__stylesheet_style_appendOPV(result,
						CSS_PROP_TEXT_SHADOW, 0, value);
			} else {
				error = css__stylesheet_style_append(result,
						value);
			}

			if (error != CSS_OK) {
				*ctx = orig_ctx;
				return error;
			}

			if ((value & TEXT_SHADOW_COLOUR) != 0) {
				error = css__stylesheet_style_append(result,
						colour);
				if (error != CSS_OK) {
					*ctx = orig_ctx;
					return error;
				}
			}

			error = css__stylesheet_style_vappend(result,
					(value & TEXT_SHADOW_BLUR) ? 6 : 4,
					length[0], unit[0],
					length[1], unit[1],
					length[2], unit[2]);
			if (error != CSS_OK) {
				*ctx = orig_ctx;
				return error;
			}

			consumeWhitespace(vector, ctx);

			token = parserutils_vector_peek(vector, *ctx);
			if (token == NULL || tokenIsChar(token, ',') == false) {
				break;
			}

			parserutils_vector_iterate(vector, ctx);
			first = false;
		} while (1);

		error = css__stylesheet_style_append(result, TEXT_SHADOW_NONE);
	}

	if (error != CSS_OK) {
		*ctx = orig_ctx;
		return error;
	}

	return CSS_OK;
}
