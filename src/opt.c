/* Simpler instructions, common expressions, loads that are not necessary, and code without a use. */
#include "k2.h"

u8 *uses;

static void use(int v)
{
	if (v && uses[v] < 255)
		uses[v]++;
}

void countuses(void)
{
	int n, k;
	struct ins *i;

	memset((char *)uses, 0, nin);
	for (n = 1; n < nin; n++) {
		i = &in[n];
		if (i->op == NOP)
			continue;
		use((int)i->a);
		use((int)i->b);
		if (i->mk == 'v')
			use((int)i->mb);
		if (i->op == PHI)
			for (k = 0; k < i->mo; k++)
				use(pool[i->x + 2 * k + 1]);
	}
	taken(uses);
}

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

static i32 longof(struct ins *i)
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

static void tol(int n, i32 c)
{
	tow(n, (int)(i16)c);
	in[n].op = CL;
	in[n].x = (i16)(c >> 16);
}

static int newbefore(int n, int op, int t, int a, int b)
{
	int k = newins(op, t);

	in[k].a = a;
	in[k].b = b;
	before(n, k);
	return k;
}

static int constbefore(int n, int c)
{
	int k = newbefore(n, CW, 0, 0, 0);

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
static u32 ones(int v, int deep)
{
	struct ins *i = &in[v];
	u32 all = isvalue(v) == 'l' ? (u32)0xffffffffL : (u32)0xffffL, a, b, top = isvalue(v) == 'l' ? (u32)0x80000000L : (u32)0x8000L;
	int c = i->b && isc((int)i->b) ? in[i->b].mo & 31 : -1, k;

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
	struct ins *i = &in[v];

	if (sign && (i->op == LOAD && i->t == 'b' || i->op == CV && i->k == BW || i->op == CW && i->mo >= -128 && i->mo < 0))
		return 1;
	return (ones(v, DEEP) & ~(u32)(sign ? 0177 : 0377)) == 0;
}

/* The word whose value is that of the long v, with sign, or 0. */
static int asword(int n, int v)
{
	struct ins *i = &in[v];
	int k;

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
static int lowbyte(int v)
{
	struct ins *i;

	for (;;) {
		i = &in[v];
		if (i->op == CV && i->k <= CW_ || i->op == AND && isc((int)i->b) && (in[i->b].mo & 0377) == 0377)
			v = i->a;
		else
			return v;
	}
}

static int simplecv(int n)
{
	struct ins *i = &in[n], *x = &in[i->a];
	int k, a = i->a, b;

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
		if (x->op == LOAD && (x->t == 'b' || x->t == 'u') && uses[a] == 1 && !(x->fl & VOLATILE)) {
			/* the other type of the same byte */
			k = newins(LOAD, i->k == BW ? 'b' : 'u');
			in[k].mk = x->mk;
			in[k].mb = x->mb;
			in[k].ms = x->ms;
			in[k].mo = x->mo;
			after(a, k);
			uses[k] = 1;
			return k;
		}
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
		if (uses[a] == 1 && (x->op == WMUL || x->op == ADD || x->op == SUB || x->op == MUL || x->op == AND || x->op == OR || x->op == XOR)) {
			k = x->op == WMUL ? MUL : x->op;
			a = x->a;
			b = x->b;
			if (x->op != WMUL) {
				a = newbefore(n, CV, 0, a, 0);
				b = newbefore(n, CV, 0, b, 0);
				in[a].k = in[b].k = LW;
				uses[a] = uses[b] = 1;
			}
			i->op = k;
			i->t = 'w';
			i->k = 0;
			i->a = a;
			i->b = b;
			return 0;
		}
		if (uses[a] == 1 && (x->op == NEG || x->op == COM || x->op == SHL && isc((int)x->b) && in[x->b].mo < 16)) {
			k = x->op;
			b = x->b;
			a = newbefore(n, CV, 0, (int)x->a, 0);
			in[a].k = LW;
			uses[a] = 1;
			i->op = k;
			i->t = 'w';
			i->k = 0;
			i->a = a;
			i->b = b;
			return 0;
		}
		if (x->op == LOAD && uses[a] == 1 && !(x->fl & VOLATILE)) {
			k = newins(LOAD, 'w');
			in[k].mk = x->mk;
			in[k].mb = x->mb;
			in[k].ms = x->ms;
			in[k].mo = x->mo + 2;
			after(a, k);
			uses[k] = 1;
			return k;
		}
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
	struct ins *i = &in[n], *x = &in[i->a], *y = &in[i->b];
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

static int jumps;		/* the flow graph is not that of preds[] and of the dominators any more */

static void tojump(int n, int to)
{
	struct ins *i = &in[n];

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
	struct ins *i = &in[n];
	int k, c;

	if (i->x == i->mo) {
		tojump(n, i->x);
		return;
	}
	if (i->t == 'l')
		narrow(n);
	i = &in[n];
	if ((in[i->a].op == CW || in[i->a].op == CL) && in[i->b].op != in[i->a].op) {
		k = i->a;
		i->a = i->b;
		i->b = k;
		i->k = swapped[i->k];
	}
	if (i->t == 'l' && in[i->a].op == CL && in[i->b].op == CL) {
		k = compare((int)i->k, (u32)longof(&in[i->a]), (u32)longof(&in[i->b]), longof(&in[i->a]), longof(&in[i->b]));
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
	c = in[i->b].mo;
	if (i->k <= NE && uses[i->a] == 1 && c == 0 && (in[i->a].op == SUB || in[i->a].op == XOR)) {
		k = i->a;
		i->a = in[k].a;
		i->b = in[k].b;
		return;
	}
	if (isc((int)i->a)) {
		k = in[i->a].mo;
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
	if (c != in[i->b].mo) {
		c = constbefore(n, c);
		in[n].b = c;
	}
}

/* Folds a constant distance or a symbol into the address of n. */
static void address(int n)
{
	struct ins *i, *x;

	for (;;) {
		i = &in[n];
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
			i->mo += in[x->b].mo;
			i->mb = x->a;
		} else if (x->op == ADD && i->ms == 0 && in[x->b].op == LA && in[x->b].mk == 'g') {
			i->ms = in[x->b].ms;
			i->mo += in[x->b].mo;
			i->mb = x->a;
		} else if (x->op == ADD && i->ms == 0 && in[x->a].op == LA && in[x->a].mk == 'g') {
			i->ms = in[x->a].ms;
			i->mo += in[x->a].mo;
			i->mb = x->b;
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
static void shiftdiv(int n, int k)
{
	int a = in[n].a, t = in[n].t, op = in[n].op, m, s, c, top;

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

/* The result is the value that is the same as n, or 0. The instruction can change. */
static int simplify(int n)
{
	struct ins *i = &in[n], *x, *y;
	int op = i->op, t = i->t, a = i->a, b = i->b, c, k;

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
		a = 0;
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
		/* with an undefined argument, the value must be there on each way */
		for (k = 0; k < i->mo; k++)
			if (in[pool[i->x + 2 * k + 1]].op == UNDEF && !dominates((int)in[a].blk, (int)i->blk))
				return 0;
		return a;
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
	if (op < ADD || op > USR || t == 'd')
		return 0;
	x = &in[a];
	y = &in[b];
	if ((op == ADD || op == MUL || op == AND || op == OR || op == XOR) && (x->op == CW || x->op == CL) && y->op != x->op) {
		k = a;
		a = i->a = b;
		b = i->b = k;
		x = &in[a];
		y = &in[b];
	}
	if (t == 'l') {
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
				in[n].op = WMUL;
				in[n].a = k;
				in[n].b = c;
			}
			return 0;
		}
		if (x->op == CL) {
			if (op < DIV || op == AND || op == OR || op == XOR || longof(y))
				tol(n, fold(op, 'l', longof(x), longof(y)));
			return 0;
		}
		c = longof(y) == 0;
		if (c && (op == ADD || op == SUB || op == OR || op == XOR))
			return a;
		if (c && (op == MUL || op == AND))
			return b;
		if (longof(y) == 1 && (op == MUL || op == DIV || op == UDV) || longof(y) == -1 && op == AND)
			return a;
		if (op == MUL && (longof(y) & (longof(y) - 1)) && longof(y) == (i32)y->mo && (k = asword(n, a)) != 0) {
			c = constbefore(n, in[b].mo);
			in[n].op = WMUL;
			in[n].a = k;
			in[n].b = c;
			return 0;
		}
		if (op == AND) {
			u32 m = ones(a, DEEP), want = (u32)longof(y);

			if ((m & ~want) == 0)
				return a;
			if ((m & want) >> 16 == 0) {
				/* only the low words are necessary */
				k = newbefore(n, CV, 0, a, 0);
				in[k].k = LW;
				c = constbefore(n, in[b].mo);
				k = newbefore(n, AND, 'w', k, c);
				i = &in[n];
				i->op = CV;
				i->t = 0;
				i->k = UL;
				i->a = k;
				i->b = 0;
				return 0;
			}
		}
		if ((op == MUL || op == UDV || op == URM || op == DIV || op == REM) && (longof(y) & (longof(y) - 1)) == 0) {
			for (k = 0; (longof(y) >> k & 1) == 0; k++)
				;
			if (op == DIV || op == REM) {
				if (k > 0 && k < 31)
					shiftdiv(n, k);
				return 0;
			}
			if (op == URM) {
				i->op = AND;
				c = newbefore(n, CL, 0, 0, 0);
				in[c].x = (i16)((longof(&in[b]) - 1) >> 16);
				in[c].mo = (i16)(longof(&in[b]) - 1);
			} else {
				i->op = op == MUL ? SHL : USR;
				c = constbefore(n, k);
			}
			in[n].b = c;
		}
		return 0;
	}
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
	if (y->op != CW) {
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
	c = y->mo;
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
		if (x->op == ADD && isc((int)x->b)) {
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
	case OR:
	case XOR:
		if (c == 0)
			return a;
	}
	return 0;
}

/* ---- Common expressions ---- */

#define HASH 128
static u16 *heads, *chain;

int pure(int n)
{
	int op = in[n].op;

	return op >= CW && op <= LA || op >= ADD && op <= CV || op == WMUL;
}

static int equal(struct ins *i, struct ins *j)
{
	return i->op == j->op && i->t == j->t && i->k == j->k && i->a == j->a && i->b == j->b && i->mk == j->mk && i->mb == j->mb &&
	    i->ms == j->ms && i->mo == j->mo && i->x == j->x;
}

static int common(int n)	/* the older value that is the same, or 0 */
{
	struct ins *i = &in[n];
	unsigned h = i->op * 5 + i->a * 7 + i->b * 13 + i->mb * 3 + i->ms * 11 + (u16)i->mo + (u16)i->x;
	int k;

	h &= HASH - 1;
	for (k = heads[h]; k; k = chain[k])
		if (equal(&in[k], i) && dominates((int)in[k].blk, (int)i->blk))
			return k;
	chain[n] = heads[h];
	heads[h] = n;
	return 0;
}

/* ---- Memory ---- */

int callchanges(struct ins *j)
{
	return j->mk == 's' ? (sl[j->mb].fl & TAKEN) != 0 : j->mk == 'p' ? argtaken : 1;
}

#define KNOWN 12
static u16 known[KNOWN];	/* loads and stores whose value the memory still has */
static int nknown;

static void changes(struct ins *i)	/* the known values that a store, copy, clear or call destroys */
{
	int k, n = 0;

	for (k = 0; k < nknown; k++)
		if (!(i->op == CALL || i->op == CALLI ? callchanges(&in[known[k]]) : mayalias(i, &in[known[k]])))
			known[n++] = known[k];
	nknown = n;
}

static void remember(int n)
{
	int k;

	if (nknown == KNOWN) {
		for (k = 1; k < KNOWN; k++)
			known[k - 1] = known[k];
		nknown--;
	}
	known[nknown++] = n;
}

/* The value of a load that is known, or 0. */
static int loaded(int n)
{
	struct ins *i = &in[n], *j;
	int k, v;

	for (k = nknown - 1; k >= 0; k--) {
		j = &in[known[k]];
		if (i->mk != j->mk || i->mb != j->mb || i->ms != j->ms || i->mo != j->mo || bytes((int)i->t) != bytes((int)j->t))
			continue;
		if (j->op == LOAD) {
			if (i->t == j->t)
				return known[k];
		} else {
			if (i->t == j->t && i->t != 'b' && i->t != 'u' && i->t != 'f')
				return j->a;
			if ((i->t == 'b' || i->t == 'u') && (j->t == 'b' || j->t == 'u')) {
				v = newins(CV, 0);
				in[v].a = in[known[k]].a;
				in[v].k = in[n].t == 'b' ? BW : CW_;
				after(n, v);
				return v;
			}
		}
	}
	return 0;
}

/* ---- One round ---- */

static int round_(void)
{
	int i, b, n, next, v, changed = 0, last = 0;
	struct ins *x;

	countuses();
	memset((char *)heads, 0, HASH * 2);
	for (i = 1; i <= nrpo; i++) {
		b = rpo[i];
		if (bl[b].npred != 1 || (int)preds[bl[b].pred] != last)
			nknown = 0;
		last = b;
		for (n = bl[b].first; n; n = next) {
			x = &in[n];
			if (x->a)
				x->a = find((int)x->a);
			if (x->b)
				x->b = find((int)x->b);
			if (x->mk == 'v')
				x->mb = find((int)x->mb);
			if (x->op == PHI)
				for (v = 0; v < x->mo; v++)
					pool[x->x + 2 * v + 1] = find(pool[x->x + 2 * v + 1]);
			v = 0;
			if (room(8))
				v = simplify(n);
			x = &in[n];
			if (v == 0 && pure(n))
				v = common(n);
			else if (v == 0 && x->op == LOAD && !(x->fl & VOLATILE)) {
				v = loaded(n);
				if (v == 0)
					remember(n);
			} else if (x->op == STORE || x->op == COPY || x->op == CLEAR || x->op == CALL || x->op == CALLI) {
				changes(x);
				if (x->op == STORE && !(x->fl & VOLATILE))
					remember(n);
			}
			next = in[n].next;
			if (v) {
				rep[n] = v;
				drop(n);
				changed = 1;
			}
		}
	}
	replace();
	return changed;
}

/* ---- Code without a use ---- */

static int nkeep;		/* the instructions that wait in chain[] */

static void keep(int n)
{
	if (n && !(in[n].fl & KEEP)) {
		in[n].fl |= KEEP;
		chain[nkeep++] = n;
	}
}

static void keepall(void)
{
	struct ins *i;
	int k;

	while (nkeep) {
		i = &in[chain[--nkeep]];
		keep((int)i->a);
		keep((int)i->b);
		if (i->mk == 'v')
			keep((int)i->mb);
		if (i->op == PHI)
			for (k = 0; k < i->mo; k++)
				keep(pool[i->x + 2 * k + 1]);
	}
}

static void dead(void)
{
	int n, i, next;

	for (i = 1; i <= nrpo; i++)
		for (n = bl[rpo[i]].first; n; n = in[n].next)
			if (in[n].op == STORE || in[n].op >= PUSH || in[n].op == COPY || in[n].op == CLEAR || in[n].op == LOAD && in[n].fl & VOLATILE)
				keep(n);
	keepall();
	for (i = 1; i <= nrpo; i++)
		for (n = bl[rpo[i]].first; n; n = next) {
			next = in[n].next;
			if (in[n].fl & KEEP)
				in[n].fl &= ~KEEP;
			else {
				drop(n);
				if (bl[rpo[i]].first == bl[rpo[i]].last)
					jumps = 1;	/* flow() removes a block that has only a jump */
			}
		}
}

/* ---- The flow graph ---- */

/* The arguments of the PHIs of the block s from the block `from` come from `to` now, or go away. */
static void phifrom(int s, int from, int to)
{
	int n, k;
	struct ins *i;

	for (n = bl[s].first; n && in[n].op == PHI; n = in[n].next) {
		i = &in[n];
		for (k = 0; k < i->mo; k++)
			if (pool[i->x + 2 * k] == from) {
				if (to)
					pool[i->x + 2 * k] = to;
				else {
					i->mo--;
					pool[i->x + 2 * k] = pool[i->x + 2 * i->mo];
					pool[i->x + 2 * k + 1] = pool[i->x + 2 * i->mo + 1];
					k--;
				}
			}
	}
}

static int empty(int b)		/* only a jump */
{
	return bl[b].first == bl[b].last && in[bl[b].last].op == JP && in[bl[b].last].x != b;
}

static void flow(void)
{
	int i, k, b, s, n, q, j, joined = 0;

	jumps = 0;
	for (i = 1; i <= nrpo; i++) {
		b = rpo[i];
		for (k = 0; k < nsucc(b); k++)
			for (n = 0; n < 20 && empty(s = succ(b, k)) && in[bl[in[bl[s].last].x].first].op != PHI; n++)
				setsucc(b, k, in[bl[s].last].x);
		if (in[bl[b].last].op == BR && in[bl[b].last].x == in[bl[b].last].mo)
			tojump((int)bl[b].last, in[bl[b].last].x);
	}
	findorder();
	/* arguments from blocks that are not there any more */
	for (i = 1; i <= nrpo; i++) {
		b = rpo[i];
		for (n = bl[b].first; n && in[n].op == PHI; n = in[n].next)
			for (k = in[n].mo - 1; k >= 0; k--) {
				q = pool[in[n].x + 2 * k];
				for (j = 0; j < (int)bl[b].npred; j++)
					if ((int)preds[bl[b].pred + j] == q)
						break;
				if (j == (int)bl[b].npred) {
					phifrom(b, q, 0);
					k = in[n].mo;
				}
			}
	}
	/* a block with one way in, from a block with one way out, is a part of it */
	for (i = 2; i <= nrpo; i++) {
		s = rpo[i];
		b = preds[bl[s].pred];
		if (bl[s].npred != 1 || nsucc(b) != 1 || b == s || in[bl[s].first].op == PHI)
			continue;
		joined = 1;
		drop((int)bl[b].last);
		for (n = bl[s].first; n; n = in[n].next)
			in[n].blk = b;
		if (bl[b].last) {
			in[bl[b].last].next = bl[s].first;
			in[bl[s].first].prev = bl[b].last;
		} else
			bl[b].first = bl[s].first;
		bl[b].last = bl[s].last;
		bl[s].first = bl[s].last = 0;
		for (k = 0; k < nsucc(b); k++) {
			q = succ(b, k);
			phifrom(q, s, b);
			for (j = 0; j < (int)bl[q].npred; j++)
				if ((int)preds[bl[q].pred + j] == s)
					preds[bl[q].pred + j] = b;
		}
	}
	if (joined)
		findorder();
	dominators();
}

void improve(void)
{
	int k;

	if (uses == 0) {
		uses = (u8 *)table(maxin, 1);
		heads = (u16 *)table(HASH, 2);
		chain = (u16 *)table(maxin, 2);
	}
	flow();
	for (k = 0; k < 6; k++) {
		k += !round_() * 4;
		dead();
		recycle();
		if (jumps)
			flow();
	}
}
