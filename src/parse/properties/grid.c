/*
 * This file is part of LibCSS.
 * Licensed under the MIT License,
 *                http://www.opensource.org/licenses/mit-license.php
 */

/**
 * \file
 * The properties of CSS Grid Layout 1
 *
 * Their values are kept as interned strings: lists of tracks in the form
 * select/grid.h describes, areas with a line of text for each row, and the
 * lines of an item as "[span] [number] [name]".
 */

#include <assert.h>
#include <stdio.h>
#include <string.h>
#include <strings.h>

#include "bytecode/bytecode.h"
#include "bytecode/opcodes.h"
#include "parse/properties/properties.h"
#include "parse/properties/utils.h"
#include "select/grid.h"
#include "utils/parserutilserror.h"

/** Safety limit: what a list of tracks may take, so that repeat() of a hostile
 * page cannot fill the memory */
#define MAX_LIST_BYTES (64 * 1024)

static bool is_word(const css_token *token, css_token_type type,
		const char *word)
{
	return token != NULL && token->type == type &&
			lwc_string_length(token->idata) == strlen(word) &&
			strncasecmp(lwc_string_data(token->idata), word,
					strlen(word)) == 0;
}

static bool is_ident(const css_token *token, const char *word)
{
	return is_word(token, CSS_TOKEN_IDENT, word);
}

/** Take a token if it is this character, and the space behind it */
static bool take_char(const parserutils_vector *vector, int32_t *ctx, char c)
{
	const css_token *token = parserutils_vector_peek(vector, *ctx);

	if (token == NULL || tokenIsChar(token, c) == false)
		return false;
	parserutils_vector_iterate(vector, ctx);
	consumeWhitespace(vector, ctx);
	return true;
}

/** Whether the value, or its part before a slash, ends here */
static bool at_end(const parserutils_vector *vector, int32_t ctx)
{
	const css_token *token = parserutils_vector_peek(vector, ctx);

	return token == NULL || tokenIsChar(token, '/') ||
			tokenIsChar(token, '!');
}

static css_error add_bytes(parserutils_buffer *list, const void *data,
		size_t len)
{
	if (list->length + len > MAX_LIST_BYTES)
		return CSS_INVALID;
	return css_error_from_parserutils_error(parserutils_buffer_append(list,
			data, len));
}

static css_error add_word(parserutils_buffer *list, uint32_t word)
{
	return add_bytes(list, &word, sizeof(word));
}

/** Put a value in the bytecode: its string, which is given away, or the
 * initial one for NULL */
static css_error add_value(css_style *result, enum css_properties_e property,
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

static css_error add_buffer(css_style *result, enum css_properties_e property,
		const parserutils_buffer *value)
{
	lwc_string *string = NULL;

	if (value->length > 0 && lwc_intern_string((const char *) value->data,
			value->length, &string) != lwc_error_ok)
		return CSS_NOMEM;
	return add_value(result, property, string);
}

/** Give all longhands "inherit" and the like, if that is the whole value */
static bool all_flags(css_language *c, const parserutils_vector *vector,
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

/* ── Tracks ────────────────────────────────────────────────────────────── */

/**
 * Parse a length, percentage, fr, calc(), auto, min-content or max-content
 *
 * \param is_length  Updated to whether it is a length or percentage, if not
 *                   NULL
 */
static css_error parse_size(css_language *c, const parserutils_vector *vector,
		int32_t *ctx, parserutils_buffer *list, bool *is_length,
		bool *is_fr)
{
	const css_token *token = parserutils_vector_peek(vector, *ctx);
	uint32_t words[3] = { CSS_GRID_SIZE_LENGTH, 0, 0 };
	size_t n = 1;
	css_error error;

	*is_length = *is_fr = false;
	if (token == NULL)
		return CSS_INVALID;

	if (is_word(token, CSS_TOKEN_FUNCTION, "calc")) {
		uint32_t count = 0;
		size_t at;

		parserutils_vector_iterate(vector, ctx);
		error = add_word(list, CSS_GRID_SIZE_CALC);
		if (error != CSS_OK)
			return error;
		at = list->length;
		error = add_word(list, count);
		if (error != CSS_OK)
			return error;
		error = css__parse_calc_words(c,
				CSS_PROP_GRID_TEMPLATE_COLUMNS, vector, ctx,
				list);
		if (error != CSS_OK)
			return error;
		count = (list->length - at) / sizeof(count) - 1;
		memcpy(list->data + at, &count, sizeof(count));
		consumeWhitespace(vector, ctx);
		*is_length = true;
		return list->length <= MAX_LIST_BYTES ? CSS_OK : CSS_INVALID;
	}

	if (token->type == CSS_TOKEN_IDENT) {
		if (is_ident(token, "auto"))
			words[0] = CSS_GRID_SIZE_AUTO;
		else if (is_ident(token, "min-content"))
			words[0] = CSS_GRID_SIZE_MIN_CONTENT;
		else if (is_ident(token, "max-content"))
			words[0] = CSS_GRID_SIZE_MAX_CONTENT;
		else
			return CSS_INVALID;
		parserutils_vector_iterate(vector, ctx);
	} else {
		css_fixed length = 0;
		uint32_t unit = 0;

		if (token->type == CSS_TOKEN_DIMENSION) {
			const char *data = lwc_string_data(token->idata);
			size_t used = 0;

			length = css__number_from_lwc_string(token->idata,
					false, &used);
			if (lwc_string_length(token->idata) == used + 2 &&
					strncasecmp(data + used, "fr", 2) ==
					0) {
				if (length < 0)
					return CSS_INVALID;
				words[0] = CSS_GRID_SIZE_FR;
				words[1] = length;
				n = 2;
				*is_fr = true;
				parserutils_vector_iterate(vector, ctx);
			}
		}
		if (*is_fr == false) {
			error = css__parse_unit_specifier(c, vector, ctx,
					UNIT_PX, &length, &unit);
			if (error != CSS_OK)
				return error;
			if ((unit & UNIT_MASK_GRID_TEMPLATE_COLUMNS) == 0 ||
					length < 0)
				return CSS_INVALID;
			words[1] = length;
			words[2] = unit;
			n = 3;
			*is_length = true;
		}
	}
	consumeWhitespace(vector, ctx);
	return add_bytes(list, words, n * sizeof(words[0]));
}

/** Parse the size of one track: a size, minmax() or fit-content()
 *
 * \param fixed  Updated to whether it has a length or percentage, as those of
 *               auto-fill need */
static css_error parse_track(css_language *c, const parserutils_vector *vector,
		int32_t *ctx, parserutils_buffer *list, bool *fixed)
{
	static const uint32_t automatic = CSS_GRID_SIZE_AUTO;
	const css_token *token = parserutils_vector_peek(vector, *ctx);
	bool is_length, is_fr, other_length;
	css_error error;

	if (is_word(token, CSS_TOKEN_FUNCTION, "minmax")) {
		parserutils_vector_iterate(vector, ctx);
		consumeWhitespace(vector, ctx);
		error = add_word(list, GRID_TRACK);
		if (error == CSS_OK)
			error = parse_size(c, vector, ctx, list, &is_length,
					&is_fr);
		if (error != CSS_OK)
			return error;
		if (is_fr || take_char(vector, ctx, ',') == false)
			return CSS_INVALID;
		error = parse_size(c, vector, ctx, list, &other_length,
				&is_fr);
		if (error != CSS_OK)
			return error;
		*fixed = is_length || other_length;
		return take_char(vector, ctx, ')') ? CSS_OK : CSS_INVALID;
	}

	if (is_word(token, CSS_TOKEN_FUNCTION, "fit-content")) {
		parserutils_vector_iterate(vector, ctx);
		consumeWhitespace(vector, ctx);
		error = add_word(list, GRID_FIT_CONTENT);
		if (error == CSS_OK)
			error = parse_size(c, vector, ctx, list, &is_length,
					&is_fr);
		if (error != CSS_OK)
			return error;
		*fixed = false;
		return is_length && take_char(vector, ctx, ')') ? CSS_OK :
				CSS_INVALID;
	}

	{
		size_t at, len;
		bool with_fr = token != NULL &&
				token->type == CSS_TOKEN_DIMENSION;

		/* 1fr is minmax(auto, 1fr), all others are both at once */
		error = add_word(list, GRID_TRACK);
		if (error != CSS_OK)
			return error;
		at = list->length;
		if (with_fr) {
			int32_t start = *ctx;

			error = add_bytes(list, &automatic, sizeof(automatic));
			if (error == CSS_OK)
				error = parse_size(c, vector, ctx, list,
						&is_length, &is_fr);
			if (error != CSS_OK)
				return error;
			*fixed = false;
			if (is_fr)
				return CSS_OK;
			parserutils_buffer_discard(list, at,
					list->length - at);
			*ctx = start;
		}
		error = parse_size(c, vector, ctx, list, &is_length, &is_fr);
		if (error != CSS_OK)
			return error;
		*fixed = is_length;
		len = list->length - at;
		if (list->length + len > MAX_LIST_BYTES)
			return CSS_INVALID;
		/* Appending may move what is appended */
		while (len > 0) {
			uint32_t word;

			memcpy(&word, list->data + at, sizeof(word));
			error = add_word(list, word);
			if (error != CSS_OK)
				return error;
			at += sizeof(word);
			len -= sizeof(word);
		}
	}
	return CSS_OK;
}

/** Parse names of a line, if there are some: [a b] */
static css_error parse_names(const parserutils_vector *vector, int32_t *ctx,
		parserutils_buffer *list)
{
	while (take_char(vector, ctx, '[')) {
		while (take_char(vector, ctx, ']') == false) {
			const css_token *token = parserutils_vector_iterate(
					vector, ctx);
			static const char zeros[4] = "";
			css_error error;
			size_t len;

			if (token == NULL || token->type != CSS_TOKEN_IDENT ||
					is_ident(token, "span") ||
					is_ident(token, "auto"))
				return CSS_INVALID;
			len = lwc_string_length(token->idata);
			error = add_word(list, GRID_NAME);
			if (error == CSS_OK)
				error = add_word(list, len);
			if (error == CSS_OK)
				error = add_bytes(list, lwc_string_data(
						token->idata), len);
			if (error == CSS_OK && len % 4 != 0)
				error = add_bytes(list, zeros, 4 - len % 4);
			if (error != CSS_OK)
				return error;
			consumeWhitespace(vector, ctx);
		}
	}
	return CSS_OK;
}

static css_error parse_repeat(css_language *c, const parserutils_vector *vector,
		int32_t *ctx, parserutils_buffer *list, bool *has_auto,
		bool *all_fixed)
{
	const css_token *token;
	css_error error = CSS_OK;
	int32_t times = 1;
	bool automatic = false, some = false;
	size_t at, len;

	parserutils_vector_iterate(vector, ctx);
	consumeWhitespace(vector, ctx);
	token = parserutils_vector_iterate(vector, ctx);
	if (is_ident(token, "auto-fill") || is_ident(token, "auto-fit")) {
		if (*has_auto)
			return CSS_INVALID;
		*has_auto = automatic = true;
		error = add_word(list, is_ident(token, "auto-fill") ?
				GRID_FILL : GRID_FIT);
		if (error != CSS_OK)
			return error;
	} else if (token != NULL && token->type == CSS_TOKEN_NUMBER) {
		size_t used = 0;

		times = FIXTOINT(css__number_from_lwc_string(token->idata,
				true, &used));
		if (used != lwc_string_length(token->idata) || times < 1)
			return CSS_INVALID;
	} else {
		return CSS_INVALID;
	}
	consumeWhitespace(vector, ctx);
	if (take_char(vector, ctx, ',') == false)
		return CSS_INVALID;

	at = list->length;
	while (true) {
		bool fixed;

		error = parse_names(vector, ctx, list);
		if (error != CSS_OK)
			return error;
		if (take_char(vector, ctx, ')'))
			break;
		error = parse_track(c, vector, ctx, list, &fixed);
		if (error != CSS_OK)
			return error;
		some = true;
		*all_fixed &= fixed;
	}
	if (some == false)
		return CSS_INVALID;
	if (automatic)
		return add_word(list, GRID_END);

	len = list->length - at;
	if (at + len * (uint64_t) times > MAX_LIST_BYTES)
		return CSS_INVALID;
	for (len *= times - 1; len > 0; len -= sizeof(uint32_t)) {
		uint32_t word;

		memcpy(&word, list->data + at, sizeof(word));
		error = add_word(list, word);
		if (error != CSS_OK)
			return error;
		at += sizeof(word);
	}
	return CSS_OK;
}

/**
 * Parse a list of tracks up to the end or a slash
 *
 * \param list   Empty afterwards for "none"
 * \param plain  Without names and repeat(), as in grid-auto-rows
 */
static css_error parse_tracks(css_language *c, const parserutils_vector *vector,
		int32_t *ctx, parserutils_buffer *list, bool plain)
{
	bool has_auto = false, all_fixed = true, some = false;
	css_error error;

	consumeWhitespace(vector, ctx);
	if (plain == false && is_ident(parserutils_vector_peek(vector, *ctx),
			"none")) {
		parserutils_vector_iterate(vector, ctx);
		consumeWhitespace(vector, ctx);
		return CSS_OK;
	}
	while (true) {
		bool fixed;

		if (plain == false) {
			error = parse_names(vector, ctx, list);
			if (error != CSS_OK)
				return error;
		}
		if (at_end(vector, *ctx))
			break;
		if (plain == false && is_word(parserutils_vector_peek(vector,
				*ctx), CSS_TOKEN_FUNCTION, "repeat")) {
			error = parse_repeat(c, vector, ctx, list, &has_auto,
					&all_fixed);
		} else {
			error = parse_track(c, vector, ctx, list, &fixed);
			if (error == CSS_OK)
				all_fixed &= fixed;
		}
		if (error != CSS_OK)
			return error;
		some = true;
	}
	return some && (has_auto == false || all_fixed) ? CSS_OK : CSS_INVALID;
}

static css_error parse_tracks_property(css_language *c,
		const parserutils_vector *vector, int32_t *ctx,
		css_style *result, enum css_properties_e property, bool plain)
{
	int32_t orig_ctx = *ctx;
	parserutils_buffer *list;
	css_error error;

	if (all_flags(c, vector, ctx, result, &property, 1, &error))
		return error;
	if (parserutils_buffer_create(&list) != PARSERUTILS_OK)
		return CSS_NOMEM;
	error = parse_tracks(c, vector, ctx, list, plain);
	if (error == CSS_OK)
		error = add_buffer(result, property, list);
	parserutils_buffer_destroy(list);
	if (error != CSS_OK)
		*ctx = orig_ctx;
	return error;
}

#define TRACKS(name, id, plain) \
	css_error css__parse_##name(css_language *c, \
			const parserutils_vector *vector, int32_t *ctx, \
			css_style *result) \
	{ \
		return parse_tracks_property(c, vector, ctx, result, \
				CSS_PROP_##id, plain); \
	}
TRACKS(grid_template_columns, GRID_TEMPLATE_COLUMNS, false)
TRACKS(grid_template_rows, GRID_TEMPLATE_ROWS, false)
TRACKS(grid_auto_columns, GRID_AUTO_COLUMNS, true)
TRACKS(grid_auto_rows, GRID_AUTO_ROWS, true)

/* ── Areas ─────────────────────────────────────────────────────────────── */

/** Add a row of cells to the areas, as "a b ." and a line feed
 *
 * \param columns  How many cells the rows before have, 0 for the first */
static css_error add_row(parserutils_buffer *areas, lwc_string *row,
		unsigned int *columns)
{
	const char *text = lwc_string_data(row);
	const char *end = text + lwc_string_length(row);
	unsigned int n = 0;
	css_error error;

	while (true) {
		const char *start;

		while (text < end && strchr(" \t\r\n\f", *text) != NULL)
			text++;
		if (text == end)
			break;
		start = text;
		if (*text == '.') {
			while (text < end && *text == '.')
				text++;
		} else {
			while (text < end && *text != '.' &&
					strchr(" \t\r\n\f", *text) == NULL)
				text++;
		}
		if (n > 0) {
			error = add_bytes(areas, " ", 1);
			if (error != CSS_OK)
				return error;
		}
		error = add_bytes(areas, start, *start == '.' ? 1 :
				(size_t) (text - start));
		if (error != CSS_OK)
			return error;
		n++;
	}
	if (n == 0 || (*columns != 0 && n != *columns))
		return CSS_INVALID;
	*columns = n;
	return add_bytes(areas, "\n", 1);
}

/** Whether every name covers a rectangle */
static bool are_rectangles(const parserutils_buffer *areas)
{
	const char *text = (const char *) areas->data;
	size_t pos = 0, len;
	unsigned int row, column;
	const char *cell;

	while ((cell = css__grid_cell(text, areas->length, &pos, &len, &row,
			&column)) != NULL) {
		css_grid_area area;
		const char *other;
		size_t from = 0, other_len;
		unsigned int r, col;

		if (*cell == '.' || css_grid_find_area(text, areas->length,
				cell, len, &area) == false)
			continue;
		/* Of each only once, at its first cell */
		if (row != area.row_start || column != area.column_start)
			continue;
		while ((other = css__grid_cell(text, areas->length, &from,
				&other_len, &r, &col)) != NULL) {
			bool same = other_len == len &&
					memcmp(other, cell, len) == 0;
			bool inside = r >= area.row_start &&
					r < area.row_end &&
					col >= area.column_start &&
					col < area.column_end;

			if (same != inside)
				return false;
		}
	}
	return true;
}

css_error css__parse_grid_template_areas(css_language *c,
		const parserutils_vector *vector, int32_t *ctx,
		css_style *result)
{
	static const enum css_properties_e property =
			CSS_PROP_GRID_TEMPLATE_AREAS;
	int32_t orig_ctx = *ctx;
	parserutils_buffer *areas;
	unsigned int columns = 0;
	css_error error = CSS_OK;

	if (all_flags(c, vector, ctx, result, &property, 1, &error))
		return error;
	if (parserutils_buffer_create(&areas) != PARSERUTILS_OK)
		return CSS_NOMEM;
	if (is_ident(parserutils_vector_peek(vector, *ctx), "none")) {
		parserutils_vector_iterate(vector, ctx);
	} else {
		do {
			const css_token *token = parserutils_vector_iterate(
					vector, ctx);

			if (token == NULL || token->type != CSS_TOKEN_STRING)
				error = CSS_INVALID;
			else
				error = add_row(areas, token->idata, &columns);
			consumeWhitespace(vector, ctx);
		} while (error == CSS_OK && at_end(vector, *ctx) == false);
		if (error == CSS_OK && are_rectangles(areas) == false)
			error = CSS_INVALID;
	}
	if (error == CSS_OK)
		error = add_buffer(result, property, areas);
	parserutils_buffer_destroy(areas);
	if (error != CSS_OK)
		*ctx = orig_ctx;
	return error;
}

/* ── Places of items ───────────────────────────────────────────────────── */

/**
 * Parse auto, or [span] with a number and a name
 *
 * \param line  Updated to the text of it with a reference, NULL for auto
 * \param name  Updated to whether it is only a name
 */
static css_error parse_line(const parserutils_vector *vector, int32_t *ctx,
		lwc_string **line, bool *name)
{
	const css_token *ident = NULL;
	bool span = false, number = false;
	int32_t n = 0;
	char text[128];
	int len = 0;

	*line = NULL;
	*name = false;
	consumeWhitespace(vector, ctx);
	if (is_ident(parserutils_vector_peek(vector, *ctx), "auto")) {
		parserutils_vector_iterate(vector, ctx);
		consumeWhitespace(vector, ctx);
		return CSS_OK;
	}
	while (at_end(vector, *ctx) == false) {
		const css_token *token = parserutils_vector_iterate(vector,
				ctx);

		if (is_ident(token, "span") && span == false) {
			span = true;
		} else if (token->type == CSS_TOKEN_IDENT && ident == NULL &&
				is_ident(token, "auto") == false) {
			ident = token;
		} else if (token->type == CSS_TOKEN_NUMBER &&
				number == false) {
			size_t used = 0;

			n = FIXTOINT(css__number_from_lwc_string(token->idata,
					true, &used));
			if (used != lwc_string_length(token->idata) || n == 0)
				return CSS_INVALID;
			number = true;
		} else {
			return CSS_INVALID;
		}
		consumeWhitespace(vector, ctx);
	}
	if ((number == false && ident == NULL) || (span && n < 0))
		return CSS_INVALID;

	if (span)
		len += snprintf(text, sizeof(text), "span ");
	if (number)
		len += snprintf(text + len, sizeof(text) - len, "%d%s",
				(int) n, ident != NULL ? " " : "");
	if (ident != NULL) {
		size_t ident_len = lwc_string_length(ident->idata);

		if (len + ident_len > sizeof(text))
			return CSS_INVALID;
		memcpy(text + len, lwc_string_data(ident->idata), ident_len);
		len += ident_len;
	}
	*name = span == false && number == false;
	return css_error_from_lwc_error(lwc_intern_string(text, len, line));
}

/**
 * Parse the places of an item, with slashes between them
 *
 * \param properties  The sides in the order of the value
 * \param n           1, 2 or 4 of them
 */
static css_error parse_lines(css_language *c, const parserutils_vector *vector,
		int32_t *ctx, css_style *result,
		const enum css_properties_e *properties, size_t n)
{
	int32_t orig_ctx = *ctx;
	lwc_string *lines[4] = { NULL, NULL, NULL, NULL };
	bool names[4] = { false, false, false, false };
	size_t i, given = 0;
	css_error error = CSS_OK;

	if (all_flags(c, vector, ctx, result, properties, n, &error))
		return error;
	do {
		error = parse_line(vector, ctx, &lines[given], &names[given]);
		given++;
	} while (error == CSS_OK && given < n && take_char(vector, ctx, '/'));

	/* One that is left out is that of the other side, if it is a name */
	for (i = given; i < n && error == CSS_OK; i++) {
		size_t from = i == 3 ? 1 : 0;

		if (names[from]) {
			names[i] = true;
			lines[i] = lwc_string_ref(lines[from]);
		}
	}
	for (i = 0; i < n; i++) {
		if (error == CSS_OK)
			error = add_value(result, properties[i], lines[i]);
		else if (lines[i] != NULL)
			lwc_string_unref(lines[i]);
	}
	if (error != CSS_OK)
		*ctx = orig_ctx;
	return error;
}

#define LINES(name, ...) \
	css_error css__parse_##name(css_language *c, \
			const parserutils_vector *vector, int32_t *ctx, \
			css_style *result) \
	{ \
		static const enum css_properties_e sides[] = { __VA_ARGS__ }; \
	\
		return parse_lines(c, vector, ctx, result, sides, \
				sizeof(sides) / sizeof(sides[0])); \
	}
LINES(grid_row_start, CSS_PROP_GRID_ROW_START)
LINES(grid_row_end, CSS_PROP_GRID_ROW_END)
LINES(grid_column_start, CSS_PROP_GRID_COLUMN_START)
LINES(grid_column_end, CSS_PROP_GRID_COLUMN_END)
LINES(grid_row, CSS_PROP_GRID_ROW_START, CSS_PROP_GRID_ROW_END)
LINES(grid_column, CSS_PROP_GRID_COLUMN_START, CSS_PROP_GRID_COLUMN_END)
LINES(grid_area, CSS_PROP_GRID_ROW_START, CSS_PROP_GRID_COLUMN_START,
		CSS_PROP_GRID_ROW_END, CSS_PROP_GRID_COLUMN_END)

/* ── The flow, and the shorthands of the container ─────────────────────── */

css_error css__parse_grid_auto_flow(css_language *c,
		const parserutils_vector *vector, int32_t *ctx,
		css_style *result)
{
	static const enum css_properties_e property = CSS_PROP_GRID_AUTO_FLOW;
	int32_t orig_ctx = *ctx;
	bool row = false, column = false, dense = false;
	css_error error;

	if (all_flags(c, vector, ctx, result, &property, 1, &error))
		return error;
	do {
		const css_token *token = parserutils_vector_iterate(vector,
				ctx);

		if (is_ident(token, "row") && row == false && column == false) {
			row = true;
		} else if (is_ident(token, "column") && row == false &&
				column == false) {
			column = true;
		} else if (is_ident(token, "dense") && dense == false) {
			dense = true;
		} else {
			*ctx = orig_ctx;
			return CSS_INVALID;
		}
		consumeWhitespace(vector, ctx);
	} while (at_end(vector, *ctx) == false);
	return css__stylesheet_style_appendOPV(result, property, 0,
			(column ? GRID_AUTO_FLOW_COLUMN : GRID_AUTO_FLOW_ROW) |
			(dense ? GRID_AUTO_FLOW_DENSE : 0));
}

struct container {
	parserutils_buffer *rows, *columns, *areas, *auto_rows, *auto_columns;
	uint16_t flow;
};

/** Parse the value of grid-template */
static css_error parse_template(css_language *c,
		const parserutils_vector *vector, int32_t *ctx,
		struct container *grid)
{
	const css_token *token;
	unsigned int columns = 0;
	int32_t i = *ctx;
	bool with_areas = false;
	css_error error;

	if (is_ident(parserutils_vector_peek(vector, *ctx), "none")) {
		int32_t next = *ctx;

		parserutils_vector_iterate(vector, &next);
		consumeWhitespace(vector, &next);
		token = parserutils_vector_peek(vector, next);
		if (token == NULL || tokenIsChar(token, '!')) {
			*ctx = next;
			return CSS_OK;
		}
	}
	while (at_end(vector, i) == false) {
		token = parserutils_vector_iterate(vector, &i);
		if (token->type == CSS_TOKEN_STRING)
			with_areas = true;
	}

	if (with_areas == false) {
		error = parse_tracks(c, vector, ctx, grid->rows, false);
		if (error != CSS_OK)
			return error;
		if (take_char(vector, ctx, '/') == false)
			return CSS_INVALID;
		return parse_tracks(c, vector, ctx, grid->columns, false);
	}

	while (at_end(vector, *ctx) == false) {
		static const uint32_t automatic[] = { GRID_TRACK,
				CSS_GRID_SIZE_AUTO, CSS_GRID_SIZE_AUTO };
		bool fixed;

		error = parse_names(vector, ctx, grid->rows);
		if (error != CSS_OK)
			return error;
		token = parserutils_vector_iterate(vector, ctx);
		if (token == NULL || token->type != CSS_TOKEN_STRING)
			return CSS_INVALID;
		error = add_row(grid->areas, token->idata, &columns);
		if (error != CSS_OK)
			return error;
		consumeWhitespace(vector, ctx);
		token = parserutils_vector_peek(vector, *ctx);
		if (at_end(vector, *ctx) || tokenIsChar(token, '[') ||
				token->type == CSS_TOKEN_STRING)
			error = add_bytes(grid->rows, automatic,
					sizeof(automatic));
		else
			error = parse_track(c, vector, ctx, grid->rows,
					&fixed);
		if (error == CSS_OK)
			error = parse_names(vector, ctx, grid->rows);
		if (error != CSS_OK)
			return error;
	}
	if (are_rectangles(grid->areas) == false)
		return CSS_INVALID;
	if (take_char(vector, ctx, '/'))
		return parse_tracks(c, vector, ctx, grid->columns, false);
	return CSS_OK;
}

/** Parse "auto-flow" and "dense" in either order, if they are there */
static bool take_flow(const parserutils_vector *vector, int32_t *ctx,
		bool *dense)
{
	int32_t i = *ctx;
	bool flow = false;

	*dense = false;
	while (true) {
		const css_token *token = parserutils_vector_peek(vector, i);

		if (is_ident(token, "auto-flow") && flow == false)
			flow = true;
		else if (is_ident(token, "dense") && *dense == false)
			*dense = true;
		else
			break;
		parserutils_vector_iterate(vector, &i);
		consumeWhitespace(vector, &i);
	}
	if (flow)
		*ctx = i;
	return flow;
}

static css_error parse_grid(css_language *c, const parserutils_vector *vector,
		int32_t *ctx, struct container *grid)
{
	int32_t slash = *ctx;
	bool dense;
	css_error error = CSS_OK;

	if (take_flow(vector, ctx, &dense)) {
		grid->flow = GRID_AUTO_FLOW_ROW |
				(dense ? GRID_AUTO_FLOW_DENSE : 0);
		if (at_end(vector, *ctx) == false)
			error = parse_tracks(c, vector, ctx, grid->auto_rows,
					true);
		if (error != CSS_OK)
			return error;
		if (take_char(vector, ctx, '/') == false)
			return CSS_INVALID;
		return parse_tracks(c, vector, ctx, grid->columns, false);
	}

	while (at_end(vector, slash) == false)
		parserutils_vector_iterate(vector, &slash);
	if (take_char(vector, &slash, '/') &&
			take_flow(vector, &slash, &dense)) {
		grid->flow = GRID_AUTO_FLOW_COLUMN |
				(dense ? GRID_AUTO_FLOW_DENSE : 0);
		error = parse_tracks(c, vector, ctx, grid->rows, false);
		if (error != CSS_OK)
			return error;
		*ctx = slash;
		if (at_end(vector, *ctx))
			return CSS_OK;
		return parse_tracks(c, vector, ctx, grid->auto_columns, true);
	}
	return parse_template(c, vector, ctx, grid);
}

static css_error parse_container(css_language *c,
		const parserutils_vector *vector, int32_t *ctx,
		css_style *result, bool whole)
{
	static const enum css_properties_e properties[] = {
		CSS_PROP_GRID_TEMPLATE_ROWS, CSS_PROP_GRID_TEMPLATE_COLUMNS,
		CSS_PROP_GRID_TEMPLATE_AREAS, CSS_PROP_GRID_AUTO_ROWS,
		CSS_PROP_GRID_AUTO_COLUMNS, CSS_PROP_GRID_AUTO_FLOW
	};
	parserutils_buffer *values[5] = { NULL, NULL, NULL, NULL, NULL };
	const size_t n = whole ? 5 : 3;
	struct container grid;
	int32_t orig_ctx = *ctx;
	css_error error = CSS_OK;
	size_t i;

	if (all_flags(c, vector, ctx, result, properties, whole ? 6 : 3,
			&error))
		return error;
	for (i = 0; i < 5; i++) {
		if (parserutils_buffer_create(&values[i]) != PARSERUTILS_OK)
			error = CSS_NOMEM;
	}
	if (error == CSS_OK) {
		grid.rows = values[0];
		grid.columns = values[1];
		grid.areas = values[2];
		grid.auto_rows = values[3];
		grid.auto_columns = values[4];
		grid.flow = GRID_AUTO_FLOW_ROW;
		error = whole ? parse_grid(c, vector, ctx, &grid) :
				parse_template(c, vector, ctx, &grid);
	}
	for (i = 0; i < n && error == CSS_OK; i++)
		error = add_buffer(result, properties[i], values[i]);
	if (error == CSS_OK && whole)
		error = css__stylesheet_style_appendOPV(result,
				CSS_PROP_GRID_AUTO_FLOW, 0, grid.flow);
	for (i = 0; i < 5; i++) {
		if (values[i] != NULL)
			parserutils_buffer_destroy(values[i]);
	}
	if (error != CSS_OK)
		*ctx = orig_ctx;
	return error;
}

css_error css__parse_grid(css_language *c,
		const parserutils_vector *vector, int32_t *ctx,
		css_style *result)
{
	return parse_container(c, vector, ctx, result, true);
}

css_error css__parse_grid_template(css_language *c,
		const parserutils_vector *vector, int32_t *ctx,
		css_style *result)
{
	return parse_container(c, vector, ctx, result, false);
}

/* ── place-content, place-items, place-self ────────────────────────────── */

typedef css_error (*parse_fn)(css_language *c,
		const parserutils_vector *vector, int32_t *ctx,
		css_style *result);

/** Parse a value for align-..., and one for justify-... if it differs */
static css_error parse_place(css_language *c, const parserutils_vector *vector,
		int32_t *ctx, css_style *result, parse_fn align,
		parse_fn justify)
{
	int32_t orig_ctx = *ctx, first = *ctx;
	css_error error = align(c, vector, ctx, result);

	if (error == CSS_OK) {
		consumeWhitespace(vector, ctx);
		if (at_end(vector, *ctx)) {
			int32_t end = *ctx;

			error = justify(c, vector, &first, result);
			*ctx = end;
		} else {
			error = justify(c, vector, ctx, result);
		}
	}
	if (error != CSS_OK)
		*ctx = orig_ctx;
	return error;
}

/**
 * Read the names of a container (Containment 3, 3.2): kept as one string
 */
static css_error parse_container_names(css_language *c,
		const parserutils_vector *vector, int32_t *ctx,
		css_style *result)
{
	static const char * const reserved[] = {
		"none", "and", "or", "not", "default"
	};
	parserutils_buffer *names;
	const css_token *token;
	css_error error = CSS_OK;
	lwc_string *all = NULL;
	bool none = false;
	uint32_t n = 0;

	if (parserutils_buffer_create(&names) != PARSERUTILS_OK)
		return CSS_NOMEM;
	while (error == CSS_OK && at_end(vector, *ctx) == false) {
		size_t i;

		token = parserutils_vector_iterate(vector, ctx);
		if (token->type != CSS_TOKEN_IDENT || none) {
			error = CSS_INVALID;
			break;
		}
		for (i = 0; i < N_ELEMENTS(reserved) && error == CSS_OK; i++) {
			if (strlen(reserved[i]) != lwc_string_length(
					token->idata) || strncasecmp(
					reserved[i], lwc_string_data(
					token->idata), strlen(reserved[i])))
				continue;
			if (i == 0 && n == 0)
				none = true;
			else
				error = CSS_INVALID;
		}
		if (error == CSS_OK && none == false) {
			if (n > 0)
				error = add_bytes(names, " ", 1);
			if (error == CSS_OK)
				error = add_bytes(names, lwc_string_data(
						token->idata),
						lwc_string_length(
						token->idata));
		}
		n++;
		consumeWhitespace(vector, ctx);
	}
	if (error == CSS_OK && n == 0)
		error = CSS_INVALID;
	if (error == CSS_OK && none == false && lwc_intern_string(
			(const char *) names->data, names->length, &all) !=
			lwc_error_ok)
		error = CSS_NOMEM;
	if (error == CSS_OK)
		error = add_value(result, CSS_PROP_CONTAINER_NAME, all);
	parserutils_buffer_destroy(names);
	return error;
}

/** A flag value for one or both of the container properties */
static bool container_flag(css_language *c, const parserutils_vector *vector,
		int32_t *ctx, css_style *result, bool both, css_error *error)
{
	const css_token *token = parserutils_vector_peek(vector, *ctx);
	enum flag_value flag = token != NULL ? get_css_flag_value(c, token) :
			FLAG_VALUE__NONE;

	if (flag == FLAG_VALUE__NONE)
		return false;
	parserutils_vector_iterate(vector, ctx);
	*error = css_stylesheet_style_flag_value(result, flag,
			CSS_PROP_CONTAINER_NAME);
	if (*error == CSS_OK && both)
		*error = css_stylesheet_style_flag_value(result, flag,
				CSS_PROP_CONTAINER_TYPE);
	return true;
}

css_error css__parse_container_name(css_language *c,
		const parserutils_vector *vector, int32_t *ctx,
		css_style *result)
{
	const int32_t start = *ctx;
	css_error error;

	if (container_flag(c, vector, ctx, result, false, &error) == false) {
		error = parse_container_names(c, vector, ctx, result);
		/* a "/" is the shorthand's */
		if (error == CSS_OK && tokenIsChar(parserutils_vector_peek(
				vector, *ctx), '/'))
			error = CSS_INVALID;
	}
	if (error != CSS_OK)
		*ctx = start;
	return error;
}

css_error css__parse_container(css_language *c,
		const parserutils_vector *vector, int32_t *ctx,
		css_style *result)
{
	const int32_t start = *ctx;
	css_error error;

	if (container_flag(c, vector, ctx, result, true, &error) == false) {
		error = parse_container_names(c, vector, ctx, result);
		if (error == CSS_OK && tokenIsChar(parserutils_vector_peek(
				vector, *ctx), '/')) {
			parserutils_vector_iterate(vector, ctx);
			consumeWhitespace(vector, ctx);
			error = css__parse_container_type(c, vector, ctx,
					result);
		} else if (error == CSS_OK) {
			error = css__stylesheet_style_appendOPV(result,
					CSS_PROP_CONTAINER_TYPE, 0,
					CONTAINER_TYPE_NORMAL);
		}
	}
	if (error != CSS_OK)
		*ctx = start;
	return error;
}

#define PLACE(name) \
	css_error css__parse_place_##name(css_language *c, \
			const parserutils_vector *vector, int32_t *ctx, \
			css_style *result) \
	{ \
		return parse_place(c, vector, ctx, result, \
				css__parse_align_##name, \
				css__parse_justify_##name); \
	}
PLACE(content)
PLACE(items)
PLACE(self)
