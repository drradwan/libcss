/*
 * This file is part of LibCSS.
 * Licensed under the MIT License,
 *                http://www.opensource.org/licenses/mit-license.php
 */

/* Sums of numbers with different signs, and where they do not fit */

#include <limits.h>
#include <stdio.h>

#include <libcss/fpmath.h>

static int failures;

static void same(const char *what, css_fixed got, css_fixed want)
{
	if (got == want)
		return;
	printf("%s: %d, not %d\n", what, (int) got, (int) want);
	failures++;
}

int main(void)
{
	volatile css_fixed five = INTTOFIX(5), three = INTTOFIX(3);
	volatile css_fixed least = INT_MIN, most = INT_MAX;

	same("5 + 3", FADD(five, three), INTTOFIX(8));
	same("-5 + 3", FADD(-five, three), INTTOFIX(-2));
	same("5 + -3", FADD(five, -three), INTTOFIX(2));
	same("-5 + -3", FADD(-five, -three), INTTOFIX(-8));
	same("5 - 3", FSUB(five, three), INTTOFIX(2));
	same("-5 - 3", FSUB(-five, three), INTTOFIX(-8));
	same("5 - -3", FSUB(five, -three), INTTOFIX(8));
	same("-5 - -3", FSUB(-five, -three), INTTOFIX(-2));
	same("most + 3", FADD(most, three), INT_MAX);
	same("least + -3", FADD(least, -three), INT_MIN);
	same("least - 3", FSUB(least, three), INT_MIN);
	same("most - -3", FSUB(most, -three), INT_MAX);

	printf(failures == 0 ? "PASS\n" : "FAIL\n");
	return failures != 0;
}
