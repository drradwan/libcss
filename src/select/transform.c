/*
 * This file is part of LibCSS.
 * Licensed under the MIT License,
 *                http://www.opensource.org/licenses/mit-license.php
 */

/**
 * \file
 * Reading the values of transform and transform-origin
 */

#include "bytecode/bytecode.h"
#include "select/calc.h"
#include "select/computed.h"
#include "select/grid.h"
#include "select/transform.h"
#include "select/unit.h"

const struct css__transform_function
		css__transform_functions[CSS_TRANSFORM_FUNCTIONS] = {
	[CSS_TRANSFORM_MATRIX] = { "matrix", "NNNNNN", 6 },
	[CSS_TRANSFORM_MATRIX3D] = { "matrix3d", "NNNNNNNNNNNNNNNN", 16 },
	[CSS_TRANSFORM_TRANSLATE] = { "translate", "PP", 1 },
	[CSS_TRANSFORM_TRANSLATE_X] = { "translateX", "P", 1 },
	[CSS_TRANSFORM_TRANSLATE_Y] = { "translateY", "P", 1 },
	[CSS_TRANSFORM_TRANSLATE_Z] = { "translateZ", "L", 1 },
	[CSS_TRANSFORM_TRANSLATE_3D] = { "translate3d", "PPL", 3 },
	[CSS_TRANSFORM_SCALE] = { "scale", "SS", 1 },
	[CSS_TRANSFORM_SCALE_X] = { "scaleX", "S", 1 },
	[CSS_TRANSFORM_SCALE_Y] = { "scaleY", "S", 1 },
	[CSS_TRANSFORM_SCALE_Z] = { "scaleZ", "S", 1 },
	[CSS_TRANSFORM_SCALE_3D] = { "scale3d", "SSS", 3 },
	[CSS_TRANSFORM_ROTATE] = { "rotate", "A", 1 },
	[CSS_TRANSFORM_ROTATE_X] = { "rotateX", "A", 1 },
	[CSS_TRANSFORM_ROTATE_Y] = { "rotateY", "A", 1 },
	[CSS_TRANSFORM_ROTATE_Z] = { "rotateZ", "A", 1 },
	[CSS_TRANSFORM_ROTATE_3D] = { "rotate3d", "NNNA", 4 },
	[CSS_TRANSFORM_SKEW] = { "skew", "AA", 1 },
	[CSS_TRANSFORM_SKEW_X] = { "skewX", "A", 1 },
	[CSS_TRANSFORM_SKEW_Y] = { "skewY", "A", 1 },
	[CSS_TRANSFORM_PERSPECTIVE] = { "perspective", "D", 1 }
};

/* Exported function documented in libcss/computed.h */
bool css_transform_next(lwc_string *list, size_t *pos,
		css_transform_entry *entry)
{
	/* Alignment note: lwc string data is always very well aligned */
	const uint32_t *words = (const uint32_t *) (const void *)
			lwc_string_data(list);
	size_t at = *pos;
	unsigned int i;

	if (at >= lwc_string_length(list) / sizeof(*words))
		return false;
	entry->type = words[at] & 0xff;
	entry->n = words[at++] >> 8;
	for (i = 0; i < entry->n; i++)
		at = css__grid_read_size(words, at, &entry->argument[i]);
	*pos = at;
	return true;
}

/* Exported function documented in libcss/computed.h */
void css_transform_origin(lwc_string *origin, css_grid_size size[3])
{
	const uint32_t *words = (const uint32_t *) (const void *)
			lwc_string_data(origin);
	size_t at = 0;
	int i;

	for (i = 0; i < 3; i++)
		at = css__grid_read_size(words, at, &size[i]);
}

/* Exported function documented in libcss/computed.h */
css_error css_transform_value(const css_computed_style *style,
		const css_unit_ctx *unit_ctx, int available,
		const css_transform_entry *function, unsigned int i,
		css_fixed *value)
{
	const css_grid_size *size = &function->argument[i];
	char kind = css__transform_functions[function->type].arguments[i];
	css_unit unit;

	if (kind != 'A' && kind != 'N' && kind != 'S')
		return css_grid_size_px(style, unit_ctx, available, size,
				value);
	if (size->type == CSS_GRID_SIZE_CALC) {
		/* A percentage of 1 is the number that it stands for, if a
		 * pixel is one */
		css_unit_ctx same = *unit_ctx;

		same.device_dpi = F_96;
		return css__calculate(style->calc, &same, 1, size->calc,
				style, &unit, value);
	}
	*value = kind == 'A' ? css_unit_angle2deg(size->unit, size->value) :
			size->value;
	return CSS_OK;
}

/* Documented in transform.h */
void css__transform_text(textbuf *b, const css_computed_style *style,
		lwc_string *list, const css_unit_ctx *unit_ctx)
{
	css_transform_entry entry;
	size_t pos = 0;
	unsigned int i;

	while (css_transform_next(list, &pos, &entry)) {
		if (b->len > 0)
			css__text_str(b, " ");
		css__text_str(b, css__transform_functions[entry.type].name);
		for (i = 0; i < entry.n; i++) {
			const css_grid_size *size = &entry.argument[i];

			css__text_str(b, i == 0 ? "(" : ", ");
			if (size->type == CSS_GRID_SIZE_AUTO)
				css__text_str(b, "none");
			else
				css__grid_size_text(b, style, size, unit_ctx);
		}
		css__text_str(b, ")");
	}
}

/* Documented in transform.h */
void css__transform_origin_text(textbuf *b, const css_computed_style *style,
		lwc_string *origin, const css_unit_ctx *unit_ctx)
{
	css_grid_size size[3];

	css_transform_origin(origin, size);
	css__grid_size_text(b, style, &size[0], unit_ctx);
	css__text_str(b, " ");
	css__grid_size_text(b, style, &size[1], unit_ctx);
	if (size[2].type == CSS_GRID_SIZE_CALC || size[2].value != 0) {
		css__text_str(b, " ");
		css__grid_size_text(b, style, &size[2], unit_ctx);
	}
}
