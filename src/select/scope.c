/*
 * This file is part of LibCSS.
 * Licensed under the MIT License,
 *                http://www.opensource.org/licenses/mit-license.php
 */

/**
 * \file
 * Which elements a name in a selector can affect
 *
 * A client that keeps computed styles asks here what to compute again when a
 * class, an ID, an attribute or a state of an element changed. In "A B", B is
 * the subject and the only element styled; A stands left of the combinator
 * that says where the subject is relative to the element A matches.
 */

#include <stdlib.h>
#include <string.h>

#include "select/scope.h"
#include "utils/utils.h"

typedef struct scope_entry {
	lwc_string *name;	/**< Lower case; NULL for a free slot */
	css_select_name_type type;
	uint32_t scope;
} scope_entry;

struct css_scope_map {
	scope_entry *entries;
	uint32_t n_entries;
	uint32_t n_slots;	/**< A power of two, or 0 */
	bool order_matters;
	bool host;		/**< There is a :host */
	bool relative;		/**< There is a :has() */
	bool relative_siblings;	/**< One that looks beside the element */
};

css_scope_map *css__scope_map_create(void)
{
	return calloc(1, sizeof(css_scope_map));
}

void css__scope_map_destroy(css_scope_map *map)
{
	uint32_t i;

	if (map == NULL)
		return;
	for (i = 0; i < map->n_slots; i++) {
		if (map->entries[i].name != NULL)
			lwc_string_unref(map->entries[i].name);
	}
	free(map->entries);
	free(map);
}

/** The slot a name is in or would go into; there must be a free one */
static scope_entry *find_slot(const css_scope_map *map,
		css_select_name_type type, const lwc_string *name)
{
	uint32_t i = lwc_string_hash_value((lwc_string *) name) + type;

	while (true) {
		scope_entry *entry = &map->entries[i++ & (map->n_slots - 1)];

		if (entry->name == NULL ||
				(entry->name == name && entry->type == type))
			return entry;
	}
}

static css_error grow(css_scope_map *map)
{
	css_scope_map bigger = *map;
	uint32_t i;

	bigger.n_slots = map->n_slots == 0 ? 64 : map->n_slots * 2;
	bigger.entries = calloc(bigger.n_slots, sizeof(scope_entry));
	if (bigger.entries == NULL)
		return CSS_NOMEM;
	for (i = 0; i < map->n_slots; i++) {
		const scope_entry *entry = &map->entries[i];

		if (entry->name != NULL)
			*find_slot(&bigger, entry->type, entry->name) = *entry;
	}
	free(map->entries);
	*map = bigger;
	return CSS_OK;
}

static css_error add_name(css_scope_map *map, css_select_name_type type,
		lwc_string *name, uint32_t scope)
{
	scope_entry *entry;
	lwc_string *lower;
	css_error error;

	if (2 * (map->n_entries + 1) > map->n_slots) {
		error = grow(map);
		if (error != CSS_OK)
			return error;
	}
	if (lwc_string_tolower(name, &lower) != lwc_error_ok)
		return CSS_NOMEM;

	entry = find_slot(map, type, lower);
	if (entry->name == NULL) {
		entry->name = lower;
		entry->type = type;
		map->n_entries++;
	} else {
		lwc_string_unref(lower);
	}
	entry->scope |= scope;
	return CSS_OK;
}

#define RELATIVE (CSS_SCOPE_RELATIVE | CSS_SCOPE_RELATIVE_BELOW)

/** Whether a pseudo class counts the siblings before an element */
static bool counts_before(lwc_string *name)
{
	static const char * const names[] = {
		"first-child", "only-child", "nth-child",
		"first-of-type", "only-of-type", "nth-of-type"
	};
	size_t i;

	for (i = 0; i < sizeof(names) / sizeof(names[0]); i++) {
		if (lwc_string_length(name) == strlen(names[i]) &&
				strncasecmp(lwc_string_data(name), names[i],
						strlen(names[i])) == 0)
			return true;
	}
	return false;
}

/** Whether it can match by what an element is in */
static bool is_inherited(lwc_string *name)
{
	static const char * const names[] = { "disabled", "enabled", "lang" };
	size_t i;

	for (i = 0; i < sizeof(names) / sizeof(names[0]); i++) {
		if (lwc_string_length(name) == strlen(names[i]) &&
				strncasecmp(lwc_string_data(name), names[i],
						strlen(names[i])) == 0)
			return true;
	}
	return false;
}

/** \param scope  Where the subject is, as seen from an element it matches */
static css_error add_selector(css_scope_map *map, const css_selector *selector,
		uint32_t scope, bool nested)
{

	for (; selector != NULL; selector = selector->combinator) {
		const css_selector_detail *detail = &selector->data;

		while (true) {
			css_error error = CSS_OK;
			uint32_t i;

			switch (detail->type) {
			case CSS_SELECTOR_CLASS:
				error = add_name(map, CSS_NAME_CLASS,
						detail->qname.name, scope);
				break;
			case CSS_SELECTOR_ID:
				error = add_name(map, CSS_NAME_ID,
						detail->qname.name, scope);
				break;
			case CSS_SELECTOR_PSEUDO_CLASS:
				error = add_name(map, CSS_NAME_PSEUDO_CLASS,
						detail->qname.name,
						(scope & RELATIVE) != 0 &&
						is_inherited(detail->qname.name)
						? RELATIVE : scope);
				if (counts_before(detail->qname.name) &&
						(scope & RELATIVE) == 0)
					map->order_matters = true;
				break;
			case CSS_SELECTOR_ATTRIBUTE:
			case CSS_SELECTOR_ATTRIBUTE_EQUAL:
			case CSS_SELECTOR_ATTRIBUTE_DASHMATCH:
			case CSS_SELECTOR_ATTRIBUTE_INCLUDES:
			case CSS_SELECTOR_ATTRIBUTE_PREFIX:
			case CSS_SELECTOR_ATTRIBUTE_SUFFIX:
			case CSS_SELECTOR_ATTRIBUTE_SUBSTRING:
				error = add_name(map, CSS_NAME_ATTRIBUTE,
						detail->qname.name, scope);
				break;
			case CSS_SELECTOR_HOST:
				map->host = true;
				for (i = 0; i < detail->value.list->n &&
						error == CSS_OK; i++)
					error = add_selector(map, detail->
							value.list->selectors[i],
							scope == CSS_SCOPE_SELF ?
							CSS_SCOPE_HOST :
							CSS_SCOPE_HOST_TREE, false);
				break;
			case CSS_SELECTOR_HAS:
				map->relative = true;
				error = add_name(map, CSS_NAME_PSEUDO_CLASS,
						detail->qname.name, scope);
				for (i = 0; i < detail->value.list->n &&
						error == CSS_OK; i++)
					error = add_selector(map, detail->
							value.list->selectors[i],
							CSS_SCOPE_RELATIVE, false);
				break;
			case CSS_SELECTOR_LIST:
				/* what is before the subject of one of these
				 * may be around the element that :has() */
				for (i = 0; i < detail->value.list->n &&
						error == CSS_OK; i++)
					error = add_selector(map, detail->
							value.list->selectors[i],
							scope, true);
				break;
			default:
				break;
			}
			if (error != CSS_OK)
				return error;
			if (detail->next == 0)
				break;
			detail++;
		}

		/* All of these are asked of again from the element whose
		 * :has() it is */
		if ((scope & RELATIVE) != 0) {
			if (nested && selector->data.comb !=
					CSS_COMBINATOR_NONE)
				scope = RELATIVE;
			if (selector->data.comb == CSS_COMBINATOR_SIBLING ||
					selector->data.comb ==
					CSS_COMBINATOR_GENERIC_SIBLING)
				map->relative_siblings = true;
			continue;
		}

		/* What is left of "A + B > C": C is below B, so wherever the
		 * rest of the chain leads it is below an element that B
		 * matches, and beside or below one that A matches. */
		switch (selector->data.comb) {
		case CSS_COMBINATOR_SIBLING:
		case CSS_COMBINATOR_GENERIC_SIBLING:
			scope = CSS_SCOPE_SIBLINGS;
			map->order_matters = true;
			break;
		default:
			scope = CSS_SCOPE_DESCENDANTS;
			break;
		}
	}
	return CSS_OK;
}

static css_error add_rules(css_scope_map *map, const css_rule *rule)
{
	for (; rule != NULL; rule = rule->next) {
		css_error error = CSS_OK;
		uint16_t i;

		if (rule->type == CSS_RULE_SELECTOR) {
			const css_rule_selector *r =
					(const css_rule_selector *) rule;

			for (i = 0; i < rule->items && error == CSS_OK; i++)
				error = add_selector(map, r->selectors[i],
						CSS_SCOPE_SELF, false);
		} else if (rule->type == CSS_RULE_MEDIA) {
			error = add_rules(map,
				((const css_rule_media *) rule)->first_child);
		} else if (rule->type == CSS_RULE_IMPORT) {
			const css_stylesheet *sheet =
				((const css_rule_import *) rule)->sheet;

			if (sheet != NULL)
				error = add_rules(map, sheet->rule_list);
		}
		if (error != CSS_OK)
			return error;
	}
	return CSS_OK;
}

css_error css__scope_map_add_sheet(css_scope_map *map,
		const css_stylesheet *sheet)
{
	return add_rules(map, sheet->rule_list);
}

uint32_t css__scope_map_find(const css_scope_map *map,
		css_select_name_type type, lwc_string *name)
{
	lwc_string *lower;
	uint32_t scope;

	if (map->n_slots == 0)
		return 0;
	if (lwc_string_tolower(name, &lower) != lwc_error_ok)
		return CSS_SCOPE_SELF | CSS_SCOPE_DESCENDANTS |
				CSS_SCOPE_SIBLINGS;
	scope = find_slot(map, type, lower)->scope;
	lwc_string_unref(lower);
	return scope;
}

bool css__scope_map_has_host(const css_scope_map *map)
{
	return map->host;
}

void css__scope_map_relative(const css_scope_map *map, bool *any,
		bool *siblings)
{
	*any = map->relative;
	*siblings = map->relative_siblings;
}

bool css__scope_map_order_matters(const css_scope_map *map)
{
	return map->order_matters;
}
