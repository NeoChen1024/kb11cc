/* What is known about the values, and which loads and operations another instruction can do. */
#include "k4.h"

u16 *def, *goal;
u8 *cnt, *ndef;

struct ins *defof(int v)
{
	return &in[def[v]];
}

/* ---- Values ---- */

void counts(void)
{
	int n;
	struct ins *i;

	def = (u16 *)zeros(nval + 1, 2);
	goal = (u16 *)zeros(nval + 1, 2);
	cnt = (u8 *)zeros(nval + 1, 1);
	ndef = (u8 *)zeros(nval + 1, 1);

	argtaken = argalways;
	for (n = 1; n < nsl; n++)
		sl[n].fl &= INREG | ALWAYS | (sl[n].fl & ALWAYS ? TAKEN : 0);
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

int single(int v)
{
	return cnt[v] == 1 && def[v];
}

/* If the operation n gives the same result directly before the instruction `at`. Volatile accesses keep their order. */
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
		if (i->fl & VOLATILE && ((k->op == LOAD || k->op == STORE) && k->fl & VOLATILE || k->op == COPY || k->op == CLEAR))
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
		if (k->op == ADD && k->t == 'w' && k->a == i->mb && defof((int)k->b)->op == CW && def[k->d] && !(k->fl & LATE)) {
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

	return single(v) && in[k].op == LOAD && in[k].blk == in[n].blk && still(k, n);
}

static int sameplace(struct ins *k, struct ins *s)
{
	return k->op == LOAD && k->mk == s->mk && k->mb == s->mb && k->ms == s->ms && k->mo == s->mo && bytes((int)k->t) == bytes((int)s->t) &&
	    k->blk == s->blk;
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

	if (s->t == 'f' || s->t == 'd' || !def[v])
		return;
	/* of a volatile object there is no test behind the change: it could become a second access */
	if (cnt[v] != 1 && (cnt[v] != 2 || s->fl & VOLATILE || (e = testof(v, n)) == 0))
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
	if (k->fl & VOLATILE && cnt[v] != 1)
		return;			/* the load stays for the other uses, so this would be a second one */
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
	int k;

	if (i->t != 'w')
		return;
	if (y->op == CW && isbyteload((int)i->a, n) && inbyte(y->mo, x->t == 'b')) {
		fold((int)def[i->a], n);
		return;
	}
	if (x->op == LOAD && y->op == LOAD && x->t == y->t && x->t != 'w') {
		k = i->a;
		if (i->k <= NE && !isbyteload(k, n)) {
			i->a = i->b;
			i->b = k;
		}
		/* the other one can stay in a register: its low byte is sufficient */
		if (isbyteload((int)i->a, n)) {
			fold((int)def[i->a], n);
			if (isbyteload((int)i->b, n))
				fold((int)def[i->b], n);
		}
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

void lookahead(int b)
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
		if (i->op != LOAD || i->fl & FOLD || !single((int)i->d) || i->t == 'f')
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
