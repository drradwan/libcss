/*
 * This file is part of LibCSS.
 * Licensed under the MIT License,
 *		  http://www.opensource.org/licenses/mit-license.php
 * Copyright 2008 John-Mark Bell <jmb@netsurf-browser.org>
 */

#ifndef css_stylesheet_h_
#define css_stylesheet_h_

#include <inttypes.h>
#include <stdio.h>

#include <libwapcaplet/libwapcaplet.h>

#include <libcss/errors.h>
#include <libcss/functypes.h>
#include <libcss/stylesheet.h>
#include <libcss/types.h>

#include "bytecode/bytecode.h"
#include "parse/parse.h"
#include "parse/mq.h"
#include "select/hash.h"

#include <libcss/om.h>
typedef struct css_selector css_selector;

typedef struct css_style {
	css_code_t *bytecode;	      /**< Pointer to bytecode */
	uint32_t used;		      /**< number of code entries used */
	uint32_t allocated;	      /**< number of allocated code entries */
	struct css_stylesheet *sheet; /**< containing sheet */
} css_style;

typedef enum css_selector_type {
	CSS_SELECTOR_ELEMENT,
	CSS_SELECTOR_CLASS,
	CSS_SELECTOR_ID,
	CSS_SELECTOR_PSEUDO_CLASS,
	CSS_SELECTOR_PSEUDO_ELEMENT,
	CSS_SELECTOR_ATTRIBUTE,
	CSS_SELECTOR_ATTRIBUTE_EQUAL,
	CSS_SELECTOR_ATTRIBUTE_DASHMATCH,
	CSS_SELECTOR_ATTRIBUTE_INCLUDES,
	CSS_SELECTOR_ATTRIBUTE_PREFIX,
	CSS_SELECTOR_ATTRIBUTE_SUFFIX,
	CSS_SELECTOR_ATTRIBUTE_SUBSTRING,
	CSS_SELECTOR_LIST,	/**< :is(), :where(), or :not() if negated */
	CSS_SELECTOR_HAS,	/**< :has(): the list's selectors begin with an
				 * anchor, which stands for the element */
	CSS_SELECTOR_ANCHOR,
	CSS_SELECTOR_HOST	/**< :host, or :host() if its list has one */
} css_selector_type;

typedef enum css_combinator {
	CSS_COMBINATOR_NONE,
	CSS_COMBINATOR_ANCESTOR,
	CSS_COMBINATOR_PARENT,
	CSS_COMBINATOR_SIBLING,
	CSS_COMBINATOR_GENERIC_SIBLING
} css_combinator;

typedef enum css_selector_detail_value_type {
	CSS_SELECTOR_DETAIL_VALUE_STRING,
	CSS_SELECTOR_DETAIL_VALUE_NTH,
	CSS_SELECTOR_DETAIL_VALUE_LIST
} css_selector_detail_value_type;

/** Selectors of which one has to match (Selectors 4, 4.2 to 4.4) */
struct css_selector_list {
	uint32_t refcnt;
	uint32_t specificity;		/**< What it adds to its selector's */
	bool gone;			/**< Its rule has: only clients that
					 * keep answers have references */
	uint32_t n;			/**< May be 0: then nothing matches */
	css_selector **selectors;
};

typedef union css_selector_detail_value {
	lwc_string *string;		/**< Interned string, or NULL */
	struct {
		int32_t a;
		int32_t b;
	} nth;				/**< Data for x = an + b */
	css_selector_list *list;	/**< With a reference */
} css_selector_detail_value;

typedef struct css_selector_detail {
	css_qname qname;			/**< Interned name */
	css_selector_detail_value value;	/**< Detail value */

	unsigned int type       : 4,		/**< Type of selector */
		     comb       : 3,		/**< Type of combinator */
		     next       : 1,		/**< Another selector detail
						 * follows */
		     value_type : 2,		/**< Type of value field */
		     negate     : 1;		/**< Detail match is inverted */
} css_selector_detail;

struct css_selector {
	css_selector *combinator;		/**< Combining selector */

	css_rule *rule;				/**< Owning rule */

#define CSS_SPECIFICITY_A 0x01000000
#define CSS_SPECIFICITY_B 0x00010000
#define CSS_SPECIFICITY_C 0x00000100
#define CSS_SPECIFICITY_D 0x00000001
	uint32_t specificity;			/**< Specificity of selector */

	css_selector_detail data;		/**< Selector data */
};

typedef enum css_rule_type {
	CSS_RULE_UNKNOWN,
	CSS_RULE_SELECTOR,
	CSS_RULE_CHARSET,
	CSS_RULE_IMPORT,
	CSS_RULE_MEDIA,
	CSS_RULE_FONT_FACE,
	CSS_RULE_PAGE
} css_rule_type;

typedef enum css_rule_parent_type {
	CSS_RULE_PARENT_STYLESHEET,
	CSS_RULE_PARENT_RULE
} css_rule_parent_type;

struct css_rule {
	void *parent;				/**< containing rule or owning
						 * stylesheet (defined by ptype)
						 */
	css_rule *next;				/**< next in list */
	css_rule *prev;				/**< previous in list */

	uint32_t index; /**< index in sheet */
	uint16_t items; /**< number of items (selectors) in rule */
	uint8_t type;   /**< css_rule_type */
	uint8_t ptype;  /**< css_rule_parent_type */
} _ALIGNED;

typedef struct css_rule_selector {
	css_rule base;

	css_selector **selectors;
	css_style *style;
} css_rule_selector;

/* Safety limit: rules in rules that are followed by recursion; pages nest a
 * handful. Fails if larger: a page can use up the stack */
#define CSS_MAX_RULE_DEPTH 128

/** What an @container rule asks (Containment 3, 3.4) */
typedef struct css_container_query {
	lwc_string *name;	/**< Of the container, or NULL for any */
	uint32_t axes;		/**< Whose size it needs, of enum
				 * css_container_axes */
	css_mq_query *query;	/**< Features named as those of media; NULL if
				 * it asks only whether there is one */
} css_container_query;

typedef struct css_rule_media {
	css_rule base;

	css_mq_query *media;	/**< Of @supports, @layer and @container: any
				 * medium */
	css_container_query *container;	/**< Of @container, else NULL */
	lwc_string *layer;	/**< The full name of the layer it is, or
				 * NULL; the sheet has the reference */
	lwc_string **names;	/**< Every layer it names, the same way */
	uint32_t n_names;
	char *condition;	/**< Of those three: what was
				 * written after the name, else NULL */
	bool block;		/**< It has a block: "@layer a, b;" has none */

	css_rule *first_child;
	css_rule *last_child;
} css_rule_media;

/** Whether a rule may come before the imports of a sheet, and does not count */
static inline bool css__rule_goes_first(const css_rule *rule)
{
	return rule->type == CSS_RULE_UNKNOWN ||
			rule->type == CSS_RULE_CHARSET ||
			(rule->type == CSS_RULE_MEDIA && ((const css_rule_media *)
			rule)->layer != NULL && ((const css_rule_media *)
			rule)->block == false);
}

typedef struct css_rule_font_face {
	css_rule base;

	css_font_face *font_face;
} css_rule_font_face;

typedef struct css_rule_page {
	css_rule base;

	css_selector *selector;
	css_style *style;
} css_rule_page;

typedef struct css_rule_import {
	css_rule base;

	lwc_string *url;
	css_mq_query *media;

	css_stylesheet *sheet;
} css_rule_import;

typedef struct css_rule_charset {
	css_rule base;

	lwc_string *encoding;	/** \todo use MIB enum? */
} css_rule_charset;

struct css_stylesheet {
	css_selector_hash *selectors;		/**< Hashtable of selectors */

	uint32_t rule_count;			/**< Number of rules in sheet */
	css_rule *rule_list;			/**< List of rules in sheet */
	css_rule *last_rule;			/**< Last rule in list */

	bool disabled;				/**< Whether this sheet is
						 * disabled */

	char *url;				/**< URL of this sheet */
	char *title;				/**< Title of this sheet */

	css_language_level level;		/**< Language level of sheet */
	css_parser *parser;			/**< Core parser for sheet */
	void *parser_frontend;			/**< Frontend parser */
	lwc_string **propstrings;		/**< Property strings, for parser */

	bool quirks_allowed;			/**< Quirks permitted */
	bool quirks_used;			/**< Quirks actually used */

	bool uses_revert;			/**< Uses 'revert' property value */

	lwc_string **layers;			/**< Full names of its layers,
						 * as they first come */
	uint32_t n_layers;

	bool inline_style;			/**< Is an inline style */

	size_t size;				/**< Size, in bytes */

	css_import_notification_fn import;	/**< Import notification function */
	void *import_pw;			/**< Private word */

	css_url_resolution_fn resolve;		/**< URL resolution function */
	void *resolve_pw;			/**< Private word */

	css_color_resolution_fn color;		/**< Colour resolution function */
	void *color_pw;				/**< Private word */

	/** System font resolution function */
	css_font_resolution_fn font;
	void *font_pw;				/**< Private word */

	css_style *cached_style;		/**< Cache for style parsing */

	lwc_string **string_vector;             /**< Bytecode string vector */
	uint32_t string_vector_l;               /**< The string vector allocated
						 * length in entries */
	uint32_t string_vector_c;               /**< The number of string
						 * vector entries used */
	uint32_t *string_slots;			/**< Numbers of the strings by
						 * their address, or 0; NULL
						 * while they are few */
	uint32_t n_string_slots;		/**< A power of two */
};

css_error css__stylesheet_style_create(css_stylesheet *sheet,
		css_style **style);
css_error css__stylesheet_style_append(css_style *style, css_code_t code);
css_error css__stylesheet_style_vappend(css_style *style, uint32_t style_count,
		...);
css_error css__stylesheet_style_destroy(css_style *style);
css_error css__stylesheet_merge_style(css_style *target, css_style *style);

/** Helper function to avoid distinct buildOPV call */
static inline css_error css__stylesheet_style_appendOPV(css_style *style,
		opcode_t opcode, uint8_t flags, uint16_t value)
{
	if ((flags & (0x7 << 1)) == FLAG_REVERT) {
		style->sheet->uses_revert = true;
	}
	return css__stylesheet_style_append(style,
			buildOPV(opcode, flags, value));
}

/** Helper function to set inherit generic value */
static inline css_error css_stylesheet_style_inherit(css_style *style,
		opcode_t opcode)
{
	return css__stylesheet_style_append(style,
			buildOPV(opcode, FLAG_INHERIT, 0));
}

/** Helper function to set initial generic value */
static inline css_error css_stylesheet_style_initial(css_style *style,
		opcode_t opcode)
{
	return css__stylesheet_style_append(style,
			buildOPV(opcode, FLAG_INITIAL, 0));
}

/** Helper function to set inherit generic value */
static inline css_error css_stylesheet_style_revert(css_style *style,
		opcode_t opcode)
{
	style->sheet->uses_revert = true;
	return css__stylesheet_style_append(style,
			buildOPV(opcode, FLAG_REVERT, 0));
}

/** Helper function to set initial generic value */
static inline css_error css_stylesheet_style_unset(css_style *style,
		opcode_t opcode)
{
	return css__stylesheet_style_append(style,
			buildOPV(opcode, FLAG_UNSET, 0));
}

/** Helper function to set initial generic value */
static inline css_error css_stylesheet_style_flag_value(css_style *style,
		enum flag_value flag_value, opcode_t opcode)
{
	enum flag flag = flag_value << 1;
	if (flag == FLAG_REVERT) {
		style->sheet->uses_revert = true;
	}
	return css__stylesheet_style_append(style,
			buildOPV(opcode, flag, 0));
}

css_error css__stylesheet_selector_create(css_stylesheet *sheet,
		css_qname *qname, css_selector **selector);
css_error css__stylesheet_selector_destroy(css_stylesheet *sheet,
		css_selector *selector);

void css__selector_list_unref(css_stylesheet *sheet, css_selector_list *list);

/**
 * What a detail comes down to if it is a list that matches only by its one
 * selector: that; else NULL
 */
static inline const css_selector *css__sole_selector(
		const css_selector_detail *detail)
{
	return detail->type == CSS_SELECTOR_LIST && detail->negate == 0 &&
			detail->value.list->n == 1 ?
			detail->value.list->selectors[0] : NULL;
}

/** Whether the compound of a selector has :host: only that matches a host from
 * within (CSS Scoping 3, 3.2) */
static inline const css_selector_detail *css__host_detail(
		const css_selector *selector)
{
	const css_selector_detail *d = &selector->data, *host = NULL;

	/* a type, class, id or attribute beside it: a host has none here */
	if (lwc_string_length(d->qname.name) != 1 ||
			lwc_string_data(d->qname.name)[0] != '*')
		return NULL;
	while (d->next != 0) {
		d++;
		if (d->type == CSS_SELECTOR_HOST && d->negate == 0)
			host = d;
		else if (d->type == CSS_SELECTOR_CLASS ||
				d->type == CSS_SELECTOR_ID ||
				(d->type >= CSS_SELECTOR_ATTRIBUTE &&
				d->type <= CSS_SELECTOR_ATTRIBUTE_SUBSTRING))
			return NULL;
	}
	return host;
}

/** Whether a selector is the anchor that those of :has() begin with */
static inline bool css__is_anchor(const css_selector *selector)
{
	return selector != NULL && selector->data.next != 0 &&
			(&selector->data)[1].type == CSS_SELECTOR_ANCHOR;
}

css_error css__stylesheet_selector_detail_init(css_stylesheet *sheet,
		css_selector_type type, css_qname *qname,
		css_selector_detail_value value,
		css_selector_detail_value_type value_type,
		bool negate, css_selector_detail *detail);

css_error css__stylesheet_selector_append_specific(css_stylesheet *sheet,
		css_selector **parent, const css_selector_detail *specific);

css_error css__stylesheet_selector_combine(css_stylesheet *sheet,
		css_combinator type, css_selector *a, css_selector *b);

css_error css__stylesheet_rule_create(css_stylesheet *sheet, css_rule_type type,
		css_rule **rule);
css_error css__stylesheet_rule_destroy(css_stylesheet *sheet, css_rule *rule);

css_error css__stylesheet_rule_add_selector(css_stylesheet *sheet,
		css_rule *rule, css_selector *selector);

css_error css__stylesheet_rule_append_style(css_stylesheet *sheet,
		css_rule *rule, css_style *style);

css_error css__stylesheet_rule_set_charset(css_stylesheet *sheet,
		css_rule *rule, lwc_string *charset);

css_error css__stylesheet_rule_set_nascent_import(css_stylesheet *sheet,
		css_rule *rule, lwc_string *url, css_mq_query *media);

css_error css__stylesheet_rule_set_media(css_stylesheet *sheet,
		css_rule *rule, css_mq_query *media);

css_error css__stylesheet_rule_set_page_selector(css_stylesheet *sheet,
		css_rule *rule, css_selector *sel);

css_error css__stylesheet_add_rule(css_stylesheet *sheet, css_rule *rule,
		css_rule *parent);
css_error css__stylesheet_remove_rule(css_stylesheet *sheet, css_rule *rule);

css_error css__stylesheet_string_get(css_stylesheet *sheet,
		uint32_t string_number, lwc_string **string);

css_error css__stylesheet_string_add(css_stylesheet *sheet,
		lwc_string *string, uint32_t *string_number);

#endif

