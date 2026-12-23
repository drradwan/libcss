/*
 * This file is part of LibCSS
 * Licensed under the MIT License,
 *		  http://www.opensource.org/licenses/mit-license.php
 */

/** \file mask-image is selected as background-image is */

#include "select/propset.h"
#include "select/propget.h"

#define css__cascade_background_image css__cascade_mask_image
#define css__set_background_image_from_hint css__set_mask_image_from_hint
#define css__initial_background_image css__initial_mask_image
#define css__copy_background_image css__copy_mask_image
#define css__compose_background_image css__compose_mask_image
#define get_background_image get_mask_image
#define set_background_image set_mask_image

#include "background_image.c"
