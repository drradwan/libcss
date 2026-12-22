/*
 * This file is part of LibCSS.
 * Licensed under the MIT License,
 *                http://www.opensource.org/licenses/mit-license.php
 */

/**
 * \file
 * Reading the values of the grid properties
 */

#include <string.h>

#include "bytecode/bytecode.h"
#include "select/calc.h"
#include "select/computed.h"
#include "select/grid.h"
#include "select/helpers.h"
#include "select/unit.h"

/* ── Tracks ────────────────────────────────────────────────────────────── */

/* Documented in grid.h */
size_t css__grid_read_size(const uint32_t *words, size_t at,
		css_grid_size *size)
{
	size->type = words[at++];
	size->value = 0;
	size->unit = CSS_UNIT_PX;
	size->calc = NULL;
	switch (size->type) {
	case CSS_GRID_SIZE_LENGTH:
		size->value = (css_fixed) words[at++];
		size->unit = css__to_css_unit(words[at++]);
		break;
	case CSS_GRID_SIZE_FR:
	case CSS_GRID_SIZE_NUMBER:
		size->value = (css_fixed) words[at++];
		break;
	case CSS_GRID_SIZE_CALC:
		size->calc = &words[at + 1];
		at += 1 + words[at];
		break;
	default:
		break;
	}
	return at;
}

/* Exported function documented in libcss/computed.h */
bool css_grid_next(lwc_string *list, size_t *pos, css_grid_entry *entry)
{
	/* Alignment note: lwc string data is always very well aligned */
	const uint32_t *words = (const uint32_t *) (const void *)
			lwc_string_data(list);
	size_t at = *pos;

	if (at >= lwc_string_length(list) / sizeof(*words))
		return false;

	memset(entry, 0, sizeof(*entry));
	switch (words[at++]) {
	case GRID_TRACK:
		entry->type = CSS_GRID_TRACK;
		at = css__grid_read_size(words, at, &entry->min);
		at = css__grid_read_size(words, at, &entry->max);
		break;
	case GRID_FIT_CONTENT:
		entry->type = CSS_GRID_FIT_CONTENT;
		entry->min.type = CSS_GRID_SIZE_AUTO;
		at = css__grid_read_size(words, at, &entry->max);
		break;
	case GRID_NAME:
		entry->type = CSS_GRID_LINE_NAME;
		entry->name_len = words[at++];
		entry->name = (const char *) &words[at];
		at += (entry->name_len + 3) / 4;
		break;
	case GRID_FILL:
		entry->type = CSS_GRID_REPEAT_FILL;
		break;
	case GRID_FIT:
		entry->type = CSS_GRID_REPEAT_FIT;
		break;
	default:
		entry->type = CSS_GRID_REPEAT_END;
		break;
	}
	*pos = at;
	return true;
}

/* Exported function documented in libcss/computed.h */
css_error css_grid_size_px(const css_computed_style *style,
		const css_unit_ctx *unit_ctx, int available,
		const css_grid_size *size, css_fixed *px)
{
	css_unit unit;
	css_error error;

	if (size->type == CSS_GRID_SIZE_CALC) {
		error = css__calculate(style->calc, unit_ctx, available,
				size->calc, style, &unit, px);
		if (error == CSS_OK)
			*px = css_unit_css2device_px(*px, unit_ctx->device_dpi);
		return error;
	}
	if (size->type != CSS_GRID_SIZE_LENGTH)
		return CSS_INVALID;
	if (size->unit == CSS_UNIT_PCT) {
		if (available < 0)
			return CSS_INVALID;
		int64_t of = (int64_t) size->value * available / 100;

		*px = of > INT32_MAX ? INT32_MAX : of < INT32_MIN ? INT32_MIN :
				(css_fixed) of;
		return CSS_OK;
	}
	*px = css_unit_len2device_px(style, unit_ctx, size->value, size->unit);
	return CSS_OK;
}

/* Documented in grid.h */
void css__grid_size_text(textbuf *b, const css_computed_style *style,
		const css_grid_size *size, const css_unit_ctx *unit_ctx)
{
	css_fixed value = size->value;
	css_unit unit = size->unit;

	switch (size->type) {
	case CSS_GRID_SIZE_LENGTH:
		if (unit_ctx != NULL && unit != CSS_UNIT_PCT &&
				unit < CSS_UNIT_DEG) {
			value = css_unit_len2css_px(style, unit_ctx, value,
					unit);
			unit = CSS_UNIT_PX;
		}
		css__text_length(b, value, unit);
		break;
	case CSS_GRID_SIZE_CALC:
		css__calc_text(b, style, size->calc, unit_ctx);
		break;
	case CSS_GRID_SIZE_FR:
		css__text_number(b, value);
		css__text_str(b, "fr");
		break;
	case CSS_GRID_SIZE_NUMBER:
		css__text_number(b, value);
		break;
	case CSS_GRID_SIZE_AUTO:
		css__text_str(b, "auto");
		break;
	case CSS_GRID_SIZE_MIN_CONTENT:
		css__text_str(b, "min-content");
		break;
	case CSS_GRID_SIZE_MAX_CONTENT:
		css__text_str(b, "max-content");
		break;
	}
}

static bool is_same_size(const css_grid_size *a, const css_grid_size *b)
{
	if (a->type != b->type || a->value != b->value || a->unit != b->unit)
		return false;
	/* The number of words stands before them */
	return a->calc == NULL || (a->calc[-1] == b->calc[-1] &&
			memcmp(a->calc, b->calc,
					a->calc[-1] * sizeof(*a->calc)) == 0);
}

/* Documented in grid.h */
void css__grid_text(textbuf *b, const css_computed_style *style,
		lwc_string *tracks, const css_unit_ctx *unit_ctx)
{
	css_grid_entry entry;
	bool names = false, space = false;
	size_t pos = 0;

	while (css_grid_next(tracks, &pos, &entry)) {
		if (names && entry.type != CSS_GRID_LINE_NAME) {
			css__text_str(b, "]");
			names = false;
		}
		if (entry.type == CSS_GRID_REPEAT_END) {
			css__text_str(b, ")");
			space = true;
			continue;
		}
		if (space)
			css__text_str(b, " ");
		space = true;
		switch (entry.type) {
		case CSS_GRID_LINE_NAME:
			if (names == false)
				css__text_str(b, "[");
			names = true;
			css__text_ident(b, entry.name, entry.name_len);
			break;
		case CSS_GRID_REPEAT_FILL:
			css__text_str(b, "repeat(auto-fill, ");
			space = false;
			break;
		case CSS_GRID_REPEAT_FIT:
			css__text_str(b, "repeat(auto-fit, ");
			space = false;
			break;
		case CSS_GRID_FIT_CONTENT:
			css__text_str(b, "fit-content(");
			css__grid_size_text(b, style, &entry.max, unit_ctx);
			css__text_str(b, ")");
			break;
		default:
			if (is_same_size(&entry.min, &entry.max) ||
					(entry.min.type == CSS_GRID_SIZE_AUTO &&
					entry.max.type == CSS_GRID_SIZE_FR)) {
				css__grid_size_text(b, style, &entry.max, unit_ctx);
				break;
			}
			css__text_str(b, "minmax(");
			css__grid_size_text(b, style, &entry.min, unit_ctx);
			css__text_str(b, ", ");
			css__grid_size_text(b, style, &entry.max, unit_ctx);
			css__text_str(b, ")");
			break;
		}
	}
	if (names)
		css__text_str(b, "]");
}

/* ── Areas ─────────────────────────────────────────────────────────────── */

/* Documented in grid.h */
const char *css__grid_cell(const char *areas, size_t areas_len, size_t *pos,
		size_t *len, unsigned int *row, unsigned int *column)
{
	const char *cell = areas + *pos;
	size_t i = *pos;

	if (i >= areas_len)
		return NULL;
	if (i == 0) {
		*row = *column = 0;
	} else if (areas[i - 1] == '\n') {
		(*row)++;
		*column = 0;
	} else {
		(*column)++;
	}
	while (i < areas_len && areas[i] != ' ' && areas[i] != '\n')
		i++;
	*len = areas + i - cell;
	*pos = i + 1;
	return cell;
}

/* Exported function documented in libcss/computed.h */
bool css_grid_find_area(const char *areas, size_t areas_len, const char *name,
		size_t name_len, css_grid_area *area)
{
	unsigned int row = 0, column = 0;
	size_t pos = 0, len;
	const char *cell;
	bool found = false;

	while ((cell = css__grid_cell(areas, areas_len, &pos, &len, &row,
			&column)) != NULL) {
		if (name != NULL && (len != name_len ||
				memcmp(cell, name, len) != 0))
			continue;
		if (found == false) {
			area->row_start = row;
			area->column_start = column;
			area->row_end = row + 1;
			area->column_end = column + 1;
			found = true;
		}
		if (area->row_end < row + 1)
			area->row_end = row + 1;
		if (area->column_end < column + 1)
			area->column_end = column + 1;
	}
	return found;
}
