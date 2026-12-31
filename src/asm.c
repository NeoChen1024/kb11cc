/* For both code generators: names in the assembler, and the counters of -p. */
#include "ir.h"

/* The name in the assembler: _name, or LD5 for .5 */
char *symbol(char *s, int n)
{
	char *r = alloc(n + 3);

	n -= PLAINNAME(s) - s;
	s = PLAINNAME(s);
	if (*s == '.') {
		strcpy(r, "LD");
		strncat(r, s + 1, n - 1);
	} else {
		strcpy(r, "_");
		strncat(r, s, n);
	}
	return r;
}

/* With -p, a function first counts its calls. mcount is a part of the C library. */
void countcalls(char *name)
{
	if (profile)
		printf(".data\n1:%s+1\n.text\nmov\t$1b,r0\njsr\tpc,mcount\n", symbol(name, (int)strlen(name)));
}

/*
 * The frame of csv, for a function with arguments in registers: csv changes r1. cret is its end too. As csv, it leaves a word on
 * the stack for the first argument of a call.
 */
void ownframe(void)
{
	printf("mov\tr5,-(sp)\nmov\tsp,r5\nmov\t__ovno,-(sp)\nmov\tr4,-(sp)\nmov\tr3,-(sp)\nmov\tr2,-(sp)\ntst\t-(sp)\n");
}
