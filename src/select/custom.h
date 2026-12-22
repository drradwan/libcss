/*
 * This file is part of LibCSS.
 * Licensed under the MIT License,
 *                http://www.opensource.org/licenses/mit-license.php
 */

/**
 * \file
 * Custom properties of elements, and var() (CSS Variables 1)
 *
 * The custom properties of an element are a map that never changes: what the
 * element sets, and the map it inherits. An element that sets nothing new has
 * its parent's, and equal maps are one, so that a page pays for each set of
 * values once and comparing maps is comparing pointers. NULL is the empty map.
 *
 * While selecting, a declaration with var() is given its place in the cascade
 * for each longhand as any other, but its value only once all rules were
 * looked at: then the element's map is known, var() are replaced and the value
 * is parsed as if it had been written so.
 */

#ifndef css_select_custom_h_
#define css_select_custom_h_

#include "select/select.h"
#include "stylesheet.h"
#include "utils/textbuf.h"

/** What was found while selecting for an element */
typedef struct css_custom_state css_custom_state;

/**
 * Cascade a declaration that is no property's: CSS_OP_CUSTOM or CSS_OP_VAR
 *
 * \param opv    The word it begins with
 * \param style  The bytecode after that; moved past the declaration
 */
css_error css__custom_cascade(css_code_t opv, css_style *style,
		css_select_state *state);

/**
 * Make the maps of the element, for state->results, and of its
 * pseudo-elements, and set the properties whose declaration has var()
 */
css_error css__custom_resolve(css_select_state *state);

void css__custom_state_destroy(css_custom_state *custom);

/**
 * The declaration with var() that sets a longhand, as text
 *
 * \param pending   Of its prop_state
 * \param property  Updated with the property it is written for, as in
 *                  propstrings.h
 */
void css__custom_pending_text(const css_custom_state *custom, uint32_t pending,
		uint32_t *property, textbuf *b);

/** Go through the custom properties that were cascaded, in their order */
bool css__custom_declared(const css_custom_state *custom, uint32_t index,
		lwc_string **name, bool *important, textbuf *b);

#endif
