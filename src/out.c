/* The output of k2 and k4: one file, with a buffer. stdio needs 3 KiB of text, and these passes have no room for it. */
#include <unistd.h>
#include "irfile.h"

void fatal(char *s);

#define SIZE 512
static char buffer[SIZE], *op = buffer;

void flushout(void)
{
	register int n = op - buffer;

	op = buffer;
	if (write(1, buffer, n) != n)
		fatal("the output is not complete");
}

void putop(int c)
{
	if (op == buffer + SIZE)
		flushout();
	*op++ = c;
}

int linestart(void)		/* nothing is behind the last end of a line */
{
	return op == buffer || op[-1] == '\n';
}

void puttext(register char *s)
{
	while (*s)
		putop(*s++);
}
