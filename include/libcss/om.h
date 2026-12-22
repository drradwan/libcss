/*
 * This file is part of LibCSS.
 * Licensed under the MIT License,
 *                http://www.opensource.org/licenses/mit-license.php
 */

/**
 * \file
 * Styles and stylesheets as text, and changes to them (CSSOM)
 *
 * Text that is returned is the caller's, to be freed with free().
 */

#ifndef libcss_om_h_
#define libcss_om_h_

#ifdef __cplusplus
extern "C"
{
#endif

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include <libcss/errors.h>
#include <libcss/properties.h>
#include <libcss/types.h>
#include <libcss/unit.h>

/* ── Properties ────────────────────────────────────────────────────────── */

/**
 * The properties and shorthands there are, from 0 to css_property_count()
 *
 * Those below css_longhand_count() are css_properties_e, some without a name
 * since nothing is kept of them.
 */
uint32_t css_property_count(void);
uint32_t css_longhand_count(void);

/** The name of a property, or NULL */
const char *css_property_name(uint32_t property);

/** Find a property by its name in any case, or CSS_INVALID */
css_error css_property_find(const char *name, size_t len, uint32_t *property);

/** The properties a shorthand is for; of any other, itself */
uint32_t css_property_longhands(uint32_t property, const uint8_t **longhands);

/**
 * Write a shorthand
 *
 * \param values  The text of its longhands, in their order
 * \return the text, or NULL if it cannot say that
 */
char *css_shorthand_text(uint32_t property, const char * const *values);

/**
 * Write a value of a computed style
 *
 * \param style     The style, complete or with only some properties set
 * \param property  A css_properties_e
 * \param unit_ctx  To give lengths in pixels, or NULL to leave them
 * \return the text, or NULL if the property is not set or cannot be written
 */
char *css_computed_value_text(const css_computed_style *style,
		uint32_t property, const css_unit_ctx *unit_ctx);

/* ── Declarations ──────────────────────────────────────────────────────── */

typedef struct css_rule css_rule;

/** As a property, a custom one */
#define CSS_PROPERTY_CUSTOM UINT32_MAX

/**
 * Called for each property that declarations set, custom ones first, else in
 * their order
 *
 * \param name   Of a custom property; or if the value has var(), the property
 *               it was written for, which may be a shorthand of this one; else
 *               NULL
 * \param value  The text of the value, only valid during the call; NULL if it
 *               cannot be written
 */
typedef css_error (*css_declaration_fn)(void *pw, uint32_t property,
		const char *name, const char *value, bool important);

/** Go through the declarations of an inline style */
css_error css_stylesheet_inline_declarations(css_stylesheet *sheet,
		css_declaration_fn fn, void *pw);

/** Go through the declarations of a style rule */
css_error css_rule_declarations(css_stylesheet *sheet, const css_rule *rule,
		css_declaration_fn fn, void *pw);

/* ── Rules ─────────────────────────────────────────────────────────────── */

/** With the numbers of CSSRule.type */
typedef enum css_rule_kind {
	CSS_RULE_KIND_STYLE     = 1,
	CSS_RULE_KIND_IMPORT    = 3,
	CSS_RULE_KIND_MEDIA     = 4,
	CSS_RULE_KIND_FONT_FACE = 5,
	CSS_RULE_KIND_PAGE      = 6,
	CSS_RULE_KIND_SUPPORTS  = 12,
	/* CSSOM gives these no number: their type is 0 */
	CSS_RULE_KIND_LAYER     = 32,	/**< "@layer a { }" */
	CSS_RULE_KIND_LAYERS    = 33,	/**< "@layer a, b;" */
	CSS_RULE_KIND_CONTAINER = 34
} css_rule_kind;

/**
 * The rule at an index, or NULL
 *
 * \param group  The @media rule it is in, or NULL for the sheet
 */
css_rule *css_stylesheet_rule(const css_stylesheet *sheet,
		const css_rule *group, uint32_t index);
uint32_t css_stylesheet_rule_count(const css_stylesheet *sheet,
		const css_rule *group);

css_rule_kind css_rule_get_kind(const css_rule *rule);

/** What stands before the block: selectors, media queries or a URL */
char *css_rule_prelude(const css_rule *rule);

/**
 * Put a rule into a sheet that is complete
 *
 * \param group  The @media rule to put it into, or NULL
 * \param text   The rule
 * \param index  Where, at most the number of rules
 * \param rule   Updated with the rule
 * \return CSS_INVALID if the text is not one rule, CSS_BADPARM for the index
 */
css_error css_stylesheet_insert_rule(css_stylesheet *sheet, css_rule *group,
		const char *text, size_t len, uint32_t index, css_rule **rule);

/** Take a rule out of its sheet, and destroy it */
css_error css_stylesheet_delete_rule(css_stylesheet *sheet, css_rule *rule);

/** Replace the declarations or the selectors of a style rule */
css_error css_rule_set_declarations(css_stylesheet *sheet, css_rule *rule,
		const char *text, size_t len);
css_error css_rule_set_selectors(css_stylesheet *sheet, css_rule *rule,
		const char *text, size_t len);

/** Write an identifier (CSSOM 2.1) */
char *css_escape_ident(const char *text, size_t len);

#ifdef __cplusplus
}
#endif

#endif
