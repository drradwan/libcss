/*
 * This file is part of LibCSS.
 * Licensed under the MIT License,
 *                http://www.opensource.org/licenses/mit-license.php
 */

#ifndef css_select_grid_h_
#define css_select_grid_h_

#include <stdbool.h>

#include <libcss/computed.h>

#include "utils/textbuf.h"

/**
 * A list of tracks is an interned string of 32 bit words:
 *
 *   GRID_TRACK size size         the smallest and the largest size
 *   GRID_FIT_CONTENT size        fit-content()
 *   GRID_NAME length bytes...    a name of the line here, filled with zeros
 *   GRID_FILL or GRID_FIT ... GRID_END   repeat(auto-fill or auto-fit, ...)
 *
 * A size is a css_grid_size_e, followed by value and unit for a length, by the
 * value for fr or a number, and by the number of words and those of the expression for
 * calc(). repeat() with a number is written out.
 */
enum grid_word {
	GRID_TRACK = 1,
	GRID_FIT_CONTENT,
	GRID_NAME,
	GRID_FILL,
	GRID_FIT,
	GRID_END
};

/**
 * Go through the cells of grid-template-areas
 *
 * \param pos     Where to go on, 0 at first
 * \param len     Updated to the length of the name
 * \param row     Updated to the row of the cell, from 0
 * \param column  Updated to the column of the cell, from 0
 * \return the name, or "." for none; NULL at the end
 */
const char *css__grid_cell(const char *areas, size_t areas_len, size_t *pos,
		size_t *len, unsigned int *row, unsigned int *column);

/** A list of tracks as text */
void css__grid_text(textbuf *b, const css_computed_style *style,
		lwc_string *tracks, const css_unit_ctx *unit_ctx);

/** Read a size from the words at at; returns where the next is */
size_t css__grid_read_size(const uint32_t *words, size_t at,
		css_grid_size *size);

void css__grid_size_text(textbuf *b, const css_computed_style *style,
		const css_grid_size *size, const css_unit_ctx *unit_ctx);

/** calc() as text, from its words */
void css__calc_text(textbuf *b, const css_computed_style *style,
		const css_code_t *code, const css_unit_ctx *unit_ctx);

/* A shadow of a box is kept as these flags, a colour, and four sizes: right,
 * down, blur and spread */
#define BOX_SHADOW_INSET 1u
#define BOX_SHADOW_OF_TEXT 2u	/**< it has the colour of the text */

#endif
