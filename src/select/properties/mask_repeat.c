/*
 * This file is part of LibCSS
 * Licensed under the MIT License,
 *		  http://www.opensource.org/licenses/mit-license.php
 */

/** \file mask-repeat is selected as background-repeat is */

#include "select/propset.h"
#include "select/propget.h"

#define css__cascade_background_repeat css__cascade_mask_repeat
#define css__set_background_repeat_from_hint css__set_mask_repeat_from_hint
#define css__initial_background_repeat css__initial_mask_repeat
#define css__copy_background_repeat css__copy_mask_repeat
#define css__compose_background_repeat css__compose_mask_repeat
#define get_background_repeat get_mask_repeat
#define set_background_repeat set_mask_repeat

#include "background_repeat.c"
