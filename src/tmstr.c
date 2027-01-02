/* A table of texts on the pages of tmpmem.c (tmpmem.h) */
#include <string.h>
#include "tmpmem.h"

int tmstr_init(struct tmstr *t, void *buf, unsigned size, int nframes)
{
	t->end = 0;
	return tmpmem_init(&t->mem, buf, size, nframes);
}

/*
 * Room for len bytes in one page: their place, and their number in *at. All numbers are below 64 KiB, also if an unsigned has
 * more than 16 bits.
 */
static char *room(struct tmstr *t, size_t len, unsigned *at)
{
	unsigned size = 1U << t->mem.shift, n;
	char *p;

	if (len > size)
		return (char *)0;
	n = (unsigned)len;
	*at = t->end;
	if ((*at & (size - 1)) + n > size) {	/* the rest of the page is too small: the text starts the next one */
		if (*at > TMSTR_NONE - size)
			return (char *)0;
		*at = (*at | (size - 1)) + 1;
	}
	if (n > TMSTR_NONE - *at)		/* so TMSTR_NONE is no number */
		return (char *)0;
	p = (char *)tmpmem_get(&t->mem, (unsigned long)(*at >> t->mem.shift), 1);
	if (p == 0)
		return p;
	t->end = *at + n;
	return p + (*at & (size - 1));
}

unsigned tmstr_put(struct tmstr *t, const char *s)
{
	unsigned at;
	char *p = room(t, strlen(s) + 1, &at);

	if (p == 0)
		return TMSTR_NONE;
	strcpy(p, s);
	return at;
}

unsigned tmstr_putn(struct tmstr *t, const void *s, unsigned n)
{
	unsigned at;
	char *p = room(t, n ? n : 1, &at);

	if (p == 0)
		return TMSTR_NONE;
	if (n)
		memcpy(p, s, n);
	else
		*p = 0;		/* its byte: an empty text */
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
