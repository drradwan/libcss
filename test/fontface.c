#include <stdbool.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include <libcss/libcss.h>

#include "utils/utils.h"

#include "testutils.h"

typedef struct line_ctx {
	size_t buflen;
	size_t bufused;
	uint8_t *buf;

	size_t explen;
	char exp[2048];

	bool indata;
	bool inexp;
} line_ctx;

static bool handle_line(const char *data, size_t datalen, void *pw);
static void run_test(const uint8_t *data, size_t len,
		char *exp, size_t explen);
static css_error resolve_url(void *pw,
		const char *base, lwc_string *rel, lwc_string **abs);
static void dump_faces(css_stylesheet *sheet, char **ptr);
static void select_faces(css_stylesheet *sheet);

static css_unit_ctx unit_ctx = {
	.font_size_default = 16 * (1 << CSS_RADIX_POINT),
	.device_dpi = 96 * (1 << CSS_RADIX_POINT),
};

int main(int argc, char **argv)
{
	line_ctx ctx;

	if (argc != 2) {
		printf("Usage: %s <filename>\n", argv[0]);
		return 1;
	}

	ctx.buflen = css__parse_filesize(argv[1]);
	if (ctx.buflen == 0)
		return 1;

	ctx.buf = malloc(ctx.buflen);
	if (ctx.buf == NULL) {
		printf("Failed allocating %u bytes\n",
				(unsigned int) ctx.buflen);
		return 1;
	}

	ctx.buf[0] = '\0';
	ctx.bufused = 0;
	ctx.explen = 0;
	ctx.exp[0] = '\0';
	ctx.indata = false;
	ctx.inexp = false;

	assert(css__parse_testfile(argv[1], handle_line, &ctx) == true);

	/* and run final test */
	if (ctx.bufused > 0)
		run_test(ctx.buf, ctx.bufused - 1, ctx.exp, ctx.explen);

	free(ctx.buf);

	printf("PASS\n");

	return 0;
}

bool handle_line(const char *data, size_t datalen, void *pw)
{
	line_ctx *ctx = (line_ctx *) pw;

	if (data[0] == '#') {
		if (ctx->inexp) {
			/* This marks end of testcase, so run it */

			run_test(ctx->buf, ctx->bufused - 1,
					ctx->exp, ctx->explen);

			ctx->buf[0] = '\0';
			ctx->bufused = 0;
			ctx->exp[0] = '\0';
			ctx->explen = 0;
		}

		if (ctx->indata && strncasecmp(data + 1, "expected", 8) == 0) {
			ctx->indata = false;
			ctx->inexp = true;
		} else if (!ctx->indata && strncasecmp(data + 1, "data", 4) == 0) {
			ctx->indata = true;
			ctx->inexp = false;
		} else {
			ctx->indata = false;
			ctx->inexp = false;
		}

		return true;
	}

	if (ctx->indata) {
		memcpy(ctx->buf + ctx->bufused, data, datalen);
		ctx->bufused += datalen;
	} else if (ctx->inexp) {
		memcpy(ctx->exp + ctx->explen, data, datalen);
		ctx->explen += datalen;
		ctx->exp[ctx->explen] = '\0';
	}

	return true;
}

void run_test(const uint8_t *data, size_t len,
		char *exp, size_t explen)
{
	css_stylesheet_params params;
	css_stylesheet *sheet;
	css_error error;
	char *buf = malloc(8192);
	char *ptr;

	assert(buf != NULL);

	/* Neither side keeps its trailing newline */
	while (explen > 0 && exp[explen - 1] == '\n')
		exp[--explen] = '\0';

	params.params_version = CSS_STYLESHEET_PARAMS_VERSION_1;
	params.level = CSS_LEVEL_DEFAULT;
	params.charset = "UTF-8";
	params.url = "http://example.com/test.css";
	params.title = NULL;
	params.allow_quirks = false;
	params.inline_style = false;
	params.resolve = resolve_url;
	params.resolve_pw = NULL;
	params.import = NULL;
	params.import_pw = NULL;
	params.color = NULL;
	params.color_pw = NULL;
	params.font = NULL;
	params.font_pw = NULL;

	error = css_stylesheet_create(&params, &sheet);
	assert(error == CSS_OK);

	error = css_stylesheet_append_data(sheet, data, len);
	assert(error == CSS_OK || error == CSS_NEEDDATA);

	error = css_stylesheet_data_done(sheet);
	assert(error == CSS_OK || error == CSS_IMPORTS_PENDING);

	ptr = buf;
	dump_faces(sheet, &ptr);
	*ptr = '\0';

	/* Get rid of the dump's trailing newline */
	if (ptr != buf && ptr[-1] == '\n')
		ptr[-1] = '\0';

	if (strcmp(buf, exp) != 0) {
		printf("Expected:\n%s\nGot:\n%s\n", exp, buf);
		assert(0 && "Result doesn't match expected");
	}

	/* Looking the faces up by family name through the selection
	 * engine must find the same faces, and must cope with rules
	 * that have no face at all. */
	select_faces(sheet);

	css_stylesheet_destroy(sheet);
	free(buf);
}

css_error resolve_url(void *pw,
		const char *base, lwc_string *rel, lwc_string **abs)
{
	UNUSED(pw);
	UNUSED(base);

	/* Return the reference unchanged, so the expected output
	 * shows what the stylesheet said */
	*abs = lwc_string_ref(rel);

	return CSS_OK;
}

void dump_faces(css_stylesheet *sheet, char **ptr)
{
	uint32_t n_faces, i, n_srcs, j;
	const css_font_face *face = NULL;
	const css_font_face_src *src;
	lwc_string *string;
	css_error error;

	error = css_stylesheet_count_font_faces(sheet, &n_faces);
	assert(error == CSS_OK);

	*ptr += sprintf(*ptr, "%u\n", (unsigned int) n_faces);

	for (i = 0; i < n_faces; i++) {
		error = css_stylesheet_get_font_face(sheet, i, &face);
		assert(error == CSS_OK && face != NULL);

		error = css_font_face_get_font_family(face, &string);
		assert(error == CSS_OK && string != NULL);
		*ptr += sprintf(*ptr, "%*s", (int) lwc_string_length(string),
				lwc_string_data(string));

		*ptr += sprintf(*ptr, "|%u|%u\n",
				css_font_face_font_style(face),
				css_font_face_font_weight(face));

		error = css_font_face_count_srcs(face, &n_srcs);
		assert(error == CSS_OK);

		for (j = 0; j < n_srcs; j++) {
			error = css_font_face_get_src(face, j, &src);
			assert(error == CSS_OK);

			error = css_font_face_src_get_location(src, &string);
			assert(error == CSS_OK);

			*ptr += sprintf(*ptr, " %u|%u|%*s\n",
					css_font_face_src_location_type(src),
					css_font_face_src_format(src),
					(int) lwc_string_length(string),
					lwc_string_data(string));
		}
	}

	/* Past the end there is nothing */
	face = NULL;
	error = css_stylesheet_get_font_face(sheet, n_faces, &face);
	assert(error != CSS_OK && face == NULL);
}

void select_faces(css_stylesheet *sheet)
{
	static const css_media media = { CSS_MEDIA_SCREEN };
	css_select_ctx *select;
	css_select_font_faces_results *results;
	const css_font_face *face;
	lwc_string *family;
	lwc_string *absent;
	uint32_t n_faces, i, expected = 0;
	css_error error;

	assert(css_select_ctx_create(&select) == CSS_OK);

	error = css_select_ctx_append_sheet(select, sheet,
			CSS_ORIGIN_AUTHOR, "screen");
	assert(error == CSS_OK);

	assert(css_stylesheet_count_font_faces(sheet, &n_faces) == CSS_OK);

	if (n_faces > 0) {
		assert(css_stylesheet_get_font_face(sheet, 0, &face) == CSS_OK);
		assert(css_font_face_get_font_family(face, &family) == CSS_OK);

		/* Count the enumerated faces with the first face's family */
		for (i = 0; i < n_faces; i++) {
			lwc_string *this_family;
			bool match;

			assert(css_stylesheet_get_font_face(sheet, i, &face) == CSS_OK);
			assert(css_font_face_get_font_family(face, &this_family) == CSS_OK);
			assert(lwc_string_isequal(this_family, family, &match) == lwc_error_ok);
			if (match)
				expected++;
		}

		results = NULL;
		error = css_select_font_faces(select, &media, &unit_ctx,
				family, &results);
		assert(error == CSS_OK && results != NULL);
		assert(results->n_font_faces == expected);

		assert(css_select_font_faces_results_destroy(results) == CSS_OK);
	}

	/* A family the sheet does not define finds nothing, whichever
	 * kind of broken rule the sheet holds */
	assert(lwc_intern_string("AbsentFamily", 12, &absent) == lwc_error_ok);

	results = NULL;
	error = css_select_font_faces(select, &media, &unit_ctx,
			absent, &results);
	assert(error == CSS_OK);
	assert(results == NULL || results->n_font_faces == 0);

	if (results != NULL)
		assert(css_select_font_faces_results_destroy(results) == CSS_OK);

	lwc_string_unref(absent);

	assert(css_select_ctx_destroy(select) == CSS_OK);
}
