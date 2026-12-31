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
int maxin = 800, maxbl = 260;
int maxread = 640;		/* instructions in the input; the rest of the table is for the passes */
#define MAXPOOL (maxpool * big)
int ownabi, isglobal, cutting, inmemory;
int (*large)();
int maxpool = 1800;		/* k4 has no PHI and needs less */
int maxslot = 150;
#define MAXSYM (200 * big)
#define MAXPRED (500 * big)
#define MAXD (60 * big)
static struct ins nothing;
u16 *stack, *at;		/* two numbers for each block, for one function at a time */
jmp_buf start;
int piece, nshared = 1;
static int insize;	/* the places in in[] */
unsigned worked_;
int nfree;		/* a list of places for instructions that are free again */

/* The function is too large: filter() copies it as it is. */
void giveup(void)
{
	longjmp(start, 1);
}

char *table(int n, int size)
{
	char *q = malloc((unsigned)n * size);

	if (q == 0)
		fatal("no memory");
	memset(q, 0, n * size);
	return q;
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
	unsigned need = ((unsigned)n * size + 7) & ~7;
	char *q;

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
	char *q = work_(n, size);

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

void options(int argc, char **argv)
{
	for (; argc > 1; argc--)
		if (strcmp(argv[argc - 1], "-big") == 0)
			big = BIG;
		else if (strcmp(argv[argc - 1], "-p") == 0)
			profile = 1;
		else if (strcmp(argv[argc - 1], "-whole") == 0)
			large = 0;
		else if (strcmp(argv[argc - 1], "-cut") == 0)
			cutting = 1;
		else if (strcmp(argv[argc - 1], "-mem") == 0)
			inmemory = 1;
		else
			ownabi = 1;	/* -priv */
	maxin *= big;
	maxread *= big;
	maxbl *= big;
	maxslot *= big;
	worksize *= big == 1 ? 1 : big * 4;	/* some tables grow with the square */
}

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
}

/* A new instruction that is in no block. */
int newins(int op, int t)
{
	int n = nfree;

	if (n)
		nfree = in[n].next;
	else if (nin >= insize)
		giveup();
	else
		n = nin++;
	in[n] = nothing;
	in[n].op = op;
	in[n].t = t;
	return n;
}

/* The places of dropped instructions can have new ones. No list can have their numbers any more. */
void recycle(void)
{
	int n;

	nfree = 0;
	for (n = nin - 1; n > 0; n--)
		if (in[n].op == NOP) {
			in[n].next = nfree;
			nfree = n;
		}
}

int room(int n)
{
	return nin + n < insize;
}

int newblk(void)
{
	if (nbl >= maxbl)
		giveup();
	memset((char *)&bl[nbl], 0, sizeof(struct blk));
	return nbl++;
}

int poolroom(int n)
{
	return npool + n <= MAXPOOL;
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

int newdcon(void)
{
	if (ndcon >= MAXD)
		giveup();
	return ndcon++;
}

int poolget(int n)
{
	if (npool + n > MAXPOOL)
		giveup();
	npool += n;
	return npool - n;
}

int sym(char *s, int n)
{
	int i;
	char *r;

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

int bytes(int t)
{
	return t == 'b' || t == 'u' ? 1 : t == 'w' ? 2 : t == 'l' || t == 'f' ? 4 : 8;
}

int isvalue(int n)
{
	struct ins *i = &in[n];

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

void after(int at, int i)
{
	struct blk *b = &bl[in[at].blk];

	in[i].blk = in[at].blk;
	in[i].prev = at;
	in[i].next = in[at].next;
	if (in[at].next)
		in[in[at].next].prev = i;
	else
		b->last = i;
	in[at].next = i;
}

void before(int at, int i)
{
	struct blk *b = &bl[in[at].blk];

	in[i].blk = in[at].blk;
	in[i].next = at;
	in[i].prev = in[at].prev;
	if (in[at].prev)
		in[in[at].prev].next = i;
	else
		b->first = i;
	in[at].prev = i;
}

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

void append(int b, int i)
{
	before(bl[b].last, i);
}

static void unlink_(int i)
{
	struct blk *b = &bl[in[i].blk];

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

/* ---- The flow graph ---- */

int nsucc(int b)
{
	struct ins *i = &in[bl[b].last];

	return i->op == JP ? 1 : i->op == BR ? 2 : i->op == SW ? pool[i->mo] + 1 : 0;
}

int succ(int b, int n)
{
	struct ins *i = &in[bl[b].last];

	return n == 0 ? i->x : i->op == BR ? i->mo : pool[i->mo + 2 * n];
}

void setsucc(int b, int n, int to)
{
	struct ins *i = &in[bl[b].last];

	if (n == 0)
		i->x = to;
	else if (i->op == BR)
		i->mo = to;
	else
		pool[i->mo + 2 * n] = to;
}

/* The order, and the lists of predecessors. Block 1 is the first one of the function. */
void findorder(void)
{
	int n = 0, b, s, i, k, m, post = nbl;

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
			if (bl[s].order == 0) {
				bl[s].order = 1;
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
				if (k)
					preds[bl[s].pred + bl[s].npred] = b;
				bl[s].npred++;
			}
			if (k == 0 && i == nrpo)
				for (post = 0, n = 1; n <= nrpo; n++) {
					bl[rpo[n]].pred = post;
					post += bl[rpo[n]].npred;
					bl[rpo[n]].npred = 0;
					if (post > MAXPRED)
						giveup();
				}
		}
}
