/* The memory for one function, and messages. */
#include <unistd.h>
#include "ir.h"

int profile;

void fatal(char *s)
{
	/* printf() needs 3 KiB of text, and the optimizer has no other use for it */
	write(2, pass, (int)strlen(pass));
	write(2, ": ", 2);
	write(2, s, (int)strlen(s));
	write(2, "\n", 1);
	exit(1);
}

char *table(int n, int size)
{
	register char *q = malloc((unsigned)n * size);

	if (q == 0)
		fatal("no memory");
	memset(q, 0, n * size);
	return q;
}

#define CHUNK 500
#define ALIGN 8			/* of a pointer on each computer */
struct chunk {
	struct chunk *next;
	int used, size;
};
#define HEAD 16
static struct chunk *chunks;

char *alloc(register int n)
{
	register struct chunk *k = chunks;
	register char *q;
	int want;

	n = (n + ALIGN - 1) & ~(ALIGN - 1);
	if (k == 0 || k->used + n > k->size) {
		want = n > CHUNK ? n : CHUNK;
		k = (struct chunk *)malloc((unsigned)(want + HEAD));
		if (k == 0)
			fatal("no memory");
		k->next = chunks;
		k->used = 0;
		k->size = want;
		chunks = k;
	}
	q = (char *)k + HEAD + k->used;
	k->used += n;
	memset(q, 0, n);
	return q;
}

/* The oldest chunk stays: a pass that works on one line at a time then needs no more calls of malloc(). */
void release(void)
{
	register struct chunk *k;

	while ((k = chunks) != 0 && k->next) {
		chunks = k->next;
		free((char *)k);
	}
	if (k)
		k->used = 0;
}
