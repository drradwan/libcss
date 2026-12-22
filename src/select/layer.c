/*
 * This file is part of LibCSS
 * Licensed under the MIT License,
 *                http://www.opensource.org/licenses/mit-license.php
 *
 * Copyright 2026 Senfoni Authors
 */

#include <stdlib.h>
#include <string.h>

#include "select/layer.h"
#include "select/select.h"
#include "select/mq.h"

/** Safety limit: beyond it a layer ranks as the last one does */
#define MAX_LAYERS (CSS_LAYER_NONE - 1)

/* documented in layer.h */
void css__layers_forget(css_layer_ranks *ranks)
{
	uint32_t i;

	for (i = 0; i < ranks->n; i++)
		lwc_string_unref(ranks->layers[i].name);
	free(ranks->layers);
	memset(ranks, 0, sizeof(*ranks));
}

static css_error add(css_layer_ranks *ranks, lwc_string *name)
{
	const char *data = lwc_string_data(name);
	const char *dot = NULL;
	struct css_layer_rank *grown;
	size_t len = lwc_string_length(name), i;
	uint32_t k;

	for (k = 0; k < ranks->n; k++)
		if (ranks->layers[k].name == name)
			return CSS_OK;

	/* "a.b" names "a" too, if nothing did before */
	for (i = 0; i < len; i++)
		if (data[i] == '.')
			dot = data + i;
	if (dot != NULL) {
		lwc_string *outer;
		css_error error;

		if (lwc_intern_string(data, dot - data, &outer) !=
				lwc_error_ok)
			return CSS_NOMEM;
		error = add(ranks, outer);
		lwc_string_unref(outer);
		if (error != CSS_OK)
			return error;
	}

	grown = realloc(ranks->layers, (ranks->n + 1) * sizeof(*grown));
	if (grown == NULL)
		return CSS_NOMEM;
	ranks->layers = grown;
	grown[ranks->n].name = lwc_string_ref(name);
	grown[ranks->n++].rank = 0;
	return CSS_OK;
}

static css_error add_rules(css_layer_ranks *ranks, const css_rule *rule,
		const css_unit_ctx *unit_ctx, const css_media *media,
		const css_select_strings *str)
{
	css_error error = CSS_OK;
	uint32_t i;

	for (; rule != NULL && error == CSS_OK; rule = rule->next) {
		if (rule->type == CSS_RULE_IMPORT) {
			const css_rule_import *import =
					(const css_rule_import *) rule;

			if (import->sheet != NULL && mq__list_match(
					import->media, unit_ctx, media, str))
				error = css__layers_add_sheet(ranks,
						import->sheet, unit_ctx, media,
						str);
		} else if (rule->type == CSS_RULE_MEDIA) {
			const css_rule_media *group =
					(const css_rule_media *) rule;

			if (mq__list_match(group->media, unit_ctx, media,
					str) == false)
				continue;
			for (i = 0; i < group->n_names && error == CSS_OK; i++)
				error = add(ranks, group->names[i]);
			if (error == CSS_OK)
				error = add_rules(ranks, group->first_child,
						unit_ctx, media, str);
		}
	}
	return error;
}

/* documented in layer.h */
css_error css__layers_add_sheet(css_layer_ranks *ranks,
		const css_stylesheet *sheet, const css_unit_ctx *unit_ctx,
		const css_media *media, const css_select_strings *str)
{
	return add_rules(ranks, sheet->rule_list, unit_ctx, media, str);
}

/** Whether a layer is directly in another, or in none for NULL */
static bool is_in(lwc_string *name, lwc_string *outer)
{
	const char *data = lwc_string_data(name);
	size_t len = lwc_string_length(name);
	size_t skip = outer != NULL ? lwc_string_length(outer) + 1 : 0;

	if (outer != NULL && (len <= skip || data[skip - 1] != '.' ||
			memcmp(data, lwc_string_data(outer), skip - 1) != 0))
		return false;
	return memchr(data + skip, '.', len - skip) == NULL;
}

static void rank_in(css_layer_ranks *ranks, lwc_string *outer, uint32_t *next)
{
	uint32_t i;

	for (i = 0; i < ranks->n; i++) {
		if (is_in(ranks->layers[i].name, outer) == false)
			continue;
		rank_in(ranks, ranks->layers[i].name, next);
		ranks->layers[i].rank = *next < MAX_LAYERS ? (*next)++ :
				MAX_LAYERS;
	}
}

/* documented in layer.h */
css_error css__layers_rank(css_layer_ranks *ranks)
{
	uint32_t next = CSS_LAYER_PAGE;

	rank_in(ranks, NULL, &next);
	ranks->ready = true;
	return CSS_OK;
}

/* documented in layer.h */
uint16_t css__layer_of(const css_layer_ranks *ranks, const css_rule *rule)
{
	uint32_t i;

	if (ranks->n == 0)
		return CSS_LAYER_NONE;
	while (rule->ptype == CSS_RULE_PARENT_RULE) {
		rule = rule->parent;
		if (rule->type != CSS_RULE_MEDIA || ((const css_rule_media *)
				rule)->layer == NULL)
			continue;
		for (i = 0; i < ranks->n; i++)
			if (ranks->layers[i].name == ((const css_rule_media *)
					rule)->layer)
				return ranks->layers[i].rank;
	}
	return CSS_LAYER_NONE;
}
