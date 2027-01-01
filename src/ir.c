/* Reading a function into the memory, and its flow graph. */
#include <setjmp.h>
#include "ir.h"

struct ins *in;
struct blk *bl;
struct slot *sl;
u16 *rpo;
i16 *pool;
u16 *preds;
i16 (*dcon)[4];
char **syms;
int nin, nbl, nsl, npool, nsyms, nrpo, ndcon, nval;
/*
 * What fits into the 64 KiB of a PDP-11. The compiler on another computer has the same limits, so that its output is the
 * same. With the option -big they are BIG times larger.
 */
int big = 1;
int inlining;		/* only in the optimizer, 1: small functions replace their calls, 2: not in this function */
int maxin = 800, maxbl = 260;
int maxread = 640;		/* instructions in the input; the rest of the table is for the passes */
int ownabi, isglobal, cutting, whole, inmemory, tight, noinline;
int maxpool = 1800;		/* k4 has no PHI and needs less */
int maxslot = 150;
#define MAXSYM (200 * big)
#define MAXPRED (500 * big)
#define MAXD (60 * big)
static struct ins nothing;
u16 *stack, *at;		/* two numbers for each block, for one function at a time */
jmp_buf start;
int piece, nshared = 1;
int insize;		/* the places in in[] */
unsigned worked_;
int nfree;		/* a list of places for instructions that are free again */

/* The function is too large: filter() copies it as it is. */
void giveup(void)
{
	longjmp(start, 1);
}

/*
 * One large piece of memory for tables that only a part of a pass needs. malloc() of 2.11BSD would leave holes between them
 * and the tables that stay.
 */
unsigned worksize;
static unsigned worked;
static char *area;

char *work_(int n, int size)
{
	register unsigned need = ((unsigned)n * size + 7) & ~7;
	register char *q;

	if (area == 0)
		area = table((int)worksize, 1);
	if (worked + need > worksize)
		giveup();
	q = area + worked;
	worked += need;
	return q;
}

char *zeros(int n, int size)
{
	register char *q = work_(n, size);

	memset(q, 0, n * size);
	return q;
}

unsigned workmark(void)
{
	return worked;
}

void workfree(unsigned mark)	/* all that is newer than the mark */
{
	worked = mark;
}

void options(register int argc, register char **argv)
{
	for (; argc > 1; argc--)
		if (strcmp(argv[argc - 1], "-big") == 0)
			big = BIG;
		else if (strcmp(argv[argc - 1], "-p") == 0)
			profile = 1;
		else if (strcmp(argv[argc - 1], "-whole") == 0)
			whole = 1;
		else if (strcmp(argv[argc - 1], "-cut") == 0)
			cutting = 1;
		else if (strcmp(argv[argc - 1], "-mem") == 0)
			inmemory = 1;
		else if (strcmp(argv[argc - 1], "-ninl") == 0)
			noinline = 1;
		else if (strcmp(argv[argc - 1], "-lto") == 0)
			ownabi = 2;
		else if (strcmp(argv[argc - 1], "-size") == 0)
			tight = 1;
		else
			ownabi = 1;	/* -priv */
	maxin *= big;
	maxread *= big;
	maxbl *= big;
	maxslot *= big;
	worksize *= big == 1 ? 1 : big * 4;	/* some tables grow with the square */
}

/*
 * The lines of a function, for -g. An instruction has room for the place of its line in this list. So all other tables, and the
 * text, are the same as without -g. A function with more lines has the last one of the list for the rest.
 */
#define MAXLINES 255
u16 *linelist;
int srcline;
static int nlines;

void tables(void)
{
	if (bl == 0) {
		bl = (struct blk *)table(maxbl, (int)sizeof(struct blk));
		sl = (struct slot *)table(maxslot, (int)sizeof(struct slot));
		rpo = (u16 *)table(maxbl + 1, (int)sizeof(u16));
		pool = (i16 *)table(MAXPOOL, (int)sizeof(i16));
		preds = (u16 *)table(MAXPRED, (int)sizeof(u16));
		dcon = (i16 (*)[4])table(MAXD, 8);
		syms = (char **)table(MAXSYM, (int)sizeof(char *));
		stack = (u16 *)table(maxbl, (int)sizeof(u16));
		at = (u16 *)table(maxbl, (int)sizeof(u16));
	}
	workfree(worked_);
	insize = piece && inlining ? 640 * big : maxin;		/* the tables of all pieces need some of the memory */
	in = (struct ins *)work_(insize, (int)sizeof(struct ins));
	in[0] = nothing;
	nin = nbl = npool = nsyms = ndcon = 1;
	nsl = nshared;
	nval = 0;
	nfree = 0;
	srcline = nlines = 0;
	if (linelist)
		linelist[1] = 0;
}

/* A new instruction that is in no block. */
int newins(int op, int t)
{
	register int n = nfree;

	if (n)
		nfree = in[n].next;
	else if (nin >= insize)
		giveup();
	else
		n = nin++;
	in[n] = nothing;
	in[n].op = op;
	in[n].t = t;
	in[n].line = srcline;
	return n;
}

void addline(int n)
{
	if (linelist == 0)
		linelist = (u16 *)table(MAXLINES + 1, 2);
	if (nlines < MAXLINES)
		linelist[++nlines] = n;
	srcline = nlines;
}

int newblk(void)
{
	if (nbl >= maxbl)
		giveup();
	memset((char *)&bl[nbl], 0, sizeof(struct blk));
	return nbl++;
}

int newslot(void)
{
	if (nsl >= maxslot)
		giveup();
	sl[nsl].size = 0;
	sl[nsl].t = 'm';
	sl[nsl].fl = 0;
	return nsl++;
}

int dconroom(void)
{
	return ndcon < MAXD;
}

int newdcon(void)
{
	if (ndcon >= MAXD)
		giveup();
	return ndcon++;
}

int poolget(register int n)
{
	if (npool + n > MAXPOOL)
		giveup();
	npool += n;
	return npool - n;
}

int sym(char *s, register int n)
{
	register int i;
	register char *r;

	for (i = 1; i < nsyms; i++)
		if (strncmp(syms[i], s, n) == 0 && syms[i][n] == 0)
			return i;
	if (nsyms >= MAXSYM)
		giveup();
	r = alloc(n + 1);
	strncpy(r, s, n);
	syms[nsyms] = r;
	return nsyms++;
}

int bytes(register int t)
{
	return t == 'b' || t == 'u' ? 1 : t == 'w' ? 2 : t == 'l' || t == 'f' ? 4 : 8;
}

int isvalue(int n)
{
	register struct ins *i = &in[n];

	switch (i->op) {
	case NOP: case STORE: case COPY: case CLEAR: case PUSH: case PUSHM: case BR: case JP: case SW: case RET: case RETM: case JX:
		return 0;
	case CW: case LA:
		return 'w';
	case CL:
		return 'l';
	case CD:
		return 'd';
	case LOAD:
		return i->t == 'l' ? 'l' : i->t == 'f' || i->t == 'd' ? 'd' : 'w';
	case CV:
		return i->k <= CW_ || i->k == LW || i->k == DW || i->k == DU ? 'w' : i->k <= UL || i->k == DL || i->k == DN ? 'l' : 'd';
	case CALL:
	case CALLI:
		return i->t == 'v' ? 0 : i->t == 'm' ? 'w' : i->t;
	}
	return i->t;
}

/* ---- Lists of instructions ---- */

void addlast(int b, int i)	/* at the end */
{
	in[i].blk = b;
	in[i].prev = bl[b].last;
	in[i].next = 0;
	if (bl[b].last)
		in[bl[b].last].next = i;
	else
		bl[b].first = i;
	bl[b].last = i;
}

/* ---- The flow graph ---- */

int nsucc(int b)
{
	register struct ins *i = &in[bl[b].last];

	return i->op == JP ? 1 : i->op == BR ? 2 : i->op == SW ? pool[i->mo] + 1 : 0;
}

int succ(int b, int n)
{
	register struct ins *i = &in[bl[b].last];

	return n == 0 ? i->x : i->op == BR ? i->mo : pool[i->mo + 2 * n];
}

/* The order, and the lists of predecessors. Block 1 is the first one of the function. */
void findorder(void)
{
	register int n = 0, b, i;
	int s, k, m, post = nbl;
	struct blk *p;

	for (b = 0; b < nbl; b++)
		bl[b].order = bl[b].npred = 0;
	/* rpo gets the blocks from its end on */
	stack[n] = 1;
	at[n++] = 0;
	bl[1].order = 1;
	while (n) {
		b = stack[n - 1];
		if ((int)at[n - 1] < nsucc(b)) {
			s = succ(b, (int)at[n - 1]++);
			p = &bl[s];
			if (p->order == 0) {
				p->order = 1;
				stack[n] = s;
				at[n++] = 0;
			}
			continue;
		}
		rpo[--post] = b;
		n--;
	}
	nrpo = nbl - post;
	for (i = 1; i <= nrpo; i++) {
		b = rpo[i] = rpo[post + i - 1];
		bl[b].order = i;
	}
	/* the predecessors, each one only once */
	for (k = 0; k < 2; k++)
		for (i = 1; i <= nrpo; i++) {
			b = rpo[i];
			for (n = 0; n < nsucc(b); n++) {
				s = succ(b, n);
				for (m = 0; m < n && succ(b, m) != s; m++)
					;
				if (m < n)
					continue;
				p = &bl[s];
				if (k)
					preds[p->pred + p->npred] = b;
				p->npred++;
			}
			if (k == 0 && i == nrpo)
				for (post = 0, n = 1; n <= nrpo; n++) {
					p = &bl[rpo[n]];
					p->pred = post;
					post += p->npred;
					p->npred = 0;
					if (post > MAXPRED)
						giveup();
				}
		}
}
