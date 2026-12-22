/*
 * This file is part of LibCSS.
 * Licensed under the MIT License,
 *                http://www.opensource.org/licenses/mit-license.php
 */

/**
 * \file
 * Giving elements the styles selected for others like them
 *
 * Selecting gives the same styles for two elements if every test made on the
 * way has the same outcome. What a selector can test of an element is
 *
 *   - its name, its classes and its ID, as far as a selector has them; the
 *     outcome of the attribute selectors; whether it is a link, visited,
 *     hovered, active or focused. These make its key, with the group of its
 *     parent, which says the same of all above it. Elements with the same key
 *     are a group.
 *   - the other pseudo classes, like :first-child. Those that were tested are
 *     kept with the styles, and tested again for another element.
 *   - the same pseudo classes of elements above it, or what is beside those.
 *     The styles are then for children of the same parent only.
 *   - the key of the element just before it ("a + b"). The styles are then for
 *     elements that come after one of the same group.
 *   - the custom properties it inherits, if a declaration has var() or sets
 *     one. The styles are then for elements that inherit the same.
 *   - anything else beside it. The styles are then for no other element.
 *
 * Nothing in the document or the stylesheets may change while the store is
 * in use: css__share_forget() has to be called in between.
 */

#include <assert.h>
#include <stdlib.h>
#include <string.h>

#include "select/computed.h"
#include "select/share.h"
#include "utils/utils.h"

/* Safety limits, for pages with a great many of something. Beyond the first a
 * style is not shared, beyond the second the one not used for longest is
 * dropped. Neither changes the outcome. */
#define MAX_KEY 64
#define MAX_VARIANTS 16

/** Styles selected for an element of a group */
typedef struct variant {
	struct variant *next;
	css_computed_style *styles[CSS_PSEUDO_ELEMENT_COUNT];
	uint32_t for_parent;	/**< Serial of the only parent, or 0 */
	bool after;		/**< Only after an element of a group, */
	uint32_t after_group;	/**< which is this, or 0 for no element */
	bool uses_custom;	/**< Only if these custom properties are */
	css_custom_properties *inherited; /**< inherited, then it has these */
	css_custom_properties *custom;
	uint32_t n_tests;
	css_share_test tests[];	/**< On which they depend */
} variant;

struct css_share_group {
	css_share_group *next;	/**< In its slot */
	uint32_t hash;
	uint32_t id;
	variant *variants;
	uint32_t n_names;	/**< Strings in the key, held by it */
	uint32_t n_key;
	uintptr_t key[];
};

struct css_share {
	const css_scope_map *scopes;

	css_selector_detail *attributes; /**< Attribute selectors, by name */
	uint32_t n_attributes;

	css_share_group **slots;
	uint32_t n_slots;	/**< A power of two, or 0 */
	uint32_t n_groups;

	uint32_t epoch;		/**< Since things were last forgotten */
};

/** Numbers for epochs, groups and elements; never the same one twice */
static uint32_t css__share_serial(void)
{
	static uint32_t serial;

	return ++serial;
}

css_share *css__share_create(const css_scope_map *scopes)
{
	css_share *share = calloc(1, sizeof(*share));

	if (share != NULL) {
		share->scopes = scopes;
		share->epoch = css__share_serial();
	}
	return share;
}

static void destroy_variant(variant *v)
{
	uint32_t i;

	for (i = 0; i < CSS_PSEUDO_ELEMENT_COUNT; i++) {
		if (v->styles[i] != NULL)
			css_computed_style_destroy(v->styles[i]);
	}
	css_custom_properties_unref(v->inherited);
	css_custom_properties_unref(v->custom);
	free(v);
}

/* documented in share.h */
void css__share_forget(css_share *share)
{
	uint32_t i, j;

	for (i = 0; i < share->n_slots; i++) {
		css_share_group *group = share->slots[i];

		while (group != NULL) {
			css_share_group *next = group->next;

			while (group->variants != NULL) {
				variant *v = group->variants;

				group->variants = v->next;
				destroy_variant(v);
			}
			for (j = 0; j < group->n_names; j++)
				lwc_string_unref((lwc_string *) group->key[j]);
			free(group);
			group = next;
		}
	}
	free(share->slots);
	share->slots = NULL;
	share->n_slots = share->n_groups = 0;
	share->epoch = css__share_serial();
}

void css__share_destroy(css_share *share)
{
	uint32_t i;

	if (share == NULL)
		return;
	css__share_forget(share);
	for (i = 0; i < share->n_attributes; i++) {
		lwc_string_unref(share->attributes[i].qname.ns);
		lwc_string_unref(share->attributes[i].qname.name);
		lwc_string_unref(share->attributes[i].value.string);
	}
	free(share->attributes);
	free(share);
}

static bool is_attribute(const css_selector_detail *detail)
{
	return detail->type >= CSS_SELECTOR_ATTRIBUTE &&
			detail->type <= CSS_SELECTOR_ATTRIBUTE_SUBSTRING;
}

static css_error add_attribute(css_share *share,
		const css_selector_detail *detail)
{
	css_selector_detail *more;
	uint32_t i, at = share->n_attributes;

	for (i = 0; i < share->n_attributes; i++) {
		const css_selector_detail *a = &share->attributes[i];

		if (a->qname.name != detail->qname.name ||
				a->qname.ns != detail->qname.ns)
			continue;
		at = i + 1;	/* those of a name stay together */
		if (a->type == detail->type &&
				a->value.string == detail->value.string)
			return CSS_OK;
	}

	more = realloc(share->attributes,
			(share->n_attributes + 1) * sizeof(*more));
	if (more == NULL)
		return CSS_NOMEM;
	share->attributes = more;
	memmove(more + at + 1, more + at,
			(share->n_attributes - at) * sizeof(*more));
	share->n_attributes++;
	more[at] = *detail;
	more[at].negate = 0;
	if (detail->qname.ns != NULL)
		lwc_string_ref(detail->qname.ns);
	if (detail->value.string != NULL)
		lwc_string_ref(detail->value.string);
	lwc_string_ref(detail->qname.name);
	return CSS_OK;
}

/** Add the attributes that a selector tests, in lists too */
static css_error add_selector(css_share *share, const css_selector *selector)
{
	css_error error = CSS_OK;
	uint32_t i;

	for (; selector != NULL; selector = selector->combinator) {
		const css_selector_detail *d = &selector->data;

		while (error == CSS_OK) {
			if (is_attribute(d))
				error = add_attribute(share, d);
			for (i = 0; d->type == CSS_SELECTOR_LIST && error ==
					CSS_OK && i < d->value.list->n; i++)
				error = add_selector(share,
						d->value.list->selectors[i]);
			if (d->next == 0)
				break;
			d++;
		}
	}
	return error;
}

static css_error add_rules(css_share *share, const css_rule *rule)
{
	css_error error = CSS_OK;

	for (; rule != NULL && error == CSS_OK; rule = rule->next) {
		uint16_t i;

		switch (rule->type) {
		case CSS_RULE_SELECTOR:
			for (i = 0; i < rule->items && error == CSS_OK; i++)
				error = add_selector(share,
						((const css_rule_selector *)
						rule)->selectors[i]);
			break;
		case CSS_RULE_MEDIA:
			error = add_rules(share, ((const css_rule_media *)
					rule)->first_child);
			break;
		case CSS_RULE_IMPORT:
			if (((const css_rule_import *) rule)->sheet != NULL)
				error = css__share_add_sheet(share,
						((const css_rule_import *)
						rule)->sheet);
			break;
		default:
			break;
		}
	}
	return error;
}

/* documented in share.h */
css_error css__share_add_sheet(css_share *share, const css_stylesheet *sheet)
{
	return add_rules(share, sheet->rule_list);
}

static css_error grow(css_share *share)
{
	uint32_t n_slots = share->n_slots == 0 ? 256 : share->n_slots * 2;
	css_share_group **slots = calloc(n_slots, sizeof(*slots));
	uint32_t i;

	if (slots == NULL)
		return CSS_NOMEM;
	for (i = 0; i < share->n_slots; i++) {
		css_share_group *group = share->slots[i];

		while (group != NULL) {
			css_share_group *next = group->next;
			css_share_group **slot =
					&slots[group->hash & (n_slots - 1)];

			group->next = *slot;
			*slot = group;
			group = next;
		}
	}
	free(share->slots);
	share->slots = slots;
	share->n_slots = n_slots;
	return CSS_OK;
}

/* documented in share.h */
css_error css__share_find_group(css_share *share, css_select_state *state,
		struct css_node_data *parent, css_share_group **result)
{
	struct css_node_data *data = state->node_data;
	uintptr_t key[MAX_KEY];
	uint32_t n_names = 0, n_key, i, hash = 2166136261u;
	const css_qname *without = NULL;
	css_share_group *group;
	css_error error;
	bool has_id;

	*result = NULL;

	/* Of its own kind until found to be of another's */
	data->serial = data->group = css__share_serial();
	data->epoch = share->epoch;
	if (parent == NULL)
		return CSS_OK;
	if (parent->epoch != share->epoch) {
		parent->serial = parent->group = css__share_serial();
		parent->epoch = share->epoch;
	}
	if (state->n_classes > MAX_KEY / 2)
		return CSS_OK;

	/* First the names, which the key holds on to */
	key[n_names++] = (uintptr_t) state->element.name;
	if (state->element.ns != NULL)
		key[n_names++] = (uintptr_t) state->element.ns;
	has_id = state->id != NULL && css__scope_map_find(share->scopes,
			CSS_NAME_ID, state->id) != 0;
	if (has_id)
		key[n_names++] = (uintptr_t) state->id;
	for (i = 0; i < state->n_classes; i++) {
		if (css__scope_map_find(share->scopes, CSS_NAME_CLASS,
				state->classes[i]) != 0)
			key[n_names++] = (uintptr_t) state->classes[i];
	}

	/* Then numbers; two say which of the names are there */
	n_key = n_names;
	key[n_key++] = parent->group;
	key[n_key++] = (data->flags & CSS_NODE_FLAGS__PSEUDO_CLASSES_MASK) |
			(state->element.ns != NULL ? 1u << 30 : 0) |
			(has_id ? 1u << 31 : 0);
	for (i = 0; i < share->n_attributes; i++) {
		const css_selector_detail *a = &share->attributes[i];
		bool match;

		if (without != NULL && a->qname.name == without->name &&
				a->qname.ns == without->ns)
			continue;
		if (i == 0 || a->qname.name != a[-1].qname.name ||
				a->qname.ns != a[-1].qname.ns) {
			error = state->handler->node_has_attribute(state->pw,
					state->node, &a->qname, &match);
			if (error != CSS_OK)
				return error;
			if (match == false) {
				without = &a->qname;
				continue;
			}
		}
		error = css__match_attribute(state, state->node, a, &match);
		if (error != CSS_OK)
			return error;
		if (match) {
			if (n_key == MAX_KEY)
				return CSS_OK;
			key[n_key++] = i;
		}
	}

	for (i = 0; i < n_key; i++)
		hash = (hash ^ (uint32_t) (key[i] ^ (key[i] >> 15))) *
				16777619u;

	if (share->n_slots != 0) {
		for (group = share->slots[hash & (share->n_slots - 1)];
		     group != NULL; group = group->next) {
			if (group->hash == hash && group->n_key == n_key &&
					group->n_names == n_names &&
					memcmp(group->key, key, n_key *
						sizeof(*key)) == 0)
				break;
		}
		if (group != NULL) {
			data->group = group->id;
			*result = group;
			return CSS_OK;
		}
	}

	if (share->n_groups >= share->n_slots) {
		error = grow(share);
		if (error != CSS_OK)
			return error;
	}
	group = malloc(sizeof(*group) + n_key * sizeof(*key));
	if (group == NULL)
		return CSS_NOMEM;
	group->hash = hash;
	group->id = data->group;
	group->variants = NULL;
	group->n_names = n_names;
	group->n_key = n_key;
	memcpy(group->key, key, n_key * sizeof(*key));
	for (i = 0; i < n_names; i++)
		lwc_string_ref((lwc_string *) key[i]);
	group->next = share->slots[hash & (share->n_slots - 1)];
	share->slots[hash & (share->n_slots - 1)] = group;
	share->n_groups++;
	*result = group;
	return CSS_OK;
}

/**
 * Get the group of the element before the one being selected for
 *
 * \param known  Updated to false if that one has no styles as things are now
 */
static css_error group_of(css_share *share, css_select_state *state,
		void *node, uint32_t *group, bool *known)
{
	struct css_node_data *data = NULL;
	css_error error;

	*group = 0;
	*known = true;
	if (node == NULL)
		return CSS_OK;
	error = state->handler->get_libcss_node_data(state->pw, node,
			(void **) (void *) &data);
	if (error != CSS_OK)
		return error;
	if (data == NULL || data->epoch != share->epoch)
		*known = false;
	else
		*group = data->group;
	return CSS_OK;
}

/* documented in share.h */
css_error css__share_find(css_select_ctx *ctx, css_share *share,
		css_share_group *group, css_select_state *state,
		const struct css_node_data *parent,
		css_computed_style ***styles)
{
	bool known = false, asked = false;
	uint32_t after_group = 0;
	variant **link;

	*styles = NULL;
	for (link = &group->variants; *link != NULL; link = &(*link)->next) {
		variant *v = *link;
		uint32_t i;

		if (v->for_parent != 0 && v->for_parent != parent->serial)
			continue;
		if (v->uses_custom && v->inherited != state->inherited)
			continue;
		if (v->after) {
			if (asked == false) {
				void *previous;
				css_error error = state->handler->sibling_node(
						state->pw, state->node,
						&previous);

				if (error == CSS_OK)
					error = group_of(share, state, previous,
							&after_group, &known);
				if (error != CSS_OK)
					return error;
				asked = true;
			}
			if (known == false || v->after_group != after_group)
				continue;
		}
		for (i = 0; i < v->n_tests; i++) {
			bool match;
			css_error error = css__test_again(ctx, state,
					v->tests[i].detail, &match);

			if (error != CSS_OK)
				return error;
			if (match != v->tests[i].matched)
				break;
		}
		if (i == v->n_tests) {
			/* Siblings are often alike: it goes to the front */
			*link = v->next;
			v->next = group->variants;
			group->variants = v;
			*styles = v->styles;
			state->uses_custom = v->uses_custom;
			state->results->custom = css_custom_properties_ref(
					v->custom);
			return CSS_OK;
		}
	}
	return CSS_OK;
}

/* documented in share.h */
css_error css__share_keep(css_share *share, css_share_group *group,
		css_select_state *state, const struct css_node_data *parent)
{
	uint32_t i, after_group = 0;
	variant *v, **link;

	if (state->depends_on_siblings ||
			state->n_tests > CSS_SHARE_MAX_TESTS)
		return CSS_OK;
	if (state->depends_on_previous) {
		bool known;
		css_error error = group_of(share, state, state->previous,
				&after_group, &known);

		if (error != CSS_OK || known == false)
			return error;
	}

	v = malloc(sizeof(*v) + state->n_tests * sizeof(v->tests[0]));
	if (v == NULL)
		return CSS_NOMEM;
	for (i = 0; i < CSS_PSEUDO_ELEMENT_COUNT; i++)
		v->styles[i] = css__computed_style_ref(
				state->results->styles[i]);
	v->for_parent = state->depends_on_parent ? parent->serial : 0;
	v->after = state->depends_on_previous;
	v->after_group = after_group;
	v->uses_custom = state->uses_custom;
	v->inherited = state->uses_custom ? css_custom_properties_ref(
			state->inherited) : NULL;
	v->custom = state->uses_custom ? css_custom_properties_ref(
			state->results->custom) : NULL;
	v->n_tests = state->n_tests;
	memcpy(v->tests, state->tests, state->n_tests * sizeof(v->tests[0]));
	v->next = group->variants;
	group->variants = v;

	for (link = &v->next, i = 1; *link != NULL; link = &(*link)->next) {
		if (++i > MAX_VARIANTS) {
			destroy_variant(*link);
			*link = NULL;
			break;
		}
	}
	return CSS_OK;
}
