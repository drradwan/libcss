/*
 * This file is part of LibCSS.
 * Licensed under the MIT License,
 *                http://www.opensource.org/licenses/mit-license.php
 */

#ifndef css_css__parse_properties_stored_h_
#define css_css__parse_properties_stored_h_

/**
 * \file
 * For the parsers of properties whose values are kept as interned strings:
 * those of grids, containers and transforms
 */

#include <string.h>
#include <strings.h>

#include "bytecode/bytecode.h"
#include "bytecode/opcodes.h"
#include "parse/properties/utils.h"
#include "utils/parserutilserror.h"

/** Safety limit: what a list of tracks may take, so that repeat() of a hostile
 * page cannot fill the memory */
#define MAX_LIST_BYTES (64 * 1024)

static inline bool is_word(const css_token *token, css_token_type type,
		const char *word)
{
	return token != NULL && token->type == type &&
			lwc_string_length(token->idata) == strlen(word) &&
			strncasecmp(lwc_string_data(token->idata), word,
					strlen(word)) == 0;
}

static inline bool is_ident(const css_token *token, const char *word)
{
	return is_word(token, CSS_TOKEN_IDENT, word);
}

/** Take a token if it is this character, and the space behind it */
static inline bool take_char(const parserutils_vector *vector, int32_t *ctx, char c)
{
	const css_token *token = parserutils_vector_peek(vector, *ctx);

	if (token == NULL || tokenIsChar(token, c) == false)
		return false;
	parserutils_vector_iterate(vector, ctx);
	consumeWhitespace(vector, ctx);
	return true;
}

/** Whether the value, or its part before a slash, ends here */
static inline bool at_end(const parserutils_vector *vector, int32_t ctx)
{
	const css_token *token = parserutils_vector_peek(vector, ctx);

	return token == NULL || tokenIsChar(token, '/') ||
			tokenIsChar(token, '!');
}

static inline css_error add_bytes(parserutils_buffer *list, const void *data,
		size_t len)
{
	if (list->length + len > MAX_LIST_BYTES)
		return CSS_INVALID;
	return css_error_from_parserutils_error(parserutils_buffer_append(list,
			data, len));
}

static inline css_error add_word(parserutils_buffer *list, uint32_t word)
{
	return add_bytes(list, &word, sizeof(word));
}

/** Put a value in the bytecode: its string, which is given away, or the
 * initial one for NULL */
static inline css_error add_value(css_style *result, enum css_properties_e property,
		lwc_string *value)
{
	css_error error;
	uint32_t number;

	error = css__stylesheet_style_appendOPV(result, property, 0,
			value != NULL ? GRID_SET : GRID_INITIAL);
	if (value == NULL)
		return error;
	if (error != CSS_OK) {
		lwc_string_unref(value);
		return error;
	}
	error = css__stylesheet_string_add(result->sheet, value, &number);
	if (error != CSS_OK)
		return error;
	return css__stylesheet_style_append(result, number);
}

static inline css_error add_buffer(css_style *result, enum css_properties_e property,
		const parserutils_buffer *value)
{
	lwc_string *string = NULL;

	if (value->length > 0 && lwc_intern_string((const char *) value->data,
			value->length, &string) != lwc_error_ok)
		return CSS_NOMEM;
	return add_value(result, property, string);
}

/** Give all longhands "inherit" and the like, if that is the whole value */
static inline bool all_flags(css_language *c, const parserutils_vector *vector,
		int32_t *ctx, css_style *result,
		const enum css_properties_e *properties, size_t n,
		css_error *error)
{
	const css_token *token = parserutils_vector_peek(vector, *ctx);
	enum flag_value flag;
	size_t i;

	if (token == NULL || token->type != CSS_TOKEN_IDENT)
		return false;
	flag = get_css_flag_value(c, token);
	if (flag == FLAG_VALUE__NONE)
		return false;
	parserutils_vector_iterate(vector, ctx);
	*error = CSS_OK;
	for (i = 0; i < n && *error == CSS_OK; i++) {
		*error = css_stylesheet_style_flag_value(result, flag,
				properties[i]);
	}
	return true;
}

#endif
