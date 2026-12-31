/* The writer of the files between the passes. */
#include "irfile.h"

FILE *xout;
char xcodes[] = {4, 0, 2, 0, 3, 0, 0, 0, 0, 0, 1, 7, 0, 0, 0, 0, 0, 0, 0, 5, 6, 0};	/* from the letters b to w to XTYPES */

void putop(int c)
{
	putc(c, xout);
}

/* -16 to 207: one byte; up to 4095: two; or 240 and the number. */
void putnum(int n)
{
	n = (i16)n;
	if (n >= -16 && n < 208) {
		putop(n + 16);
		return;
	}
	if (n >= 0 && n < 4096)
		putop(224 | n >> 8);
	else {
		putop(240);
		putop(n >> 8 & 0377);
	}
	putop(n & 0377);
}

void putnums(int a, int b)
{
	putnum(a);
	putnum(b);
}

void putname(char *s)
{
	do
		putop(*s);
	while (*s++);
}

void putaddress(int kind, char *name, int n, int off, int index)
{
	int c = kind == 's' ? X_S : kind == 'p' ? X_P : kind == 'g' ? X_G : X_V;

	if (off)
		c |= X_OFFSET;
	if (index)
		c |= X_INDEX;
	if (kind == 'g') {
		putop(c);
		putname(name);
	} else if (n >= 0 && n < 15)
		putop(n << 4 | c);
	else {
		putop(0360 | c);
		putnum(n);
	}
	if (off)
		putnum(off);
	if (index)
		putnum(index);
}
