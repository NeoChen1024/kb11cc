/* From the lines of a function to instructions of the PDP-11. */
#include "k4.h"

#define FOLD 4			/* in ins.fl: the instruction that uses this load does it */
#define LATE 8			/* the store or branch that uses this operation does it */
#define ZERO 1			/* in half1, half2: 0 */

static u16 *def;		/* the instruction of a value that has only one definition */
static u16 *half1, *half2;	/* the registers of a value; the high and the low half of a long */
static u16 *goal;		/* the value that gets this one with MV, or 0 */
static u8 *cnt, *ndef;		/* uses and definitions */
static int cb;			/* the block that gets the instructions */

u8 *vmask;
int nv, nmi;
struct mi *mi;
u16 *mfirst, *mlast;

/* ---- Making instructions ---- */

int isfp(int r)
{
	return r >= VREG ? vmask[r] & VFP : r >= 8;
}

int newv(int fp)
{
	if (nv >= MAXV)
		giveup();
	vmask[nv] = fp ? VFP | 15 : 31;
	return nv++;
}

struct opnd *opnd(int m, int s, int r, int o)
{
	static struct opnd ring[16];
	static int at;
	struct opnd *q = &ring[at++ & 15];

	q->m = m;
	q->s = s;
	q->r = r;
	q->o = o;
	return q;
}

void ocopy(struct opnd *to, struct opnd *from)
{
	to->m = from->m;
	to->s = from->s;
	to->r = from->r;
	to->o = from->o;
}

static int fill(int op, struct opnd *s, struct opnd *d)
{
	struct mi *i;

	if (nmi >= MAXMI)
		giveup();
	i = &mi[nmi];
	memset((char *)i, 0, sizeof(struct mi));
	i->op = op;
	if (s)
		ocopy(&i->s, s);
	if (d)
		ocopy(&i->d, d);
	return nmi++;
}

int minsert(int at, int op, struct opnd *s, struct opnd *d)
{
	int n = fill(op, s, d), b;

	mi[n].next = at;
	mi[n].prev = mi[at].prev;
	if (mi[at].prev)
		mi[mi[at].prev].next = n;
	else {
		for (b = 1; (int)mfirst[b] != at; b++)
			;
		mfirst[b] = n;
	}
	mi[at].prev = n;
	return n;
}

void mdrop(int b, int n)
{
	if (mi[n].prev)
		mi[mi[n].prev].next = mi[n].next;
	else
		mfirst[b] = mi[n].next;
	if (mi[n].next)
		mi[mi[n].next].prev = mi[n].prev;
	else
		mlast[b] = mi[n].prev;
}

static int put(int op, struct opnd *s, struct opnd *d)
{
	int n = fill(op, s, d);

	mi[n].prev = mlast[cb];
	if (mlast[cb])
		mi[mlast[cb]].next = n;
	else
		mfirst[cb] = n;
	mlast[cb] = n;
	return n;
}

#define NO ((struct opnd *)0)
#define R(r) opnd(M_REG, 0, (r), 0)
#define N(n) opnd(M_IMM, 0, 0, (int)(n))
#define R0 0
#define R1 1
#define AC0 8

static void one(int op, struct opnd *o)	/* an instruction with one operand */
{
	put(op, NO, o);
}

/* ---- Values ---- */

static void home(int v, int t)	/* gives registers to the value, if it has none */
{
	if (half1[v])
		return;
	half1[v] = newv(t == 'd');
	if (t == 'l')
		half2[v] = newv(0);
}

static struct ins *defof(int v)
{
	return &in[def[v]];	/* a NOP if there is more than one definition */
}

static struct opnd *ea(struct ins *i, int more);

/* A word: a constant, a place in the memory, or a register. */
static struct opnd *w(int v)
{
	struct ins *i = defof(v);

	if (i->op == CW)
		return N(i->mo);
	if (i->op == UNDEF)
		return N(0);
	if (i->op == LA && i->mk == 'g')
		return opnd(M_IMM, (int)i->ms, 0, i->mo);
	if (i->op == LOAD && i->fl & FOLD)
		return ea(i, 0);
	home(v, 'w');
	return R(half1[v]);
}

/* A half of a long: 0 is the high one. */
static struct opnd *l(int v, int low)
{
	struct ins *i = defof(v);
	int r;

	if (i->op == CL)
		return N(low ? i->mo : i->x);
	if (i->op == UNDEF)
		return N(0);
	if (i->op == LOAD && i->fl & FOLD)
		return ea(i, low ? 2 : 0);
	home(v, 'l');
	r = low ? half2[v] : half1[v];
	return r == ZERO ? N(0) : R(r);
}

static int wreg(int v)		/* a word in a register */
{
	struct opnd *o = w(v);
	int r;

	if (o->m == M_REG)
		return o->r;
	r = newv(0);
	put(I_MOV, o, R(r));
	return r;
}

static struct opnd *d(int v)
{
	struct ins *i = defof(v);

	if (i->op == CD) {
		if ((dcon[i->x][1] | dcon[i->x][2] | dcon[i->x][3]) == 0)
			return N(dcon[i->x][0]);
		return opnd(M_MEM, i->x, B_CON, 0);
	}
	if (i->op == LOAD && i->fl & FOLD)
		return ea(i, 0);
	home(v, 'd');
	return R(half1[v]);
}

static struct opnd *dreg(int v)
{
	struct opnd *o = d(v);
	int r;

	if (o->m == M_REG)
		return o;
	r = newv(1);
	put(I_MOVF, o, R(r));
	return R(r);
}

/* The operand for the address of an instruction, `more` bytes behind it. */
static struct opnd *ea(struct ins *i, int more)
{
	int s = i->ms, v = i->mb, k = i->mk;
	i16 o = i->mo + more;
	struct ins *x;

	while (k == 'v') {
		x = defof(v);
		if (x->op == CW)
			return opnd(M_MEM, s, B_SYM, o + x->mo);
		if (x->op != LA || s && x->mk != 'v' || s && x->ms)
			return opnd(M_IDX, s, wreg(v), o);
		if (x->ms)
			s = x->ms;
		o += x->mo;
		k = x->mk;
		v = x->mb;
	}
	if (k == 's')
		return opnd(M_MEM, v, B_SLOT, o);
	if (k == 'p')
		return opnd(M_MEM, 0, B_ARG, o);
	return opnd(M_MEM, s, B_SYM, o);
}

static struct opnd *to(int v, int t)	/* the register of a result */
{
	home(v, t);
	return R(half1[v]);
}

static struct opnd *tolow(int v)
{
	home(v, 'l');
	return R(half2[v]);
}

static void address(struct opnd *o, struct opnd *to_)	/* the address of an operand goes to a register */
{
	struct opnd a;

	ocopy(&a, o);
	if (a.m == M_IDX) {
		put(I_MOV, R(a.r), to_);
		if (a.s || a.o)
			put(I_ADD, opnd(M_IMM, a.s, 0, a.o), to_);
	} else if (a.r == B_SYM)
		put(I_MOV, opnd(M_IMM, a.s, 0, a.o), to_);
	else
		put(I_LEA, &a, to_);
}

/* ---- Which loads and operations another instruction can do ---- */

static int uses(struct ins *i, int v)	/* 1: as an operand, 2: in an address */
{
	if (i->mk == 'v' && (int)i->mb == v)
		return 2;
	if (i->op == COPY)
		return in[i->a].mk == 'v' && (int)in[i->a].mb == v ? 2 : 0;
	return (int)i->a == v || (int)i->b == v;
}

static int user(int n)		/* the next instruction in the block that uses the value of n, or 0 */
{
	int v = in[n].d;

	for (n = in[n].next; n; n = in[n].next)
		if (uses(&in[n], v))
			return n;
	return 0;
}

static int single(int v)
{
	return cnt[v] == 1 && def[v];
}

/* If the operation n gives the same result directly before the instruction `at`. */
static int still(int n, int at)
{
	struct ins *i = &in[n], *k;
	int m;

	for (m = i->next; m && m != at; m = in[m].next) {
		k = &in[m];
		if (k->op == MV && (k->d == i->a || k->d == i->b || i->mk == 'v' && k->d == i->mb))
			return 0;
		if (i->op != LOAD)
			continue;
		if (k->op == CALL || k->op == CALLI || (k->op == STORE || k->op == COPY || k->op == CLEAR) && mayalias(k, i))
			return 0;
	}
	return m == at;
}

/*
 * The instruction `at` does the load n. If an addition to its pointer is between them, the load uses the new pointer: then
 * the old one can be the same register.
 */
static void fold(int n, int at)
{
	struct ins *i = &in[n], *k;
	int m;

	i->fl |= FOLD;
	if (i->mk != 'v')
		return;
	for (m = i->next; m && m != at; m = in[m].next) {
		k = &in[m];
		if (k->op == ADD && k->t == 'w' && k->a == i->mb && defof((int)k->b)->op == CW && def[k->d]) {
			i->mb = k->d;
			i->mo -= defof((int)k->b)->mo;
			cnt[k->d]++;
			return;
		}
	}
}

static int isload(int v, int n)	/* a load that only the instruction n (or its operation) needs, and that can wait */
{
	int k = def[v];

	return single(v) && in[k].op == LOAD && !(in[k].fl & VOLATILE) && in[k].blk == in[n].blk && still(k, n);
}

static int sameplace(struct ins *k, struct ins *s)
{
	return k->op == LOAD && k->mk == s->mk && k->mb == s->mb && k->ms == s->ms && k->mo == s->mo && bytes((int)k->t) == bytes((int)s->t) &&
	    !(k->fl & VOLATILE) && k->blk == s->blk;
}

/* The branch at the end of the block, if it compares the value v with 0 and the place of the store n still has v there. */
static int testof(int v, int n)
{
	int e = bl[in[n].blk].last, m;
	struct ins *k;

	if (in[e].op != BR || in[e].t != 'w' || in[n].t != 'w' || (int)in[e].a != v || defof((int)in[e].b)->op != CW || defof((int)in[e].b)->mo)
		return 0;
	for (m = in[n].next; m != e; m = in[m].next) {
		k = &in[m];
		if (k->op == CALL || k->op == CALLI || (k->op == STORE || k->op == COPY || k->op == CLEAR) && mayalias(k, &in[n]) ||
		    k->op == MV && in[n].mk == 'v' && k->d == in[n].mb)
			return 0;
	}
	return e;
}

/* c = c op x in the memory: the store n does it all. */
static void rmw(int n)
{
	struct ins *s = &in[n], *x, *k;
	int v = s->a, c, byte = s->t == 'b' || s->t == 'u', other, e = 0;

	if (s->t == 'f' || s->t == 'd' || !def[v] || s->fl & VOLATILE)
		return;
	if (cnt[v] != 1 && (cnt[v] != 2 || (e = testof(v, n)) == 0))
		return;
	x = defof(v);
	if (x->blk != s->blk || !(x->op == ADD || x->op == SUB || x->op == AND || x->op == OR || x->op == XOR || x->op == NEG || x->op == COM ||
	    x->op == SHL || x->op == SHR) || !still((int)def[v], n))
		return;
	c = x->b && defof((int)x->b)->op == CW ? defof((int)x->b)->mo : 0;
	if ((x->op == SHL || x->op == SHR) && (c != 1 || s->t == 'l' || byte && x->op == SHR))
		return;
	if (byte && (x->op == XOR || x->op == SUB || x->op == ADD && c != 1 && c != -1))
		return;
	if (s->t == 'l' && (x->op == NEG || x->op == COM))
		return;
	v = x->a;
	other = x->b;
	if ((x->op == ADD || x->op == AND || x->op == OR || x->op == XOR) && !sameplace(defof(v), s)) {
		v = x->b;
		other = x->a;
	}
	k = defof(v);
	if (!sameplace(k, s) || !still((int)def[v], n) || v == other)
		return;
	x->a = v;
	x->b = other;
	x->fl |= LATE;
	if (cnt[v] == 1)
		k->fl |= FOLD;
	if (e)
		in[e].mb = n;		/* branch() tests the memory */
}

static int inbyte(int c, int sign)
{
	return sign ? c >= -128 && c < 128 : c >= 0 && c < 256;
}

static int isbyteload(int v, int n)
{
	return isload(v, n) && (defof(v)->t == 'b' || defof(v)->t == 'u');
}

/* A comparison of bytes, or a test of bits. */
static void test(int n)
{
	struct ins *i = &in[n], *x = defof((int)i->a), *y = defof((int)i->b);

	if (i->t != 'w')
		return;
	if (y->op == CW && isbyteload((int)i->a, n) && inbyte(y->mo, x->t == 'b')) {
		fold((int)def[i->a], n);
		return;
	}
	if (isbyteload((int)i->a, n) && isbyteload((int)i->b, n) && x->t == y->t) {
		fold((int)def[i->a], n);
		fold((int)def[i->b], n);
		return;
	}
	if (i->mb || y->op != CW || !single((int)i->a) || x->blk != i->blk || !still((int)def[i->a], n))
		return;
	if (x->op == CV && x->k <= CW_ && inbyte(y->mo, x->k == BW))
		x->fl |= LATE;
	else if (x->op == AND && x->t == 'w' && y->mo == 0) {
		x->fl |= LATE;
		y = defof((int)x->b);
		if (y->op == CW && isbyteload((int)x->a, n) && inbyte(y->mo, 0) && (y->mo < 128 || defof((int)x->a)->t == 'u') && i->k <= NE)
			fold((int)def[x->a], n);
	}
}

static void lookahead(int b)
{
	int n, m, e, how;
	struct ins *i;

	for (n = bl[b].first; n; n = in[n].next)
		if (in[n].op == STORE)
			rmw(n);
		else if (in[n].op == BR)
			test(n);
	for (n = bl[b].first; n; n = in[n].next) {
		i = &in[n];
		if (i->op != LOAD || i->fl & (FOLD | VOLATILE) || !single((int)i->d) || i->t == 'f')
			continue;
		m = user(n);
		if (m == 0)
			continue;
		how = uses(&in[m], (int)i->d);
		e = in[m].fl & LATE ? user(m) : m;
		if (how != 1 || !still(n, e))
			continue;
		if (i->t == 'b' || i->t == 'u') {
			if (in[m].op != STORE || in[m].t != 'b' && in[m].t != 'u')
				continue;
		} else if (in[m].op == BR && in[m].t == 'w' && ((int)in[m].a == (int)i->d ? defof((int)in[m].b) : defof((int)in[m].a))->fl & FOLD)
			continue;	/* one operand in a register is faster */
		else if (in[m].op == SW)
			continue;
		fold(n, e);
	}
}

/* ---- Words ---- */

static void complement(int v, struct opnd *to_)	/* to_ &= v */
{
	struct ins *i = defof(v);
	struct opnd a;
	int r;

	ocopy(&a, to_);
	if (i->op == CW)
		put(I_BIC, N(~i->mo), &a);
	else {
		r = newv(0);
		put(I_MOV, w(v), R(r));
		one(I_COM, R(r));
		put(I_BIC, R(r), &a);
	}
}

/* o = o op v, for a register or a place in the memory. */
static void combine(int op, int v, struct opnd *o_)
{
	struct opnd o, *b;

	ocopy(&o, o_);
	switch (op) {
	case ADD:
		put(I_ADD, w(v), &o);
		return;
	case SUB:
		put(I_SUB, w(v), &o);
		return;
	case OR:
		put(I_BIS, w(v), &o);
		return;
	case AND:
		complement(v, &o);
		return;
	case XOR:
		b = w(v);
		if (b->m == M_IMM && b->s == 0 && b->o == -1)
			one(I_COM, &o);
		else
			put(I_XOR, R(wreg(v)), &o);
	}
}

static int shiftcount(int v)	/* a constant, or -1 */
{
	struct ins *i = defof(v);

	return i->op == CW ? i->mo & 31 : -1;
}

static void shift(struct ins *i)
{
	int c = shiftcount((int)i->b), r, k;
	struct opnd a, *q;

	if (i->op == USR && c < 0) {
		put(I_MOV, w((int)i->a), R(R1));
		one(I_CLR, R(R0));
		r = newv(0);
		put(I_MOV, w((int)i->b), R(r));
		one(I_NEG, R(r));
		put(I_ASHC, R(r), R(R0));
		put(I_MOV, R(R1), to((int)i->d, 'w'));
		return;
	}
	q = w((int)i->a);
	ocopy(&a, to((int)i->d, 'w'));
	put(I_MOV, q, &a);
	if (c < 0) {
		if (i->op == SHL)
			put(I_ASH, w((int)i->b), &a);
		else {
			r = newv(0);
			put(I_MOV, w((int)i->b), R(r));
			one(I_NEG, R(r));
			put(I_ASH, R(r), &a);
		}
		return;
	}
	if (i->op == SHL) {
		if (c == 8) {
			one(I_SWAB, &a);
			one(I_CLRB, &a);
		} else if (c <= 3)
			for (k = 0; k < c; k++)
				one(I_ASL, &a);
		else
			put(I_ASH, N(c), &a);
	} else if (i->op == SHR) {
		if (c <= 3)
			for (k = 0; k < c; k++)
				one(I_ASR, &a);
		else
			put(I_ASH, N(-c), &a);
	} else if (c == 1) {
		one(I_CLC, NO);
		one(I_ROR, &a);
	} else if (c == 8) {
		one(I_CLRB, &a);
		one(I_SWAB, &a);
	} else {
		put(I_ASH, N(-c), &a);
		put(I_BIC, N(-1 << (16 - c)), &a);
	}
}

/* If a commutative operation should start with its second operand. */
static int better(struct ins *i)
{
	int a = i->a, b = i->b;

	if (goal[i->d] && (goal[i->d] == i->a || goal[i->d] == i->b))
		return goal[i->d] == i->b;
	if (defof(b)->op == CW || defof(b)->op == LA && defof(b)->mk == 'g' || !single(b) || defof(b)->fl & FOLD)
		return 0;
	return !single(a) || defof(a)->fl & FOLD;
}

static void library(char *name, int regs)	/* a function of the library with its arguments in registers or on the stack */
{
	int n = put(I_JSR, opnd(M_IMM, sym(name, (int)strlen(name)), 0, 0), NO);

	mi[n].x = regs;
}

static void swap(struct ins *i)
{
	int a = i->a;

	i->a = i->b;
	i->b = a;
}

static void words(struct ins *i)
{
	struct opnd o, *q;

	switch (i->op) {
	case SHL: case SHR: case USR:
		shift(i);
		return;
	case DIV:
	case REM:
		put(I_MOV, w((int)i->a), R(R1));
		put(I_EXT, R(R1), R(R0));
		put(I_DIV, w((int)i->b), R(R0));
		put(I_MOV, R(i->op == DIV ? R0 : R1), to((int)i->d, 'w'));
		return;
	case UDV:
	case URM:
		put(I_MOV, w((int)i->a), R(R0));
		put(I_MOV, w((int)i->b), R(R1));
		library(i->op == UDV ? "~udiv" : "~urem", 3);
		put(I_MOV, R(R0), to((int)i->d, 'w'));
		return;
	case MUL:
		if (better(i))
			swap(i);
		q = w((int)i->a);
		ocopy(&o, to((int)i->d, 'w'));
		if (o.r >= VREG && ndef[i->d] == 1)
			vmask[o.r] &= 10;
		put(I_MOV, q, &o);
		put(I_MUL, w((int)i->b), &o);
		return;
	case ADD: case AND: case OR: case XOR:
		if (better(i))
			swap(i);
	}
	q = w((int)i->a);
	ocopy(&o, to((int)i->d, 'w'));
	put(I_MOV, q, &o);
	combine((int)i->op, (int)i->b, &o);
}

/* ---- Two words ---- */

/* The half o = o op b, for operations without a carry. */
static void half(int op, struct opnd *b_, struct opnd *o_)
{
	struct opnd b, o;
	int r;

	ocopy(&b, b_);
	ocopy(&o, o_);
	if (b.m == M_IMM && b.s == 0) {
		if (op == AND ? b.o == -1 : b.o == 0)
			return;
		if (op == AND) {
			if (b.o == 0)
				one(I_CLR, &o);
			else
				put(I_BIC, N(~b.o), &o);
			return;
		}
		if (op == XOR && b.o == -1) {
			one(I_COM, &o);
			return;
		}
	}
	if (op == OR) {
		put(I_BIS, &b, &o);
		return;
	}
	if (op == XOR && b.m == M_REG) {
		put(I_XOR, &b, &o);
		return;
	}
	r = newv(0);
	put(I_MOV, &b, R(r));
	if (op == AND)
		one(I_COM, R(r));
	put(op == AND ? I_BIC : I_XOR, R(r), &o);
}

/* The two words hi and lo: hi:lo = hi:lo op v. */
static void combinel(int op, int v, struct opnd *hi_, struct opnd *lo_)
{
	struct opnd hi, lo, *b;

	ocopy(&hi, hi_);
	ocopy(&lo, lo_);
	if (op != ADD && op != SUB) {
		half(op, l(v, 1), &lo);
		half(op, l(v, 0), &hi);
		return;
	}
	mi[put(op == ADD ? I_ADD : I_SUB, l(v, 1), &lo)].x = 1;
	one(op == ADD ? I_ADC : I_SBC, &hi);
	b = l(v, 0);
	if (b->m != M_IMM || b->o)
		put(op == ADD ? I_ADD : I_SUB, b, &hi);
}

static void pushl(int v)
{
	put(I_MOV, l(v, 1), opnd(M_PUSH, 0, 0, 0));
	put(I_MOV, l(v, 0), opnd(M_PUSH, 0, 0, 0));
}

static void popped(int n)	/* removes n bytes from the stack */
{
	if (n)
		put(I_ADDSP, N(n), NO);
}

static void fromcall(int v)
{
	put(I_MOV, R(R0), to(v, 'l'));
	put(I_MOV, R(R1), tolow(v));
}

static void shiftl(struct ins *i)
{
	int c = shiftcount((int)i->b), k, a = i->a, v = i->d, r;
	struct opnd hi, lo;

	if (c < 0 && i->op == USR) {
		r = newv(0);
		put(I_MOV, w((int)i->b), R(r));
		one(I_NEG, R(r));
		put(I_MOV, R(r), opnd(M_PUSH, 0, 0, 0));
		put(I_MOV, l(a, 0), R(R0));
		put(I_MOV, l(a, 1), R(R1));
		library("~ulsh", 3);
		popped(2);
		fromcall(v);
		return;
	}
	home(v, 'l');
	ocopy(&hi, R(half1[v]));
	ocopy(&lo, R(half2[v]));
	if (c >= 16 && i->op == SHL) {
		put(I_MOV, l(a, 1), &hi);
		if (c > 16)
			put(I_ASH, N(c - 16), &hi);
		one(I_CLR, &lo);
		return;
	}
	if (c >= 16) {
		put(I_MOV, l(a, 0), &lo);
		if (i->op == SHR)
			put(I_EXT, &lo, &hi);
		else
			one(I_CLR, &hi);
		if (c > 16) {
			put(I_ASH, N(16 - c), &lo);
			if (i->op == USR)
				put(I_BIC, N(-1 << (32 - c)), &lo);
		}
		return;
	}
	if (c >= 0 && c <= 3) {
		put(I_MOV, l(a, 0), &hi);
		put(I_MOV, l(a, 1), &lo);
		for (k = 0; k < c; k++)
			if (i->op == SHL) {
				one(I_ASL, &lo);
				one(I_ROL, &hi);
			} else {
				if (i->op == USR)
					one(I_CLC, NO);
				one(i->op == USR ? I_ROR : I_ASR, &hi);
				one(I_ROR, &lo);
			}
		return;
	}
	put(I_MOV, l(a, 0), R(R0));
	put(I_MOV, l(a, 1), R(R1));
	if (c >= 0) {
		put(I_ASHC, N(i->op == SHL ? c : -c), R(R0));
		if (i->op == USR)
			put(I_BIC, N(-1 << (16 - c)), R(R0));
	} else if (i->op == SHL)
		put(I_ASHC, w((int)i->b), R(R0));
	else {
		r = newv(0);
		put(I_MOV, w((int)i->b), R(r));
		one(I_NEG, R(r));
		put(I_ASHC, R(r), R(R0));
	}
	fromcall(v);
}

static void longs(struct ins *i)
{
	struct opnd hi, lo, *q;
	int v = i->d;

	switch (i->op) {
	case SHL: case SHR: case USR:
		shiftl(i);
		return;
	case MUL: case DIV: case REM: case UDV: case URM:
		pushl((int)i->b);
		pushl((int)i->a);
		library(i->op == MUL ? "~lmul" : i->op == DIV ? "~ldiv" : i->op == REM ? "~lrem" : i->op == UDV ? "~uldiv" : "~ulrem", 0);
		popped(8);
		fromcall(v);
		return;
	case WMUL:
		put(I_MOV, w((int)i->a), R(R0));
		put(I_MULP, w((int)i->b), R(R0));
		fromcall(v);
		return;
	case ADD: case AND: case OR: case XOR:
		if (better(i))
			swap(i);
	}
	home(v, 'l');
	ocopy(&hi, R(half1[v]));
	ocopy(&lo, R(half2[v]));
	q = l((int)i->a, 1);
	put(I_MOV, q, &lo);
	q = l((int)i->a, 0);
	put(I_MOV, q, &hi);
	combinel((int)i->op, (int)i->b, &hi, &lo);
}

/* ---- Conversions ---- */

static void mode(int op)
{
	put(op, NO, NO);
}

static void convert(struct ins *i)
{
	int a = i->a, v = i->d;
	struct opnd o, *q;

	switch (i->k) {
	case BW:
		q = w(a);
		put(I_MOVB, q, to(v, 'w'));
		return;
	case CW_:
		q = w(a);
		ocopy(&o, to(v, 'w'));
		put(I_MOV, q, &o);
		put(I_BIC, N(-256), &o);
		return;
	case WL:
	case UL:
		q = w(a);
		if (q->m == M_REG && def[a])
			half2[v] = q->r;
		else {
			half2[v] = newv(0);
			put(I_MOV, q, R(half2[v]));
		}
		if (i->k == UL)
			half1[v] = ZERO;
		else {
			half1[v] = newv(0);
			put(I_EXT, R(half2[v]), R(half1[v]));
		}
		return;
	case LW:
		q = l(a, 1);
		if (q->m == M_REG && def[a])
			half1[v] = q->r;
		else
			put(I_MOV, q, to(v, 'w'));
		return;
	case WD:
		put(I_MOVIF, w(a), to(v, 'd'));
		return;
	case UD:
		put(I_MOV, w(a), opnd(M_PUSH, 0, 0, 0));
		one(I_CLR, opnd(M_PUSH, 0, 0, 0));
		mode(I_SETL);
		put(I_MOVIF, opnd(M_POP, 0, 0, 0), to(v, 'd'));
		mode(I_SETI);
		return;
	case LD:
		if (defof(a)->op == LOAD && defof(a)->fl & FOLD)
			ocopy(&o, ea(defof(a), 0));
		else {
			pushl(a);
			ocopy(&o, opnd(M_POP, 0, 0, 0));
		}
		mode(I_SETL);
		put(I_MOVIF, &o, to(v, 'd'));
		mode(I_SETI);
		return;
	case ND:
		pushl(a);
		library("~ultof", 0);
		popped(4);
		put(I_MOVF, R(AC0), to(v, 'd'));
		return;
	case DW:
		q = dreg(a);
		put(I_MOVFI, q, to(v, 'w'));
		return;
	case DU:
		q = dreg(a);
		mode(I_SETL);
		put(I_MOVFI, q, opnd(M_PUSH, 0, 0, 0));
		mode(I_SETI);
		popped(2);
		put(I_MOV, opnd(M_POP, 0, 0, 0), to(v, 'w'));
		return;
	case DL:
		q = dreg(a);
		mode(I_SETL);
		put(I_MOVFI, q, opnd(M_PUSH, 0, 0, 0));
		mode(I_SETI);
		put(I_MOV, opnd(M_POP, 0, 0, 0), to(v, 'l'));
		put(I_MOV, opnd(M_POP, 0, 0, 0), tolow(v));
		return;
	case DN: {
		/* a number from 2**31 on has no form with sign: subtract that, and set the bit again */
		int big, rest, f = dreg(a)->r, t = newv(1), h = newv(0);

		home(v, 'l');
		put(I_MOVF, R(f), R(t));
		one(I_CLR, R(h));
		put(I_CMPF, N(050000), R(t));	/* 2**31 - t */
		mode(I_CFCC);
		big = newblk();
		rest = newblk();
		bl[rest].next = bl[cb].next;
		bl[big].next = rest;
		bl[cb].next = big;
		bl[big].order = bl[rest].order = 1;
		bl[big].depth = bl[rest].depth = bl[cb].depth;
		a = put(I_J, NO, opnd(M_NONE, 0, 0, rest));
		mi[a].x = GT;
		put(I_JMP, NO, opnd(M_NONE, 0, 0, big));
		cb = big;
		put(I_SUBF, N(050000), R(t));
		put(I_MOV, N(-32768), R(h));
		put(I_JMP, NO, opnd(M_NONE, 0, 0, rest));
		cb = rest;
		mode(I_SETL);
		put(I_MOVFI, R(t), opnd(M_PUSH, 0, 0, 0));
		mode(I_SETI);
		put(I_MOV, opnd(M_POP, 0, 0, 0), R(half1[v]));
		put(I_MOV, opnd(M_POP, 0, 0, 0), R(half2[v]));
		put(I_ADD, R(h), R(half1[v]));
		return;
	}
	case DF:
		q = dreg(a);
		put(I_MOVFO, q, opnd(M_PUSH, 0, 0, 0));
		put(I_MOVOF, opnd(M_POP, 0, 0, 0), to(v, 'd'));
	}
}

/* ---- Jumps ---- */

static void jump(int cond, int b)
{
	mi[put(I_J, NO, opnd(M_NONE, 0, 0, b))].x = cond;
}

static void go(int b)
{
	put(I_JMP, NO, opnd(M_NONE, 0, 0, b));
}

static int nosign(int k)	/* the condition for bytes without sign, or for the low word of a long */
{
	return k >= LT && k <= GE ? k + LO - LT : k;
}

static void compareset(struct opnd *a_, struct opnd *b_, int byte)
{
	struct opnd a, b;

	ocopy(&a, a_);
	ocopy(&b, b_);
	if (b.m == M_IMM && b.s == 0 && b.o == 0)
		one(byte ? I_TSTB : I_TST, &a);
	else
		put(byte ? I_CMPB : I_CMP, &a, &b);
}

static void branch(struct ins *i)
{
	struct ins *x = defof((int)i->a), *y = defof((int)i->b);
	int k = i->k, yes = i->x, no = i->mo, r;
	struct opnd *q;
	static char swapped[] = {EQ, NE, GT, GE, LT, LE, HI, HS, LO, LS};

	if (i->t == 'w') {
		if (i->mb)
			one(I_TST, ea(&in[i->mb], 0));
		else if (x->fl & LATE && x->op == AND) {
			y = defof((int)x->a);
			if (y->fl & FOLD && y->op == LOAD && y->t != 'w')
				put(I_BITB, w((int)x->b), ea(y, 0));
			else {
				q = w((int)x->b);
				put(I_BIT, q, w((int)x->a));
			}
		} else if (x->fl & LATE) {
			q = w((int)x->a);
			compareset(q, N((i16)(y->mo & 0377)), 1);
			if (x->k == CW_)
				k = nosign(k);
		} else if (x->op == LOAD && x->fl & FOLD && x->t != 'w') {
			compareset(ea(x, 0), y->op == CW ? N(y->mo & 0377) : ea(y, 0), 1);
			if (x->t == 'u')
				k = nosign(k);
		} else {
			q = w((int)i->a);
			compareset(q, w((int)i->b), 0);
		}
	} else if (i->t == 'l') {
		if (y->op == CL && y->mo == 0 && y->x == 0 && (k == LT || k == GE))
			one(I_TST, l((int)i->a, 0));
		else if (y->op == CL && y->mo == 0 && y->x == 0 && k <= NE && !(x->op == LOAD && x->fl & FOLD)) {
			q = l((int)i->a, 0);
			if (q->m == M_IMM)
				one(I_TST, l((int)i->a, 1));
			else {
				r = newv(0);
				put(I_MOV, q, R(r));
				put(I_BIS, l((int)i->a, 1), R(r));
				one(I_TST, R(r));
			}
		} else {
			q = l((int)i->a, 0);
			compareset(q, l((int)i->b, 0), 0);
			if (k > NE)
				jump(k == LT || k == LE ? LT : k == GT || k == GE ? GT : k == LO || k == LS ? LO : HI, yes);
			jump(NE, k == NE ? yes : no);
			q = l((int)i->a, 1);
			compareset(q, l((int)i->b, 1), 0);
			k = nosign(k);
		}
	} else {
		if (y->op == CD && (dcon[y->x][0] & 077600) == 0)
			one(I_TSTF, d((int)i->a));
		else {
			q = d((int)i->b);
			if (q->m == M_REG && d((int)i->a)->m != M_REG)
				put(I_CMPF, d((int)i->a), q);
			else {
				q = dreg((int)i->a);
				put(I_CMPF, d((int)i->b), q);
				k = swapped[k];
			}
		}
		mode(I_CFCC);
	}
	jump(k, yes);
	go(no);
}

/* ---- A switch ---- */

static struct cs { i16 v, l; } *cases;

/* The cases from a to b - 1 in their order: one after the other, or two halves. */
static void range(int r, int a, int b, int other)
{
	int m, n;

	if (b - a <= 4) {
		for (; a < b; a++) {
			compareset(R(r), N(cases[a].v), 0);
			jump(EQ, cases[a].l);
		}
		go(other);
		return;
	}
	m = (a + b) / 2;
	n = newblk();
	bl[n].next = bl[cb].next;
	bl[cb].next = n;
	bl[n].order = 1;
	bl[n].depth = bl[cb].depth;
	compareset(R(r), N(cases[m].v), 0);
	jump(EQ, cases[m].l);
	jump(GT, n);
	range(r, a, m, other);
	cb = n;
	range(r, m + 1, b, other);
}

static void switch_(struct ins *i)
{
	int n = pool[i->mo], k, m, r = wreg((int)i->a);
	i16 v, x;

	if (cases == 0)
		cases = (struct cs *)table(260, 4);
	if (n > 256)
		giveup();
	for (k = 0; k < n; k++) {
		v = pool[i->mo + 2 * k + 1];
		x = pool[i->mo + 2 * k + 2];
		for (m = k; m > 0 && cases[m - 1].v > v; m--) {
			cases[m].v = cases[m - 1].v;
			cases[m].l = cases[m - 1].l;
		}
		cases[m].v = v;
		cases[m].l = x;
	}
	if (n >= 5 && (i32)cases[n - 1].v - cases[0].v < (i32)3 * n) {
		k = newv(0);
		put(I_MOV, R(r), R(k));
		if (cases[0].v)
			put(I_SUB, N(cases[0].v), R(k));
		put(I_CMP, R(k), N(cases[n - 1].v - cases[0].v));
		jump(HI, i->x);
		m = put(I_SWITCH, R(k), NO);
		mi[m].d.o = poolget(cases[n - 1].v - cases[0].v + 2);	/* the number of targets, and the targets */
		pool[mi[m].d.o] = cases[n - 1].v - cases[0].v + 1;
		for (r = 0, k = 0; k < n; k++) {
			for (; r < cases[k].v - cases[0].v; r++)
				pool[mi[m].d.o + 1 + r] = i->x;
			pool[mi[m].d.o + 1 + r++] = cases[k].l;
		}
		return;
	}
	range(r, 0, n, i->x);
}

/* ---- Copies of memory ---- */

static void copywords(struct opnd *from_, struct opnd *to_, int n)
{
	struct opnd a, b;
	int r;

	ocopy(&a, from_);
	ocopy(&b, to_);
	if (n <= 16) {
		for (; n > 0; n -= 2) {
			put(n == 1 ? I_MOVB : I_MOV, &a, &b);
			a.o += 2;
			b.o += 2;
		}
		return;
	}
	address(&a, R(R1));
	if (b.m == M_TOP)
		one(I_MOVSP, R(R0));
	else
		address(&b, R(R0));
	r = newv(0);
	put(I_MOV, N(n / 2), R(r));
	mi[put(I_COPY, R(r), NO)].x = n & 1;
}

static void clear(struct ins *i)
{
	struct opnd *o, a;
	int n = i->x ? (u16)i->x : sl[i->mb].size, r;

	if (n <= 12) {
		for (r = 0; n > 0; n -= 2, r += 2) {
			o = ea(i, r);
			one(n == 1 ? I_CLRB : I_CLR, o);
		}
		return;
	}
	ocopy(&a, ea(i, 0));
	address(&a, R(R0));
	r = newv(0);
	put(I_MOV, N((u16)n / 2), R(r));
	mi[put(I_CLEAR, R(r), NO)].x = n & 1;
}

/* ---- All instructions ---- */

static int pushed, top;		/* since the last call: the bytes on the stack, and if the free word at its end has one */

static void push(struct opnd *o)
{
	if (pushed == 0) {
		top = 1;
		put(I_MOV, o, opnd(M_TOP, 0, 0, 0));
	} else
		put(I_MOV, o, opnd(M_PUSH, 0, 0, 0));
	pushed += 2;
}

static void store(struct ins *i)
{
	struct ins *x = defof((int)i->a);
	struct opnd a, b, *q;
	int v = i->a, t = i->t;

	if (x->fl & LATE) {
		ocopy(&a, ea(i, 0));
		if (t == 'l') {
			ocopy(&b, ea(i, 2));
			combinel((int)x->op, (int)x->b, &a, &b);
		} else if (x->op == SHL)
			one(t == 'w' ? I_ASL : I_ASLB, &a);
		else if (x->op == SHR)
			one(I_ASR, &a);
		else if (x->op == NEG)
			one(t == 'w' ? I_NEG : I_NEGB, &a);
		else if (x->op == COM)
			one(t == 'w' ? I_COM : I_COMB, &a);
		else if (t == 'w')
			combine((int)x->op, (int)x->b, &a);
		else if (x->op == ADD)
			one(defof((int)x->b)->mo == 1 ? I_INCB : I_DECB, &a);
		else if (x->op == OR)
			put(I_BISB, w((int)x->b), &a);
		else if (defof((int)x->b)->op == CW)
			put(I_BICB, N(~defof((int)x->b)->mo & 0377), &a);
		else {
			v = newv(0);
			put(I_MOV, w((int)x->b), R(v));
			one(I_COM, R(v));
			put(I_BICB, R(v), &a);
		}
		return;
	}
	switch (t) {
	case 'w':
		q = w(v);
		put(I_MOV, q, ea(i, 0));
		return;
	case 'l':
		q = l(v, 0);
		put(I_MOV, q, ea(i, 0));
		q = l(v, 1);
		put(I_MOV, q, ea(i, 2));
		return;
	case 'f':
		q = dreg(v);
		put(I_MOVFO, q, ea(i, 0));
		return;
	case 'd':
		if (x->op == CD && (dcon[x->x][0] & 077600) == 0) {
			one(I_CLRF, ea(i, 0));
			return;
		}
		q = dreg(v);
		put(I_MOVF, q, ea(i, 0));
		return;
	}
	q = x->op == CW ? N(x->mo & 0377) : w(v);
	put(I_MOVB, q, ea(i, 0));
}

static void item(int n)
{
	struct ins *i = &in[n];
	struct opnd *q, o;
	int v = i->d, t = i->t, k;

	switch (i->op) {
	case LA:
		if (v == 0 || i->mk == 'g')
			return;
		q = ea(i, 0);
		address(q, to(v, 'w'));
		return;
	case LOAD:
		if (i->fl & FOLD)
			return;
		q = ea(i, 0);
		if (t == 'u') {
			ocopy(&o, q);
			one(I_CLR, to(v, 'w'));
			k = put(I_BISB, &o, to(v, 'w'));
		} else if (t == 'l') {
			k = put(I_MOV, q, to(v, 'l'));
			q = ea(i, 2);
			mi[k].x = i->fl & VOLATILE;
			k = put(I_MOV, q, tolow(v));
		} else
			k = put(t == 'w' ? I_MOV : t == 'b' ? I_MOVB : t == 'f' ? I_MOVOF : I_MOVF, q, to(v, t == 'w' || t == 'b' ? 'w' : 'd'));
		mi[k].x = i->fl & VOLATILE;	/* it stays without a use */
		return;
	case STORE:
		store(i);
		return;
	case COPY:
		ocopy(&o, ea(&in[i->a], 0));
		copywords(&o, ea(i, 0), (int)(u16)i->x);
		return;
	case CLEAR:
		clear(i);
		return;
	case CV:
		if (!(i->fl & LATE))
			convert(i);
		return;
	case MV:
		if (t == 'l') {
			q = l((int)i->a, 0);
			put(I_MOV, q, to(v, 'l'));
			q = l((int)i->a, 1);
			put(I_MOV, q, tolow(v));
		} else if (t == 'd') {
			q = d((int)i->a);
			put(I_MOVF, q, to(v, 'd'));
		} else {
			q = w((int)i->a);
			put(I_MOV, q, to(v, 'w'));
		}
		return;
	case NEG:
	case COM:
		if (i->fl & LATE)
			return;
		if (t == 'd') {
			q = d((int)i->a);
			put(I_MOVF, q, to(v, 'd'));
			one(I_NEGF, to(v, 'd'));
		} else if (t == 'w') {
			q = w((int)i->a);
			put(I_MOV, q, to(v, 'w'));
			one(i->op == NEG ? I_NEG : I_COM, to(v, 'w'));
		} else {
			q = l((int)i->a, 0);
			put(I_MOV, q, to(v, 'l'));
			q = l((int)i->a, 1);
			put(I_MOV, q, tolow(v));
			one(i->op == NEG ? I_NEG : I_COM, to(v, 'l'));
			one(i->op == NEG ? I_NEG : I_COM, tolow(v));
			if (i->op == NEG)
				one(I_SBC, to(v, 'l'));
		}
		return;
	case PUSH:
		if (t == 'w')
			push(w((int)i->a));
		else if (t == 'l') {
			push(l((int)i->a, 1));
			push(l((int)i->a, 0));
		} else {
			q = dreg((int)i->a);
			put(I_MOVF, q, opnd(M_PUSH, 0, 0, 0));
			pushed += 8;
		}
		return;
	case PUSHM:
		k = (u16)i->x;
		pushed += k;
		if (k <= 16) {
			for (k -= 2; k >= 0; k -= 2) {
				q = ea(i, k);
				put(I_MOV, q, opnd(M_PUSH, 0, 0, 0));
			}
			return;
		}
		popped(-k);
		ocopy(&o, ea(i, 0));
		copywords(&o, opnd(M_TOP, 0, 0, 0), k);
		return;
	case CALL:
	case CALLI:
		if (i->op == CALL)
			ocopy(&o, opnd(M_IMM, (int)i->ms, 0, 0));
		else
			ocopy(&o, w((int)i->a));
		put(I_JSR, &o, NO);
		popped(i->x - 2 * top);
		pushed = top = 0;
		if (t == 'v' || cnt[v] == 0)
			return;
		if (t == 'd')
			put(I_MOVF, R(AC0), to(v, 'd'));
		else if (t == 'l')
			fromcall(v);
		else
			put(I_MOV, R(R0), to(v, 'w'));
		return;
	case BR:
		branch(i);
		return;
	case JP:
		go(i->x);
		return;
	case SW:
		switch_(i);
		return;
	case RET:
		k = 0;
		if (t == 'd') {
			q = d((int)i->a);
			put(I_MOVF, q, R(AC0));
			k = 4;
		} else if (t == 'l') {
			q = l((int)i->a, 0);
			put(I_MOV, q, R(R0));
			q = l((int)i->a, 1);
			put(I_MOV, q, R(R1));
			k = 3;
		} else if (t != 'v') {
			q = w((int)i->a);
			put(I_MOV, q, R(R0));
			k = 1;
		}
		mi[put(I_RET, NO, NO)].x = k;
		return;
	case RETM:
		sl[0].size = i->x;	/* emit() makes the area */
		ocopy(&o, ea(i, 0));
		copywords(&o, opnd(M_MEM, 0, B_RET, 0), (int)(u16)i->x);
		put(I_LEA, opnd(M_MEM, 0, B_RET, 0), R(R0));
		mi[put(I_RET, NO, NO)].x = 1;
		return;
	case CW: case CL: case CD: case UNDEF: case NOP:
		return;
	}
	if (i->fl & LATE)
		return;
	if (t == 'w')
		words(i);
	else if (t == 'l')
		longs(i);
	else {
		if ((i->op == ADD || i->op == MUL) && better(i))
			swap(i);
		q = d((int)i->a);
		ocopy(&o, to(v, 'd'));
		put(I_MOVF, q, &o);
		put(i->op == ADD ? I_ADDF : i->op == SUB ? I_SUBF : i->op == MUL ? I_MULF : I_DIVF, d((int)i->b), &o);
	}
}

/* ---- A function ---- */

static void counts(void)
{
	int n;
	struct ins *i;

	argtaken = 0;
	for (n = 1; n < nsl; n++)
		sl[n].fl = 0;
	for (n = 1; n < nin; n++) {
		i = &in[n];
		if (isvalue(n) && i->d) {
			if ((int)i->d >= maxin)
				giveup();
			def[i->d] = ndef[i->d] ? 0 : n;
			ndef[i->d] = ndef[i->d] ? 2 : 1;
		}
		if (i->op != COPY) {
			if (cnt[i->a] < 255)
				cnt[i->a]++;
			if (cnt[i->b] < 255)
				cnt[i->b]++;
		}
		if (i->mk == 'v' && cnt[i->mb] < 255)
			cnt[i->mb]++;
		if (i->op == MV)
			goal[i->a] = i->d;
		/* an address in a value can be anywhere */
		if (i->op == LA && i->d) {
			if (i->mk == 's')
				sl[i->mb].fl |= TAKEN;
			else if (i->mk == 'p')
				argtaken = 1;
		}
	}
	def[0] = 0;
}

void freesel(void)
{
	free((char *)ndef);
	free((char *)cnt);
	free((char *)goal);
	free((char *)half2);
	free((char *)half1);
	free((char *)def);
	def = 0;
}

void select_(void)
{
	int b, n, next;

	if (def)
		freesel();	/* the last function was too large */
	def = (u16 *)table(maxin, 2);
	half1 = (u16 *)table(maxin, 2);
	half2 = (u16 *)table(maxin, 2);
	goal = (u16 *)table(maxin, 2);
	cnt = (u8 *)table(maxin, 1);
	ndef = (u8 *)table(maxin, 1);
	if (mi == 0) {
		vmask = (u8 *)table(MAXV, 1);
		mi = (struct mi *)table(MAXMI, (int)sizeof(struct mi));
		mfirst = (u16 *)table(maxbl, 2);
		mlast = (u16 *)table(maxbl, 2);
	}
	nmi = 1;
	nv = VREG;
	memset((char *)mfirst, 0, maxbl * 2);
	memset((char *)mlast, 0, maxbl * 2);
	counts();
	pushed = top = 0;
	sl[0].size = 0;
	for (b = 1; b; b = bl[b].next)
		if (bl[b].order)
			lookahead(b);
	for (b = 1; b; b = next) {
		next = bl[b].next;
		if (!bl[b].order)
			continue;
		cb = b;
		for (n = bl[b].first; n; n = in[n].next)
			item(n);
	}
	freesel();
	freeins();
}
