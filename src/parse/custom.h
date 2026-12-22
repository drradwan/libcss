/*
 * This file is part of LibCSS.
 * Licensed under the MIT License,
 *                http://www.opensource.org/licenses/mit-license.php
 */

/**
 * \file
 * Custom properties and var() in a rule (CSS Variables 1)
 *
 * What a declaration with var() says is known only for an element, so its
 * tokens are kept in the bytecode of the rule and parsed when a style is
 * selected (select/custom.h). Both have an opcode that is no property's:
 *
 *   CSS_OP_CUSTOM  opv, words that follow, name, token...
 *   CSS_OP_VAR     opv, words that follow, property as in propstrings.h,
 *                  number of longhands, longhand..., token...
 *
 * where opv has the importance, names are numbers of the sheet's strings, and
 * a token is its type and the number of its string.
 */

#ifndef css_css__parse_custom_h_
#define css_css__parse_custom_h_

#include "bytecode/bytecode.h"
#include "parse/language.h"
#include "stylesheet.h"
#include "utils/textbuf.h"

/** Safety limit against pages that mean to use up the stack or the time: how
 * deep brackets in a value with var() are nested, and custom properties refer
 * to others that were not looked at yet */
#define CSS_VAR_MAX_DEPTH 200

#define CSS_OP_CUSTOM 0x3fe
#define CSS_OP_VAR 0x3ff

#define CSS_TOKEN_WORD(type, string) ((css_code_t) (type) | (string) << 5)
#define CSS_WORD_TYPE(word) ((css_token_type) ((word) & 0x1f))
#define CSS_WORD_STRING(word) ((word) >> 5)

/** A var() among tokens */
typedef struct css_var {
	lwc_string *name;
	bool has_fallback;
	uint32_t fallback;	/**< Index of its first token */
	uint32_t end;		/**< Index of the closing bracket */
} css_var;

/** The string of a token, or NULL if it has none */
lwc_string *css__word_string(const css_stylesheet *sheet, css_code_t word);

/** Whether a token begins a var() */
bool css__is_var(const css_stylesheet *sheet, css_code_t word);

/**
 * Read the var() that begins at a token
 *
 * \return false if it is none that is well formed
 */
bool css__read_var(const css_stylesheet *sheet, const css_code_t *words,
		uint32_t n, uint32_t at, css_var *var);

static inline bool css__is_custom_name(const lwc_string *name)
{
	return name != NULL && lwc_string_length(name) > 2 &&
			lwc_string_data(name)[0] == '-' &&
			lwc_string_data(name)[1] == '-';
}

/** Parse the value of a custom property into a rule */
css_error css__parse_custom(css_language *c, lwc_string *name,
		const parserutils_vector *vector, int32_t ctx, css_rule *rule);

/** Whether a value has a var() in it, right or wrong */
bool css__has_var(const parserutils_vector *vector, int32_t ctx);

/** Parse a value with var() for a property into a rule */
css_error css__parse_with_var(css_language *c, int property,
		const parserutils_vector *vector, int32_t ctx, css_rule *rule);

/**
 * Parse a value whose var() were replaced
 *
 * \param from      The sheet the declaration is in
 * \param scratch   Made to be like it, for the strings of the style; to be
 *                  cleared by css__clear_scratch(), also after an error
 * \param style     Updated with the style, destroyed with the scratch
 */
css_error css__parse_replaced(const css_stylesheet *from, uint32_t property,
		const parserutils_vector *vector, css_stylesheet *scratch,
		css_style **style);
void css__clear_scratch(css_stylesheet *scratch);

/**
 * Write a token after others
 *
 * \param before  Type of the one before it, or CSS_TOKEN_EOF for none
 */
void css__text_token(textbuf *b, css_token_type before, css_token_type type,
		lwc_string *string);
void css__text_words(textbuf *b, const css_stylesheet *sheet,
		const css_code_t *words, uint32_t n);

#endif
