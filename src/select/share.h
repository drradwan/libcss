/*
 * This file is part of LibCSS.
 * Licensed under the MIT License,
 *                http://www.opensource.org/licenses/mit-license.php
 */

#ifndef css_select_share_h_
#define css_select_share_h_

#include "select/scope.h"
#include "select/select.h"

/** The styles selected so far, by what selectors can tell of an element */
typedef struct css_share css_share;

/** The elements that selectors cannot tell apart, but for css_share_test */
typedef struct css_share_group css_share_group;

/**
 * Create a store
 *
 * \param scopes  The names in the selectors; must outlive the store
 */
css_share *css__share_create(const css_scope_map *scopes);
void css__share_destroy(css_share *share);

/** Make ready for the attribute selectors of a sheet and those it imports */
css_error css__share_add_sheet(css_share *share, const css_stylesheet *sheet);

/** Forget all styles, and that elements are the same */
void css__share_forget(css_share *share);

/**
 * Find the group of the element being selected for, and note it in node data
 *
 * \param share   The store
 * \param state   Selection state, initialised
 * \param parent  Node data of the element's parent, or NULL if it has none
 * \param group   Updated to the group, or NULL if there can be none
 * \return CSS_OK on success, appropriate error otherwise
 */
css_error css__share_find_group(css_share *share, css_select_state *state,
		struct css_node_data *parent, css_share_group **group);

/**
 * Find styles that the element would be given
 *
 * \param ctx     The selection context
 * \param share   Its store
 * \param group   The element's group
 * \param state   Selection state
 * \param parent  Node data of its parent
 * \param styles  Updated to them, owned by the store, or to NULL
 * \return CSS_OK on success, appropriate error otherwise
 */
css_error css__share_find(css_select_ctx *ctx, css_share *share,
		css_share_group *group, css_select_state *state, const struct css_node_data *parent,
		css_computed_style ***styles);

/** Keep the styles that were selected, if others can have them */
css_error css__share_keep(css_share *share, css_share_group *group,
		css_select_state *state, const struct css_node_data *parent);

#endif
