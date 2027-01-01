/* What only the optimizer does to the lists of instructions and to the flow graph. */
#include "k2.h"

/* ---- Room ---- */

int room(int n)
{
	return nin + n < insize;
}

int poolroom(int n)
{
	return npool + n <= MAXPOOL;
}

/* The places of dropped instructions can have new ones. No list can have their numbers any more. */
void recycle(void)
{
	register int n;

	nfree = 0;
	for (n = nin - 1; n > 0; n--)
		if (in[n].op == NOP) {
			in[n].next = nfree;
			nfree = n;
		}
}

/* ---- Lists of instructions ---- */

void before(register int at, register int i)
{
	struct blk *b = &bl[in[at].blk];

	in[i].line = in[at].line;
	in[i].blk = in[at].blk;
	in[i].next = at;
	in[i].prev = in[at].prev;
	if (in[at].prev)
		in[in[at].prev].next = i;
	else
		b->first = i;
	in[at].prev = i;
}

void append(int b, int i)
{
	before(bl[b].last, i);
}

void after(register int at, register int i)
{
	register struct blk *b = &bl[in[at].blk];

	in[i].line = in[at].line;
	in[i].blk = in[at].blk;
	in[i].prev = at;
	in[i].next = in[at].next;
	if (in[at].next)
		in[in[at].next].prev = i;
	else
		b->last = i;
	in[at].next = i;
}

static void unlink_(register int i)
{
	register struct blk *b = &bl[in[i].blk];

	if (in[i].prev)
		in[in[i].prev].next = in[i].next;
	else
		b->first = in[i].next;
	if (in[i].next)
		in[in[i].next].prev = in[i].prev;
	else
		b->last = in[i].prev;
}

void drop(int i)
{
	unlink_(i);
	in[i].op = NOP;
}

void movebefore(int at, int i)
{
	unlink_(i);
	before(at, i);
}

void moveto(int b, int i)
{
	unlink_(i);
	append(b, i);
}

void setsucc(int b, int n, register int to)
{
	register struct ins *i = &in[bl[b].last];

	if (n == 0)
		i->x = to;
	else if (i->op == BR)
		i->mo = to;
	else
		pool[i->mo + 2 * n] = to;
}
