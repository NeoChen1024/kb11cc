/* From the lines of a function to instructions of the PDP-11. */
#include "k4.h"

static u16 *half1, *half2;	/* the registers of a value; the high and the low half of a long */
#define ZERO 1			/* in half1, half2: 0 */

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

/* The most common operands. A call with one argument needs less text. */
static struct opnd *R(int r)
{
	return opnd(M_REG, 0, r, 0);
}

static struct opnd *number(int n)
{
	return opnd(M_IMM, 0, 0, n);
}

static struct opnd *stacktop(int m)	/* M_PUSH, M_POP or M_TOP */
{
	return opnd(m, 0, 0, 0);
}

void ocopy(struct opnd *to, struct opnd *from)
{
	to->m = from->m;
	to->s = from->s;
	to->r = from->r;
	to->o = from->o;
}

static struct mi nothing;
u8 *mline;

static int fill(int op, struct opnd *s, struct opnd *d)
{
	struct mi *i;

	if (nmi >= MAXMI)
		giveup();
	i = &mi[nmi];
	*i = nothing;
	if (mline)
		mline[nmi] = srcline;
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

	if (mline)
		mline[n] = mline[at];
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
#define N(n) number((int)(n))
#define R0 0
#define R1 1
#define AC0 8

static void mov(struct opnd *s, struct opnd *d)
{
	put(I_MOV, s, d);
}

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

static struct opnd *ea(struct ins *i, int more);
int argregs, argplace;
static int argvalue[2];		/* the arguments that come in registers */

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
	mov(o, R(r));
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
		return sl[v].fl & INREG ? R((int)sl[v].size) : opnd(M_MEM, v, B_SLOT, o);
	if (k == 'p') {
		if (o >= 2 * argregs)
			return opnd(M_MEM, 0, B_ARG, o - 2 * argregs);
		return piece ? opnd(M_MEM, 0, B_HOME, o - argplace) : R(argvalue[o / 2]);
	}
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
		mov(R(a.r), to_);
		if (a.s || a.o)
			put(I_ADD, opnd(M_IMM, a.s, 0, a.o), to_);
	} else if (a.r == B_SYM)
		mov(opnd(M_IMM, a.s, 0, a.o), to_);
	else
		put(I_LEA, &a, to_);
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
		mov(w(v), R(r));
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
		mov(w((int)i->a), R(R1));
		one(I_CLR, R(R0));
		r = newv(0);
		mov(w((int)i->b), R(r));
		one(I_NEG, R(r));
		put(I_ASHC, R(r), R(R0));
		mov(R(R1), to((int)i->d, 'w'));
		return;
	}
	q = w((int)i->a);
	ocopy(&a, to((int)i->d, 'w'));
	mov(q, &a);
	if (c < 0) {
		if (i->op == SHL)
			put(I_ASH, w((int)i->b), &a);
		else {
			r = newv(0);
			mov(w((int)i->b), R(r));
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
		if (c == 15) {
			/* the sign: a copy that is not necessary goes away */
			mdrop(cb, (int)mlast[cb]);
			put(I_EXT, q, &a);
		} else if (c <= 3)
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
	case HSB:
		q = w((int)i->a);
		ocopy(&o, to((int)i->d, 'w'));
		mov(q, &o);
		mi[put(I_SUB, w((int)i->b), &o)].x = 1;		/* `ror` needs the carry */
		put(I_ROR, NO, &o);
		return;
	case SHL: case SHR: case USR:
		shift(i);
		return;
	case DIV:
	case REM:
		mov(w((int)i->a), R(R1));
		put(I_EXT, R(R1), R(R0));
		put(I_DIV, w((int)i->b), R(R0));
		mov(R(i->op == DIV ? R0 : R1), to((int)i->d, 'w'));
		return;
	case UDV:
	case URM:
		mov(w((int)i->a), R(R0));
		mov(w((int)i->b), R(R1));
		library(i->op == UDV ? "~udiv" : "~urem", 3);
		mov(R(R0), to((int)i->d, 'w'));
		return;
	case MUL:
		if (better(i))
			swap(i);
		q = w((int)i->a);
		ocopy(&o, to((int)i->d, 'w'));
		if (o.r >= VREG && ndef[i->d] == 1)
			vmask[o.r] &= 10;
		mov(q, &o);
		put(I_MUL, w((int)i->b), &o);
		return;
	case ADD: case AND: case OR: case XOR:
		if (better(i))
			swap(i);
	}
	q = w((int)i->a);
	ocopy(&o, to((int)i->d, 'w'));
	mov(q, &o);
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
	mov(&b, R(r));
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
	/* v can be the same place as hi:lo with another name. So the carry, which changes hi, comes last */
	b = l(v, 0);
	if (b->m != M_IMM || b->o)
		put(op == ADD ? I_ADD : I_SUB, b, &hi);
	mi[put(op == ADD ? I_ADD : I_SUB, l(v, 1), &lo)].x = 1;
	one(op == ADD ? I_ADC : I_SBC, &hi);
}

static void pushl(int v)
{
	mov(l(v, 1), stacktop(M_PUSH));
	mov(l(v, 0), stacktop(M_PUSH));
}

static void popped(int n)	/* removes n bytes from the stack */
{
	if (n)
		put(I_ADDSP, N(n), NO);
}

static void fromcall(int v)
{
	mov(R(R0), to(v, 'l'));
	mov(R(R1), tolow(v));
}

static void shiftl(struct ins *i)
{
	int c = shiftcount((int)i->b), k, a = i->a, v = i->d, r;
	struct opnd hi, lo;

	if (c < 0 && i->op == USR) {
		r = newv(0);
		mov(w((int)i->b), R(r));
		one(I_NEG, R(r));
		mov(R(r), stacktop(M_PUSH));
		mov(l(a, 0), R(R0));
		mov(l(a, 1), R(R1));
		library("~ulsh", 3);
		popped(2);
		fromcall(v);
		return;
	}
	home(v, 'l');
	ocopy(&hi, R(half1[v]));
	ocopy(&lo, R(half2[v]));
	if (c >= 16 && i->op == SHL) {
		mov(l(a, 1), &hi);
		if (c > 16)
			put(I_ASH, N(c - 16), &hi);
		one(I_CLR, &lo);
		return;
	}
	if (c >= 16) {
		if (c == 31 && i->op == SHR) {
			put(I_EXT, l(a, 0), &hi);
			mov(&hi, &lo);
			return;
		}
		mov(l(a, 0), &lo);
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
		mov(l(a, 0), &hi);
		mov(l(a, 1), &lo);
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
	mov(l(a, 0), R(R0));
	mov(l(a, 1), R(R1));
	if (c >= 0) {
		put(I_ASHC, N(i->op == SHL ? c : -c), R(R0));
		if (i->op == USR)
			put(I_BIC, N(-1 << (16 - c)), R(R0));
	} else if (i->op == SHL)
		put(I_ASHC, w((int)i->b), R(R0));
	else {
		r = newv(0);
		mov(w((int)i->b), R(r));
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
		mov(w((int)i->a), R(R0));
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
	mov(q, &lo);
	q = l((int)i->a, 0);
	mov(q, &hi);
	combinel((int)i->op, (int)i->b, &hi, &lo);
}

/* ---- Conversions ---- */

static void mode(int op)
{
	put(op, NO, NO);
}

static void fromdouble(struct ins *i)
{
	int a = i->a, v = i->d;
	struct opnd *q;

	switch (i->k) {
	case DW:
		q = dreg(a);
		put(I_MOVFI, q, to(v, 'w'));
		return;
	case DU:
		q = dreg(a);
		mode(I_SETL);
		put(I_MOVFI, q, stacktop(M_PUSH));
		mode(I_SETI);
		popped(2);
		mov(stacktop(M_POP), to(v, 'w'));
		return;
	case DL:
		q = dreg(a);
		mode(I_SETL);
		put(I_MOVFI, q, stacktop(M_PUSH));
		mode(I_SETI);
		mov(stacktop(M_POP), to(v, 'l'));
		mov(stacktop(M_POP), tolow(v));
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
		mov(N(-32768), R(h));
		put(I_JMP, NO, opnd(M_NONE, 0, 0, rest));
		cb = rest;
		mode(I_SETL);
		put(I_MOVFI, R(t), stacktop(M_PUSH));
		mode(I_SETI);
		mov(stacktop(M_POP), R(half1[v]));
		mov(stacktop(M_POP), R(half2[v]));
		put(I_ADD, R(h), R(half1[v]));
		return;
	}
	case DF:
		/* to a register, this only rounds: the low half becomes 0 */
		q = dreg(a);
		put(I_MOVFO, q, to(v, 'd'));
	}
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
		mov(q, &o);
		put(I_BIC, N(-256), &o);
		return;
	case WL:
	case UL:
		q = w(a);
		if (q->m == M_REG && def[a])
			half2[v] = q->r;
		else {
			half2[v] = newv(0);
			mov(q, R(half2[v]));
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
			mov(q, to(v, 'w'));
		return;
	case WD:
		put(I_MOVIF, w(a), to(v, 'd'));
		return;
	case UD:
		mov(w(a), stacktop(M_PUSH));
		one(I_CLR, stacktop(M_PUSH));
		mode(I_SETL);
		put(I_MOVIF, stacktop(M_POP), to(v, 'd'));
		mode(I_SETI);
		return;
	case LD:
		if (defof(a)->op == LOAD && defof(a)->fl & FOLD)
			ocopy(&o, ea(defof(a), 0));
		else {
			pushl(a);
			ocopy(&o, stacktop(M_POP));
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
	default:
		fromdouble(i);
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

/*
 * `x - c` is the last instruction, and the branch i compares x with c or c - 1: the subtraction has set the flags for this,
 * as in `while (n--)`. The result is the condition, or -1.
 */
static int counting(struct ins *i, int c)
{
	struct mi *m = &mi[mlast[cb]];
	struct ins *p_ = &in[i->prev];
	int k = i->k, n;

	while (p_->op == CW && p_->prev)
		p_ = &in[p_->prev];
	if (p_->op != ADD || p_->t != 'w' || p_->a != i->a || defof((int)p_->b)->op != CW || p_->fl & (LATE | FOLD))
		return -1;
	n = -defof((int)p_->b)->mo;
	if (n <= 0 || mlast[cb] == 0 || m->op != I_ADD || m->d.m != M_REG || m->d.r != half1[p_->d] || !(m->s.m == M_IMM && m->s.s == 0 && m->s.o == -n))
		return -1;
	if (c == n - 1) {
		if (k <= NE && n == 1)
			k = k == EQ ? LO : HS;
		else if (k == GT)
			k = GE;
		else if (k == LE)
			k = LT;
		else
			return -1;
	} else if (c != n || k >= LO)
		return -1;
	if (k >= LO) {
		m->op = I_SUB;		/* `dec` does not set the carry */
		m->s.o = n;
		m->x = 1;
	}
	return k;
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
			compareset(ea(x, 0), y->op == CW ? N(y->mo & 0377) : y->fl & FOLD ? ea(y, 0) : w((int)i->b), 1);
			if (x->t == 'u')
				k = nosign(k);
		} else if (y->op == CW && (r = counting(i, y->mo)) >= 0)
			k = r;
		else {
			q = w((int)i->a);
			compareset(q, w((int)i->b), 0);
			/* pairs() needs to know that nothing uses the value behind its test, and that it was in the memory */
			if (x->op == LOAD && x->t == 'b' && cnt[i->a] == 2 && mi[mlast[cb]].op == I_TST)
				mi[mlast[cb]].x = 1;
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
				mov(q, R(r));
				put(I_BIS, l((int)i->a, 1), R(r));
				one(I_TST, R(r));
			}
		} else {
			q = l((int)i->a, 0);
			compareset(q, l((int)i->b, 0), 0);
			/* no high half is lower than 0 */
			if (k > NE && !((k == LO || k == LS) && y->op == CL && y->x == 0))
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
			struct opnd *p = d((int)i->a);

			q = d((int)i->b);
			if (q->m == M_REG && p->m != M_REG)
				put(I_CMPF, p, q);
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

static void enterpiece(struct ins *i)
{
	int k, m = put(I_SWITCH, NO, NO), n = pool[i->mo], to = poolget(n + 1);

	entries = i->mo;
	mi[m].d.o = to;
	pool[to] = n;
	for (k = 1; k <= n; k++)
		pool[to + k] = pool[entries + 2 * k];
}

static void switch_(struct ins *i)
{
	int n = pool[i->mo], k, m, r;
	i16 v, x;

	if (i->a == 0) {
		enterpiece(i);
		return;
	}
	r = wreg((int)i->a);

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
		mov(R(r), R(k));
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
	mov(N(n / 2), R(r));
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
	mov(N((u16)n / 2), R(r));
	mi[put(I_CLEAR, R(r), NO)].x = n & 1;
}

/* ---- All instructions ---- */

static int pushed, top;		/* since the last call: the bytes on the stack, and if the free word at its end has one */

static void pushes(int op, struct opnd *o)
{
	if (pushed == 0)
		top = 1;
	put(op, o, stacktop(pushed ? M_PUSH : M_TOP));
	pushed += 2;
}

static void push(struct opnd *o)
{
	pushes(I_MOV, o);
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
			mov(w((int)x->b), R(v));
			one(I_COM, R(v));
			put(I_BICB, R(v), &a);
		}
		return;
	}
	switch (t) {
	case 'w':
		q = w(v);
		mov(q, ea(i, 0));
		return;
	case 'l':
		q = l(v, 0);
		mov(q, ea(i, 0));
		q = l(v, 1);
		mov(q, ea(i, 2));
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

static void load(struct ins *i)
{
	struct opnd *q, o;
	int v = i->d, t = i->t, k;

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
}

static void one_(struct ins *i)		/* MV, NEG, COM */
{
	struct opnd *q;
	int v = i->d, t = i->t, op = i->op == NEG ? I_NEG : I_COM;

	if (t == 'l') {
		q = l((int)i->a, 0);
		mov(q, to(v, 'l'));
		q = l((int)i->a, 1);
		mov(q, tolow(v));
	} else if (t == 'd') {
		q = d((int)i->a);
		put(I_MOVF, q, to(v, 'd'));
	} else {
		q = w((int)i->a);
		mov(q, to(v, 'w'));
	}
	if (i->op == MV)
		return;
	one(t == 'd' ? I_NEGF : op, to(v, t));
	if (t != 'l')
		return;
	one(op, tolow(v));
	if (op == I_NEG)
		one(I_SBC, to(v, 'l'));
}

/* The arguments for registers of the next call. A register can change up to there, so each one is a new value. */
static struct opnd passed[2];

static int forregister(struct ins *i)		/* PUSH: 1 if the function wants this argument in a register */
{
	int n = i->next, k = 0;
	struct opnd *q;

	for (; n && in[n].op != CALL && in[n].op != CALLI; n = in[n].next)
		if (in[n].op == PUSH || in[n].op == PUSHM)
			k++;
	if (n == 0 || in[n].op == CALLI || k >= INREGS(syms[in[n].ms]))
		return 0;
	q = w((int)i->a);
	if (q->m == M_IMM)
		ocopy(&passed[k], q);
	else {
		ocopy(&passed[k], R(newv(0)));
		mov(q, &passed[k]);
	}
	return 1;
}

static void argument(struct ins *i)		/* PUSH, PUSHM */
{
	struct opnd *q, o;
	int t = i->t, k;

	if (i->op == PUSH) {
		if (t == 'w' && forregister(i))
			return;
		q = 0;
		if (tight && t == 'w' && defof((int)i->a)->op == LA && defof((int)i->a)->mk == 's' && single((int)i->a))
			q = ea(defof((int)i->a), 0);
		if (q && q->m == M_MEM)
			pushes(I_LEA, q);	/* without a register */
		else if (t == 'w')
			push(w((int)i->a));
		else if (t == 'l') {
			push(l((int)i->a, 1));
			push(l((int)i->a, 0));
		} else {
			q = dreg((int)i->a);
			put(I_MOVF, q, stacktop(M_PUSH));
			pushed += 8;
		}
		return;
	}
	k = (u16)i->x;
	pushed += k;
	if (k <= 16) {
		for (k -= 2; k >= 0; k -= 2) {
			q = ea(i, k);
			mov(q, stacktop(M_PUSH));
		}
		return;
	}
	popped(-k);
	ocopy(&o, ea(i, 0));
	copywords(&o, stacktop(M_TOP), k);
}

static void call(struct ins *i)
{
	struct opnd o;
	int v = i->d, t = i->t, regs = 0, k;

	if (i->op == CALL) {
		regs = INREGS(syms[i->ms]);
		ocopy(&o, opnd(M_IMM, (int)i->ms, 0, 0));
		for (k = 0; k < regs; k++)
			mov(&passed[k], R(k));
	} else
		ocopy(&o, w((int)i->a));
	mi[put(I_JSR, &o, NO)].x = regs == 2 ? 3 : regs;
	popped(i->x - 2 * (top + regs));
	pushed = top = 0;
	if (t == 'v' || cnt[v] == 0)
		return;
	if (t == 'd')
		put(I_MOVF, R(AC0), to(v, 'd'));
	else if (t == 'l')
		fromcall(v);
	else
		mov(R(R0), to(v, 'w'));
}

static void result(struct ins *i)		/* RET, RETM */
{
	struct opnd *q, o;
	int t = i->t, k;

	if (i->op == RETM) {
		sl[0].size = i->x;	/* emit() makes the area */
		ocopy(&o, ea(i, 0));
		copywords(&o, opnd(M_MEM, 0, B_RET, 0), (int)(u16)i->x);
		put(I_LEA, opnd(M_MEM, 0, B_RET, 0), R(R0));
		mi[put(I_RET, NO, NO)].x = 1;
		return;
	}
	k = 0;
	if (t == 'd') {
		q = d((int)i->a);
		put(I_MOVF, q, R(AC0));
		k = 4;
	} else if (t == 'l') {
		q = l((int)i->a, 0);
		mov(q, R(R0));
		q = l((int)i->a, 1);
		mov(q, R(R1));
		k = 3;
	} else if (t != 'v') {
		q = w((int)i->a);
		mov(q, R(R0));
		k = 1;
	}
	mi[put(I_RET, NO, NO)].x = k;
}

static void item(int n)
{
	struct ins *i = &in[n];
	struct opnd *q, o;
	int v = i->d, t = i->t;

	switch (i->op) {
	case LA:
		if (v == 0 || i->mk == 'g')
			return;
		q = ea(i, 0);
		address(q, to(v, 'w'));
		return;
	case LOAD:
		if (!(i->fl & FOLD))
			load(i);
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
	case MV: case NEG: case COM:
		if (!(i->fl & LATE))
			one_(i);
		return;
	case PUSH: case PUSHM:
		argument(i);
		return;
	case CALL: case CALLI:
		call(i);
		return;
	case RET: case RETM:
		result(i);
		return;
	case BR:
		branch(i);
		return;
	case JP:
		go(i->x);
		return;
	case JX:
		mi[put(I_JX, NO, NO)].d.o = i->x;
		return;
	case SW:
		switch_(i);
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

int irblocks, entries;

void select_(void)
{
	int k, n;

	half1 = (u16 *)zeros(nval + 1, 2);
	half2 = (u16 *)zeros(nval + 1, 2);
	if (mi == 0) {
		vmask = (u8 *)table(MAXV, 1);
		mi = (struct mi *)table(MAXMI, (int)sizeof(struct mi));
		mfirst = (u16 *)table(maxbl, 2);
		mlast = (u16 *)table(maxbl, 2);
	}
	if (linelist && mline == 0)
		mline = (u8 *)table(MAXMI, 1);
	srcline = linelist != 0;
	nmi = 1;
	nv = VREG;
	irblocks = nbl;
	memset((char *)mfirst, 0, maxbl * 2);
	memset((char *)mlast, 0, maxbl * 2);
	counts();
	pushed = top = 0;
	sl[0].size = 0;
	for (k = 1; k <= nrpo; k++)
		lookahead((int)rpo[k]);
	for (n = 0; n < argregs && !piece; n++) {
		cb = 1;
		argvalue[n] = newv(0);
		mov(R(n), R(argvalue[n]));
	}
	/* in this order, the definition of a value is before its uses */
	for (k = 1; k <= nrpo; k++) {
		cb = rpo[k];
		for (n = bl[cb].first; n; n = in[n].next) {
			if (in[n].line)
				srcline = in[n].line;
			item(n);
		}
	}
	workfree((unsigned)0);
}
