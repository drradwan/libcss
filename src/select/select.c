/*
 * This file is part of LibCSS
 * Licensed under the MIT License,
 *                http://www.opensource.org/licenses/mit-license.php
 * Copyright 2009 John-Mark Bell <jmb@netsurf-browser.org>
 */

#include <assert.h>
#include <stddef.h>
#include <string.h>

#include <libwapcaplet/libwapcaplet.h>

#include <libcss/select.h>

#include "bytecode/bytecode.h"
#include "bytecode/opcodes.h"
#include "stylesheet.h"
#include "select/arena.h"
#include "select/calc.h"
#include "select/computed.h"
#include "select/custom.h"
#include "select/dispatch.h"
#include "select/hash.h"
#include "parse/propstrings.h"
#include "select/mq.h"
#include "select/propset.h"
#include "select/font_face.h"
#include "select/scope.h"
#include "select/select.h"
#include "select/layer.h"
#include "select/share.h"
#include "select/strings.h"
#include "select/unit.h"
#include "utils/parserutilserror.h"
#include "utils/utils.h"

/* Define this to select also for the elements that are given the styles of
 * another, and to say where that gives something else */
#undef CHECK_STYLE_SHARING

/* Define this to enable verbose messages when matching selector chains */
#undef DEBUG_CHAIN_MATCHING

/**
 * Container for stylesheet selection info
 */
typedef struct css_select_sheet {
	const css_stylesheet *sheet;	/**< Stylesheet */
	css_origin origin;		/**< Stylesheet origin */
	css_mq_query *media;		/**< Applicable media */
} css_select_sheet;

/**
 * CSS selection context
 */
struct css_select_ctx {
	uint32_t n_sheets;		/**< Number of sheets */

	css_select_sheet *sheets;	/**< Array of sheets */

	void *pw;	/**< Client's private selection context */

	bool uses_revert;  /**< A sheet used revert property value */

	css_layer_ranks layers;

	css_select_strings str;

	css_calculator *calc; /**< A calculator to hand off to computed styles */

	/* Interned default style */
	css_computed_style *default_style;

	/* Names in the selectors, made when first asked for */
	css_scope_map *scopes;

	/* Styles to give to like elements, made when first selecting, for
	 * this media and these units */
	css_share *share;
	css_media share_media;
	css_unit_ctx share_unit_ctx;
};

/**
 * Container for selected font faces
 */
typedef struct css_select_font_faces_list {
	const css_font_face **font_faces;
	size_t count;
} css_select_font_faces_list;

/**
 * Font face selection state
 */
typedef struct css_select_font_faces_state {
	lwc_string *font_family;
	const css_media *media;
	const css_unit_ctx *unit_ctx;

	css_select_font_faces_list ua_font_faces;
	css_select_font_faces_list user_font_faces;
	css_select_font_faces_list author_font_faces;
} css_select_font_faces_state;

/**
 * CSS rule source
 */
typedef struct css_select_rule_source {
	enum {
		CSS_SELECT_RULE_SRC_ELEMENT,
		CSS_SELECT_RULE_SRC_CLASS,
		CSS_SELECT_RULE_SRC_ID,
		CSS_SELECT_RULE_SRC_UNIVERSAL
	} source;
	uint32_t class;
} css_select_rule_source;


static css_error set_hint(css_select_state *state, css_hint *hint);
static css_error set_initial(css_select_state *state,
		uint32_t prop, css_pseudo_element pseudo,
		bool is_root);

static css_error select_from_sheet(css_select_ctx *ctx,
		const css_stylesheet *sheet, css_origin origin,
		css_select_state *state);
static css_error match_selectors_in_sheet(css_select_ctx *ctx,
		const css_stylesheet *sheet, css_select_state *state);
static css_error match_selector_chain(css_select_ctx *ctx,
		const css_selector *selector, css_select_state *state);
static css_error match_named_combinator(css_select_ctx *ctx,
		css_combinator type, const css_selector *selector,
		css_select_state *state, void *node, void **next_node);
static css_error match_universal_combinator(css_select_ctx *ctx,
		css_combinator type, const css_selector *selector,
		css_select_state *state, void *node, bool may_optimise,
		bool *rejected_by_cache, void **next_node);
static css_error match_compound(css_select_ctx *ctx, void *node,
		const css_selector *selector, css_select_state *state,
		bool *match);
static css_error match_details(css_select_ctx *ctx, void *node,
		const css_selector_detail *detail, css_select_state *state,
		bool *match, css_pseudo_element *pseudo_element);
static css_error match_detail(css_select_ctx *ctx, void *node,
		const css_selector_detail *detail, css_select_state *state,
		bool *match, css_pseudo_element *pseudo_element);
static css_error cascade_style(const css_style *style, css_select_state *state);
static css_error css__select_matches(css_select_ctx *ctx, void *node,
		const css_unit_ctx *unit_ctx,
		const css_media *media, css_select_handler *handler, void *pw,
		bool pseudo, bool *match);

static css_error select_font_faces_from_sheet(
		const css_stylesheet *sheet,
		css_origin origin,
		css_select_font_faces_state *state,
		const css_select_strings *str);

#ifdef DEBUG_CHAIN_MATCHING
static void dump_chain(const css_selector *selector);
#endif


static css_bloom *css__get_empty_bloom(void)
{
	static css_bloom empty_bloom[CSS_BLOOM_SIZE];
	return empty_bloom;
}


static css_error css__create_node_data(struct css_node_data **node_data)
{
	struct css_node_data *nd;

	nd = calloc(1, sizeof(struct css_node_data));
	if (nd == NULL) {
		return CSS_NOMEM;
	}

	*node_data = nd;

	return CSS_OK;
}

static void css__destroy_node_data(struct css_node_data *node_data)
{
	int i;

	assert(node_data != NULL);

	if (node_data->bloom != NULL &&
			node_data->bloom != css__get_empty_bloom()) {
		free(node_data->bloom);
	}

	for (i = 0; i < CSS_PSEUDO_ELEMENT_COUNT; i++) {
		if (node_data->partial.styles[i] != NULL) {
			css_computed_style_destroy(
					node_data->partial.styles[i]);
		}
	}

	css_custom_properties_unref(node_data->partial.custom);
	css_custom_properties_unref(node_data->inherited);

	free(node_data);
}


/* Exported function documented in public select.h header. */
css_error css_libcss_node_data_handler(css_select_handler *handler,
		css_node_data_action action, void *pw, void *node,
		void *clone_node, void *libcss_node_data)
{
	struct css_node_data *node_data = libcss_node_data;
	css_error error;

	UNUSED(clone_node);

	if (handler == NULL || libcss_node_data == NULL ||
	    handler->handler_version != CSS_SELECT_HANDLER_VERSION_1) {
		return CSS_BADPARM;
	}

	switch (action) {
	case CSS_NODE_DELETED:
		css__destroy_node_data(node_data);
		break;

	case CSS_NODE_MODIFIED:
	case CSS_NODE_ANCESTORS_MODIFIED:
		if (node == NULL) {
			return CSS_BADPARM;
		}

		css__destroy_node_data(node_data);

		/* Don't bother rebuilding node_data, it can be done
		 * when the node is selected for.  Just ensure the
		 * client drops its reference to the libcss_node_data. */
		error = handler->set_libcss_node_data(pw, node, NULL);
		if (error != CSS_OK) {
			return error;
		}
		break;

	case CSS_NODE_CLONED:
		/* TODO: is it worth cloning libcss data?  We only store
		 *       data on the nodes as an optimisation, which is
		 *       unlikely to be valid for most cloning cases.
		 */
		break;

	default:
		return CSS_BADPARM;
	}

	return CSS_OK;
}

/**
 * Create a selection context
 *
 * \param result  Pointer to location to receive created context
 * \return CSS_OK on success, appropriate error otherwise.
 */
css_error css_select_ctx_create(css_select_ctx **result)
{
	css_select_ctx *c;
	css_error error;

	if (result == NULL)
		return CSS_BADPARM;

	c = calloc(1, sizeof(css_select_ctx));
	if (c == NULL)
		return CSS_NOMEM;

	error = css_calculator_create(&c->calc);
	if (error != CSS_OK) {
		free(c);
		return error;
	}

	error = css_select_strings_intern(&c->str);
	if (error != CSS_OK) {
		css_calculator_unref(c->calc);
		free(c);
		return error;
	}

	*result = c;

	return CSS_OK;
}

/**
 * Destroy a selection context
 *
 * \param ctx  The context to destroy
 * \return CSS_OK on success, appropriate error otherwise
 */
css_error css_select_ctx_destroy(css_select_ctx *ctx)
{
	if (ctx == NULL)
		return CSS_BADPARM;

	css_select_strings_unref(&ctx->str);

	if (ctx->default_style != NULL)
		css_computed_style_destroy(ctx->default_style);

	if (ctx->sheets != NULL) {
		for (uint32_t index = 0; index < ctx->n_sheets; index++) {
			css__mq_query_destroy(ctx->sheets[index].media);
		}
		free(ctx->sheets);
	}

	css_calculator_unref(ctx->calc);
	css__layers_forget(&ctx->layers);
	css__share_destroy(ctx->share);
	css__forget_composed();
	css__scope_map_destroy(ctx->scopes);

	free(ctx);

	return CSS_OK;
}

/**
 * Append a stylesheet to a selection context
 *
 * \param ctx     The context to append to
 * \param sheet   The sheet to append
 * \param origin  Origin of the sheet
 * \param media   Media string for the stylesheet
 * \return CSS_OK on success, appropriate error otherwise
 */
css_error css_select_ctx_append_sheet(css_select_ctx *ctx,
		const css_stylesheet *sheet, css_origin origin,
		const char *media)
{
	if (ctx == NULL || sheet == NULL)
		return CSS_BADPARM;

	return css_select_ctx_insert_sheet(ctx, sheet, ctx->n_sheets,
			origin, media);
}

/**
 * Insert a stylesheet into a selection context
 *
 * \param ctx    The context to insert into
 * \param sheet  Sheet to insert
 * \param index  Index in context to insert sheet
 * \param origin  Origin of the sheet
 * \param media   Media string for the stylesheet
 * \return CSS_OK on success, appropriate error otherwise
 */
css_error css_select_ctx_insert_sheet(css_select_ctx *ctx,
		const css_stylesheet *sheet, uint32_t index,
		css_origin origin, const char *media)
{
	css_select_sheet *temp;
	css_mq_query *mq;
	css_error error;

	if (ctx == NULL || sheet == NULL)
		return CSS_BADPARM;

	/* Inline styles cannot be inserted into a selection context */
	if (sheet->inline_style)
		return CSS_INVALID;

	/* Index must be in the range [0, n_sheets]
	 * The latter being equivalent to append */
	if (index > ctx->n_sheets)
		return CSS_INVALID;

	temp = realloc(ctx->sheets,
			(ctx->n_sheets + 1) * sizeof(css_select_sheet));
	if (temp == NULL)
		return CSS_NOMEM;

	ctx->sheets = temp;

	if (index < ctx->n_sheets) {
		memmove(&ctx->sheets[index + 1], &ctx->sheets[index],
			(ctx->n_sheets - index) * sizeof(css_select_sheet));
	}

	error = css_parse_media_query(sheet->propstrings,
			(const uint8_t *)media,
			(media == NULL) ? 0 : strlen(media), &mq);
	if (error == CSS_NOMEM) {
		return error;
	} else if (error != CSS_OK) {
		/* Fall back to default media: "all". */
		mq = calloc(1, sizeof(*mq));
		if (mq == NULL) {
			return CSS_NOMEM;
		}
		mq->type = CSS_MEDIA_ALL;
	}

	ctx->sheets[index].sheet = sheet;
	ctx->sheets[index].origin = origin;
	ctx->sheets[index].media = mq;

	ctx->uses_revert |= sheet->uses_revert;

	css__layers_forget(&ctx->layers);
	css__share_destroy(ctx->share);
	ctx->share = NULL;
	css__scope_map_destroy(ctx->scopes);
	ctx->scopes = NULL;

	ctx->n_sheets++;

	return CSS_OK;
}

/**
 * Remove a sheet from a selection context
 *
 * \param ctx    The context to remove from
 * \param sheet  Sheet to remove
 * \return CSS_OK on success, appropriate error otherwise
 */
css_error css_select_ctx_remove_sheet(css_select_ctx *ctx,
		const css_stylesheet *sheet)
{
	uint32_t index;

	if (ctx == NULL || sheet == NULL)
		return CSS_BADPARM;

	for (index = 0; index < ctx->n_sheets; index++) {
		if (ctx->sheets[index].sheet == sheet)
			break;
	}

	if (index == ctx->n_sheets)
		return CSS_INVALID;

	css__mq_query_destroy(ctx->sheets[index].media);
	css__layers_forget(&ctx->layers);
	css__share_destroy(ctx->share);
	ctx->share = NULL;
	css__scope_map_destroy(ctx->scopes);
	ctx->scopes = NULL;

	ctx->n_sheets--;

	memmove(&ctx->sheets[index], &ctx->sheets[index + 1],
			(ctx->n_sheets - index) * sizeof(css_select_sheet));

	return CSS_OK;

}

/**
 * Count the number of top-level sheets in a selection context
 *
 * \param ctx    Context to consider
 * \param count  Pointer to location to receive count of sheets
 * \return CSS_OK on success, appropriate error otherwise
 */
css_error css_select_ctx_count_sheets(css_select_ctx *ctx, uint32_t *count)
{
	if (ctx == NULL || count == NULL)
		return CSS_BADPARM;

	*count = ctx->n_sheets;

	return CSS_OK;
}

/**
 * Retrieve a sheet from a selection context
 *
 * \param ctx    Context to look in
 * \param index  Index in context to look
 * \param sheet  Pointer to location to receive sheet
 * \return CSS_OK on success, appropriate error otherwise
 */
css_error css_select_ctx_get_sheet(css_select_ctx *ctx, uint32_t index,
		const css_stylesheet **sheet)
{
	if (ctx == NULL || sheet == NULL)
		return CSS_BADPARM;

	if (index > ctx->n_sheets)
		return CSS_INVALID;

	*sheet = ctx->sheets[index].sheet;

	return CSS_OK;
}


/**
 * Create a default style on the selection context
 *
 * \param ctx		Context to create default style in
 * \param handler	Dispatch table of handler functions
 * \param pw		Client-specific private data for handler functions
 * \return CSS_OK on success, appropriate error otherwise
 */
static css_error css__select_ctx_create_default_style(css_select_ctx *ctx,
		css_select_handler *handler, void *pw)
{
	css_computed_style *style;
	css_error error;

	/* Need to construct the default style */
	error = css__computed_style_create(&style, ctx->calc);
	if (error != CSS_OK)
		return error;

	error = css__computed_style_initialise(style, handler, pw);
	if (error != CSS_OK) {
		css_computed_style_destroy(style);
		return error;
	}

	/* Neither create nor initialise intern the style, so intern it now */
	error = css__arena_intern_style(&style);
	if (error != CSS_OK)
		return error;

	/* Store it on the ctx */
	ctx->default_style = style;

	return CSS_OK;
}


/**
 * Get a default style, e.g. for an implied element's anonymous box
 *
 * \param ctx		Selection context (used to avoid recreating default)
 * \param handler	Dispatch table of handler functions
 * \param pw		Client-specific private data for handler functions
 * \param style		Pointer to location to receive default style
 * \return CSS_OK on success, appropriate error otherwise.
 */
css_error css_select_default_style(css_select_ctx *ctx,
		css_select_handler *handler, void *pw,
		css_computed_style **style)
{
	css_error error;

	if (ctx == NULL || style == NULL || handler == NULL ||
			handler->handler_version !=
					CSS_SELECT_HANDLER_VERSION_1)
		return CSS_BADPARM;

	/* Ensure the ctx has a default style */
	if (ctx->default_style == NULL) {
		error = css__select_ctx_create_default_style(ctx, handler, pw);
		if (error != CSS_OK) {
			return error;
		}
	}

	/* Pass a ref back to the client */
	*style = css__computed_style_ref(ctx->default_style);
	return CSS_OK;
}


/**
 * Get a bloom filter for the parent node
 *
 * \param parent        Parent node to get bloom filter for
 * \param handler       Dispatch table of handler functions
 * \param pw            Client-specific private data for handler functions
 * \param parent_bloom  Updated to parent bloom to use.
 *                      Note: if there's no parent, the caller must free
 *                      the returned parent bloom, since it has no node to
 *                      own it.
 * \return CSS_OK on success, appropriate error otherwise.
 */
static css_error css__get_parent_bloom(void *parent,
		css_select_handler *handler, void *pw,
		css_bloom **parent_bloom)
{
	struct css_node_data *node_data = NULL;
	css_bloom *bloom = NULL;
	css_error error;

	/* Get parent node's bloom filter */
	if (parent != NULL) {
		/* Get parent bloom filter */
		struct css_node_data *node_data;

		/* Hideous casting to avoid warnings on all platforms
		 * we build for. */
		error = handler->get_libcss_node_data(pw, parent,
				(void **) (void *) &node_data);
		if (error != CSS_OK) {
			return error;
		}
		if (node_data != NULL) {
			bloom = node_data->bloom;
		}
	}

	if (bloom == NULL) {
		uint32_t i;
		/* Need to create parent bloom */

		if (parent != NULL) {
			/* TODO:
			 * Build & set the parent node's bloom properly.
			 * This will speed up the case where DOM change
			 * has caused bloom to get deleted.  For now we
			 * fall back to a fully saturated bloom filter,
			 * which is slower but perfectly valid.
			 */
			bloom = malloc(sizeof(css_bloom) * CSS_BLOOM_SIZE);
			if (bloom == NULL) {
				return CSS_NOMEM;
			}

			for (i = 0; i < CSS_BLOOM_SIZE; i++) {
				bloom[i] = ~0;
			}

			if (node_data == NULL) {
				error = css__create_node_data(&node_data);
				if (error != CSS_OK) {
					free(bloom);
					return error;
				}
				node_data->bloom = bloom;

				/* Set parent node bloom filter */
				error = handler->set_libcss_node_data(pw,
						parent, node_data);
				if (error != CSS_OK) {
					css__destroy_node_data(node_data);
					return error;
				}
			}
		} else {
			/* No ancestors; empty bloom filter */
			/* The parent bloom is owned by the parent node's
			 * node data.  However, for the root node, there is
			 * no parent node to own the bloom filter.
			 * As such, we just use a pointer to static storage
			 * so calling code doesn't need to worry about
			 * whether the returned parent bloom is owned
			 * by something or not.
			 * Note, parent bloom is only read from, and not
			 * written to. */
			bloom = css__get_empty_bloom();
		}
	}

	*parent_bloom = bloom;
	return CSS_OK;
}

static css_error css__create_node_bloom(
		css_bloom **node_bloom, css_select_state *state)
{
	css_error error;
	css_bloom *bloom;
	lwc_hash hash;

	*node_bloom = NULL;

	/* Create the node's bloom */
	bloom = calloc(CSS_BLOOM_SIZE, sizeof(css_bloom));
	if (bloom == NULL) {
		return CSS_NOMEM;
	}

	/* Add node name to bloom */
	if (lwc_string_caseless_hash_value(state->element.name,
			&hash) != lwc_error_ok) {
		error = CSS_NOMEM;
		goto cleanup;
	}
	css_bloom_add_hash(bloom, hash);

	/* Add id name to bloom */
	if (state->id != NULL) {
		if (lwc_string_caseless_hash_value(state->id,
				&hash) != lwc_error_ok) {
			error = CSS_NOMEM;
			goto cleanup;
		}
		css_bloom_add_hash(bloom, hash);
	}

	/* Add class names to bloom */
	if (state->classes != NULL) {
		for (uint32_t i = 0; i < state->n_classes; i++) {
			lwc_string *s = state->classes[i];
			if (lwc_string_caseless_hash_value(s,
					&hash) != lwc_error_ok) {
				error = CSS_NOMEM;
				goto cleanup;
			}
			css_bloom_add_hash(bloom, hash);
		}
	}

	/* Merge parent bloom into node bloom */
	css_bloom_merge(state->node_data->bloom, bloom);
	*node_bloom = bloom;

	return CSS_OK;

cleanup:
	free(bloom);

	return error;
}

/**
 * Set a node's data
 *
 * \param node     Node to set node data for
 * \param state    Selection state for node
 * \param handler  Dispatch table of handler functions
 * \param pw       Client-specific private data for handler functions
 * \return CSS_OK on success, appropriate error otherwise.
 */
static css_error css__set_node_data(void *node, css_select_state *state,
		css_select_handler *handler, void *pw)
{
	int i;
	css_error error;
	css_bloom *bloom;
	css_select_results *results;

	struct css_node_data *node_data = state->node_data;

	/* Set node bloom filter */
	error = css__create_node_bloom(&bloom, state);
	if (error != CSS_OK) {
		return error;
	}
	node_data->bloom = bloom;

	/* Set selection results */
	results = state->results;
	for (i = 0; i < CSS_PSEUDO_ELEMENT_COUNT; i++) {
		node_data->partial.styles[i] =
				css__computed_style_ref(results->styles[i]);
	}
	node_data->uses_custom = state->uses_custom;
	if (state->uses_custom) {
		node_data->inherited = css_custom_properties_ref(
				state->inherited);
		node_data->partial.custom = css_custom_properties_ref(
				results->custom);
	}

	error = handler->set_libcss_node_data(pw, node, node_data);
	if (error != CSS_OK) {
		css__destroy_node_data(node_data);
		state->node_data = NULL;
		return error;
	}

	state->node_data = NULL;

	return CSS_OK;
}


/**
 * Finalise a selection state, releasing any resources it owns
 *
 * \param[in] state  The selection state to finalise.
 */
static void css_select__finalise_selection_state(
		css_select_state *state)
{
	if (state->results != NULL) {
		css_select_results_destroy(state->results);
	}
	css__custom_state_destroy(state->custom);

	if (state->node_data != NULL) {
		/* Until css__set_node_data() gives the node its own bloom,
		 * this is the parent's, which the parent's data owns. */
		state->node_data->bloom = NULL;
		css__destroy_node_data(state->node_data);
	}

	if (state->classes != NULL) {
		for (uint32_t i = 0; i < state->n_classes; i++) {
			lwc_string_unref(state->classes[i]);
		}
	}

	lwc_string_unref(state->id);
	lwc_string_unref(state->element.ns);
	lwc_string_unref(state->element.name);

	if (state->revert != NULL) {
		for (size_t i = 0; i < CSS_ORIGIN_AUTHOR; i++) {
			for (size_t j = 0; j < CSS_PSEUDO_ELEMENT_COUNT; j++) {
				if (state->revert[i].style[j] == NULL) {
					continue;
				}
				css_computed_style_destroy(
						state->revert[i].style[j]);
			}
		}
		free(state->revert);
	}
}


/**
 * Initialise a selection state.
 *
 * \param[in]  state         The selection state to initialise
 * \param[in]  node          The node we are selecting for.
 * \param[in]  parent        The node's parent node, or NULL.
 * \param[in]  media         The media specification we're selecting for.
 * \param[in]  unit_ctx      Unit conversion context.
 * \param[in]  handler       The client selection callback table.
 * \param[in]  pw            The client private data, passed out to callbacks.
 * \return CSS_OK or appropriate error otherwise.
 */
static css_error css_select__initialise_selection_state(
		css_select_state *state,
		void *node,
		void *parent,
		const css_media *media,
		const css_unit_ctx *unit_ctx,
		css_select_handler *handler,
		void *pw)
{
	css_error error;
	bool match;

	/* Set up the selection state */
	memset(state, 0, offsetof(css_select_state, reject_cache));
	state->node = node;
	state->media = media;
	state->unit_ctx = unit_ctx;
	state->handler = handler;
	state->pw = pw;
	state->next_reject = state->reject_cache +
			(N_ELEMENTS(state->reject_cache) - 1);

	/* Allocate the result set */
	state->results = calloc(1, sizeof(css_select_results));
	if (state->results == NULL) {
		return CSS_NOMEM;
	}

	error = css__create_node_data(&state->node_data);
	if (error != CSS_OK) {
		goto failed;
	}

	error = css__get_parent_bloom(parent, handler, pw,
			&state->node_data->bloom);
	if (error != CSS_OK) {
		goto failed;
	}

	/* Get node's name */
	error = handler->node_name(pw, node, &state->element);
	if (error != CSS_OK){
		goto failed;
	}

	/* Get node's ID, if any */
	error = handler->node_id(pw, node, &state->id);
	if (error != CSS_OK){
		goto failed;
	}

	/* Get node's classes, if any */
	error = handler->node_classes(pw, node,
			&state->classes, &state->n_classes);
	if (error != CSS_OK){
		goto failed;
	}

	/* Node pseudo classes */
	error = handler->node_is_link(pw, node, &match);
	if (error != CSS_OK){
		goto failed;
	} else if (match) {
		state->node_data->flags |= CSS_NODE_FLAGS_PSEUDO_CLASS_LINK;
	}

	error = handler->node_is_visited(pw, node, &match);
	if (error != CSS_OK){
		goto failed;
	} else if (match) {
		state->node_data->flags |= CSS_NODE_FLAGS_PSEUDO_CLASS_VISITED;
	}

	error = handler->node_is_hover(pw, node, &match);
	if (error != CSS_OK){
		goto failed;
	} else if (match) {
		state->node_data->flags |= CSS_NODE_FLAGS_PSEUDO_CLASS_HOVER;
	}

	error = handler->node_is_active(pw, node, &match);
	if (error != CSS_OK){
		goto failed;
	} else if (match) {
		state->node_data->flags |= CSS_NODE_FLAGS_PSEUDO_CLASS_ACTIVE;
	}

	error = handler->node_is_focus(pw, node, &match);
	if (error != CSS_OK){
		goto failed;
	} else if (match) {
		state->node_data->flags |= CSS_NODE_FLAGS_PSEUDO_CLASS_FOCUS;
	}

	return CSS_OK;

failed:
	css_select__finalise_selection_state(state);
	return error;
}

static css_error css__select_revert_property_to_origin(
		css_select_state *select_state,
		prop_state *prop_state,
		css_origin origin,
		enum css_pseudo_element pseudo,
		enum css_properties_e property)
{
	css_error error;

	if (select_state->results->styles[pseudo] == NULL) {
		return CSS_OK;
	}

	if (select_state->revert[origin].style[pseudo] == NULL) {
		return prop_dispatch[property].initial(select_state);
	}

	error = prop_dispatch[property].copy(
			select_state->revert[origin].style[pseudo],
			select_state->results->styles[pseudo]);
	if (error != CSS_OK) {
		return error;
	}

	*prop_state = select_state->revert[origin].props[property][pseudo];
	prop_state->pending = 0;
	return CSS_OK;
}

static css_error css__select_revert_property(
		css_select_state *select_state,
		prop_state *prop_state,
		enum css_pseudo_element pseudo,
		enum css_properties_e property)
{
	css_error error;

	if (select_state->revert == NULL) {
		/* "revert" came with a var(), so nobody knew of it */
		prop_state->explicit_default = FLAG_VALUE_UNSET;
		return CSS_OK;
	}

	switch (prop_state->origin) {
	case CSS_ORIGIN_AUTHOR:
		error = css__select_revert_property_to_origin(
				select_state, prop_state, CSS_ORIGIN_USER,
				pseudo, property);
		if (error != CSS_OK) {
			return error;
		}
		if (prop_state->explicit_default != FLAG_VALUE_REVERT) {
			break;
		}
		/* Fall-through */
	case CSS_ORIGIN_USER:
		error = css__select_revert_property_to_origin(
				select_state, prop_state, CSS_ORIGIN_UA,
				pseudo, property);
		if (error != CSS_OK) {
			return error;
		}
		if (prop_state->explicit_default != FLAG_VALUE_REVERT) {
			break;
		}
		/* Fall-through */
	case CSS_ORIGIN_UA:
		prop_state->explicit_default = FLAG_VALUE_UNSET;
		break;
	}

	return CSS_OK;
}

static css_error css__ensure_scopes(css_select_ctx *ctx)
{
	css_error error = CSS_OK;
	uint32_t i;

	if (ctx->scopes != NULL)
		return CSS_OK;

	ctx->scopes = css__scope_map_create();
	if (ctx->scopes == NULL)
		return CSS_NOMEM;
	for (i = 0; i < ctx->n_sheets && error == CSS_OK; i++)
		error = css__scope_map_add_sheet(ctx->scopes,
				ctx->sheets[i].sheet);
	if (error != CSS_OK) {
		css__scope_map_destroy(ctx->scopes);
		ctx->scopes = NULL;
	}
	return error;
}

static css_error css__ensure_share(css_select_ctx *ctx, const css_media *media,
		const css_unit_ctx *unit_ctx)
{
	css_error error;
	uint32_t i;

	if (ctx->share != NULL) {
		/* But for the style of the root element, on which selecting
		 * does not depend, and which comes after that */
		if (memcmp(&ctx->share_media, media, sizeof(*media)) != 0 ||
				memcmp(&ctx->share_unit_ctx, unit_ctx,
					offsetof(css_unit_ctx, root_style))
					!= 0) {
			css__share_forget(ctx->share);
			ctx->share_media = *media;
			memcpy(&ctx->share_unit_ctx, unit_ctx,
					sizeof(*unit_ctx));
		}
		return CSS_OK;
	}

	error = css__ensure_scopes(ctx);
	if (error != CSS_OK)
		return error;
	ctx->share = css__share_create(ctx->scopes);
	if (ctx->share == NULL)
		return CSS_NOMEM;
	for (i = 0; i < ctx->n_sheets && error == CSS_OK; i++)
		error = css__share_add_sheet(ctx->share, ctx->sheets[i].sheet);
	if (error != CSS_OK) {
		css__share_destroy(ctx->share);
		ctx->share = NULL;
	}
	ctx->share_media = *media;
	memcpy(&ctx->share_unit_ctx, unit_ctx, sizeof(*unit_ctx));
	return error;
}

/** Know the order of the layers in the sheets of a context */
static css_error rank_layers(css_select_ctx *ctx, const css_select_state *state)
{
	uint32_t i;

	if (ctx->layers.ready)
		return CSS_OK;
	for (i = 0; i < ctx->n_sheets; i++) {
		css_error error = css__layers_add_sheet(&ctx->layers,
				ctx->sheets[i].sheet, state->unit_ctx,
				state->media, &ctx->str);

		if (error != CSS_OK)
			return error;
	}
	return css__layers_rank(&ctx->layers);
}

/**
 * Select a style for the given node
 *
 * \param ctx             Selection context to use
 * \param node            Node to select style for
 * \param unit_ctx        Context for length unit conversions.
 * \param media           Currently active media specification
 * \param inline_style    Corresponding inline style for node, or NULL
 * \param inherited       Custom properties of the parent node
 * \param handler         Dispatch table of handler functions
 * \param pw              Client-specific private data for handler functions
 * \param result          Pointer to location to receive result set
 * \return CSS_OK on success, appropriate error otherwise.
 *
 * In computing the style, no reference is made to the parent node's
 * style. Therefore, the resultant computed style is not ready for
 * immediate use, as some properties may be marked as inherited.
 * Use css_computed_style_compose() to obtain a fully computed style.
 *
 * This two-step approach to style computation is designed to allow
 * the client to store the partially computed style and efficiently
 * update the fully computed style for a node when layout changes.
 */
css_error css_select_style(css_select_ctx *ctx, void *node,
		const css_unit_ctx *unit_ctx,
		const css_media *media, const css_stylesheet *inline_style,
		css_custom_properties *inherited,
		css_select_handler *handler, void *pw,
		css_select_results **result)
{
	css_origin origin = CSS_ORIGIN_UA;
	uint32_t i, j, nhints;
	css_error error;
	css_select_state state;
	css_hint *hints = NULL;
	void *parent = NULL;
	bool is_root;
	struct css_node_data *parent_data = NULL;
	css_share_group *group = NULL;
	css_select_ctx *within = NULL;
#ifdef CHECK_STYLE_SHARING
	css_computed_style *shared[CSS_PSEUDO_ELEMENT_COUNT] = { NULL };
	static unsigned int good, bad, selected;
#endif

	if (ctx == NULL || node == NULL || result == NULL || handler == NULL ||
	    handler->handler_version != CSS_SELECT_HANDLER_VERSION_1)
		return CSS_BADPARM;

	error = handler->parent_node(pw, node, &parent);
	if (error != CSS_OK)
		return error;
	is_root = parent == NULL;
	if (is_root) {
		/* Without a parent that selectors could see: it is the root,
		 * or in a shadow root and inherits from the host (CSS
		 * Scoping 3, 3.3.1) */
		error = handler->node_is_root(pw, node, &is_root);
		if (error != CSS_OK)
			return error;
	}

	error = css_select__initialise_selection_state(
			&state, node, parent, media, unit_ctx, handler, pw);
	if (error != CSS_OK)
		return error;
	state.inherited = inherited;

	/* Fetch presentational hints */
	error = handler->node_presentational_hint(pw, node, &nhints, &hints);
	if (error != CSS_OK)
		goto cleanup;
	if (nhints > 0) {
		state.node_data->flags |= CSS_NODE_FLAGS_HAS_HINTS;
	}

	if (inline_style != NULL) {
		state.node_data->flags |= CSS_NODE_FLAGS_HAS_INLINE_STYLE;
	}

	if (handler->node_shadow_sheets != NULL) {
		error = handler->node_shadow_sheets(pw, node, &within);
		if (error == CSS_OK && within != NULL)
			error = css__ensure_scopes(within);
		if (error != CSS_OK)
			goto cleanup;
		if (within != NULL && css__scope_map_has_host(
				within->scopes) == false)
			within = NULL;
	}

	/* Another element may have been given the styles of this one */
	error = css__ensure_share(ctx, media, unit_ctx);
	if (error != CSS_OK)
		goto cleanup;
	if (parent != NULL) {
		error = handler->get_libcss_node_data(pw, parent,
				(void **) (void *) &parent_data);
		if (error != CSS_OK)
			goto cleanup;
	}
	error = css__share_find_group(ctx->share, &state, parent_data, &group);
	if (error != CSS_OK)
		goto cleanup;
	if (nhints > 0 || inline_style != NULL || within != NULL)
		group = NULL;
	if (group != NULL) {
		css_computed_style **styles;

		error = css__share_find(ctx, ctx->share, group, &state,
				parent_data,
				&styles);
		if (error != CSS_OK)
			goto cleanup;
#ifdef CHECK_STYLE_SHARING
		if (styles != NULL) {
			group = NULL;
			memcpy(shared, styles, sizeof(shared));
			styles = NULL;
		}
#endif
		if (styles != NULL) {
			for (i = 0; i < CSS_PSEUDO_ELEMENT_COUNT; i++)
				state.results->styles[i] =
						css__computed_style_ref(
							styles[i]);
			goto complete;
		}
	}

	error = rank_layers(ctx, &state);
	if (error == CSS_OK && within != NULL)
		error = rank_layers(within, &state);
	if (error != CSS_OK)
		goto cleanup;

	/* Not sharing; need to select. */
	memset(state.props, 0, sizeof(state.props));
	if (ctx->uses_revert || (within != NULL && within->uses_revert) ||
			(inline_style != NULL && inline_style->uses_revert)) {
		/* Need to track UA and USER origin styles for revert. */
		state.revert = calloc(CSS_ORIGIN_AUTHOR, sizeof(*state.revert));
		if (state.revert == NULL) {
			error = CSS_NOMEM;
			goto cleanup;
		}
	}

	/* Base element style is guaranteed to exist
	 */
	error = css__computed_style_create(
			&state.results->styles[CSS_PSEUDO_ELEMENT_NONE], ctx->calc);
	if (error != CSS_OK) {
		goto cleanup;
	}

	/* Apply any hints */
	if (nhints > 0) {
		/* Ensure that the appropriate computed style exists */
		struct css_computed_style *computed_style =
				state.results->styles[CSS_PSEUDO_ELEMENT_NONE];
		state.computed = computed_style;

		for (i = 0; i < nhints; i++) {
			error = set_hint(&state, &hints[i]);
			if (error != CSS_OK)
				goto cleanup;
		}
	}

	/* Iterate through the top-level stylesheets, selecting styles
	 * from those which apply to our current media requirements and
	 * are not disabled */
	if (ctx->n_sheets > 0) {
		origin = ctx->sheets[0].origin;
	}
	for (i = 0; i < ctx->n_sheets; i++) {
		const css_select_sheet s = ctx->sheets[i];

		if (state.revert != NULL && s.origin != origin) {
			for (j = 0; j < CSS_PSEUDO_ELEMENT_COUNT; j++) {
				if (state.results->styles[j] == NULL) {
					continue;
				}
				error = css__computed_style_clone(
						state.results->styles[j],
						&state.revert[origin].style[j]);
				if (error != CSS_OK) {
					goto cleanup;
				}
				memcpy(state.revert[origin].props,
				       state.props, sizeof(state.props));
			}
			origin = s.origin;
		}

		if (mq__list_match(s.media, unit_ctx, media, &ctx->str) &&
				s.sheet->disabled == false) {
			error = select_from_sheet(ctx, s.sheet,
					s.origin, &state);
			if (error != CSS_OK)
				goto cleanup;
		}
	}

	/* The rules for the host in its shadow root */
	for (i = 0; within != NULL && i < within->n_sheets; i++) {
		const css_select_sheet s = within->sheets[i];

		if (s.origin != CSS_ORIGIN_AUTHOR || s.sheet->disabled ||
				!mq__list_match(s.media, unit_ctx, media,
				&within->str))
			continue;
		state.host = node;
		state.from_within = true;
		error = select_from_sheet(within, s.sheet, s.origin, &state);
		state.host = NULL;
		state.from_within = false;
		if (error != CSS_OK)
			goto cleanup;
	}

	/* Consider any inline style for the node */
	if (inline_style != NULL) {
		css_rule_selector *sel =
				(css_rule_selector *) inline_style->rule_list;

		/* Sanity check style */
		if (inline_style->rule_count != 1 ||
			inline_style->rule_list->type != CSS_RULE_SELECTOR ||
				inline_style->rule_list->items != 0) {
			error = CSS_INVALID;
			goto cleanup;
		}

		/* No bytecode if input was empty or wholly invalid */
		if (sel->style != NULL) {
			/* Inline style applies to base element only */
			state.current_pseudo = CSS_PSEUDO_ELEMENT_NONE;
			state.computed = state.results->styles[
					CSS_PSEUDO_ELEMENT_NONE];

			/* The inline style outranks every author rule of the
			 * same importance (CSS Cascade 4 6.4.4). */
			state.current_origin = CSS_ORIGIN_AUTHOR;
			state.current_specificity = UINT32_MAX;
			state.current_layer = CSS_LAYER_NONE;

			error = cascade_style(sel->style, &state);
			if (error != CSS_OK)
				goto cleanup;
		}
	}

	/* All rules were looked at: custom properties have their values */
	if (state.custom != NULL) {
		state.uses_custom = true;
		error = css__custom_resolve(&state);
		if (error != CSS_OK)
			goto cleanup;
	}

	/* Fix up any remaining unset properties. */

	/* Base element */
	state.current_pseudo = CSS_PSEUDO_ELEMENT_NONE;
	state.computed = state.results->styles[CSS_PSEUDO_ELEMENT_NONE];
	for (i = 0; i < CSS_N_PROPERTIES; i++) {
		prop_state *prop = &state.props[i][CSS_PSEUDO_ELEMENT_NONE];

		if (prop->explicit_default == FLAG_VALUE_REVERT) {
			error = css__select_revert_property(&state, prop,
					CSS_PSEUDO_ELEMENT_NONE, i);
			if (error != CSS_OK) {
				goto cleanup;
			}
		}

		if (prop->explicit_default == FLAG_VALUE_UNSET) {
			if (prop_dispatch[i].inherited == true) {
				prop->explicit_default = FLAG_VALUE_INHERIT;
			} else {
				prop->explicit_default = FLAG_VALUE_INITIAL;
			}
		}

		/* If the property is still unset or it's set to inherit
		 * and we're the root element, then set it to its initial
		 * value. */
		if (prop->explicit_default == FLAG_VALUE_INITIAL ||
				prop->set == false ||
				(is_root &&
				prop->explicit_default == FLAG_VALUE_INHERIT)) {
			error = set_initial(&state, i,
					CSS_PSEUDO_ELEMENT_NONE, is_root);
			if (error != CSS_OK)
				goto cleanup;
		}
	}

	/* Pseudo elements, if any */
	for (j = CSS_PSEUDO_ELEMENT_NONE + 1; j < CSS_PSEUDO_ELEMENT_COUNT; j++) {
		state.current_pseudo = j;
		state.computed = state.results->styles[j];

		/* Skip non-existent pseudo elements */
		if (state.computed == NULL)
			continue;

		for (i = 0; i < CSS_N_PROPERTIES; i++) {
			prop_state *prop = &state.props[i][j];

			if (prop->explicit_default == FLAG_VALUE_REVERT) {
				error = css__select_revert_property(&state,
						prop, j, i);
				if (error != CSS_OK) {
					goto cleanup;
				}
			}

			if (prop->explicit_default == FLAG_VALUE_UNSET) {
				if (prop_dispatch[i].inherited == true) {
					prop->explicit_default = FLAG_VALUE_INHERIT;
				} else {
					prop->explicit_default = FLAG_VALUE_INITIAL;
				}
			}

			/* If the property is still unset then set it
			 * to its initial value. */
			if (prop->explicit_default == FLAG_VALUE_INITIAL ||
					prop->set == false) {
				error = set_initial(&state, i, j, is_root);
				if (error != CSS_OK)
					goto cleanup;
			}
		}
	}

	/* If this is the root element, then we must ensure that all
	 * length values are absolute, display and float are correctly
	 * computed, and the default border-{top,right,bottom,left}-color
	 * is set to the computed value of color. */
	if (is_root) {
		/* Only compute absolute values for the base element */
		error = css__compute_absolute_values(NULL,
				state.results->styles[CSS_PSEUDO_ELEMENT_NONE],
				unit_ctx);
		if (error != CSS_OK)
			goto cleanup;
	}

	/* Intern the partial computed styles */
	for (j = CSS_PSEUDO_ELEMENT_NONE; j < CSS_PSEUDO_ELEMENT_COUNT; j++) {
		/* Skip non-existent pseudo elements */
		if (state.results->styles[j] == NULL)
			continue;

		error = css__arena_intern_style(&state.results->styles[j]);
		if (error != CSS_OK) {
			goto cleanup;
		}
	}

#ifdef CHECK_STYLE_SHARING
	if (shared[CSS_PSEUDO_ELEMENT_NONE] == NULL)
		selected++;
	else if (memcmp(shared, state.results->styles, sizeof(shared)) == 0)
		good++;
	else {
		bad++;
		printf("STYLE SHARING WRONG: %s.%s\n",
				lwc_string_data(state.element.name),
				state.n_classes != 0 ? lwc_string_data(
					state.classes[0]) : "");
	}
	if ((good + bad + selected) % 1000 == 0)
		printf("STYLE SHARING: %u selected, %u shared, %u wrong\n",
				selected, good, bad);
#endif
	if (group != NULL) {
		error = css__share_keep(ctx->share, group, &state, parent_data);
		if (error != CSS_OK)
			goto cleanup;
	}

complete:
	if (state.uses_custom == false)
		state.results->custom = css_custom_properties_ref(inherited);

	error = css__set_node_data(node, &state, handler, pw);
	if (error != CSS_OK) {
		goto cleanup;
	}

	/* Steal the results from the selection state, so they don't get
	 * freed when the selection state is finalised */
	*result = state.results;
	state.results = NULL;

	error = CSS_OK;

cleanup:
	css_select__finalise_selection_state(&state);

	return error;
}

/**
 * Match an element against the element rules of a selection context
 *
 * \param ctx       Selection context whose sheets hold the selectors
 * \param node      Element to match
 * \param unit_ctx  Current unit conversion context
 * \param media     Currently active media specification
 * \param handler   Dispatch table of handler functions
 * \param pw        Client-specific private data for handler functions
 * \param match     Updated to true when a selector in the context matches
 * \return CSS_OK on success, appropriate error otherwise.
 *
 * The sheets are walked and matched as for css_select_style(), so every
 * selector a stylesheet can hold is matched the same way here. The walk
 * stops at the first match and no style is computed.
 *
 * Node data is neither read nor written: script can query between a DOM
 * change and the restyle that follows it, when the bloom filters kept on
 * the ancestors are out of date and would reject a chain that matches.
 *
 * A selector with a pseudo-element never matches.
 */
css_error css_select_matches(css_select_ctx *ctx, void *node,
		const css_unit_ctx *unit_ctx,
		const css_media *media, css_select_handler *handler, void *pw,
		bool *match)
{
	return css__select_matches(ctx, node, unit_ctx, media, handler, pw,
			false, match);
}

/* Exported function documented in libcss/select.h */
css_error css_select_styles_node(css_select_ctx *ctx, void *node,
		const css_unit_ctx *unit_ctx,
		const css_media *media, css_select_handler *handler, void *pw,
		bool *styles)
{
	return css__select_matches(ctx, node, unit_ctx, media, handler, pw,
			true, styles);
}

/**
 * Walk the sheets for a selector that matches
 *
 * \param pseudo  Whether one for a pseudo-element of the node counts
 */
static css_error css__select_matches(css_select_ctx *ctx, void *node,
		const css_unit_ctx *unit_ctx,
		const css_media *media, css_select_handler *handler, void *pw,
		bool pseudo, bool *match)
{
	css_select_state state;
	css_error error;
	uint32_t i;
	css_bloom saturated[CSS_BLOOM_SIZE];

	if (ctx == NULL || node == NULL || handler == NULL || match == NULL ||
	    handler->handler_version != CSS_SELECT_HANDLER_VERSION_1)
		return CSS_BADPARM;

	*match = false;

	/* Without a parent, no node data is asked for or created */
	error = css_select__initialise_selection_state(
			&state, node, NULL, media, unit_ctx, handler, pw);
	if (error != CSS_OK)
		return error;

	memset(saturated, 0xff, sizeof(saturated));
	state.node_data->bloom = saturated;
	state.match_only = true;
	state.match_pseudo = pseudo;

	for (i = 0; i < ctx->n_sheets && state.matched == false; i++) {
		const css_select_sheet s = ctx->sheets[i];

		if (mq__list_match(s.media, unit_ctx, media, &ctx->str) &&
				s.sheet->disabled == false) {
			error = select_from_sheet(ctx, s.sheet, s.origin,
					&state);
			if (error != CSS_OK)
				goto cleanup;
		}
	}

	*match = state.matched;

	error = CSS_OK;

cleanup:
	css_select__finalise_selection_state(&state);

	return error;
}

/* Exported function documented in libcss/select.h */
css_error css_media_query_matches(const char *query, size_t len,
		const css_unit_ctx *unit_ctx, const css_media *media,
		bool *match)
{
	lwc_string **propstrings;
	css_select_strings str;
	css_mq_query *mq = NULL;
	css_error error;

	if (query == NULL || unit_ctx == NULL || media == NULL ||
			match == NULL)
		return CSS_BADPARM;

	*match = strspn(query, " \t\n\r\f") >= len;
	if (*match)
		return CSS_OK;

	error = css__propstrings_get(&propstrings);
	if (error != CSS_OK)
		return error;

	memset(&str, 0, sizeof(str));
	error = css_select_strings_intern(&str);
	if (error != CSS_OK) {
		css__propstrings_unref();
		return error;
	}

	error = css_parse_media_query(propstrings, (const uint8_t *) query,
			len, &mq);
	if (error == CSS_OK) {
		*match = mq__list_match(mq, unit_ctx, media, &str);
		css__mq_query_destroy(mq);
	} else if (error != CSS_NOMEM) {
		error = CSS_OK;
	}

	css_select_strings_unref(&str);
	css__propstrings_unref();
	return error;
}

/** What css_stylesheet_each_font_face() goes through the rules with */
struct each_face {
	const css_unit_ctx *unit_ctx;
	const css_media *media;
	const css_select_strings *str;
	void (*found)(const css_font_face *face, void *pw);
	void *pw;
};

static void each_face_of(const css_rule *rule, const struct each_face *each)
{
	for (; rule != NULL; rule = rule->next) {
		if (rule->type == CSS_RULE_FONT_FACE) {
			const css_font_face *face =
				((const css_rule_font_face *) rule)->font_face;

			/* without both it is none (CSS Fonts 4, 4.1) */
			if (face != NULL && face->font_family != NULL &&
					face->n_srcs > 0)
				each->found(face, each->pw);
		} else if (rule->type == CSS_RULE_MEDIA) {
			const css_rule_media *group =
					(const css_rule_media *) rule;

			if (mq__list_match(group->media, each->unit_ctx,
					each->media, each->str))
				each_face_of(group->first_child, each);
		} else if (rule->type == CSS_RULE_IMPORT) {
			const css_rule_import *import =
					(const css_rule_import *) rule;

			if (import->sheet != NULL && mq__list_match(
					import->media, each->unit_ctx,
					each->media, each->str))
				each_face_of(import->sheet->rule_list, each);
		}
	}
}

/* Exported function documented in libcss/select.h */
css_error css_stylesheet_each_font_face(const css_stylesheet *sheet,
		const css_unit_ctx *unit_ctx, const css_media *media,
		void (*found)(const css_font_face *face, void *pw), void *pw)
{
	css_select_strings str;
	const struct each_face each = { unit_ctx, media, &str, found, pw };
	css_error error;

	if (sheet == NULL || unit_ctx == NULL || media == NULL || found == NULL)
		return CSS_BADPARM;

	memset(&str, 0, sizeof(str));
	error = css_select_strings_intern(&str);
	if (error == CSS_OK)
		each_face_of(sheet->rule_list, &each);
	css_select_strings_unref(&str);
	return error;
}

/**
 * Destroy a selection result set
 *
 * \param results  Result set to destroy
 * \return CSS_OK on success, appropriate error otherwise
 */
css_error css_select_results_destroy(css_select_results *results)
{
	uint32_t i;

	if (results == NULL)
		return CSS_BADPARM;

	if (results->count > 0) {
		results->count--;
		return CSS_OK;
	}

	for (i = 0; i < CSS_PSEUDO_ELEMENT_COUNT; i++) {
		if (results->styles[i] != NULL)
			css_computed_style_destroy(results->styles[i]);
	}
	css_custom_properties_unref(results->custom);

	free(results);

	return CSS_OK;
}

/* Exported function documented in public select.h header. */
css_select_results *css_select_results_ref(css_select_results *results)
{
	results->count++;
	return results;
}

/* Exported function documented in public select.h header. */
css_error css_select_results_from_node_data(const void *libcss_node_data,
		css_custom_properties *inherited,
		css_select_results **results)
{
	const struct css_node_data *node_data = libcss_node_data;
	uint32_t i;

	if (results == NULL)
		return CSS_BADPARM;
	*results = NULL;
	if (node_data == NULL || node_data->partial.styles[
			CSS_PSEUDO_ELEMENT_NONE] == NULL ||
			(node_data->uses_custom &&
			node_data->inherited != inherited))
		return CSS_OK;

	*results = calloc(1, sizeof(css_select_results));
	if (*results == NULL)
		return CSS_NOMEM;
	for (i = 0; i < CSS_PSEUDO_ELEMENT_COUNT; i++)
		(*results)->styles[i] = css__computed_style_ref(
				node_data->partial.styles[i]);
	(*results)->custom = css_custom_properties_ref(
			node_data->uses_custom ? node_data->partial.custom :
			inherited);
	return CSS_OK;
}

/* Exported function documented in public select.h header. */
css_error css_select_ctx_forget_shared(css_select_ctx *ctx)
{
	if (ctx == NULL)
		return CSS_BADPARM;
	css__layers_forget(&ctx->layers);
	if (ctx->share != NULL)
		css__share_forget(ctx->share);
	css__forget_composed();
	return CSS_OK;
}

/* Exported function documented in public select.h header. */
css_error css_select_ctx_name_scope(css_select_ctx *ctx,
		css_select_name_type type, lwc_string *name, uint32_t *scope)
{
	css_error error;

	if (ctx == NULL || name == NULL || scope == NULL)
		return CSS_BADPARM;

	error = css__ensure_scopes(ctx);
	if (error == CSS_OK)
		*scope = css__scope_map_find(ctx->scopes, type, name);
	return error;
}

/* Exported function documented in public select.h header. */
css_error css_select_ctx_relative(css_select_ctx *ctx, bool *any,
		bool *siblings)
{
	css_error error;

	if (ctx == NULL || any == NULL || siblings == NULL)
		return CSS_BADPARM;

	error = css__ensure_scopes(ctx);
	if (error == CSS_OK)
		css__scope_map_relative(ctx->scopes, any, siblings);
	return error;
}

/* Exported function documented in libcss/select.h */
css_error css_select_ctx_order_matters(css_select_ctx *ctx, bool *matters)
{
	css_error error;

	if (ctx == NULL || matters == NULL)
		return CSS_BADPARM;

	error = css__ensure_scopes(ctx);
	if (error == CSS_OK)
		*matters = css__scope_map_order_matters(ctx->scopes);
	return error;
}

/**
 * Search a selection context for defined font faces
 *
 * \param ctx          Selection context
 * \param media        Currently active media spec
 * \param unit_ctx     Current unit conversion context.
 * \param font_family  Font family to search for
 * \param result       Pointer to location to receive result
 * \return CSS_OK on success, appropriate error otherwise.
 */
css_error css_select_font_faces(css_select_ctx *ctx,
		const css_media *media,
		const css_unit_ctx *unit_ctx,
		lwc_string *font_family,
		css_select_font_faces_results **result)
{
	uint32_t i;
	css_error error;
	css_select_font_faces_state state;
	uint32_t n_font_faces;

	if (ctx == NULL || font_family == NULL || result == NULL)
		return CSS_BADPARM;

	memset(&state, 0, sizeof(css_select_font_faces_state));
	state.font_family = font_family;
	state.media = media;
	state.unit_ctx = unit_ctx;

	/* Iterate through the top-level stylesheets, selecting font-faces
	 * from those which apply to our current media requirements and
	 * are not disabled */
	for (i = 0; i < ctx->n_sheets; i++) {
		const css_select_sheet s = ctx->sheets[i];

		if (mq__list_match(s.media, unit_ctx, media, &ctx->str) &&
				s.sheet->disabled == false) {
			error = select_font_faces_from_sheet(s.sheet,
					s.origin, &state, &ctx->str);
			if (error != CSS_OK)
				goto cleanup;
		}
	}

	n_font_faces = state.ua_font_faces.count +
			state.user_font_faces.count +
			state.author_font_faces.count;


	if (n_font_faces > 0) {
		/* We found some matching faces.  Make a results structure with
		 * the font faces in priority order. */
		css_select_font_faces_results *results;

		results = malloc(sizeof(css_select_font_faces_results));
		if (results == NULL) {
			error = CSS_NOMEM;
			goto cleanup;
		}

		results->font_faces = malloc(
				n_font_faces * sizeof(css_font_face *));
		if (results->font_faces == NULL) {
			free(results);
			error = CSS_NOMEM;
			goto cleanup;
		}

		results->n_font_faces = n_font_faces;

		i = 0;
		if (state.ua_font_faces.count != 0) {
			memcpy(results->font_faces,
					state.ua_font_faces.font_faces,
					sizeof(css_font_face *) *
						state.ua_font_faces.count);

			i += state.ua_font_faces.count;
		}

		if (state.user_font_faces.count != 0) {
			memcpy(results->font_faces + i,
					state.user_font_faces.font_faces,
					sizeof(css_font_face *) *
						state.user_font_faces.count);
			i += state.user_font_faces.count;
		}

		if (state.author_font_faces.count != 0) {
			memcpy(results->font_faces + i,
					state.author_font_faces.font_faces,
					sizeof(css_font_face *) *
						state.author_font_faces.count);
		}

		*result = results;
	}

	error = CSS_OK;

cleanup:
	if (state.ua_font_faces.count != 0)
		free(state.ua_font_faces.font_faces);

	if (state.user_font_faces.count != 0)
		free(state.user_font_faces.font_faces);

	if (state.author_font_faces.count != 0)
		free(state.author_font_faces.font_faces);

	return error;
}

/**
 * Destroy a font-face result set
 *
 * \param results  Result set to destroy
 * \return CSS_OK on success, appropriate error otherwise
 */
css_error css_select_font_faces_results_destroy(
		css_select_font_faces_results *results)
{
	if (results == NULL)
		return CSS_BADPARM;

	if (results->font_faces != NULL) {
		/* Don't destroy the individual css_font_faces, they're owned
		   by their respective sheets */
		free(results->font_faces);
	}

	free(results);

	return CSS_OK;
}

/******************************************************************************
 * Selection engine internals below here                                      *
 ******************************************************************************/


css_error set_hint(css_select_state *state, css_hint *hint)
{
	uint32_t prop = hint->prop;
	prop_state *existing = &state->props[prop][CSS_PSEUDO_ELEMENT_NONE];
	css_error error;

	/* Hint defined -- set it in the result */
	error = prop_dispatch[prop].set_from_hint(hint, state->computed);
	if (error != CSS_OK)
		return error;

	/* Keep selection state in sync with reality */
	existing->set = 1;
	existing->specificity = 0;
	existing->layer = 0;
	existing->origin = CSS_ORIGIN_AUTHOR;
	existing->important = 0;
	existing->explicit_default = (hint->status == 0) ?
			FLAG_VALUE_INHERIT : FLAG_VALUE__NONE;

	return CSS_OK;
}

css_error set_initial(css_select_state *state,
		uint32_t prop, css_pseudo_element pseudo,
		bool is_root)
{
	css_error error;

	/* Do nothing if this property is inherited (the default state
	 * of a clean computed style is for everything to be set to inherit)
	 *
	 * If the node is tree root and we're dealing with the base element,
	 * everything should be defaulted.
	 */
	if (state->props[prop][pseudo].explicit_default == FLAG_VALUE_INITIAL ||
			prop_dispatch[prop].inherited == false ||
			(pseudo == CSS_PSEUDO_ELEMENT_NONE && is_root)) {
		error = prop_dispatch[prop].initial(state);
		if (error != CSS_OK)
			return error;
	}

	return CSS_OK;
}

#define IMPORT_STACK_SIZE 256

css_error select_from_sheet(css_select_ctx *ctx, const css_stylesheet *sheet,
		css_origin origin, css_select_state *state)
{
	const css_stylesheet *s = sheet;
	const css_rule *rule = s->rule_list;
	uint32_t sp = 0;
	const css_rule *import_stack[IMPORT_STACK_SIZE];

	do {
		/* Find first non-charset rule, if we're at the list head */
		if (rule == s->rule_list) {
			while (rule != NULL && css__rule_goes_first(rule))
				rule = rule->next;
		}

		if (rule != NULL && css__rule_goes_first(rule)) {
			rule = rule->next;
		} else if (rule != NULL && rule->type == CSS_RULE_IMPORT) {
			/* Current rule is an import */
			const css_rule_import *import =
					(const css_rule_import *) rule;

			if (import->sheet != NULL &&
					mq__list_match(import->media,
							state->unit_ctx,
							state->media,
							&ctx->str)) {
				/* It's applicable, so process it */
				if (sp >= IMPORT_STACK_SIZE)
					return CSS_NOMEM;

				import_stack[sp++] = rule;

				s = import->sheet;
				rule = s->rule_list;
			} else {
				/* Not applicable; skip over it */
				rule = rule->next;
			}
		} else {
			/* Gone past import rules in this sheet */
			css_error error;

			/* Process this sheet */
			state->sheet = s;
			state->current_origin = origin;

			error = match_selectors_in_sheet(ctx, s, state);
			if (error != CSS_OK)
				return error;

			/* Find next sheet to process */
			if (sp > 0) {
				sp--;
				rule = import_stack[sp]->next;
				s = import_stack[sp]->parent;
			} else {
				s = NULL;
			}
		}
	} while (s != NULL);

	return CSS_OK;
}

static css_error _select_font_face_from_rule(
		const css_rule_font_face *rule, css_origin origin,
		css_select_font_faces_state *state,
		const css_select_strings *str)
{
	if (rule->font_face != NULL &&
			mq_rule_good_for_media((const css_rule *) rule,
			state->unit_ctx, state->media, str)) {
		bool correct_family = false;

		if (lwc_string_isequal(
				rule->font_face->font_family,
				state->font_family,
				&correct_family) == lwc_error_ok &&
				correct_family) {
			css_select_font_faces_list *faces = NULL;
			const css_font_face **new_faces;
			uint32_t index;
			size_t new_size;

			switch (origin) {
				case CSS_ORIGIN_UA:
					faces = &state->ua_font_faces;
					break;
				case CSS_ORIGIN_USER:
					faces = &state->user_font_faces;
					break;
				case CSS_ORIGIN_AUTHOR:
					faces = &state->author_font_faces;
					break;
			}

			index = faces->count++;
			new_size = faces->count * sizeof(css_font_face *);

			new_faces = realloc(faces->font_faces, new_size);
			if (new_faces == NULL) {
				return CSS_NOMEM;
			}
			faces->font_faces = new_faces;

			faces->font_faces[index] = rule->font_face;
		}
	}

	return CSS_OK;
}

static css_error select_font_faces_from_sheet(
		const css_stylesheet *sheet,
		css_origin origin,
		css_select_font_faces_state *state,
		const css_select_strings *str)
{
	const css_stylesheet *s = sheet;
	const css_rule *rule = s->rule_list;
	uint32_t sp = 0;
	const css_rule *import_stack[IMPORT_STACK_SIZE];

	do {
		/* Find first non-charset rule, if we're at the list head */
		if (rule == s->rule_list) {
			while (rule != NULL && rule->type == CSS_RULE_CHARSET)
				rule = rule->next;
		}

		if (rule != NULL && rule->type == CSS_RULE_IMPORT) {
			/* Current rule is an import */
			const css_rule_import *import =
					(const css_rule_import *) rule;

			if (import->sheet != NULL &&
					mq__list_match(import->media,
							state->unit_ctx,
							state->media,
							str)) {
				/* It's applicable, so process it */
				if (sp >= IMPORT_STACK_SIZE)
					return CSS_NOMEM;

				import_stack[sp++] = rule;

				s = import->sheet;
				rule = s->rule_list;
			} else {
				/* Not applicable; skip over it */
				rule = rule->next;
			}
		} else if (rule != NULL && rule->type == CSS_RULE_FONT_FACE) {
			css_error error;

			error = _select_font_face_from_rule(
					(const css_rule_font_face *) rule,
					origin, state, str);

			if (error != CSS_OK)
				return error;

			rule = rule->next;
		} else if (rule == NULL) {
			/* Find next sheet to process */
			if (sp > 0) {
				sp--;
				rule = import_stack[sp]->next;
				s = import_stack[sp]->parent;
			} else {
				s = NULL;
			}
		} else {
			rule = rule->next;
		}
	} while (s != NULL);

	return CSS_OK;
}

#undef IMPORT_STACK_SIZE

static inline bool _selectors_pending(const css_selector **node,
		const css_selector **id, const css_selector ***classes,
		uint32_t n_classes, const css_selector **univ)
{
	bool pending = false;
	uint32_t i;

	pending |= *node != NULL;
	pending |= *id != NULL;
	pending |= *univ != NULL;

	if (classes != NULL && n_classes > 0) {
		for (i = 0; i < n_classes; i++)
			pending |= *(classes[i]) != NULL;
	}

	return pending;
}

static inline bool _selector_less_specific(const css_selector *ref,
		const css_selector *cand)
{
	bool result = true;

	if (cand == NULL)
		return false;

	if (ref == NULL)
		return true;

	/* Sort by specificity */
	if (cand->specificity < ref->specificity) {
		result = true;
	} else if (ref->specificity < cand->specificity) {
		result = false;
	} else {
		/* Then by rule index -- earliest wins */
		if (cand->rule->index < ref->rule->index)
			result = true;
		else
			result = false;
	}

	return result;
}

static const css_selector *_selector_next(const css_selector **node,
		const css_selector **id, const css_selector ***classes,
		uint32_t n_classes, const css_selector **univ,
		css_select_rule_source *src)
{
	const css_selector *ret = NULL;

	if (_selector_less_specific(ret, *node)) {
		ret = *node;
		src->source = CSS_SELECT_RULE_SRC_ELEMENT;
	}

	if (_selector_less_specific(ret, *id)) {
		ret = *id;
		src->source = CSS_SELECT_RULE_SRC_ID;
	}

	if (_selector_less_specific(ret, *univ)) {
		ret = *univ;
		src->source = CSS_SELECT_RULE_SRC_UNIVERSAL;
	}

	if (classes != NULL && n_classes > 0) {
		uint32_t i;

		for (i = 0; i < n_classes; i++) {
			if (_selector_less_specific(ret, *(classes[i]))) {
				ret = *(classes[i]);
				src->source = CSS_SELECT_RULE_SRC_CLASS;
				src->class = i;
			}
		}
	}

	return ret;
}

css_error match_selectors_in_sheet(css_select_ctx *ctx,
		const css_stylesheet *sheet, css_select_state *state)
{
	static const css_selector *empty_selector = NULL;
	const uint32_t n_classes = state->n_classes;
	uint32_t i = 0;
	const css_selector **node_selectors = &empty_selector;
	css_selector_hash_iterator node_iterator;
	const css_selector **id_selectors = &empty_selector;
	css_selector_hash_iterator id_iterator;
	const css_selector ***class_selectors = NULL;
	css_selector_hash_iterator class_iterator;
	const css_selector **univ_selectors = &empty_selector;
	css_selector_hash_iterator univ_iterator;
	css_select_rule_source src = { CSS_SELECT_RULE_SRC_ELEMENT, 0 };
	struct css_hash_selection_requirments req;
	css_error error;

	/* Set up general selector chain requirments */
	req.media = state->media;
	req.unit_ctx = state->unit_ctx;
	req.node_bloom = state->node_data->bloom;
	req.str = &ctx->str;

	/* Find hash chain that applies to current node */
	req.qname = state->element;
	error = css__selector_hash_find(sheet->selectors,
			&req, &node_iterator,
			&node_selectors);
	if (error != CSS_OK)
		goto cleanup;

	if (state->classes != NULL && n_classes > 0) {
		/* Find hash chains for node classes */
		class_selectors = malloc(n_classes * sizeof(css_selector **));
		if (class_selectors == NULL) {
			error = CSS_NOMEM;
			goto cleanup;
		}

		for (i = 0; i < n_classes; i++) {
			req.class = state->classes[i];
			error = css__selector_hash_find_by_class(
					sheet->selectors, &req,
					&class_iterator, &class_selectors[i]);
			if (error != CSS_OK)
				goto cleanup;
		}
	}

	if (state->id != NULL) {
		/* Find hash chain for node ID */
		req.id = state->id;
		error = css__selector_hash_find_by_id(sheet->selectors,
				&req, &id_iterator, &id_selectors);
		if (error != CSS_OK)
			goto cleanup;
	}

	/* Find hash chain for universal selector */
	error = css__selector_hash_find_universal(sheet->selectors, &req,
			&univ_iterator, &univ_selectors);
	if (error != CSS_OK)
		goto cleanup;

	/* Process matching selectors, if any */
	while (_selectors_pending(node_selectors, id_selectors,
			class_selectors, n_classes, univ_selectors)) {
		const css_selector *selector;

		/* Selectors must be matched in ascending order of specificity
		 * and rule index. (c.f. css__outranks_existing())
		 *
		 * Pick the least specific/earliest occurring selector.
		 */
		selector = _selector_next(node_selectors, id_selectors,
				class_selectors, n_classes, univ_selectors,
				&src);

		/* We know there are selectors pending, so should have a
		 * selector here */
		assert(selector != NULL);

		/* Match and handle the selector chain */
		error = match_selector_chain(ctx, selector, state);
		if (error != CSS_OK || state->matched)
			goto cleanup;

		/* Advance to next selector in whichever chain we extracted
		 * the processed selector from. */
		switch (src.source) {
		case CSS_SELECT_RULE_SRC_ELEMENT:
			error = node_iterator(&req, node_selectors,
					&node_selectors);
			break;

		case CSS_SELECT_RULE_SRC_ID:
			error = id_iterator(&req, id_selectors,
					&id_selectors);
			break;

		case CSS_SELECT_RULE_SRC_UNIVERSAL:
			error = univ_iterator(&req, univ_selectors,
					&univ_selectors);
			break;

		case CSS_SELECT_RULE_SRC_CLASS:
			req.class = state->classes[src.class];
			error = class_iterator(&req, class_selectors[src.class],
					&class_selectors[src.class]);
			break;
		}

		if (error != CSS_OK)
			goto cleanup;
	}

	error = CSS_OK;
cleanup:
	if (class_selectors != NULL)
		free(class_selectors);

	return error;
}

static void update_reject_cache(css_select_state *state,
		css_combinator comb, const css_selector *s)
{
	const css_selector_detail *detail = &s->data;
	const css_selector_detail *next_detail = NULL;

	if (detail->next)
		next_detail = detail + 1;

	if (state->next_reject < state->reject_cache ||
			comb != CSS_COMBINATOR_ANCESTOR ||
			next_detail == NULL ||
			next_detail->next != 0 ||
			(next_detail->type != CSS_SELECTOR_CLASS &&
			 next_detail->type != CSS_SELECTOR_ID))
		return;

	/* Insert */
	state->next_reject->type = next_detail->type;
	state->next_reject->value = next_detail->qname.name;
	state->next_reject--;
}

/** How the rest of a selector chain fared from a node it was tried at */
enum chain_result {
	CHAIN_MATCHES,
	/** Not from here; another node the combinator leads to may do */
	CHAIN_FAILS_HERE,
	/** Not from here nor from any earlier sibling of here */
	CHAIN_FAILS_SIBLINGS,
	/** Not from here nor from any ancestor of here */
	CHAIN_FAILS
};

/** Match ":host" at the head of a chain for a node in the shadow tree */
static css_error match_host_above(css_select_ctx *ctx, css_combinator comb,
		const css_selector *selector, css_select_state *state,
		void *node, enum chain_result *result)
{
	void *n = node, *parent = NULL, *host = NULL, *had = state->host;
	bool match = false;
	css_error error;

	*result = CHAIN_FAILS;
	/* it has neither ancestors nor siblings here */
	if (selector->data.comb != CSS_COMBINATOR_NONE ||
			(comb != CSS_COMBINATOR_ANCESTOR &&
			comb != CSS_COMBINATOR_PARENT))
		return CSS_OK;
	while (true) {
		error = state->handler->parent_node(state->pw, n, &parent);
		if (error != CSS_OK)
			return error;
		if (parent == NULL)
			break;
		if (comb == CSS_COMBINATOR_PARENT) {
			*result = CHAIN_FAILS_HERE;
			return CSS_OK;
		}
		n = parent;
	}
	error = state->handler->node_shadow_host(state->pw, n, &host);
	if (error != CSS_OK || host == NULL)
		return error;
	state->host = host;
	error = match_compound(ctx, host, selector, state, &match);
	state->host = had;
	if (match)
		*result = CHAIN_MATCHES;
	return error;
}

/**
 * Match the combinators of a chain from a node whose compound matched
 *
 * \param ctx           Selection context
 * \param s             The selector that matched at node
 * \param subject       Whether s is the subject (the chain's first selector)
 * \param may_optimise  Whether the combinators so far were all ancestor or
 *                      parent ones, so that the reject cache holds
 * \param state         Selection state
 * \param node          The node
 * \param result        Updated with how the chain fared
 * \return CSS_OK on success, appropriate error otherwise.
 *
 * The nearest node a compound matches need not be the one from which the
 * rest of the chain matches, so an ancestor or general sibling combinator
 * tries each candidate in turn. The result says which other candidates are
 * then pointless, which keeps the work polynomial in the size of the tree.
 */
static css_error match_combinators(css_select_ctx *ctx, const css_selector *s,
		bool subject, bool may_optimise, css_select_state *state,
		void *node, enum chain_result *result)
{
	const css_combinator comb = s->data.comb;
	bool first = true;
	void *from = node;

	if (comb == CSS_COMBINATOR_NONE) {
		*result = CHAIN_MATCHES;
		return CSS_OK;
	}

	if (state->handler->node_shadow_host != NULL &&
			css__host_detail(s->combinator) != NULL)
		return match_host_above(ctx, comb, s->combinator, state, node,
				result);

	may_optimise &= (comb == CSS_COMBINATOR_ANCESTOR ||
			comb == CSS_COMBINATOR_PARENT);

	while (true) {
		bool rejected_by_cache = false;
		void *next_node = NULL;
		css_error error;

		if (s->combinator->data.qname.name != ctx->str.universal) {
			error = match_named_combinator(ctx, comb,
					s->combinator, state, from, &next_node);
		} else {
			error = match_universal_combinator(ctx, comb,
					s->combinator, state, from,
					may_optimise, &rejected_by_cache,
					&next_node);
			if (error == CSS_OK && next_node == NULL &&
					may_optimise && subject && first &&
					rejected_by_cache == false) {
				update_reject_cache(state, comb,
						s->combinator);
			}
		}
		if (error != CSS_OK)
			return error;

		if (next_node == NULL) {
			/* No candidate is left */
			switch (comb) {
			case CSS_COMBINATOR_ANCESTOR:
				*result = CHAIN_FAILS;
				break;
			case CSS_COMBINATOR_GENERIC_SIBLING:
				*result = CHAIN_FAILS_SIBLINGS;
				break;
			case CSS_COMBINATOR_PARENT:
				/* Siblings have the same parent */
				*result = CHAIN_FAILS_SIBLINGS;
				break;
			default:
				*result = CHAIN_FAILS_HERE;
				break;
			}
			return CSS_OK;
		}

		error = match_combinators(ctx, s->combinator, false,
				may_optimise, state, next_node, result);
		if (error != CSS_OK)
			return error;

		if (*result == CHAIN_MATCHES || *result == CHAIN_FAILS)
			return CSS_OK;

		switch (comb) {
		case CSS_COMBINATOR_PARENT:
			*result = CHAIN_FAILS_SIBLINGS;
			return CSS_OK;
		case CSS_COMBINATOR_SIBLING:
			return CSS_OK;
		case CSS_COMBINATOR_GENERIC_SIBLING:
			if (*result == CHAIN_FAILS_SIBLINGS)
				return CSS_OK;
			break;
		default:
			break;
		}

		first = false;
		from = next_node;
	}
}

/**
 * Whether the containers of an element are as the @container rules around a
 * rule ask
 */
static css_error match_containers(css_select_ctx *ctx, const css_rule *rule,
		css_pseudo_element pseudo, css_select_state *state,
		bool *match)
{
	*match = true;
	for (; rule != NULL && *match; rule = rule->ptype !=
			CSS_RULE_PARENT_STYLESHEET ? rule->parent : NULL) {
		const css_container_query *q = rule->type == CSS_RULE_MEDIA ?
				((const css_rule_media *) rule)->container :
				NULL;
		css_container found = { NULL, false, 0, 0 };
		css_error error;

		if (q == NULL)
			continue;
		*match = false;
		if (state->handler->node_container == NULL)
			return CSS_OK;
		/* The children of one parent have the same containers, but
		 * each is its own pseudo-elements' */
		if (pseudo == CSS_PSEUDO_ELEMENT_NONE)
			state->depends_on_parent = true;
		else
			state->depends_on_siblings = true;
		error = state->handler->node_container(state->pw, state->node,
				pseudo != CSS_PSEUDO_ELEMENT_NONE, q->name,
				q->axes, match, &found);
		if (error != CSS_OK)
			return error;
		if (*match && q->query != NULL) {
			css_media size = *state->media;
			css_unit_ctx units = *state->unit_ctx;

			size.width = found.width;
			size.height = found.height;
			units.container_style = found.style;
			*match = (found.known || q->axes == 0) &&
					mq__list_match(q->query, &units, &size,
					&ctx->str);
		}
	}
	return CSS_OK;
}

css_error match_selector_chain(css_select_ctx *ctx,
		const css_selector *selector, css_select_state *state)
{
	bool match = false;
	enum chain_result result;
	css_pseudo_element pseudo;
	css_error error;

#ifdef DEBUG_CHAIN_MATCHING
	fprintf(stderr, "matching: ");
	dump_chain(selector);
	fprintf(stderr, "\n");
#endif

	/* The host is not one of the tree whose rules these are */
	if (state->from_within && (css__host_detail(selector) == NULL ||
			selector->data.comb != CSS_COMBINATOR_NONE))
		return CSS_OK;

	/* Match the details of the first selector in the chain.
	 *
	 * Note that pseudo elements will only appear as details of
	 * the first selector in the chain, as the parser will reject
	 * any selector chains containing pseudo elements anywhere
	 * else.
	 */
	error = match_details(ctx, state->node, &selector->data, state,
			&match, &pseudo);
	if (error != CSS_OK)
		return error;

	/* Details don't match, so reject selector chain */
	if (match == false)
		return CSS_OK;

	error = match_combinators(ctx, selector, true, true, state,
			state->node, &result);
	if (error != CSS_OK)
		return error;

	if (result != CHAIN_MATCHES)
		return CSS_OK;

	if (state->match_only) {
		state->matched |= state->match_pseudo ||
				(pseudo == CSS_PSEUDO_ELEMENT_NONE);
		return CSS_OK;
	}

	error = match_containers(ctx, selector->rule, pseudo, state, &match);
	if (error != CSS_OK || match == false)
		return error;

	/* If we got here, then the entire selector chain matched, so cascade */
	state->current_specificity = selector->specificity;
	state->current_layer = css__layer_of(&ctx->layers, selector->rule);
	if (state->from_within)
		state->current_layer = css__layer_within(state->current_layer);

	/* Ensure that the appropriate computed style exists */
	if (state->results->styles[pseudo] == NULL) {
		error = css__computed_style_create(
				&state->results->styles[pseudo], ctx->calc);
		if (error != CSS_OK)
			return error;
	}

	state->current_pseudo = pseudo;
	state->computed = state->results->styles[pseudo];

	return cascade_style(((css_rule_selector *) selector->rule)->style,
			state);
}

/** The outcome depends on what is beside a node; whether it matched or not */
static css_error note_sibling_test(void *node, css_select_state *state,
		css_combinator type)
{
	if (state->anchor != NULL)
		return CSS_OK;	/* the :has() itself is noted */
	if (node == state->node && type == CSS_COMBINATOR_SIBLING) {
		if (state->depends_on_previous == false) {
			state->depends_on_previous = true;
			return state->handler->sibling_node(state->pw, node,
					&state->previous);
		}
	} else if (node == state->node || node == state->previous) {
		state->depends_on_siblings = true;
	} else {
		state->depends_on_parent = true;
	}
	return CSS_OK;
}

/** The outcome depends on a pseudo class that is not part of a group's key */
static void note_test(const void *node, css_select_state *state,
		const css_selector_detail *detail, bool matched)
{
	uint32_t i;

	if (state->anchor != NULL)
		return;
	if (node == state->previous) {
		state->depends_on_siblings = true;
		return;
	}
	if (node != state->node) {
		state->depends_on_parent = true;
		return;
	}
	if (state->n_tests > CSS_SHARE_MAX_TESTS)
		return;
	for (i = 0; i < state->n_tests; i++) {
		const css_selector_detail *d = state->tests[i].detail;

		if (d->qname.name == detail->qname.name &&
				d->negate == detail->negate &&
				memcmp(&d->value, &detail->value,
						sizeof(d->value)) == 0)
			return;
	}
	if (state->n_tests < CSS_SHARE_MAX_TESTS) {
		state->tests[i].detail = detail;
		state->tests[i].matched = matched;
	}
	state->n_tests++;
}

css_error match_named_combinator(css_select_ctx *ctx, css_combinator type,
		const css_selector *selector, css_select_state *state,
		void *node, void **next_node)
{
	const css_selector_detail *detail = &selector->data;
	void *n = node;
	css_error error;

	do {
		bool match = false;

		/* Find candidate node */
		switch (type) {
		case CSS_COMBINATOR_ANCESTOR:
			error = state->handler->named_ancestor_node(state->pw,
					n, &selector->data.qname, &n);
			if (error != CSS_OK)
				return error;
			break;
		case CSS_COMBINATOR_PARENT:
			error = state->handler->named_parent_node(state->pw,
					n, &selector->data.qname, &n);
			if (error != CSS_OK)
				return error;
			break;
		case CSS_COMBINATOR_SIBLING:
			error = note_sibling_test(node, state, type);
			if (error != CSS_OK)
				return error;
			error = state->handler->named_sibling_node(state->pw,
					n, &selector->data.qname, &n);
			if (error != CSS_OK)
				return error;
			break;
		case CSS_COMBINATOR_GENERIC_SIBLING:
			error = note_sibling_test(node, state, type);
			if (error != CSS_OK)
				return error;
			error = state->handler->named_generic_sibling_node(
					state->pw, n, &selector->data.qname,
					&n);
			if (error != CSS_OK)
				return error;
		case CSS_COMBINATOR_NONE:
			break;
		}

		if (n != NULL) {
			/* Match its details */
			error = match_details(ctx, n, detail, state,
					&match, NULL);
			if (error != CSS_OK)
				return error;

			/* If we found a match, use it */
			if (match == true)
				break;

			/* For parent and sibling selectors, only adjacent
			 * nodes are valid. Thus, if we failed to match,
			 * give up. */
			if (type == CSS_COMBINATOR_PARENT ||
					type == CSS_COMBINATOR_SIBLING)
				n = NULL;
		}
	} while (n != NULL);

	*next_node = n;

	return CSS_OK;
}

css_error match_universal_combinator(css_select_ctx *ctx, css_combinator type,
		const css_selector *selector, css_select_state *state,
		void *node, bool may_optimise, bool *rejected_by_cache,
		void **next_node)
{
	const css_selector_detail *detail = &selector->data;
	const css_selector_detail *next_detail = NULL;
	void *n = node;
	css_error error;

	if (detail->next)
		next_detail = detail + 1;

	*rejected_by_cache = false;

	/* Consult reject cache first */
	if (may_optimise && (type == CSS_COMBINATOR_ANCESTOR ||
			     type == CSS_COMBINATOR_PARENT) &&
			next_detail != NULL &&
			(next_detail->type == CSS_SELECTOR_CLASS ||
			 next_detail->type == CSS_SELECTOR_ID)) {
		reject_item *reject = state->next_reject + 1;
		reject_item *last = state->reject_cache +
				N_ELEMENTS(state->reject_cache) - 1;
		bool match = false;

		while (reject <= last) {
			/* Perform pessimistic matching (may hurt quirks) */
			if (reject->type == next_detail->type &&
					lwc_string_isequal(reject->value,
						next_detail->qname.name,
						&match) == lwc_error_ok &&
				 	match) {
				/* Found it: can't match */
				*next_node = NULL;
				*rejected_by_cache = true;
				return CSS_OK;
			}

			reject++;
		}
	}

	do {
		bool match = false;

		/* Find candidate node */
		switch (type) {
		case CSS_COMBINATOR_ANCESTOR:
		case CSS_COMBINATOR_PARENT:
			error = state->handler->parent_node(state->pw, n, &n);
			if (error != CSS_OK)
				return error;
			break;
		case CSS_COMBINATOR_SIBLING:
		case CSS_COMBINATOR_GENERIC_SIBLING:
			error = note_sibling_test(node, state, type);
			if (error != CSS_OK)
				return error;
			error = state->handler->sibling_node(state->pw, n, &n);
			if (error != CSS_OK)
				return error;
			break;
		case CSS_COMBINATOR_NONE:
			break;
		}

		if (n != NULL) {
			/* Match its details */
			error = match_details(ctx, n, detail, state,
					&match, NULL);
			if (error != CSS_OK)
				return error;

			/* If we found a match, use it */
			if (match == true)
				break;

			/* For parent and sibling selectors, only adjacent
			 * nodes are valid. Thus, if we failed to match,
			 * give up. */
			if (type == CSS_COMBINATOR_PARENT ||
					type == CSS_COMBINATOR_SIBLING)
				n = NULL;
		}
	} while (n != NULL);

	*next_node = n;

	return CSS_OK;
}

css_error match_details(css_select_ctx *ctx, void *node,
		const css_selector_detail *detail, css_select_state *state,
		bool *match, css_pseudo_element *pseudo_element)
{
	css_error error;
	css_pseudo_element pseudo = CSS_PSEUDO_ELEMENT_NONE;

	/* Skip the element selector detail, which is always first.
	 * (Named elements are handled by match_named_combinator, so the
	 * element selector detail always matches here.) */
	if (detail->next)
		detail++;
	else
		detail = NULL;

	/* We match by default (if there are no details other than the element
	 * selector, then we must match) */
	*match = true;

	/** \todo Some details are easier to test than others (e.g. dashmatch
	 * actually requires looking at data rather than simply comparing
	 * pointers). Should we consider sorting the detail list such that the
	 * simpler details come first (and thus the expensive match routines
	 * can be avoided unless absolutely necessary)? */

	while (detail != NULL) {
		error = match_detail(ctx, node, detail, state, match, &pseudo);
		if (error != CSS_OK)
			return error;

		/* Detail doesn't match, so reject selector chain */
		if (*match == false)
			return CSS_OK;

		if (detail->next)
			detail++;
		else
			detail = NULL;
	}

	/* Return the applicable pseudo element, if required */
	if (pseudo_element != NULL)
		*pseudo_element = pseudo;

	return CSS_OK;
}

static inline bool match_nth(int32_t a, int32_t b, int32_t count)
{
	if (a == 0) {
		return count == b;
	} else {
		const int32_t delta = count - b;

		/* (count - b) / a is positive or (count - b) is 0 */
		if (((delta > 0) == (a > 0)) || delta == 0) {
			/* (count - b) / a is integer */
			return (delta % a == 0);
		}

		return false;
	}
}

/* documented in select.h */
css_error css__match_attribute(css_select_state *state, void *node,
		const css_selector_detail *detail, bool *match)
{
	css_error error = CSS_OK;

	switch (detail->type) {
	case CSS_SELECTOR_ATTRIBUTE:
		error = state->handler->node_has_attribute(state->pw, node,
				&detail->qname, match);
		break;
	case CSS_SELECTOR_ATTRIBUTE_EQUAL:
		error = state->handler->node_has_attribute_equal(state->pw,
				node, &detail->qname, detail->value.string,
				match);
		break;
	case CSS_SELECTOR_ATTRIBUTE_DASHMATCH:
		error = state->handler->node_has_attribute_dashmatch(state->pw,
				node, &detail->qname, detail->value.string,
				match);
		break;
	case CSS_SELECTOR_ATTRIBUTE_INCLUDES:
		error = state->handler->node_has_attribute_includes(state->pw,
				node, &detail->qname, detail->value.string,
				match);
		break;
	case CSS_SELECTOR_ATTRIBUTE_PREFIX:
		error = state->handler->node_has_attribute_prefix(state->pw,
				node, &detail->qname, detail->value.string,
				match);
		break;
	case CSS_SELECTOR_ATTRIBUTE_SUFFIX:
		error = state->handler->node_has_attribute_suffix(state->pw,
				node, &detail->qname, detail->value.string,
				match);
		break;
	case CSS_SELECTOR_ATTRIBUTE_SUBSTRING:
		error = state->handler->node_has_attribute_substring(state->pw,
				node, &detail->qname, detail->value.string,
				match);
		break;
	}
	return error;
}

/* documented in select.h */
css_error css__test_again(css_select_ctx *ctx, css_select_state *state,
		const css_selector_detail *detail, bool *match)
{
	css_pseudo_element pseudo;
	const uint32_t n_tests = state->n_tests;
	css_error error;

	error = match_detail(ctx, state->node, detail, state, match, &pseudo);
	state->n_tests = n_tests;
	return error;
}

/** Whether a node matches a selector of a list, with all that is around it */
static css_error match_in_list(css_select_ctx *ctx, void *node,
		const css_selector *selector, css_select_state *state,
		bool *match)
{
	enum chain_result result;
	css_error error;

	*match = true;
	if (selector->data.qname.name != ctx->str.universal) {
		error = state->handler->node_has_name(state->pw, node,
				&selector->data.qname, match);
		if (error != CSS_OK || *match == false)
			return error;
	}
	error = match_details(ctx, node, &selector->data, state, match, NULL);
	if (error != CSS_OK || *match == false)
		return error;
	error = match_combinators(ctx, selector, false, false, state, node,
			&result);
	*match = result == CHAIN_MATCHES;
	return error;
}

/** match_in_list() for all that is in a node, till one matches */
static css_error match_below(css_select_ctx *ctx, void *top,
		const css_selector *selector, css_select_state *state,
		bool *match)
{
	void *n = top;
	css_error error;

	*match = false;
	while (true) {
		void *next = NULL;

		error = state->handler->first_child_node(state->pw, n, &next);
		while (error == CSS_OK && next == NULL && n != top) {
			error = state->handler->next_sibling_node(state->pw, n,
					&next);
			if (error == CSS_OK && next == NULL)
				error = state->handler->parent_node(state->pw,
						n, &n);
			if (n == NULL)
				return error;
		}
		if (error != CSS_OK || next == NULL)
			return error;
		n = next;
		error = match_in_list(ctx, n, selector, state, match);
		if (error != CSS_OK || *match)
			return error;
	}
}

/** Whether a node matches a compound, whatever is around it */
static css_error match_compound(css_select_ctx *ctx, void *node,
		const css_selector *selector, css_select_state *state,
		bool *match)
{
	*match = true;
	if (selector->data.qname.name != ctx->str.universal) {
		css_error error = state->handler->node_has_name(state->pw,
				node, &selector->data.qname, match);

		if (error != CSS_OK || *match == false)
			return error;
	}
	return match_details(ctx, node, &selector->data, state, match, NULL);
}

/** Whether state->anchor has what a selector of :has() is about */
static css_error match_relative(css_select_ctx *ctx,
		const css_selector *selector, css_select_state *state,
		bool *match)
{
	const css_selector *first = selector, *second = NULL;
	const css_select_handler *h = state->handler;
	bool below, beside;
	css_error error;
	void *n = NULL;

	while (css__is_anchor(first->combinator) == false) {
		second = first;
		first = first->combinator;
	}
	beside = first->data.comb == CSS_COMBINATOR_SIBLING ||
			first->data.comb == CSS_COMBINATOR_GENERIC_SIBLING;
	/* "> a + b": b is not in what matches a */
	below = second == NULL || second->data.comb == CSS_COMBINATOR_ANCESTOR ||
			second->data.comb == CSS_COMBINATOR_PARENT;

	*match = false;
	if (beside == false && (first->data.comb == CSS_COMBINATOR_ANCESTOR ||
			below == false))
		return match_below(ctx, state->anchor, selector, state, match);

	/* Only in those beside or right below the anchor that match the first
	 * compound can the rest be: few of a page do */
	error = beside ? h->next_sibling_node(state->pw, state->anchor, &n) :
			h->first_child_node(state->pw, state->anchor, &n);
	while (error == CSS_OK && n != NULL) {
		bool leads = true;

		if (below)
			error = match_compound(ctx, n, first, state, &leads);
		if (error == CSS_OK && leads && second == NULL) {
			*match = true;
			return CSS_OK;
		}
		if (error == CSS_OK && below == false)
			error = match_in_list(ctx, n, selector, state, match);
		if (error == CSS_OK && *match == false && leads)
			error = match_below(ctx, n, selector, state, match);
		if (error != CSS_OK || *match)
			return error;
		if (first->data.comb == CSS_COMBINATOR_SIBLING && below)
			return CSS_OK;
		error = h->next_sibling_node(state->pw, n, &n);
	}
	return error;
}

static css_error match_has(css_select_ctx *ctx, void *node,
		const css_selector_list *list, css_select_state *state,
		bool *match)
{
	css_error error = CSS_OK;
	uint32_t i;

	*match = false;
	/* None is in another's list */
	assert(state->anchor == NULL);
	state->anchor = node;
	for (i = 0; i < list->n && *match == false && error == CSS_OK; i++)
		error = match_relative(ctx, list->selectors[i], state, match);
	state->anchor = NULL;
	return error;
}

/* Exported function documented in libcss/select.h */
css_error css_select_has(css_select_ctx *ctx, void *node,
		const css_selector_list *list, css_select_handler *handler,
		void *pw, bool *match)
{
	css_select_state state;

	if (ctx == NULL || node == NULL || list == NULL || handler == NULL ||
			handler->first_child_node == NULL || match == NULL)
		return CSS_BADPARM;

	/* No style is selected and nothing rejected */
	memset(&state, 0, offsetof(css_select_state, reject_cache));
	state.node = node;
	state.handler = handler;
	state.pw = pw;
	return match_has(ctx, node, list, &state, match);
}

/** Whether no sibling, or none of the same name, comes after a node */
static css_error is_last(css_select_state *state, void *node, bool same_name,
		bool *match)
{
	int32_t num_after = 0;
	css_error error;

	if (state->handler->node_is_last != NULL)
		return state->handler->node_is_last(state->pw, node, same_name,
				match);
	error = state->handler->node_count_siblings(state->pw, node, same_name,
			true, &num_after);
	if (error == CSS_OK)
		*match = (num_after == 0);
	return error;
}

css_error match_detail(css_select_ctx *ctx, void *node,
		const css_selector_detail *detail, css_select_state *state,
		bool *match, css_pseudo_element *pseudo_element)
{
	bool is_root = false;
	css_error error = CSS_OK;
	bool noted = false;	/* a test that note_test() has to know of */
	uint32_t i;

	switch (detail->type) {
	case CSS_SELECTOR_ELEMENT:
		if (detail->negate != 0) {
			/* Only need to test this inside not(), since
			 * it will have been considered as a named node
			 * otherwise. */
			error = state->handler->node_has_name(state->pw, node,
					&detail->qname, match);
		}
		break;
	case CSS_SELECTOR_CLASS:
		error = state->handler->node_has_class(state->pw, node,
				detail->qname.name, match);
		break;
	case CSS_SELECTOR_ID:
		error = state->handler->node_has_id(state->pw, node,
				detail->qname.name, match);
		break;
	case CSS_SELECTOR_PSEUDO_CLASS:
		error = state->handler->node_is_root(state->pw, node, &is_root);
		if (error != CSS_OK)
			return error;

		noted = true;
		if (is_root == false &&
				detail->qname.name == ctx->str.first_child) {
			int32_t num_before = 0;

			error = state->handler->node_count_siblings(state->pw,
					node, false, false, &num_before);
			if (error == CSS_OK)
				*match = (num_before == 0);
		} else if (is_root == false &&
				detail->qname.name == ctx->str.nth_child) {
			int32_t num_before = 0;

			error = state->handler->node_count_siblings(state->pw,
					node, false, false, &num_before);
			if (error == CSS_OK) {
				int32_t a = detail->value.nth.a;
				int32_t b = detail->value.nth.b;

				*match = match_nth(a, b, num_before + 1);
			}
		} else if (is_root == false &&
				detail->qname.name == ctx->str.nth_last_child) {
			int32_t num_after = 0;

			error = state->handler->node_count_siblings(state->pw,
					node, false, true, &num_after);
			if (error == CSS_OK) {
				int32_t a = detail->value.nth.a;
				int32_t b = detail->value.nth.b;

				*match = match_nth(a, b, num_after + 1);
			}
		} else if (is_root == false &&
				detail->qname.name == ctx->str.nth_of_type) {
			int32_t num_before = 0;

			error = state->handler->node_count_siblings(state->pw,
					node, true, false, &num_before);
			if (error == CSS_OK) {
				int32_t a = detail->value.nth.a;
				int32_t b = detail->value.nth.b;

				*match = match_nth(a, b, num_before + 1);
			}
		} else if (is_root == false &&
				detail->qname.name == ctx->str.nth_last_of_type) {
			int32_t num_after = 0;

			error = state->handler->node_count_siblings(state->pw,
					node, true, true, &num_after);
			if (error == CSS_OK) {
				int32_t a = detail->value.nth.a;
				int32_t b = detail->value.nth.b;

				*match = match_nth(a, b, num_after + 1);
			}
		} else if (is_root == false &&
				detail->qname.name == ctx->str.last_child) {
			error = is_last(state, node, false, match);
		} else if (is_root == false &&
				detail->qname.name == ctx->str.first_of_type) {
			int32_t num_before = 0;

			error = state->handler->node_count_siblings(state->pw,
					node, true, false, &num_before);
			if (error == CSS_OK)
				*match = (num_before == 0);
		} else if (is_root == false &&
				detail->qname.name == ctx->str.last_of_type) {
			error = is_last(state, node, true, match);
		} else if (is_root == false &&
				detail->qname.name == ctx->str.only_child) {
			int32_t num_before = 0;

			/* both are asked, so that the client knows of both */
			error = state->handler->node_count_siblings(state->pw,
					node, false, false, &num_before);
			if (error == CSS_OK)
				error = is_last(state, node, false, match);
			if (error == CSS_OK && num_before != 0)
				*match = false;
		} else if (is_root == false &&
				detail->qname.name == ctx->str.only_of_type) {
			int32_t num_before = 0;

			/* both are asked, so that the client knows of both */
			error = state->handler->node_count_siblings(state->pw,
					node, true, false, &num_before);
			if (error == CSS_OK)
				error = is_last(state, node, true, match);
			if (error == CSS_OK && num_before != 0)
				*match = false;
		} else if (detail->qname.name == ctx->str.root) {
			*match = is_root;
			noted = false;	/* a group is of one depth */
		} else if (detail->qname.name == ctx->str.scope) {
			/* a stylesheet's scoping root is the root */
			if (state->handler->node_is_scope != NULL)
				error = state->handler->node_is_scope(
						state->pw, node, match);
			else
				*match = is_root;
			noted = false;
		} else if (detail->qname.name == ctx->str.empty) {
			error = state->handler->node_is_empty(state->pw,
					node, match);
		} else if (detail->qname.name == ctx->str.link) {
			error = state->handler->node_is_link(state->pw,
					node, match);
			noted = false;
		} else if (detail->qname.name == ctx->str.visited) {
			error = state->handler->node_is_visited(state->pw,
					node, match);
			noted = false;
		} else if (detail->qname.name == ctx->str.hover) {
			error = state->handler->node_is_hover(state->pw,
					node, match);
			noted = false;
		} else if (detail->qname.name == ctx->str.active) {
			error = state->handler->node_is_active(state->pw,
					node, match);
			noted = false;
		} else if (detail->qname.name == ctx->str.focus) {
			error = state->handler->node_is_focus(state->pw,
					node, match);
			noted = false;
		} else if (detail->qname.name == ctx->str.defined) {
			/* where no element can be defined, all are */
			*match = true;
			if (state->handler->node_is_defined != NULL)
				error = state->handler->node_is_defined(
						state->pw, node, match);
		} else if (detail->qname.name == ctx->str.target) {
			error = state->handler->node_is_target(state->pw,
					node, match);
		} else if (detail->qname.name == ctx->str.lang) {
			error = state->handler->node_is_lang(state->pw,
					node, detail->value.string, match);
		} else if (detail->qname.name == ctx->str.enabled) {
			error = state->handler->node_is_enabled(state->pw,
					node, match);
		} else if (detail->qname.name == ctx->str.disabled) {
			error = state->handler->node_is_disabled(state->pw,
					node, match);
		} else if (detail->qname.name == ctx->str.checked) {
			error = state->handler->node_is_checked(state->pw,
					node, match);
		} else {
			*match = false;
			noted = false;
		}
		break;
	case CSS_SELECTOR_LIST:
		*match = false;
		for (i = 0; i < detail->value.list->n && *match == false &&
				error == CSS_OK; i++)
			error = match_in_list(ctx, node,
					detail->value.list->selectors[i],
					state, match);
		break;
	case CSS_SELECTOR_HAS: {
		const css_select_handler *h = state->handler;
		bool kept = false;

		noted = true;
		*match = false;
		if (h->first_child_node == NULL)
			break;
		if (h->node_kept_answer != NULL)
			error = h->node_kept_answer(state->pw, node,
					detail->value.list, &kept, match);
		if (error != CSS_OK || kept)
			break;
		error = match_has(ctx, node, detail->value.list, state, match);
		if (error == CSS_OK && h->node_has_answer != NULL)
			error = h->node_has_answer(state->pw, node,
					detail->value.list, *match);
		break;
	}
	case CSS_SELECTOR_ANCHOR:
		*match = node == state->anchor;
		break;
	case CSS_SELECTOR_HOST:
		*match = state->host != NULL && node == state->host;
		if (*match && detail->value.list->n != 0)
			error = match_in_list(ctx, node,
					detail->value.list->selectors[0],
					state, match);
		break;
	case CSS_SELECTOR_PSEUDO_ELEMENT:
		*match = true;

		if (detail->qname.name == ctx->str.first_line) {
			*pseudo_element = CSS_PSEUDO_ELEMENT_FIRST_LINE;
		} else if (detail->qname.name == ctx->str.first_letter) {
			*pseudo_element = CSS_PSEUDO_ELEMENT_FIRST_LETTER;
		} else if (detail->qname.name == ctx->str.before) {
			*pseudo_element = CSS_PSEUDO_ELEMENT_BEFORE;
		} else if (detail->qname.name == ctx->str.after) {
			*pseudo_element = CSS_PSEUDO_ELEMENT_AFTER;
		} else
			*match = false;
		break;
	default:
		error = css__match_attribute(state, node, detail, match);
		break;
	}

	/* Invert match, if the detail requests it */
	if (error == CSS_OK && detail->negate != 0)
		*match = !*match;

	if (noted)
		note_test(node, state, detail, *match);

	return error;
}

css_error cascade_style(const css_style *style, css_select_state *state)
{
	css_style s = *style;

	while (s.used > 0) {
		opcode_t op;
		css_error error;
		css_code_t opv = *s.bytecode;

		advance_bytecode(&s, sizeof(opv));

		op = getOpcode(opv);

		error = op < CSS_N_PROPERTIES ?
				prop_dispatch[op].cascade(opv, &s, state) :
				css__custom_cascade(opv, &s, state);
		if (error != CSS_OK)
			return error;
	}

	return CSS_OK;
}

bool css__outranks_existing(uint16_t op, bool important, css_select_state *state,
		enum flag_value explicit_default)
{
	prop_state *existing = &state->props[op][state->current_pseudo];

	if (state->resolving != 0) {
		/* It won when it was cascaded; now it has a value */
		if (existing->pending != state->resolving)
			return false;
		existing->explicit_default = explicit_default;
		return true;
	}
	return css__outranks(existing, important, state, explicit_default);
}

/** Compare two declarations of the same origin and importance */
static bool outranks_in_origin(const prop_state *existing, bool important,
		const css_select_state *state)
{
	const bool page = state->current_layer >= CSS_LAYER_PAGE;

	/* The style attribute is the page's too */
	if (page != (existing->layer >= CSS_LAYER_PAGE))
		return page != important;
	/* A style attribute is above all layers, important or not (Cascade 5,
	 * 6.1); the last layer wins, but of what is important the first */
	if (existing->layer != state->current_layer &&
			existing->specificity != UINT32_MAX &&
			state->current_specificity != UINT32_MAX)
		return (state->current_layer > existing->layer) != important;
	return state->current_specificity >= existing->specificity;
}

bool css__outranks(prop_state *existing, bool important,
		css_select_state *state, enum flag_value explicit_default)
{
	bool outranks = false;

	/* Sorting on origin & importance gives the following:
	 *
	 *           | UA, - | UA, i | USER, - | USER, i | AUTHOR, - | AUTHOR, i
	 *           |----------------------------------------------------------
	 * UA    , - |   S       S       Y          Y         Y           Y
	 * UA    , i |   S       S       Y          Y         Y           Y
	 * USER  , - |   -       -       S          Y         Y           Y
	 * USER  , i |   -       -       -          S         -           -
	 * AUTHOR, - |   -       -       -          Y         S           Y
	 * AUTHOR, i |   -       -       -          Y         -           S
	 *
	 * Where the columns represent the origin/importance of the property
	 * being considered and the rows represent the origin/importance of
	 * the existing property.
	 *
	 * - means that the existing property must be preserved
	 * Y means that the new property must be applied
	 * S means that the specificities of the rules must be considered.
	 *
	 * If specificities are considered, the highest specificity wins.
	 * If specificities are equal, then the rule defined last wins.
	 *
	 * We have no need to explicitly consider the ordering of rules if
	 * the specificities are the same because:
	 *
	 * a) We process stylesheets in order
	 * b) The selector hash chains within a sheet are ordered such that
	 *    more specific rules come after less specific ones and, when
	 *    specificities are identical, rules defined later occur after
	 *    those defined earlier.
	 *
	 * Therefore, where we consider specificity, below, the property
	 * currently being considered will always be applied if its specificity
	 * is greater than or equal to that of the existing property.
	 */

	if (existing->set == 0) {
		/* Property hasn't been set before, new one wins */
		outranks = true;
	} else {
		assert(CSS_ORIGIN_UA < CSS_ORIGIN_USER);
		assert(CSS_ORIGIN_USER < CSS_ORIGIN_AUTHOR);

		if (existing->origin < state->current_origin) {
			/* New origin has more weight than existing one.
			 * Thus, new property wins, except when the existing
			 * one is USER, i. */
			if (existing->important == 0 ||
					existing->origin != CSS_ORIGIN_USER) {
				outranks = true;
			}
		} else if (existing->origin == state->current_origin) {
			/* Origins are identical, consider importance, except
			 * for UA stylesheets, when specificity is always
			 * considered (as importance is meaningless) */
			if (existing->origin == CSS_ORIGIN_UA) {
				if (state->current_specificity >=
						existing->specificity) {
					outranks = true;
				}
			} else if (existing->important == 0 && important) {
				/* New is more important than old. */
				outranks = true;
			} else if (existing->important && important == false) {
				/* Old is more important than new */
			} else {
				/* Same importance, consider layers and
				 * specificity */
				if (outranks_in_origin(existing, important,
						state)) {
					outranks = true;
				}
			}
		} else {
			/* Existing origin has more weight than new one.
			 * Thus, existing property wins, except when the new
			 * one is USER, i. */
			if (state->current_origin == CSS_ORIGIN_USER &&
					important) {
				outranks = true;
			}
		}
	}

	if (outranks) {
		/* The new property is about to replace the old one.
		 * Update our state to reflect this. */
		existing->set = 1;
		existing->specificity = state->current_specificity;
		existing->layer = state->current_layer;
		existing->origin = state->current_origin;
		existing->important = important;
		existing->explicit_default = explicit_default;
		existing->pending = state->pending;
	}

	return outranks;
}

/******************************************************************************
 * Debug helpers                                                              *
 ******************************************************************************/
#ifdef DEBUG_CHAIN_MATCHING
void dump_chain(const css_selector *selector)
{
	const css_selector_detail *detail = &selector->data;

	if (selector->data.comb != CSS_COMBINATOR_NONE)
		dump_chain(selector->combinator);

	if (selector->data.comb == CSS_COMBINATOR_ANCESTOR)
		fprintf(stderr, " ");
	else if (selector->data.comb == CSS_COMBINATOR_SIBLING)
		fprintf(stderr, " + ");
	else if (selector->data.comb == CSS_COMBINATOR_PARENT)
		fprintf(stderr, " > ");

	do {
		switch (detail->type) {
		case CSS_SELECTOR_ELEMENT:
			if (lwc_string_length(detail->name) == 1 &&
				lwc_string_data(detail->name)[0] == '*' &&
					detail->next == 1) {
				break;
			}
			fprintf(stderr, "%.*s",
					(int) lwc_string_length(detail->name),
					lwc_string_data(detail->name));
			break;
		case CSS_SELECTOR_CLASS:
			fprintf(stderr, ".%.*s",
					(int) lwc_string_length(detail->name),
					lwc_string_data(detail->name));
			break;
		case CSS_SELECTOR_ID:
			fprintf(stderr, "#%.*s",
					(int) lwc_string_length(detail->name),
					lwc_string_data(detail->name));
			break;
		case CSS_SELECTOR_PSEUDO_CLASS:
		case CSS_SELECTOR_PSEUDO_ELEMENT:
			fprintf(stderr, ":%.*s",
					(int) lwc_string_length(detail->name),
					lwc_string_data(detail->name));

			if (detail->value != NULL) {
				fprintf(stderr, "(%.*s)",
					(int) lwc_string_length(detail->value),
					lwc_string_data(detail->value));
			}
			break;
		case CSS_SELECTOR_ATTRIBUTE:
			fprintf(stderr, "[%.*s]",
					(int) lwc_string_length(detail->name),
					lwc_string_data(detail->name));
			break;
		case CSS_SELECTOR_ATTRIBUTE_EQUAL:
			fprintf(stderr, "[%.*s=\"%.*s\"]",
					(int) lwc_string_length(detail->name),
					lwc_string_data(detail->name),
					(int) lwc_string_length(detail->value),
					lwc_string_data(detail->value));
			break;
		case CSS_SELECTOR_ATTRIBUTE_DASHMATCH:
			fprintf(stderr, "[%.*s|=\"%.*s\"]",
					(int) lwc_string_length(detail->name),
					lwc_string_data(detail->name),
					(int) lwc_string_length(detail->value),
					lwc_string_data(detail->value));
			break;
		case CSS_SELECTOR_ATTRIBUTE_INCLUDES:
			fprintf(stderr, "[%.*s~=\"%.*s\"]",
					(int) lwc_string_length(detail->name),
					lwc_string_data(detail->name),
					(int) lwc_string_length(detail->value),
					lwc_string_data(detail->value));
			break;
		case CSS_SELECTOR_ATTRIBUTE_PREFIX:
			fprintf(stderr, "[%.*s^=\"%.*s\"]",
					(int) lwc_string_length(detail->name),
					lwc_string_data(detail->name),
					(int) lwc_string_length(detail->value),
					lwc_string_data(detail->value));
			break;
		case CSS_SELECTOR_ATTRIBUTE_SUFFIX:
			fprintf(stderr, "[%.*s$=\"%.*s\"]",
					(int) lwc_string_length(detail->name),
					lwc_string_data(detail->name),
					(int) lwc_string_length(detail->value),
					lwc_string_data(detail->value));
			break;
		case CSS_SELECTOR_ATTRIBUTE_SUBSTRING:
			fprintf(stderr, "[%.*s*=\"%.*s\"]",
					(int) lwc_string_length(detail->name),
					lwc_string_data(detail->name),
					(int) lwc_string_length(detail->value),
					lwc_string_data(detail->value));
			break;
		}

		if (detail->next)
			detail++;
		else
			detail = NULL;
	} while (detail);
}
#endif

