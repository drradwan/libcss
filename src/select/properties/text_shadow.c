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

css_error css__cascade_text_shadow(uint32_t opv, css_style *style,
		css_select_state *state)
{
	uint16_t value = CSS_TEXT_SHADOW_INHERIT;
	css_color color = 0;
	css_fixed hlength = 0, vlength = 0, blur = 0;
	css_unit hunit = CSS_UNIT_PX, vunit = CSS_UNIT_PX;
	css_unit bunit = CSS_UNIT_PX;

	if (hasFlagValue(opv) == false) {
		uint32_t v = getValue(opv);

		if (v == TEXT_SHADOW_NONE) {
			value = CSS_TEXT_SHADOW_NONE;
		} else if (v & TEXT_SHADOW_SET) {
			if (v & TEXT_SHADOW_COLOUR) {
				color = *((css_fixed *) style->bytecode);
				advance_bytecode(style, sizeof(color));
			}

			hlength = *((css_fixed *) style->bytecode);
			advance_bytecode(style, sizeof(hlength));
			hunit = *((uint32_t *) style->bytecode);
			advance_bytecode(style, sizeof(hunit));

			vlength = *((css_fixed *) style->bytecode);
			advance_bytecode(style, sizeof(vlength));
			vunit = *((uint32_t *) style->bytecode);
			advance_bytecode(style, sizeof(vunit));

			if (v & TEXT_SHADOW_BLUR) {
				blur = *((css_fixed *) style->bytecode);
				advance_bytecode(style, sizeof(blur));
				bunit = *((uint32_t *) style->bytecode);
				advance_bytecode(style, sizeof(bunit));
			}

			value = (v & TEXT_SHADOW_COLOUR) ?
					CSS_TEXT_SHADOW_SET :
					CSS_TEXT_SHADOW_CURRENT_COLOR;

			/* Only the first shadow is kept; skip the rest,
			 * up to the terminating TEXT_SHADOW_NONE */
			do {
				v = *((uint32_t *) style->bytecode);
				advance_bytecode(style, sizeof(v));

				if (v & TEXT_SHADOW_SET) {
					if (v & TEXT_SHADOW_COLOUR) {
						advance_bytecode(style,
								sizeof(color));
					}

					advance_bytecode(style,
							4 * sizeof(css_code_t));

					if (v & TEXT_SHADOW_BLUR) {
						advance_bytecode(style,
								2 * sizeof(css_code_t));
					}
				}
			} while (v & TEXT_SHADOW_SET);
		}
	}

	hunit = css__to_css_unit(hunit);
	vunit = css__to_css_unit(vunit);
	bunit = css__to_css_unit(bunit);

	if (css__outranks_existing(getOpcode(opv), isImportant(opv), state,
			getFlagValue(opv))) {
		return set_text_shadow(state->computed, value,
				color, hlength, hunit, vlength, vunit,
				blur, bunit);
	}

	return CSS_OK;
}

css_error css__set_text_shadow_from_hint(const css_hint *hint,
		css_computed_style *style)
{
	return set_text_shadow(style,
			hint->status == CSS_BACKGROUND_POSITION_SET ?
					CSS_TEXT_SHADOW_SET : hint->status,
			0,
			hint->data.position.h.value, hint->data.position.h.unit,
			hint->data.position.v.value, hint->data.position.v.unit,
			0, CSS_UNIT_PX);
}

css_error css__initial_text_shadow(css_select_state *state)
{
	return set_text_shadow(state->computed,
			CSS_TEXT_SHADOW_NONE,
			0, 0, CSS_UNIT_PX, 0, CSS_UNIT_PX, 0, CSS_UNIT_PX);
}

css_error css__copy_text_shadow(
		const css_computed_style *from,
		css_computed_style *to)
{
	css_color color = 0;
	css_fixed hlength = 0, vlength = 0, blur = 0;
	css_unit hunit = CSS_UNIT_PX, vunit = CSS_UNIT_PX;
	css_unit bunit = CSS_UNIT_PX;
	uint8_t type = get_text_shadow(from, &color,
			&hlength, &hunit, &vlength, &vunit, &blur, &bunit);

	if (from == to) {
		return CSS_OK;
	}

	return set_text_shadow(to, type, color,
			hlength, hunit, vlength, vunit, blur, bunit);
}

css_error css__compose_text_shadow(const css_computed_style *parent,
		const css_computed_style *child,
		css_computed_style *result)
{
	css_color color = 0;
	css_fixed hlength = 0, vlength = 0, blur = 0;
	css_unit hunit = CSS_UNIT_PX, vunit = CSS_UNIT_PX;
	css_unit bunit = CSS_UNIT_PX;
	uint8_t type = get_text_shadow(child, &color,
			&hlength, &hunit, &vlength, &vunit, &blur, &bunit);

	return css__copy_text_shadow(
			type == CSS_TEXT_SHADOW_INHERIT ? parent : child,
			result);
}
