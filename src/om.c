/*
 * This file is part of LibCSS.
 * Licensed under the MIT License,
 *                http://www.opensource.org/licenses/mit-license.php
 */

/**
 * \file
 * Reading the rules of a stylesheet as text and changing them, see libcss/om.h
 */

#include <assert.h>
#include <stdlib.h>
#include <string.h>

#include <libcss/libcss.h>

#include "bytecode/bytecode.h"
#include "parse/custom.h"
#include "parse/language.h"
#include "parse/mq.h"
#include "parse/parse.h"
#include "select/calc.h"
#include "select/computed.h"
#include "select/custom.h"
#include "select/dispatch.h"
#include "select/hash.h"
#include "select/select.h"
#include "select/unit.h"
#include "stylesheet.h"
#include "select/helpers.h"
#include "utils/textbuf.h"
#include "utils/utils.h"

/* ── Declarations ──────────────────────────────────────────────────────── */

/**
 * Go through the properties of a style
 *
 * They are applied to a style that has none, and read back from there, so that
 * a declared value is written as a computed one.
 */
static css_error list_declarations(const css_style *style,
		css_declaration_fn fn, void *pw)
{
	static const char * const wide[] = {
		[FLAG_VALUE_INHERIT] = "inherit",
		[FLAG_VALUE_INITIAL] = "initial",
		[FLAG_VALUE_REVERT] = "revert", [FLAG_VALUE_UNSET] = "unset"
	};
	css_computed_style *computed;
	css_select_state *state;
	css_calculator *calc;
	css_style s;
	css_error error;
	uint8_t order[CSS_N_PROPERTIES];
	bool listed[CSS_N_PROPERTIES] = { false }, important;
	textbuf b = { NULL, 0, 0, false };
	lwc_string *name;
	uint32_t i, n = 0;

	if (style == NULL)
		return CSS_OK;

	error = css_calculator_create(&calc);
	if (error != CSS_OK)
		return error;
	error = css__computed_style_create(&computed, calc);
	css_calculator_unref(calc);
	if (error != CSS_OK)
		return error;
	state = calloc(1, sizeof(*state));
	if (state == NULL) {
		css_computed_style_destroy(computed);
		return CSS_NOMEM;
	}
	state->computed = computed;
	state->current_origin = CSS_ORIGIN_AUTHOR;
	state->current_pseudo = CSS_PSEUDO_ELEMENT_NONE;

	for (s = *style; s.used > 0 && error == CSS_OK;) {
		css_code_t opv = *s.bytecode;
		opcode_t op = getOpcode(opv);

		advance_bytecode(&s, sizeof(opv));
		if (op < CSS_N_PROPERTIES) {
			error = prop_dispatch[op].cascade(opv, &s, state);
			if (listed[op] == false) {
				listed[op] = true;
				order[n++] = op;
			}
			continue;
		}
		if ((int) op == CSS_OP_VAR) {
			const css_code_t *longhands = s.bytecode + 2;

			for (i = 0; i < longhands[0]; i++) {
				op = longhands[1 + i];
				if (listed[op] == false) {
					listed[op] = true;
					order[n++] = op;
				}
			}
		}
		error = css__custom_cascade(opv, &s, state);
	}

	for (i = 0; error == CSS_OK && css__custom_declared(state->custom, i,
			&name, &important, &b); i++) {
		char *id = strndup(lwc_string_data(name),
				lwc_string_length(name));
		char *text = css__text_done_any(&b);

		error = id == NULL || text == NULL ? CSS_NOMEM : fn(pw,
				CSS_PROPERTY_CUSTOM, id, text, important);
		free(text);
		free(id);
		memset(&b, 0, sizeof(b));
	}

	for (i = 0; i < n && error == CSS_OK; i++) {
		const prop_state *prop = &state->props[order[i]][
				CSS_PSEUDO_ELEMENT_NONE];
		char *text = NULL;

		if (css_property_name(order[i]) == NULL)
			continue;
		if (prop->pending != 0) {
			char *id;
			uint32_t as;

			css__custom_pending_text(state->custom, prop->pending,
					&as, &b);
			text = css__text_done_any(&b);
			memset(&b, 0, sizeof(b));
			name = style->sheet->propstrings[as];
			id = strndup(lwc_string_data(name),
					lwc_string_length(name));
			error = id == NULL || text == NULL ? CSS_NOMEM : fn(pw,
					order[i], id, text, prop->important);
			free(text);
			free(id);
			continue;
		}
		if (prop->explicit_default == FLAG_VALUE__NONE)
			text = css_computed_value_text(computed, order[i],
					NULL);
		error = fn(pw, order[i], NULL, prop->explicit_default !=
				FLAG_VALUE__NONE ? wide[prop->explicit_default] :
				text, prop->important);
		free(text);
	}

	css__custom_state_destroy(state->custom);
	free(state);
	css_computed_style_destroy(computed);
	return error;
}

/* Exported function documented in libcss/om.h */
css_error css_rule_declarations(css_stylesheet *sheet, const css_rule *rule,
		css_declaration_fn fn, void *pw)
{
	if (sheet == NULL || rule == NULL || fn == NULL)
		return CSS_BADPARM;
	if (rule->type == CSS_RULE_SELECTOR)
		return list_declarations(((const css_rule_selector *)
				rule)->style, fn, pw);
	if (rule->type == CSS_RULE_PAGE)
		return list_declarations(((const css_rule_page *) rule)->style,
				fn, pw);
	return CSS_OK;
}

/* Exported function documented in libcss/om.h */
css_error css_stylesheet_inline_declarations(css_stylesheet *sheet,
		css_declaration_fn fn, void *pw)
{
	if (sheet == NULL || fn == NULL || sheet->inline_style == false)
		return CSS_BADPARM;
	return sheet->rule_list != NULL ? css_rule_declarations(sheet,
			sheet->rule_list, fn, pw) : CSS_OK;
}

/* ── Selectors ─────────────────────────────────────────────────────────── */

static void write_name(textbuf *b, const lwc_string *name)
{
	css__text_ident(b, lwc_string_data(name), lwc_string_length(name));
}

static void write_selector(textbuf *b, const css_selector *selector);

static void write_detail(textbuf *b, const css_selector_detail *d)
{
	static const char * const operators[] = {
		[CSS_SELECTOR_ATTRIBUTE_EQUAL] = "=",
		[CSS_SELECTOR_ATTRIBUTE_DASHMATCH] = "|=",
		[CSS_SELECTOR_ATTRIBUTE_INCLUDES] = "~=",
		[CSS_SELECTOR_ATTRIBUTE_PREFIX] = "^=",
		[CSS_SELECTOR_ATTRIBUTE_SUFFIX] = "$=",
		[CSS_SELECTOR_ATTRIBUTE_SUBSTRING] = "*="
	};

	uint32_t i;

	if (d->type == CSS_SELECTOR_HOST && d->value.list->n == 0) {
		css__text_str(b, ":host");
		return;
	}
	if (d->negate)
		css__text_str(b, ":not(");
	switch (d->type) {
	case CSS_SELECTOR_LIST:
	case CSS_SELECTOR_HAS:
	case CSS_SELECTOR_HOST:
		if (d->negate == 0 || d->type != CSS_SELECTOR_LIST) {
			css__text_str(b, ":");
			write_name(b, d->qname.name);
			css__text_str(b, "(");
		}
		for (i = 0; i < d->value.list->n; i++) {
			if (i > 0)
				css__text_str(b, ", ");
			write_selector(b, d->value.list->selectors[i]);
		}
		if (d->negate == 0 || d->type != CSS_SELECTOR_LIST)
			css__text_str(b, ")");
		break;
	case CSS_SELECTOR_ELEMENT:
		if (lwc_string_length(d->qname.name) == 1 &&
				lwc_string_data(d->qname.name)[0] == '*')
			css__text_str(b, "*");
		else
			write_name(b, d->qname.name);
		break;
	case CSS_SELECTOR_CLASS:
		css__text_str(b, ".");
		write_name(b, d->qname.name);
		break;
	case CSS_SELECTOR_ID:
		css__text_str(b, "#");
		write_name(b, d->qname.name);
		break;
	case CSS_SELECTOR_PSEUDO_ELEMENT:
		css__text_str(b, "::");
		write_name(b, d->qname.name);
		break;
	case CSS_SELECTOR_PSEUDO_CLASS:
		css__text_str(b, ":");
		write_name(b, d->qname.name);
		if (d->value_type == CSS_SELECTOR_DETAIL_VALUE_NTH) {
			int32_t n = d->value.nth.a, k = d->value.nth.b;

			css__text_str(b, "(");
			if (n == 1 || n == -1)
				css__text_str(b, n == 1 ? "n" : "-n");
			else if (n != 0)
				css__text_format(b, "%dn", (int) n);
			if (k != 0 || n == 0)
				css__text_format(b, n == 0 ? "%d" : k < 0 ?
						" - %d" : " + %d", (int) (n != 0
						&& k < 0 ? -k : k));
			css__text_str(b, ")");
		} else if (d->value.string != NULL) {
			css__text_str(b, "(");
			write_name(b, d->value.string);
			css__text_str(b, ")");
		}
		break;
	default:
		css__text_str(b, "[");
		write_name(b, d->qname.name);
		if (d->type != CSS_SELECTOR_ATTRIBUTE) {
			css__text_str(b, operators[d->type]);
			if (d->value.string != NULL)
				css__text_quoted(b, d->value.string);
		}
		css__text_str(b, "]");
		break;
	}
	if (d->negate)
		css__text_str(b, ")");
}

/** Write a selector, whose chain begins with what stands last */
static void write_selector(textbuf *b, const css_selector *selector)
{
	const css_selector_detail *d = &selector->data;
	bool universal = d->type == CSS_SELECTOR_ELEMENT && d->negate == 0 &&
			lwc_string_length(d->qname.name) == 1 &&
			lwc_string_data(d->qname.name)[0] == '*';

	if (selector->combinator != NULL) {
		static const char * const signs[] = {
			[CSS_COMBINATOR_NONE] = "",
			[CSS_COMBINATOR_ANCESTOR] = " ",
			[CSS_COMBINATOR_PARENT] = " > ",
			[CSS_COMBINATOR_SIBLING] = " + ",
			[CSS_COMBINATOR_GENERIC_SIBLING] = " ~ "
		};

		if (css__is_anchor(selector->combinator)) {
			/* "> a", or just "a" */
			css__text_str(b, signs[d->comb] + 1);
		} else {
			write_selector(b, selector->combinator);
			css__text_str(b, signs[d->comb]);
		}
	}
	/* "*" is implied before anything else */
	if (universal == false || d->next == 0)
		write_detail(b, d);
	while (d->next)
		write_detail(b, ++d);
}

/* ── Media queries ─────────────────────────────────────────────────────── */

static void write_media_value(textbuf *b, const css_mq_value *value)
{
	switch (value->type) {
	case CSS_MQ_VALUE_TYPE_DIM:
		css__text_length(b, value->data.dim.len,
				css__to_css_unit(value->data.dim.unit));
		break;
	case CSS_MQ_VALUE_TYPE_IDENT:
		write_name(b, value->data.ident);
		break;
	default:
		css__text_number(b, value->data.num_or_ratio);
		break;
	}
}

static void write_media_feature(textbuf *b, const css_mq_feature *f)
{
	static const char * const signs[] = {
		[CSS_MQ_FEATURE_OP_LT] = " < ", [CSS_MQ_FEATURE_OP_LTE] =
		" <= ", [CSS_MQ_FEATURE_OP_EQ] = " = ",
		[CSS_MQ_FEATURE_OP_GTE] = " >= ", [CSS_MQ_FEATURE_OP_GT] = " > "
	};

	css__text_str(b, "(");
	if (f->op == CSS_MQ_FEATURE_OP_BOOL) {
		write_name(b, f->name);
	} else if (f->op2 != CSS_MQ_FEATURE_OP_UNUSED || f->op ==
			CSS_MQ_FEATURE_OP_LT || f->op == CSS_MQ_FEATURE_OP_GT) {
		write_media_value(b, &f->value);
		css__text_str(b, signs[f->op]);
		write_name(b, f->name);
		if (f->op2 != CSS_MQ_FEATURE_OP_UNUSED) {
			css__text_str(b, signs[f->op2]);
			write_media_value(b, &f->value2);
		}
	} else {
		/* "min-width: 5px" is kept as "5px <= width" */
		if (f->op == CSS_MQ_FEATURE_OP_LTE)
			css__text_str(b, "min-");
		else if (f->op == CSS_MQ_FEATURE_OP_GTE)
			css__text_str(b, "max-");
		write_name(b, f->name);
		css__text_str(b, ": ");
		write_media_value(b, &f->value);
	}
	css__text_str(b, ")");
}

static void write_media_condition(textbuf *b, const css_mq_cond *cond,
		bool inner)
{
	uint32_t i;

	if (cond->negate)
		css__text_str(b, "not ");
	if (inner || cond->negate)
		css__text_str(b, cond->negate && cond->nparts == 1 ? "" : "(");
	for (i = 0; i < cond->nparts; i++) {
		const css_mq_cond_or_feature *part = cond->parts[i];

		if (i > 0)
			css__text_str(b, cond->op ? " or " : " and ");
		if (part->type == CSS_MQ_FEATURE)
			write_media_feature(b, part->data.feat);
		else if (part->type == CSS_MQ_UNKNOWN)
			css__text_str(b, part->data.text != NULL ?
					part->data.text : "");
		else
			write_media_condition(b, part->data.cond, true);
	}
	if (inner || cond->negate)
		css__text_str(b, cond->negate && cond->nparts == 1 ? "" : ")");
}

static void write_media(textbuf *b, const css_mq_query *query)
{
	static const struct {
		uint64_t type;
		const char *name;
	} types[] = {
		{ CSS_MEDIA_AURAL, "aural" }, { CSS_MEDIA_BRAILLE, "braille" },
		{ CSS_MEDIA_EMBOSSED, "embossed" },
		{ CSS_MEDIA_HANDHELD, "handheld" }, { CSS_MEDIA_PRINT, "print" },
		{ CSS_MEDIA_PROJECTION, "projection" },
		{ CSS_MEDIA_SCREEN, "screen" }, { CSS_MEDIA_SPEECH, "speech" },
		{ CSS_MEDIA_TTY, "tty" }, { CSS_MEDIA_TV, "tv" }
	};
	const css_mq_query *q;

	for (q = query; q != NULL; q = q->next) {
		bool all = q->type == CSS_MEDIA_ALL || q->type == 0;
		size_t i;

		if (q != query)
			css__text_str(b, ", ");
		if (q->negate_type)
			css__text_str(b, "not ");
		if (all == false) {
			for (i = 0; i < N_ELEMENTS(types); i++) {
				if (q->type == types[i].type)
					css__text_str(b, types[i].name);
			}
		} else if (q->negate_type || q->cond == NULL) {
			css__text_str(b, "all");
		}
		if (q->cond != NULL) {
			if (all == false || q->negate_type)
				css__text_str(b, " and ");
			write_media_condition(b, q->cond, false);
		}
	}
}

/* ── Rules ─────────────────────────────────────────────────────────────── */

/** Whether script sees a rule */
static bool is_listed(const css_rule *rule)
{
	return rule->type != CSS_RULE_UNKNOWN && rule->type != CSS_RULE_CHARSET;
}

static css_rule *first_rule(const css_stylesheet *sheet, const css_rule *group)
{
	if (group == NULL)
		return sheet->rule_list;
	return group->type == CSS_RULE_MEDIA ? ((const css_rule_media *)
			group)->first_child : NULL;
}

/* Exported function documented in libcss/om.h */
css_rule *css_stylesheet_rule(const css_stylesheet *sheet,
		const css_rule *group, uint32_t index)
{
	css_rule *rule = first_rule(sheet, group);

	for (; rule != NULL; rule = rule->next) {
		if (is_listed(rule) && index-- == 0)
			break;
	}
	return rule;
}

/* Exported function documented in libcss/om.h */
uint32_t css_stylesheet_rule_count(const css_stylesheet *sheet,
		const css_rule *group)
{
	const css_rule *rule = first_rule(sheet, group);
	uint32_t n = 0;

	for (; rule != NULL; rule = rule->next)
		n += is_listed(rule);
	return n;
}

/* Exported function documented in libcss/om.h */
css_rule_kind css_rule_get_kind(const css_rule *rule)
{
	switch (rule->type) {
	case CSS_RULE_IMPORT:
		return CSS_RULE_KIND_IMPORT;
	case CSS_RULE_MEDIA:
	{
		const css_rule_media *group = (const css_rule_media *) rule;

		if (group->layer != NULL)
			return group->block ? CSS_RULE_KIND_LAYER :
					CSS_RULE_KIND_LAYERS;
		if (group->container != NULL)
			return CSS_RULE_KIND_CONTAINER;
		return group->condition != NULL ? CSS_RULE_KIND_SUPPORTS :
				CSS_RULE_KIND_MEDIA;
	}
	case CSS_RULE_FONT_FACE:
		return CSS_RULE_KIND_FONT_FACE;
	case CSS_RULE_PAGE:
		return CSS_RULE_KIND_PAGE;
	default:
		return CSS_RULE_KIND_STYLE;
	}
}

/* Exported function documented in libcss/om.h */
char *css_rule_prelude(const css_rule *rule)
{
	textbuf b = { NULL, 0, 0, false };
	uint32_t i;

	switch (rule->type) {
	case CSS_RULE_SELECTOR:
		for (i = 0; i < rule->items; i++) {
			if (i > 0)
				css__text_str(&b, ", ");
			write_selector(&b, ((const css_rule_selector *)
					rule)->selectors[i]);
		}
		break;
	case CSS_RULE_PAGE:
		if (((const css_rule_page *) rule)->selector != NULL)
			write_selector(&b, ((const css_rule_page *)
					rule)->selector);
		break;
	case CSS_RULE_MEDIA:
		if (((const css_rule_media *) rule)->condition != NULL)
			css__text_str(&b, ((const css_rule_media *)
					rule)->condition);
		else if (((const css_rule_media *) rule)->layer == NULL)
			write_media(&b, ((const css_rule_media *)
					rule)->media);
		break;
	case CSS_RULE_IMPORT:
		css__text_add(&b, lwc_string_data(((const css_rule_import *)
				rule)->url), lwc_string_length(
				((const css_rule_import *) rule)->url));
		break;
	default:
		break;
	}
	return css__text_done_any(&b);
}

/** Take the selectors of a rule, and of those in it, from the hash */
static void remove_selectors(css_stylesheet *sheet, css_rule *rule)
{
	uint32_t i;

	if (rule->type == CSS_RULE_SELECTOR) {
		for (i = 0; i < rule->items; i++)
			css__selector_hash_remove(sheet->selectors,
					((css_rule_selector *) rule)->
					selectors[i]);
	} else if (rule->type == CSS_RULE_MEDIA) {
		css_rule *child = ((css_rule_media *) rule)->first_child;

		for (; child != NULL; child = child->next)
			remove_selectors(sheet, child);
	}
}

static void insert_selectors(css_stylesheet *sheet, css_rule *rule)
{
	uint32_t i;

	if (rule->type == CSS_RULE_SELECTOR) {
		for (i = 0; i < rule->items; i++)
			css__selector_hash_insert(sheet->selectors,
					((css_rule_selector *) rule)->
					selectors[i]);
	} else if (rule->type == CSS_RULE_MEDIA) {
		css_rule *child = ((css_rule_media *) rule)->first_child;

		for (; child != NULL; child = child->next)
			insert_selectors(sheet, child);
	}
}

/** Where the list a rule is in begins and ends */
static void list_ends(css_stylesheet *sheet, css_rule *group,
		css_rule ***first, css_rule ***last)
{
	*first = group != NULL ? &((css_rule_media *) group)->first_child :
			&sheet->rule_list;
	*last = group != NULL ? &((css_rule_media *) group)->last_child :
			&sheet->last_rule;
}

static void unlink_rule(css_stylesheet *sheet, css_rule *rule)
{
	css_rule **first, **last;

	list_ends(sheet, rule->ptype == CSS_RULE_PARENT_RULE ? rule->parent :
			NULL, &first, &last);
	if (rule->prev != NULL)
		rule->prev->next = rule->next;
	else
		*first = rule->next;
	if (rule->next != NULL)
		rule->next->prev = rule->prev;
	else
		*last = rule->prev;
	rule->parent = NULL;
	rule->prev = rule->next = NULL;
}

/** Number the rules again in their order, which the cascade goes by */
static uint32_t number_rules(css_rule *rule, uint32_t index)
{
	for (; rule != NULL; rule = rule->next) {
		rule->index = index++;
		if (rule->type == CSS_RULE_MEDIA)
			index = number_rules(((css_rule_media *) rule)->
					first_child, index);
	}
	return index;
}

/**
 * Parse text that is one rule
 *
 * \param rule  Updated with the rule, which is in no list
 */
static css_error parse_rule(css_stylesheet *sheet, const char *text,
		size_t len, css_rule **rule)
{
	css_rule *last = sheet->last_rule, *added, *next;
	css_error error;

	if (sheet->parser != NULL)
		return CSS_INVALID;	/* it is still being read */

	error = css__parser_create("UTF-8", CSS_CHARSET_DICTATED,
			&sheet->parser);
	if (error != CSS_OK)
		return error;
	error = css__language_create(sheet, sheet->parser,
			&sheet->parser_frontend);
	if (error == CSS_OK) {
		error = css__parser_parse_chunk(sheet->parser,
				(const uint8_t *) text, len);
		if (error == CSS_OK || error == CSS_NEEDDATA)
			error = css__parser_completed(sheet->parser);
		css__language_destroy(sheet->parser_frontend);
	}
	css__parser_destroy(sheet->parser);
	sheet->parser = NULL;
	sheet->parser_frontend = NULL;
	if (sheet->cached_style != NULL) {
		css__stylesheet_style_destroy(sheet->cached_style);
		sheet->cached_style = NULL;
	}

	added = last != NULL ? last->next : sheet->rule_list;
	if (error == CSS_OK && (added == NULL || added->next != NULL ||
			added->type == CSS_RULE_CHARSET ||
			added->type == CSS_RULE_IMPORT ||
			added->type == CSS_RULE_UNKNOWN ||
			(added->type == CSS_RULE_SELECTOR &&
			added->items == 0)))
		error = CSS_INVALID;
	if (error == CSS_OK) {
		remove_selectors(sheet, added);
		unlink_rule(sheet, added);
		*rule = added;
		return CSS_OK;
	}
	for (; added != NULL; added = next) {
		next = added->next;
		remove_selectors(sheet, added);
		unlink_rule(sheet, added);
		css__stylesheet_rule_destroy(sheet, added);
	}
	return error;
}

static uint32_t depth_of(const css_rule *rule)
{
	uint32_t depth = 0;

	for (; rule->ptype == CSS_RULE_PARENT_RULE; rule = rule->parent)
		depth++;
	return depth;
}

/* Exported function documented in libcss/om.h */
css_error css_stylesheet_insert_rule(css_stylesheet *sheet, css_rule *group,
		const char *text, size_t len, uint32_t index, css_rule **rule)
{
	css_rule **first, **last, *before;
	css_error error;

	if (sheet == NULL || text == NULL || rule == NULL ||
			(group != NULL && (group->type != CSS_RULE_MEDIA ||
			depth_of(group) >= CSS_MAX_RULE_DEPTH)) ||
			index > css_stylesheet_rule_count(sheet, group))
		return CSS_BADPARM;
	error = parse_rule(sheet, text, len, rule);
	if (error != CSS_OK)
		return error;

	before = css_stylesheet_rule(sheet, group, index);
	list_ends(sheet, group, &first, &last);
	(*rule)->ptype = group != NULL ? CSS_RULE_PARENT_RULE :
			CSS_RULE_PARENT_STYLESHEET;
	(*rule)->parent = group != NULL ? (void *) group : (void *) sheet;
	(*rule)->next = before;
	(*rule)->prev = before != NULL ? before->prev : *last;
	if ((*rule)->prev != NULL)
		(*rule)->prev->next = *rule;
	else
		*first = *rule;
	if (before != NULL)
		before->prev = *rule;
	else
		*last = *rule;

	/* What is in the hash keeps its order, so it needs no other place */
	if (before != NULL || group != NULL)
		sheet->rule_count = number_rules(sheet->rule_list, 0);
	insert_selectors(sheet, *rule);
	return CSS_OK;
}

/* Exported function documented in libcss/om.h */
css_error css_stylesheet_delete_rule(css_stylesheet *sheet, css_rule *rule)
{
	if (sheet == NULL || rule == NULL)
		return CSS_BADPARM;
	remove_selectors(sheet, rule);
	unlink_rule(sheet, rule);
	return css__stylesheet_rule_destroy(sheet, rule);
}

/** Parse "<before><text><after>" */
static css_error parse_around(css_stylesheet *sheet, const char *before,
		const char *text, size_t len, const char *after,
		css_rule **rule)
{
	textbuf b = { NULL, 0, 0, false };
	css_error error;

	css__text_str(&b, before);
	css__text_add(&b, text, len);
	css__text_str(&b, after);
	error = b.failed ? CSS_NOMEM : parse_rule(sheet, b.text, b.len, rule);
	free(b.text);
	if (error == CSS_OK && (*rule)->type != CSS_RULE_SELECTOR) {
		css__stylesheet_rule_destroy(sheet, *rule);
		error = CSS_INVALID;
	}
	return error;
}

/* Exported function documented in libcss/om.h */
css_error css_rule_set_declarations(css_stylesheet *sheet, css_rule *rule,
		const char *text, size_t len)
{
	css_rule_selector *r = (css_rule_selector *) rule, *other;
	css_rule *parsed;
	css_style *style;
	css_error error;

	if (sheet == NULL || rule == NULL || rule->type != CSS_RULE_SELECTOR)
		return CSS_BADPARM;
	error = parse_around(sheet, "*{", text, len, "}", &parsed);
	if (error != CSS_OK)
		return error;

	/* A rule without a style has no place in the hash's chains */
	remove_selectors(sheet, rule);
	other = (css_rule_selector *) parsed;
	style = r->style;
	r->style = other->style;
	other->style = style;
	insert_selectors(sheet, rule);
	return css__stylesheet_rule_destroy(sheet, parsed);
}

/* Exported function documented in libcss/om.h */
css_error css_rule_set_selectors(css_stylesheet *sheet, css_rule *rule,
		const char *text, size_t len)
{
	css_rule_selector *r = (css_rule_selector *) rule, *other;
	css_selector **selectors;
	css_rule *parsed;
	css_error error;
	uint16_t items;
	uint32_t i;

	if (sheet == NULL || rule == NULL || rule->type != CSS_RULE_SELECTOR)
		return CSS_BADPARM;
	error = parse_around(sheet, "", text, len, "{color:red}", &parsed);
	if (error != CSS_OK)
		return error;

	remove_selectors(sheet, rule);
	other = (css_rule_selector *) parsed;
	selectors = r->selectors;
	items = rule->items;
	r->selectors = other->selectors;
	rule->items = parsed->items;
	other->selectors = selectors;
	parsed->items = items;
	for (i = 0; i < rule->items; i++)
		r->selectors[i]->rule = rule;
	for (i = 0; i < parsed->items; i++)
		other->selectors[i]->rule = parsed;
	insert_selectors(sheet, rule);
	return css__stylesheet_rule_destroy(sheet, parsed);
}
