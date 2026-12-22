/*
 * This file is part of LibCSS
 * Licensed under the MIT License,
 *                http://www.opensource.org/licenses/mit-license.php
 *
 * Copyright 2026 Senfoni Authors
 */

/** \file
 * The order of cascade layers (Cascade 5, 6.4)
 *
 * A sheet lists the full names of its layers as it first names them. In a
 * selection context they get their rank from that order over all sheets, a
 * layer after those in it. A rule in none has the highest.
 */

#ifndef css_select_layer_h_
#define css_select_layer_h_

#include "stylesheet.h"

/** Of a rule that is in no layer */
#define CSS_LAYER_NONE 0xffff
/** The first rank in a page's sheets; those below are of rules for a host from
 * its shadow root, which come before all of the page's (Cascade 5, 6.1) */
#define CSS_LAYER_PAGE 0x4000

/** The rank of a rule from within, of what it is among its own sheets */
static inline uint16_t css__layer_within(uint16_t rank)
{
	if (rank == CSS_LAYER_NONE)
		return CSS_LAYER_PAGE - 1;
	rank -= CSS_LAYER_PAGE;
	return rank < CSS_LAYER_PAGE - 2 ? rank : CSS_LAYER_PAGE - 2;
}

typedef struct css_layer_ranks {
	bool ready;
	uint32_t n;
	struct css_layer_rank {
		lwc_string *name;
		uint16_t rank;		/**< From 1 on */
	} *layers;
} css_layer_ranks;

/** Forget the ranks, as when the sheets are others */
void css__layers_forget(css_layer_ranks *ranks);

/** Take in the layers of a sheet and of those it imports, in their order */
css_error css__layers_add_sheet(css_layer_ranks *ranks,
		const css_stylesheet *sheet, const css_unit_ctx *unit_ctx,
		const css_media *media, const css_select_strings *str);

/** Once all sheets are in */
css_error css__layers_rank(css_layer_ranks *ranks);

/** The rank of the layer a rule is in */
uint16_t css__layer_of(const css_layer_ranks *ranks, const css_rule *rule);

#endif
