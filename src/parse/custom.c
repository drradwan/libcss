/*
 * This file is part of LibCSS.
 * Licensed under the MIT License,
 *                http://www.opensource.org/licenses/mit-license.php
 */

/**
 * \file
 * Parsing custom properties and var(), see custom.h
 */

#include <assert.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>

#include "parse/custom.h"
#include "parse/properties/properties.h"
#include "utils/utils.h"

static bool is_char(const css_stylesheet *sheet, css_code_t word, char c)
{
	lwc_string *s;

	if (CSS_WORD_TYPE(word) != CSS_TOKEN_CHAR)
		return false;
	s = css__word_string(sheet, word);
	return s != NULL && lwc_string_length(s) == 1 &&
			lwc_string_data(s)[0] == c;
}

static bool is_called(const lwc_string *s, const char *name)
{
	return s != NULL && lwc_string_length(s) == strlen(name) &&
			strncasecmp(lwc_string_data(s), name,
					strlen(name)) == 0;
}

/* documented in custom.h */
lwc_string *css__word_string(const css_stylesheet *sheet, css_code_t word)
{
	lwc_string *s = NULL;

	if (CSS_WORD_STRING(word) != 0)
		css__stylesheet_string_get((css_stylesheet *) sheet,
				CSS_WORD_STRING(word), &s);
	return s;
}

/* documented in custom.h */
bool css__is_var(const css_stylesheet *sheet, css_code_t word)
{
	return CSS_WORD_TYPE(word) == CSS_TOKEN_FUNCTION &&
			is_called(css__word_string(sheet, word), "var");
}

/* documented in custom.h */
bool css__read_var(const css_stylesheet *sheet, const css_code_t *words,
		uint32_t n, uint32_t at, css_var *var)
{
	uint32_t i = at + 1, depth = 1;

#define SKIP_BLANKS while (i < n && CSS_WORD_TYPE(words[i]) == CSS_TOKEN_S) i++
	SKIP_BLANKS;
	if (i == n || CSS_WORD_TYPE(words[i]) != CSS_TOKEN_IDENT)
		return false;
	var->name = css__word_string(sheet, words[i++]);
	if (css__is_custom_name(var->name) == false)
		return false;
	SKIP_BLANKS;
#undef SKIP_BLANKS
	var->has_fallback = i < n && is_char(sheet, words[i], ',');
	if (var->has_fallback)
		i++;
	else if (i == n || is_char(sheet, words[i], ')') == false)
		return false;
	var->fallback = i;
	for (; i < n; i++) {
		if (CSS_WORD_TYPE(words[i]) == CSS_TOKEN_FUNCTION ||
				is_char(sheet, words[i], '('))
			depth++;
		else if (is_char(sheet, words[i], ')') && --depth == 0)
			break;
	}
	var->end = i;
	return i < n;
}

/**
 * Add the tokens of a value to a style
 *
 * \param important  Updated with whether "!important" follows, which is left
 *                   out as are the blanks around the value
 * \return CSS_INVALID if there is something that no value can have
 */
static css_error add_tokens(css_language *c, const parserutils_vector *vector,
		int32_t ctx, css_style *style, bool *important)
{
	const css_token *token;
	const uint32_t start = style->used;
	size_t length;
	int32_t end, i, depth = 0;
	css_error error;

	parserutils_vector_get_length((parserutils_vector *) vector, &length);
	end = length;
	*important = false;

#define TRIM while (end > ctx && ((const css_token *) \
		parserutils_vector_peek(vector, end - 1))->type == \
		CSS_TOKEN_S) end--
	TRIM;
	token = end > ctx ? parserutils_vector_peek(vector, end - 1) : NULL;
	if (token != NULL && token->type == CSS_TOKEN_IDENT &&
			is_called(token->idata, "important")) {
		const int32_t before = end--;

		TRIM;
		if (end > ctx && tokenIsChar(parserutils_vector_peek(vector,
				end - 1), '!')) {
			*important = true;
			end--;
			TRIM;
		} else {
			end = before;
		}
	}
#undef TRIM

	for (i = ctx; i < end; i++) {
		uint32_t string = 0;

		token = parserutils_vector_peek(vector, i);
		if (tokenIsChar(token, '!') || tokenIsChar(token, ';') ||
				tokenIsChar(token, '{') ||
				tokenIsChar(token, '}') ||
				token->type == CSS_TOKEN_INVALID_STRING)
			return CSS_INVALID;
		if (token->type == CSS_TOKEN_FUNCTION ||
				tokenIsChar(token, '('))
			depth++;
		else if (tokenIsChar(token, ')'))
			depth--;
		if (depth > CSS_VAR_MAX_DEPTH)
			return CSS_INVALID;
		if (token->type == CSS_TOKEN_IDENT &&
				is_called(token->idata, "revert"))
			c->sheet->uses_revert = true;
		if (token->idata != NULL) {
			error = css__stylesheet_string_add(c->sheet,
					lwc_string_ref(token->idata), &string);
			if (error != CSS_OK)
				return error;
		}
		error = css__stylesheet_style_append(style,
				CSS_TOKEN_WORD(token->type, string));
		if (error != CSS_OK)
			return error;
	}

	for (length = start; length < style->used; length++) {
		css_var var;

		if (css__is_var(c->sheet, style->bytecode[length]) &&
				css__read_var(c->sheet, style->bytecode + start,
				style->used - start, length - start, &var) ==
				false)
			return CSS_INVALID;
	}
	return CSS_OK;
}

/** Finish the declaration that a style is, and give it to a rule */
static css_error finish(css_language *c, css_rule *rule, css_style *style,
		css_error error, bool important)
{
	if (error == CSS_OK) {
		if (important)
			style->bytecode[0] |= buildOPV(0, FLAG_IMPORTANT, 0);
		style->bytecode[1] = style->used - 2;
		error = css__stylesheet_rule_append_style(c->sheet, rule,
				style);
	}
	if (error != CSS_OK)
		css__stylesheet_style_destroy(style);
	return error;
}

/* documented in custom.h */
css_error css__parse_custom(css_language *c, lwc_string *name,
		const parserutils_vector *vector, int32_t ctx, css_rule *rule)
{
	bool important = false;
	css_style *style;
	uint32_t string;
	css_error error;

	error = css__stylesheet_string_add(c->sheet, lwc_string_ref(name),
			&string);
	if (error != CSS_OK)
		return error;
	error = css__stylesheet_style_create(c->sheet, &style);
	if (error != CSS_OK)
		return error;
	error = css__stylesheet_style_vappend(style, 3,
			buildOPV(CSS_OP_CUSTOM, 0, 0), 0, string);
	if (error == CSS_OK)
		error = add_tokens(c, vector, ctx, style, &important);
	return finish(c, rule, style, error, important);
}

/* documented in custom.h */
bool css__has_var(const parserutils_vector *vector, int32_t ctx)
{
	const css_token *token;

	while ((token = parserutils_vector_iterate(vector, &ctx)) != NULL) {
		if (token->type == CSS_TOKEN_FUNCTION &&
				is_called(token->idata, "var"))
			return true;
	}
	return false;
}

/**
 * Add the longhands of a property to a style, after their number
 *
 * The parser of the property itself says which these are: "inherit" sets each
 * of them, with one word of bytecode.
 */
static css_error add_longhands(css_language *c, int property, css_style *style)
{
	parserutils_vector *vector;
	css_token token;
	css_style *all;
	css_error error;
	int32_t ctx = 0;
	uint32_t i;

	if (parserutils_vector_create(sizeof(css_token), 1, &vector) !=
			PARSERUTILS_OK)
		return CSS_NOMEM;
	memset(&token, 0, sizeof(token));
	token.type = CSS_TOKEN_IDENT;
	token.idata = c->strings[INHERIT];
	if (parserutils_vector_append(vector, &token) != PARSERUTILS_OK) {
		parserutils_vector_destroy(vector);
		return CSS_NOMEM;
	}
	error = css__stylesheet_style_create(c->sheet, &all);
	if (error != CSS_OK) {
		parserutils_vector_destroy(vector);
		return error;
	}

	error = property_handlers[property - FIRST_PROP](c, vector, &ctx, all);
	if (error == CSS_OK)
		error = css__stylesheet_style_append(style, all->used);
	for (i = 0; i < all->used && error == CSS_OK; i++) {
		if (isInherit(all->bytecode[i]))
			error = css__stylesheet_style_append(style,
					getOpcode(all->bytecode[i]));
		else
			error = CSS_INVALID;
	}
	css__stylesheet_style_destroy(all);
	parserutils_vector_destroy(vector);
	return error;
}

/* documented in custom.h */
css_error css__parse_with_var(css_language *c, int property,
		const parserutils_vector *vector, int32_t ctx, css_rule *rule)
{
	bool important = false;
	css_style *style;
	css_error error;

	error = css__stylesheet_style_create(c->sheet, &style);
	if (error != CSS_OK)
		return error;
	error = css__stylesheet_style_vappend(style, 3,
			buildOPV(CSS_OP_VAR, 0, 0), 0, (css_code_t) property);
	if (error == CSS_OK)
		error = add_longhands(c, property, style);
	if (error == CSS_OK)
		error = add_tokens(c, vector, ctx, style, &important);
	return finish(c, rule, style, error, important);
}

/* documented in custom.h */
css_error css__parse_replaced(const css_stylesheet *from, uint32_t property,
		const parserutils_vector *vector, css_stylesheet *scratch,
		css_style **style)
{
	css_language c;
	css_error error;
	int32_t ctx = 0;

	memset(scratch, 0, sizeof(*scratch));
	scratch->url = from->url;
	scratch->level = from->level;
	scratch->propstrings = from->propstrings;
	scratch->quirks_allowed = from->quirks_allowed;
	scratch->inline_style = from->inline_style;
	scratch->resolve = from->resolve;
	scratch->resolve_pw = from->resolve_pw;
	scratch->color = from->color;
	scratch->color_pw = from->color_pw;
	scratch->font = from->font;
	scratch->font_pw = from->font_pw;

	memset(&c, 0, sizeof(c));
	c.sheet = scratch;
	c.strings = scratch->propstrings;
	c.state = HAD_RULE;

	*style = NULL;
	consumeWhitespace(vector, &ctx);
	if (parserutils_vector_peek(vector, ctx) == NULL)
		return CSS_INVALID;
	error = css__stylesheet_style_create(scratch, style);
	if (error != CSS_OK)
		return error;
	error = property_handlers[property - FIRST_PROP](&c, vector, &ctx,
			*style);
	if (error == CSS_OK) {
		consumeWhitespace(vector, &ctx);
		if (parserutils_vector_peek(vector, ctx) != NULL)
			error = CSS_INVALID;
	}
	if (error != CSS_OK) {
		css__stylesheet_style_destroy(*style);
		*style = NULL;
	}
	return error;
}

/* documented in custom.h */
void css__clear_scratch(css_stylesheet *scratch)
{
	uint32_t i;

	if (scratch->cached_style != NULL)
		css__stylesheet_style_destroy(scratch->cached_style);
	for (i = 0; i < scratch->string_vector_c; i++)
		lwc_string_unref(scratch->string_vector[i]);
	free(scratch->string_vector);
	free(scratch->string_slots);
}

/* ── Text ──────────────────────────────────────────────────────────────── */

/** Whether two tokens would be read as one, were nothing between them */
static bool would_join(css_token_type before, css_token_type type,
		const lwc_string *string)
{
	char c;

	if (before != CSS_TOKEN_IDENT && before != CSS_TOKEN_ATKEYWORD &&
			before != CSS_TOKEN_HASH && before != CSS_TOKEN_NUMBER &&
			before != CSS_TOKEN_DIMENSION)
		return false;
	if (type == CSS_TOKEN_URI)
		return true;
	if (type != CSS_TOKEN_IDENT && type != CSS_TOKEN_FUNCTION &&
			type != CSS_TOKEN_NUMBER && type !=
			CSS_TOKEN_PERCENTAGE && type != CSS_TOKEN_DIMENSION)
		return false;
	c = string != NULL && lwc_string_length(string) > 0 ?
			lwc_string_data(string)[0] : ' ';
	if (before == CSS_TOKEN_NUMBER && c == '-' && type != CSS_TOKEN_IDENT &&
			type != CSS_TOKEN_FUNCTION)
		return false;
	return c != '+' && c != '.' && c != ' ';
}

/* documented in custom.h */
void css__text_token(textbuf *b, css_token_type before, css_token_type type,
		lwc_string *string)
{
	static const char * const signs[] = {
		[CSS_TOKEN_CDO] = "<!--", [CSS_TOKEN_CDC] = "-->",
		[CSS_TOKEN_S] = " ", [CSS_TOKEN_INCLUDES] = "~=",
		[CSS_TOKEN_DASHMATCH] = "|=", [CSS_TOKEN_PREFIXMATCH] = "^=",
		[CSS_TOKEN_SUFFIXMATCH] = "$=",
		[CSS_TOKEN_SUBSTRINGMATCH] = "*=", [CSS_TOKEN_EOF] = NULL
	};

	if (would_join(before, type, string))
		css__text_str(b, "/**/");
	if (string == NULL) {
		if (signs[type] != NULL)
			css__text_str(b, signs[type]);
		return;
	}
	switch (type) {
	case CSS_TOKEN_IDENT:
		css__text_ident(b, lwc_string_data(string),
				lwc_string_length(string));
		return;
	case CSS_TOKEN_FUNCTION:
		css__text_ident(b, lwc_string_data(string),
				lwc_string_length(string));
		css__text_str(b, "(");
		return;
	case CSS_TOKEN_STRING:
		css__text_quoted(b, string);
		return;
	case CSS_TOKEN_URI:
		css__text_str(b, "url(");
		css__text_quoted(b, string);
		css__text_str(b, ")");
		return;
	case CSS_TOKEN_ATKEYWORD:
		css__text_str(b, "@");
		break;
	case CSS_TOKEN_HASH:
		css__text_str(b, "#");
		break;
	case CSS_TOKEN_UNICODE_RANGE:
		css__text_str(b, "U+");
		break;
	default:
		break;
	}
	css__text_add(b, lwc_string_data(string), lwc_string_length(string));
	if (type == CSS_TOKEN_PERCENTAGE)
		css__text_str(b, "%");
}

/* documented in custom.h */
void css__text_words(textbuf *b, const css_stylesheet *sheet,
		const css_code_t *words, uint32_t n)
{
	css_token_type before = CSS_TOKEN_EOF;
	uint32_t i;

	for (i = 0; i < n; i++) {
		css__text_token(b, before, CSS_WORD_TYPE(words[i]),
				css__word_string(sheet, words[i]));
		before = CSS_WORD_TYPE(words[i]);
	}
}
