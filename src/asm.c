/* For both code generators: names in the assembler, and the counters of -p. */
#include "ir.h"

/* The name in the assembler: _name, or LD5 for .5 */
char *symbol(char *s, int n)
{
	char *r = alloc(n + 3);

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
