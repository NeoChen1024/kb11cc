/*
 * The registers: a graph of the values that are alive at the same time, and colors for its nodes. A value without a color
 * gets a place in the memory, because almost each instruction can work there.
 */
#include "k4.h"

#define SR P_SR
#define DR P_DR
#define DW P_DW
#define SREG P_SREG
#define DREG P_DREG
#define ONEMEM P_ONEMEM
#define CC P_CC
#define NOV P_NOV

/* N and Z of an operation with a byte are not those of the word. */
u8 prop[] = {
	0, SR | DW | CC | NOV, SR | DW | CC | NOV, DW | CC | NOV, DR | DW,	/* mov movb clr clrb */
	SR | DR | DW | CC, SR | DR | DW | CC, SR | DR | DW | CC | NOV, SR | DR | DW,	/* add sub bis bisb */
	SR | DR | DW | CC | NOV, SR | DR | DW, SR | DR | DW | SREG | CC | NOV,	/* bic bicb xor */
	SR | DR, SR | DR, SR | DR, SR | DR, DR, DR,			/* cmp cmpb bit bitb tst tstb */
	DR | DW | CC, DR | DW, DR | DW | CC, DR | DW | CC, DR | DW | CC,	/* asl aslb asr rol ror */
	DR | DW | CC, DR | DW, DR | DW | CC | NOV, DR | DW, DR | DW,	/* neg negb com comb swab */
	DR | DW | CC, DR | DW, DR | DW | CC, DR | DW, DR | DW | CC, DR | DW | CC, 0,	/* inc incb dec decb adc sbc clc */
	SR | DW, SR | DR | DW | DREG,					/* ext mul */
	SR | DR | DW | DREG, SR | DR | DW | DREG, SR | DR | DW | DREG,	/* mulp div ashc */
	SR | DR | DW | DREG | CC, DW,					/* ash lea */
	SR, 0, 0, 0, SR | SREG, 0, SR | SREG, SR | SREG, DW,		/* jsr addsp j jmp switch ret copy clear movsp */
	SR | DW | ONEMEM, DW, SR | DR | DW | DREG, SR | DR | DW | DREG, SR | DR | DW | DREG, SR | DR | DW | DREG,	/* movf clrf addf subf mulf divf */
	DR | DW, SR | DR | DREG, DR, 0, SR | DW | DREG, SR | DW | SREG, SR | DW | DREG, SR | DW | SREG, 0,	/* negf cmpf tstf cfcc movof movfo movif movfi setl */
	0, DR | DW | DREG, 0						/* seti sob jx */
};

int nhomes;
u8 fixedregs;
struct opnd *homes;

static unsigned *row;		/* where the row of a node starts in the matrix */
static u8 *matrix;		/* one bit for each pair of nodes */
static u16 *degree;	/* without the registers */
static u16 *cost;
static u16 *alias_;	/* the node that this one is a part of, or 0 */
static u8 *color;		/* 1 + the register, or 0 */
static u8 *state;
#define USED 1			/* the node is in the code */
#define GONE 2			/* simplify() has removed it */
#define TINY 4			/* a value for one instruction: it must get a register */
#define SPILL 8
static u16 *global;	/* 1 + its bit in livein[], for a value that is in more than one block */
static int nglobal;
#define globals order		/* the value of each bit, up to colors() */
static u8 *livein;		/* a set of these values for each block */
static int setsize;
static u8 *live;
static u16 *order;
static u16 *moves;	/* the instructions that copy one register to another one */
static int nmoves;
/*
 * Only movf, and the other instructions as their source, can use ac4 and ac5. So no value gets one of them as its register, but
 * a value that has no register can have its place there and not in the memory.
 */
#define AC4 12
#define ISAC4(o) ((o)->m == M_REG && ((o)->r == AC4 || (o)->r == AC4 + 1))
static int parked;		/* bits for ac4 and ac5: the place of a value */
static int endfp;		/* the floating point registers that a call changes are those before this one */

static int root(int v)
{
	while (alias_[v])
		v = alias_[v];
	return v;
}

/* ---- What an instruction reads and writes ---- */

static int nread, nwritten;
static u16 readset[8], written[10];

static void address(struct opnd *o)
{
	if ((o->m & ~DEFER) >= M_IDX && (o->m & ~DEFER) <= M_DEC)
		readset[nread++] = o->r;
}

static void refs(struct mi *i)
{
	int q = prop[i->op], k;

	nread = nwritten = 0;
	address(&i->s);
	address(&i->d);
	if (i->s.m == (M_REG | DEFER) || i->s.m == M_REG && q & SR)
		readset[nread++] = i->s.r;
	if (i->d.m == (M_REG | DEFER) || i->d.m == M_REG && q & DR)
		readset[nread++] = i->d.r;
	if (i->d.m == M_REG && q & DW)
		written[nwritten++] = i->d.r;
	switch (i->op) {
	case I_DIV:
	case I_ASHC:
		readset[nread++] = 1;
		/* fall through */
	case I_MULP:
		written[nwritten++] = 1;
		return;
	case I_COPY:
		readset[nread++] = 1;
		written[nwritten++] = 1;
		/* fall through */
	case I_CLEAR:
		readset[nread++] = 0;
		written[nwritten++] = 0;
		written[nwritten++] = i->s.r;
		return;
	case I_SWITCH:
		if (i->s.m)
			written[nwritten++] = i->s.r;
		else
			for (k = 2; k <= 4; k++)
				if (fixedregs >> k & 1)
					written[nwritten++] = k;
		return;
	case I_JX:
		for (k = 2; k <= 4; k++)
			if (fixedregs >> k & 1)
				readset[nread++] = k;
		return;
	case I_JSR:
		written[nwritten++] = 0;
		written[nwritten++] = 1;
		for (k = 8; k < endfp; k++)
			written[nwritten++] = k;
		/* fall through */
	case I_RET:
		if (i->x & 1)
			readset[nread++] = 0;
		if (i->x & 2)
			readset[nread++] = 1;
		if (i->x & 4)
			readset[nread++] = 8;
	}
}

static int iscopy(struct mi *i)
{
	return (i->op == I_MOV || i->op == I_MOVF) && i->s.m == M_REG && i->d.m == M_REG;
}

/* ---- The matrix ---- */

#define BIT(a, b) (matrix[row[a] + ((b) >> 3)] & bits[(b) & 7])
#define MEETS(a, b) ((a) > (b) ? BIT(a, b) : BIT(b, a))
static u8 bits[] = {1, 2, 4, 8, 16, 32, 64, 128};

static int meets(int a, int b)
{
	return MEETS(a, b) != 0;
}

static void edge(int a, int b)
{
	if (a == b || !isfp(a) != !isfp(b) || MEETS(a, b))
		return;
	if (a > b)
		matrix[row[a] + (b >> 3)] |= bits[b & 7];
	else
		matrix[row[b] + (a >> 3)] |= bits[a & 7];
	if (b >= VREG)
		degree[a]++;
	if (a >= VREG)
		degree[b]++;
}

#define IN(set, v) ((set)[(v) >> 3] & bits[(v) & 7])
#define PUT(set, v) ((set)[(v) >> 3] |= bits[(v) & 7])
#define TAKE(set, v) ((set)[(v) >> 3] &= ~bits[(v) & 7])

/* ---- What is alive ---- */

/* The set `live` gets what is alive at the start of the block b. It has a bit for each global value, or for each value. */
static void addtarget(int b, int all)
{
	u8 *set = livein + b * setsize;
	int k, v;

	for (k = 0; k < setsize; k++) {
		if (set[k] == 0)
			continue;
		if (!all) {
			live[k] |= set[k];
			continue;
		}
		for (v = 0; v < 8; v++)
			if (set[k] & bits[v])
				PUT(live, globals[8 * k + v]);
	}
}

static void targets(struct mi *i, int all)
{
	int k;

	if (i->op == I_J || i->op == I_JMP)
		addtarget(i->d.o, all);
	else if (i->op == I_SWITCH)
		for (k = 1; k <= pool[i->d.o]; k++)
			addtarget(pool[i->d.o + k], all);
}

/* One walk back through the block b. The result is not 0 if more values are alive at its start than before. */
static int alive(int b)
{
	int n, k, v;
	u8 *set = livein + b * setsize, change = 0;

	for (k = 0; k < setsize; k++)
		live[k] = 0;
	for (n = mlast[b]; n; n = mi[n].prev) {
		targets(&mi[n], 0);
		refs(&mi[n]);
		for (k = 0; k < nwritten; k++)
			if ((v = global[written[k]]) != 0) {
				v--;
				TAKE(live, v);
			}
		for (k = 0; k < nread; k++)
			if ((v = global[readset[k]]) != 0) {
				v--;
				PUT(live, v);
			}
	}
	for (k = 0; k < setsize; k++) {
		change |= live[k] & ~set[k];
		set[k] |= live[k];
	}
	return change;
}

/*
 * The blocks that select_() made have no predecessors in preds[]. They are in the text behind the block that they are a part
 * of, and it jumps only forward to them.
 */
static void liveness(void)
{
	int i, b, k, n, more;
	u8 *again = (u8 *)work_(nbl, 1);

	livein = (u8 *)zeros(nbl, setsize);
	for (b = 0; b < nbl; b++)
		again[b] = 1;
	do {
		more = 0;
		for (i = nrpo; i > 0; i--) {
			b = rpo[i];
			if (!again[b])
				continue;
			again[b] = 0;
			for (n = 0, k = bl[b].next; k >= irblocks; k = bl[k].next)
				stack[n++] = k;
			while (n)
				alive((int)stack[--n]);
			if (alive(b))
				for (k = 0; k < (int)bl[b].npred; k++) {
					again[preds[bl[b].pred + k]] = 1;
					more = 1;
				}
		}
	} while (more);
}

/* ---- The edges ---- */

static int weight(int b)
{
	return bl[b].depth == 0 ? 1 : bl[b].depth == 1 ? 8 : bl[b].depth == 2 ? 50 : 250;
}

static void addcost(int v, int w)
{
	cost[v] = cost[v] + w > 30000 ? 30000 : cost[v] + w;
}

/* The value that is written here has an edge to all values that are alive, but not to x. */
static void edges(int a, int x)
{
	int v, k;

	for (k = 0; k <= (nv - 1) >> 3; k++)
		if (live[k])
			for (v = 0; v < 8; v++)
				if (live[k] & bits[v] && 8 * k + v != x)
					edge(a, 8 * k + v);
}

static void walk(int b)
{
	int n, k, v, x, w = weight(b);
	struct mi *i;

	for (k = 0; k <= (nv - 1) >> 3; k++)
		live[k] = 0;
	for (n = mlast[b]; n; n = mi[n].prev) {
		i = &mi[n];
		targets(i, 1);
		refs(i);
		if ((i->op == I_MOV || i->op == I_MOVB || i->op == I_CLR || i->op == I_LEA || i->op == I_EXT || i->op == I_MOVF) &&
		    i->d.m == M_REG && (int)i->d.r >= VREG && !IN(live, i->d.r) && i->s.m != M_POP && i->x == 0) {
			/* nothing needs this value */
			mdrop(b, n);
			continue;
		}
		x = iscopy(i) ? (int)i->s.r : -1;
		for (k = 0; k < nwritten; k++) {
			edges((int)written[k], x);
			for (v = 0; v < k; v++)
				edge((int)written[k], (int)written[v]);
			addcost((int)written[k], w);
		}
		for (k = 0; k < nread; k++)
			addcost((int)readset[k], w);
		/* an address needs its register more than another operand */
		if ((i->s.m & ~DEFER) == M_IDX)
			addcost((int)i->s.r, w);
		if ((i->d.m & ~DEFER) == M_IDX)
			addcost((int)i->d.r, w);
		if (x >= 0)
			moves[nmoves++] = n;
		for (k = 0; k < nwritten; k++)
			TAKE(live, written[k]);
		for (k = 0; k < nread; k++)
			PUT(live, readset[k]);
	}
}

static void findglobals(void)
{
	u16 *first = order;		/* the first block with this value */
	int b, n, k;
	struct opnd *o;

	memset((char *)first, 0, nv * 2);
	memset((char *)global, 0, nv * 2);
	nglobal = 0;
	for (k = 2; k <= 4; k++)
		if (fixedregs >> k & 1)
			global[k] = ++nglobal;
	for (k = 0; k < 2; k++)
		if (parked >> k & 1)
			global[AC4 + k] = ++nglobal;
	for (k = 0; k < nv; k++)
		state[k] &= TINY;
	for (b = 1; b; b = bl[b].next)
		for (n = mfirst[b]; n; n = mi[n].next)
			for (k = 0; k < 2; k++) {
				o = k ? &mi[n].d : &mi[n].s;
				if ((o->m & ~DEFER) != M_REG && ((o->m & ~DEFER) < M_IDX || (o->m & ~DEFER) > M_DEC) || (int)o->r < VREG)
					continue;
				state[o->r] |= USED;
				if (first[o->r] == 0)
					first[o->r] = b;
				else if ((int)first[o->r] != b && global[o->r] == 0)
					global[o->r] = ++nglobal;
			}
}

static void graph(void)
{
	int b, v;
	unsigned size = 0;

	findglobals();
	for (v = 0; v < nv; v++)
		if (global[v])
			globals[global[v] - 1] = v;
	setsize = (nglobal + 7) >> 3;
	liveness();
	for (v = 0; v < nv; v++) {
		row[v] = size;
		size += (v >> 3) + 1;
	}
	matrix = (u8 *)zeros((int)size, 1);
	memset((char *)degree, 0, nv * 2);
	memset((char *)cost, 0, nv * 2);
	nmoves = 0;
	for (b = 1; b; b = bl[b].next)
		walk(b);
}

/* ---- Fewer copies ---- */

static int free_(int v)		/* the registers that a value can have, as bits */
{
	int m = vmask[v] & ~VFP, base = isfp(v) ? 8 : 0;

	/* v is the larger number: the bits of the registers are in the first bytes of its row */
	return m & ~(matrix[row[v] + (base >> 3)] & 31);
}

static int count(int m)
{
	int n = 0;

	for (; m; m &= m - 1)
		n++;
	return n;
}

static void merge(int a, int b)		/* b becomes a part of a */
{
	int v;

	for (v = 0; v < nv; v++) {
		if (v == b || !(v < AC4 + 2 || state[v] & USED) || !MEETS(b, v))
			continue;
		if (v >= VREG)
			degree[v]--;
		edge(a, v);
	}
	alias_[b] = a;
	state[b] &= ~USED;
	addcost(a, (int)cost[b]);
	state[a] |= state[b] & TINY;
	vmask[a] &= vmask[b];
}

/* Two nodes can be one if fewer than K of their neighbours have many neighbours themselves. */
static int canmerge(int a, int b)
{
	int v, n = 0, m = free_(a) & free_(b), d, most = count(m);

	for (v = VREG; v < nv && n < most; v++) {
		if (!(state[v] & USED) || v == a || v == b)
			continue;
		d = degree[v];
		if (MEETS(a, v)) {
			if (MEETS(b, v))
				d--;
		} else if (!MEETS(b, v))
			continue;
		if (d >= 5 || d >= count(free_(v)))
			n++;
	}
	return n < most;
}

/* homes_: only values that go into the memory. For them the number of registers does not matter. */
static void coalesce(int homes_)
{
	int k, a, b, more = 1;

	while (more) {
		more = 0;
		for (k = 0; k < nmoves; k++) {
			a = root((int)mi[moves[k]].d.r);
			b = root((int)mi[moves[k]].s.r);
			if (a == b || a < VREG || b < VREG || meets(a, b) || !isfp(a) != !isfp(b) ||
			    (homes_ ? !(state[a] & state[b] & SPILL) : !canmerge(a, b)))
				continue;
			merge(a, b);
			state[b] &= ~SPILL;
			more = 1;
		}
	}
}

/* ---- Colors ---- */

static int remove_(int v)
{
	int k;

	state[v] |= GONE;
	for (k = VREG; k < nv; k++)
		if ((state[k] & (USED | GONE)) == USED && MEETS(v, k))
			degree[k]--;
	return v;
}

static int pick(int v, int m)	/* one of the registers m: that of a copy, or the first one */
{
	int k, a, b, base = isfp(v) ? 8 : 0;
	static char prefer[] = {1, 0, 2, 3, 4};

	for (k = 0; k < nmoves; k++) {
		a = root((int)mi[moves[k]].d.r);
		b = root((int)mi[moves[k]].s.r);
		if (a != v && b != v)
			continue;
		a = a == v ? b : a;
		a = a < VREG ? a + 1 : color[a];
		if (a && a - 1 - base >= 0 && a - 1 - base < 5 && m >> (a - 1 - base) & 1)
			return a - 1;
	}
	for (k = 0; k < 5; k++)
		if (m >> prefer[k] & 1)
			return base + prefer[k];
	return -1;
}

static int colors(void)		/* the number of values that got none */
{
	int n = 0, v, best, k, m, spilled = 0;
	u32 q, least;

	memset((char *)color, 0, nv);
	for (;;) {
		best = 0;
		least = 0;
		for (v = VREG; v < nv; v++) {
			if (!(state[v] & USED) || state[v] & GONE)
				continue;
			if ((int)degree[v] < count(free_(v))) {
				order[n++] = remove_(v);
				best = -1;
				continue;
			}
			/* the value with the lowest cost for each neighbour goes away */
			q = state[v] & TINY ? (u32)0x7fffffffL : ((u32)cost[v] << 8) / (degree[v] + 1);
			if (best == 0 || best > 0 && q < least) {
				best = v;
				least = q;
			}
		}
		if (best > 0)
			order[n++] = remove_(best);
		if (best == 0)
			break;
	}
	while (n) {
		v = order[--n];
		m = free_(v);
		for (k = VREG; k < nv; k++)
			if (color[k] && state[k] & USED && MEETS(v, k))
				m &= ~(1 << ((color[k] - 1) & 7));
		k = pick(v, m);
		if (k >= 0)
			color[v] = k + 1;
		else {
			if (state[v] & TINY)
				giveup();
			state[v] |= SPILL;
			spilled++;
		}
	}
	return spilled;
}

/* ---- Values in the memory ---- */

static small *homeof;

/* ac4 or ac5 if it is free wherever v is alive, or 0. The matrix is still that of the last graph(). */
static int park(int v)
{
	int k, u;

	for (k = AC4; k < AC4 + 2; k++) {
		if (meets(v, k))
			continue;
		for (u = VREG; u < v; u++)
			if (state[u] & SPILL && isfp(u) && homes[homeof[u]].m == M_REG && (int)homes[homeof[u]].r == k && meets(u, v))
				break;
		if (u == v)
			return k;
	}
	return 0;
}

static void givehome(int v)
{
	int b, n, m, only = 1;
	struct mi *i;
	struct opnd *h;

	if (nhomes >= MAXHOME)
		giveup();
	h = &homes[nhomes];
	homeof[v] = nhomes++;
	h->m = M_NONE;
	/* an argument that comes from its place in the memory has a home already, if nothing else uses this place */
	for (b = 1; b; b = bl[b].next)
		for (n = mfirst[b]; n; n = mi[n].next) {
			i = &mi[n];
			if ((i->op == I_MOV || i->op == I_MOVF) && i->d.m == M_REG && (int)i->d.r == v && i->s.m == M_MEM && i->s.r == B_ARG && b == 1)
				ocopy(h, &i->s);
		}
	if (h->m != M_NONE) {
		for (b = 1; b; b = bl[b].next)
			for (n = mfirst[b]; n; n = mi[n].next)
				for (m = 0; m < 2; m++) {
					struct opnd *o = m ? &mi[n].d : &mi[n].s;

					if ((o->m & ~DEFER) == M_MEM && o->r == B_ARG && o->o > h->o - (isfp(v) ? 2 : 1) && o->o < h->o + (isfp(v) ? 8 : 2))
						only += 1;
				}
		for (m = 0; m < nhomes - 1; m++)
			if (homes[m].r == B_ARG && homes[m].o == h->o)
				only = 0;
		if (only != 2 || argtaken)
			h->m = M_NONE;
	}
	/* an argument that has its own place only goes to a register if the uses are more than the two copies */
	if (isfp(v) && (h->m == M_NONE || cost[v] > 6) && (m = park(v)) != 0) {
		h->m = M_REG;
		h->r = m;
		h->o = h->s = 0;
		parked |= 1 << (m - AC4);
	}
	if (h->m == M_NONE) {
		h->m = M_MEM;
		h->r = B_HOME;
		h->s = 0;
		frame += isfp(v) ? 8 : 2;
		h->o = -frame;
	}
}

static int tiny(int fp)
{
	int v = newv(fp);

	state[v] = TINY;
	alias_[v] = 0;
	return v;
}

/* An instruction whose value v (as the operand s or d) is in the memory now. */
static void rewrite(int b, int n, int isd)
{
	struct mi *i = &mi[n];
	struct opnd *o = isd ? &i->d : &i->s, *other = isd ? &i->s : &i->d, h;
	int v = o->r, q = prop[i->op], fp = isfp(v), t, k;

	ocopy(&h, &homes[homeof[v]]);
	if (o->m != M_REG) {
		/* a part of an address: the address can be in the memory if nothing is added to it */
		if (o->m == M_IDX && o->o == 0 && o->s == 0 && i->op != I_JSR) {
			ocopy(o, &h);
			o->m |= DEFER;
			return;
		}
		t = tiny(0);
		minsert(n, I_MOV, &h, opnd(M_REG, 0, t, 0));
		o = isd ? &mi[n].d : &mi[n].s;
		o->r = t;
		return;
	}
	/* movfo to the memory writes only the half of a double */
	k = q & (isd ? DREG : SREG) || isd && (i->op == I_MOVB || i->op == I_MOVFO) || i->op == I_SOB;
	if (q & ONEMEM)
		k |= h.m == M_REG ? other->m != M_REG || ISAC4(other) : other->m != M_REG && (other->m != M_IMM || isd) || ISAC4(other);
	if (!k) {
		ocopy(o, &h);
		return;
	}
	t = tiny(fp);
	if (fp == 0 && !isd && i->op == I_XOR)
		;
	else if (isd && (vmask[v] & 31) == 10)
		vmask[t] = vmask[v];
	if (!isd || q & DR)
		minsert(n, fp ? I_MOVF : I_MOV, &h, opnd(M_REG, 0, t, 0));
	i = &mi[n];
	o = isd ? &i->d : &i->s;
	o->r = t;
	if (isd && q & DW) {
		/* behind this instruction */
		k = i->next;
		if (k)
			minsert(k, fp ? I_MOVF : I_MOV, opnd(M_REG, 0, t, 0), &h);
		else
			fatal("no place for a store");
	}
	(void)b;
}

/*
 * A new value for v at n, and the operations on it directly behind: they work on a register, and the last result goes to
 * the memory.
 */
static void cluster(int b, int n, int v)
{
	int k, last = 0, t;
	struct mi *i;

	for (k = mi[n].next; k; k = mi[k].next) {
		i = &mi[k];
		if (i->d.m != M_REG || (int)i->d.r != v || !(prop[i->op] & DR) || !(prop[i->op] & DW) || i->s.m == M_REG && (int)i->s.r == v ||
		    i->s.m >= M_IDX && (int)i->s.r == v)
			break;
		last = k;
	}
	if (last == 0 || mi[mi[last].next].op == I_J)		/* the store would change the flags */
		return;
	t = tiny(isfp(v));
	vmask[t] = vmask[v];
	for (k = n; ; k = mi[k].next) {
		mi[k].d.r = t;
		if (k == last)
			break;
	}
	minsert((int)mi[last].next, isfp(v) ? I_MOVF : I_MOV, opnd(M_REG, 0, t, 0), opnd(M_REG, 0, v, 0));
	(void)b;
}

/* A copy between a value that is in the memory now and its own place there. */
static int ownplace(struct opnd *o, struct opnd *place)
{
	struct opnd *h;

	if (o->m != M_REG || (int)o->r < VREG || !(state[o->r] & SPILL))
		return 0;
	h = &homes[homeof[o->r]];
	return h->m == place->m && h->r == place->r && h->o == place->o && h->s == place->s;
}

static void spill(void)
{
	int v, b, n, next, k;

	for (v = VREG; v < nv; v++)
		if (state[v] & SPILL)
			givehome(v);
	for (b = 1; b; b = bl[b].next)
		for (n = mfirst[b]; n; n = mi[n].next)
			if (mi[n].d.m == M_REG && (int)mi[n].d.r >= VREG && state[mi[n].d.r] & SPILL && prop[mi[n].op] & DW && !(prop[mi[n].op] & DR))
				cluster(b, n, (int)mi[n].d.r);
	for (b = 1; b; b = bl[b].next)
		for (n = mfirst[b]; n; n = next) {
			next = mi[n].next;
			if ((mi[n].op == I_MOV || mi[n].op == I_MOVF) && (ownplace(&mi[n].s, &mi[n].d) || ownplace(&mi[n].d, &mi[n].s))) {
				mdrop(b, n);
				continue;
			}
			for (k = 0; k < 2; k++) {
				struct opnd *o = k ? &mi[n].d : &mi[n].s;

				if (((o->m & ~DEFER) == M_REG || (o->m & ~DEFER) == M_IDX) && (int)o->r >= VREG && state[o->r] & SPILL)
					rewrite(b, n, k);
			}
			if (mi[n].op == I_MOV || mi[n].op == I_MOVF)
				if (mi[n].s.m == mi[n].d.m && mi[n].s.r == mi[n].d.r && mi[n].s.o == mi[n].d.o && mi[n].s.s == mi[n].d.s && mi[n].s.m != M_PUSH)
					mdrop(b, n);
		}
}

/* ---- All of it ---- */

/* The operands get the roots of their nodes, or with `last` their registers. */
static void rename_(int last)
{
	int b, n, next, k, v;
	struct opnd *o;

	for (b = 1; b; b = bl[b].next)
		for (n = mfirst[b]; n; n = next) {
			next = mi[n].next;
			for (k = 0; k < 2; k++) {
				o = k ? &mi[n].d : &mi[n].s;
				if (((o->m & ~DEFER) != M_REG && (o->m & ~DEFER) != M_IDX) || (int)o->r < VREG)
					continue;
				v = root((int)o->r);
				o->r = last ? color[v] - 1 : v;
			}
			if (iscopy(&mi[n]) && mi[n].s.r == mi[n].d.r)
				mdrop(b, n);
		}
}

void allocate(void)
{
	int k, n;
	unsigned mark;

	nhomes = parked = 0;
	row = (unsigned *)work_(MAXV, (int)sizeof(unsigned));
	live = (u8 *)work_(MAXV / 8 + 1, 1);
	degree = (u16 *)work_(MAXV, 2);
	cost = (u16 *)work_(MAXV, 2);
	alias_ = (u16 *)zeros(MAXV, 2);
	global = (u16 *)work_(MAXV, 2);
	order = (u16 *)work_(MAXV, 2);
	moves = (u16 *)work_(MAXMI, 2);
	color = (u8 *)work_(MAXV, 1);
	state = (u8 *)zeros(MAXV, 1);
	homeof = (small *)zeros(MAXV, (int)sizeof(small));
	mark = workmark();
	/* without such values, no edge with these registers is necessary */
	endfp = 8;
	for (k = VREG; k < nv; k++)
		if (isfp(k))
			endfp = AC4 + 2;
	for (k = 0; ; k++) {
		if (k > 20)
			giveup();
		graph();
		coalesce(0);
		n = colors();
		if (n)
			coalesce(1);
		rename_(n == 0);
		if (n)
			spill();	/* it needs the matrix */
		workfree(mark);
		if (n == 0)
			break;
	}
}
