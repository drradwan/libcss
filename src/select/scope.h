/*
 * This file is part of LibCSS.
 * Licensed under the MIT License,
 *                http://www.opensource.org/licenses/mit-license.php
 */

#ifndef css_select_scope_h_
#define css_select_scope_h_

#include <libcss/select.h>

#include "stylesheet.h"

/** The names the selectors of a context use, and where */
typedef struct css_scope_map css_scope_map;

css_scope_map *css__scope_map_create(void);
void css__scope_map_destroy(css_scope_map *map);

/** Add the selectors of a sheet and of the sheets it imports */
css_error css__scope_map_add_sheet(css_scope_map *map,
		const css_stylesheet *sheet);

uint32_t css__scope_map_find(const css_scope_map *map,
		css_select_name_type type, lwc_string *name);

bool css__scope_map_order_matters(const css_scope_map *map);

bool css__scope_map_has_host(const css_scope_map *map);

void css__scope_map_relative(const css_scope_map *map, bool *any,
		bool *siblings);

#endif
