/*
 * This file is part of LibCSS
 * Licensed under the MIT License,
 *		  http://www.opensource.org/licenses/mit-license.php
 */

/**
 * \file
 * Selecting the grid properties, whose values are strings
 */

#include "bytecode/bytecode.h"
#include "bytecode/opcodes.h"
#include "select/propset.h"
#include "select/propget.h"
#include "utils/utils.h"

#include "select/properties/properties.h"
#include "select/properties/helpers.h"

static css_error cascade(uint32_t opv, css_style *style,
		css_select_state *state,
		css_error (*set)(css_computed_style *, uint8_t, lwc_string *))
{
	uint8_t type = CSS_GRID_INHERIT;
	lwc_string *value = NULL;

	if (hasFlagValue(opv) == false) {
		type = CSS_GRID_INITIAL;
		if (getValue(opv) == GRID_SET) {
			type = CSS_GRID_SET;
			css__stylesheet_string_get(style->sheet,
					*((css_code_t *) style->bytecode),
					&value);
			advance_bytecode(style, sizeof(css_code_t));
		}
	}
	if (css__outranks_existing(getOpcode(opv), isImportant(opv), state,
			getFlagValue(opv)))
		return set(state->computed, type, value);
	return CSS_OK;
}

#define STRING_PROPERTY(name) \
	css_error css__cascade_##name(uint32_t opv, css_style *style, \
			css_select_state *state) \
	{ \
		return cascade(opv, style, state, set_##name); \
	} \
	\
	css_error css__set_##name##_from_hint(const css_hint *hint, \
			css_computed_style *style) \
	{ \
		css_error error = set_##name(style, hint->status, \
				hint->data.string); \
	\
		lwc_string_unref(hint->data.string); \
		return error; \
	} \
	\
	css_error css__initial_##name(css_select_state *state) \
	{ \
		return set_##name(state->computed, CSS_GRID_INITIAL, NULL); \
	} \
	\
	css_error css__copy_##name(const css_computed_style *from, \
			css_computed_style *to) \
	{ \
		lwc_string *value = NULL; \
		uint8_t type = get_##name(from, &value); \
	\
		return from == to ? CSS_OK : set_##name(to, type, value); \
	} \
	\
	css_error css__compose_##name(const css_computed_style *parent, \
			const css_computed_style *child, \
			css_computed_style *result) \
	{ \
		lwc_string *value = NULL; \
	\
		return css__copy_##name(get_##name(child, &value) == \
				CSS_GRID_INHERIT ? parent : child, result); \
	}

STRING_PROPERTY(grid_template_columns)
STRING_PROPERTY(grid_template_rows)
STRING_PROPERTY(grid_template_areas)
STRING_PROPERTY(grid_auto_columns)
STRING_PROPERTY(grid_auto_rows)
STRING_PROPERTY(grid_row_start)
STRING_PROPERTY(grid_row_end)
STRING_PROPERTY(grid_column_start)
STRING_PROPERTY(grid_column_end)
/* kept the same way */
STRING_PROPERTY(container_name)
STRING_PROPERTY(transform)
STRING_PROPERTY(transform_origin)
STRING_PROPERTY(border_top_left_radius)
STRING_PROPERTY(border_top_right_radius)
STRING_PROPERTY(border_bottom_right_radius)
STRING_PROPERTY(border_bottom_left_radius)
STRING_PROPERTY(box_shadow)

css_error css__cascade_grid_auto_flow(uint32_t opv, css_style *style,
		css_select_state *state)
{
	uint8_t value = CSS_GRID_AUTO_FLOW_INHERIT;

	UNUSED(style);

	if (hasFlagValue(opv) == false)
		value = CSS_GRID_AUTO_FLOW_ROW + getValue(opv);
	if (css__outranks_existing(getOpcode(opv), isImportant(opv), state,
			getFlagValue(opv)))
		return set_grid_auto_flow(state->computed, value);
	return CSS_OK;
}

css_error css__set_grid_auto_flow_from_hint(const css_hint *hint,
		css_computed_style *style)
{
	return set_grid_auto_flow(style, hint->status);
}

css_error css__initial_grid_auto_flow(css_select_state *state)
{
	return set_grid_auto_flow(state->computed, CSS_GRID_AUTO_FLOW_ROW);
}

css_error css__copy_grid_auto_flow(const css_computed_style *from,
		css_computed_style *to)
{
	if (from == to)
		return CSS_OK;
	return set_grid_auto_flow(to, get_grid_auto_flow(from));
}

css_error css__compose_grid_auto_flow(const css_computed_style *parent,
		const css_computed_style *child, css_computed_style *result)
{
	return css__copy_grid_auto_flow(get_grid_auto_flow(child) ==
			CSS_GRID_AUTO_FLOW_INHERIT ? parent : child, result);
}
