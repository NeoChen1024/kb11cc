/* A table of texts on the pages of tmpmem.c (tmpmem.h) */
#include <string.h>
#include "tmpmem.h"

int tmstr_init(struct tmstr *t, void *buf, unsigned size, int nframes)
{
	t->end = 0;
	return tmpmem_init(&t->mem, buf, size, nframes);
}

/* All numbers are below 64 KiB, also if an unsigned has more than 16 bits. */
unsigned tmstr_put(struct tmstr *t, const char *s)
{
	size_t len = strlen(s);
	unsigned at = t->end, size = 1U << t->mem.shift, n;
	char *p;

	if (len >= size)
		return TMSTR_NONE;
	n = (unsigned)len + 1;
	if ((at & (size - 1)) + n > size) {	/* the rest of the page is too small: the text starts the next one */
		if (at > TMSTR_NONE - size)
			return TMSTR_NONE;
		at = (at | (size - 1)) + 1;
	}
	if (n > TMSTR_NONE - at)		/* so TMSTR_NONE is no number */
		return TMSTR_NONE;
	p = (char *)tmpmem_get(&t->mem, (unsigned long)(at >> t->mem.shift), 1);
	if (p == 0)
		return TMSTR_NONE;
	strcpy(p + (at & (size - 1)), s);
	t->end = at + n;
	return at;
}

char *tmstr_get(struct tmstr *t, unsigned n)
{
	register struct tmpmem *tm = &t->mem;
	unsigned page = n >> tm->shift;
	char *p;

	/*
	 * The usual case of kld: without a file, the texts are one after the other from the start of the frames. So only the use of
	 * the frame is new, and this notes it as tmpmem_get does, without the cost of a call.
	 */
	if (tm->fd < 0 && page < (unsigned)tm->nframes && tm->page[page] == page && tm->clock < TMPMEM_CLOCKS - 1 && !tm->err) {
		tm->used[page] = ++tm->clock;
		tm->last = (int)page;
		return (char *)tm->frames + n;
	}
	p = (char *)tmpmem_get(tm, (unsigned long)page, 0);
	return p ? p + (n & ((1U << tm->shift) - 1)) : p;
}

/* A page with an earlier text stays. */
void tmstr_back(struct tmstr *t, unsigned n)
{
	t->end = n;
	tmpmem_discard(&t->mem, (unsigned long)((n >> t->mem.shift) + ((n & ((1U << t->mem.shift) - 1)) != 0)));
}
