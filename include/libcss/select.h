/*
 * This file is part of LibCSS
 * Licensed under the MIT License,
 *                http://www.opensource.org/licenses/mit-license.php
 * Copyright 2009 John-Mark Bell <jmb@netsurf-browser.org>
 */

#ifndef libcss_select_h_
#define libcss_select_h_

#ifdef __cplusplus
extern "C"
{
#endif

#include <libcss/errors.h>
#include <libcss/functypes.h>
#include <libcss/hint.h>
#include <libcss/types.h>
#include <libcss/computed.h>
#include <libcss/unit.h>

typedef enum css_pseudo_element {
	CSS_PSEUDO_ELEMENT_NONE         = 0,
	CSS_PSEUDO_ELEMENT_FIRST_LINE   = 1,
	CSS_PSEUDO_ELEMENT_FIRST_LETTER = 2,
	CSS_PSEUDO_ELEMENT_BEFORE       = 3,
	CSS_PSEUDO_ELEMENT_AFTER        = 4,

	CSS_PSEUDO_ELEMENT_COUNT	= 5	/**< Number of pseudo elements */
} css_pseudo_element;

/**
 * The custom properties of an element (CSS Variables 1); NULL if it has none
 *
 * Equal ones are at the same place.
 */
typedef struct css_custom_properties css_custom_properties;

/**
 * Style selection result set
 */
typedef struct css_select_results {
	/**
	 * Array of pointers to computed styles,
	 * indexed by css_pseudo_element. If there
	 * was no styling for a given pseudo element,
	 * then no computed style will be created and
	 * the corresponding pointer will be set to NULL
	 */
	css_computed_style *styles[CSS_PSEUDO_ELEMENT_COUNT];

	/** What its children inherit, owned by the results */
	css_custom_properties *custom;

	/** Owners beside the first, see css_select_results_ref() */
	uint32_t count;
} css_select_results;

/** What a name in a selector can be the name of */
typedef enum css_select_name_type {
	CSS_NAME_CLASS,
	CSS_NAME_ID,
	CSS_NAME_ATTRIBUTE,
	CSS_NAME_PSEUDO_CLASS	/**< e.g. "checked" */
} css_select_name_type;

/** Where the elements are whose style a name on an element can affect */
enum css_select_scope {
	CSS_SCOPE_SELF        = 1 << 0,
	CSS_SCOPE_DESCENDANTS = 1 << 1,
	/** The siblings after it, and their descendants */
	CSS_SCOPE_SIBLINGS    = 1 << 2,
	/** Those that are asked what they have in or after them: the answers
	 * told to node_has_answer() may be others */
	CSS_SCOPE_RELATIVE    = 1 << 3,
	/** The host of the shadow root whose sheets these are */
	CSS_SCOPE_HOST        = 1 << 4,
	/** All in that root, if the name is the host's */
	CSS_SCOPE_HOST_TREE   = 1 << 5,
	/** As CSS_SCOPE_RELATIVE, and also those below the element and after
	 * it: ":has(:is(.name .in))" */
	CSS_SCOPE_RELATIVE_BELOW = 1 << 6
};

/** The sizes of a container that a rule asks for */
enum css_container_axes {
	CSS_CONTAINER_INLINE = 1 << 0,
	CSS_CONTAINER_BLOCK  = 1 << 1
};

/** A container that was found for an element */
typedef struct css_container {
	const css_computed_style *style;
	bool known;	/**< It has been laid out, with this */
	css_fixed width, height;	/**< content box, in CSS px */
} css_container;

typedef enum css_select_handler_version {
	CSS_SELECT_HANDLER_VERSION_1 = 1
} css_select_handler_version;

typedef struct css_select_handler {
	/** ABI version of this structure */
	uint32_t handler_version;

	css_error (*node_name)(void *pw, void *node,
			css_qname *qname);
	css_error (*node_classes)(void *pw, void *node,
			lwc_string ***classes,
			uint32_t *n_classes);
	css_error (*node_id)(void *pw, void *node,
			lwc_string **id);

	css_error (*named_ancestor_node)(void *pw, void *node,
			const css_qname *qname, void **ancestor);
	css_error (*named_parent_node)(void *pw, void *node,
			const css_qname *qname, void **parent);
	css_error (*named_sibling_node)(void *pw, void *node,
			const css_qname *qname, void **sibling);
	css_error (*named_generic_sibling_node)(void *pw, void *node,
			const css_qname *qname, void **sibling);

	css_error (*parent_node)(void *pw, void *node, void **parent);
	css_error (*sibling_node)(void *pw, void *node, void **sibling);

	css_error (*node_has_name)(void *pw, void *node,
			const css_qname *qname, bool *match);
	css_error (*node_has_class)(void *pw, void *node,
			lwc_string *name, bool *match);
	css_error (*node_has_id)(void *pw, void *node,
			lwc_string *name, bool *match);
	css_error (*node_has_attribute)(void *pw, void *node,
			const css_qname *qname, bool *match);
	css_error (*node_has_attribute_equal)(void *pw, void *node,
			const css_qname *qname, lwc_string *value,
			bool *match);
	css_error (*node_has_attribute_dashmatch)(void *pw, void *node,
			const css_qname *qname, lwc_string *value,
			bool *match);
	css_error (*node_has_attribute_includes)(void *pw, void *node,
			const css_qname *qname, lwc_string *value,
			bool *match);
	css_error (*node_has_attribute_prefix)(void *pw, void *node,
			const css_qname *qname, lwc_string *value,
			bool *match);
	css_error (*node_has_attribute_suffix)(void *pw, void *node,
			const css_qname *qname, lwc_string *value,
			bool *match);
	css_error (*node_has_attribute_substring)(void *pw, void *node,
			const css_qname *qname, lwc_string *value,
			bool *match);

	css_error (*node_is_root)(void *pw, void *node, bool *match);
	css_error (*node_count_siblings)(void *pw, void *node,
			bool same_name, bool after, int32_t *count);
	css_error (*node_is_empty)(void *pw, void *node, bool *match);

	css_error (*node_is_link)(void *pw, void *node, bool *match);
	css_error (*node_is_visited)(void *pw, void *node, bool *match);
	css_error (*node_is_hover)(void *pw, void *node, bool *match);
	css_error (*node_is_active)(void *pw, void *node, bool *match);
	css_error (*node_is_focus)(void *pw, void *node, bool *match);

	css_error (*node_is_enabled)(void *pw, void *node, bool *match);
	css_error (*node_is_disabled)(void *pw, void *node, bool *match);
	css_error (*node_is_checked)(void *pw, void *node, bool *match);

	css_error (*node_is_target)(void *pw, void *node, bool *match);
	css_error (*node_is_lang)(void *pw, void *node,
			lwc_string *lang, bool *match);

	css_error (*node_presentational_hint)(void *pw, void *node,
			uint32_t *nhints, css_hint **hints);

	css_error (*ua_default_for_property)(void *pw, uint32_t property,
			css_hint *hint);

	/**
	 * Set libcss_node_data on a DOM node.
	 *
	 * Replaces any existing libcss_node_data.  If node is deleted, cloned,
	 * or its ancestors are modified, call css_libcss_node_data_handler for
	 * any non-NULL libcss_node_data.
	 *
	 * \param pw			Client data
	 * \param node			DOM node to set data for
	 * \param libcss_node_data	Data to set on node, or NULL
	 * \return CSS_OK on success, or appropriate error otherwise
	 */
	css_error (*set_libcss_node_data)(void *pw, void *node,
			void *libcss_node_data);
	/**
	 * Get libcss_node_data from a DOM node.
	 *
	 * \param pw			Client data
	 * \param node			DOM node to get data from
	 * \param libcss_node_data	Updated to node data, else set to NULL.
	 * \return CSS_OK on success, or appropriate error otherwise
	 */
	css_error (*get_libcss_node_data)(void *pw, void *node,
			void **libcss_node_data);

	/**
	 * Whether a node is the scoping root (Selectors 4, 3.3, :scope).
	 * NULL if that is the root of the document, as for stylesheets.
	 */
	css_error (*node_is_scope)(void *pw, void *node, bool *match);

	/** Whether an element is what it is to be (HTML 4.13.1, :defined).
	 * NULL if there are no custom elements. */
	css_error (*node_is_defined)(void *pw, void *node, bool *match);

	/** The first element in a node and the element after a node, or NULL;
	 * NULL if no element :has() anything */
	css_error (*first_child_node)(void *pw, void *node, void **child);
	css_error (*next_sibling_node)(void *pw, void *node, void **sibling);

	/** The host of the shadow root that a node is right below, or NULL; NULL
	 * if there are no shadow roots */
	css_error (*node_shadow_host)(void *pw, void *node, void **host);
	/** The selection context of the shadow root a node is the host of, or
	 * NULL; as above */
	css_error (*node_shadow_sheets)(void *pw, void *node,
			css_select_ctx **sheets);

	/** The answer told before for a node and a :has(), if it still holds.
	 * NULL, as the next, if they are not kept. */
	css_error (*node_kept_answer)(void *pw, void *node,
			const css_selector_list *list, bool *kept, bool *match);
	/** Told whether a node :has() one of these; the client may keep a
	 * reference to the list */
	css_error (*node_has_answer)(void *pw, void *node,
			css_selector_list *list, bool match);

	/**
	 * Find what an @container rule asks for a node (Containment 3, 3.4): the
	 * nearest element above it in the flat tree with that name, and a
	 * container-type for these sizes. The client selects styles again
	 * when the answer is another. NULL if there are no containers.
	 *
	 * \param itself  Whether it can be the node: for its pseudo-elements
	 * \param name    NULL for any
	 * \param axes    Of enum css_container_axes, or 0 for any type
	 */
	css_error (*node_container)(void *pw, void *node, bool itself,
			lwc_string *name, uint32_t axes, bool *found,
			css_container *container);

	/**
	 * Whether no element, or none of the same name, comes after a node in
	 * its parent. A client that selects styles again when siblings change
	 * is told by this that the rule does not care how many do. NULL to
	 * have node_count_siblings asked.
	 */
	css_error (*node_is_last)(void *pw, void *node, bool same_name,
			bool *match);
} css_select_handler;

/**
 * Font face selection result set
 */
typedef struct css_select_font_faces_results {
	/**
	 * Array of pointers to computed font faces.
	 */
	css_font_face **font_faces;
	uint32_t n_font_faces;
} css_select_font_faces_results;

typedef enum {
	CSS_NODE_DELETED,
	CSS_NODE_MODIFIED,
	CSS_NODE_ANCESTORS_MODIFIED,
	CSS_NODE_CLONED
} css_node_data_action;

/**
 * Handle libcss_node_data on DOM changes/deletion.
 *
 * When a DOM node is deleted, if it has libcss_node_data, call with
 * action CSS_NODE_DELETED, to ensure the libcss_node_data is not leaked.
 * Does not call handler->set_libcss_node_data.
 *
 * When a DOM node is modified, if the node has libcss_node_data,
 * call with CSS_NODE_MODIFIED.  This will result in a call to
 * handler->set_libcss_node_data for the node.
 *
 * When a DOM node's ancestors are modified, if the node has libcss_node_data,
 * call with CSS_NODE_ANCESTORS_MODIFIED.  This will result in a call to
 * handler->set_libcss_node_data for the node.
 *
 * When a DOM node with libcss_node_data is cloned, and its ancestors are
 * also clones, call with CSS_NODE_CLONED.  This will result in a call to
 * handler->set_libcss_node_data for the clone node.
 *
 * \param handler		Selection handler vtable
 * \param action		Type of node action.
 * \param pw			Client data
 * \param node			DOM node to get data from
 * \param clone_node		Clone node, or NULL
 * \param libcss_node_data	Node data (non-NULL)
 * \return CSS_OK on success, or appropriate error otherwise
 */
css_error css_libcss_node_data_handler(css_select_handler *handler,
		css_node_data_action action, void *pw, void *node,
		void *clone_node, void *libcss_node_data);

css_error css_select_ctx_create(css_select_ctx **result);
css_error css_select_ctx_destroy(css_select_ctx *ctx);

css_error css_select_ctx_append_sheet(css_select_ctx *ctx,
		const css_stylesheet *sheet,
		css_origin origin, const char *media);
css_error css_select_ctx_insert_sheet(css_select_ctx *ctx,
		const css_stylesheet *sheet, uint32_t index,
		css_origin origin, const char *media);
css_error css_select_ctx_remove_sheet(css_select_ctx *ctx,
		const css_stylesheet *sheet);

css_error css_select_ctx_count_sheets(css_select_ctx *ctx, uint32_t *count);
css_error css_select_ctx_get_sheet(css_select_ctx *ctx, uint32_t index,
		const css_stylesheet **sheet);

css_error css_select_default_style(css_select_ctx *ctx,
		css_select_handler *handler, void *pw,
		css_computed_style **style);
css_error css_select_style(css_select_ctx *ctx, void *node,
		const css_unit_ctx *unit_ctx,
		const css_media *media, const css_stylesheet *inline_style,
		css_custom_properties *inherited,
		css_select_handler *handler, void *pw,
		css_select_results **result);

css_custom_properties *css_custom_properties_ref(css_custom_properties *map);
void css_custom_properties_unref(css_custom_properties *map);

/** The value of a custom property, for free(), or NULL if it has none */
char *css_custom_property_text(const css_custom_properties *map,
		const char *name, size_t len);

/**
 * Match an element against the element rules of a selection context.
 *
 * The sheets are walked and matched as for css_select_style(); nothing is
 * computed. A selector with a pseudo-element never matches.
 *
 * \param[in]  ctx      Selection context whose sheets hold the selectors
 * \param[in]  node     Element to match
 * \param[in]  unit_ctx Current unit conversion context
 * \param[in]  media    Currently active media specification
 * \param[in]  handler  Dispatch table of handler functions
 * \param[in]  pw       Client-specific private data for handler functions
 * \param[out] match    Updated to true when a selector matches
 * \return CSS_OK on success, appropriate error otherwise
 */
css_error css_select_matches(css_select_ctx *ctx, void *node,
		const css_unit_ctx *unit_ctx,
		const css_media *media, css_select_handler *handler, void *pw,
		bool *match);

/**
 * Tell whether the sheets of a context have a say in the style of an element
 *
 * Like css_select_matches(), but a selector for a pseudo-element of it counts.
 * With a context of one sheet this finds the elements to select again when
 * that sheet comes or goes.
 */
css_error css_select_styles_node(css_select_ctx *ctx, void *node,
		const css_unit_ctx *unit_ctx,
		const css_media *media, css_select_handler *handler, void *pw,
		bool *styles);

css_error css_select_results_destroy(css_select_results *results);

/** Another owner for results, who destroys them too */
css_select_results *css_select_results_ref(css_select_results *results);

/**
 * Get the results css_select_style() had for a node last
 *
 * \param[in]  libcss_node_data  What the client keeps for libcss
 * \param[in]  inherited         The custom properties of its parent
 * \param[out] results           New results, yet to be composed; NULL if the
 *                               data holds none, or if they were selected for
 *                               other custom properties and depend on them
 * \return CSS_OK on success, appropriate error otherwise
 */
css_error css_select_results_from_node_data(const void *libcss_node_data,
		css_custom_properties *inherited,
		css_select_results **results);

/**
 * Find out whose style can depend on a name an element has or has not
 *
 * All rules count, also those for other media. Names are compared without
 * regard to case.
 *
 * \param[in]  ctx    Selection context
 * \param[in]  type   Kind of the name
 * \param[in]  name   The name
 * \param[out] scope  Updated with bits of css_select_scope, 0 if no
 *                    selector has the name
 * \return CSS_OK on success, appropriate error otherwise
 */
css_error css_select_ctx_name_scope(css_select_ctx *ctx,
		css_select_name_type type, lwc_string *name, uint32_t *scope);

/**
 * Find out whether a selector can depend on what comes before an element
 * among its siblings
 */
css_error css_select_ctx_order_matters(css_select_ctx *ctx, bool *matters);

/**
 * Find out whether a selector has :has()
 *
 * \param siblings  Updated with whether one looks beside its element
 */
css_error css_select_ctx_relative(css_select_ctx *ctx, bool *any,
		bool *siblings);

/** Whether a node :has() one of these now; asks for no kept answer */
css_error css_select_has(css_select_ctx *ctx, void *node,
		const css_selector_list *list, css_select_handler *handler,
		void *pw, bool *match);

css_selector_list *css_selector_list_ref(css_selector_list *list);
void css_selector_list_unref(css_selector_list *list);
/** Whether the rule it was of has gone */
bool css_selector_list_is_gone(const css_selector_list *list);

/**
 * Forget which styles were selected for which kinds of elements
 *
 * css_select_style() gives like elements the same styles without selecting
 * again. The client must call this between two calls of css_select_style() if
 * something in the document or in a stylesheet changed, which includes what
 * the handler says of an element.
 */
css_error css_select_ctx_forget_shared(css_select_ctx *ctx);

/**
 * Tell whether a media query list matches, as for an @media rule
 *
 * \param[in]  query    The list; empty matches, as "all" does
 * \param[in]  len      Its length in bytes
 * \param[in]  unit_ctx Current unit conversion context
 * \param[in]  media    Currently active media specification
 * \param[out] match    Updated with the answer; false for a list that does
 *                      not parse ("not all")
 * \return CSS_OK on success, appropriate error otherwise
 */
css_error css_media_query_matches(const char *query, size_t len,
		const css_unit_ctx *unit_ctx, const css_media *media,
		bool *match);

/**
 * Go through the font faces of a stylesheet that hold for a medium, also those
 * within its groups (as @media) and of the sheets it imports
 *
 * \param[in] sheet     The stylesheet
 * \param[in] unit_ctx  Unit conversion context
 * \param[in] media     Currently active media specification
 * \param[in] found     Called with each, in order; it is the sheet's
 * \param[in] pw        Passed to it
 * \return CSS_OK on success, appropriate error otherwise
 */
css_error css_stylesheet_each_font_face(const css_stylesheet *sheet,
		const css_unit_ctx *unit_ctx, const css_media *media,
		void (*found)(const css_font_face *face, void *pw), void *pw);

css_error css_select_font_faces(css_select_ctx *ctx,
		const css_media *media,
		const css_unit_ctx *unit_ctx,
		lwc_string *font_family,
		css_select_font_faces_results **result);
css_error css_select_font_faces_results_destroy(
		css_select_font_faces_results *results);

#ifdef __cplusplus
}
#endif

#endif
