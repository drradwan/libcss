/*
 * This file is part of LibCSS
 * Licensed under the MIT License,
 *		  http://www.opensource.org/licenses/mit-license.php
 */

/** \file mask-position is selected as background-position is */

#include "select/propset.h"
#include "select/propget.h"

#define css__cascade_background_position css__cascade_mask_position
#define css__set_background_position_from_hint css__set_mask_position_from_hint
#define css__initial_background_position css__initial_mask_position
#define css__copy_background_position css__copy_mask_position
#define css__compose_background_position css__compose_mask_position
#define get_background_position get_mask_position
#define set_background_position set_mask_position

#include "background_position.c"
