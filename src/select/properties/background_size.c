/*
 * This file is part of LibCSS
 * Licensed under the MIT License,
 *		  http://www.opensource.org/licenses/mit-license.php
 */

#include "bytecode/bytecode.h"
#include "bytecode/opcodes.h"
#include "select/propset.h"
#include "select/propget.h"
#include "utils/utils.h"

#include "select/properties/properties.h"
#include "select/properties/helpers.h"

css_error css__cascade_background_size(uint32_t opv, css_style *style,
		css_select_state *state)
{
	uint16_t value = CSS_BACKGROUND_SIZE_INHERIT;
	css_fixed wlength = 0;
	css_fixed hlength = 0;
	uint32_t wunit = UNIT_PX;
	uint32_t hunit = UNIT_PX;

	if (hasFlagValue(opv) == false) {
		switch (getValue(opv)) {
		case BACKGROUND_SIZE_COVER:
			value = CSS_BACKGROUND_SIZE_COVER;
			break;
		case BACKGROUND_SIZE_CONTAIN:
			value = CSS_BACKGROUND_SIZE_CONTAIN;
			break;
		case BACKGROUND_SIZE_AUTO:
			value = CSS_BACKGROUND_SIZE_AUTO;
			break;
		case BACKGROUND_SIZE_SET:
			value = CSS_BACKGROUND_SIZE_SET;
			wlength = *((css_fixed *) style->bytecode);
			advance_bytecode(style, sizeof(wlength));
			wunit = *((uint32_t *) style->bytecode);
			advance_bytecode(style, sizeof(wunit));
			hlength = *((css_fixed *) style->bytecode);
			advance_bytecode(style, sizeof(hlength));
			hunit = *((uint32_t *) style->bytecode);
			advance_bytecode(style, sizeof(hunit));
			break;
		}
	}

	wunit = css__to_css_unit(wunit);
	hunit = css__to_css_unit(hunit);

	if (css__outranks_existing(getOpcode(opv), isImportant(opv), state,
			getFlagValue(opv))) {
		return set_background_size(state->computed, value,
				wlength, wunit, hlength, hunit);
	}

	return CSS_OK;
}

css_error css__set_background_size_from_hint(const css_hint *hint,
		css_computed_style *style)
{
	return set_background_size(style, hint->status,
		hint->data.position.h.value, hint->data.position.h.unit,
		hint->data.position.v.value, hint->data.position.v.unit);
}

css_error css__initial_background_size(css_select_state *state)
{
	return set_background_size(state->computed,
			CSS_BACKGROUND_SIZE_AUTO,
			0, CSS_UNIT_PX, 0, CSS_UNIT_PX);
}

css_error css__copy_background_size(
		const css_computed_style *from,
		css_computed_style *to)
{
	css_fixed wlength = 0, hlength = 0;
	css_unit wunit = CSS_UNIT_PX, hunit = CSS_UNIT_PX;
	uint8_t type = get_background_size(from, &wlength, &wunit,
			&hlength, &hunit);

	if (from == to) {
		return CSS_OK;
	}

	return set_background_size(to, type, wlength, wunit, hlength, hunit);
}

css_error css__compose_background_size(const css_computed_style *parent,
		const css_computed_style *child,
		css_computed_style *result)
{
	css_fixed wlength = 0, hlength = 0;
	css_unit wunit = CSS_UNIT_PX, hunit = CSS_UNIT_PX;
	uint8_t type = get_background_size(child, &wlength, &wunit,
			&hlength, &hunit);

	return css__copy_background_size(
			type == CSS_BACKGROUND_SIZE_INHERIT ? parent : child,
			result);
}
