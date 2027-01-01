/* The reader of the code generator: a complete function, or one of its pieces. */
#include "k4.h"
#include "read.h"

int waiting;
static i16 *labels;		/* the block of each one, or 0 */
#define MAXLABEL (300 * big)

int labelblock(int l)
{
	if (l >= MAXLABEL)
		giveup();
	if (labels[l] == 0)
		labels[l] = newblk();
	return labels[l];
}

static void readentries(void)
{
	int k = dispatch(waiting, 0);

	for (; waiting; waiting--) {
		next();
		pool[k++] = num();
		pool[k++] = labelblock(num());
	}
	in[bl[1].last].x = pool[in[bl[1].last].mo + 2];
}

static void slotof(struct ins *i)
{
	if (i->mk == 's')
		while (nsl <= (int)i->mb)
			newslot();
}

i32 refused(void)
{
	return 0;
}

void readfunction(char *name)
{
	int c, n, b, ended = 0;
	unsigned mark;

	(void)name;
	tables();
	source = 0;
	mark = workmark();
	labels = (i16 *)zeros(MAXLABEL + 1, 2);
	b = newblk();
	if (piece) {
		readentries();
		ended = 1;
	}
	while ((c = next()) != X_END) {
		switch (c) {
		case X_SLOT:
			n = num();
			while (nsl <= n)
				newslot();
			sl[n].size = num();
			c = *ip++;
			sl[n].t = XTYPES[c & 7];
			if (c & X_ALWAYS)
				sl[n].fl |= ALWAYS | TAKEN;
			if (c >= X_INREG) {
				sl[n].fl |= INREG;
				sl[n].size = c / X_INREG;
			}
			continue;
		case X_PIECE:		/* the start of the first piece, or the end of one */
			waiting = num();
			argalways = num();
			if (piece)
				goto end;
			piece = 1;
			nshared = nsl;
			readentries();
			ended = 1;
			continue;
		case X_LINE:
			addline(num());
			continue;
		case X_LABEL:
			n = labelblock(num());
			if (!ended)
				jumpto(b, n);
			bl[b].next = n;
			b = n;
			ended = 0;
			continue;
		}
		if (ended || c == X_BETWEEN) {	/* no way leads to an item behind a jump */
			skip(c);
			continue;
		}
		if (nin >= maxread)
			giveup();
		n = readins(c);
		slotof(&in[n]);
		if (in[n].op == COPY) {
			slotof(&in[in[n].a]);
			addlast(b, (int)in[n].a);
		}
		addlast(b, n);
		if (isvalue(n) && (int)in[n].d > nval)
			nval = in[n].d;
		if (in[n].op >= BR)
			ended = 1;
	}
end:
	srcline = 0;
	workfree(mark);
	lengths();
}

void toolarge(char *name, int first)
{
	(void)name;
	(void)first;
	copyfunction();
}
