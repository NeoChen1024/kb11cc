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
int maxin = 900, maxbl = 260;
int maxread = 700;		/* instructions in the input; the rest of the table is for the passes */
#define MAXSL (120 * big)
#define MAXPOOL (1800 * big)
#define MAXSYM (200 * big)
#define MAXPRED (600 * big)
#define MAXD (60 * big)
#define MAXLABEL (500 * big)
static i16 *labels;
u16 *stack, *at;		/* two numbers for each block, for one function at a time */
static jmp_buf start;
static int nfree;		/* a list of places for instructions that are free again */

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

void options(int argc, char **argv)
{
	if (argc > 1 && strcmp(argv[1], "-big") == 0)
		big = BIG;
	maxin *= big;
	maxread *= big;
	maxbl *= big;
}

static void tables(void)
{
	if (bl == 0) {
		bl = (struct blk *)table(maxbl, (int)sizeof(struct blk));
		sl = (struct slot *)table(MAXSL, (int)sizeof(struct slot));
		rpo = (u16 *)table(maxbl + 1, (int)sizeof(u16));
		pool = (i16 *)table(MAXPOOL, (int)sizeof(i16));
		preds = (u16 *)table(MAXPRED, (int)sizeof(u16));
		dcon = (i16 (*)[4])table(MAXD, 8);
		syms = (char **)table(MAXSYM, (int)sizeof(char *));
		stack = (u16 *)table(maxbl, (int)sizeof(u16));
		at = (u16 *)table(maxbl, (int)sizeof(u16));
	}
	if (in == 0) {
		in = (struct ins *)table(maxin, (int)sizeof(struct ins));
		labels = (i16 *)table(MAXLABEL, (int)sizeof(i16));
	}
}

/* The code generator does not need the instructions of docs/ir.md any more. */
void freeins(void)
{
	free((char *)labels);
	free((char *)in);
	in = 0;
}

/* A new instruction that is in no block. */
int newins(int op, int t)
{
	int n = nfree;

	if (n)
		nfree = in[n].next;
	else if (nin >= maxin)
		giveup();
	else
		n = nin++;
	memset((char *)&in[n], 0, sizeof(struct ins));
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
	return nin + n < maxin;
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
	case NOP: case STORE: case COPY: case CLEAR: case PUSH: case PUSHM: case BR: case JP: case SW: case RET: case RETM:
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

static void add(int b, int i)	/* at the end */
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

/* ---- Reading ---- */

static struct { char s[4]; char op; } names[] = {
	{"cw", CW}, {"cl", CL}, {"cd", CD}, {"la", LA}, {"mc", COPY}, {"mz", CLEAR}, {"add", ADD}, {"sub", SUB}, {"mul", MUL},
	{"div", DIV}, {"rem", REM}, {"and", AND}, {"or", OR}, {"xor", XOR}, {"shl", SHL}, {"shr", SHR}, {"udv", UDV}, {"urm", URM},
	{"usr", USR}, {"neg", NEG}, {"com", COM}, {"cv", CV}, {"mv", MV}, {"wml", WMUL}, {"ps", PUSH}, {"pm", PUSHM}, {"cg", CALL}, {"ci", CALLI},
	{"br", BR}, {"jp", JP}, {"sw", SW}, {"rt", RET}, {"rm", RETM}, {"", 0}
};
static char conds[] = "eqneltlegtgelolshihs", convs[] = "bwcwwlullwwdudldnddwdudldndf";

static int pair(char *list, char *s)
{
	int i;

	for (i = 0; list[i]; i += 2)
		if (list[i] == s[0] && list[i + 1] == s[1])
			return i / 2;
	fatal("a wrong name");
	return 0;
}

static void readaddr(struct ins *i)
{
	char *s = word(), *q;
	int n = 0;

	i->mk = *s++;
	for (q = s; *q && *q != '+' && *q != '-' && *q != ':'; q++)
		n = n * 10 + *q - '0';
	if (i->mk == 'g')
		i->ms = sym(s, (int)(q - s));
	else if (i->mk == 'p')
		i->mo = n;
	else
		i->mb = n;
	if (*q == '+' || *q == '-')
		i->mo += atoi(*q == '+' ? q + 1 : q);
	while (*q && *q != ':')
		q++;
	if (*q) {
		i->mk = 'v';
		i->mb = atoi(q + 2);
	}
}

static int labelblock(int l)
{
	if (l >= MAXLABEL)
		giveup();
	if (labels[l] == 0)
		labels[l] = newblk();
	return labels[l];
}

/* One line. The result is the number of the instruction. */
static int readins(char *op)
{
	int n, k, j;
	struct ins *i;
	i32 v;
	char *s;

	if (op[0] == 'L' || op[0] == 'S') {
		n = newins(op[0] == 'L' ? LOAD : STORE, op[1]);
		i = &in[n];
		if (op[2] == '!')
			i->fl = VOLATILE;
		if (op[0] == 'L')
			i->d = (u16)num();
		readaddr(i);
		if (op[0] == 'S')
			i->a = (u16)num();
		return n;
	}
	for (k = 0; strcmp(names[k].s, op); k++)
		if (names[k].op == 0)
			fatal("an unknown instruction");
	n = newins(names[k].op, 0);
	i = &in[n];
	switch (names[k].op) {
	case CW:
		i->d = (u16)num();
		i->mo = (i16)num();
		break;
	case CL:
		i->d = (u16)num();
		v = num();
		i->x = (i16)(v >> 16);
		i->mo = (i16)v;
		break;
	case CD:
		i->d = (u16)num();
		if (ndcon >= MAXD)
			giveup();
		i->x = ndcon;
		for (k = 0; k < 4; k++)
			dcon[ndcon][k] = (i16)num();
		ndcon++;
		break;
	case LA:
		i->d = (u16)num();
		readaddr(i);
		break;
	case COPY:		/* the second address is a value of its own */
		readaddr(i);
		k = newins(LA, 'w');
		readaddr(&in[k]);
		in[n].a = k;	/* see readfunction() */
		in[n].x = (i16)num();
		break;
	case CLEAR: case PUSHM: case RETM:
		readaddr(i);
		i->x = (i16)num();
		break;
	case NEG: case COM: case MV:
		i->t = *word();
		i->d = (u16)num();
		i->a = (u16)num();
		break;
	case CV:
		i->k = pair(convs, word());
		i->d = (u16)num();
		i->a = (u16)num();
		break;
	case PUSH: case RET:
		i->t = *word();
		i->a = (u16)num();
		break;
	case CALL: case CALLI:
		i->t = *word();
		i->d = (u16)num();
		if (i->op == CALL) {
			s = word();
			i->ms = sym(s, (int)strlen(s));
		} else
			i->a = (u16)num();
		i->x = (i16)num();
		break;
	case BR:
		i->k = pair(conds, word());
		i->t = *word();
		i->a = (u16)num();
		i->b = (u16)num();
		k = labelblock((int)num());
		in[n].x = k;
		k = labelblock((int)num());
		in[n].mo = k;
		break;
	case JP:
		i->x = labelblock((int)num());
		break;
	case SW:
		i->a = (u16)num();
		i->x = labelblock((int)num());
		k = (int)num();
		i->mo = poolget(2 * k + 1);
		pool[i->mo] = k;
		for (j = 0; j < k; j++) {
			if (!getline_())
				fatal("the end");
			word();
			v = num();
			n = labelblock((int)num());
			pool[i->mo + 2 * j + 1] = (i16)v;
			pool[i->mo + 2 * j + 2] = n;
		}
		n = i - in;
		break;
	default:
		i->t = *word();
		i->d = (u16)num();
		i->a = (u16)num();
		i->b = (u16)num();
	}
	return n;
}

static void readfunction(void)
{
	char *op;
	int n, b, ended = 0, order;

	tables();
	nin = nbl = nsl = npool = nsyms = ndcon = 1;
	nval = 0;
	nfree = 0;
	memset((char *)labels, 0, MAXLABEL * sizeof(i16));
	b = order = newblk();
	for (;;) {
		if (!getline_())
			fatal("a function without an end");
		op = word();
		if (op[0] == 'E')
			break;
		if (op[0] == 'l' && op[1] == 0) {
			n = (int)num();
			if (n >= MAXSL)
				giveup();
			while (nsl <= n)
				sl[nsl++].size = 0;
			sl[n].size = (u16)num();
			sl[n].t = *word();
			sl[n].fl = 0;
			continue;
		}
		if (op[0] == ':') {
			n = labelblock((int)num());
			if (!ended) {
				b = n;
				n = newins(JP, 0);
				in[n].x = b;
				add(order, n);
				n = b;
			}
			bl[order].next = n;
			b = order = n;
			ended = 0;
			continue;
		}
		if (ended)	/* no way leads to this line */
			continue;
		if (nin >= maxread)
			giveup();
		n = readins(op);
		if (in[n].op == COPY)
			add(b, (int)in[n].a);
		add(b, n);
		if (in[n].d > (u16)nval)
			nval = in[n].d;
		if (in[n].op >= BR)
			ended = 1;
	}
	/* a length of 0 is the complete variable: its line can come later */
	for (n = 1; n < nin; n++)
		if (in[n].op == CLEAR && in[n].x == 0)
			in[n].x = sl[in[n].mb].size;
}

/* ---- The file ---- */

static void copylines(void)
{
	do {
		if (!getline_())
			fatal("a function without an end");
		puts(p);
	} while (p[0] != 'E' || p[1]);
}

void filter(void)
{
	long at;
	char *name;

	for (at = ftell(stdin); getline_(); at = ftell(stdin)) {
		if (p[0] != 'F') {
			puts(p);
			continue;
		}
		word();
		name = word();
		name = strcpy(alloc((int)strlen(name) + 1), name);
		if (setjmp(start) == 0) {
			readfunction();
			function(name);
		} else {
			if (at < 0 || fseek(stdin, at, 0) < 0)
				fatal("the input must be a file");
			copylines();
		}
		release();
	}
	if (fflush(stdout) != 0 || ferror(stdout))
		fatal("the output is not complete");
}
