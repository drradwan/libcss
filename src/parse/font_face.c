/*
 * This file is part of LibCSS.
 * Licensed under the MIT License,
 *                http://www.opensource.org/licenses/mit-license.php
 * Copyright 2011 Things Made Out Of Other Things Ltd.
 * Written by James Montgomerie <jamie@th.ingsmadeoutofotherthin.gs>
 */

#include "parse/font_face.h"

#include <assert.h>
#include <string.h>
#include <strings.h>

#include "parse/propstrings.h"
#include "parse/properties/utils.h"
#include "select/font_face.h"

static bool font_rule_font_family_reserved(css_language *c,
		const css_token *ident)
{
	bool match;

	return (lwc_string_caseless_isequal(ident->idata, c->strings[SERIF],
			&match) == lwc_error_ok && match) ||
		(lwc_string_caseless_isequal(ident->idata,
			c->strings[SANS_SERIF], &match) == lwc_error_ok &&
			match) ||
		(lwc_string_caseless_isequal(ident->idata, c->strings[CURSIVE],
			&match) == lwc_error_ok && match) ||
		(lwc_string_caseless_isequal(ident->idata, c->strings[FANTASY],
			&match) == lwc_error_ok && match) ||
		(lwc_string_caseless_isequal(ident->idata,
			c->strings[MONOSPACE], &match) == lwc_error_ok &&
			match) ||
		(lwc_string_caseless_isequal(ident->idata, c->strings[INHERIT],
			&match) == lwc_error_ok && match) ||
		(lwc_string_caseless_isequal(ident->idata, c->strings[INITIAL],
			&match) == lwc_error_ok && match) ||
		(lwc_string_caseless_isequal(ident->idata, c->strings[DEFAULT],
			&match) == lwc_error_ok && match);
}

static css_error font_face_parse_font_family(css_language *c,
		const parserutils_vector *vector, int32_t *ctx,
		css_font_face *font_face)
{
	css_error error;
	lwc_string *string;

	error = css__ident_list_or_string_to_string(c, vector, ctx,
				font_rule_font_family_reserved, &string);
	if (error != CSS_OK)
		return error;

	css__font_face_set_font_family(font_face, string);

	lwc_string_unref(string);

	return CSS_OK;
}

static int least(int a, int b)
{
	return a < b ? a : b;
}

static int most(int a, int b)
{
	return a > b ? a : b;
}

/** Whether a format() is that one (CSS Fonts 4, 4.3.1); a file with variations
 * is of the same kind as one without */
static bool is_format(lwc_string *string, const char *format)
{
	return lwc_string_length(string) == strlen(format) &&
			strncasecmp(lwc_string_data(string), format,
					strlen(format)) == 0;
}

static css_error font_face_src_parse_format(css_language *c,
		const parserutils_vector *vector, int32_t *ctx,
		css_font_face_format *format)
{
	bool match;
	const css_token *token;

	*format = CSS_FONT_FACE_FORMAT_UNSPECIFIED;

	/* 'format(' STRING [ ',' STRING ]* ')'
	 *
	 * 'format(' already consumed
	 */

	do {
		consumeWhitespace(vector, ctx);

		token = parserutils_vector_iterate(vector, ctx);
		if (token == NULL || (token->type != CSS_TOKEN_STRING &&
				token->type != CSS_TOKEN_IDENT))
			return CSS_INVALID;

		if (is_format(token->idata, "woff-variations")) {
			*format |= CSS_FONT_FACE_FORMAT_WOFF;
		} else if (is_format(token->idata, "woff2") ||
				is_format(token->idata, "woff2-variations")) {
			*format |= CSS_FONT_FACE_FORMAT_WOFF2;
		} else if (is_format(token->idata, "truetype-variations") ||
				is_format(token->idata, "opentype-variations") ||
				is_format(token->idata, "collection")) {
			*format |= CSS_FONT_FACE_FORMAT_OPENTYPE;
		} else if (lwc_string_isequal(token->idata,
				c->strings[WOFF], &match) == lwc_error_ok &&
				match) {
		    	*format |= CSS_FONT_FACE_FORMAT_WOFF;
		} else if ((lwc_string_isequal(token->idata,
				c->strings[TRUETYPE], &match) == lwc_error_ok &&
				match) ||
			(lwc_string_isequal(token->idata,
				c->strings[OPENTYPE], &match) == lwc_error_ok &&
				match)) {
			*format |= CSS_FONT_FACE_FORMAT_OPENTYPE;
		} else if (lwc_string_isequal(token->idata,
				c->strings[EMBEDDED_OPENTYPE],
				&match) == lwc_error_ok && match) {
			*format |= CSS_FONT_FACE_FORMAT_EMBEDDED_OPENTYPE;
		} else if (lwc_string_isequal(token->idata,
				c->strings[SVG], &match) == lwc_error_ok &&
				match) {
			*format |= CSS_FONT_FACE_FORMAT_SVG;
		} else {
			/* The spec gives a list of possible strings, which
			 * hints that unknown strings should be parse errors,
			 * but it also talks about "unknown font formats",
			 * so we treat any string we don't know not as a parse
			 * error, but as indicating an "unknown font format".
			 */
			*format |= CSS_FONT_FACE_FORMAT_UNKNOWN;
		}

		consumeWhitespace(vector, ctx);
		token = parserutils_vector_iterate(vector, ctx);
	} while (token != NULL && tokenIsChar(token, ','));

	if (token == NULL || tokenIsChar(token, ')') == false)
		return CSS_INVALID;

	return CSS_OK;
}

/** Pass over tech(), which says what more a font needs: one that has it may still
 * be of use without */
static void skip_tech(const parserutils_vector *vector, int32_t *ctx)
{
	const css_token *token;

	consumeWhitespace(vector, ctx);
	token = parserutils_vector_peek(vector, *ctx);
	if (token == NULL || token->type != CSS_TOKEN_FUNCTION ||
			is_format(token->idata, "tech") == false)
		return;
	do {
		token = parserutils_vector_iterate(vector, ctx);
	} while (token != NULL && tokenIsChar(token, ')') == false);
}

static css_error font_face_src_parse_spec_or_name(css_language *c,
		const parserutils_vector *vector, int32_t *ctx,
		lwc_string **location,
		css_font_face_location_type *location_type,
		css_font_face_format *format)
{
	const css_token *token;
	css_error error;
	bool match;

 	/* spec-or-name    ::= font-face-spec | font-face-name
 	 * font-face-spec  ::= URI [ 'format(' STRING [ ',' STRING ]* ')' ]?
 	 * font-face-name  ::= 'local(' ident-list-or-string ')'
 	 * ident-list-or-string ::= IDENT IDENT* | STRING
 	 */

	consumeWhitespace(vector, ctx);

	token = parserutils_vector_iterate(vector, ctx);
	if (token == NULL)
		return CSS_INVALID;

	if (token->type == CSS_TOKEN_URI) {
		error = c->sheet->resolve(c->sheet->resolve_pw,
				c->sheet->url, token->idata,
				location);
		if (error != CSS_OK)
			return error;

		*location_type = CSS_FONT_FACE_LOCATION_TYPE_URI;

		consumeWhitespace(vector, ctx);

		token = parserutils_vector_peek(vector, *ctx);
		if (token != NULL && token->type == CSS_TOKEN_FUNCTION &&
				lwc_string_caseless_isequal(token->idata,
				c->strings[FORMAT], &match) == lwc_error_ok &&
				match) {
			parserutils_vector_iterate(vector, ctx);

			error = font_face_src_parse_format(c, vector, ctx,
					format);
			if (error != CSS_OK) {
				lwc_string_unref(*location);
				return error;
			}
		}
		skip_tech(vector, ctx);
	} else if (token->type == CSS_TOKEN_FUNCTION &&
			lwc_string_caseless_isequal(token->idata,
					c->strings[LOCAL],
					&match) == lwc_error_ok && match) {
		consumeWhitespace(vector, ctx);

		error = css__ident_list_or_string_to_string(
				c, vector, ctx, NULL, location);
		if (error != CSS_OK)
			return error;

		consumeWhitespace(vector, ctx);

		token = parserutils_vector_iterate(vector, ctx);
		if (token == NULL || tokenIsChar(token, ')') == false) {
			lwc_string_unref(*location);
			return CSS_INVALID;
		}

		*location_type = CSS_FONT_FACE_LOCATION_TYPE_LOCAL;
	} else {
		return CSS_INVALID;
	}

	return CSS_OK;
}

static css_error font_face_parse_src(css_language *c,
		const parserutils_vector *vector, int32_t *ctx,
	     	css_font_face *font_face)
{
	int32_t orig_ctx = *ctx;
	css_error error = CSS_OK;
	const css_token *token;
	css_font_face_src *srcs = NULL, *new_srcs = NULL;
	uint32_t n_srcs = 0;

	/* src             ::= spec-or-name [ ',' spec-or-name ]*
 	 * spec-or-name    ::= font-face-spec | font-face-name
 	 * font-face-spec  ::= URI [ 'format(' STRING [ ',' STRING ]* ')' ]?
 	 * font-face-name  ::= 'local(' ident-list-or-string ')'
 	 * ident-list-or-string ::= IDENT IDENT* | STRING
 	 */

	/* Create one css_font_face_src for each consecutive location and
	 * [potentially] type pair in the comma-separated list
	 */
	do {
		lwc_string *location;
		css_font_face_location_type location_type =
				CSS_FONT_FACE_LOCATION_TYPE_UNSPECIFIED;
		css_font_face_format format =
				CSS_FONT_FACE_FORMAT_UNSPECIFIED;

		error = font_face_src_parse_spec_or_name(c, vector, ctx,
				&location, &location_type, &format);
		if (error != CSS_OK)
			goto cleanup;

		/* This will be inefficient if there are a lot of locations -
		 * probably not a problem in practice.
		 */
		new_srcs = realloc(srcs,
				(n_srcs + 1) * sizeof(css_font_face_src));
		if (new_srcs == NULL) {
			error = CSS_NOMEM;
			goto cleanup;
		}
		srcs = new_srcs;

		srcs[n_srcs].location = location;
		srcs[n_srcs].bits[0] = format << 2 | location_type;

		++n_srcs;

		consumeWhitespace(vector, ctx);
		token = parserutils_vector_iterate(vector, ctx);
	} while (token != NULL && tokenIsChar(token, ','));

	error = css__font_face_set_srcs(font_face, srcs, n_srcs);

cleanup:
	if (error != CSS_OK) {
		*ctx = orig_ctx;
		if (srcs != NULL)
			free(srcs);
	}

	return error;
}

static css_error font_face_parse_font_style(css_language *c,
		const parserutils_vector *vector, int32_t *ctx,
		css_font_face *font_face)
{
	int32_t orig_ctx = *ctx;
	css_error error = CSS_OK;
	const css_token *token;
	enum css_font_style_e style = 0;
	bool match;

	/* IDENT(normal, italic, oblique) */

	token = parserutils_vector_iterate(vector, ctx);
	if ((token == NULL) || ((token->type != CSS_TOKEN_IDENT))) {
		*ctx = orig_ctx;
		return CSS_INVALID;
	}

	if ((lwc_string_caseless_isequal(token->idata,
			c->strings[NORMAL], &match) == lwc_error_ok && match)) {
		style = CSS_FONT_STYLE_NORMAL;
	} else if ((lwc_string_caseless_isequal(token->idata,
			c->strings[ITALIC], &match) == lwc_error_ok && match)) {
		style = CSS_FONT_STYLE_ITALIC;
	} else if ((lwc_string_caseless_isequal(token->idata,
			c->strings[OBLIQUE], &match) == lwc_error_ok &&
			match)) {
		style = CSS_FONT_STYLE_OBLIQUE;
	} else {
		error = CSS_INVALID;
	}

	if (error == CSS_OK) {
		font_face->bits[0] = (font_face->bits[0] & 0xfc) | style;
	} else {
		*ctx = orig_ctx;
	}

	return error;
}

static css_error font_face_parse_font_weight(css_language *c,
		const parserutils_vector *vector, int32_t *ctx,
		css_font_face *font_face)
{
	int32_t orig_ctx = *ctx;
	css_error error = CSS_OK;
	const css_token *token;
	enum css_font_weight_e weight = 0, named = 0;
	static const enum css_font_weight_e weight_names[] = {
		CSS_FONT_WEIGHT_100, CSS_FONT_WEIGHT_200, CSS_FONT_WEIGHT_300,
		CSS_FONT_WEIGHT_400, CSS_FONT_WEIGHT_500, CSS_FONT_WEIGHT_600,
		CSS_FONT_WEIGHT_700, CSS_FONT_WEIGHT_800, CSS_FONT_WEIGHT_900
	};
	int weights[2] = { 400, 400 }, n;
	bool match;

	/* [ NUMBER from 1 to 1000 | IDENT (normal, bold) ]{1,2}: the second is
	 * the end of the weights that a font with variations has (CSS Fonts 4,
	 * 4.4) */
	for (n = 0; n < 2; n++) {
		consumeWhitespace(vector, ctx);
		token = parserutils_vector_peek(vector, *ctx);
		if (token == NULL)
			break;
		if (token->type == CSS_TOKEN_NUMBER) {
			size_t consumed = 0;
			css_fixed num = css__number_from_lwc_string(token->idata,
					false, &consumed);

			/* Invalid if there are trailing characters */
			if (consumed != lwc_string_length(token->idata) ||
					num < INTTOFIX(1) ||
					num > INTTOFIX(1000))
				break;
			weights[n] = FIXTOINT(num);
		} else if (token->type == CSS_TOKEN_IDENT &&
				lwc_string_caseless_isequal(token->idata,
				c->strings[NORMAL], &match) == lwc_error_ok &&
				match) {
			weights[n] = 400;
			named = CSS_FONT_WEIGHT_NORMAL;
		} else if (token->type == CSS_TOKEN_IDENT &&
				lwc_string_caseless_isequal(token->idata,
				c->strings[BOLD], &match) == lwc_error_ok &&
				match) {
			weights[n] = 700;
			named = CSS_FONT_WEIGHT_BOLD;
		} else {
			break;
		}
		parserutils_vector_iterate(vector, ctx);
	}
	if (n == 0) {
		error = CSS_INVALID;
	} else {
		if (n == 1)
			weights[1] = weights[0];
		font_face->weight_min = least(weights[0], weights[1]);
		font_face->weight_max = most(weights[0], weights[1]);
		weight = weight_names[(most(100, least(900,
				font_face->weight_min)) + 50) / 100 - 1];
		if (n == 1 && named != 0)
			weight = named;
	}

	if (error == CSS_OK) {
		font_face->bits[0] = (font_face->bits[0] & 0xc3) |
				(weight << 2);
	} else {
		*ctx = orig_ctx;
	}

	return error;
}

static css_error font_face_parse_font_stretch(css_language *c,
		const parserutils_vector *vector, int32_t *ctx,
		css_font_face *font_face)
{
	/* CSS Fonts 4, 2.4 */
	static const struct {
		const char *name;
		int percent;
	} names[] = {
		{ "normal", 100 }, { "ultra-condensed", 50 },
		{ "extra-condensed", 62 }, { "condensed", 75 },
		{ "semi-condensed", 87 }, { "semi-expanded", 112 },
		{ "expanded", 125 }, { "extra-expanded", 150 },
		{ "ultra-expanded", 200 }, { "auto", 100 }
	};
	int widths[2] = { 100, 100 }, n;
	size_t i;

	/* [ PERCENTAGE | IDENT ]{1,2} */
	for (n = 0; n < 2; n++) {
		const css_token *token;

		consumeWhitespace(vector, ctx);
		token = parserutils_vector_peek(vector, *ctx);
		if (token == NULL)
			break;
		if (token->type == CSS_TOKEN_PERCENTAGE) {
			size_t consumed = 0;
			css_fixed num = css__number_from_lwc_string(token->idata,
					false, &consumed);

			if (num < 0 || num > INTTOFIX(1000))
				break;
			widths[n] = FIXTOINT(num);
		} else if (token->type == CSS_TOKEN_IDENT) {
			for (i = 0; i < sizeof(names) / sizeof(*names); i++)
				if (is_format(token->idata, names[i].name))
					break;
			if (i == sizeof(names) / sizeof(*names))
				break;
			widths[n] = names[i].percent;
		} else {
			break;
		}
		parserutils_vector_iterate(vector, ctx);
	}
	if (n == 0)
		return CSS_INVALID;
	if (n == 1)
		widths[1] = widths[0];
	font_face->stretch_min = least(widths[0], widths[1]);
	font_face->stretch_max = most(widths[0], widths[1]);
	return CSS_OK;
}

/** Read hexadecimal digits, and after them '?', which stand for any */
static bool read_hex(const char **at, const char *end, uint32_t *first,
		uint32_t *last)
{
	const char *start = *at;
	bool any = false;

	*first = *last = 0;
	for (; *at < end && *at - start < 6; (*at)++) {
		const char c = **at;
		uint32_t digit;

		if (c == '?')
			any = true;
		else if (any)
			return false;
		if (c >= '0' && c <= '9')
			digit = c - '0';
		else if ((c | 0x20) >= 'a' && (c | 0x20) <= 'f')
			digit = (c | 0x20) - 'a' + 10;
		else if (c == '?')
			digit = 0;
		else
			break;
		*first = *first << 4 | digit;
		*last = *last << 4 | (c == '?' ? 15 : digit);
	}
	return *at > start;
}

static css_error font_face_parse_unicode_range(css_language *c,
		const parserutils_vector *vector, int32_t *ctx,
		css_font_face *font_face)
{
	css_unicode_range *ranges = NULL;
	const css_token *token;
	uint32_t count = 0;

	/* UNICODE-RANGE [ ',' UNICODE-RANGE ]* */
	do {
		const char *at, *end;
		css_unicode_range r, *more;
		uint32_t ignored;

		consumeWhitespace(vector, ctx);
		token = parserutils_vector_iterate(vector, ctx);
		if (token == NULL || token->type != CSS_TOKEN_UNICODE_RANGE)
			goto invalid;
		at = lwc_string_data(token->idata);	/* without U+ */
		end = lwc_string_data(token->idata) +
				lwc_string_length(token->idata);
		if (read_hex(&at, end, &r.first, &r.last) == false)
			goto invalid;
		if (at < end && *at == '-') {
			at++;
			if (r.first != r.last || read_hex(&at, end, &r.last,
					&ignored) == false ||
					ignored != r.last)
				goto invalid;
		}
		if (at != end || r.first > r.last || r.last > 0x10ffff)
			goto invalid;
		more = realloc(ranges, (count + 1) * sizeof(*ranges));
		if (more == NULL) {
			free(ranges);
			return CSS_NOMEM;
		}
		ranges = more;
		ranges[count++] = r;
		consumeWhitespace(vector, ctx);
		token = parserutils_vector_iterate(vector, ctx);
	} while (token != NULL && tokenIsChar(token, ','));
	if (token != NULL)
		goto invalid;

	free(font_face->ranges);
	font_face->ranges = ranges;
	font_face->n_ranges = count;
	return CSS_OK;

invalid:
	free(ranges);
	return CSS_INVALID;
}

/**
 * Parse a descriptor in an @font-face rule
 *
 * \param c           Parsing context
 * \param descriptor  Token for this descriptor
 * \param vector      Vector of tokens to process
 * \param ctx	      Pointer to vector iteration context
 * \param rule	      Rule to process descriptor into
 * \return CSS_OK on success,
 *         CSS_BADPARM on bad parameters,
 *         CSS_INVALID on invalid syntax,
 *         CSS_NOMEM on memory exhaustion
 */
css_error css__parse_font_descriptor(css_language *c,
		const css_token *descriptor, const parserutils_vector *vector,
		int32_t *ctx, css_rule_font_face *rule)
{
	css_font_face *font_face = rule->font_face;
	css_error error;
	bool match;

	if (font_face == NULL) {
		error = css__font_face_create(&font_face);
		if (error != CSS_OK) {
			return error;
		}

		rule->font_face = font_face;
	}

	if (lwc_string_caseless_isequal(descriptor->idata,
			c->strings[FONT_FAMILY], &match) == lwc_error_ok &&
			match) {
		return font_face_parse_font_family(c, vector, ctx, font_face);
	} else if (lwc_string_caseless_isequal(descriptor->idata,
			c->strings[SRC], &match) == lwc_error_ok && match) {
		return font_face_parse_src(c, vector, ctx, font_face);
	} else if (lwc_string_caseless_isequal(descriptor->idata,
			c->strings[FONT_STYLE], &match) == lwc_error_ok &&
			match) {
		return font_face_parse_font_style(c, vector, ctx, font_face);
	} else if (lwc_string_caseless_isequal(descriptor->idata,
			c->strings[FONT_WEIGHT], &match) == lwc_error_ok &&
			match) {
		return font_face_parse_font_weight(c, vector, ctx, font_face);
	} else if (is_format(descriptor->idata, "font-stretch") ||
			is_format(descriptor->idata, "font-width")) {
		return font_face_parse_font_stretch(c, vector, ctx, font_face);
	} else if (is_format(descriptor->idata, "unicode-range")) {
		return font_face_parse_unicode_range(c, vector, ctx, font_face);
	}

	return CSS_INVALID;
}

