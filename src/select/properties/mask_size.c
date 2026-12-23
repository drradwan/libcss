/*
 * This file is part of LibCSS
 * Licensed under the MIT License,
 *		  http://www.opensource.org/licenses/mit-license.php
 */

/** \file mask-size is selected as background-size is */

#include "select/propset.h"
#include "select/propget.h"

#define css__cascade_background_size css__cascade_mask_size
#define css__set_background_size_from_hint css__set_mask_size_from_hint
#define css__initial_background_size css__initial_mask_size
#define css__copy_background_size css__copy_mask_size
#define css__compose_background_size css__compose_mask_size
#define get_background_size get_mask_size
#define set_background_size set_mask_size

#include "background_size.c"
