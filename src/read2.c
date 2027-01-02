/* The reader of the optimizer: it reads the items of a small function in the place of its call, and large functions in pieces. */
#include <setjmp.h>
#include "k2.h"
#include "read.h"
#include "tmpmem.h"

extern jmp_buf start;		/* ir.c */

int small_;
#define MAXOBJECT 32		/* a function with a larger one stays: in a recursive caller, each call would need this room */
int spent;
#define MAXLABEL (300 * big)
#define MAXVARS 256
#define MAXVALUE (900 * big)	/* the numbers of the front end; not all of them have an instruction */

struct context *cur;

/* ---- Pieces ---- */

int inreg[NREG];
int places, cut, vbase, naming, rootlabels;
u8 *lab;
struct tmpmem *marks;
u8 reading;
struct slotinfo *info;
#define MARKS (MARKPAGE / (int)sizeof(struct mark))	/* in a page of `marks` */
static struct mark *page;	/* the last one, which stays in its frame: only markof() uses `marks` */
static int pageno, written;

/* The frames are in the work area. struct tmpmem is not: its size is another one on this computer than on the PDP-11. */
void startmarks(char *room)
{
	static struct tmpmem table_;

	marks = &table_;
	tmpmem_init(marks, room, MARKPAGE, MARKFRAMES);
	pageno = -1;
}

struct mark *markof(int l, int changes)
{
	if (l / MARKS != pageno || changes && !written) {
		pageno = l / MARKS;
		written = changes;
		if ((page = (struct mark *)tmpmem_get(marks, (unsigned long)pageno, changes)) == 0) {
			pageno = -1;
			giveup();
		}
	}
	return page + l % MARKS;
}

/* A piece is read again: no block of a mark is that of this reading. */
void nextreading(void)
{
	int l;

	if (marks && ++reading == 0) {
		for (l = 0; l < places; l++)
			markof(l, 1)->reading = 0;
		reading = 1;
	}
}
static int outs;		/* the blocks that leave the piece, at the end of the text */

static int leaving(int place)	/* a new one of them */
{
	int b = newblk(), n = newins(JX, 0);

	in[n].x = place;
	addlast(b, n);
	bl[b].next = outs;
	outs = b;
	return b;
}

int labelblock(register int l)
{
	register struct mark *m;
	int b;

	if (l >= (piece ? places : MAXLABEL))
		giveup();
	if (marks && piece && cur->body == 0) {
		m = markof(l, 0);
		if (m->reading != reading) {
			b = (m->lab & ~ENTRY) != piece ? leaving(l) : newblk();
			m = markof(l, 1);	/* now for a write */
			m->reading = reading;
			m->block = b;
		}
		return m->block;
	}
	if (cur->labels[l] == 0)
		cur->labels[l] = piece && cur->body == 0 && (lab[l] & ~ENTRY) != piece ? leaving(l) : newblk();
	if (l > cur->nlabels)
		cur->nlabels = l;
	return cur->labels[l];
}

/*
 * A variable that is in a register in all pieces is a normal variable in each one. It gets its value from the register at
 * each entry, and gives it back at each place that leaves the piece, if the piece changes it.
 */
static int changed;		/* bits for the variables of inreg[] that the piece changes */

static void access_(register int b, int op, int t, int kind, int s, int o, int v)
{
	register int n = newins(op, t);

	in[n].mk = kind;
	in[n].mb = s;
	in[n].mo = o;
	in[n].a = v;
	if (op == STORE)
		in[n].k = 1;		/* the value has the type already */
	if (bl[b].last)
		append(b, n);
	else
		addlast(b, n);
}

static int fromregisters(int to, int start)
{
	register int b = newblk(), k, v;
	int t, s;

	jumpto(b, to);
	for (k = 0; k < NREG; k++)
		if ((v = inreg[k]) != 0 && (s = cur->slots[v]) != 0) {
			t = info[v].t;
			if (start && v >= ARGINFO)
				access_(b, LOAD, t, 'p', 0, 2 * (v - ARGINFO), 0);
			else
				access_(b, LOAD, 'w', 's', (int)info[v].map, 0, 0);
			access_(b, STORE, t, 's', s, 0, nin - 1);
		}
	bl[b].next = bl[1].next;
	bl[1].next = b;
	return b;
}

static void toregisters(void)
{
	register int b, k, v;

	for (b = outs; b; b = bl[b].next)
		for (k = 0; k < NREG; k++)
			if (changed >> k & 1) {
				v = inreg[k];
				access_(b, LOAD, (int)info[v].t, 's', (int)cur->slots[v], 0, 0);
				access_(b, STORE, 'w', 's', (int)info[v].map, 0, nin - 1);
			}
}

/* The block of label l in `marks`, if another piece jumps to it and this reading has it; or 0 */
static int entry(int l)
{
	register struct mark *m = markof(l, 0);

	return m->lab == (piece | ENTRY) && m->reading == reading ? m->block : 0;
}

/* The optimizer: all labels of the piece to which another one jumps. `first` is the block at its start. */
static void enterlabels(int first)
{
	register int l, k, any = 0;
	int n = 0, b;

	for (k = 0; k < NREG; k++)
		any |= inreg[k] && cur->slots[inreg[k]];
	if (marks) {
		for (l = 1; l < places; l++)
			n += entry(l) != 0;
		/* the first block of the text is that of the first entry */
		k = dispatch(n, 0);
		for (l = 1; l < places; l++)
			if ((b = entry(l)) != 0) {
				pool[k++] = l;
				pool[k++] = any ? fromregisters(b, 0) : b;
			}
	} else {
		for (l = 1; l < places; l++)
			n += lab[l] == (piece | ENTRY) && cur->labels[l];
		k = dispatch(n, 0);
		for (l = 1; l < places; l++)
			if (lab[l] == (piece | ENTRY) && cur->labels[l]) {
				pool[k++] = l;
				pool[k++] = any ? fromregisters(cur->labels[l], 0) : cur->labels[l];
			}
	}
	in[bl[1].last].x = any ? fromregisters(first, piece == 1) : first;
}

struct context *newcontext(int nvalues, int nslots, int nlabels)
{
	struct context *c = (struct context *)alloc((int)sizeof(struct context));
	char *q;
	int n;

	c->up = cur;
	n = (nlabels + 1) * 2 + (nslots + 1) * (int)sizeof(small);
	q = cur ? alloc(n) : zeros(n, 1);
	c->labels = (i16 *)q;
	c->slots = (small *)(q + (nlabels + 1) * 2);
	n = (nvalues + 1) * 2;
	c->values = (u16 *)(cur ? alloc(n) : work_(n, 1));
	c->values[0] = 0;
	return c;
}

/* ---- A function ---- */

static u16 *valueof(register u16 *v)
{
	if (*v)
		*v = cur->values[*v];
	return v;
}

static void slotof(register struct ins *i)
{
	register int n;

	if (i->mk != 's')
		return;
	if ((int)i->mb >= MAXVARS)
		giveup();
	if (cur->slots[i->mb] == 0) {
		if (piece && cur->body == 0 && info[i->mb].map && !(info[i->mb].fl & INREG))
			cur->slots[i->mb] = info[i->mb].map;
		else {
			cur->slots[i->mb] = n = newslot();
			if (piece && cur->body == 0) {
				sl[n].size = naming ? (int)i->mb : info[i->mb].fl & INREG ? 2 : info[i->mb].size;
				sl[n].t = info[i->mb].t;
			}
		}
	}
	if ((int)i->mb > cur->nslots)
		cur->nslots = i->mb;
	i->mb = cur->slots[i->mb];
}

/* The numbers of the values of a piece start at 1. */
static void rebase(int n)
{
	register struct ins *i = &in[n];

	if (i->d)
		i->d -= vbase;
	if (i->a && i->op != COPY)
		i->a -= vbase;
	if (i->b)
		i->b -= vbase;
	if (i->mk == 'v')
		i->mb -= vbase;
}

static u16 carried;		/* the line at the end of the last piece */
static int callvalue[5], ncalls;	/* the value of each call that is a function in its place */

void readfunction(char *name)
{
	register int n, b;
	int c, k, d, ended = 0;
	unsigned mark;
	u8 *from;
	register struct ins *x;

	tables();
	source = 0;
	ncalls = 0;
	cur = 0;
	mark = workmark();
	cur = newcontext(MAXVALUE, MAXVARS - 1, piece ? rootlabels : MAXLABEL);
	spent = 0;
	openbody();
	b = newblk();
	if (piece) {
		if (piece > 1 && linelist)
			addline((int)carried);
		small_ = outs = changed = 0;
		b = bl[1].next = newblk();
		for (n = 0; piece == 1 && n < NREG; n++)
			if (inreg[n] >= ARGINFO) {
				/* the first piece brings the argument to its register */
				struct ins i;

				i.mk = 's';
				i.mb = inreg[n];
				slotof(&i);
				changed |= 1 << n;
			}
	}
	for (;;) {
		c = next();
		from = ip - 1;
		if (cur->body == 0)
			items++;
		if (c == X_LINE) {
			/* a function in the place of its call has the line of the call */
			addline(num());
			continue;
		}
		if (c == X_BETWEEN) {
			skip(c);
			if (piece && items == cut)
				break;
			continue;
		}
		if (c == X_END) {
			if (cur->body == 0)
				break;
			/* back behind the call */
			if (!ended)
				jumpto(b, cur->end);
			n = cur->end;
			k = cur->result;
			d = cur->t;
			bl[b].next = n;
			b = n;
			ended = 0;
			ip = cur->rest;
			cur = cur->up;
			source = cur->body != 0;
			if (k) {
				n = newins(LOAD, d);
				x = &in[n];
				x->mk = 's';
				x->mb = k;
				addlast(b, n);
				cur->values[callvalue[--ncalls]] = n;
			} else
				ncalls--;
			continue;
		}
		if (c == X_SLOT) {
			struct ins i;

			i.mb = num();
			k = num();
			c = *ip++;
			if (piece && cur->body == 0)
				continue;	/* info[] has it */
			i.mk = 's';
			slotof(&i);
			sl[i.mb].size = k;
			sl[i.mb].t = XTYPES[c & 7];
			if (k > MAXOBJECT)
				small_ = 0;
			if (small_ && cur->body == 0)
				keepitem(from, 0, name);
			continue;
		}
		if (c == X_LABEL) {
			n = labelblock(num());
			if (small_ && cur->body == 0)
				keepitem(from, 0, name);
			if (!ended)
				jumpto(b, n);
			bl[b].next = n;
			b = n;
			ended = 0;
			continue;
		}
		if (ended) {	/* no way leads to this item */
			skip(c);
			continue;
		}
		if (nin >= maxread)
			longjmp(start, spent ? 1 : 2);	/* 2: also without the functions in it */
		n = readins(c);
		x = &in[n];
		if (small_ && cur->body == 0)
			keepitem(from, n, name);
		if (piece && cur->body == 0) {
			rebase(n);
			if (x->op == COPY)
				rebase((int)x->a);
			if (x->mk == 'p' && (x->op == LOAD || x->op == STORE) && x->mo < 2 * ARGWORDS && info[ARGINFO + x->mo / 2].fl & INREG) {
				x->mk = 's';
				x->mb = ARGINFO + x->mo / 2;
				x->mo = 0;
			}
			if (x->op == STORE && x->mk == 's' && info[x->mb].fl & INREG)
				changed |= 1 << (inreg[1] == (int)x->mb);
		}
		slotof(x);
		if (x->op == COPY) {
			k = x->a;
			slotof(&in[k]);
			if (in[k].mk == 'v')
				valueof(&in[k].mb);
			addlast(b, k);
		}
		d = isvalue(n) ? x->d : 0;
		if (d > nval && cur->body == 0)
			nval = d;
		if (d >= MAXVALUE)
			giveup();
		if (d > cur->nvalues)
			cur->nvalues = d;
		if (x->op != COPY)
			valueof(&x->a);
		valueof(&x->b);
		if (x->mk == 'v')
			valueof(&x->mb);
		if (cur->body && x->op == RET) {
			if (x->t != 'v' && cur->result) {
				x->op = STORE;
				x->mk = 's';
				x->mb = cur->result;
				addlast(b, n);
			}
			jumpto(b, cur->end);
			ended = 1;
			continue;
		}
		addlast(b, n);
		if (cur->body && x->mk == 'p')
			n = argument(b, n);
		if (d)
			cur->values[d] = n;
		x = &in[n];
		if (x->op >= BR)
			ended = 1;
		if (x->op == CALL && ncalls < 5) {
			callvalue[ncalls] = d;
			if (entercall(n))
				ncalls++;
		}
	}
	if (piece) {
		if (!ended)
			jumpto(b, leaving(places + piece + 1));
		bl[b].next = outs;
		toregisters();
		enterlabels(2);
	} else if (small_)
		closebody(name);
	cur = 0;
	if (linelist)
		carried = linelist[srcline];
	srcline = 0;
	workfree(mark);
	lengths();
}

/* The function name again, if it was too large: `first` without the functions in it, then in pieces, or it stays as it is. */
void toolarge(register char *name, int first)
{
	refuse(0);
	if (first) {
		inlining = 2;
		skip(next());	/* its name */
		readfunction(name);
		function(name);
	} else if (whole || !pieces(name)) {
		refuse(1);
		copyfunction();
	}
	inlining = 1;
}
