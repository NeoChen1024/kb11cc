/* Simpler instructions: constants, bits that are known, branches whose way is known, and addresses. */
#include "k2.h"

/* ---- Constants ---- */

static int isc(int v)
{
	return in[v].op == CW;
}

static int log2_(int c)		/* or -1 */
{
	u16 u = c;
	int n = 0;

	if (u == 0 || u & (u - 1))
		return -1;
	while (u >>= 1)
		n++;
	return n;
}

static i32 longof(register struct ins *i)
{
	return (i32)((u32)(u16)i->x << 16 | (u16)i->mo);
}

static void tow(int n, int c)	/* the instruction becomes a constant */
{
	struct ins *i = &in[n];

	i->op = CW;
	i->t = i->k = i->fl = i->mk = 0;
	i->a = i->b = i->mb = i->ms = 0;
	i->mo = c;
	i->x = 0;
}

static void tol(register int n, i32 c)
{
	tow(n, (int)(i16)c);
	in[n].op = CL;
	in[n].x = (i16)(c >> 16);
}

static int newbefore(int n, int op, int t, int a, int b)
{
	register int k = newins(op, t);

	in[k].a = a;
	in[k].b = b;
	before(n, k);
	return k;
}

static int constbefore(int n, int c)
{
	register int k = newbefore(n, CW, 0, 0, 0);

	in[k].mo = c;
	return k;
}

static int constof(int n, int t, i32 c)		/* a word or a long */
{
	int k = constbefore(n, (int)(i16)c);

	if (t == 'l')
		tol(k, c);
	return k;
}

static int compare(int k, u32 a, u32 b, i32 s, i32 t)
{
	switch (k) {
	case EQ: return a == b;
	case NE: return a != b;
	case LT: return s < t;
	case LE: return s <= t;
	case GT: return s > t;
	case GE: return s >= t;
	case LO: return a < b;
	case LS: return a <= b;
	case HI: return a > b;
	}
	return a >= b;
}

static i32 fold(int op, int t, i32 a, i32 b)	/* b is not 0 for a division */
{
	u32 u = (u32)a, v = (u32)b;
	int k = (int)b & 31;

	if (t == 'w') {
		u &= 0xffffL;
		if (op == UDV || op == URM || op == USR)
			v &= 0xffffL;
	}
	switch (op) {
	case ADD: u += v; break;
	case SUB: u -= v; break;
	case MUL: u *= v; break;
	case AND: u &= v; break;
	case OR: u |= v; break;
	case XOR: u ^= v; break;
	case SHL: u <<= k; break;
	case USR: u >>= k; break;
	case SHR:
		u = a >= 0 ? (u32)a >> k : ~(~(u32)a >> k);
		break;
	case UDV: u /= v; break;
	case URM: u %= v; break;
	case DIV:
	case REM:
		u = a < 0 ? -(u32)a : (u32)a;
		v = b < 0 ? -(u32)b : (u32)b;
		u = op == DIV ? u / v : u % v;
		if (a < 0 ^ (op == DIV && b < 0))
			u = -u;
		break;
	case NEG: u = -(u32)a; break;
	case COM: u = ~(u32)a; break;
	}
	return t == 'w' ? (i32)(i16)(u16)u : (i32)u;
}

/* ---- Simpler instructions ---- */

static u32 below(u32 m)		/* all bits up to the highest one of m */
{
	m |= m >> 1;
	m |= m >> 2;
	m |= m >> 4;
	m |= m >> 8;
	return m | m >> 16;
}

/* The bits of the value v that can be 1. */
static u32 ones(int v, register int deep)
{
	register struct ins *i = &in[v];
	u32 all = isvalue(v) == 'l' ? (u32)0xffffffffL : (u32)0xffffL, a, b, top = isvalue(v) == 'l' ? (u32)0x80000000L : (u32)0x8000L;
	register int c = i->b && isc((int)i->b) ? in[i->b].mo & 31 : -1;
	int k;

	if (i->op == CW)
		return (u16)i->mo;
	if (i->op == CL)
		return (u32)longof(i);
	if (i->op == LOAD && i->t == 'u')
		return 0377;
	if (deep == 0)
		return all;
	switch (i->op) {
	case CV:
		if (i->k > LW)
			return all;
		a = ones((int)i->a, deep - 1);
		if (i->k == CW_)
			return a & 0377;
		if (i->k == BW)
			return a & 0200 ? all : a & 0177;
		if (i->k == WL)
			return a & (u32)0x8000L ? all : a;
		return a & all;
	case AND:
		return ones((int)i->a, deep - 1) & ones((int)i->b, deep - 1);
	case OR:
	case XOR:
		return ones((int)i->a, deep - 1) | ones((int)i->b, deep - 1);
	case SHL:
		return c < 0 ? all : ones((int)i->a, deep - 1) << c & all;
	case USR:
		return c < 0 ? all : ones((int)i->a, deep - 1) >> c;
	case SHR:
		a = ones((int)i->a, deep - 1);
		return c < 0 || a & top ? all : a >> c;
	case ADD:
	case MUL:
		a = ones((int)i->a, deep - 1);
		b = ones((int)i->b, deep - 1);
		if (i->op == ADD ? a >= top || b >= top : a > (u32)0xffffL || b > (u32)0xffffL)
			return all;
		a = below(i->op == ADD ? a + b : a * b);
		return a > all ? all : a;
	case URM:
		return isc((int)i->b) && in[i->b].mo > 0 ? below((u32)in[i->b].mo) : all;
	case PHI:
		if (i->ms)
			return i->ms;		/* ranges() */
		a = 0;
		for (k = 0; k < i->mo; k++)
			if (pool[i->x + 2 * k + 1] != v)
				a |= ones(pool[i->x + 2 * k + 1], deep > 2 ? 2 : deep - 1);
		return a;
	}
	return all;
}

#define DEEP 5

/* Values from 0 to 255, or a byte with sign. */
static int isbyte(int v, int sign)
{
	register struct ins *i = &in[v];

	if (sign && (i->op == LOAD && i->t == 'b' || i->op == CV && i->k == BW || i->op == CW && i->mo >= -128 && i->mo < 0))
		return 1;
	return (ones(v, DEEP) & ~(u32)(sign ? 0177 : 0377)) == 0;
}

/* The word whose value is that of the long v, with sign, or 0. */
static int asword(int n, register int v)
{
	register struct ins *i = &in[v];
	register int k;

	if (i->op == CV && i->k == WL)
		return i->a;
	if (i->op == CL)
		return longof(i) == (i32)i->mo ? constbefore(n, i->mo) : 0;
	if (ones(v, DEEP) & ~(u32)0x7fffL)
		return 0;
	k = newbefore(n, CV, 0, v, 0);
	in[k].k = LW;
	return k;
}

/* A value whose low 8 bits are those of v. */
static int lowbyte(register int v)
{
	register struct ins *i;

	for (;;) {
		i = &in[v];
		if (i->op == CV && i->k <= CW_ || i->op == AND && isc((int)i->b) && (in[i->b].mo & 0377) == 0377)
			v = i->a;
		else
			return v;
	}
}

/* A load of the type t at the place of the load a, or d bytes behind it. */
static int loadat(int a, int t, int d)
{
	register struct ins *x = &in[a], *i;
	register int k = newins(LOAD, t);

	i = &in[k];
	i->mk = x->mk;
	i->mb = x->mb;
	i->ms = x->ms;
	i->mo = x->mo + d;
	after(a, k);
	uses[k] = 1;
	return k;
}

static int lowhalf(int n, int a)	/* the low word of the long a, before n */
{
	a = newbefore(n, CV, 0, a, 0);
	in[a].k = LW;
	uses[a] = 1;
	return a;
}

static int simplecv(int n)
{
	register struct ins *i = &in[n], *x = &in[i->a];
	int k;
	register int a = i->a;
	int b;

	switch (i->k) {
	case BW:
	case CW_:
		if (isbyte(a, i->k == BW))
			return a;
		if (x->op == CW) {
			k = x->mo & 0377;
			tow(n, i->k == BW && k & 0200 ? k - 256 : k);
			return 0;
		}
		b = lowbyte(a);
		if (b != a) {
			i->a = b;
			return simplecv(n);
		}
		if (x->op == LOAD && (x->t == 'b' || x->t == 'u') && uses[a] == 1 && !(x->fl & VOLATILE))
			return loadat(a, i->k == BW ? 'b' : 'u', 0);	/* the other type of the same byte */
		return 0;
	case WL:
	case UL:
		if (x->op == CW)
			tol(n, i->k == WL ? (i32)x->mo : (i32)(u16)x->mo);
		return 0;
	case LW:
		if (x->op == CL) {
			tow(n, x->mo);
			return 0;
		}
		if (x->op == CV && (x->k == WL || x->k == UL))
			return x->a;
		if (uses[a] != 1)
			return 0;
		k = x->op;
		b = x->b;
		switch (k) {
		case LOAD:
			return x->fl & VOLATILE ? 0 : loadat(a, 'w', 2);
		case WMUL:
			k = MUL;
			a = x->a;
			break;
		case SHL:
			if (!isc(b) || in[b].mo >= 16)
				return 0;
			/* fall through */
		case NEG: case COM:
			a = lowhalf(n, (int)x->a);
			break;
		case ADD: case SUB: case MUL: case AND: case OR: case XOR:
			a = lowhalf(n, (int)x->a);
			b = lowhalf(n, b);
			break;
		default:
			return 0;
		}
		i->op = k;
		i->t = 'w';
		i->k = 0;
		i->a = a;
		i->b = b;
		return 0;
	case DW:
		return x->op == CV && x->k == WD ? x->a : 0;
	case DL:
		return x->op == CV && x->k == LD ? x->a : 0;
	case DF:
		if (x->op == CV && (x->k == WD || x->k == UD || x->k == DF) || x->op == LOAD && x->t == 'f')
			return a;
	}
	return 0;
}

/* A comparison of two values of the class l that are words. */
static void narrow(int n)
{
	register struct ins *i = &in[n], *x = &in[i->a], *y = &in[i->b];
	int c;

	if (x->op != CV || x->k != WL && x->k != UL)
		return;
	if (y->op == CV && y->k == x->k)
		i->b = y->a;
	else if (y->op == CL && longof(y) == (x->k == WL ? (i32)y->mo : (i32)(u16)y->mo)) {
		c = constbefore(n, y->mo);
		i = &in[n];
		i->b = c;
	} else
		return;
	i->t = 'w';
	i->a = x->a;
	if (x->k == UL && i->k >= LT && i->k <= GE)
		i->k += LO - LT;
	/* two words with sign have the same order without sign as two long numbers from them */
}

int jumps;

void tojump(int n, int to)
{
	register struct ins *i = &in[n];

	jumps = 1;
	i->op = JP;
	i->a = i->b = 0;
	i->t = i->k = 0;
	i->x = to;
	i->mo = 0;
}

static void branch(int n)
{
	static char swapped[] = {EQ, NE, GT, GE, LT, LE, HI, HS, LO, LS};
	register struct ins *i = &in[n], *x;
	struct ins *y;
	register int k;
	int c;

	if (i->x == i->mo) {
		tojump(n, i->x);
		return;
	}
	if (i->t == 'l')
		narrow(n);
	x = &in[i->a];
	y = &in[i->b];
	if ((x->op == CW || x->op == CL) && y->op != x->op) {
		k = i->a;
		i->a = i->b;
		i->b = k;
		i->k = swapped[i->k];
		x = &in[i->a];
		y = &in[k];
	}
	if (i->t == 'l' && x->op == CL && y->op == CL) {
		i32 a = longof(x), b = longof(y);

		k = compare((int)i->k, (u32)a, (u32)b, a, b);
		tojump(n, k ? i->x : i->mo);
		return;
	}
	if (i->t != 'w')
		return;
	if (i->a == i->b) {
		tojump(n, compare((int)i->k, (u32)0, (u32)0, (i32)0, (i32)0) ? i->x : i->mo);
		return;
	}
	if (!isc((int)i->b))
		return;
	c = y->mo;
	if (i->k <= NE && uses[i->a] == 1 && c == 0 && (x->op == SUB || x->op == XOR)) {
		i->a = x->a;
		i->b = x->b;
		return;
	}
	if (isc((int)i->a)) {
		k = x->mo;
		tojump(n, compare((int)i->k, (u32)(u16)k, (u32)(u16)c, (i32)k, (i32)c) ? i->x : i->mo);
		return;
	}
	/* a comparison with 0 is the cheapest one */
	k = i->k;
	if (c == 1 && (k == LO || k == HS)) {
		k = k == LO ? EQ : NE;
		c = 0;
	} else if (c == 0 && (k == LS || k == HI))
		k = k == LS ? EQ : NE;
	else if (c == 1 && (k == LT || k == GE)) {
		k = k == LT ? LE : GT;
		c = 0;
	} else if (c == -1 && (k == LE || k == GT)) {
		k = k == LE ? LT : GE;
		c = 0;
	} else if (c == 0 && (k == LO || k == HS)) {
		tojump(n, k == HS ? i->x : i->mo);
		return;
	}
	i->k = k;
	if (c != y->mo) {
		c = constbefore(n, c);
		i->b = c;
	}
}

/* Folds a constant distance or a symbol into the address of n. */
/*
 * If x is `p + c`, for example the next value of the variable p of a loop, and the block b is another one: p must not be alive
 * there because of `p + c - c`, as in `while (*p++) ; return p - 1;`.
 */
static int nextvalue(register struct ins *x, int b)
{
	register struct ins *p = &in[x->a];
	register int k;

	if (p->op == PHI && (int)x->blk != b)
		for (k = 0; k < p->mo; k++)
			if (dominates((int)p->blk, (int)pool[p->x + 2 * k]))
				return 1;
	return 0;
}

static void address(int n)
{
	register struct ins *i = &in[n], *x, *y;

	for (;;) {
		if (i->mk != 'v')
			return;
		x = &in[i->mb];
		if (x->op == LA && (x->mk == 'v' && !(x->ms && i->ms) || x->mk == 'g' && i->ms == 0 || x->mk == 's' && i->ms == 0 || x->mk == 'p' && i->ms == 0)) {
			i->mk = x->mk;
			i->mb = x->mb;
			if (x->ms)
				i->ms = x->ms;
			i->mo += x->mo;
		} else if (x->op == ADD && isc((int)x->b)) {
			if (nextvalue(x, (int)i->blk))
				return;
			i->mo += in[x->b].mo;
			i->mb = x->a;
		} else if (x->op == ADD && i->ms == 0 && ((y = &in[x->b])->op == LA && y->mk == 'g' || (y = &in[x->a])->op == LA && y->mk == 'g')) {
			i->ms = y->ms;
			i->mo += y->mo;
			i->mb = y == &in[x->b] ? x->a : x->b;
		} else if (x->op == CW && i->ms) {
			i->mk = 'g';
			i->mo += x->mo;
			i->mb = 0;
		} else
			return;
	}
}

/*
 * A division with sign by 2**k: a negative number gets 2**k - 1 first, so that the shift goes to 0. For the rest, this is
 * subtracted again.
 */
static void shiftdiv(register int n, int k)
{
	int a = in[n].a;
	register int t = in[n].t;
	int op = in[n].op, m;
	register int s;
	int c, top;

	top = t == 'l' ? 31 : 15;
	if (ones(a, DEEP) & (t == 'l' ? (u32)0x80000000L : (u32)0x8000L)) {
		s = newbefore(n, SHR, t, a, constbefore(n, top));
		c = constof(n, t, ((i32)1 << k) - 1);
		s = newbefore(n, AND, t, s, c);
		m = newbefore(n, ADD, t, a, s);
	} else {
		s = 0;
		m = a;
	}
	if (op == DIV) {
		c = constbefore(n, k);
		in[n].op = SHR;
		in[n].a = m;
		in[n].b = c;
		return;
	}
	c = constof(n, t, ((i32)1 << k) - 1);
	if (s)
		m = newbefore(n, AND, t, m, c);
	in[n].op = s ? SUB : AND;
	in[n].a = m;
	in[n].b = s ? s : c;
}

/* The value of a PHI whose arguments are all the same, or 0. */
static int samevalue(register struct ins *i, int n)
{
	register int k, a = 0;
	int b;

	for (k = 0; k < i->mo; k++) {
		b = pool[i->x + 2 * k + 1];
		if (b == n || in[b].op == UNDEF)
			continue;
		if (a && a != b)
			return 0;
		a = b;
	}
	if (a == 0)
		return 0;
	/* with an undefined argument, the value must be there on each way. One of this block is newer than that of the argument */
	for (k = 0; k < i->mo; k++)
		if (in[pool[i->x + 2 * k + 1]].op == UNDEF && (in[a].blk == i->blk || !dominates((int)in[a].blk, (int)i->blk)))
			return 0;
	return a;
}

/* The next functions are the parts of simplify() for an operation with two operands. A constant is the second one. */

static int longs(int n)
{
	register struct ins *i = &in[n];
	struct ins *x = &in[i->a];
	register struct ins *y = &in[i->b];
	register int op = i->op;
	int a = i->a, b = i->b, c, k;
	i32 l;

	if (op >= SHL && op <= SHR || op == USR) {
		if (y->op != CW)
			return 0;
		if (x->op == CL)
			tol(n, fold(op, 'l', longof(x), (i32)y->mo));
		else if (y->mo == 0)
			return a;
		return 0;
	}
	if (y->op != CL) {
		/* a product of two words with sign has its own instruction */
		if (op == MUL && (k = asword(n, a)) != 0 && (c = asword(n, b)) != 0) {
			i->op = WMUL;
			i->a = k;
			i->b = c;
		}
		return 0;
	}
	l = longof(y);
	c = l == 0;
	if (x->op == CL) {
		if (op < DIV || op == AND || op == OR || op == XOR || !c)
			tol(n, fold(op, 'l', longof(x), l));
		return 0;
	}
	if (c && (op == ADD || op == SUB || op == OR || op == XOR))
		return a;
	if (c && (op == MUL || op == AND))
		return b;
	if (l == 1 && (op == MUL || op == DIV || op == UDV) || l == -1 && op == AND)
		return a;
	if (op == MUL && (l & (l - 1)) && l == (i32)y->mo && (k = asword(n, a)) != 0) {
		c = constbefore(n, y->mo);
		i->op = WMUL;
		i->a = k;
		i->b = c;
		return 0;
	}
	if (op == AND) {
		u32 m = ones(a, DEEP), want = (u32)l;

		if ((m & ~want) == 0)
			return a;
		if ((m & want) >> 16 == 0) {
			/* only the low words are necessary */
			k = newbefore(n, CV, 0, a, 0);
			in[k].k = LW;
			c = constbefore(n, y->mo);
			k = newbefore(n, AND, 'w', k, c);
			i->op = CV;
			i->t = 0;
			i->k = UL;
			i->a = k;
			i->b = 0;
			return 0;
		}
	}
	if ((op == MUL || op == UDV || op == URM || op == DIV || op == REM) && !c && (l & (l - 1)) == 0) {
		for (k = 0; (l >> k & 1) == 0; k++)
			;
		if (op == DIV || op == REM) {
			if (k > 0 && k < 31)
				shiftdiv(n, k);
			return 0;
		}
		if (op == URM) {
			i->op = AND;
			c = newbefore(n, CL, 0, 0, 0);
			l--;
			in[c].x = (i16)(l >> 16);
			in[c].mo = (i16)l;
		} else {
			i->op = op == MUL ? SHL : USR;
			c = constbefore(n, k);
		}
		i->b = c;
	}
	return 0;
}

static int words(int n)			/* without a constant */
{
	struct ins *i = &in[n], *x = &in[i->a], *y = &in[i->b];
	int op = i->op, a = i->a, b = i->b, c, k;

	if ((op == AND || op == OR || op == XOR) && x->op == AND && y->op == AND && isc((int)x->b) && isc((int)y->b) &&
	    in[x->b].mo == in[y->b].mo && uses[a] == 1 && uses[b] == 1) {
		c = x->b;
		k = newbefore(n, op, 'w', (int)x->a, (int)y->a);
		uses[k] = 1;
		i = &in[n];
		i->op = AND;
		i->a = k;
		i->b = c;
		return 0;
	}
	/* constants go to the outside, so that addresses can have them */
	if (op == ADD && y->op == LA && y->mk == 'g' && x->op != LA) {
		i->op = LA;
		i->t = 0;
		i->mk = 'v';
		i->mb = a;
		i->ms = y->ms;
		i->mo = y->mo;
		i->a = i->b = 0;
		address(n);
		return 0;
	}
	if (op == ADD && x->op == LA && x->mk == 'g' && y->op != LA) {
		i->a = b;
		i->b = a;
		return simplify(n);
	}
	if ((op == ADD || op == SUB) && x->op == ADD && isc((int)x->b) && uses[a] == 1) {
		k = newbefore(n, op, 'w', (int)x->a, b);
		c = in[a].b;
	} else if ((op == ADD || op == SUB) && y->op == ADD && isc((int)y->b) && uses[b] == 1) {
		k = newbefore(n, op, 'w', a, (int)y->a);
		c = in[b].b;
		if (op == SUB)
			c = constbefore(n, -in[c].mo);
	} else
		return 0;
	uses[k] = 1;
	i = &in[n];
	i->op = ADD;
	i->a = k;
	i->b = c;
	return 0;
}

static int mask(int n, int c)		/* AND with a constant */
{
	struct ins *i = &in[n], *x = &in[i->a];
	int a = i->a, b = i->b, k;

	if (c == 0)
		return b;
	if ((ones(a, DEEP) & ~(u32)(u16)c) == 0)
		return a;
	if ((ones(a, DEEP) & (u16)c) == 0) {
		tow(n, 0);
		return 0;
	}
	if (x->op == USR && uses[a] == 1 && isc((int)x->b) && ((u32)(u16)c & ~((u32)0xffffL >> (in[x->b].mo & 15))) == 0) {
		x->op = SHR;	/* the bits of the sign go away */
		return 0;
	}
	k = x->op == CV && x->k == LW ? x->a : 0;
	if (k && uses[a] == 1 && uses[k] == 1 && (in[k].op == SHR || in[k].op == USR) && isc((int)in[k].b) &&
	    ((u32)(u16)c << (in[in[k].b].mo & 31)) >> 16 == 0 && (in[in[k].b].mo & 31) < 16) {
		/* these bits of the long shift come from the low word */
		b = newbefore(n, CV, 0, (int)in[k].a, 0);
		in[b].k = LW;
		b = newbefore(n, USR, 'w', b, (int)in[k].b);
		uses[b] = 1;
		in[n].a = b;
		return 0;
	}
	if (c == 255) {
		i->op = CV;
		i->k = CW_;
		i->t = 0;
		i->b = 0;
		return simplecv(n);
	}
	if (c > 0 && c < 256 && x->op == CV && x->k <= CW_)
		i->a = x->a;
	else if (x->op == AND && isc((int)x->b)) {
		k = constbefore(n, c & in[x->b].mo);
		in[n].a = in[a].a;
		in[n].b = k;
	}
	return 0;
}

static int wordby(int n, int c)		/* with a constant */
{
	struct ins *i = &in[n], *x = &in[i->a];
	int op = i->op, a = i->a, b = i->b, k;

	switch (op) {
	case SUB:
		op = i->op = ADD;
		k = constbefore(n, -c);
		i = &in[n];
		i->b = b = k;
		c = -c;
		x = &in[a];
		/* fall through */
	case ADD:
		if (c == 0)
			return a;
		if (x->op == LA) {
			i->op = LA;
			i->t = 0;
			i->a = i->b = 0;
			i->mk = x->mk;
			i->mb = x->mb;
			i->ms = x->ms;
			i->mo = x->mo + c;
			return 0;
		}
		if (x->op == ADD && isc((int)x->b) && !nextvalue(x, (int)i->blk)) {
			i->a = x->a;
			k = constbefore(n, c + in[x->b].mo);
			in[n].b = k;
		}
		return 0;
	case MUL:
		if (c == 0)
			return b;
		if (c == 1)
			return a;
		if ((k = log2_(c)) > 0) {
			i->op = SHL;
			k = constbefore(n, k);
			in[n].b = k;
			return simplify(n);
		}
		if (x->op == ADD && isc((int)x->b)) {
			k = newbefore(n, MUL, 'w', (int)x->a, b);
			uses[k] = 1;
			c = constbefore(n, (int)(i16)((u16)c * (u16)in[in[a].b].mo));
			in[n].op = ADD;
			in[n].a = k;
			in[n].b = c;
		}
		return 0;
	case SHL:
		c &= 31;
		if (c == 0)
			return a;
		if (c > 15) {
			tow(n, 0);
			return 0;
		}
		if (x->op == ADD && isc((int)x->b)) {
			k = newbefore(n, SHL, 'w', (int)x->a, b);
			uses[k] = 1;
			c = constbefore(n, (int)(i16)((u16)in[in[a].b].mo << c));
			in[n].op = ADD;
			in[n].a = k;
			in[n].b = c;
		} else if (x->op == SHL && isc((int)x->b)) {
			k = constbefore(n, c + in[x->b].mo);
			in[n].a = in[a].a;
			in[n].b = k;
		}
		return 0;
	case SHR:
		return c == 0 ? a : 0;
	case USR:
		if (c == 0)
			return a;
		if ((c & 31) > 15)
			tow(n, 0);
		return 0;
	case DIV:
	case REM:
		if (c == 1 && op == DIV)
			return a;
		if ((k = log2_(c)) > 0 && k < 15)
			shiftdiv(n, k);
		return 0;
	case UDV:
	case URM:
		if ((k = log2_(c)) < 0)
			return 0;
		if (op == UDV && k == 0)
			return a;
		i->op = op == UDV ? USR : AND;
		k = constbefore(n, op == UDV ? k : c - 1);
		in[n].b = k;
		return 0;
	case AND:
		return mask(n, c);
	case OR:
	case XOR:
		if (c == 0)
			return a;
	}
	return 0;
}

#define ONE 129			/* the exponent of 1.0 */

static int constdouble(int n, int first)	/* the other words are 0 */
{
	int k = newbefore(n, CD, 0, 0, 0), j = newdcon();

	dcon[j][0] = first;
	dcon[j][1] = dcon[j][2] = dcon[j][3] = 0;
	in[k].x = j;
	return k;
}

/* An operation on doubles. Only what has exactly the same result: this format has no infinity, no NaN and no second 0. */
static int doubles(int n)
{
	register struct ins *i = &in[n];
	register int a = i->a;
	int b = i->b, op = i->op;
	register int e;
	i16 *w;
	u16 c;

	if ((op == ADD || op == MUL) && in[a].op == CD) {
		i->a = b;
		i->b = a;
		a = i->a;
		b = i->b;
	}
	if (op == SUB && in[a].op == CD && dcon[in[a].x][0] == 0) {
		i->op = NEG;
		i->a = b;
		i->b = 0;
		return 0;
	}
	if (in[b].op != CD)
		return 0;
	w = dcon[in[b].x];
	c = w[0];
	if (c == 0)		/* a division by 0 stays */
		return op == MUL ? b : op == DIV ? 0 : a;
	e = c >> 7 & 0377;
	if (op != MUL && op != DIV || c & 0177 || e == 0 || w[1] || w[2] || w[3])
		return 0;
	/* a power of 2 */
	if (e == ONE) {
		if (c >> 15 == 0)
			return a;
		i->op = NEG;
		i->b = 0;
	} else if (op == DIV && e > 2 && dconroom()) {
		i->b = constdouble(n, (int)(c & 0100000 | 2 * ONE - e << 7));
		i->op = MUL;
	} else if (op == MUL && e == ONE + 1 && c >> 15 == 0) {
		i->op = ADD;
		i->b = a;
	}
	return 0;
}

/* The result is the value that is the same as n, or 0. The instruction can change. */
int simplify(int n)
{
	register struct ins *i = &in[n], *x;
	struct ins *y;
	register int op = i->op;
	int t = i->t, a = i->a, b = i->b, k;

	switch (op) {
	case LOAD: case CLEAR: case PUSHM: case RETM:
		address(n);
		return 0;
	case STORE:
		address(n);
		if (t == 'b' || t == 'u')
			in[n].a = lowbyte(a);
		else if (t == 'f' && in[a].op == CV && in[a].k == DF)
			in[n].a = in[a].a;
		return 0;
	case COPY:
		address(n);
		return 0;
	case LA:
		address(n);
		return i->mk == 'v' && i->ms == 0 && i->mo == 0 ? i->mb : 0;
	case CV:
		return simplecv(n);
	case BR:
		branch(n);
		return 0;
	case SW:
		if (isc(a)) {
			for (k = 1; k <= pool[i->mo]; k++)
				if (pool[i->mo + 2 * k - 1] == in[a].mo)
					break;
			tojump(n, k <= pool[i->mo] ? pool[i->mo + 2 * k] : i->x);
		} else if (pool[i->mo] == 0)
			tojump(n, i->x);
		return 0;
	case PHI:
		return samevalue(i, n);
	case NEG:
	case COM:
		x = &in[a];
		if (x->op == CW)
			tow(n, (int)fold(op, 'w', (i32)x->mo, (i32)0));
		else if (x->op == CL)
			tol(n, fold(op, 'l', longof(x), (i32)0));
		else if (x->op == op)
			return x->a;
		return 0;
	}
	if (op < ADD || op > USR)
		return 0;
	if (t == 'd')
		return doubles(n);
	x = &in[a];
	y = &in[b];
	if ((op == ADD || op == MUL || op == AND || op == OR || op == XOR) && (x->op == CW || x->op == CL) && y->op != x->op) {
		k = a;
		a = i->a = b;
		b = i->b = k;
		x = &in[a];
		y = &in[b];
	}
	if (t == 'l')
		return longs(n);
	if (x->op == CW && y->op == CW) {
		if (y->mo || op != DIV && op != REM && op != UDV && op != URM)
			tow(n, (int)fold(op, 'w', (i32)x->mo, (i32)y->mo));
		return 0;
	}
	if (a == b) {
		if (op == SUB || op == XOR) {
			tow(n, 0);
			return 0;
		}
		if (op == AND || op == OR)
			return a;
	}
	return y->op == CW ? wordby(n, y->mo) : words(n);
}
