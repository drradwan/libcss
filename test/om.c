/*
 * This file is part of LibCSS.
 * Licensed under the MIT License,
 *                http://www.opensource.org/licenses/mit-license.php
 *
 * Styles and rules as text, and changes to rules (libcss/om.h)
 */

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include <libcss/libcss.h>

#include "testutils.h"

#ifndef N_ELEMENTS
#define N_ELEMENTS(x) (sizeof((x)) / sizeof((x)[0]))
#endif

static int failures;

static void same(const char *what, const char *got, const char *want)
{
	if (strcmp(got, want) != 0) {
		printf("FAIL %s: \"%s\", want \"%s\"\n", what, got, want);
		failures++;
	}
}

static css_error resolve_url(void *pw, const char *base, lwc_string *rel,
		lwc_string **abs)
{
	UNUSED(pw);
	UNUSED(base);
	*abs = lwc_string_ref(rel);
	return CSS_OK;
}

static css_stylesheet *make_sheet(const char *text, bool is_inline)
{
	css_stylesheet_params params;
	css_stylesheet *sheet;
	css_error error;

	memset(&params, 0, sizeof(params));
	params.params_version = CSS_STYLESHEET_PARAMS_VERSION_1;
	params.level = CSS_LEVEL_DEFAULT;
	params.charset = "UTF-8";
	params.url = "foo";
	params.inline_style = is_inline;
	params.resolve = resolve_url;
	assert(css_stylesheet_create(&params, &sheet) == CSS_OK);
	error = css_stylesheet_append_data(sheet, (const uint8_t *) text,
			strlen(text));
	assert(error == CSS_OK || error == CSS_NEEDDATA);
	assert(css_stylesheet_data_done(sheet) == CSS_OK);
	return sheet;
}

static css_error add(void *pw, uint32_t property, const char *name,
		const char *value, bool important)
{
	char *out = pw;

	/* of a longhand of a value with var(), both names */
	if (name != NULL && property != CSS_PROPERTY_CUSTOM &&
			strcmp(name, css_property_name(property)) != 0)
		sprintf(out + strlen(out), "%s<", name);
	sprintf(out + strlen(out), "%s:%s%s;", property == CSS_PROPERTY_CUSTOM ?
			name : css_property_name(property),
			value != NULL ? value : "?", important ? "!" : "");
	return CSS_OK;
}

/** Declarations, and how they are read back */
static const char * const styles[][2] = {
	{ "width:10px", "width:10px;" },
	{ "width:1.5em !important", "width:1.5em!;" },
	{ "width:50%;width:auto", "width:auto;" },
	{ "height:inherit;top:initial", "height:inherit;top:initial;" },
	{ "margin:1px 2px", "margin-top:1px;margin-right:2px;"
		"margin-bottom:1px;margin-left:2px;" },
	{ "opacity:0.1;z-index:-3;order:2", "opacity:0.1;z-index:-3;"
		"order:2;" },
	{ "color:#12345680;background-color:transparent",
		"color:rgba(18, 52, 86, 0.5);"
		"background-color:rgba(0, 0, 0, 0);" },
	{ "border-top:thin dashed currentColor", "border-top-color:currentcolor;"
		"border-top-style:dashed;border-top-width:thin;" },
	{ "display:inline-flex;position:sticky;text-align:center;float:none",
		"display:inline-flex;position:sticky;text-align:center;"
		"float:none;" },
	{ "font-family:\"Open Sans\",Arial,serif",
		"font-family:\"Open Sans\", Arial, serif;" },
	{ "font-weight:700;font-size:larger;line-height:1.5",
		"font-weight:700;font-size:larger;line-height:1.5;" },
	{ "background-image:url(a.png);cursor:url(b.cur),pointer",
		"background-image:url(\"a.png\");"
		"cursor:url(\"b.cur\"), pointer;" },
	{ "content:\"a\\\"b\" attr(x)", "content:\"a\\\"b\" attr(x);" },
	{ "width:calc(100% - (2em + 3px) * 2)",
		"width:calc(100% - ((2em + 3px) * 2));" },
	{ "list-style-type:hiragana;vertical-align:-2px",
		"list-style-type:hiragana;vertical-align:-2px;" },
	{ "text-decoration:underline overline;text-shadow:1px 2px 3px red",
		"text-decoration:underline overline;"
		"text-shadow:rgb(255, 0, 0) 1px 2px 3px;" },
	{ "grid-template-columns:100px 1fr  minmax(0,2fr) auto",
		"grid-template-columns:100px 1fr minmax(0px, 2fr) auto;" },
	{ "grid-template-columns:repeat(2,[a b] 1em 5%)[c]",
		"grid-template-columns:[a b] 1em 5% [a b] 1em 5% [c];" },
	{ "grid-template-rows:repeat(auto-fill,minmax(10px,1fr)) 20px",
		"grid-template-rows:repeat(auto-fill, minmax(10px, 1fr)) "
		"20px;" },
	{ "grid-template-rows:fit-content(10%) calc(50% - 2px) min-content",
		"grid-template-rows:fit-content(10%) calc(50% - 2px) "
		"min-content;" },
	{ "grid-template-areas:'a  a b' \"..  ... b\"",
		"grid-template-areas:\"a a b\" \". . b\";" },
	{ "grid-area:1/a/span 2", "grid-row-start:1;grid-column-start:a;"
		"grid-row-end:span 2;grid-column-end:a;" },
	{ "grid-row:2 x/-1 !important",
		"grid-row-start:2 x!;grid-row-end:-1!;" },
	{ "grid-column:inherit",
		"grid-column-start:inherit;grid-column-end:inherit;" },
	{ "grid-auto-flow:dense column;grid-auto-rows:10px 1fr",
		"grid-auto-flow:column dense;grid-auto-rows:10px 1fr;" },
	{ "grid-template:[x] 'a b' 10px 'c b' / 1fr 2fr",
		"grid-template-rows:[x] 10px auto;"
		"grid-template-columns:1fr 2fr;"
		"grid-template-areas:\"a b\" \"c b\";" },
	{ "place-items:center;place-content:start space-between",
		"align-items:center;justify-items:center;"
		"align-content:flex-start;justify-content:space-between;" },
	{ "flex:0 0 200px", "flex-grow:0;flex-shrink:0;flex-basis:200px;" },
	{ "flex:1 0", "flex-grow:1;flex-shrink:0;flex-basis:0px;" },
	{ "flex:2 1 0", "flex-grow:2;flex-shrink:1;flex-basis:0px;" },
	{ "flex:30%", "flex-grow:1;flex-shrink:1;flex-basis:30%;" },
	{ "flex:10px 2", "flex-grow:2;flex-shrink:1;flex-basis:10px;" },
	{ "max-width:calc(1280px - 2*16px)", "max-width:1248px;" },
	{ "margin-left:calc((1em - 3em) / 4)", "margin-left:-0.5em;" },
	{ "padding-top:calc(1px - 3px)", "padding-top:0px;" },
	{ "margin-inline:auto 2px", "margin-left:auto;margin-right:2px;" },
	{ "padding-block:3px !important",
		"padding-top:3px!;padding-bottom:3px!;" },
	{ "inset:0 1px 2px", "top:0px;right:1px;bottom:2px;left:1px;" },
	{ "inset:auto;inline-size:5px", "top:auto;right:auto;bottom:auto;"
		"left:auto;width:5px;" },
	{ "margin-block:inherit;margin-block:1px inherit",
		"margin-top:inherit;margin-bottom:inherit;" },
	{ "inset:1px 2px 3px 4px 5px", "" },
	/* None of these may take the place of the first */
	{ "grid-template-columns:none;grid-template-columns:1fr -1px;"
		"grid-template-columns:repeat(0,1px);"
		"grid-template-columns:repeat(auto-fill,1fr);"
		"grid-template-columns:repeat(auto-fit,1px)"
		" repeat(auto-fit,1px);"
		"grid-template-columns:minmax(1fr,1px);"
		"grid-template-columns:repeat(9999,repeat(9999,1px));"
		"grid-template-columns:repeat(999999999,1px);"
		"grid-template-columns:[span] 1px;"
		"grid-template-columns:[a 1px;grid-template-columns:minmax(1px;"
		"grid-template-columns:1px / 2px;grid-template-columns:5;"
		"grid-template-columns:", "grid-template-columns:none;" },
	{ "grid-template-areas:none;grid-template-areas:'a' 'b b';"
		"grid-template-areas:'a b a';grid-template-areas:'a b' 'b a';"
		"grid-template-areas:'a a' 'a b';grid-template-areas:'';"
		"grid-template-areas:", "grid-template-areas:none;" },
	{ "grid-row-start:auto;grid-row-start:0;grid-row-start:span -1;"
		"grid-row-start:1.5;grid-row-start:a b;grid-row-start:span;"
		"grid-row-start:1/2;grid-row-start:",
		"grid-row-start:auto;" },
	{ "nonsense:1px;width:red", "" },
	{ "--a:1px;--A: a  'b' #0ff url(x) 5% 1.5em f( g )!important;--a:2px",
		"--a:2px;--A:a \"b\" #0ff url(\"x\") 5% 1.5em f( g )!;" },
	{ "--a:;--b: ;--c:{x:1px;width:3px};--d:a!b;--:1px;width:2px",
		"--a:;--b:;width:2px;" },
	{ "--a:a/**/b 1/**/2;--b:-1-2 +1+2",
		"--a:a/**/b 1/**/2;--b:-1-2 +1+2;" },
	{ "width:1px;width:VAR( --a , 2px )!important;height:var(--b,);"
		"height:var(b);height:var(--b 1px);height:calc(1px + var())",
		"width:VAR( --a , 2px )!;height:var(--b,);" },
	{ "margin:1px;margin:var(--a) auto;margin-left:3px",
		"margin<margin-top:var(--a) auto;"
		"margin<margin-right:var(--a) auto;"
		"margin<margin-bottom:var(--a) auto;margin-left:3px;" },
	{ "nonsense:var(--a);color:rgba(var(--a),.5)",
		"color:rgba(var(--a),.5);" }
};

static const char * const selectors[][2] = {
	{ "a", "a" }, { "*", "*" }, { "*.x", ".x" }, { "a.b#c[d]", "a.b#c[d]" },
	{ "a  b>c+d~e", "a b > c + d ~ e" }, { "a,b", "a, b" },
	{ "[a=b][c|='d e']", "[a=\"b\"][c|=\"d e\"]" },
	{ "a:nth-child(odd):nth-last-child(-n+3)",
		"a:nth-child(2n + 1):nth-last-child(-n + 3)" },
	{ ":nth-of-type(4)", ":nth-of-type(4)" }, { "p:before", "p::before" },
	{ "i:not(.x):first-child", "i:not(.x):first-child" },
	{ ":lang(tr)", ":lang(tr)" }, { ".\\31 a", ".\\31 a" }
};

static const char * const media[][2] = {
	{ "screen", "screen" }, { "print,screen", "print, screen" },
	{ "screen and (min-width:100px)", "screen and (min-width: 100px)" },
	{ "(max-width: 5em) and (min-height:1px)",
		"(max-width: 5em) and (min-height: 1px)" },
	{ "screen,(min-width:1px) , print and (color)",
		"screen, (min-width: 1px), print and (color)" },
	{ "(a b c),screen", "(a b c), screen" },
	{ "not print", "not print" }, { "all", "all" },
	{ "(color)", "(color)" }
};

static void list_rules(const css_stylesheet *sheet, const css_rule *group,
		char *out)
{
	uint32_t i;

	out[0] = '\0';
	for (i = 0; i < css_stylesheet_rule_count(sheet, group); i++) {
		char *text = css_rule_prelude(css_stylesheet_rule(sheet, group,
				i));

		sprintf(out + strlen(out), "%s|", text);
		free(text);
	}
}

static css_error insert(css_stylesheet *sheet, css_rule *group,
		const char *text, uint32_t index)
{
	css_rule *rule;

	return css_stylesheet_insert_rule(sheet, group, text, strlen(text),
			index, &rule);
}

int main(void)
{
	char out[1024], text[256];
	css_stylesheet *sheet;
	css_rule *group, *rule;
	uint32_t property;
	const uint8_t *longhands;
	const char *sides[] = { "1px", "2px", "1px", "2px" };
	char *t;
	size_t i;

	for (i = 0; i < N_ELEMENTS(styles); i++) {
		sheet = make_sheet(styles[i][0], true);
		out[0] = '\0';
		assert(css_stylesheet_inline_declarations(sheet, add, out) ==
				CSS_OK);
		same(styles[i][0], out, styles[i][1]);
		css_stylesheet_destroy(sheet);
	}
	/* Every property takes a value with var() */
	for (property = 0; property < css_property_count(); property++) {
		if (css_property_name(property) == NULL)
			continue;
		sprintf(text, "%s:var(--a)", css_property_name(property));
		sheet = make_sheet(text, true);
		out[0] = '\0';
		assert(css_stylesheet_inline_declarations(sheet, add, out) ==
				CSS_OK);
		if (strstr(out, "var(--a)") == NULL)
			same(text, out, "something");
		css_stylesheet_destroy(sheet);
	}
	for (i = 0; i < N_ELEMENTS(selectors); i++) {
		sprintf(text, "%s{color:red}", selectors[i][0]);
		sheet = make_sheet(text, false);
		t = css_rule_prelude(css_stylesheet_rule(sheet, NULL, 0));
		same(selectors[i][0], t, selectors[i][1]);
		free(t);
		css_stylesheet_destroy(sheet);
	}
	for (i = 0; i < N_ELEMENTS(media); i++) {
		sprintf(text, "@media %s{a{color:red}}", media[i][0]);
		sheet = make_sheet(text, false);
		t = css_rule_prelude(css_stylesheet_rule(sheet, NULL, 0));
		same(media[i][0], t, media[i][1]);
		free(t);
		css_stylesheet_destroy(sheet);
	}

	sheet = make_sheet("@charset \"x\"; a{color:red} "
			"@media screen{b{color:red}} c{color:red}", false);
	list_rules(sheet, NULL, out);
	same("rules", out, "a|screen|c|");
	assert(insert(sheet, NULL, "d{color:red}", 3) == CSS_OK);
	assert(insert(sheet, NULL, "e{color:red}", 0) == CSS_OK);
	assert(insert(sheet, NULL, "f{}", 2) == CSS_OK);
	assert(insert(sheet, NULL, "g{}", 9) == CSS_BADPARM);
	assert(insert(sheet, NULL, "g{} h{}", 0) == CSS_INVALID);
	assert(insert(sheet, NULL, "{", 0) == CSS_INVALID);
	assert(insert(sheet, NULL, "", 0) == CSS_INVALID);
	assert(insert(sheet, NULL, "@import 'x';", 0) == CSS_INVALID);
	list_rules(sheet, NULL, out);
	same("inserted", out, "e|a|f|screen|c|d|");

	group = css_stylesheet_rule(sheet, NULL, 3);
	assert(css_rule_get_kind(group) == CSS_RULE_KIND_MEDIA);
	assert(insert(sheet, group, "b0{color:red}", 0) == CSS_OK);
	assert(insert(sheet, group, "b2{color:red}", 2) == CSS_OK);
	list_rules(sheet, group, out);
	same("in a group", out, "b0|b|b2|");
	assert(css_stylesheet_delete_rule(sheet, css_stylesheet_rule(sheet,
			group, 2)) == CSS_OK);
	assert(css_stylesheet_delete_rule(sheet, css_stylesheet_rule(sheet,
			NULL, 0)) == CSS_OK);
	assert(css_stylesheet_delete_rule(sheet, css_stylesheet_rule(sheet,
			NULL, 4)) == CSS_OK);
	list_rules(sheet, NULL, out);
	same("deleted", out, "a|f|screen|c|");

	rule = css_stylesheet_rule(sheet, NULL, 1);
	assert(css_rule_set_declarations(sheet, rule, "top:1px", 7) == CSS_OK);
	out[0] = '\0';
	assert(css_rule_declarations(sheet, rule, add, out) == CSS_OK);
	same("new declarations", out, "top:1px;");
	assert(css_rule_set_selectors(sheet, rule, "x, y", 4) == CSS_OK);
	assert(css_rule_set_selectors(sheet, rule, "{", 1) == CSS_INVALID);
	list_rules(sheet, NULL, out);
	same("new selectors", out, "a|x, y|screen|c|");
	assert(css_stylesheet_delete_rule(sheet, group) == CSS_OK);
	css_stylesheet_destroy(sheet);

	assert(css_property_find("Margin", 6, &property) == CSS_OK);
	assert(css_property_longhands(property, &longhands) == 4);
	assert(longhands[1] == CSS_PROP_MARGIN_RIGHT);
	t = css_shorthand_text(property, sides);
	same("a shorthand", t, "1px 2px");
	free(t);
	sides[0] = "inherit";
	assert(css_shorthand_text(property, sides) == NULL);
	assert(css_property_find("marg", 4, &property) == CSS_INVALID);

	printf(failures == 0 ? "PASS\n" : "FAIL\n");
	return failures != 0;
}
