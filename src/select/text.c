/*
 * This file is part of LibCSS.
 * Licensed under the MIT License,
 *                http://www.opensource.org/licenses/mit-license.php
 */

/**
 * \file
 * Properties and the values of computed styles as text, see libcss/om.h
 */

#include <assert.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>

#include <libcss/libcss.h>

#include "bytecode/bytecode.h"
#include "select/calc.h"
#include "select/computed.h"
#include "select/grid.h"
#include "select/transform.h"
#include "select/propget.h"
#include "select/unit.h"
#include "select/helpers.h"
#include "utils/textbuf.h"
#include "utils/utils.h"

#define N(array) (sizeof(array) / sizeof((array)[0]))

/* ── Text ──────────────────────────────────────────────────────────────── */

void css__text_add(textbuf *b, const char *text, size_t len)
{
	if (b->failed)
		return;
	if (b->len + len + 1 > b->size) {
		size_t size = (b->len + len + 1) * 2;
		char *more = realloc(b->text, size);

		if (more == NULL) {
			b->failed = true;
			return;
		}
		b->text = more;
		b->size = size;
	}
	memcpy(b->text + b->len, text, len);
	b->len += len;
	b->text[b->len] = '\0';
}

void css__text_str(textbuf *b, const char *text)
{
	css__text_add(b, text, strlen(text));
}

void css__text_format(textbuf *b, const char *format, ...)
{
	char text[128];
	va_list ap;

	va_start(ap, format);
	vsnprintf(text, sizeof(text), format, ap);
	va_end(ap);
	css__text_str(b, text);
}

void css__text_ident(textbuf *b, const char *text, size_t len)
{
	size_t i;

	for (i = 0; i < len; i++) {
		unsigned char c = text[i];
		bool digit = c >= '0' && c <= '9';

		if (c == 0) {
			css__text_str(b, "\xef\xbf\xbd");
		} else if (c < 0x20 || c == 0x7f || (digit && (i == 0 ||
				(i == 1 && text[0] == '-')))) {
			css__text_format(b, "\\%x ", c);
		} else if (c == '-' && len == 1) {
			css__text_str(b, "\\-");
		} else if (c >= 0x80 || c == '-' || c == '_' || digit ||
				((c | 0x20) >= 'a' && (c | 0x20) <= 'z')) {
			css__text_add(b, text + i, 1);
		} else {
			css__text_str(b, "\\");
			css__text_add(b, text + i, 1);
		}
	}
}

void css__text_quoted(textbuf *b, lwc_string *str)
{
	const char *text = lwc_string_data(str);
	size_t i, len = lwc_string_length(str);

	css__text_str(b, "\"");
	for (i = 0; i < len; i++) {
		unsigned char c = text[i];

		if (c == '"' || c == '\\')
			css__text_str(b, "\\");
		if (c < 0x20 || c == 0x7f)
			css__text_format(b, "\\%x ", c);
		else
			css__text_add(b, text + i, 1);
	}
	css__text_str(b, "\"");
}

void css__text_number(textbuf *b, css_fixed n)
{
	/* css_fixed has ten bits behind the point, so three digits say all;
	 * of 0.1 it keeps 0.0996 */
	int64_t thousandths = ((int64_t) (n < 0 ? -(int64_t) n : n) * 1000 +
			(1 << (CSS_RADIX_POINT - 1))) >> CSS_RADIX_POINT;
	char digits[8];
	int i;

	if (n < 0 && thousandths != 0)
		css__text_str(b, "-");
	css__text_format(b, "%d", (int) (thousandths / 1000));
	if (thousandths % 1000 == 0)
		return;
	snprintf(digits, sizeof(digits), ".%03d", (int) (thousandths % 1000));
	for (i = 3; digits[i] == '0'; i--)
		digits[i] = '\0';
	css__text_str(b, digits);
}

void css__text_length(textbuf *b, css_fixed n, css_unit unit)
{
	static const char * const units[] = {
		[CSS_UNIT_PX] = "px", [CSS_UNIT_EX] = "ex",
		[CSS_UNIT_EM] = "em", [CSS_UNIT_IN] = "in",
		[CSS_UNIT_CM] = "cm", [CSS_UNIT_MM] = "mm",
		[CSS_UNIT_PT] = "pt", [CSS_UNIT_PC] = "pc",
		[CSS_UNIT_CH] = "ch", [CSS_UNIT_REM] = "rem",
		[CSS_UNIT_LH] = "lh", [CSS_UNIT_VH] = "vh",
		[CSS_UNIT_VW] = "vw", [CSS_UNIT_VI] = "vi",
		[CSS_UNIT_VB] = "vb", [CSS_UNIT_VMIN] = "vmin",
		[CSS_UNIT_VMAX] = "vmax", [CSS_UNIT_Q] = "q",
		[CSS_UNIT_PCT] = "%", [CSS_UNIT_DEG] = "deg",
		[CSS_UNIT_TURN] = "turn", [CSS_UNIT_GRAD] = "grad", [CSS_UNIT_RAD] = "rad",
		[CSS_UNIT_MS] = "ms", [CSS_UNIT_S] = "s",
		[CSS_UNIT_HZ] = "hz", [CSS_UNIT_KHZ] = "khz"
	};

	css__text_number(b, n);
	if ((size_t) unit < N(units) && units[unit] != NULL)
		css__text_str(b, units[unit]);
}

char *css__text_done_any(textbuf *b)
{
	if (b->failed) {
		free(b->text);
		return NULL;
	}
	return b->text != NULL ? b->text : strdup("");
}

char *css__text_done(textbuf *b)
{
	if (b->len == 0) {
		free(b->text);
		return NULL;
	}
	return css__text_done_any(b);
}

/* Exported function documented in libcss/om.h */
char *css_escape_ident(const char *text, size_t len)
{
	textbuf b = { NULL, 0, 0, false };

	css__text_ident(&b, text, len);
	return css__text_done_any(&b);
}

/* ── Values ────────────────────────────────────────────────────────────── */

typedef uint8_t (*get_fn)(const css_computed_style *style);
typedef uint8_t (*get_number_fn)(const css_computed_style *style,
		css_fixed *n);
typedef uint8_t (*get_integer_fn)(const css_computed_style *style, int32_t *n);
typedef uint8_t (*get_color_fn)(const css_computed_style *style, css_color *c);
typedef uint8_t (*get_length_fn)(const css_computed_style *style,
		css_fixed_or_calc *length, css_unit *unit);
typedef void (*write_fn)(textbuf *b, const css_computed_style *style,
		const css_unit_ctx *unit_ctx);

/* The generated functions differ in whether a length can be calc() */
#define LENGTH(name) \
	static uint8_t length_##name(const css_computed_style *style, \
			css_fixed_or_calc *length, css_unit *unit) \
	{ \
		return get_##name(style, (void *) length, unit); \
	}
LENGTH(border_top_width) LENGTH(border_right_width)
LENGTH(border_bottom_width) LENGTH(border_left_width)
LENGTH(top) LENGTH(right) LENGTH(bottom) LENGTH(left)
LENGTH(column_gap) LENGTH(column_rule_width) LENGTH(column_width)
LENGTH(flex_basis) LENGTH(font_size) LENGTH(height) LENGTH(letter_spacing)
LENGTH(margin_top) LENGTH(margin_right) LENGTH(margin_bottom)
LENGTH(margin_left) LENGTH(max_height) LENGTH(max_width) LENGTH(min_height)
LENGTH(min_width) LENGTH(outline_width) LENGTH(padding_top)
LENGTH(padding_right) LENGTH(padding_bottom) LENGTH(padding_left)
LENGTH(row_gap) LENGTH(text_indent) LENGTH(vertical_align) LENGTH(width)
LENGTH(word_spacing)

/** An expression, which is kept in postfix notation */
void css__calc_text(textbuf *b, const css_computed_style *style,
		const css_code_t *code, const css_unit_ctx *unit_ctx)
{
	textbuf stack[16];
	size_t depth = 0, i;

	memset(stack, 0, sizeof(stack));
	for (; *code != CALC_FINISH; code++) {
		textbuf *to = &stack[depth];
		css_code_t op = *code;

		if (op == CALC_PUSH_VALUE || op == CALC_PUSH_NUMBER) {
			css_fixed n = (css_fixed) *++code;

			if (depth == N(stack) - 1)
				break;
			if (op == CALC_PUSH_NUMBER) {
				css__text_number(to, n);
			} else {
				css_unit unit = css__to_css_unit(*++code);

				if (unit_ctx != NULL && unit != CSS_UNIT_PCT) {
					n = css_unit_len2css_px(style, unit_ctx,
							n, unit);
					unit = CSS_UNIT_PX;
				}
				css__text_length(to, n, unit);
			}
			depth++;
		} else if (depth >= 2) {
			textbuf joined = { NULL, 0, 0, false };
			const bool compares = op == CALC_MIN || op == CALC_MAX;
			const char sign[] = { ' ', (char) op, ' ', '\0' };
			bool outer = code[1] == CALC_FINISH && !compares;

			if (compares)
				css__text_str(&joined, op == CALC_MIN ? "min(" :
						"max(");
			else if (outer == false)
				css__text_str(&joined, "(");
			css__text_str(&joined, stack[depth - 2].text);
			css__text_str(&joined, compares ? ", " : sign);
			css__text_str(&joined, stack[depth - 1].text);
			if (outer == false)
				css__text_str(&joined, ")");
			free(stack[depth - 1].text);
			free(stack[depth - 2].text);
			memset(&stack[depth - 1], 0, sizeof(textbuf));
			stack[depth - 2] = joined;
			depth--;
		} else {
			break;
		}
	}
	if (*code == CALC_FINISH && depth == 1 && stack[0].text != NULL) {
		css__text_str(b, "calc(");
		css__text_str(b, stack[0].text);
		css__text_str(b, ")");
	} else {
		b->failed = true;
	}
	for (i = 0; i < N(stack); i++)
		free(stack[i].text);
}

static void write_length(textbuf *b, const css_computed_style *style,
		css_fixed_or_calc length, css_unit unit,
		const css_unit_ctx *unit_ctx)
{
	if (unit == CSS_UNIT_CALC) {
		css_fixed n;

		/* Only with a percentage it has to stay an expression */
		if (unit_ctx == NULL || css_calculator_calculate(style->calc,
				unit_ctx, -1, length.calc, style, &unit, &n) !=
				CSS_OK)
			css__calc_text(b, style, (const css_code_t *)
					(const void *) lwc_string_data(
					length.calc), unit_ctx);
		else
			css__text_length(b, n, unit);
		return;
	}
	if (unit_ctx != NULL && unit != CSS_UNIT_PCT) {
		length.value = css_unit_len2css_px(style, unit_ctx,
				length.value, unit);
		unit = CSS_UNIT_PX;
	}
	css__text_length(b, length.value, unit);
}

static void write_fixed_length(textbuf *b, const css_computed_style *style,
		css_fixed n, css_unit unit, const css_unit_ctx *unit_ctx)
{
	css_fixed_or_calc length = { .value = n };

	write_length(b, style, length, unit, unit_ctx);
}

static void write_color(textbuf *b, css_color c)
{
	unsigned int alpha = c >> 24;

	css__text_format(b, alpha == 0xff ? "rgb(%u, %u, %u" :
			"rgba(%u, %u, %u, ", (c >> 16) & 0xff, (c >> 8) & 0xff,
			c & 0xff);
	if (alpha != 0xff) {
		/* CSS Color 4, 15.3: two digits if they give the same alpha */
		unsigned int hundredths = (alpha * 100 + 127) / 255;

		if ((hundredths * 255 + 50) / 100 == alpha)
			css__text_number(b, (css_fixed) (((hundredths <<
					CSS_RADIX_POINT) + 50) / 100));
		else
			css__text_number(b, (css_fixed) (((alpha <<
					CSS_RADIX_POINT) + 127) / 255));
	}
	css__text_str(b, ")");
}

static void write_url(textbuf *b, lwc_string *url)
{
	css__text_str(b, "url(");
	css__text_quoted(b, url);
	css__text_str(b, ")");
}

/** Write the keyword at an index in a list like "left|right|both" */
static bool write_keyword(textbuf *b, const char *names, unsigned int index)
{
	const char *end;

	while (index-- > 0) {
		names = strchr(names, '|');
		if (names == NULL)
			return false;
		names++;
	}
	end = strchr(names, '|');
	css__text_add(b, names, end != NULL ? (size_t) (end - names) :
			strlen(names));
	return true;
}

/* ── Values of a kind of their own ─────────────────────────────────────── */

static void write_font_family(textbuf *b, const css_computed_style *style,
		const css_unit_ctx *unit_ctx)
{
	lwc_string **names = NULL;
	uint8_t generic = get_font_family(style, &names);

	UNUSED(unit_ctx);
	if (names == NULL && generic == CSS_FONT_FAMILY_INHERIT)
		return;
	for (; names != NULL && *names != NULL; names++) {
		const char *text = lwc_string_data(*names);
		size_t len = lwc_string_length(*names), i;
		bool plain = len > 0 && (text[0] < '0' || text[0] > '9');

		for (i = 0; i < len; i++) {
			char c = text[i];

			if (c == ' ' || (unsigned char) c >= 0x80)
				plain = plain && c != ' ';
			else if (c != '-' && c != '_' && !(c >= '0' &&
					c <= '9') && !((c | 0x20) >= 'a' &&
					(c | 0x20) <= 'z'))
				plain = false;
		}
		if (b->len > 0)
			css__text_str(b, ", ");
		if (plain)
			css__text_add(b, text, len);
		else
			css__text_quoted(b, *names);
	}
	if (generic != CSS_FONT_FAMILY_INHERIT) {
		if (b->len > 0)
			css__text_str(b, ", ");
		write_keyword(b, "|serif|sans-serif|cursive|fantasy|monospace",
				generic);
	}
}

/* exported function documented in libcss/computed.h */
bool css_is_gradient(const lwc_string *image)
{
	/* an address that is alone has no such name */
	static const char *const names[] = { "url(\"", "linear-gradient(",
			"repeating-linear-gradient(", "radial-gradient(",
			"repeating-radial-gradient(" };
	size_t i;

	for (i = 0; image != NULL && i < N(names); i++)
		if (lwc_string_length(image) > strlen(names[i]) &&
				memcmp(lwc_string_data(image), names[i],
				strlen(names[i])) == 0)
			return true;
	return false;
}

static void write_image(textbuf *b, uint8_t set, lwc_string *url)
{
	if (set == 0)
		return;
	if (url != NULL)
		write_url(b, url);
	else
		css__text_str(b, "none");
}

static void write_background_image(textbuf *b, const css_computed_style *style,
		const css_unit_ctx *unit_ctx)
{
	lwc_string *url = NULL;
	uint8_t set = get_background_image(style, &url);

	UNUSED(unit_ctx);
	if (set == CSS_BACKGROUND_IMAGE_IMAGE && css_is_gradient(url))
		css__text_add(b, lwc_string_data(url), lwc_string_length(url));
	else
		write_image(b, set, url);
}

static void write_list_style_image(textbuf *b, const css_computed_style *style,
		const css_unit_ctx *unit_ctx)
{
	lwc_string *url = NULL;
	uint8_t set = get_list_style_image(style, &url);

	UNUSED(unit_ctx);
	write_image(b, set, url);
}

static void write_pair(textbuf *b, const css_computed_style *style,
		const css_unit_ctx *unit_ctx, css_fixed h, css_unit hunit,
		css_fixed v, css_unit vunit)
{
	write_fixed_length(b, style, h, hunit, unit_ctx);
	css__text_str(b, " ");
	write_fixed_length(b, style, v, vunit, unit_ctx);
}

static void write_background_position(textbuf *b,
		const css_computed_style *style, const css_unit_ctx *unit_ctx)
{
	css_fixed h = 0, v = 0;
	css_unit hunit = CSS_UNIT_PX, vunit = CSS_UNIT_PX;

	if (get_background_position(style, &h, &hunit, &v, &vunit) !=
			CSS_BACKGROUND_POSITION_INHERIT)
		write_pair(b, style, unit_ctx, h, hunit, v, vunit);
}

static void write_background_size(textbuf *b, const css_computed_style *style,
		const css_unit_ctx *unit_ctx)
{
	css_fixed h = 0, v = 0;
	css_unit hunit = CSS_UNIT_PX, vunit = CSS_UNIT_PX;
	uint8_t type = get_background_size(style, &h, &hunit, &v, &vunit);

	if (type == CSS_BACKGROUND_SIZE_SET) {
		/* below 0 is auto, which the second one is if it is not there */
		if (h < 0)
			css__text_str(b, "auto");
		else
			write_fixed_length(b, style, h, hunit, unit_ctx);
		if (v >= 0) {
			css__text_str(b, " ");
			write_fixed_length(b, style, v, vunit, unit_ctx);
		}
	} else if (type != CSS_BACKGROUND_SIZE_INHERIT) {
		write_keyword(b, "||cover|contain|auto", type);
	}
}

static void write_mask_position(textbuf *b,
		const css_computed_style *style, const css_unit_ctx *unit_ctx)
{
	css_fixed h = 0, v = 0;
	css_unit hunit = CSS_UNIT_PX, vunit = CSS_UNIT_PX;

	if (get_mask_position(style, &h, &hunit, &v, &vunit) !=
			CSS_BACKGROUND_POSITION_INHERIT)
		write_pair(b, style, unit_ctx, h, hunit, v, vunit);
}

static void write_mask_size(textbuf *b, const css_computed_style *style,
		const css_unit_ctx *unit_ctx)
{
	css_fixed h = 0, v = 0;
	css_unit hunit = CSS_UNIT_PX, vunit = CSS_UNIT_PX;
	uint8_t type = get_mask_size(style, &h, &hunit, &v, &vunit);

	if (type == CSS_BACKGROUND_SIZE_SET) {
		/* below 0 is auto, which the second one is if it is not there */
		if (h < 0)
			css__text_str(b, "auto");
		else
			write_fixed_length(b, style, h, hunit, unit_ctx);
		if (v >= 0) {
			css__text_str(b, " ");
			write_fixed_length(b, style, v, vunit, unit_ctx);
		}
	} else if (type != CSS_BACKGROUND_SIZE_INHERIT) {
		write_keyword(b, "||cover|contain|auto", type);
	}
}

static void write_mask_image(textbuf *b, const css_computed_style *style,
		const css_unit_ctx *unit_ctx)
{
	lwc_string *url = NULL;
	uint8_t set = get_mask_image(style, &url);

	UNUSED(unit_ctx);
	if (set == CSS_BACKGROUND_IMAGE_IMAGE && css_is_gradient(url))
		css__text_add(b, lwc_string_data(url), lwc_string_length(url));
	else
		write_image(b, set, url);
}

static void write_border_spacing(textbuf *b, const css_computed_style *style,
		const css_unit_ctx *unit_ctx)
{
	css_fixed h = 0, v = 0;
	css_unit hunit = CSS_UNIT_PX, vunit = CSS_UNIT_PX;

	if (get_border_spacing(style, &h, &hunit, &v, &vunit) !=
			CSS_BORDER_SPACING_INHERIT)
		write_pair(b, style, unit_ctx, h, hunit, v, vunit);
}

static void write_text_shadow(textbuf *b, const css_computed_style *style,
		const css_unit_ctx *unit_ctx)
{
	css_color color = 0;
	css_fixed h = 0, v = 0, blur = 0;
	css_unit hunit = CSS_UNIT_PX, vunit = CSS_UNIT_PX, bunit = CSS_UNIT_PX;
	uint8_t type = get_text_shadow(style, &color, &h, &hunit, &v, &vunit,
			&blur, &bunit);

	if (type == CSS_TEXT_SHADOW_INHERIT)
		return;
	if (type == CSS_TEXT_SHADOW_NONE) {
		css__text_str(b, "none");
		return;
	}
	if (type == CSS_TEXT_SHADOW_SET) {
		write_color(b, color);
		css__text_str(b, " ");
	} else if (unit_ctx != NULL && get_color(style, &color) !=
			CSS_COLOR_INHERIT) {
		write_color(b, color);
		css__text_str(b, " ");
	}
	write_pair(b, style, unit_ctx, h, hunit, v, vunit);
	css__text_str(b, " ");
	write_fixed_length(b, style, blur, bunit, unit_ctx);
}

static void write_line_height(textbuf *b, const css_computed_style *style,
		const css_unit_ctx *unit_ctx)
{
	css_fixed n = 0;
	css_unit unit = CSS_UNIT_PX;

	switch (get_line_height(style, &n, &unit)) {
	case CSS_LINE_HEIGHT_NORMAL:
		css__text_str(b, "normal");
		break;
	case CSS_LINE_HEIGHT_NUMBER:
		if (unit_ctx == NULL) {
			css__text_number(b, n);
		} else {
			/* 1.2 is kept as 1.2002, which large type would show */
			int64_t thousandths = ((int64_t) n * 1000 +
					(1 << (CSS_RADIX_POINT - 1))) >>
					CSS_RADIX_POINT;

			n = css_unit_len2css_px(style, unit_ctx, INTTOFIX(1),
					CSS_UNIT_EM);
			css__text_length(b, (css_fixed) ((thousandths *
					n + 500) / 1000), CSS_UNIT_PX);
		}
		break;
	case CSS_LINE_HEIGHT_DIMENSION:
		if (unit == CSS_UNIT_PCT && unit_ctx != NULL) {
			n /= 100;
			unit = CSS_UNIT_EM;
		}
		write_fixed_length(b, style, n, unit, unit_ctx);
		break;
	default:
		break;
	}
}

static void write_content(textbuf *b, const css_computed_style *style,
		const css_unit_ctx *unit_ctx)
{
	const css_computed_content_item *item = NULL;
	uint8_t type = css_computed_content(style, &item);

	UNUSED(unit_ctx);
	if (type == CSS_CONTENT_NONE) {
		css__text_str(b, "none");
	} else if (type == CSS_CONTENT_NORMAL) {
		css__text_str(b, "normal");
	} else if (type == CSS_CONTENT_SET && item != NULL) {
		for (; item->type != CSS_COMPUTED_CONTENT_NONE; item++) {
			if (b->len > 0)
				css__text_str(b, " ");
			switch (item->type) {
			case CSS_COMPUTED_CONTENT_STRING:
				css__text_quoted(b, item->data.string);
				break;
			case CSS_COMPUTED_CONTENT_URI:
				write_url(b, item->data.uri);
				break;
			case CSS_COMPUTED_CONTENT_ATTR:
				css__text_str(b, "attr(");
				css__text_ident(b, lwc_string_data(
						item->data.attr),
						lwc_string_length(
						item->data.attr));
				css__text_str(b, ")");
				break;
			case CSS_COMPUTED_CONTENT_COUNTER:
				css__text_str(b, "counter(");
				css__text_ident(b, lwc_string_data(
						item->data.counter.name),
						lwc_string_length(
						item->data.counter.name));
				css__text_str(b, ")");
				break;
			case CSS_COMPUTED_CONTENT_COUNTERS:
				css__text_str(b, "counters(");
				css__text_ident(b, lwc_string_data(
						item->data.counters.name),
						lwc_string_length(
						item->data.counters.name));
				css__text_str(b, ", ");
				css__text_quoted(b, item->data.counters.sep);
				css__text_str(b, ")");
				break;
			default:
				write_keyword(b, "open-quote|close-quote|"
						"no-open-quote|no-close-quote",
						item->type -
						CSS_COMPUTED_CONTENT_OPEN_QUOTE);
				break;
			}
		}
	}
}

static void write_counters(textbuf *b, const css_computed_counter *counter,
		uint8_t type)
{
	if (type == 0)
		return;
	if (counter == NULL || counter->name == NULL) {
		css__text_str(b, "none");
		return;
	}
	for (; counter->name != NULL; counter++) {
		if (b->len > 0)
			css__text_str(b, " ");
		css__text_ident(b, lwc_string_data(counter->name),
				lwc_string_length(counter->name));
		css__text_str(b, " ");
		css__text_number(b, counter->value);
	}
}

static void write_counter_increment(textbuf *b,
		const css_computed_style *style, const css_unit_ctx *unit_ctx)
{
	const css_computed_counter *counter = NULL;
	uint8_t type = css_computed_counter_increment(style, &counter);

	UNUSED(unit_ctx);
	write_counters(b, counter, type);
}

static void write_counter_reset(textbuf *b, const css_computed_style *style,
		const css_unit_ctx *unit_ctx)
{
	const css_computed_counter *counter = NULL;
	uint8_t type = css_computed_counter_reset(style, &counter);

	UNUSED(unit_ctx);
	write_counters(b, counter, type);
}

static void write_quotes(textbuf *b, const css_computed_style *style,
		const css_unit_ctx *unit_ctx)
{
	lwc_string **quotes = NULL;
	uint8_t type = get_quotes(style, &quotes);

	UNUSED(unit_ctx);
	if (type == CSS_QUOTES_INHERIT)
		return;
	if (type == CSS_QUOTES_NONE || quotes == NULL) {
		css__text_str(b, "none");
		return;
	}
	for (; *quotes != NULL; quotes++) {
		if (b->len > 0)
			css__text_str(b, " ");
		css__text_quoted(b, *quotes);
	}
}

static void write_cursor(textbuf *b, const css_computed_style *style,
		const css_unit_ctx *unit_ctx)
{
	lwc_string **urls = NULL;
	uint8_t type = get_cursor(style, &urls);

	UNUSED(unit_ctx);
	if (type == CSS_CURSOR_INHERIT)
		return;
	for (; urls != NULL && *urls != NULL; urls++) {
		write_url(b, *urls);
		css__text_str(b, ", ");
	}
	write_keyword(b, "|auto|crosshair|default|pointer|move|e-resize|"
			"ne-resize|nw-resize|n-resize|se-resize|sw-resize|"
			"s-resize|w-resize|text|wait|help|progress|none|"
			"context-menu|cell|vertical-text|alias|copy|no-drop|"
			"not-allowed|ew-resize|ns-resize|nesw-resize|"
			"nwse-resize|col-resize|row-resize|all-scroll|"
			"zoom-in|zoom-out|grab|grabbing", type);
}

static void write_clip(textbuf *b, const css_computed_style *style,
		const css_unit_ctx *unit_ctx)
{
	css_computed_clip_rect r;
	uint8_t type;

	memset(&r, 0, sizeof(r));
	type = css_computed_clip(style, &r);
	if (type == CSS_CLIP_AUTO) {
		css__text_str(b, "auto");
	} else if (type == CSS_CLIP_RECT) {
		const struct {
			bool is_auto;
			css_fixed n;
			css_unit unit;
		} sides[] = {
			{ r.top_auto, r.top, r.tunit },
			{ r.right_auto, r.right, r.runit },
			{ r.bottom_auto, r.bottom, r.bunit },
			{ r.left_auto, r.left, r.lunit }
		};
		size_t i;

		css__text_str(b, "rect(");
		for (i = 0; i < 4; i++) {
			if (i > 0)
				css__text_str(b, ", ");
			if (sides[i].is_auto)
				css__text_str(b, "auto");
			else
				write_fixed_length(b, style, sides[i].n,
						sides[i].unit, unit_ctx);
		}
		css__text_str(b, ")");
	}
}

static void write_text_decoration(textbuf *b, const css_computed_style *style,
		const css_unit_ctx *unit_ctx)
{
	static const struct {
		uint8_t bit;
		const char *name;
	} lines[] = {
		{ CSS_TEXT_DECORATION_UNDERLINE, "underline" },
		{ CSS_TEXT_DECORATION_OVERLINE, "overline" },
		{ CSS_TEXT_DECORATION_LINE_THROUGH, "line-through" },
		{ CSS_TEXT_DECORATION_BLINK, "blink" }
	};
	uint8_t type = get_text_decoration(style);
	size_t i;

	UNUSED(unit_ctx);
	if (type == CSS_TEXT_DECORATION_INHERIT)
		return;
	if (type == CSS_TEXT_DECORATION_NONE) {
		css__text_str(b, "none");
		return;
	}
	for (i = 0; i < N(lines); i++) {
		if ((type & lines[i].bit) == 0)
			continue;
		if (b->len > 0)
			css__text_str(b, " ");
		css__text_str(b, lines[i].name);
	}
}

static void write_font_weight(textbuf *b, const css_computed_style *style,
		const css_unit_ctx *unit_ctx)
{
	uint8_t type = get_font_weight(style);

	if (type == CSS_FONT_WEIGHT_INHERIT)
		return;
	/* A computed weight is a number */
	write_keyword(b, unit_ctx != NULL ? "|400|700|bolder|lighter|100|200|"
			"300|400|500|600|700|800|900" :
			"|normal|bold|bolder|lighter|100|200|300|400|500|600|"
			"700|800|900", type);
}

static void write_aspect_ratio(textbuf *b, const css_computed_style *style,
		const css_unit_ctx *unit_ctx)
{
	css_fixed w = 0, h = 0;
	uint8_t type = get_aspect_ratio(style, &w, &h);

	UNUSED(unit_ctx);
	if (type == CSS_ASPECT_RATIO_AUTO) {
		css__text_str(b, "auto");
	} else if (type == CSS_ASPECT_RATIO_RATIO) {
		css__text_number(b, w);
		css__text_str(b, " / ");
		css__text_number(b, h);
	}
}

/** Write "none", "auto", or the value the writer is given */
static void write_grid_tracks(textbuf *b, const css_computed_style *style,
		const css_unit_ctx *unit_ctx, uint8_t type, lwc_string *value,
		const char *initial)
{
	if (type == CSS_GRID_SET)
		css__grid_text(b, style, value, unit_ctx);
	else if (type == CSS_GRID_INITIAL)
		css__text_str(b, initial);
}

static void write_grid_line(textbuf *b, const css_computed_style *style,
		const css_unit_ctx *unit_ctx, uint8_t type, lwc_string *value,
		const char *initial)
{
	(void) style;
	(void) unit_ctx;
	if (type == CSS_GRID_SET)
		css__text_add(b, lwc_string_data(value),
				lwc_string_length(value));
	else if (type == CSS_GRID_INITIAL)
		css__text_str(b, initial);
}

static void write_grid_areas(textbuf *b, const css_computed_style *style,
		const css_unit_ctx *unit_ctx, uint8_t type, lwc_string *value,
		const char *initial)
{
	const char *text, *end;

	(void) style;
	(void) unit_ctx;
	if (type == CSS_GRID_INITIAL)
		css__text_str(b, initial);
	if (type != CSS_GRID_SET)
		return;
	text = lwc_string_data(value);
	end = text + lwc_string_length(value);
	while (text < end) {
		const char *row_end = memchr(text, '\n', end - text);

		css__text_str(b, text == lwc_string_data(value) ? "\"" :
				" \"");
		css__text_add(b, text, row_end - text);
		css__text_str(b, "\"");
		text = row_end + 1;
	}
}

#define GRID(name, how, initial) \
	static void write_##name(textbuf *b, const css_computed_style *style, \
			const css_unit_ctx *unit_ctx) \
	{ \
		lwc_string *value = NULL; \
		uint8_t type = get_##name(style, &value); \
	\
		write_grid_##how(b, style, unit_ctx, type, value, initial); \
	}
GRID(grid_template_columns, tracks, "none")
GRID(grid_template_rows, tracks, "none")
GRID(grid_template_areas, areas, "none")
GRID(grid_auto_columns, tracks, "auto")
GRID(grid_auto_rows, tracks, "auto")
GRID(grid_row_start, line, "auto")
GRID(grid_row_end, line, "auto")
GRID(grid_column_start, line, "auto")
GRID(grid_column_end, line, "auto")
GRID(container_name, line, "none")

static void write_transform(textbuf *b, const css_computed_style *style,
		const css_unit_ctx *unit_ctx)
{
	lwc_string *value = NULL;
	uint8_t type = get_transform(style, &value);

	if (type == CSS_TRANSFORM_SET)
		css__transform_text(b, style, value, unit_ctx);
	else if (type == CSS_TRANSFORM_NONE)
		css__text_str(b, "none");
}

static void write_transform_origin(textbuf *b, const css_computed_style *style,
		const css_unit_ctx *unit_ctx)
{
	lwc_string *value = NULL;
	uint8_t type = get_transform_origin(style, &value);

	if (type == CSS_TRANSFORM_ORIGIN_SET)
		css__transform_origin_text(b, style, value, unit_ctx);
	else if (type == CSS_TRANSFORM_ORIGIN_CENTER)
		css__text_str(b, "50% 50%");
}

static void write_box_shadow(textbuf *b, const css_computed_style *style,
		const css_unit_ctx *unit_ctx)
{
	lwc_string *value = NULL;
	uint8_t type = get_box_shadow(style, &value);
	const uint32_t *words;
	size_t at = 0, n;
	int i;

	if (type != CSS_GRID_SET) {
		if (type == CSS_GRID_INITIAL)
			css__text_str(b, "none");
		return;
	}
	words = (const uint32_t *) (const void *) lwc_string_data(value);
	n = lwc_string_length(value) / sizeof(*words);
	while (at < n) {
		const uint32_t flags = words[at++];
		css_color color = words[at++];

		if (b->len > 0)
			css__text_str(b, ", ");
		if ((flags & BOX_SHADOW_OF_TEXT) != 0 && (unit_ctx == NULL ||
				get_color(style, &color) == CSS_COLOR_INHERIT))
			css__text_str(b, "currentcolor");
		else
			write_color(b, color);
		for (i = 0; i < 4; i++) {
			css_grid_size size;

			at = css__grid_read_size(words, at, &size);
			css__text_str(b, " ");
			css__grid_size_text(b, style, &size, unit_ctx);
		}
		if ((flags & BOX_SHADOW_INSET) != 0)
			css__text_str(b, " inset");
	}
}

static void write_radius(textbuf *b, const css_computed_style *style,
		const css_unit_ctx *unit_ctx, uint8_t type, lwc_string *value)
{
	css_grid_size size[2];
	const uint32_t *words;
	size_t first;

	if (type != CSS_GRID_SET) {
		if (type == CSS_GRID_INITIAL)
			css__text_str(b, "0px");
		return;
	}
	words = (const uint32_t *) (const void *) lwc_string_data(value);
	first = css__grid_read_size(words, 0, &size[0]);
	css__grid_size_text(b, style, &size[0], unit_ctx);
	if (first * 2 * sizeof(*words) == lwc_string_length(value) &&
			memcmp(words, words + first,
			first * sizeof(*words)) == 0)
		return;
	css__grid_read_size(words, first, &size[1]);
	css__text_str(b, " ");
	css__grid_size_text(b, style, &size[1], unit_ctx);
}

#define RADIUS(name) \
	static void write_##name(textbuf *b, const css_computed_style *style, \
			const css_unit_ctx *unit_ctx) \
	{ \
		lwc_string *value = NULL; \
		uint8_t type = get_##name(style, &value); \
	\
		write_radius(b, style, unit_ctx, type, value); \
	}
RADIUS(border_top_left_radius)
RADIUS(border_top_right_radius)
RADIUS(border_bottom_right_radius)
RADIUS(border_bottom_left_radius)

/** fill and stroke */
static void write_paint(textbuf *b, const css_computed_style *style,
		const css_unit_ctx *unit_ctx, uint8_t type, css_color color)
{
	if (type == CSS_PAINT_NONE)
		css__text_str(b, "none");
	else if (type == CSS_PAINT_CURRENT_COLOR && (unit_ctx == NULL ||
			get_color(style, &color) == CSS_COLOR_INHERIT))
		css__text_str(b, "currentcolor");
	else if (type != CSS_PAINT_INHERIT)
		write_color(b, color);
}

#define PAINT(name) \
	static void write_##name(textbuf *b, const css_computed_style *style, \
			const css_unit_ctx *unit_ctx) \
	{ \
		css_color color = 0; \
		uint8_t type = get_##name(style, &color); \
	\
		write_paint(b, style, unit_ctx, type, color); \
	}
PAINT(fill)
PAINT(stroke)

/* ── The table of properties ───────────────────────────────────────────── */

enum kind { KEYWORD, NUMBER, INTEGER, COLOR, LENGTH_OR, OWN };

static const struct property {
	const char *name;
	enum kind kind;
	/** By the value of the enum of the property, whose 0 is "inherit" */
	const char *keywords;
	union {
		get_fn keyword;
		get_number_fn number;
		get_integer_fn integer;
		get_color_fn color;
		get_length_fn length;
		write_fn own;
	} get;
} properties[CSS_N_PROPERTIES] = {
#define K(id, css, fn, names) \
	[CSS_PROP_##id] = { css, KEYWORD, "|" names, { .keyword = get_##fn } }
#define C(id, css, fn) \
	[CSS_PROP_##id] = { css, COLOR, NULL, { .color = get_##fn } }
/* In the keywords, "#" stands for a number or a length */
#define F(id, css, fn, names) \
	[CSS_PROP_##id] = { css, NUMBER, "|" names, { .number = get_##fn } }
#define I(id, css, fn, names) \
	[CSS_PROP_##id] = { css, INTEGER, "|" names, { .integer = get_##fn } }
#define L(id, css, fn, names) \
	[CSS_PROP_##id] = { css, LENGTH_OR, "|" names, \
			{ .length = length_##fn } }
#define O(id, css, fn) \
	[CSS_PROP_##id] = { css, OWN, NULL, { .own = write_##fn } }
#define BORDER_STYLES "none|hidden|dotted|dashed|solid|double|groove|ridge|" \
	"inset|outset"
#define BREAKS "auto|avoid|always|left|right|page|column|avoid-page|" \
	"avoid-column"
	K(ALIGN_CONTENT, "align-content", align_content, "stretch|flex-start|"
		"flex-end|center|space-between|space-around|space-evenly"),
	K(ALIGN_ITEMS, "align-items", align_items,
		"stretch|flex-start|flex-end|center|baseline"),
	K(ALIGN_SELF, "align-self", align_self,
		"stretch|flex-start|flex-end|center|baseline|auto"),
	O(ASPECT_RATIO, "aspect-ratio", aspect_ratio),
	K(BACKGROUND_ATTACHMENT, "background-attachment",
		background_attachment, "fixed|scroll"),
	C(BACKGROUND_COLOR, "background-color", background_color),
	O(BACKGROUND_IMAGE, "background-image", background_image),
	O(BACKGROUND_POSITION, "background-position", background_position),
	K(BACKGROUND_REPEAT, "background-repeat", background_repeat,
		"repeat-x|repeat-y|repeat|no-repeat"),
	O(BACKGROUND_SIZE, "background-size", background_size),
	K(BORDER_COLLAPSE, "border-collapse", border_collapse,
		"separate|collapse"),
	O(BORDER_SPACING, "border-spacing", border_spacing),
	C(BORDER_TOP_COLOR, "border-top-color", border_top_color),
	C(BORDER_RIGHT_COLOR, "border-right-color", border_right_color),
	C(BORDER_BOTTOM_COLOR, "border-bottom-color", border_bottom_color),
	C(BORDER_LEFT_COLOR, "border-left-color", border_left_color),
	K(BORDER_TOP_STYLE, "border-top-style", border_top_style,
		BORDER_STYLES),
	K(BORDER_RIGHT_STYLE, "border-right-style", border_right_style,
		BORDER_STYLES),
	K(BORDER_BOTTOM_STYLE, "border-bottom-style", border_bottom_style,
		BORDER_STYLES),
	K(BORDER_LEFT_STYLE, "border-left-style", border_left_style,
		BORDER_STYLES),
	L(BORDER_TOP_WIDTH, "border-top-width", border_top_width,
		"thin|medium|thick|#"),
	L(BORDER_RIGHT_WIDTH, "border-right-width", border_right_width,
		"thin|medium|thick|#"),
	L(BORDER_BOTTOM_WIDTH, "border-bottom-width", border_bottom_width,
		"thin|medium|thick|#"),
	L(BORDER_LEFT_WIDTH, "border-left-width", border_left_width,
		"thin|medium|thick|#"),
	L(BOTTOM, "bottom", bottom, "#|auto"),
	K(BOX_SIZING, "box-sizing", box_sizing, "content-box|border-box"),
	K(BREAK_AFTER, "break-after", break_after, BREAKS),
	K(BREAK_BEFORE, "break-before", break_before, BREAKS),
	K(BREAK_INSIDE, "break-inside", break_inside, BREAKS),
	K(CAPTION_SIDE, "caption-side", caption_side, "top|bottom"),
	K(CLEAR, "clear", clear, "none|left|right|both"),
	O(CLIP, "clip", clip),
	C(COLOR, "color", color),
	I(COLUMN_COUNT, "column-count", column_count, "auto|#"),
	K(COLUMN_FILL, "column-fill", column_fill, "balance|auto"),
	L(COLUMN_GAP, "column-gap", column_gap, "#|normal"),
	C(COLUMN_RULE_COLOR, "column-rule-color", column_rule_color),
	K(COLUMN_RULE_STYLE, "column-rule-style", column_rule_style,
		BORDER_STYLES),
	L(COLUMN_RULE_WIDTH, "column-rule-width", column_rule_width,
		"thin|medium|thick|#"),
	K(COLUMN_SPAN, "column-span", column_span, "none|all"),
	L(COLUMN_WIDTH, "column-width", column_width, "#|auto"),
	O(CONTENT, "content", content),
	O(COUNTER_INCREMENT, "counter-increment", counter_increment),
	O(COUNTER_RESET, "counter-reset", counter_reset),
	O(CURSOR, "cursor", cursor),
	K(DIRECTION, "direction", direction, "ltr|rtl"),
	K(DISPLAY, "display", display, "inline|block|list-item|run-in|"
		"inline-block|table|inline-table|table-row-group|"
		"table-header-group|table-footer-group|table-row|"
		"table-column-group|table-column|table-cell|table-caption|"
		"none|flex|inline-flex|grid|inline-grid|contents"),
	K(EMPTY_CELLS, "empty-cells", empty_cells, "show|hide"),
	O(FILL, "fill", fill),
	F(FILL_OPACITY, "fill-opacity", fill_opacity, "#"),
	L(FLEX_BASIS, "flex-basis", flex_basis, "#|auto|content"),
	K(FLEX_DIRECTION, "flex-direction", flex_direction,
		"row|row-reverse|column|column-reverse"),
	F(FLEX_GROW, "flex-grow", flex_grow, "#"),
	F(FLEX_SHRINK, "flex-shrink", flex_shrink, "#"),
	K(FLEX_WRAP, "flex-wrap", flex_wrap, "nowrap|wrap|wrap-reverse"),
	K(FLOAT, "float", float, "left|right|none"),
	O(FONT_FAMILY, "font-family", font_family),
	L(FONT_SIZE, "font-size", font_size, "xx-small|x-small|small|medium|"
		"large|x-large|xx-large|larger|smaller|#"),
	K(FONT_STYLE, "font-style", font_style, "normal|italic|oblique"),
	K(FONT_VARIANT, "font-variant", font_variant, "normal|small-caps"),
	O(FONT_WEIGHT, "font-weight", font_weight),
	O(GRID_TEMPLATE_COLUMNS, "grid-template-columns",
		grid_template_columns),
	O(GRID_TEMPLATE_ROWS, "grid-template-rows",
		grid_template_rows),
	O(GRID_TEMPLATE_AREAS, "grid-template-areas",
		grid_template_areas),
	O(GRID_AUTO_COLUMNS, "grid-auto-columns",
		grid_auto_columns),
	O(GRID_AUTO_ROWS, "grid-auto-rows",
		grid_auto_rows),
	O(GRID_ROW_START, "grid-row-start",
		grid_row_start),
	O(GRID_ROW_END, "grid-row-end",
		grid_row_end),
	O(GRID_COLUMN_START, "grid-column-start",
		grid_column_start),
	O(GRID_COLUMN_END, "grid-column-end",
		grid_column_end),
	K(GRID_AUTO_FLOW, "grid-auto-flow", grid_auto_flow,
		"row|column|row dense|column dense"),
	K(CONTAINER_TYPE, "container-type", container_type,
		"normal|size|inline-size"),
	O(CONTAINER_NAME, "container-name", container_name),
	O(TRANSFORM, "transform", transform),
	O(TRANSFORM_ORIGIN, "transform-origin", transform_origin),
	L(HEIGHT, "height", height, "#|auto"),
	K(JUSTIFY_CONTENT, "justify-content", justify_content, "flex-start|"
		"flex-end|center|space-between|space-around|space-evenly|"
		"normal"),
	K(JUSTIFY_ITEMS, "justify-items", justify_items,
		"stretch|flex-start|flex-end|center|baseline"),
	K(JUSTIFY_SELF, "justify-self", justify_self,
		"stretch|flex-start|flex-end|center|baseline|auto"),
	L(LEFT, "left", left, "#|auto"),
	L(LETTER_SPACING, "letter-spacing", letter_spacing, "#|normal"),
	O(LINE_HEIGHT, "line-height", line_height),
	O(LIST_STYLE_IMAGE, "list-style-image", list_style_image),
	K(LIST_STYLE_POSITION, "list-style-position", list_style_position,
		"inside|outside"),
	K(LIST_STYLE_TYPE, "list-style-type", list_style_type, "disc|circle|"
		"square|decimal|decimal-leading-zero|lower-roman|upper-roman|"
		"lower-greek|lower-latin|upper-latin|armenian|georgian|"
		"lower-alpha|upper-alpha|none|binary|octal|lower-hexadecimal|"
		"upper-hexadecimal|arabic-indic|lower-armenian|"
		"upper-armenian|bengali|cambodian|khmer|cjk-decimal|"
		"devanagari|gujarati|gurmukhi|hebrew|kannada|lao|malayalam|"
		"mongolian|myanmar|oriya|persian|tamil|telugu|thai|tibetan|"
		"cjk-earthly-branch|cjk-heavenly-stem|hiragana|"
		"hiragana-iroha|katakana|katakana-iroha|japanese-informal|"
		"japanese-formal|korean-hangul-formal|korean-hanja-informal|"
		"korean-hanja-formal"),
	L(MARGIN_TOP, "margin-top", margin_top, "#|auto"),
	L(MARGIN_RIGHT, "margin-right", margin_right, "#|auto"),
	L(MARGIN_BOTTOM, "margin-bottom", margin_bottom, "#|auto"),
	L(MARGIN_LEFT, "margin-left", margin_left, "#|auto"),
	L(MAX_HEIGHT, "max-height", max_height, "#|none"),
	L(MAX_WIDTH, "max-width", max_width, "#|none"),
	L(MIN_HEIGHT, "min-height", min_height, "#|auto"),
	L(MIN_WIDTH, "min-width", min_width, "#|auto"),
	K(OBJECT_FIT, "object-fit", object_fit,
		"fill|contain|cover|none|scale-down"),
	F(OPACITY, "opacity", opacity, "#"),
	I(ORDER, "order", order, "#"),
	F(ORPHANS, "orphans", orphans, "#"),
	C(OUTLINE_COLOR, "outline-color", outline_color),
	K(OUTLINE_STYLE, "outline-style", outline_style, BORDER_STYLES),
	L(OUTLINE_WIDTH, "outline-width", outline_width,
		"thin|medium|thick|#"),
	K(OVERFLOW_X, "overflow-x", overflow_x, "visible|hidden|scroll|auto"),
	K(OVERFLOW_Y, "overflow-y", overflow_y, "visible|hidden|scroll|auto"),
	L(PADDING_TOP, "padding-top", padding_top, "#"),
	L(PADDING_RIGHT, "padding-right", padding_right, "#"),
	L(PADDING_BOTTOM, "padding-bottom", padding_bottom, "#"),
	L(PADDING_LEFT, "padding-left", padding_left, "#"),
	K(PAGE_BREAK_AFTER, "page-break-after", page_break_after, BREAKS),
	K(PAGE_BREAK_BEFORE, "page-break-before", page_break_before, BREAKS),
	K(PAGE_BREAK_INSIDE, "page-break-inside", page_break_inside, BREAKS),
	K(POSITION, "position", position,
		"static|relative|absolute|fixed|sticky"),
	O(QUOTES, "quotes", quotes),
	L(RIGHT, "right", right, "#|auto"),
	L(ROW_GAP, "row-gap", row_gap, "#|normal"),
	O(BORDER_TOP_LEFT_RADIUS, "border-top-left-radius", border_top_left_radius),
	O(BORDER_TOP_RIGHT_RADIUS, "border-top-right-radius", border_top_right_radius),
	O(BORDER_BOTTOM_RIGHT_RADIUS, "border-bottom-right-radius", border_bottom_right_radius),
	O(BORDER_BOTTOM_LEFT_RADIUS, "border-bottom-left-radius", border_bottom_left_radius),
	O(MASK_IMAGE, "mask-image", mask_image),
	O(MASK_POSITION, "mask-position", mask_position),
	K(MASK_REPEAT, "mask-repeat", mask_repeat,
		"repeat-x|repeat-y|repeat|no-repeat"),
	O(MASK_SIZE, "mask-size", mask_size),
	O(BOX_SHADOW, "box-shadow", box_shadow),
	K(POINTER_EVENTS, "pointer-events", pointer_events, "auto|none"),
	O(STROKE, "stroke", stroke),
	F(STROKE_OPACITY, "stroke-opacity", stroke_opacity, "#"),
	K(TABLE_LAYOUT, "table-layout", table_layout, "auto|fixed"),
	K(TEXT_ALIGN, "text-align", text_align, "inherit|left|right|center|"
		"justify|start|left|center|right"),
	O(TEXT_DECORATION, "text-decoration", text_decoration),
	L(TEXT_INDENT, "text-indent", text_indent, "#"),
	O(TEXT_SHADOW, "text-shadow", text_shadow),
	K(TEXT_TRANSFORM, "text-transform", text_transform,
		"capitalize|uppercase|lowercase|none"),
	L(TOP, "top", top, "#|auto"),
	K(UNICODE_BIDI, "unicode-bidi", unicode_bidi,
		"normal|embed|bidi-override"),
	L(VERTICAL_ALIGN, "vertical-align", vertical_align, "baseline|sub|"
		"super|top|text-top|middle|bottom|text-bottom|#"),
	K(VISIBILITY, "visibility", visibility, "visible|hidden|collapse"),
	K(WHITE_SPACE, "white-space", white_space,
		"normal|pre|nowrap|pre-wrap|pre-line"),
	F(WIDOWS, "widows", widows, "#"),
	L(WIDTH, "width", width,
		"#|auto|fit-content|max-content|min-content"),
	L(WORD_SPACING, "word-spacing", word_spacing, "#|normal"),
	K(WRITING_MODE, "writing-mode", writing_mode,
		"horizontal-tb|vertical-rl|vertical-lr"),
	F(Z_INDEX, "z-index", z_index, "#|auto")
#undef K
#undef C
#undef F
#undef I
#undef L
#undef O
};

/** Whether a property is the width of a line that is not drawn */
static bool is_width_of_none(const css_computed_style *style, uint32_t property)
{
	switch (property) {
	case CSS_PROP_BORDER_TOP_WIDTH:
		return get_border_top_style(style) <= CSS_BORDER_STYLE_HIDDEN;
	case CSS_PROP_BORDER_RIGHT_WIDTH:
		return get_border_right_style(style) <= CSS_BORDER_STYLE_HIDDEN;
	case CSS_PROP_BORDER_BOTTOM_WIDTH:
		return get_border_bottom_style(style) <=
				CSS_BORDER_STYLE_HIDDEN;
	case CSS_PROP_BORDER_LEFT_WIDTH:
		return get_border_left_style(style) <= CSS_BORDER_STYLE_HIDDEN;
	case CSS_PROP_OUTLINE_WIDTH:
		return get_outline_style(style) <= CSS_OUTLINE_STYLE_NONE;
	case CSS_PROP_COLUMN_RULE_WIDTH:
		return get_column_rule_style(style) <=
				CSS_COLUMN_RULE_STYLE_HIDDEN;
	default:
		return false;
	}
}

/* Exported function documented in libcss/om.h */
char *css_computed_value_text(const css_computed_style *style,
		uint32_t property, const css_unit_ctx *unit_ctx)
{
	const struct property *p;
	textbuf b = { NULL, 0, 0, false };
	css_fixed_or_calc length = { .value = 0 };
	css_unit unit = CSS_UNIT_PX;
	css_fixed number = 0;
	int32_t integer = 0;
	css_color color = 0;
	uint8_t type = 0;
	const char *at;
	unsigned int i;

	if (style == NULL || property >= CSS_N_PROPERTIES ||
			properties[property].name == NULL)
		return NULL;
	p = &properties[property];
	if (unit_ctx != NULL && is_width_of_none(style, property))
		return strdup("0px");

	switch (p->kind) {
	case KEYWORD:
		type = p->get.keyword(style);
		break;
	case NUMBER:
		type = p->get.number(style, &number);
		break;
	case INTEGER:
		type = p->get.integer(style, &integer);
		break;
	case LENGTH_OR:
		type = p->get.length(style, &length, &unit);
		break;
	case COLOR:
		type = p->get.color(style, &color);
		if (type == CSS_BACKGROUND_COLOR_CURRENT_COLOR) {
			if (unit_ctx == NULL || get_color(style, &color) ==
					CSS_COLOR_INHERIT)
				css__text_str(&b, "currentcolor");
			else
				write_color(&b, color);
		} else if (type == CSS_OUTLINE_COLOR_INVERT) {
			css__text_str(&b, "invert");
		} else if (type != CSS_BACKGROUND_COLOR_INHERIT) {
			write_color(&b, color);
		}
		return css__text_done(&b);
	case OWN:
		p->get.own(&b, style, unit_ctx);
		return css__text_done(&b);
	}

	if (type == 0)
		return NULL;

	for (at = p->keywords, i = 0; i < type && at != NULL; i++) {
		at = strchr(at, '|');
		if (at != NULL)
			at++;
	}
	if (at == NULL)
		return NULL;
	if (*at != '#') {
		if (unit_ctx != NULL && p->kind == LENGTH_OR &&
				strncmp(at, "thin|", 5) == 0)
			css__text_str(&b, "1px");
		else if (unit_ctx != NULL && p->kind == LENGTH_OR &&
				strncmp(at, "medium|thick", 12) == 0)
			css__text_str(&b, "3px");
		else if (unit_ctx != NULL && p->kind == LENGTH_OR &&
				strncmp(at, "thick|", 6) == 0)
			css__text_str(&b, "5px");
		else
			write_keyword(&b, at, 0);
	} else if (p->kind == NUMBER) {
		css__text_number(&b, number);
	} else if (p->kind == INTEGER) {
		css__text_format(&b, "%d", (int) integer);
	} else {
		write_length(&b, style, length, unit, unit_ctx);
	}
	return css__text_done(&b);
}

/* ── Shorthands ────────────────────────────────────────────────────────── */

enum join {
	SIDES,		/**< top right bottom left, as few as say it */
	CORNERS,	/**< likewise, those across, and if others those down */
	ALL_SAME,	/**< one for each side of a border, if they are alike */
	LIST,		/**< one after the other */
	ONE_OR_TWO,	/**< the second only if it differs */
	SLASH, NAME_TYPE,		/**< with slashes between them */
	TEMPLATE,	/**< rows / columns, if the rest is as it was at first */
	FONT,
	BACKGROUND,
	MASK_OF_ALL	/**< likewise, with less */
};

/* Those with more longhands first, so that they are tried first */
static const struct shorthand {
	const char *name;
	enum join join;
	uint8_t n;
	uint8_t longhands[12];
} shorthands[] = {
	{ "border", ALL_SAME, 12, {
		CSS_PROP_BORDER_TOP_WIDTH, CSS_PROP_BORDER_RIGHT_WIDTH,
		CSS_PROP_BORDER_BOTTOM_WIDTH, CSS_PROP_BORDER_LEFT_WIDTH,
		CSS_PROP_BORDER_TOP_STYLE, CSS_PROP_BORDER_RIGHT_STYLE,
		CSS_PROP_BORDER_BOTTOM_STYLE, CSS_PROP_BORDER_LEFT_STYLE,
		CSS_PROP_BORDER_TOP_COLOR, CSS_PROP_BORDER_RIGHT_COLOR,
		CSS_PROP_BORDER_BOTTOM_COLOR, CSS_PROP_BORDER_LEFT_COLOR } },
	{ "background", BACKGROUND, 6, {
		CSS_PROP_BACKGROUND_COLOR, CSS_PROP_BACKGROUND_IMAGE,
		CSS_PROP_BACKGROUND_REPEAT, CSS_PROP_BACKGROUND_ATTACHMENT,
		CSS_PROP_BACKGROUND_POSITION, CSS_PROP_BACKGROUND_SIZE } },
	{ "mask", MASK_OF_ALL, 4, {
		CSS_PROP_MASK_IMAGE, CSS_PROP_MASK_REPEAT,
		CSS_PROP_MASK_POSITION, CSS_PROP_MASK_SIZE } },
	{ "font", FONT, 6, {
		CSS_PROP_FONT_STYLE, CSS_PROP_FONT_VARIANT,
		CSS_PROP_FONT_WEIGHT, CSS_PROP_FONT_SIZE,
		CSS_PROP_LINE_HEIGHT, CSS_PROP_FONT_FAMILY } },
	{ "grid", TEMPLATE, 6, { CSS_PROP_GRID_TEMPLATE_ROWS,
		CSS_PROP_GRID_TEMPLATE_COLUMNS, CSS_PROP_GRID_TEMPLATE_AREAS,
		CSS_PROP_GRID_AUTO_ROWS, CSS_PROP_GRID_AUTO_COLUMNS,
		CSS_PROP_GRID_AUTO_FLOW } },
	{ "grid-area", SLASH, 4, {
		CSS_PROP_GRID_ROW_START, CSS_PROP_GRID_COLUMN_START,
		CSS_PROP_GRID_ROW_END, CSS_PROP_GRID_COLUMN_END } },
	{ "margin", SIDES, 4, { CSS_PROP_MARGIN_TOP, CSS_PROP_MARGIN_RIGHT,
		CSS_PROP_MARGIN_BOTTOM, CSS_PROP_MARGIN_LEFT } },
	{ "padding", SIDES, 4, { CSS_PROP_PADDING_TOP, CSS_PROP_PADDING_RIGHT,
		CSS_PROP_PADDING_BOTTOM, CSS_PROP_PADDING_LEFT } },
	{ "border-width", SIDES, 4, {
		CSS_PROP_BORDER_TOP_WIDTH, CSS_PROP_BORDER_RIGHT_WIDTH,
		CSS_PROP_BORDER_BOTTOM_WIDTH, CSS_PROP_BORDER_LEFT_WIDTH } },
	{ "border-style", SIDES, 4, {
		CSS_PROP_BORDER_TOP_STYLE, CSS_PROP_BORDER_RIGHT_STYLE,
		CSS_PROP_BORDER_BOTTOM_STYLE, CSS_PROP_BORDER_LEFT_STYLE } },
	{ "border-color", SIDES, 4, {
		CSS_PROP_BORDER_TOP_COLOR, CSS_PROP_BORDER_RIGHT_COLOR,
		CSS_PROP_BORDER_BOTTOM_COLOR, CSS_PROP_BORDER_LEFT_COLOR } },
	{ "border-radius", CORNERS, 4, {
		CSS_PROP_BORDER_TOP_LEFT_RADIUS, CSS_PROP_BORDER_TOP_RIGHT_RADIUS,
		CSS_PROP_BORDER_BOTTOM_RIGHT_RADIUS, CSS_PROP_BORDER_BOTTOM_LEFT_RADIUS } },
	{ "border-top", LIST, 3, { CSS_PROP_BORDER_TOP_WIDTH,
		CSS_PROP_BORDER_TOP_STYLE, CSS_PROP_BORDER_TOP_COLOR } },
	{ "border-right", LIST, 3, { CSS_PROP_BORDER_RIGHT_WIDTH,
		CSS_PROP_BORDER_RIGHT_STYLE, CSS_PROP_BORDER_RIGHT_COLOR } },
	{ "border-bottom", LIST, 3, { CSS_PROP_BORDER_BOTTOM_WIDTH,
		CSS_PROP_BORDER_BOTTOM_STYLE, CSS_PROP_BORDER_BOTTOM_COLOR } },
	{ "border-left", LIST, 3, { CSS_PROP_BORDER_LEFT_WIDTH,
		CSS_PROP_BORDER_LEFT_STYLE, CSS_PROP_BORDER_LEFT_COLOR } },
	{ "grid-template", TEMPLATE, 3, { CSS_PROP_GRID_TEMPLATE_ROWS,
		CSS_PROP_GRID_TEMPLATE_COLUMNS,
		CSS_PROP_GRID_TEMPLATE_AREAS } },
	{ "outline", LIST, 3, { CSS_PROP_OUTLINE_COLOR,
		CSS_PROP_OUTLINE_STYLE, CSS_PROP_OUTLINE_WIDTH } },
	{ "list-style", LIST, 3, { CSS_PROP_LIST_STYLE_POSITION,
		CSS_PROP_LIST_STYLE_IMAGE, CSS_PROP_LIST_STYLE_TYPE } },
	{ "flex", LIST, 3, { CSS_PROP_FLEX_GROW, CSS_PROP_FLEX_SHRINK,
		CSS_PROP_FLEX_BASIS } },
	{ "column-rule", LIST, 3, { CSS_PROP_COLUMN_RULE_WIDTH,
		CSS_PROP_COLUMN_RULE_STYLE, CSS_PROP_COLUMN_RULE_COLOR } },
	{ "columns", LIST, 2, { CSS_PROP_COLUMN_WIDTH,
		CSS_PROP_COLUMN_COUNT } },
	{ "flex-flow", LIST, 2, { CSS_PROP_FLEX_DIRECTION,
		CSS_PROP_FLEX_WRAP } },
	{ "overflow", ONE_OR_TWO, 2, { CSS_PROP_OVERFLOW_X,
		CSS_PROP_OVERFLOW_Y } },
	{ "gap", ONE_OR_TWO, 2, { CSS_PROP_ROW_GAP, CSS_PROP_COLUMN_GAP } },
	{ "grid-row", SLASH, 2, { CSS_PROP_GRID_ROW_START,
		CSS_PROP_GRID_ROW_END } },
	{ "container", NAME_TYPE, 2, { CSS_PROP_CONTAINER_NAME,
		CSS_PROP_CONTAINER_TYPE } },
	{ "grid-column", SLASH, 2, { CSS_PROP_GRID_COLUMN_START,
		CSS_PROP_GRID_COLUMN_END } },
	{ "place-content", ONE_OR_TWO, 2, { CSS_PROP_ALIGN_CONTENT,
		CSS_PROP_JUSTIFY_CONTENT } },
	{ "place-items", ONE_OR_TWO, 2, { CSS_PROP_ALIGN_ITEMS,
		CSS_PROP_JUSTIFY_ITEMS } },
	{ "place-self", ONE_OR_TWO, 2, { CSS_PROP_ALIGN_SELF,
		CSS_PROP_JUSTIFY_SELF } }
};

/* Exported function documented in libcss/om.h */
uint32_t css_longhand_count(void)
{
	return CSS_N_PROPERTIES;
}

/* Exported function documented in libcss/om.h */
uint32_t css_property_count(void)
{
	return CSS_N_PROPERTIES + N(shorthands);
}

/* Exported function documented in libcss/om.h */
const char *css_property_name(uint32_t property)
{
	if (property < CSS_N_PROPERTIES)
		return properties[property].name;
	property -= CSS_N_PROPERTIES;
	return property < N(shorthands) ? shorthands[property].name : NULL;
}

/* Exported function documented in libcss/om.h */
css_error css_property_find(const char *name, size_t len, uint32_t *property)
{
	static const char old[] = "-webkit-mask";
	uint32_t i;

	if (len >= sizeof(old) - 1 && strncasecmp(name, old, sizeof(old) - 1) ==
			0) {
		name += 8;
		len -= 8;
	}
	for (i = 0; i < css_property_count(); i++) {
		const char *other = css_property_name(i);

		if (other != NULL && strncasecmp(name, other, len) == 0 &&
				other[len] == '\0') {
			*property = i;
			return CSS_OK;
		}
	}
	return CSS_INVALID;
}

/* Exported function documented in libcss/om.h */
uint32_t css_property_longhands(uint32_t property, const uint8_t **longhands)
{
	static uint8_t self[CSS_N_PROPERTIES];

	if (property < CSS_N_PROPERTIES) {
		self[property] = property;
		*longhands = &self[property];
		return 1;
	}
	property -= CSS_N_PROPERTIES;
	if (property >= N(shorthands))
		return 0;
	*longhands = shorthands[property].longhands;
	return shorthands[property].n;
}

/** One of the two radii of a corner, which has the first for both if it says
 * only that */
static void corner_radius(const char *value, bool down, const char **start,
		size_t *len)
{
	const char *s = value;
	int depth = 0;

	for (; *s != '\0' && (depth > 0 || *s != ' '); s++)
		depth += (*s == '(') - (*s == ')');
	*start = value;
	*len = s - value;
	if (down && *s == ' ') {
		*start = s + 1;
		*len = strlen(s + 1);
	}
}

static bool same_radius(const char *a, const char *b, bool down)
{
	size_t len, other;

	corner_radius(a, down, &a, &len);
	corner_radius(b, down, &b, &other);
	return len == other && memcmp(a, b, len) == 0;
}

/** Those of the four corners in one direction, as few as say it */
static void write_radii(textbuf *b, const char * const *values, bool down)
{
	const unsigned int n = !same_radius(values[3], values[1], down) ? 4 :
			!same_radius(values[2], values[0], down) ? 3 :
			!same_radius(values[1], values[0], down) ? 2 : 1;
	unsigned int i;

	for (i = 0; i < n; i++) {
		const char *start;
		size_t len;

		if (i > 0)
			css__text_str(b, " ");
		corner_radius(values[i], down, &start, &len);
		css__text_add(b, start, len);
	}
}

static bool is_wide_keyword(const char *value)
{
	return strcmp(value, "inherit") == 0 ||
			strcmp(value, "initial") == 0 ||
			strcmp(value, "unset") == 0 ||
			strcmp(value, "revert") == 0;
}

/* Exported function documented in libcss/om.h */
char *css_shorthand_text(uint32_t property, const char * const *values)
{
	textbuf b = { NULL, 0, 0, false };
	const struct shorthand *s;
	bool wide = false, same = true;
	unsigned int i, n;

	if (property < CSS_N_PROPERTIES)
		return values[0] != NULL ? strdup(values[0]) : NULL;
	if (property >= css_property_count())
		return NULL;
	s = &shorthands[property - CSS_N_PROPERTIES];

	for (i = 0; i < s->n; i++) {
		if (values[i] == NULL)
			return NULL;
		wide |= is_wide_keyword(values[i]);
		same &= strcmp(values[i], values[0]) == 0;
	}
	if (wide)
		return same ? strdup(values[0]) : NULL;

	switch (s->join) {
	case SIDES:
		n = strcmp(values[3], values[1]) != 0 ? 4 :
				strcmp(values[2], values[0]) != 0 ? 3 :
				strcmp(values[1], values[0]) != 0 ? 2 : 1;
		for (i = 0; i < n; i++) {
			if (i > 0)
				css__text_str(&b, " ");
			css__text_str(&b, values[i]);
		}
		break;
	case CORNERS:
		write_radii(&b, values, false);
		for (i = 0; i < 4; i++) {
			const char *across, *down;
			size_t len, other;

			corner_radius(values[i], false, &across, &len);
			corner_radius(values[i], true, &down, &other);
			if (across == down)
				continue;
			css__text_str(&b, " / ");
			write_radii(&b, values, true);
			break;
		}
		break;
	case ALL_SAME:
		for (i = 0; i < s->n; i++) {
			if (strcmp(values[i], values[i / 4 * 4]) != 0)
				return NULL;
		}
		css__text_str(&b, values[0]);
		css__text_str(&b, " ");
		css__text_str(&b, values[4]);
		css__text_str(&b, " ");
		css__text_str(&b, values[8]);
		break;
	case ONE_OR_TWO:
		css__text_str(&b, values[0]);
		if (same == false) {
			css__text_str(&b, " ");
			css__text_str(&b, values[1]);
		}
		break;
	case LIST:
		for (i = 0; i < s->n; i++) {
			if (i > 0)
				css__text_str(&b, " ");
			css__text_str(&b, values[i]);
		}
		break;
	case SLASH:
		/* Those at the end that are "auto" go without saying */
		for (n = s->n; n > 1 && strcmp(values[n - 1], "auto") == 0;)
			n--;
		for (i = 0; i < n; i++) {
			if (i > 0)
				css__text_str(&b, " / ");
			css__text_str(&b, values[i]);
		}
		break;
	case NAME_TYPE:
		css__text_str(&b, values[0]);
		if (strcmp(values[1], "normal") != 0) {
			css__text_str(&b, " / ");
			css__text_str(&b, values[1]);
		}
		break;
	case TEMPLATE:
		if (strcmp(values[2], "none") != 0 || (s->n == 6 &&
				(strcmp(values[3], "auto") != 0 ||
				strcmp(values[4], "auto") != 0 ||
				strcmp(values[5], "row") != 0)))
			return NULL;
		css__text_str(&b, values[0]);
		if (strcmp(values[0], "none") != 0 ||
				strcmp(values[1], "none") != 0) {
			css__text_str(&b, " / ");
			css__text_str(&b, values[1]);
		}
		break;
	case FONT:
		for (i = 0; i < 3; i++) {
			if (strcmp(values[i], "normal") == 0 ||
					strcmp(values[i], "400") == 0)
				continue;
			css__text_str(&b, values[i]);
			css__text_str(&b, " ");
		}
		css__text_str(&b, values[3]);
		if (strcmp(values[4], "normal") != 0) {
			css__text_str(&b, " / ");
			css__text_str(&b, values[4]);
		}
		css__text_str(&b, " ");
		css__text_str(&b, values[5]);
		break;
	case MASK_OF_ALL:
	case BACKGROUND:
		n = s->n - 1;
		for (i = 0; i < n; i++) {
			if (i > 0)
				css__text_str(&b, " ");
			css__text_str(&b, values[i]);
		}
		if (strcmp(values[n], "auto") != 0) {
			css__text_str(&b, " / ");
			css__text_str(&b, values[n]);
		}
		break;
	}
	return css__text_done(&b);
}
