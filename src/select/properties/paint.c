/*
 * This file is part of LibCSS
 * Licensed under the MIT License,
 *		  http://www.opensource.org/licenses/mit-license.php
 * Copyright 2026 Senfoni Authors
 */

/** \file fill and stroke (SVG 2, 13.2), but for paint servers */

#include "bytecode/bytecode.h"
#include "bytecode/opcodes.h"
#include "select/propset.h"
#include "select/propget.h"
#include "utils/utils.h"

#include "select/properties/properties.h"
#include "select/properties/helpers.h"

static css_error cascade(uint32_t opv, css_style *style,
		css_select_state *state,
		css_error (*set)(css_computed_style *, uint8_t, css_color))
{
	uint8_t type = CSS_PAINT_INHERIT;
	css_color color = 0;

	if (hasFlagValue(opv) == false) {
		switch (getValue(opv)) {
		case PAINT_TRANSPARENT:
			type = CSS_PAINT_COLOR;
			break;
		case PAINT_CURRENT_COLOR:
			type = CSS_PAINT_CURRENT_COLOR;
			break;
		case PAINT_NONE:
			type = CSS_PAINT_NONE;
			break;
		case PAINT_SET:
			type = CSS_PAINT_COLOR;
			color = *((css_color *) style->bytecode);
			advance_bytecode(style, sizeof(color));
			break;
		}
	}
	if (css__outranks_existing(getOpcode(opv), isImportant(opv), state,
			getFlagValue(opv)))
		return set(state->computed, type, color);
	return CSS_OK;
}

#define PAINT(name, initial, initial_color) \
	css_error css__cascade_##name(uint32_t opv, css_style *style, \
			css_select_state *state) \
	{ \
		return cascade(opv, style, state, set_##name); \
	} \
	\
	css_error css__set_##name##_from_hint(const css_hint *hint, \
			css_computed_style *style) \
	{ \
		return set_##name(style, hint->status, hint->data.color); \
	} \
	\
	css_error css__initial_##name(css_select_state *state) \
	{ \
		return set_##name(state->computed, initial, initial_color); \
	} \
	\
	css_error css__copy_##name(const css_computed_style *from, \
			css_computed_style *to) \
	{ \
		css_color color = 0; \
		uint8_t type = get_##name(from, &color); \
	\
		return from == to ? CSS_OK : set_##name(to, type, color); \
	} \
	\
	css_error css__compose_##name(const css_computed_style *parent, \
			const css_computed_style *child, \
			css_computed_style *result) \
	{ \
		css_color color = 0; \
	\
		return css__copy_##name(get_##name(child, &color) == \
				CSS_PAINT_INHERIT ? parent : child, result); \
	}

PAINT(fill, CSS_PAINT_COLOR, 0xff000000)
PAINT(stroke, CSS_PAINT_NONE, 0)
