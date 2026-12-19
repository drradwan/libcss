/*
 * This file is part of LibCSS.
 * Licensed under the MIT License,
 *                http://www.opensource.org/licenses/mit-license.php
 *
 * css_select_ctx_name_scope() and css_select_ctx_order_matters()
 */

#include <stdio.h>
#include <string.h>

#include <libcss/libcss.h>

#include "testutils.h"

#define SELF CSS_SCOPE_SELF
#define BELOW CSS_SCOPE_DESCENDANTS
#define BESIDE CSS_SCOPE_SIBLINGS

static css_error resolve_url(void *pw, const char *base, lwc_string *rel,
		lwc_string **abs)
{
	UNUSED(pw);
	UNUSED(base);
	*abs = lwc_string_ref(rel);
	return CSS_OK;
}

static css_stylesheet *make_sheet(const char *text)
{
	css_stylesheet_params params;
	css_stylesheet *sheet;
	css_error error;

	memset(&params, 0, sizeof(params));
	params.params_version = CSS_STYLESHEET_PARAMS_VERSION_1;
	params.level = CSS_LEVEL_21;
	params.charset = "UTF-8";
	params.url = "foo";
	params.resolve = resolve_url;
	assert(css_stylesheet_create(&params, &sheet) == CSS_OK);
	error = css_stylesheet_append_data(sheet, (const uint8_t *) text,
			strlen(text));
	assert(error == CSS_OK || error == CSS_NEEDDATA);
	assert(css_stylesheet_data_done(sheet) == CSS_OK);
	return sheet;
}

static uint32_t scope_of(css_select_ctx *ctx, css_select_name_type type,
		const char *name)
{
	uint32_t scope = 99;
	lwc_string *str;

	assert(lwc_intern_string(name, strlen(name), &str) == lwc_error_ok);
	assert(css_select_ctx_name_scope(ctx, type, str, &scope) == CSS_OK);
	lwc_string_unref(str);
	return scope;
}

int main(void)
{
	static const struct {
		css_select_name_type type;
		const char *name;
		uint32_t scope;
	} cases[] = {
		{ CSS_NAME_CLASS, "subject", SELF },
		{ CSS_NAME_CLASS, "SUBJECT", SELF },
		{ CSS_NAME_CLASS, "ancestor", BELOW },
		{ CSS_NAME_CLASS, "parent", BELOW },
		{ CSS_NAME_CLASS, "before", BESIDE },
		{ CSS_NAME_CLASS, "somewhere-before", BESIDE },
		{ CSS_NAME_CLASS, "both", SELF | BELOW },
		{ CSS_NAME_CLASS, "not", BELOW },
		{ CSS_NAME_CLASS, "first", BESIDE },
		{ CSS_NAME_CLASS, "second", BELOW },
		{ CSS_NAME_CLASS, "print-only", SELF },
		{ CSS_NAME_CLASS, "pseudo", SELF },
		{ CSS_NAME_CLASS, "nowhere", 0 },
		{ CSS_NAME_CLASS, "identifier", 0 },
		{ CSS_NAME_ID, "identifier", BELOW },
		{ CSS_NAME_ID, "subject", 0 },
		{ CSS_NAME_ATTRIBUTE, "open", SELF },
		{ CSS_NAME_ATTRIBUTE, "data-kind", BELOW },
		{ CSS_NAME_PSEUDO_CLASS, "checked", BESIDE },
		{ CSS_NAME_PSEUDO_CLASS, "disabled", 0 }
	};
	css_stylesheet *sheet, *plain, *last;
	css_select_ctx *ctx;
	bool matters;
	size_t i;

	sheet = make_sheet(".Subject{color:red}"
			".ancestor i{color:red} .parent > b{color:red}"
			".before + p{color:red} .somewhere-before ~ p{color:red}"
			".both, .both p{color:red}"
			"div:not(.not) p{color:red}"
			".first + .second > em{color:red}"
			"@media print { .print-only {color:red} }"
			".pseudo::before{color:red}"
			"#identifier a{color:red}"
			"details[open]{color:red} [data-kind=x] u{color:red}"
			":checked + label{color:red}");
	assert(css_select_ctx_create(&ctx) == CSS_OK);
	assert(scope_of(ctx, CSS_NAME_CLASS, "subject") == 0);
	assert(css_select_ctx_append_sheet(ctx, sheet, CSS_ORIGIN_AUTHOR,
			NULL) == CSS_OK);
	for (i = 0; i < sizeof(cases) / sizeof(cases[0]); i++) {
		uint32_t got = scope_of(ctx, cases[i].type, cases[i].name);

		if (got != cases[i].scope) {
			printf("FAIL %s: %u, want %u\n", cases[i].name, got,
					cases[i].scope);
			return 1;
		}
	}
	assert(css_select_ctx_order_matters(ctx, &matters) == CSS_OK);
	assert(matters);
	assert(css_select_ctx_remove_sheet(ctx, sheet) == CSS_OK);
	assert(scope_of(ctx, CSS_NAME_CLASS, "subject") == 0);

	plain = make_sheet("p:last-child, a b{color:red}");
	assert(css_select_ctx_append_sheet(ctx, plain, CSS_ORIGIN_AUTHOR,
			NULL) == CSS_OK);
	assert(css_select_ctx_order_matters(ctx, &matters) == CSS_OK);
	assert(matters == false);
	last = make_sheet("p:nth-child(2) b{color:red}");
	assert(css_select_ctx_append_sheet(ctx, last, CSS_ORIGIN_AUTHOR,
			NULL) == CSS_OK);
	assert(css_select_ctx_order_matters(ctx, &matters) == CSS_OK);
	assert(matters);

	css_select_ctx_destroy(ctx);
	css_stylesheet_destroy(sheet);
	css_stylesheet_destroy(plain);
	css_stylesheet_destroy(last);
	printf("PASS\n");
	return 0;
}
