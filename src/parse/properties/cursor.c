/*
 * This file is part of LibCSS.
 * Licensed under the MIT License,
 *                http://www.opensource.org/licenses/mit-license.php
 * Copyright 2009 John-Mark Bell <jmb@netsurf-browser.org>
 */

#include <string.h>

#include "bytecode/bytecode.h"
#include "bytecode/opcodes.h"
#include "parse/properties/properties.h"
#include "parse/properties/utils.h"

/**
 * Parse cursor
 *
 * \param c       Parsing context
 * \param vector  Vector of tokens to process
 * \param ctx     Pointer to vector iteration context
 * \param result  Pointer to location to receive resulting style
 * \return CSS_OK on success,
 *         CSS_NOMEM on memory exhaustion,
 *         CSS_INVALID if the input is not valid
 *
 * Post condition: \a *ctx is updated with the next token to process
 *                 If the input is invalid, then \a *ctx remains unchanged.
 */
css_error css__parse_cursor(css_language *c,
		const parserutils_vector *vector, int32_t *ctx,
		css_style *result)
{
	static const struct {
		uint16_t string;
		uint16_t value;
	} keywords[] = {
		{ AUTO, CURSOR_AUTO },
		{ CROSSHAIR, CURSOR_CROSSHAIR },
		{ DEFAULT, CURSOR_DEFAULT },
		{ POINTER, CURSOR_POINTER },
		{ MOVE, CURSOR_MOVE },
		{ E_RESIZE, CURSOR_E_RESIZE },
		{ NE_RESIZE, CURSOR_NE_RESIZE },
		{ NW_RESIZE, CURSOR_NW_RESIZE },
		{ N_RESIZE, CURSOR_N_RESIZE },
		{ SE_RESIZE, CURSOR_SE_RESIZE },
		{ SW_RESIZE, CURSOR_SW_RESIZE },
		{ S_RESIZE, CURSOR_S_RESIZE },
		{ W_RESIZE, CURSOR_W_RESIZE },
		{ LIBCSS_TEXT, CURSOR_TEXT },
		{ WAIT, CURSOR_WAIT },
		{ HELP, CURSOR_HELP },
		{ PROGRESS, CURSOR_PROGRESS },
		{ NONE, CURSOR_NONE },
		{ CONTEXT_MENU, CURSOR_CONTEXT_MENU },
		{ CELL, CURSOR_CELL },
		{ VERTICAL_TEXT, CURSOR_VERTICAL_TEXT },
		{ ALIAS, CURSOR_ALIAS },
		{ COPY, CURSOR_COPY },
		{ NO_DROP, CURSOR_NO_DROP },
		{ NOT_ALLOWED, CURSOR_NOT_ALLOWED },
		{ EW_RESIZE, CURSOR_EW_RESIZE },
		{ NS_RESIZE, CURSOR_NS_RESIZE },
		{ NESW_RESIZE, CURSOR_NESW_RESIZE },
		{ NWSE_RESIZE, CURSOR_NWSE_RESIZE },
		{ COL_RESIZE, CURSOR_COL_RESIZE },
		{ ROW_RESIZE, CURSOR_ROW_RESIZE },
		{ ALL_SCROLL, CURSOR_ALL_SCROLL },
		{ ZOOM_IN, CURSOR_ZOOM_IN },
		{ ZOOM_OUT, CURSOR_ZOOM_OUT },
		{ GRAB, CURSOR_GRAB },
		{ GRABBING, CURSOR_GRABBING }
	};
	int32_t orig_ctx = *ctx;
	css_error error = CSS_OK;
	const css_token *token;
	enum flag_value flag_value;
	bool match;

	/* [ (URI ',')* IDENT(one of the keywords) ] | IDENT(inherit) */
	token = parserutils_vector_iterate(vector, ctx);
	if ((token == NULL) ||
	    (token->type != CSS_TOKEN_IDENT &&
	     token->type != CSS_TOKEN_URI)) {
		*ctx = orig_ctx;
		return CSS_INVALID;
	}

	flag_value = get_css_flag_value(c, token);

	if (flag_value != FLAG_VALUE__NONE) {
		error = css_stylesheet_style_flag_value(result, flag_value,
				CSS_PROP_CURSOR);
	} else {
		bool first = true;

/* Macro to output the value marker, awkward because we need to check
 * first to determine how the value is constructed.
 */
#define CSS_APPEND(CSSVAL) css__stylesheet_style_append(result, first?buildOPV(CSS_PROP_CURSOR, 0, CSSVAL):CSSVAL)


		/* URI* */
		while (token != NULL && token->type == CSS_TOKEN_URI) {
			lwc_string *uri;
			uint32_t uri_snumber;

			error = c->sheet->resolve(c->sheet->resolve_pw,
					c->sheet->url,
					token->idata, &uri);
			if (error != CSS_OK) {
				*ctx = orig_ctx;
				return error;
			}

			error = css__stylesheet_string_add(c->sheet,
							  uri,
							  &uri_snumber);
			if (error != CSS_OK) {
				*ctx = orig_ctx;
				return error;
			}

			error = CSS_APPEND(CURSOR_URI);
			if (error != CSS_OK) {
				*ctx = orig_ctx;
				return error;
			}

			error = css__stylesheet_style_append(result, uri_snumber);
			if (error != CSS_OK) {
				*ctx = orig_ctx;
				return error;
			}

			consumeWhitespace(vector, ctx);

			/* Expect ',' */
			token = parserutils_vector_iterate(vector, ctx);
			if (token == NULL || tokenIsChar(token, ',') == false) {
				*ctx = orig_ctx;
				return CSS_INVALID;
			}

			consumeWhitespace(vector, ctx);

			/* Expect either URI or IDENT */
			token = parserutils_vector_iterate(vector, ctx);
			if (token == NULL || (token->type != CSS_TOKEN_IDENT &&
					token->type != CSS_TOKEN_URI)) {
				*ctx = orig_ctx;
				return CSS_INVALID;
			}

			first = false;
		}

		/* IDENT */
		if (token != NULL && token->type == CSS_TOKEN_IDENT) {
			size_t i;

			error = CSS_INVALID;
			for (i = 0; i < sizeof(keywords) / sizeof(keywords[0]);
					i++) {
				if (lwc_string_caseless_isequal(token->idata,
						c->strings[keywords[i].string],
						&match) == lwc_error_ok &&
						match) {
					error = CSS_APPEND(keywords[i].value);
					break;
				}
			}
		}

	}

	if (error != CSS_OK)
		*ctx = orig_ctx;

	return error;
}

