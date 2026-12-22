/*
 * This file is part of LibCSS
 * Licensed under the MIT License,
 *                http://www.opensource.org/licenses/mit-license.php
 * Copyright 2009 John-Mark Bell <jmb@netsurf-browser.org>
 */

#ifndef css_select_select_h_
#define css_select_select_h_

#include <stdbool.h>
#include <stdint.h>

#include <libcss/select.h>

#include "stylesheet.h"

/**
 * Item in the reject cache (only class and id types are valid)
 */
typedef struct reject_item {
	lwc_string *value;
	css_selector_type type;
} reject_item;

typedef struct prop_state {
	uint32_t specificity;                 /* Specificity of property in result */
	unsigned int    set              : 1, /* Whether property is set in result */
	                origin           : 2, /* Origin of property in result */
	                important        : 1; /* Importance of property in result */
	enum flag_value explicit_default : 3; /* Property is set to inherit */
	unsigned int    pending          : 24; /* Declaration with var() that sets
	                                        * it (custom.h), or 0 */
	uint16_t        layer;                /* Rank of its layer (layer.h) */
} prop_state;


typedef enum css_node_flags {
	CSS_NODE_FLAGS_NONE                 = 0,
	CSS_NODE_FLAGS_HAS_HINTS            = (1 <<  0),
	CSS_NODE_FLAGS_HAS_INLINE_STYLE     = (1 <<  1),
	CSS_NODE_FLAGS_PSEUDO_CLASS_ACTIVE  = (1 <<  2),
	CSS_NODE_FLAGS_PSEUDO_CLASS_FOCUS   = (1 <<  3),
	CSS_NODE_FLAGS_PSEUDO_CLASS_HOVER   = (1 <<  4),
	CSS_NODE_FLAGS_PSEUDO_CLASS_LINK    = (1 <<  5),
	CSS_NODE_FLAGS_PSEUDO_CLASS_VISITED = (1 <<  6),
	CSS_NODE_FLAGS__PSEUDO_CLASSES_MASK =
			(CSS_NODE_FLAGS_PSEUDO_CLASS_ACTIVE |
			 CSS_NODE_FLAGS_PSEUDO_CLASS_FOCUS  |
			 CSS_NODE_FLAGS_PSEUDO_CLASS_HOVER  |
			 CSS_NODE_FLAGS_PSEUDO_CLASS_LINK   |
			 CSS_NODE_FLAGS_PSEUDO_CLASS_VISITED),
} css_node_flags;

struct css_node_data {
	css_select_results partial;
	css_bloom *bloom;
	css_node_flags flags;

	/* For sharing styles (share.h), valid in an epoch */
	uint32_t epoch;
	uint32_t serial;		/* The element's own number */
	uint32_t group;			/* Elements like it have the same */

	/* If the results depend on custom properties: on these */
	bool uses_custom;
	css_custom_properties *inherited;
};

/** A pseudo class that was tested while selecting for an element */
typedef struct css_share_test {
	const css_selector_detail *detail;
	bool matched;
} css_share_test;

/* Safety limit: styles that depend on more tests are not shared, since making
 * the tests again would take as long as selecting */
#define CSS_SHARE_MAX_TESTS 32

struct revert_data {
	prop_state props[CSS_N_PROPERTIES][CSS_PSEUDO_ELEMENT_COUNT];
	css_computed_style *style[CSS_PSEUDO_ELEMENT_COUNT];
};

/**
 * Selection state
 */
typedef struct css_select_state {
	void *node;			/* Node we're selecting for */
	const css_media *media;		/* Currently active media spec */
	const css_unit_ctx *unit_ctx;	/* Unit conversion context. */
	css_select_results *results;	/* Result set to populate */

	/** UA and user styles for handling revert property value. */
	struct revert_data *revert; /* Length: CSS_ORIGIN_AUTHOR */

	css_pseudo_element current_pseudo;	/* Current pseudo element */
	css_computed_style *computed;	/* Computed style to populate */

	css_select_handler *handler;	/* Handler functions */
	void *pw;			/* Client data for handlers */

	const css_stylesheet *sheet;	/* Current sheet being processed */

	css_origin current_origin;	/* Origin of current sheet */
	uint32_t current_specificity;	/* Specificity of current rule */
	uint16_t current_layer;		/* Rank of the layer of current rule */

	css_qname element;		/* Element we're selecting for */
	lwc_string *id;			/* Node id, if any */
	lwc_string **classes;		/* Node classes, if any */
	uint32_t n_classes;		/* Number of classes */

	reject_item *next_reject;	/* Next free slot in reject cache */

	struct css_node_data *node_data;	/* Data we'll store on node */

	/* What the outcome depends on besides the element's group */
	css_share_test tests[CSS_SHARE_MAX_TESTS];
	uint32_t n_tests;		/* More than there is room: too many */
	bool depends_on_parent;		/* On which elements are above it */
	bool depends_on_previous;	/* On the group of the one before it */
	bool depends_on_siblings;	/* On more than that */
	void *previous;			/* The element before it, if it does */
	void *host;			/* What :host matches, or NULL */
	bool from_within;		/* Its rules are looked for in the
					 * sheets of its own shadow root */
	void *anchor;			/* The one whose :has() is matched, or
					 * NULL: then nothing is noted above */

	css_custom_properties *inherited; /* Of the parent; not owned */
	struct css_custom_state *custom; /* What was found, or NULL */
	bool uses_custom;		/* The results depend on them */
	const css_stylesheet *declaring; /* Whose declaration is looked at */
	uint32_t pending;		/* Its number, if it has var() */
	uint32_t resolving;		/* Number of the one being applied */

	bool match_only;		/* Stop at a match; compute no style */
	bool match_pseudo;		/* match_only: for a pseudo-element too */
	bool matched;			/* match_only: a selector matched */

	/* Not cleared with the rest, as most elements do without */
	reject_item reject_cache[128];	/* Reject cache (filled from end) */
	prop_state props[CSS_N_PROPERTIES][CSS_PSEUDO_ELEMENT_COUNT];
} css_select_state;

static inline void advance_bytecode(css_style *style, uint32_t n_bytes)
{
	style->used -= (n_bytes / sizeof(css_code_t));
	style->bytecode = style->bytecode + (n_bytes / sizeof(css_code_t));
}

/** Test an attribute selector on a node, as if it was not negated */
css_error css__match_attribute(css_select_state *state, void *node,
		const css_selector_detail *detail, bool *match);

/** Test a pseudo class on the node being selected for, without noting it */
css_error css__test_again(css_select_ctx *ctx, css_select_state *state,
		const css_selector_detail *detail, bool *match);

/** Whether a declaration outranks what is known of a property, which is then
 * known of the new one */
bool css__outranks(prop_state *existing, bool important,
		css_select_state *state, enum flag_value explicit_default);
bool css__outranks_existing(uint16_t op, bool important,
		css_select_state *state, enum flag_value explicit_default);

#endif

