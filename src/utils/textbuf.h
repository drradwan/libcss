/*
 * This file is part of LibCSS.
 * Licensed under the MIT License,
 *                http://www.opensource.org/licenses/mit-license.php
 */

#ifndef css_utils_textbuf_h_
#define css_utils_textbuf_h_

#include <stdbool.h>
#include <stddef.h>

#include <libcss/types.h>
#include <libwapcaplet/libwapcaplet.h>

/** Text that grows; after a failure more does nothing */
typedef struct textbuf {
	char *text;
	size_t len;
	size_t size;
	bool failed;
} textbuf;

void css__text_add(textbuf *b, const char *text, size_t len);
void css__text_str(textbuf *b, const char *text);
void css__text_format(textbuf *b, const char *format, ...);
/** As an identifier, escaped where needed */
void css__text_ident(textbuf *b, const char *text, size_t len);
/** In double quotes */
void css__text_quoted(textbuf *b, lwc_string *str);
/** A number without needless digits */
void css__text_number(textbuf *b, css_fixed n);
void css__text_length(textbuf *b, css_fixed n, css_unit unit);
/** The text for the caller to free, or NULL if it failed or is empty */
char *css__text_done(textbuf *b);
/** The same, but empty text is text */
char *css__text_done_any(textbuf *b);

#endif
