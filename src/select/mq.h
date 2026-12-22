/*
 * This file is part of LibCSS
 * Licensed under the MIT License,
 *                http://www.opensource.org/licenses/mit-license.php
 *
 * Copyright 2018 Michael Drake <tlsa@netsurf-browser.org>
 */

#ifndef css_select_mq_h_
#define css_select_mq_h_

#include <string.h>
#include <strings.h>

#include "select/helpers.h"
#include "select/strings.h"
#include "select/unit.h"
#include "utils/utils.h"

static inline css_fixed mq_len2px(const css_unit_ctx *unit_ctx,
		css_fixed len, uint32_t unit)
{
	/* of a container: by its style (Containment 3, 3.4) */
	return unit_ctx->container_style != NULL ?
			css_unit_len2css_px(unit_ctx->container_style,
			unit_ctx, len, css__to_css_unit(unit)) :
			css_unit_len2px_mq(unit_ctx, len,
			css__to_css_unit(unit));
}

/**
 * Read a media feature's value as a length in pixels
 *
 * \return false if it is none; a zero needs no unit.
 */
static inline bool mq_value_as_px(const css_mq_value *value,
		const css_unit_ctx *unit_ctx, css_fixed *px)
{
	if (value->type == CSS_MQ_VALUE_TYPE_NUM &&
			value->data.num_or_ratio == 0) {
		*px = 0;
		return true;
	}
	if (value->type == CSS_MQ_VALUE_TYPE_SUM) {
		int i;

		*px = 0;
		for (i = 0; i < 2; i++)
			*px = css_add_fixed(*px, mq_len2px(unit_ctx,
					value->data.sum.len[i],
					value->data.sum.unit[i]));
		return true;
	}
	if (value->type != CSS_MQ_VALUE_TYPE_DIM) {
		return false;
	}

	if (value->data.dim.unit != UNIT_PX) {
		*px = mq_len2px(unit_ctx, value->data.dim.len,
				value->data.dim.unit);
	} else {
		*px = value->data.dim.len;
	}
	return true;
}

/** Tell whether "left op right" is so */
static inline bool mq_compare(css_fixed left, css_mq_feature_op op,
		css_fixed right)
{
	switch (op) {
	case CSS_MQ_FEATURE_OP_LT:  return left <  right;
	case CSS_MQ_FEATURE_OP_LTE: return left <= right;
	case CSS_MQ_FEATURE_OP_EQ:  return left == right;
	case CSS_MQ_FEATURE_OP_GTE: return left >= right;
	case CSS_MQ_FEATURE_OP_GT:  return left >  right;
	default:
		return false;
	}
}

static inline bool mq_match_feature_length(const css_mq_feature *feat,
		const css_fixed client_len, const css_unit_ctx *unit_ctx)
{
	css_fixed v;

	if (feat->op == CSS_MQ_FEATURE_OP_BOOL) {
		return client_len != 0;
	}
	if (!mq_value_as_px(&feat->value, unit_ctx, &v) ||
			!mq_compare(v, feat->op, client_len)) {
		return false;
	}
	return feat->op2 == CSS_MQ_FEATURE_OP_UNUSED ||
			(mq_value_as_px(&feat->value2, unit_ctx, &v) &&
			mq_compare(client_len, feat->op2, v));
}

static inline bool mq_match_feature_number(const css_mq_feature *feat,
		const css_fixed client_value)
{
	if (feat->op == CSS_MQ_FEATURE_OP_BOOL) {
		return client_value != 0;
	}
	if (feat->value.type != CSS_MQ_VALUE_TYPE_NUM ||
			!mq_compare(feat->value.data.num_or_ratio, feat->op,
					client_value)) {
		return false;
	}
	return feat->op2 == CSS_MQ_FEATURE_OP_UNUSED ||
			(feat->value2.type == CSS_MQ_VALUE_TYPE_NUM &&
			mq_compare(client_value, feat->op2,
					feat->value2.data.num_or_ratio));
}

static inline bool mq_match_feature_orientation(const css_mq_feature *feat,
		const css_media *media)
{
	/* Media Queries 4, 4.4: a square is portrait */
	const char *now = media->width > media->height ?
			"landscape" : "portrait";
	const char *want;
	size_t i, len;

	if (feat->op == CSS_MQ_FEATURE_OP_BOOL) {
		return true;
	}
	if (feat->op != CSS_MQ_FEATURE_OP_EQ ||
			feat->value.type != CSS_MQ_VALUE_TYPE_IDENT ||
			feat->value.data.ident == NULL) {
		return false;
	}
	want = lwc_string_data(feat->value.data.ident);
	len = lwc_string_length(feat->value.data.ident);
	for (i = 0; i < len && now[i] != '\0'; i++) {
		if ((want[i] | 0x20) != now[i]) {
			return false;
		}
	}
	return i == len && now[i] == '\0';
}

static inline bool mq_match_feature_eq_ident_op1(
		css_mq_feature_op op,
		const css_mq_value *value,
		const lwc_string *client_value)
{
	bool is_match;

	if (value->type != CSS_MQ_VALUE_TYPE_IDENT) {
		return false;
	}

	if (value->data.ident == NULL || client_value == NULL) {
		return false;
	}

	switch (op) {
	case CSS_MQ_FEATURE_OP_EQ:
		return (lwc_string_isequal(value->data.ident,
				client_value, &is_match) == lwc_error_ok) &&
				is_match;
	default:
		return false;
	}
}

static inline bool mq_match_feature_ratio(const css_mq_feature *feat,
		const css_media *media)
{
	css_fixed now = media->height != 0 ? css_divide_fixed(media->width,
			media->height) : 0;

	if (feat->op == CSS_MQ_FEATURE_OP_BOOL) {
		return true;
	}
	if ((feat->value.type != CSS_MQ_VALUE_TYPE_RATIO &&
			feat->value.type != CSS_MQ_VALUE_TYPE_NUM) ||
			!mq_compare(feat->value.data.num_or_ratio, feat->op,
					now)) {
		return false;
	}
	return feat->op2 == CSS_MQ_FEATURE_OP_UNUSED ||
			((feat->value2.type == CSS_MQ_VALUE_TYPE_RATIO ||
			feat->value2.type == CSS_MQ_VALUE_TYPE_NUM) &&
			mq_compare(now, feat->op2,
					feat->value2.data.num_or_ratio));
}

/** Media Queries 4, 3.1: what is not known is not so, and not not so */
typedef enum {
	MQ_FALSE,
	MQ_TRUE,
	MQ_UNKNOWN
} mq_result;

/**
 * Match a feature that is the same for every page here
 *
 * Nothing is animated and :hover matches nothing, so pages are told to show
 * what they have without either.
 */
static inline mq_result mq_match_feature_fixed(const css_mq_feature *feat)
{
	static const struct {
		const char *name, *value;
		bool is_none;	/* not so when asked without a value */
	} features[] = {
		{ "any-hover", "none", true },
		{ "any-pointer", "fine", false },
		{ "display-mode", "browser", false },
		{ "dynamic-range", "standard", false },
		{ "forced-colors", "none", true },
		{ "hover", "none", true },
		{ "inverted-colors", "none", true },
		{ "pointer", "fine", false },
		{ "prefers-contrast", "no-preference", true },
		{ "prefers-reduced-data", "no-preference", true },
		{ "prefers-reduced-motion", "reduce", false },
		{ "prefers-reduced-transparency", "no-preference", true },
		{ "scripting", "enabled", false }
	};
	const char *name = lwc_string_data(feat->name);
	size_t len = lwc_string_length(feat->name), i;

	for (i = 0; i < sizeof(features) / sizeof(features[0]); i++) {
		const char *value = features[i].value;

		if (strlen(features[i].name) != len || memcmp(name,
				features[i].name, len) != 0)
			continue;
		if (feat->op == CSS_MQ_FEATURE_OP_BOOL)
			return features[i].is_none ? MQ_FALSE : MQ_TRUE;
		return feat->op == CSS_MQ_FEATURE_OP_EQ && feat->value.type ==
				CSS_MQ_VALUE_TYPE_IDENT &&
				lwc_string_length(feat->value.data.ident) ==
				strlen(value) && strncasecmp(lwc_string_data(
				feat->value.data.ident), value,
				strlen(value)) == 0 ? MQ_TRUE : MQ_FALSE;
	}
	return MQ_UNKNOWN;
}

/**
 * Match media query features.
 *
 * \param[in] feat      Condition to match.
 * \param[in] unit_ctx  Current unit conversion context.
 * \param[in] media     Current media spec, to check against feat.
 * \return whether the feature matches
 */
static inline mq_result mq_match_feature(
		const css_mq_feature *feat,
		const css_unit_ctx *unit_ctx,
		const css_media *media,
		const css_select_strings *str)
{
	bool match;

	/* TODO: Use interned string for comparison. */
	if (lwc_string_isequal(feat->name,
			str->width, &match) == lwc_error_ok &&
			match == true) {
		return mq_match_feature_length(feat, media->width, unit_ctx);

	} else if (lwc_string_isequal(feat->name,
			str->height, &match) == lwc_error_ok &&
			match == true) {
		return mq_match_feature_length(feat, media->height, unit_ctx);

	} else if (lwc_string_isequal(feat->name,
			str->prefers_color_scheme, &match) == lwc_error_ok &&
			match == true) {
		if (mq_match_feature_eq_ident_op1(feat->op, &feat->value,
				media->prefers_color_scheme) ||
		    feat->op == CSS_MQ_FEATURE_OP_BOOL) {
			return true;
		}

		return false;

	} else if (lwc_string_isequal(feat->name,
			str->color, &match) == lwc_error_ok &&
			match == true) {
		return mq_match_feature_number(feat, media->color);

	} else if (lwc_string_isequal(feat->name,
			str->color_index, &match) == lwc_error_ok &&
			match == true) {
		return mq_match_feature_number(feat, media->color_index);

	} else if (lwc_string_isequal(feat->name,
			str->monochrome, &match) == lwc_error_ok &&
			match == true) {
		return mq_match_feature_number(feat, media->monochrome);

	} else if (lwc_string_isequal(feat->name,
			str->grid, &match) == lwc_error_ok &&
			match == true) {
		return mq_match_feature_number(feat, media->grid);

	} else if (lwc_string_isequal(feat->name,
			str->orientation, &match) == lwc_error_ok &&
			match == true) {
		return mq_match_feature_orientation(feat, media);
	}

	if (lwc_string_length(feat->name) == SLEN("aspect-ratio") &&
			memcmp(lwc_string_data(feat->name), "aspect-ratio",
					SLEN("aspect-ratio")) == 0) {
		return mq_match_feature_ratio(feat, media);
	}
	return mq_match_feature_fixed(feat);
}

/**
 * Match media query conditions.
 *
 * \param[in] cond      Condition to match.
 * \param[in] unit_ctx  Current unit conversion context.
 * \param[in] media     Current media spec, to check against cond.
 * \return whether the condition matches
 */
static inline mq_result mq_match_condition(
		const css_mq_cond *cond,
		const css_unit_ctx *unit_ctx,
		const css_media *media,
		const css_select_strings *str)
{
	/* "and" goes on while all are true, "or" while none is */
	const mq_result end = cond->op ? MQ_TRUE : MQ_FALSE;
	mq_result matched = cond->op ? MQ_FALSE : MQ_TRUE;

	for (uint32_t i = 0; i < cond->nparts; i++) {
		mq_result part_matched;
		if (cond->parts[i]->type == CSS_MQ_FEATURE) {
			part_matched = mq_match_feature(
					cond->parts[i]->data.feat,
					unit_ctx, media, str);
		} else if (cond->parts[i]->type == CSS_MQ_UNKNOWN) {
			part_matched = MQ_UNKNOWN;
		} else {
			assert(cond->parts[i]->type == CSS_MQ_COND);
			part_matched = mq_match_condition(
					cond->parts[i]->data.cond,
					unit_ctx, media, str);
		}

		if (part_matched == end) {
			matched = end;
			break; /* Short-circuit */
		} else if (part_matched == MQ_UNKNOWN) {
			matched = MQ_UNKNOWN;
		}
	}

	if (cond->negate && matched != MQ_UNKNOWN) {
		return matched == MQ_TRUE ? MQ_FALSE : MQ_TRUE;
	}
	return matched;
}

/**
 * Test whether media query list matches current media.
 *
 * If anything in the list matches, the list matches.  If none match
 * it doesn't match.
 *
 * \param[in] m         Media query list.
 * \param[in] unit_ctx  Current unit conversion context.
 * \param[in] media     Current media spec, to check against m.
 * \return true if media query list matches media
 */
static inline bool mq__list_match(
		const css_mq_query *m,
		const css_unit_ctx *unit_ctx,
		const css_media *media,
		const css_select_strings *str)
{
	for (; m != NULL; m = m->next) {
		/* "not" is for the type and the condition together */
		mq_result matched = (m->type & media->type) ?
				MQ_TRUE : MQ_FALSE;

		if (matched == MQ_TRUE && m->cond != NULL) {
			matched = mq_match_condition(m->cond,
					unit_ctx, media, str);
		}
		if (matched == (m->negate_type ? MQ_FALSE : MQ_TRUE)) {
			/* We have a match, no need to look further. */
			return true;
		}
	}

	return false;
}

/**
 * Test whether the rule applies for current media.
 *
 * \param rule      Rule to test
 * \param unit_ctx  Current unit conversion context.
 * \param media     Current media spec
 * \return true iff chain's rule applies for media
 */
static inline bool mq_rule_good_for_media(
		const css_rule *rule,
		const css_unit_ctx *unit_ctx,
		const css_media *media,
		const css_select_strings *str)
{
	bool applies = true;
	const css_rule *ancestor = rule;

	while (ancestor != NULL) {
		const css_rule_media *m = (const css_rule_media *) ancestor;

		if (ancestor->type == CSS_RULE_MEDIA) {
			applies = mq__list_match(m->media,
					unit_ctx, media, str);
			if (applies == false) {
				break;
			}
		}

		if (ancestor->ptype != CSS_RULE_PARENT_STYLESHEET) {
			ancestor = ancestor->parent;
		} else {
			ancestor = NULL;
		}
	}

	return applies;
}

#endif
