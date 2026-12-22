/*
 * This file is part of LibCSS.
 * Licensed under the MIT License,
 *		  http://www.opensource.org/licenses/mit-license.php
 * Copyright 2016 John-Mark Bell <jmb@netsurf-browser.org>
 */

/* https://drafts.csswg.org/mediaqueries/ */

#include <string.h>

#include <libcss/fpmath.h>
#include <libcss/select.h>

#include "stylesheet.h"
#include "bytecode/bytecode.h"
#include "parse/mq.h"
#include "parse/properties/utils.h"
#include "parse/custom.h"
#include "utils/textbuf.h"
#include "utils/utils.h"

static void css__mq_value_destroy(css_mq_value *value)
{
	assert(value != NULL);

	if (value->type == CSS_MQ_VALUE_TYPE_IDENT) {
		lwc_string_unref(value->data.ident);
	}
}

static void css__mq_feature_destroy(css_mq_feature *feature)
{
	if (feature != NULL) {
		lwc_string_unref(feature->name);
		css__mq_value_destroy(&feature->value);
		css__mq_value_destroy(&feature->value2);
		free(feature);
	}
}

static void css__mq_cond_or_feature_destroy(
		css_mq_cond_or_feature *cond_or_feature);

static void css__mq_cond_destroy(css_mq_cond *cond)
{
	if (cond != NULL) {
		for (uint32_t i = 0; i < cond->nparts; i++) {
			css__mq_cond_or_feature_destroy(cond->parts[i]);
		}
		free(cond->parts);
		free(cond);
	}
}

static void css__mq_cond_or_feature_destroy(
		css_mq_cond_or_feature *cond_or_feature)
{
	if (cond_or_feature != NULL) {
		switch (cond_or_feature->type) {
		case CSS_MQ_FEATURE:
			css__mq_feature_destroy(cond_or_feature->data.feat);
			break;
		case CSS_MQ_COND:
			css__mq_cond_destroy(cond_or_feature->data.cond);
			break;
		case CSS_MQ_UNKNOWN:
			free(cond_or_feature->data.text);
			break;
		}
		free(cond_or_feature);
	}
}

void css__mq_query_destroy(css_mq_query *media)
{
	while (media != NULL) {
		css_mq_query *next = media->next;

		css__mq_cond_destroy(media->cond);
		free(media);

		media = next;
	}
}

static css_error mq_parse_condition(lwc_string **strings,
		const parserutils_vector *vector, int32_t *ctx,
		bool permit_or, uint32_t depth, css_mq_cond **cond);

static css_error mq_parse_ratio(
		const parserutils_vector *vector, int32_t *ctx,
		const css_token *numerator, css_fixed *ratio)
{
	const css_token *token;
	css_fixed num, den;
	size_t num_len, den_len;

	/* NUMBER ws* '/' ws* NUMBER */

	/* numerator, ws* already consumed */

	token = parserutils_vector_iterate(vector, ctx);
	if (token == NULL || tokenIsChar(token, '/') == false) {
		return CSS_INVALID;
	}

	consumeWhitespace(vector, ctx);

	token = parserutils_vector_iterate(vector, ctx);
	if (token == NULL || token->type != CSS_TOKEN_NUMBER) {
		return CSS_INVALID;
	}

	num = css__number_from_lwc_string(numerator->idata, true, &num_len);
	den = css__number_from_lwc_string(token->idata, true, &den_len);

	if (num == 0 || den == 0) {
		return CSS_INVALID;
	}

	*ratio = css_divide_fixed(num, den);

	return CSS_OK;
}

static css_error mq_create_feature(
		lwc_string *name,
		css_mq_feature **feature)
{
	css_mq_feature *f;

	f = malloc(sizeof(*f));
	if (f == NULL) {
		return CSS_NOMEM;
	}

	memset(f, 0, sizeof(*f));

	if (lwc_string_tolower(name, &f->name) != lwc_error_ok) {
		free(f);
		return CSS_NOMEM;
	}

	*feature = f;

	return CSS_OK;
}

/**
 * Read the rest of a calc() that adds up lengths, of two units at most
 */
static css_error mq_parse_calc(const parserutils_vector *vector, int32_t *ctx,
		css_mq_value *value)
{
	css_fixed len[2] = { 0, 0 };
	uint32_t unit[2] = { UNIT_PX, UNIT_PX };
	const css_token *token;
	bool minus = false;
	int n = 0, i;

	while (true) {
		const char *data;
		size_t consumed;
		css_fixed part;
		uint32_t kind = UNIT_PX;

		consumeWhitespace(vector, ctx);
		token = parserutils_vector_iterate(vector, ctx);
		if (token == NULL || token->type != CSS_TOKEN_DIMENSION)
			return CSS_INVALID;
		data = lwc_string_data(token->idata);
		part = css__number_from_lwc_string(token->idata, false,
				&consumed);
		if (css__parse_unit_keyword(data + consumed,
				lwc_string_length(token->idata) - consumed,
				&kind) != CSS_OK)
			return CSS_INVALID;
		for (i = 0; i < n && unit[i] != kind; i++)
			;
		if (i == 2)
			return CSS_INVALID;
		if (i == n)
			n++;
		unit[i] = kind;
		len[i] = minus ? css_subtract_fixed(len[i], part) :
				css_add_fixed(len[i], part);

		consumeWhitespace(vector, ctx);
		token = parserutils_vector_iterate(vector, ctx);
		if (tokenIsChar(token, ')'))
			break;
		minus = tokenIsChar(token, '-');
		if (minus == false && tokenIsChar(token, '+') == false)
			return CSS_INVALID;
	}
	if (n == 1) {
		value->type = CSS_MQ_VALUE_TYPE_DIM;
		value->data.dim.len = len[0];
		value->data.dim.unit = unit[0];
	} else {
		value->type = CSS_MQ_VALUE_TYPE_SUM;
		memcpy(value->data.sum.len, len, sizeof(len));
		memcpy(value->data.sum.unit, unit, sizeof(unit));
	}
	return CSS_OK;
}

/** Read an mf-value, and the space after it */
static css_error mq_parse_value(lwc_string **strings,
		const parserutils_vector *vector, int32_t *ctx,
		css_mq_value *value)
{
	const css_token *token = parserutils_vector_iterate(vector, ctx);
	css_error error = CSS_OK;
	size_t consumed;
	bool match;

	if (token == NULL)
		return CSS_INVALID;
	if (token->type == CSS_TOKEN_NUMBER) {
		consumeWhitespace(vector, ctx);
		if (tokenIsChar(parserutils_vector_peek(vector, *ctx), '/')) {
			value->type = CSS_MQ_VALUE_TYPE_RATIO;
			error = mq_parse_ratio(vector, ctx, token,
					&value->data.num_or_ratio);
		} else {
			value->type = CSS_MQ_VALUE_TYPE_NUM;
			value->data.num_or_ratio = css__number_from_lwc_string(
					token->idata, false, &consumed);
		}
	} else if (token->type == CSS_TOKEN_DIMENSION) {
		uint32_t unit = UNIT_PX;

		value->type = CSS_MQ_VALUE_TYPE_DIM;
		value->data.dim.len = css__number_from_lwc_string(
				token->idata, false, &consumed);
		error = css__parse_unit_keyword(lwc_string_data(token->idata) +
				consumed, lwc_string_length(token->idata) -
				consumed, &unit);
		value->data.dim.unit = unit;
	} else if (token->type == CSS_TOKEN_IDENT) {
		value->type = CSS_MQ_VALUE_TYPE_IDENT;
		value->data.ident = lwc_string_ref(token->idata);
	} else if (token->type == CSS_TOKEN_FUNCTION &&
			lwc_string_caseless_isequal(token->idata,
			strings[CALC], &match) == lwc_error_ok && match) {
		error = mq_parse_calc(vector, ctx, value);
	} else {
		error = CSS_INVALID;
	}
	if (error == CSS_OK)
		consumeWhitespace(vector, ctx);
	return error;
}

static css_error mq_parse_op(const css_token *token,
		css_mq_feature_op *op)
{
	size_t len;
	const char *data;

	if (token == NULL || token->type != CSS_TOKEN_CHAR)
		return CSS_INVALID;

	len = lwc_string_length(token->idata);
	data = lwc_string_data(token->idata);

	if (len == 2) {
		if (strncasecmp(data, "<=", 2) == 0)
			*op = CSS_MQ_FEATURE_OP_LTE;
		else if (strncasecmp(data, ">=", 2) == 0)
			*op = CSS_MQ_FEATURE_OP_GTE;
		else
			return CSS_INVALID;
	} else if (len == 1) {
		if (*data == '<')
			*op = CSS_MQ_FEATURE_OP_LT;
		else if (*data == '=')
			*op = CSS_MQ_FEATURE_OP_EQ;
		else if (*data == '>')
			*op = CSS_MQ_FEATURE_OP_GT;
		else
			return CSS_INVALID;
	} else {
		return CSS_INVALID;
	}

	return CSS_OK;
}


/**
 * Convert level 3 ranged descriptors into level 4 style.
 *
 * Helper for \ref mq_parse_range().
 *
 * \param[in] feature  Range feature to convert.
 * \return CSS_OK, or error code.
 *
 * This detects the min- and max- prefixes, strips them, and converts
 * the operator.
 */
static css_error mq_parse_range__convert_to_level_4(
		css_mq_feature *feature)
{
	lwc_string *new_name;
	const char *name = lwc_string_data(feature->name);

	if (feature->op != CSS_MQ_FEATURE_OP_EQ ||
			lwc_string_length(feature->name) <= 4) {
		return CSS_OK;
	}

	if (name[0] == 'm' && name[3] == '-') {
		if (name[1] == 'i' && name[2] == 'n') {
			if (lwc_intern_substring(feature->name,
					4, lwc_string_length(feature->name) - 4,
					&new_name) != lwc_error_ok) {
				return CSS_NOMEM;
			}
			lwc_string_unref(feature->name);
			feature->name = new_name;

			feature->op = CSS_MQ_FEATURE_OP_LTE;

		} else if (name[1] == 'a' && name[2] == 'x') {
			if (lwc_intern_substring(feature->name,
					4, lwc_string_length(feature->name) - 4,
					&new_name) != lwc_error_ok) {
				return CSS_NOMEM;
			}
			lwc_string_unref(feature->name);
			feature->name = new_name;

			feature->op = CSS_MQ_FEATURE_OP_GTE;
		}
	}

	return CSS_OK;
}

/** The operator that says the same with its sides changed */
static css_mq_feature_op mq_flip(css_mq_feature_op op)
{
	switch (op) {
	case CSS_MQ_FEATURE_OP_LT:  return CSS_MQ_FEATURE_OP_GT;
	case CSS_MQ_FEATURE_OP_LTE: return CSS_MQ_FEATURE_OP_GTE;
	case CSS_MQ_FEATURE_OP_GTE: return CSS_MQ_FEATURE_OP_LTE;
	case CSS_MQ_FEATURE_OP_GT:  return CSS_MQ_FEATURE_OP_LT;
	default:                    return op;
	}
}

static bool mq_is_less(css_mq_feature_op op)
{
	return op == CSS_MQ_FEATURE_OP_LT || op == CSS_MQ_FEATURE_OP_LTE;
}

/** Read a range, from its first token on */
static css_error mq_parse_range(lwc_string **strings,
		const parserutils_vector *vector, int32_t *ctx,
		css_mq_feature **feature)
{
	const css_token *token = parserutils_vector_peek(vector, *ctx);
	css_mq_feature f, *result;
	css_error error;
	bool name_first;

	/* <mf-range> = <mf-name> [ '<' | '>' ]? '='? <mf-value>
	 *            | <mf-value> [ '<' | '>' ]? '='? <mf-name>
	 *            | <mf-value> '<' '='? <mf-name> '<' '='? <mf-value>
	 *            | <mf-value> '>' '='? <mf-name> '>' '='? <mf-value>
	 */
	memset(&f, 0, sizeof(f));

	/* No feature that has a range takes an ident for its value */
	name_first = token != NULL && token->type == CSS_TOKEN_IDENT;
	if (name_first) {
		f.name = token->idata;
		parserutils_vector_iterate(vector, ctx);
		consumeWhitespace(vector, ctx);
	} else {
		error = mq_parse_value(strings, vector, ctx, &f.value);
		if (error != CSS_OK)
			return error;
	}

	error = mq_parse_op(parserutils_vector_iterate(vector, ctx), &f.op);
	if (error != CSS_OK)
		return error;
	consumeWhitespace(vector, ctx);

	if (name_first) {
		error = mq_parse_value(strings, vector, ctx, &f.value);
		if (error != CSS_OK)
			return error;
		f.op = mq_flip(f.op);
	} else {
		token = parserutils_vector_iterate(vector, ctx);
		if (token == NULL || token->type != CSS_TOKEN_IDENT)
			return CSS_INVALID;
		f.name = token->idata;
		consumeWhitespace(vector, ctx);

		if (tokenIsChar(parserutils_vector_peek(vector, *ctx), ')') ==
				false) {
			error = mq_parse_op(parserutils_vector_iterate(vector,
					ctx), &f.op2);
			if (error != CSS_OK)
				return error;
			/* Both the same way */
			if (f.op == CSS_MQ_FEATURE_OP_EQ ||
					f.op2 == CSS_MQ_FEATURE_OP_EQ ||
					mq_is_less(f.op) != mq_is_less(f.op2))
				return CSS_INVALID;
			consumeWhitespace(vector, ctx);
			error = mq_parse_value(strings, vector, ctx,
					&f.value2);
			if (error != CSS_OK)
				return error;
		}
	}

	if ((f.value.type == CSS_MQ_VALUE_TYPE_IDENT &&
			f.value.data.ident != NULL) ||
			(f.value2.type == CSS_MQ_VALUE_TYPE_IDENT &&
			f.value2.data.ident != NULL)) {
		if (f.value.type == CSS_MQ_VALUE_TYPE_IDENT)
			lwc_string_unref(f.value.data.ident);
		if (f.value2.type == CSS_MQ_VALUE_TYPE_IDENT)
			lwc_string_unref(f.value2.data.ident);
		return CSS_INVALID;
	}

	error = mq_create_feature(f.name, &result);
	if (error != CSS_OK)
		return error;
	f.name = result->name;		/* in lower case, with a reference */
	*result = f;
	*feature = result;
	return CSS_OK;
}

static css_error mq_parse_media_feature(lwc_string **strings,
		const parserutils_vector *vector, int32_t *ctx,
		css_mq_feature **feature)
{
	const css_token *name_or_value, *token;
	css_mq_feature *result;
	css_error error;
	int32_t start;

	/* <media-feature> = ( [ <mf-plain> | <mf-boolean> | <mf-range> ] )
	 * <mf-plain> = <mf-name> : <mf-value>
	 * <mf-boolean> = <mf-name>
	 * <mf-name> = <ident>
	 * <mf-value> = <number> | <dimension> | <ident> | <ratio>
	 */

	/* ( already consumed */

	consumeWhitespace(vector, ctx);

	start = *ctx;
	name_or_value = parserutils_vector_iterate(vector, ctx);
	if (name_or_value == NULL)
		return CSS_INVALID;

	if (name_or_value->type == CSS_TOKEN_IDENT) {
		consumeWhitespace(vector, ctx);

		token = parserutils_vector_peek(vector, *ctx);
		if (tokenIsChar(token, ')')) {
			/* mf-boolean */
			error = mq_create_feature(name_or_value->idata, &result);
			if (error != CSS_OK) {
				return error;
			}

			result->op = CSS_MQ_FEATURE_OP_BOOL;
		} else if (tokenIsChar(token, ':')) {
			/* mf-plain */
			parserutils_vector_iterate(vector, ctx);

			consumeWhitespace(vector, ctx);

			error = mq_create_feature(name_or_value->idata, &result);
			if (error != CSS_OK) {
				return error;
			}
			result->op = CSS_MQ_FEATURE_OP_EQ;

			error = mq_parse_value(strings, vector, ctx,
					&result->value);
			if (error != CSS_OK) {
				css__mq_feature_destroy(result);
				return error;
			}

			error = mq_parse_range__convert_to_level_4(result);
			if (error != CSS_OK) {
				css__mq_feature_destroy(result);
				return error;
			}
		} else {
			/* mf-range */
			*ctx = start;
			error = mq_parse_range(strings, vector, ctx, &result);
			if (error != CSS_OK) {
				return error;
			}

			consumeWhitespace(vector, ctx);
		}
	} else {
		/* mf-range */
		*ctx = start;
		error = mq_parse_range(strings, vector, ctx, &result);
		if (error != CSS_OK) {
			return error;
		}

		consumeWhitespace(vector, ctx);
	}

	token = parserutils_vector_iterate(vector, ctx);
	if (tokenIsChar(token, ')') == false) {
		css__mq_feature_destroy(result);
		return CSS_INVALID;
	}

	*feature = result;

	return CSS_OK;
}

/* Safety limit: brackets in brackets that are followed by recursion, each read
 * again where it is not known; pages nest two or three. Fails if larger: a page
 * can use up the stack */
#define MQ_MAX_DEPTH 32

/**
 * Read what may be a condition one day (Media Queries 4, 3, <general-enclosed>)
 *
 * \param ctx  At the bracket or the function; updated to after its end
 */
static css_error mq_parse_general_enclosed(
		const parserutils_vector *vector, int32_t *ctx,
		css_mq_cond_or_feature **result)
{
	css_token_type before = CSS_TOKEN_EOF;
	textbuf b = { NULL, 0, 0, false };
	const css_token *token;
	uint32_t depth = 0, n = 0;

	do {
		token = parserutils_vector_iterate(vector, ctx);
		if (token == NULL || token->type == CSS_TOKEN_INVALID_STRING) {
			free(b.text);
			return CSS_INVALID;
		}
		if (token->type == CSS_TOKEN_FUNCTION ||
				tokenIsChar(token, '(') ||
				tokenIsChar(token, '[') ||
				tokenIsChar(token, '{'))
			depth++;
		else if (tokenIsChar(token, ')') || tokenIsChar(token, ']') ||
				tokenIsChar(token, '}'))
			depth--;
		if (token->type != CSS_TOKEN_S)
			n++;
		css__text_token(&b, before, token->type,
				token->type == CSS_TOKEN_S ? NULL :
				token->idata);
		before = token->type;
	} while (depth > 0);

	/* "()" is none */
	if (n < 3) {
		free(b.text);
		return CSS_INVALID;
	}
	*result = calloc(1, sizeof(**result));
	if (*result == NULL) {
		free(b.text);
		return CSS_NOMEM;
	}
	(*result)->type = CSS_MQ_UNKNOWN;
	(*result)->data.text = css__text_done_any(&b);
	return CSS_OK;
}

static css_error mq_parse_media_in_parens(lwc_string **strings,
		const parserutils_vector *vector, int32_t *ctx, uint32_t depth,
		css_mq_cond_or_feature **cond_or_feature)
{
	const css_token *token;
	const int32_t start = *ctx;
	bool match;
	css_mq_cond_or_feature *result = NULL;
	css_error error = CSS_OK;

	/* <media-in-parens> = ( <media-condition> ) | <media-feature> | <general-enclosed>
	 */

	//LPAREN -> condition-or-feature
	//	  "not" or LPAREN -> condition
	//	  IDENT | NUMBER | DIMENSION | RATIO -> feature

	token = parserutils_vector_iterate(vector, ctx);
	if (token != NULL && token->type == CSS_TOKEN_FUNCTION) {
		*ctx = start;
		return mq_parse_general_enclosed(vector, ctx, cond_or_feature);
	}
	if (token == NULL || tokenIsChar(token, '(') == false ||
			depth >= MQ_MAX_DEPTH) {
		return CSS_INVALID;
	}

	consumeWhitespace(vector, ctx);

	token = parserutils_vector_peek(vector, *ctx);
	if (token == NULL) {
		return CSS_INVALID;
	}

	if (tokenIsChar(token, '(') || (token->type == CSS_TOKEN_IDENT &&
			lwc_string_caseless_isequal(token->idata,
				strings[NOT], &match) == lwc_error_ok &&
			match)) {
		css_mq_cond *cond;
		error = mq_parse_condition(strings, vector, ctx, true,
				depth + 1, &cond);
		if (error == CSS_OK) {
			token = parserutils_vector_iterate(vector, ctx);
			if (tokenIsChar(token, ')') == false) {
				css__mq_cond_destroy(cond);
				return CSS_INVALID;
			}

			result = malloc(sizeof(*result));
			if (result == NULL) {
				css__mq_cond_destroy(cond);
				return CSS_NOMEM;
			}
			memset(result, 0, sizeof(*result));
			result->type = CSS_MQ_COND;
			result->data.cond = cond;
			*cond_or_feature = result;
			return CSS_OK;
		}
	} else if (token->type == CSS_TOKEN_IDENT ||
			token->type == CSS_TOKEN_NUMBER ||
			token->type == CSS_TOKEN_DIMENSION ||
			token->type == CSS_TOKEN_FUNCTION) {
		css_mq_feature *feature;
		error = mq_parse_media_feature(strings, vector, ctx, &feature);
		if (error == CSS_OK) {
			result = malloc(sizeof(*result));
			if (result == NULL) {
				css__mq_feature_destroy(feature);
				return CSS_NOMEM;
			}
			memset(result, 0, sizeof(*result));
			result->type = CSS_MQ_FEATURE;
			result->data.feat = feature;
			*cond_or_feature = result;
			return CSS_OK;
		}
	}

	*ctx = start;
	return mq_parse_general_enclosed(vector, ctx, cond_or_feature);
}

static css_error mq_parse_condition(lwc_string **strings,
		const parserutils_vector *vector, int32_t *ctx,
		bool permit_or, uint32_t depth, css_mq_cond **cond)
{
	const css_token *token;
	bool match = false;
	int op = 0; /* Will be AND | OR once we've had one */
	css_mq_cond_or_feature *cond_or_feature, **parts;
	css_mq_cond *result;
	css_error error;

	/* <media-condition> = <media-not> | <media-in-parens> [ <media-and>* | <media-or>* ]
	 * <media-condition-without-or> = <media-not> | <media-in-parens> <media-and>*
	 * <media-not> = not <media-in-parens>
	 * <media-and> = and <media-in-parens>
	 * <media-or> = or <media-in-parens>
	 */

	token = parserutils_vector_peek(vector, *ctx);
	if (token != NULL && token->type == CSS_TOKEN_IDENT &&
			lwc_string_caseless_isequal(token->idata,
				strings[NOT], &match) != lwc_error_ok)
		return CSS_NOMEM;
	if (token == NULL || (tokenIsChar(token, '(') == false &&
			token->type != CSS_TOKEN_FUNCTION && match == false)) {
		return CSS_INVALID;
	}

	result = malloc(sizeof(*result));
	if (result == NULL) {
		return CSS_NOMEM;
	}
	memset(result, 0, sizeof(*result));

	if (match) {
		/* "not" */
		parserutils_vector_iterate(vector, ctx);
		consumeWhitespace(vector, ctx);

		error = mq_parse_media_in_parens(strings,
				vector, ctx, depth, &cond_or_feature);
		if (error != CSS_OK) {
			css__mq_cond_destroy(result);
			return CSS_INVALID;
		}

		result->negate = 1;
		result->parts = malloc(sizeof(*result->parts));
		if (result->parts == NULL) {
			css__mq_cond_or_feature_destroy(cond_or_feature);
			css__mq_cond_destroy(result);
			return CSS_NOMEM;
		}
		result->nparts = 1;
		result->parts[0] = cond_or_feature;

		*cond = result;

		return CSS_OK;
	}

	/* FOLLOW(media-condition) := RPAREN | COMMA | EOF */
	while (token != NULL && tokenIsChar(token, ')') == false &&
			tokenIsChar(token, ',') == false) {
		error = mq_parse_media_in_parens(strings, vector, ctx, depth,
				&cond_or_feature);
		if (error != CSS_OK) {
			css__mq_cond_destroy(result);
			return CSS_INVALID;
		}

		parts = realloc(result->parts,
				(result->nparts+1)*sizeof(*result->parts));
		if (parts == NULL) {
			css__mq_cond_or_feature_destroy(cond_or_feature);
			css__mq_cond_destroy(result);
			return CSS_NOMEM;
		}
		parts[result->nparts] = cond_or_feature;
		result->parts = parts;
		result->nparts++;

		consumeWhitespace(vector, ctx);

		token = parserutils_vector_peek(vector, *ctx);
		if (token != NULL && tokenIsChar(token, ')') == false &&
				tokenIsChar(token, ',') == false) {
			if (token->type != CSS_TOKEN_IDENT) {
				css__mq_cond_destroy(result);
				return CSS_INVALID;
			} else if (lwc_string_caseless_isequal(token->idata,
					strings[AND], &match) == lwc_error_ok &&
					match) {
				if (op != 0 && op != AND) {
					css__mq_cond_destroy(result);
					return CSS_INVALID;
				}
				op = AND;
			} else if (lwc_string_caseless_isequal(token->idata,
						strings[OR], &match) == lwc_error_ok &&
					match) {
				if (permit_or == false || (op != 0 && op != OR)) {
					css__mq_cond_destroy(result);
					return CSS_INVALID;
				}
				op = OR;
			} else {
				/* Neither AND nor OR */
				css__mq_cond_destroy(result);
				return CSS_INVALID;
			}

			parserutils_vector_iterate(vector, ctx);
			consumeWhitespace(vector, ctx);
		}
	}

	if (op == OR) {
		result->op = 1;
	}

	*cond = result;

	return CSS_OK;
}

/**
 * Parse a media query type.
 */
static css_error mq_parse_type(lwc_string **strings, lwc_string *type,
		uint64_t *result)
{
	bool match;
	css_error error = CSS_OK;

	if (type == NULL) {
		*result = CSS_MEDIA_ALL;
	} else if (lwc_string_caseless_isequal(
			type, strings[AURAL],
			&match) == lwc_error_ok && match) {
		*result = CSS_MEDIA_AURAL;
	} else if (lwc_string_caseless_isequal(
			type, strings[BRAILLE],
			&match) == lwc_error_ok && match) {
		*result = CSS_MEDIA_BRAILLE;
	} else if (lwc_string_caseless_isequal(
			type, strings[EMBOSSED],
			&match) == lwc_error_ok && match) {
		*result = CSS_MEDIA_EMBOSSED;
	} else if (lwc_string_caseless_isequal(
			type, strings[HANDHELD],
			&match) == lwc_error_ok && match) {
		*result = CSS_MEDIA_HANDHELD;
	} else if (lwc_string_caseless_isequal(
			type, strings[PRINT],
			&match) == lwc_error_ok && match) {
		*result = CSS_MEDIA_PRINT;
	} else if (lwc_string_caseless_isequal(
			type, strings[PROJECTION],
			&match) == lwc_error_ok && match) {
		*result = CSS_MEDIA_PROJECTION;
	} else if (lwc_string_caseless_isequal(
			type, strings[SCREEN],
			&match) == lwc_error_ok && match) {
		*result = CSS_MEDIA_SCREEN;
	} else if (lwc_string_caseless_isequal(
			type, strings[SPEECH],
			&match) == lwc_error_ok && match) {
		*result =  CSS_MEDIA_SPEECH;
	} else if (lwc_string_caseless_isequal(
			type, strings[TTY],
			&match) == lwc_error_ok && match) {
		*result = CSS_MEDIA_TTY;
	} else if (lwc_string_caseless_isequal(
			type, strings[TV],
			&match) == lwc_error_ok && match) {
		*result = CSS_MEDIA_TV;
	} else if (lwc_string_caseless_isequal(
			type, strings[ALL],
			&match) == lwc_error_ok && match) {
		*result = CSS_MEDIA_ALL;
	} else if (lwc_string_caseless_isequal(
			type, strings[NOT],
			&match) == lwc_error_ok && match) {
		error = CSS_INVALID;
	} else if (lwc_string_caseless_isequal(
			type, strings[AND],
			&match) == lwc_error_ok && match) {
		error = CSS_INVALID;
	} else if (lwc_string_caseless_isequal(
			type, strings[OR],
			&match) == lwc_error_ok && match) {
		error = CSS_INVALID;
	} else if (lwc_string_caseless_isequal(
			type, strings[ONLY],
			&match) == lwc_error_ok && match) {
		error = CSS_INVALID;
	} else {
		/* Unknown type: same as not matching */
		*result = 0;
	}

	return error;
}

static css_error mq_parse_media_query(lwc_string **strings,
		const parserutils_vector *vector, int32_t *ctx,
		css_mq_query **query)
{
	const css_token *token;
	bool match, is_condition = false;
	css_mq_query *result;
	css_error error;

	/* <media-query> = <media-condition>
	 *               | [ not | only ]? <media-type> [ and <media-condition-without-or> ]?
	 * <media-type> = <ident> (except "not", "and", "or", "only")
	 */

	// LPAREN -> media-condition
	//    not LPAREN -> media-condition

	consumeWhitespace(vector, ctx);

	token = parserutils_vector_peek(vector, *ctx);
	if (tokenIsChar(token, '(') || (token != NULL &&
			token->type == CSS_TOKEN_FUNCTION)) {
		is_condition = true;
	} else if (token != NULL && token->type == CSS_TOKEN_IDENT &&
			lwc_string_caseless_isequal(token->idata,
				strings[NOT], &match) == lwc_error_ok &&
				match) {
		int32_t old_ctx = *ctx;

		parserutils_vector_iterate(vector, ctx);
		consumeWhitespace(vector, ctx);

		token = parserutils_vector_peek(vector, *ctx);
		if (tokenIsChar(token, '(') || (token != NULL &&
				token->type == CSS_TOKEN_FUNCTION)) {
			is_condition = true;
		}

		*ctx = old_ctx;
	}

	result = malloc(sizeof(*result));
	if (result == NULL) {
		return CSS_NOMEM;
	}
	memset(result, 0, sizeof(*result));

	if (is_condition) {
		/* media-condition */
		error = mq_parse_condition(strings, vector, ctx, true, 0,
				&result->cond);
		if (error != CSS_OK) {
			free(result);
			return error;
		}

		result->type = CSS_MEDIA_ALL;
		goto finished;
	}

	token = parserutils_vector_iterate(vector, ctx);
	if (token == NULL || token->type != CSS_TOKEN_IDENT) {
		free(result);
		return CSS_INVALID;
	}

	if (lwc_string_caseless_isequal(token->idata,
			strings[NOT], &match) == lwc_error_ok && match) {
		result->negate_type = 1;
		consumeWhitespace(vector, ctx);
		token = parserutils_vector_iterate(vector, ctx);
	} else if (lwc_string_caseless_isequal(token->idata,
			strings[ONLY], &match) == lwc_error_ok && match) {
		consumeWhitespace(vector, ctx);
		token = parserutils_vector_iterate(vector, ctx);
	}

	if (token == NULL || token->type != CSS_TOKEN_IDENT) {
		free(result);
		return CSS_INVALID;
	}

	error = mq_parse_type(strings, token->idata, &result->type);
	if (error != CSS_OK) {
		free(result);
		return error;
	}

	consumeWhitespace(vector, ctx);

	/* The end, or the next query of the list */
	token = parserutils_vector_peek(vector, *ctx);
	if (token != NULL && tokenIsChar(token, ',') == false) {
		parserutils_vector_iterate(vector, ctx);
		if (token->type != CSS_TOKEN_IDENT ||
				lwc_string_caseless_isequal(token->idata,
					strings[AND], &match) != lwc_error_ok ||
				match == false) {
			free(result);
			return CSS_INVALID;
		}

		consumeWhitespace(vector, ctx);

		error = mq_parse_condition(strings, vector, ctx, false, 0,
				&result->cond);
		if (error != CSS_OK) {
			free(result);
			return error;
		}
	}

finished:
	*query = result;
	return CSS_OK;
}

/**
 * Create a `not all` media query.
 *
 * > 3.2: "A media query that does not match the grammar in the previous
 * > section must be replaced by not all during parsing."
 *
 * https://www.w3.org/TR/mediaqueries-4/#error-handling
 *
 * \param[out]  Returns the created mq on success.
 * \return CSS_OK on success,
 */
static css_error css__mq_parse__create_not_all(
		css_mq_query **not_all_out)
{
	css_mq_query *not_all;

	not_all = calloc(1, sizeof(*not_all));
	if (not_all == NULL) {
		return CSS_NOMEM;
	}

	not_all->negate_type = 1;
	not_all->type = CSS_MEDIA_ALL;

	*not_all_out = not_all;
	return CSS_OK;
}

css_error css__mq_parse_media_list(lwc_string **strings,
		const parserutils_vector *vector, int32_t *ctx,
		css_mq_query **media)
{
	css_mq_query *result = NULL, *last = NULL;
	const css_token *token;
	css_error error;

	/* <media-query-list> = <media-query> [ COMMA <media-query> ]* */

	/* if {[(, push }]) to stack
	 * if func, push ) to stack
	 * on error, scan forward until stack is empty (or EOF), popping matching tokens off stack
	 * if stack is empty, the next input token must be comma or EOF
	 * if comma, consume, and start again from the next input token
	 */

	token = parserutils_vector_peek(vector, *ctx);
	while (token != NULL) {
		css_mq_query *query = NULL;
		int32_t start = *ctx;

		error = mq_parse_media_query(strings, vector, ctx, &query);
		if (error == CSS_INVALID) {
			uint32_t depth = 0;

			error = css__mq_parse__create_not_all(&query);

			/* The next one begins after a comma outside brackets */
			*ctx = start;
			while ((token = parserutils_vector_peek(vector,
					*ctx)) != NULL) {
				if (depth == 0 && tokenIsChar(token, ','))
					break;
				if (token->type == CSS_TOKEN_FUNCTION ||
						tokenIsChar(token, '('))
					depth++;
				else if (depth > 0 && tokenIsChar(token, ')'))
					depth--;
				parserutils_vector_iterate(vector, ctx);
			}
		}

		if (error != CSS_OK) {
			css__mq_query_destroy(result);
			return error;
		}

		if (result == NULL) {
			result = last = query;
		} else {
			assert(last != NULL);
			last->next = query;
			last = query;
		}

		consumeWhitespace(vector, ctx);

		token = parserutils_vector_iterate(vector, ctx);
		if (token != NULL && tokenIsChar(token, ',') == false) {
			/* Give up */
			break;
		}
	}

	*media = result;

	return CSS_OK;
}

/** Name a container's features as media's are; others stay unknown */
static css_error mq_name_container_features(css_mq_cond *cond, uint32_t *axes)
{
	static const struct {
		const char *name, *as;
		uint32_t axes;
	} features[] = {
		{ "width", "width", CSS_CONTAINER_INLINE },
		{ "inline-size", "width", CSS_CONTAINER_INLINE },
		{ "height", "height", CSS_CONTAINER_BLOCK },
		{ "block-size", "height", CSS_CONTAINER_BLOCK },
		{ "aspect-ratio", "aspect-ratio",
			CSS_CONTAINER_INLINE | CSS_CONTAINER_BLOCK },
		{ "orientation", "orientation",
			CSS_CONTAINER_INLINE | CSS_CONTAINER_BLOCK }
	};
	uint32_t i;
	size_t j;

	for (i = 0; i < cond->nparts; i++) {
		css_mq_cond_or_feature *part = cond->parts[i];
		const char *as = "";
		lwc_string *name;

		if (part->type == CSS_MQ_COND) {
			css_error error = mq_name_container_features(
					part->data.cond, axes);

			if (error != CSS_OK)
				return error;
		}
		if (part->type != CSS_MQ_FEATURE)
			continue;
		for (j = 0; j < N_ELEMENTS(features); j++) {
			name = part->data.feat->name;
			if (strlen(features[j].name) == lwc_string_length(
					name) && memcmp(features[j].name,
					lwc_string_data(name),
					lwc_string_length(name)) == 0) {
				as = features[j].as;
				*axes |= features[j].axes;
			}
		}
		if (lwc_intern_string(as, strlen(as), &name) != lwc_error_ok)
			return CSS_NOMEM;
		lwc_string_unref(part->data.feat->name);
		part->data.feat->name = name;
	}
	return CSS_OK;
}

/* documented in mq.h */
css_error css__mq_parse_container(lwc_string **strings,
		const parserutils_vector *vector, int32_t *ctx,
		css_mq_query **query, uint32_t *axes)
{
	css_mq_query *result = calloc(1, sizeof(*result));
	css_error error;

	if (result == NULL)
		return CSS_NOMEM;
	*axes = 0;
	result->type = CSS_MEDIA_ALL;
	error = mq_parse_condition(strings, vector, ctx, true, 0,
			&result->cond);
	consumeWhitespace(vector, ctx);
	if (error == CSS_OK && parserutils_vector_peek(vector, *ctx) != NULL)
		error = CSS_INVALID;
	if (error == CSS_OK)
		error = mq_name_container_features(result->cond, axes);
	if (error != CSS_OK) {
		css__mq_query_destroy(result);
		return error;
	}
	*query = result;
	return CSS_OK;
}

typedef struct css_mq_parse_ctx {
	lwc_string **strings;
	css_mq_query *media;
} css_mq_parse_ctx;

static css_error css_parse_media_query_handle_event(
		css_parser_event type,
		const parserutils_vector *tokens,
		void *pw)
{
	int32_t idx = 0;
	css_error err;
	css_mq_query *media;
	const css_token *tok;
	css_mq_parse_ctx *ctx = pw;
	lwc_string **strings = ctx->strings;

	UNUSED(type);

	/* Skip @media */
	tok = parserutils_vector_iterate(tokens, &idx);
	assert(tok->type == CSS_TOKEN_ATKEYWORD);
	UNUSED(tok);

	/* Skip whitespace */
	tok = parserutils_vector_iterate(tokens, &idx);
	assert(tok->type == CSS_TOKEN_S);
	UNUSED(tok);

	err = css__mq_parse_media_list(strings, tokens, &idx, &media);
	if (err != CSS_OK) {
		return CSS_OK;
	}

	ctx->media = media;
	return CSS_OK;
}

css_error css_parse_media_query(lwc_string **strings,
		const uint8_t *mq, size_t len,
		css_mq_query **media_out)
{
	css_error err;
	css_parser *parser;
	css_mq_parse_ctx ctx = {
		.strings = strings,
	};
	css_parser_optparams params_quirks = {
		.quirks = false,
	};
	css_parser_optparams params_handler = {
		.event_handler = {
			.handler = css_parse_media_query_handle_event,
			.pw = &ctx,
		},
	};

	if (mq == NULL || len == 0) {
		return CSS_BADPARM;
	}

	err = css__parser_create_for_media_query(NULL,
			CSS_CHARSET_DEFAULT, &parser);
	if (err != CSS_OK) {
		return err;
	}

	err = css__parser_setopt(parser, CSS_PARSER_QUIRKS,
			&params_quirks);
	if (err != CSS_OK) {
		css__parser_destroy(parser);
		return err;
	}

	err = css__parser_setopt(parser, CSS_PARSER_EVENT_HANDLER,
			&params_handler);
	if (err != CSS_OK) {
		css__parser_destroy(parser);
		return err;
	}

	err = css__parser_parse_chunk(parser,
			(const uint8_t *)"@media ",
			          strlen("@media "));
	if (err != CSS_OK && err != CSS_NEEDDATA) {
		css__parser_destroy(parser);
		return err;
	}

	err = css__parser_parse_chunk(parser, mq, len);
	if (err != CSS_OK && err != CSS_NEEDDATA) {
		css__parser_destroy(parser);
		return err;
	}

	err = css__parser_completed(parser);
	if (err != CSS_OK) {
		css__parser_destroy(parser);
		return err;
	}

	css__parser_destroy(parser);

	*media_out = ctx.media;
	return CSS_OK;
}

