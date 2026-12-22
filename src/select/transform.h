/*
 * This file is part of LibCSS.
 * Licensed under the MIT License,
 *                http://www.opensource.org/licenses/mit-license.php
 */

#ifndef css_select_transform_h_
#define css_select_transform_h_

#include <libcss/computed.h>

#include "utils/textbuf.h"

/**
 * A transform is an interned string of 32 bit words: for each function its
 * number, with that of its arguments 8 bits higher, and the arguments. Those
 * are sizes as select/grid.h has them, and angles, whose unit is one.
 *
 * transform-origin is three sizes: x, y and z.
 */
struct css__transform_function {
	const char *name;
	/** For each: 'N'umber, 'S'cale (or a percentage), 'A'ngle, 'L'ength,
	 * 'P'ercentage or length, 'D'istance: not negative, or none */
	const char *arguments;
	unsigned int least;	/**< how many there have to be */
};

/** In the order of css_transform_function_e */
extern const struct css__transform_function
		css__transform_functions[CSS_TRANSFORM_FUNCTIONS];

void css__transform_text(textbuf *b, const css_computed_style *style,
		lwc_string *list, const css_unit_ctx *unit_ctx);

void css__transform_origin_text(textbuf *b, const css_computed_style *style,
		lwc_string *origin, const css_unit_ctx *unit_ctx);

#endif
