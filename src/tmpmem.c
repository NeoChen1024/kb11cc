/* A table of texts with most of its pages in a file (tmpmem.h) */
#include <stdio.h>
#include <string.h>
#include <fcntl.h>
#include <unistd.h>
#include "port.h"
#include "tmpmem.h"

#define NOPAGE 0177777

void tmstart(struct pool *p, char *room, int pages)
{
	int k;

	p->room = room;
	p->pages = pages;
	p->file = -1;
	p->end = 0;
	p->last = 0;
	for (k = 0; k < pages; k++) {
		p->page[k] = NOPAGE;
		p->order[k] = k;
	}
	p->page[0] = 0;
}

/* The place that is number k in the order becomes the first one. */
static int front(struct pool *p, int k)
{
	int here = p->order[k];

	for (; k > 0; k--)
		p->order[k] = p->order[k - 1];
	p->order[0] = here;
	return here;
}

static void move(struct pool *p, int here, int writes)
{
	char *s = p->room + here * TMPAGE;

	if (lseek(p->file, (off_t)p->page[here] * TMPAGE, 0) < 0
	    || (writes ? write(p->file, s, TMPAGE) : read(p->file, s, TMPAGE)) != TMPAGE)
		tmfail("cannot use the file for a large table");
}

/* Where this page is in the memory. */
static int find(struct pool *p, u16 page)
{
	int k, here;

	for (k = 0; k < p->pages; k++)
		if (p->page[p->order[k]] == page)
			return front(p, k);
	k = p->pages - 1;
	if ((int)p->order[k] == p->last)
		k--;
	here = front(p, k);
	p->page[here] = page;
	move(p, here, 0);
	return here;
}

char *tmget(struct pool *p, u16 n)
{
	if (p->file < 0)
		return p->room + n;
	return p->room + find(p, n / TMPAGE) * TMPAGE + n % TMPAGE;
}

/* The file, with all pages until now. Nobody else needs its name. */
static void start(struct pool *p)
{
	char name[40];
	int k;

	sprintf(name, "/tmp/tm%d", getpid());
	unlink(name);
	p->file = open(name, O_RDWR | O_CREAT | O_EXCL, 0600);
	if (p->file < 0)
		tmfail("cannot make a file for a large table");
	unlink(name);
	fcntl(p->file, F_SETFD, 1);	/* a program that this one starts must not keep it in /tmp */
	for (k = 0; k < p->pages; k++)
		move(p, k, 1);
}

static void newpage(struct pool *p)
{
	u16 page = p->page[p->last] + 1;

	if (page >= 65536L / TMPAGE)
		tmfail("a table has more than 64 KiB");
	if (p->file < 0 && (int)page == p->pages)
		start(p);
	else if (p->file >= 0)
		move(p, p->last, 1);
	p->last = p->file < 0 ? (int)page : front(p, p->pages - 1);
	p->page[p->last] = page;
	p->end = page * TMPAGE;
}

u16 tmput(struct pool *p, char *s)
{
	unsigned n = strlen(s) + 1;
	u16 at;

	if (n > TMPAGE)
		tmfail("a text is too long");
	if ((u16)(p->end - p->page[p->last] * TMPAGE) + n > TMPAGE)
		newpage(p);
	at = p->end;
	strcpy(p->room + p->last * TMPAGE + at % TMPAGE, s);
	p->end += n;
	return at;
}

void tmback(struct pool *p, u16 n)
{
	u16 page = n / TMPAGE;
	int k;

	p->last = p->file < 0 ? (int)page : find(p, page);
	p->end = n;
	for (k = 0; k < p->pages; k++)
		if (p->page[k] != NOPAGE && p->page[k] > page)
			p->page[k] = NOPAGE;
}
