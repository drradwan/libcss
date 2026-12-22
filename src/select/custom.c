/*
 * This file is part of LibCSS.
 * Licensed under the MIT License,
 *                http://www.opensource.org/licenses/mit-license.php
 */

/**
 * \file
 * Custom properties of elements, see custom.h
 */

#include <assert.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>

#include "parse/custom.h"
#include "select/custom.h"
#include "select/dispatch.h"
#include "utils/utils.h"

/* Safety limits against pages that mean to use up the memory; a value beyond
 * them is invalid. The first is the tokens of a value once var() are replaced,
 * which can double with each property (CSS Variables 1, 3.3); the second is
 * those of all that an element sets, each of which can be a copy of such. */
#define MAX_TOKENS 16384
#define MAX_ALL_TOKENS (16 * MAX_TOKENS)

/* ── Values and maps ───────────────────────────────────────────────────── */

typedef struct token {
	css_token_type type;
	lwc_string *string;	/**< Or NULL */
} token;

/** The computed value of a custom property */
typedef struct value {
	uint32_t count;		/**< Owners */
	uint32_t n;
	token tokens[];
} value;

typedef struct entry {
	lwc_string *name;
	value *value;		/**< NULL if it is invalid, as if not set */
} entry;

struct css_custom_properties {
	uint32_t count;		/**< Owners */
	uint32_t hash;
	css_custom_properties *next;	/**< In its slot */
	css_custom_properties *inherited;
	uint32_t n;
	entry entries[];	/**< What it sets, by the address of the name */
};

/** All maps there are */
#define N_SLOTS 1021
static css_custom_properties *slots[N_SLOTS];

static void value_unref(value *v)
{
	uint32_t i;

	if (v == NULL || --v->count > 0)
		return;
	for (i = 0; i < v->n; i++) {
		if (v->tokens[i].string != NULL)
			lwc_string_unref(v->tokens[i].string);
	}
	free(v);
}

static bool same_value(const value *a, const value *b)
{
	uint32_t i;

	if (a == b)
		return true;
	if (a == NULL || b == NULL || a->n != b->n)
		return false;
	for (i = 0; i < a->n; i++) {
		if (a->tokens[i].type != b->tokens[i].type ||
				a->tokens[i].string != b->tokens[i].string)
			return false;
	}
	return true;
}

/* Exported function documented in public select.h header. */
css_custom_properties *css_custom_properties_ref(css_custom_properties *map)
{
	if (map != NULL)
		map->count++;
	return map;
}

/* Exported function documented in public select.h header. */
void css_custom_properties_unref(css_custom_properties *map)
{
	uint32_t i;

	while (map != NULL && --map->count == 0) {
		css_custom_properties **link = &slots[map->hash % N_SLOTS];
		css_custom_properties *inherited = map->inherited;

		while (*link != map)
			link = &(*link)->next;
		*link = map->next;
		for (i = 0; i < map->n; i++) {
			lwc_string_unref(map->entries[i].name);
			value_unref(map->entries[i].value);
		}
		free(map);
		map = inherited;
	}
}

/** The value of a name, or NULL if it has none */
static value *find_value(const css_custom_properties *map,
		const lwc_string *name)
{
	for (; map != NULL; map = map->inherited) {
		uint32_t from = 0, to = map->n;

		while (from < to) {
			uint32_t at = (from + to) / 2;

			if (map->entries[at].name == name)
				return map->entries[at].value;
			if ((uintptr_t) map->entries[at].name <
					(uintptr_t) name)
				from = at + 1;
			else
				to = at;
		}
	}
	return NULL;
}

/* Exported function documented in public select.h header. */
char *css_custom_property_text(const css_custom_properties *map,
		const char *name, size_t len)
{
	textbuf b = { NULL, 0, 0, false };
	css_token_type before = CSS_TOKEN_EOF;
	lwc_string *str;
	const value *v;
	uint32_t i;

	if (map == NULL || lwc_intern_string(name, len, &str) != lwc_error_ok)
		return NULL;
	v = find_value(map, str);
	lwc_string_unref(str);
	if (v == NULL)
		return NULL;
	for (i = 0; i < v->n; i++) {
		css__text_token(&b, before, v->tokens[i].type,
				v->tokens[i].string);
		before = v->tokens[i].type;
	}
	return css__text_done_any(&b);
}

static int by_name(const void *a, const void *b)
{
	const uintptr_t x = (uintptr_t) ((const entry *) a)->name;
	const uintptr_t y = (uintptr_t) ((const entry *) b)->name;

	return x < y ? -1 : x > y;
}

static uint32_t mix(uint32_t hash, uintptr_t with)
{
	return (hash ^ (uint32_t) (with ^ (with >> 15))) * 16777619u;
}

/**
 * Get the map with some entries, which may be there already
 *
 * \param map  A new map whose entries own their name and value; taken over
 */
static css_custom_properties *intern(css_custom_properties *map)
{
	css_custom_properties *other;
	uint32_t hash = 2166136261u, i, k;

	qsort(map->entries, map->n, sizeof(entry), by_name);
	hash = mix(hash, (uintptr_t) map->inherited);
	for (i = 0; i < map->n; i++) {
		const value *v = map->entries[i].value;

		hash = mix(hash, (uintptr_t) map->entries[i].name);
		for (k = 0; v != NULL && k < v->n; k++)
			hash = mix(hash, (uintptr_t) v->tokens[k].string +
					v->tokens[k].type);
	}
	map->hash = hash;

	for (other = slots[hash % N_SLOTS]; other != NULL;
	     other = other->next) {
		if (other->hash != hash || other->n != map->n ||
				other->inherited != map->inherited)
			continue;
		for (i = 0; i < map->n; i++) {
			if (other->entries[i].name != map->entries[i].name ||
					same_value(other->entries[i].value,
					map->entries[i].value) == false)
				break;
		}
		if (i == map->n)
			break;
	}

	/* The new one is there from here on, if only for a moment */
	map->count = 1;
	map->next = slots[hash % N_SLOTS];
	slots[hash % N_SLOTS] = map;
	if (other != NULL) {
		css_custom_properties_ref(other);
		css_custom_properties_unref(map);
		return other;
	}
	return map;
}

/* ── What is found while selecting ─────────────────────────────────────── */

/** A declaration with var() that set something when it came */
typedef struct pending {
	const css_stylesheet *sheet;
	const css_code_t *words;	/**< After opv and the number of words */
	uint32_t n;
	css_pseudo_element pseudo;
} pending;

/** The declaration of a custom property that wins so far */
typedef struct declared {
	const css_stylesheet *sheet;
	const css_code_t *words;	/**< Its tokens */
	uint32_t n;
	lwc_string *name;		/**< The sheet's */
	css_pseudo_element pseudo;
	prop_state prop;

	/* While the values are made */
	uint32_t index, low;		/**< As of Tarjan; 0: not looked at */
	bool open;
	enum { INVALID, INHERITED, KNOWN } is;
	value *value;			/**< If it is KNOWN */
} declared;

struct css_custom_state {
	pending *pending;
	uint32_t n_pending, pending_size;

	declared *declared;
	uint32_t n_declared, declared_size;
	uint32_t *slots;		/**< Index + 1 by name, or 0 */
	uint32_t n_slots;		/**< A power of two, or 0 */
	uint32_t n_tokens;		/**< Of all values made */
};

/* documented in custom.h */
void css__custom_state_destroy(css_custom_state *custom)
{
	uint32_t i;

	if (custom == NULL)
		return;
	for (i = 0; i < custom->n_declared; i++)
		value_unref(custom->declared[i].value);
	free(custom->pending);
	free(custom->declared);
	free(custom->slots);
	free(custom);
}

static uint32_t *slot_of(const css_custom_state *custom,
		const lwc_string *name, css_pseudo_element pseudo)
{
	uint32_t at = mix(mix(2166136261u, (uintptr_t) name), pseudo);

	for (;; at++) {
		uint32_t *slot = &custom->slots[at & (custom->n_slots - 1)];
		const declared *d = &custom->declared[*slot - 1];

		if (*slot == 0 || (d->name == name && d->pseudo == pseudo))
			return slot;
	}
}

static declared *find_declared(const css_custom_state *custom,
		const lwc_string *name, css_pseudo_element pseudo)
{
	uint32_t *slot;

	if (custom->n_slots == 0)
		return NULL;
	slot = slot_of(custom, name, pseudo);
	return *slot != 0 ? &custom->declared[*slot - 1] : NULL;
}

/** Find or add the entry of a custom property, or NULL without memory */
static declared *get_declared(css_custom_state *custom, lwc_string *name,
		css_pseudo_element pseudo)
{
	declared *d = find_declared(custom, name, pseudo);
	uint32_t i;

	if (d != NULL)
		return d;
	if (custom->n_declared == custom->declared_size) {
		uint32_t size = custom->declared_size * 2 + 16;

		d = realloc(custom->declared, size * sizeof(*d));
		if (d == NULL)
			return NULL;
		custom->declared = d;
		custom->declared_size = size;
	}
	if ((custom->n_declared + 1) * 2 > custom->n_slots) {
		uint32_t n_slots = custom->n_slots == 0 ? 32 :
				custom->n_slots * 2;
		uint32_t *more = calloc(n_slots, sizeof(*more));

		if (more == NULL)
			return NULL;
		free(custom->slots);
		custom->slots = more;
		custom->n_slots = n_slots;
		for (i = 0; i < custom->n_declared; i++)
			*slot_of(custom, custom->declared[i].name,
					custom->declared[i].pseudo) = i + 1;
	}
	d = &custom->declared[custom->n_declared];
	memset(d, 0, sizeof(*d));
	*slot_of(custom, name, pseudo) = ++custom->n_declared;
	d->name = name;
	d->pseudo = pseudo;
	return d;
}

static css_error cascade_custom(css_code_t opv, const css_code_t *words,
		uint32_t n, css_select_state *state)
{
	lwc_string *name;
	declared *d;
	css_error error;

	error = css__stylesheet_string_get((css_stylesheet *) state->declaring,
			words[0], &name);
	if (error != CSS_OK)
		return error;
	d = get_declared(state->custom, name, state->current_pseudo);
	if (d == NULL)
		return CSS_NOMEM;
	if (css__outranks(&d->prop, isImportant(opv), state,
			FLAG_VALUE__NONE)) {
		d->sheet = state->declaring;
		d->words = words + 1;
		d->n = n - 1;
	}
	return CSS_OK;
}

static css_error cascade_var(css_code_t opv, const css_code_t *words,
		uint32_t n, css_select_state *state)
{
	css_custom_state *custom = state->custom;
	bool any = false;
	uint32_t i;

	if (custom->n_pending == custom->pending_size) {
		uint32_t size = custom->pending_size * 2 + 16;
		pending *more = realloc(custom->pending, size * sizeof(*more));

		if (more == NULL)
			return CSS_NOMEM;
		custom->pending = more;
		custom->pending_size = size;
	}

	state->pending = custom->n_pending + 1;
	for (i = 0; i < words[1]; i++)
		any |= css__outranks_existing(words[2 + i], isImportant(opv),
				state, FLAG_VALUE__NONE);
	state->pending = 0;
	if (any) {
		pending *p = &custom->pending[custom->n_pending++];

		p->sheet = state->declaring;
		p->words = words;
		p->n = n;
		p->pseudo = state->current_pseudo;
	}
	return CSS_OK;
}

/* documented in custom.h */
css_error css__custom_cascade(css_code_t opv, css_style *style,
		css_select_state *state)
{
	const uint32_t n = style->bytecode[0];
	const css_code_t *words = style->bytecode + 1;

	advance_bytecode(style, (n + 1) * sizeof(css_code_t));
	if (state->custom == NULL) {
		state->custom = calloc(1, sizeof(*state->custom));
		if (state->custom == NULL)
			return CSS_NOMEM;
	}
	state->declaring = style->sheet;
	return (int) getOpcode(opv) == CSS_OP_CUSTOM ?
			cascade_custom(opv, words, n, state) :
			cascade_var(opv, words, n, state);
}

/* ── Values ────────────────────────────────────────────────────────────── */

/** Tokens that a value is made of; their strings are others' */
typedef struct tokens {
	token *tokens;
	uint32_t n, size;
} tokens;

/** The making of a map */
typedef struct making {
	css_custom_state *custom;
	css_pseudo_element pseudo;
	const css_custom_properties *inherited;
	uint32_t *open;			/**< Those that are open, in order */
	uint32_t n_open, index, depth;
} making;

static bool add_token(tokens *to, css_token_type type, lwc_string *string)
{
	if (type == CSS_TOKEN_S && to->n > 0 &&
			to->tokens[to->n - 1].type == CSS_TOKEN_S)
		return true;
	if (to->n == MAX_TOKENS)
		return false;
	if (to->n == to->size) {
		uint32_t size = to->size * 2 + 32;
		token *more = realloc(to->tokens, size * sizeof(*more));

		if (more == NULL)
			return false;
		to->tokens = more;
		to->size = size;
	}
	to->tokens[to->n].type = type;
	to->tokens[to->n++].string = string;
	return true;
}

/**
 * Add tokens, with what var() stand for in their place
 *
 * \param custom  To find values of those yet to be in a map, or NULL
 * \return false if that makes them invalid
 */
static bool replace(const css_custom_state *custom, css_pseudo_element pseudo,
		const css_custom_properties *map, const css_stylesheet *sheet,
		const css_code_t *words, uint32_t n, uint32_t depth,
		tokens *to)
{
	uint32_t i, k;

	if (depth > CSS_VAR_MAX_DEPTH)
		return false;
	for (i = 0; i < n; i++) {
		const declared *d;
		const value *v;
		css_var var;

		if (css__is_var(sheet, words[i]) == false) {
			if (add_token(to, CSS_WORD_TYPE(words[i]),
					css__word_string(sheet, words[i])) ==
					false)
				return false;
			continue;
		}
		if (css__read_var(sheet, words, n, i, &var) == false)
			return false;
		d = custom != NULL ? find_declared(custom, var.name, pseudo) :
				NULL;
		if (d != NULL && d->is != INHERITED)
			v = d->is == KNOWN ? d->value : NULL;
		else
			v = find_value(map, var.name);
		if (v != NULL) {
			for (k = 0; k < v->n; k++) {
				if (add_token(to, v->tokens[k].type,
						v->tokens[k].string) == false)
					return false;
			}
		} else if (var.has_fallback == false || replace(custom, pseudo,
				map, sheet, words + var.fallback,
				var.end - var.fallback, depth + 1, to) ==
				false) {
			return false;
		}
		i = var.end;
	}
	return true;
}

static bool is_word(const token *t, const char *word)
{
	return t->type == CSS_TOKEN_IDENT && t->string != NULL &&
			lwc_string_length(t->string) == strlen(word) &&
			strncasecmp(lwc_string_data(t->string), word,
					strlen(word)) == 0;
}

/** Give a property its value, when those it refers to have theirs */
static void make_value(const making *m, declared *d)
{
	tokens made = { NULL, 0, 0 };
	uint32_t i, from = 0;

	if (replace(m->custom, m->pseudo, m->inherited, d->sheet, d->words,
			d->n, 0, &made) == false)
		goto done;

	while (from < made.n && made.tokens[from].type == CSS_TOKEN_S)
		from++;
	while (made.n > from && made.tokens[made.n - 1].type == CSS_TOKEN_S)
		made.n--;
	if (made.n - from == 1) {
		const token *t = &made.tokens[from];

		if (is_word(t, "initial"))
			goto done;
		/* No origin before the author's sets any: "revert" is as
		 * "unset" */
		if (is_word(t, "inherit") || is_word(t, "unset") ||
				is_word(t, "revert")) {
			d->is = INHERITED;
			goto done;
		}
	}

	if (made.n - from > MAX_ALL_TOKENS - m->custom->n_tokens)
		goto done;
	m->custom->n_tokens += made.n - from;
	d->value = malloc(sizeof(value) + (made.n - from) * sizeof(token));
	if (d->value == NULL)
		goto done;
	d->is = KNOWN;
	d->value->count = 1;
	d->value->n = made.n - from;
	for (i = 0; i < d->value->n; i++) {
		d->value->tokens[i] = made.tokens[from + i];
		if (made.tokens[from + i].string != NULL)
			lwc_string_ref(made.tokens[from + i].string);
	}
done:
	free(made.tokens);
}

/**
 * Make the value of a property and of those it refers to before
 *
 * Those that refer to each other in a circle, which are a strongly connected
 * component (Tarjan), and one that refers to itself stay invalid; one that
 * only refers to such a one does not.
 */
static void look_at(making *m, declared *d)
{
	bool circular = false;
	uint32_t i;

	d->index = d->low = ++m->index;
	d->open = true;
	m->open[m->n_open++] = d - m->custom->declared;

	if (m->depth == CSS_VAR_MAX_DEPTH) {
		circular = true;
	} else {
		m->depth++;
		for (i = 0; i < d->n; i++) {
			declared *other;
			css_var var;

			if (css__is_var(d->sheet, d->words[i]) == false ||
					css__read_var(d->sheet, d->words, d->n,
						i, &var) == false)
				continue;
			other = find_declared(m->custom, var.name, m->pseudo);
			if (other == NULL)
				continue;
			if (other == d)
				circular = true;
			if (other->index == 0)
				look_at(m, other);
			if (other->open && other->low < d->low)
				d->low = other->low;
		}
		m->depth--;
	}

	if (d->low != d->index)
		return;
	if (&m->custom->declared[m->open[m->n_open - 1]] != d)
		circular = true;
	do {
		i = m->open[--m->n_open];
		m->custom->declared[i].open = false;
	} while (&m->custom->declared[i] != d);
	if (circular == false)
		make_value(m, d);
}

/** Make the map of an element or a pseudo-element */
static css_error make_map(css_custom_state *custom, css_pseudo_element pseudo,
		css_custom_properties *inherited, css_custom_properties **map)
{
	making m = { custom, pseudo, inherited, NULL, 0, 0, 0 };
	css_custom_properties *made;
	uint32_t i, n = 0;

	*map = css_custom_properties_ref(inherited);
	for (i = 0; i < custom->n_declared; i++)
		n += custom->declared[i].pseudo == pseudo;
	if (n == 0)
		return CSS_OK;

	m.open = malloc(n * sizeof(*m.open));
	made = malloc(sizeof(*made) + n * sizeof(entry));
	if (m.open == NULL || made == NULL) {
		free(m.open);
		free(made);
		return CSS_NOMEM;
	}
	made->n = 0;
	for (i = 0; i < custom->n_declared; i++) {
		declared *d = &custom->declared[i];

		if (d->pseudo != pseudo)
			continue;
		if (d->index == 0)
			look_at(&m, d);
	}
	free(m.open);
	for (i = 0; i < custom->n_declared; i++) {
		declared *d = &custom->declared[i];

		/* What is so already is not set again: a rule for all elements
		 * makes one map, not one for each depth */
		if (d->pseudo != pseudo || d->is == INHERITED || same_value(
				d->value, find_value(inherited, d->name)))
			continue;
		made->entries[made->n].name = lwc_string_ref(d->name);
		made->entries[made->n++].value = d->value;
		if (d->value != NULL)
			d->value->count++;
	}
	if (made->n == 0) {
		free(made);
		return CSS_OK;
	}
	made->inherited = *map;
	*map = intern(made);
	return CSS_OK;
}

/** Set the longhands that a declaration with var() is to set */
static css_error apply(css_select_state *state, uint32_t number,
		const css_custom_properties *map)
{
	const pending *p = &state->custom->pending[number - 1];
	const css_code_t *longhands = p->words + 2;
	const uint32_t n = p->words[1];
	css_stylesheet scratch;
	css_style none = { NULL, 0, 0, NULL }, *style = NULL, s;
	parserutils_vector *vector = NULL;
	tokens made = { NULL, 0, 0 };
	css_error error = CSS_OK;
	uint32_t i;
	bool any = false;

	/* Each is "unset" if the value turns out to be invalid */
	state->resolving = number;
	for (i = 0; i < n && error == CSS_OK; i++) {
		if (state->props[longhands[i]][p->pseudo].pending != number)
			continue;
		any = true;
		none.bytecode = NULL;
		error = prop_dispatch[longhands[i]].cascade(buildOPV(
				longhands[i], FLAG_UNSET, 0), &none, state);
	}

	if (any && error == CSS_OK && replace(NULL, p->pseudo, map, p->sheet,
			longhands + n, p->n - 2 - n, 0, &made)) {
		css_token t;

		memset(&t, 0, sizeof(t));
		if (parserutils_vector_create(sizeof(css_token), made.n + 1,
				&vector) != PARSERUTILS_OK)
			error = CSS_NOMEM;
		for (i = 0; i < made.n && error == CSS_OK; i++) {
			t.type = made.tokens[i].type;
			t.idata = made.tokens[i].string;
			if (parserutils_vector_append(vector, &t) !=
					PARSERUTILS_OK)
				error = CSS_NOMEM;
		}
		if (error == CSS_OK) {
			error = css__parse_replaced(p->sheet, p->words[0],
					vector, &scratch, &style);
			if (error == CSS_OK) {
				s = *style;
				while (s.used > 0 && error == CSS_OK) {
					css_code_t opv = *s.bytecode;

					advance_bytecode(&s, sizeof(opv));
					error = prop_dispatch[getOpcode(opv)].
							cascade(opv, &s, state);
				}
				css__stylesheet_style_destroy(style);
			} else if (error == CSS_INVALID) {
				error = CSS_OK;
			}
			css__clear_scratch(&scratch);
		}
		if (vector != NULL)
			parserutils_vector_destroy(vector);
	}
	free(made.tokens);

	state->resolving = 0;
	for (i = 0; i < n; i++) {
		prop_state *prop = &state->props[longhands[i]][p->pseudo];

		if (prop->pending == number)
			prop->pending = 0;
	}
	return error;
}

/* documented in custom.h */
css_error css__custom_resolve(css_select_state *state)
{
	css_custom_state *custom = state->custom;
	css_error error;
	uint32_t i, pseudo;

	error = make_map(custom, CSS_PSEUDO_ELEMENT_NONE, state->inherited,
			&state->results->custom);

	for (pseudo = CSS_PSEUDO_ELEMENT_NONE; error == CSS_OK &&
			pseudo < CSS_PSEUDO_ELEMENT_COUNT; pseudo++) {
		css_custom_properties *map = NULL;

		if (state->results->styles[pseudo] == NULL)
			continue;
		if (pseudo != CSS_PSEUDO_ELEMENT_NONE)
			error = make_map(custom, pseudo, state->results->custom,
					&map);
		state->current_pseudo = pseudo;
		state->computed = state->results->styles[pseudo];
		for (i = 0; i < custom->n_pending && error == CSS_OK; i++) {
			if (custom->pending[i].pseudo == pseudo)
				error = apply(state, i + 1, pseudo ==
						CSS_PSEUDO_ELEMENT_NONE ?
						state->results->custom : map);
		}
		css_custom_properties_unref(map);
	}
	return error;
}

/* ── Declarations as text ──────────────────────────────────────────────── */

/* documented in custom.h */
void css__custom_pending_text(const css_custom_state *custom, uint32_t number,
		uint32_t *property, textbuf *b)
{
	const pending *p = &custom->pending[number - 1];
	const uint32_t before = 2 + p->words[1];

	*property = p->words[0];
	css__text_words(b, p->sheet, p->words + before, p->n - before);
}

/* documented in custom.h */
bool css__custom_declared(const css_custom_state *custom, uint32_t index,
		lwc_string **name, bool *important, textbuf *b)
{
	const declared *d;

	if (custom == NULL || index >= custom->n_declared)
		return false;
	d = &custom->declared[index];
	*name = d->name;
	*important = d->prop.important;
	css__text_words(b, d->sheet, d->words, d->n);
	return true;
}
