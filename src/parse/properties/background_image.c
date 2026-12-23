/*
 * This file is part of LibCSS.
 * Licensed under the MIT License,
 *                http://www.opensource.org/licenses/mit-license.php
 */

/**
 * \file
 * background-image: an address, or gradients (CSS Images 3, 3)
 *
 * Gradients are kept where an address would be, as text in one form, which is
 * what a computed value looks like too: "linear-gradient(90deg, rgb(1, 2, 3)
 * 0%, transparent 50px)". An address may be among them, as url("..."). The client
 * knows them by css_is_gradient().
 */

#include <stdio.h>

#include "bytecode/bytecode.h"
#include "bytecode/opcodes.h"
#include "parse/properties/properties.h"
#include "parse/properties/stored.h"
#include "parse/properties/utils.h"
#include "libcss/hint.h"
#include "select/helpers.h"
#include "select/unit.h"

_Static_assert((int) GRID_SET == (int) BACKGROUND_IMAGE_URI,
		"add_value() is for grids");

static css_error add_text(parserutils_buffer *list, const char *text)
{
	return add_bytes(list, text, strlen(text));
}

/** A number with up to three decimals, and its unit */
static css_error add_number(parserutils_buffer *list, css_fixed n,
		const char *unit)
{
	char text[40];
	int64_t part = ((int64_t) n * 1000) >> CSS_RADIX_POINT;
	const char *sign = part < 0 ? "-" : "";

	if (part < 0)
		part = -part;
	if (part % 1000 == 0)
		snprintf(text, sizeof(text), "%s%d%s", sign,
				(int) (part / 1000), unit);
	else
		snprintf(text, sizeof(text), "%s%d.%03d%s", sign,
				(int) (part / 1000), (int) (part % 1000), unit);
	return add_text(list, text);
}

static const char *unit_name(uint32_t unit)
{
	switch (unit) {
	case UNIT_PX: return "px";
	case UNIT_PCT: return "%";
	case UNIT_EM: return "em";
	case UNIT_REM: return "rem";
	case UNIT_VW: return "vw";
	case UNIT_VH: return "vh";
	case UNIT_PT: return "pt";
	default: return NULL;
	}
}

/** A length or percentage, if there is one: CSS_INVALID leaves ctx */
static css_error take_length(css_language *c, const parserutils_vector *vector,
		int32_t *ctx, parserutils_buffer *list, const char *before)
{
	int32_t orig = *ctx;
	css_fixed n = 0;
	uint32_t unit = UNIT_PX;
	css_error error = css__parse_unit_specifier(c, vector, ctx, UNIT_PX,
			&n, &unit);

	if (error == CSS_OK && unit_name(unit) == NULL)
		error = CSS_INVALID;
	if (error != CSS_OK) {
		*ctx = orig;
		return error;
	}
	consumeWhitespace(vector, ctx);
	error = add_text(list, before);
	return error != CSS_OK ? error : add_number(list, n, unit_name(unit));
}

/** Copy the keywords that follow and are of a list, up to a comma */
static css_error take_words(const parserutils_vector *vector, int32_t *ctx,
		const char *const *words, parserutils_buffer *list,
		unsigned int *n)
{
	const css_token *token;

	for (;;) {
		const char *const *word;
		css_error error;

		token = parserutils_vector_peek(vector, *ctx);
		for (word = words; *word != NULL; word++)
			if (is_ident(token, *word))
				break;
		if (*word == NULL)
			return CSS_OK;
		parserutils_vector_iterate(vector, ctx);
		consumeWhitespace(vector, ctx);
		if (*n > 0 && (error = add_text(list, " ")) != CSS_OK)
			return error;
		error = add_text(list, *word);
		if (error != CSS_OK)
			return error;
		(*n)++;
	}
}

/** Where a linear one goes to, in degrees or as "to top left" */
static css_error take_direction(css_language *c,
		const parserutils_vector *vector, int32_t *ctx,
		parserutils_buffer *list, bool *any)
{
	static const char *const sides[] = { "top", "bottom", "left", "right",
			NULL };
	const css_token *token = parserutils_vector_peek(vector, *ctx);
	css_error error;

	*any = true;
	if (is_ident(token, "to")) {
		unsigned int n = 0;

		parserutils_vector_iterate(vector, ctx);
		consumeWhitespace(vector, ctx);
		error = add_text(list, "to ");
		if (error == CSS_OK)
			error = take_words(vector, ctx, sides, list, &n);
		return error != CSS_OK ? error : n < 1 || n > 2 ? CSS_INVALID :
				CSS_OK;
	}
	if (token != NULL && (token->type == CSS_TOKEN_DIMENSION ||
			token->type == CSS_TOKEN_NUMBER)) {
		css_fixed n = 0;
		uint32_t unit = UNIT_DEG;

		error = css__parse_unit_specifier(c, vector, ctx, UNIT_DEG,
				&n, &unit);
		if (error != CSS_OK)
			return error;
		if ((unit & UNIT_ANGLE) == 0)
			return CSS_INVALID;
		consumeWhitespace(vector, ctx);
		return add_number(list, css_unit_angle2deg(
				css__to_css_unit(unit), n), "deg");
	}
	*any = false;
	return CSS_OK;
}

/** The shape, size and place of a radial one */
static css_error take_shape(css_language *c, const parserutils_vector *vector,
		int32_t *ctx, parserutils_buffer *list, bool *any)
{
	static const char *const shapes[] = { "circle", "ellipse",
			"closest-side", "closest-corner", "farthest-side",
			"farthest-corner", NULL };
	static const char *const places[] = { "top", "bottom", "left", "right",
			"center", NULL };
	unsigned int n = 0, lengths = 0, at = 0;
	css_error error;

	for (;;) {
		unsigned int before = n + lengths;

		error = take_words(vector, ctx, shapes, list, &n);
		if (error != CSS_OK)
			return error;
		if (lengths < 2 && take_length(c, vector, ctx, list,
				n + lengths > 0 ? " " : "") == CSS_OK)
			lengths++;
		if (n + lengths == before)
			break;
	}
	if (is_ident(parserutils_vector_peek(vector, *ctx), "at")) {
		parserutils_vector_iterate(vector, ctx);
		consumeWhitespace(vector, ctx);
		error = add_text(list, n + lengths > 0 ? " at" : "at");
		for (;;) {
			unsigned int before = at, words = 1;

			if (error != CSS_OK)
				return error;
			error = take_words(vector, ctx, places, list, &words);
			at += words - 1;
			if (error == CSS_OK && take_length(c, vector, ctx,
					list, " ") == CSS_OK)
				at++;
			if (at == before)
				break;
		}
		if (at < 1 || at > 2)
			return CSS_INVALID;
	}
	*any = n + lengths + at > 0;
	return CSS_OK;
}

/** A colour with up to two places, or a hint: a place alone */
static css_error take_stop(css_language *c, const parserutils_vector *vector,
		int32_t *ctx, parserutils_buffer *list, unsigned int *colours)
{
	uint16_t value = 0;
	uint32_t colour = 0;
	int32_t orig = *ctx;
	css_error error;
	char text[48];

	if (css__parse_colour_specifier(c, vector, ctx, &value, &colour) !=
			CSS_OK) {
		*ctx = orig;
		return take_length(c, vector, ctx, list, "");
	}
	consumeWhitespace(vector, ctx);
	if (value == BACKGROUND_COLOR_CURRENT_COLOR) {
		snprintf(text, sizeof(text), "currentcolor");
	} else {
		unsigned int alpha = value == BACKGROUND_COLOR_SET ?
				colour >> 24 : 0;

		if (value != BACKGROUND_COLOR_SET)
			colour = 0;
		int len = snprintf(text, sizeof(text), alpha == 255 ?
				"rgb(%u, %u, %u" : "rgba(%u, %u, %u, 0",
				(unsigned int) (colour >> 16) & 0xff,
				(unsigned int) (colour >> 8) & 0xff,
				(unsigned int) colour & 0xff);

		if (alpha > 0 && alpha < 255) {
			len += snprintf(text + len, sizeof(text) - len,
					".%03u", (alpha * 1000 + 127) / 255);
			while (text[len - 1] == '0')
				len--;
		}
		snprintf(text + len, sizeof(text) - len, ")");
	}
	(*colours)++;
	error = add_text(list, text);
	if (error == CSS_OK &&
			take_length(c, vector, ctx, list, " ") == CSS_OK)
		take_length(c, vector, ctx, list, " ");
	return error;
}

static css_error take_gradient(css_language *c,
		const parserutils_vector *vector, int32_t *ctx,
		parserutils_buffer *list)
{
	static const char *const names[] = { "linear-gradient",
			"repeating-linear-gradient", "radial-gradient",
			"repeating-radial-gradient" };
	const css_token *token = parserutils_vector_iterate(vector, ctx);
	unsigned int i, colours = 0;
	bool any = false;
	css_error error;

	for (i = 0; i < 4; i++)
		if (is_word(token, CSS_TOKEN_FUNCTION, names[i]))
			break;
	if (i == 4)
		return CSS_INVALID;
	consumeWhitespace(vector, ctx);
	error = add_text(list, names[i]);
	if (error == CSS_OK)
		error = add_text(list, "(");
	if (error == CSS_OK)
		error = i < 2 ? take_direction(c, vector, ctx, list, &any) :
				take_shape(c, vector, ctx, list, &any);
	if (error != CSS_OK)
		return error;
	if (any) {
		if (take_char(vector, ctx, ',') == false)
			return CSS_INVALID;
		error = add_text(list, ", ");
	}
	for (;;) {
		if (error == CSS_OK)
			error = take_stop(c, vector, ctx, list, &colours);
		if (error != CSS_OK)
			return error;
		if (take_char(vector, ctx, ',') == false)
			break;
		error = add_text(list, ", ");
	}
	if (colours < 1 || tokenIsChar(parserutils_vector_iterate(vector, ctx),
			')') == false)
		return CSS_INVALID;
	return add_text(list, ")");
}

static css_error take_address(css_language *c, const css_token *token,
		lwc_string **uri)
{
	if (*uri != NULL)
		lwc_string_unref(*uri);
	*uri = NULL;
	return c->sheet->resolve(c->sheet->resolve_pw, c->sheet->url,
			token->idata, uri);
}

/** Add a list to another, with a comma if there is one before it */
static css_error join(parserutils_buffer *list, const void *data, size_t len)
{
	css_error error = CSS_OK;

	if (len > 0 && list->length > 0)
		error = add_text(list, ", ");
	return error != CSS_OK || len == 0 ? error : add_bytes(list, data, len);
}

/* Documented in properties.h */
css_error css__parse_background_image(css_language *c,
		const parserutils_vector *vector, int32_t *ctx,
		css_style *result)
{
	static const enum css_properties_e property = CSS_PROP_BACKGROUND_IMAGE;
	const int32_t orig = *ctx;
	const css_token *token = parserutils_vector_peek(vector, *ctx);
	/* the gradients before the address and those behind it */
	parserutils_buffer *above = NULL, *below = NULL;
	lwc_string *uri = NULL;
	css_error error;
	int32_t next;

	if (all_flags(c, vector, ctx, result, &property, 1, &error))
		return error;
	if (is_ident(token, "none")) {
		parserutils_vector_iterate(vector, ctx);
		return css__stylesheet_style_appendOPV(result, property, 0,
				BACKGROUND_IMAGE_NONE);
	}
	if (token == NULL || (token->type != CSS_TOKEN_URI &&
			token->type != CSS_TOKEN_FUNCTION))
		return CSS_INVALID;
	if (parserutils_buffer_create(&above) != PARSERUTILS_OK ||
			parserutils_buffer_create(&below) != PARSERUTILS_OK) {
		error = CSS_NOMEM;
		goto done;
	}

	/** \todo of several addresses only the last is shown */
	for (;;) {
		if (token->type == CSS_TOKEN_URI) {
			parserutils_vector_iterate(vector, ctx);
			error = join(above, below->data, below->length);
			below->length = 0;
			if (error == CSS_OK)
				error = take_address(c, token, &uri);
		} else {
			parserutils_buffer *list = uri != NULL ? below : above;

			error = list->length > 0 ? add_text(list, ", ") :
					CSS_OK;
			if (error == CSS_OK)
				error = take_gradient(c, vector, ctx, list);
		}
		if (error != CSS_OK)
			goto done;

		/* In the shorthand what follows the comma may be no image */
		next = *ctx;
		consumeWhitespace(vector, &next);
		if (tokenIsChar(parserutils_vector_iterate(vector, &next),
				',') == false)
			break;
		consumeWhitespace(vector, &next);
		token = parserutils_vector_peek(vector, next);
		if (token == NULL || (token->type != CSS_TOKEN_URI &&
				token->type != CSS_TOKEN_FUNCTION))
			break;
		*ctx = next;
	}

	if (above->length == 0 && below->length == 0) {
		error = add_value(result, property, uri);
		uri = NULL;
		goto done;
	}
	if (uri != NULL) {
		error = join(above, "url(\"", 5);
		if (error == CSS_OK)
			error = add_bytes(above, lwc_string_data(uri),
					lwc_string_length(uri));
		if (error == CSS_OK)
			error = add_text(above, "\")");
		if (error == CSS_OK)
			error = join(above, below->data, below->length);
	}
	if (error == CSS_OK)
		error = add_buffer(result, property, above);
done:
	if (uri != NULL)
		lwc_string_unref(uri);
	if (above != NULL)
		parserutils_buffer_destroy(above);
	if (below != NULL)
		parserutils_buffer_destroy(below);
	if (error != CSS_OK)
		*ctx = orig;
	return error;
}
