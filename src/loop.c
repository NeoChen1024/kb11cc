/* Loops: what does not change goes out of them, and products of a counter become counters. */
#include "k2.h"

static int entry;		/* the block before the loop: only from there a way leads into it */

static int isconstant(int v)
{
	register int op = in[v].op;

	return op == CW || op == CL || op == CD || op == LA && in[v].mk != 'v' || op == UNDEF;
}

static int jumpblock(int b, int to)	/* a new block behind b, which only jumps */
{
	int k = newblk(), n = newins(JP, 0);

	bl[k].next = bl[b].next;
	bl[b].next = k;
	in[n].x = to;
	in[n].blk = k;
	bl[k].first = bl[k].last = n;
	at[k] = 0;
	return k;
}

/* A new block for all ways into the loop of h from outside. The set of its blocks is in at[]. */
static void makeentry(int h)
{
	register int k, q;
	int i, n, m, outside = 0, one = 0;
	register struct ins *x;

	for (k = 0; k < (int)bl[h].npred; k++) {
		q = preds[bl[h].pred + k];
		if (!at[q]) {
			outside++;
			one = q;
		}
	}
	entry = one;
	if (outside == 1 && nsucc(one) == 1)
		return;
	for (k = 1; (int)bl[k].next != h; k++)
		;
	entry = jumpblock(k, h);
	for (k = 0; k < (int)bl[h].npred; k++) {
		q = preds[bl[h].pred + k];
		if (!at[q])
			for (i = 0; i < nsucc(q); i++)
				if (succ(q, i) == h)
					setsucc(q, i, entry);
	}
	for (n = bl[h].first; n && in[n].op == PHI; n = in[n].next) {
		m = outside > 1 ? newphi(entry, (int)in[n].t, outside) : 0;
		x = &in[n];
		for (k = 0; k < x->mo; k++) {
			q = pool[x->x + 2 * k];
			if (at[q])
				continue;
			if (m == 0) {
				pool[x->x + 2 * k] = entry;
				continue;
			}
			phiarg(m, q, pool[x->x + 2 * k + 1]);
			x->mo--;
			pool[x->x + 2 * k] = pool[x->x + 2 * x->mo];
			pool[x->x + 2 * k + 1] = pool[x->x + 2 * x->mo + 1];
			k--;
		}
		if (m)
			phiarg(n, entry, m);
	}
}

/* ---- Out of the loop ---- */

static int outside(int v)	/* the value is there before the loop, or it can be */
{
	return v == 0 || !at[in[v].blk] || isconstant(v);
}

static void bring(int v)	/* a constant of the loop goes to its entry */
{
	if (v && at[in[v].blk])
		moveto(entry, v);
}

static int nstores, ncalls;	/* what changes the memory in the loop */
static u16 stores[40];

static void lookstores(void)
{
	register int i, n;

	nstores = ncalls = 0;
	for (i = 1; i <= nrpo; i++)
		if (at[rpo[i]])
			for (n = bl[rpo[i]].first; n; n = in[n].next)
				if (in[n].op == CALL || in[n].op == CALLI)
					ncalls++;
				else if (in[n].op == STORE || in[n].op == COPY || in[n].op == CLEAR) {
					if (nstores < 40)
						stores[nstores] = n;
					nstores++;
				}
}

/* If each turn does the block b before it can leave the loop: then the first turn does it. */
static int certain(int b, int h)
{
	register int i, k, c;

	if (b == h)
		return 1;
	for (i = 1; i <= nrpo; i++) {
		c = rpo[i];
		if (!at[c] || dominates(b, c))
			continue;
		for (k = 0; k < nsucc(c); k++)
			if (!at[succ(c, k)] || succ(c, k) == h)
				return 0;
	}
	return 1;
}

static int fixedload(int n, int h)	/* the memory of the load does not change in the loop */
{
	struct ins *i = &in[n];
	int k;

	if (i->fl & VOLATILE || nstores > 40 || ncalls && callchanges(i) || i->mk == 'v' && !certain((int)i->blk, h))
		return 0;
	for (k = 0; k < nstores; k++)
		if (mayalias(&in[stores[k]], i))
			return 0;
	return 1;
}

static int usesof(int v)
{
	register int n, k, c = 0;

	for (n = 1; n < nin; n++) {
		if (in[n].op == NOP)
			continue;
		c += ((int)in[n].a == v) + ((int)in[n].b == v) + (in[n].mk == 'v' && (int)in[n].mb == v);
		if (in[n].op == PHI)
			for (k = 0; k < in[n].mo; k++)
				c += pool[in[n].x + 2 * k + 1] == v;
	}
	return c;
}

/* If the only work of `x & constant` is a comparison with 0: in the loop, `bit` does it without a register. */
static int isbittest(register int n)
{
	register int k, some = 0;

	if (in[n].op != AND || in[n].t != 'w' || in[in[n].a].op != CW && in[in[n].b].op != CW)
		return 0;
	for (k = 1; k < nin; k++)
		some += in[k].op == BR && in[k].k <= NE && (int)in[k].a == n && in[in[k].b].op == CW && in[in[k].b].mo == 0;
	return some && some == usesof(n);
}

static void invariants(int h)
{
	register int i, n;
	int next, b;
	register struct ins *x;

	for (i = 1; i <= nrpo; i++) {
		b = rpo[i];
		if (!at[b])
			continue;
		for (n = bl[b].first; n; n = next) {
			next = in[n].next;
			x = &in[n];
			if (isconstant(n) || !outside((int)x->a) || !outside((int)x->b) || x->mk == 'v' && !outside((int)x->mb))
				continue;
			if (x->op == LOAD ? !fixedload(n, h) : !pure(n) || isbittest(n))
				continue;
			/* these can stop the program: the functions for long numbers divide with the FP11 */
			if ((x->op == DIV || x->op == REM || x->op == UDV || x->op == URM || x->op == CV && x->k >= DW) && !certain(b, h))
				continue;
			bring((int)x->a);
			bring((int)x->b);
			if (x->mk == 'v')
				bring((int)x->mb);
			moveto(entry, n);
		}
	}
}

/* ---- Variables of the memory ---- */

static void setplace(struct ins *x, struct ins *from)	/* x is an access at the same place */
{
	x->mk = from->mk;
	x->mb = from->mb;
	x->ms = from->ms;
	x->mo = from->mo;
}

static void transfer(int b, struct ins *from, struct ins *to)	/* at the end of the block b */
{
	int n = newins(LOAD, (int)from->t), k = newins(STORE, (int)from->t);

	setplace(&in[n], from);
	setplace(&in[k], to);
	in[k].a = n;
	append(b, n);
	append(b, k);
}

static int sameplace(register struct ins *x, struct ins *y)
{
	return x->op <= STORE && x->t == y->t && x->mk == y->mk && x->mb == y->mb && x->ms == y->ms && x->mo == y->mo && !(x->fl & VOLATILE);
}

/*
 * A place of the memory that the loop reads and writes is a variable during the loop: a load before it, and a store on each way
 * out. Each turn must store there, so that no store is new. A call, or another access that can be the same place, prevents this.
 * The result is not 0 if there is such a place. promoteall() then makes a value of it.
 */
#define EXITS 3
static int carried(int h)
{
	register int n, b;
	int i, k, s, loads, words = 2, reals = 5, exits = 0;
	u16 way[EXITS];
	register struct ins *x;
	struct ins *y, old, new_;

	if (piece || ncalls || nstores > 40 || nbl + EXITS >= maxbl)
		return 0;
	for (i = 1; i <= nrpo; i++)
		for (b = rpo[i], k = 0; at[b] && k < nsucc(b); k++)
			if (!at[succ(b, k)]) {
				if (exits == EXITS || in[bl[b].last].op == SW)
					return 0;
				way[exits++] = 2 * b + k;
			}
	new_ = in[0];
	new_.mk = 's';
	for (s = 0; exits && s < nstores; s++) {
		x = &in[stores[s]];
		k = x->t == 'w' ? 1 : x->t == 'l' ? 2 : 0;
		if (!sameplace(x, x) || x->t == 'b' || x->t == 'u' || x->mk == 's' && !(sl[x->mb].fl & MEMORY) || x->mk == 'v' && !outside((int)x->mb) ||
		    k > words || k == 0 && reals == 0 || !certain((int)x->blk, h) || nsl + 1 >= maxslot || !room(4 * EXITS + 4))
			continue;
		loads = 0;
		for (n = 1; n < nin; n++) {
			y = &in[n];
			if (y->op < LOAD || y->op > CLEAR && y->op != PUSHM || !at[y->blk])
				continue;
			if (sameplace(y, x))
				loads += y->op == LOAD;
			else if (y->op > STORE || mayalias(y, x))
				break;
		}
		if (n < nin || loads == 0)
			continue;
		words -= k;
		reals -= k == 0;
		if (x->mk == 'v')
			bring((int)x->mb);
		old = *x;
		new_.mb = n = newslot();
		sl[n].t = new_.t = old.t;
		sl[n].size = bytes((int)old.t);
		transfer(entry, &old, &new_);
		for (i = 0; i < exits; i++) {
			b = way[i] >> 1;
			if (at[b]) {
				/* a block of its own for this way */
				k = succ(b, way[i] & 1);
				n = jumpblock(b, k);
				setsucc(b, way[i] & 1, n);
				phiway(k, b, n);
				way[i] = 2 * n;
				b = n;
			}
			transfer(b, &new_, &old);
		}
		for (n = 1; n < nin; n++)
			if (at[in[n].blk] && in[n].op >= LOAD && sameplace(&in[n], &old))
				setplace(&in[n], &new_);
	}
	return new_.mb;
}

/* ---- Counters ---- */

static int phifrom(int n, int inside)	/* the argument of a PHI with two of them: from the loop, or from outside */
{
	struct ins *i = &in[n];

	return pool[i->x + (at[pool[i->x]] == (u16)inside ? 1 : 3)];
}

/* The step of the counter n, a constant: n = PHI(start, n + step). `next` gets the addition. 0: it is not one. */
static int counter(int n, int *next)
{
	register struct ins *i = &in[n], *x, *y;
	int k, l = i->t == 'l';

	if (i->op != PHI || !l && i->t != 'w' || i->mo != 2 || at[pool[i->x]] == at[pool[i->x + 2]])
		return 0;
	k = phifrom(n, 1);
	x = &in[k];
	y = &in[x->b];
	if (x->op != ADD || (int)x->a != n || !at[x->blk] || (l ? y->op != CL || y->x != y->mo >> 15 : y->op != CW))
		return 0;
	*next = k;
	return y->mo;
}

/* The same for n = PHI(start, n + v), if v is a word from outside the loop. */
static int variable(register int n, int *next)
{
	register int k;

	if (in[n].op != PHI || in[n].t != 'w' || in[n].mo != 2 || at[pool[in[n].x]] == at[pool[in[n].x + 2]])
		return 0;
	k = phifrom(n, 1);
	if (in[k].op != ADD || !at[in[k].blk])
		return 0;
	if ((int)in[k].b == n) {
		in[k].b = in[k].a;
		in[k].a = n;
	}
	*next = k;
	return (int)in[k].a == n && in[in[k].b].op != CW && outside((int)in[k].b);
}

static int atentry(int op, int a, int b)	/* a op b before the loop */
{
	int n = newins(op, 'w');

	in[n].a = a;
	in[n].b = b;
	append(entry, n);
	return n;
}

static int constant(int c)
{
	register int n = newins(CW, 0);

	in[n].mo = c;
	append(entry, n);
	return n;
}

static int isaddress(int n)	/* an access in the loop has this value as its base */
{
	int i, k;

	for (i = 1; i <= nrpo; i++)
		if (at[rpo[i]])
			for (k = bl[rpo[i]].first; k; k = in[k].next)
				if ((in[k].op == LOAD || in[k].op == STORE) && in[k].mk == 'v' && (int)in[k].mb == n)
					return 1;
	return 0;
}

/*
 * n = p op v, for a counter p and a value v from outside: n becomes a counter q of its own. The result is q. The step is a
 * constant, or 0: then it is the value that `next` adds.
 */
static int newcounter(int h, int p, int next, int step, int n, register int v)
{
	register int q;
	int start, by, k;
	register int op = in[n].op;

	bring(v);
	start = phifrom(p, 0);
	bring(start);
	start = atentry(op, start, v);
	if (op == CV) {
		in[start].t = 0;
		in[start].k = LW;
	}
	if (step == 0) {
		by = in[next].b;
		bring(by);
		if (op != ADD)
			by = atentry(op, by, v);
	} else if (op == ADD || op == CV)
		by = constant(step);
	else if (in[v].op == CW)
		by = constant(op == SHL ? (int)(i16)((u16)step << (in[v].mo & 15)) : (int)(i16)((u16)step * (u16)in[v].mo));
	else
		by = step == 1 ? v : atentry(MUL, v, constant(step));
	q = newphi(h, 'w', 2);
	k = newins(ADD, 'w');
	in[k].a = q;
	in[k].b = by;
	after(next, k);
	phiarg(q, entry, start);
	for (op = 0; op < 2; op++)
		if (at[pool[in[p].x + 2 * op]])
			phiarg(q, pool[in[p].x + 2 * op], k);
	return q;
}

/* If n has no other use than products with constants: these become counters too, and then n goes away. */
static int scaled(int n)
{
	register int k, some = 0;

	for (k = 1; k < nin; k++)
		if ((in[k].op == SHL || in[k].op == MUL) && (int)in[k].a == n && in[in[k].b].op == CW && at[in[k].blk])
			some++;
	return some && some == usesof(n);
}

static void counters(int h)
{
	register int p, n;
	int i, next, step, more, b, v, made = 0, q;
	register struct ins *x;

	for (more = 1; more && made < 12; ) {
		more = 0;
		for (p = bl[h].first; p && in[p].op == PHI && !more; p = in[p].next) {
			step = counter(p, &next);
			if (step == 0 && !variable(p, &next))
				continue;
			for (i = 1; i <= nrpo && !more; i++) {
				b = rpo[i];
				if (!at[b])
					continue;
				for (n = bl[b].first; n && !more; n = in[n].next) {
					x = &in[n];
					v = 0;
					if (x->op == CV && x->k == LW && (int)x->a == p) {
						/* the low word of a long counter is a counter too */
						if (!room(20) || !poolroom(8))
							continue;
						q = newcounter(h, p, next, step, n, 0);
						rep[n] = q;
						drop(n);
						replace();
						more = 1;
						made++;
						break;
					}
					if (n == next || x->t != 'w' || in[p].t != 'w')
						continue;
					if (x->op == MUL || x->op == ADD) {
						if ((int)x->a != p && (int)x->b == p) {
							x->b = x->a;
							x->a = p;
						}
						if ((int)x->a == p)
							v = x->b;
					} else if (x->op == SHL && (int)x->a == p && in[x->b].op == CW)
						v = x->b;
					if (v == 0 || !outside(v) || x->op == ADD && (in[v].op == CW || !isaddress(n) && !scaled(n)) || !room(20) || !poolroom(8))
						continue;
					q = newcounter(h, p, next, step, n, v);
					rep[n] = q;
					drop(n);
					replace();
					more = 1;
					made++;
				}
			}
		}
	}
}

/* ---- The test at the end ---- */

static int numberof(register int v, register i32 *c)
{
	if (in[v].op == CW)
		*c = in[v].mo;
	else if (in[v].op == CL)
		*c = (i32)((u32)(u16)in[v].x << 16 | (u16)in[v].mo);
	else
		return 0;
	return 1;
}

/* If a way into the loop shows that `start k limit` is true. */
static int guarded(int start, int limit, int k)
{
	i32 a, b;
	register int q, j;
	register struct ins *t;

	if (numberof(start, &a) && numberof(limit, &b))
		return k == LO ? (u32)a < (u32)b : a < b;
	for (q = entry; bl[q].npred == 1; ) {
		j = q;
		q = preds[bl[q].pred];
		t = &in[bl[q].last];
		if (t->op != BR || t->x == t->mo) {
			if (nsucc(q) != 1)
				return 0;
			continue;
		}
		if (t->x != j)
			return 0;
		if ((int)t->a == start && (int)t->b == limit)
			return (int)t->k == k;
		/* a comparison with 0 has other forms */
		if ((int)t->a == limit && numberof(start, &a) && a == 0 && numberof((int)t->b, &b) && b == 0)
			return k == LO ? t->k == NE || t->k == HI : t->k == GT;
		return 0;
	}
	return 0;
}

static int lowword(int v)	/* in the entry */
{
	int n;

	if (isvalue(v) != 'l')
		return v;
	if (in[v].op == CL)
		return constant(in[v].mo);
	n = atentry(CV, v, 0);
	in[n].t = 0;
	in[n].k = LW;
	return n;
}

/*
 * A counter p that has no use but the test at the end: a pointer of the loop does the test, so that p goes away. The loop has
 * an access with this pointer in each turn, so the pointer cannot go around the 64 KiB. Without such a pointer, p counts
 * down to 0.
 */
static void lasttest(int h)
{
	register int p;
	int q, next, qnext, step, i, k, limit, start, n, c;
	register struct ins *x, *e;

	for (p = bl[h].first; p && in[p].op == PHI; p = in[p].next) {
		step = counter(p, &next);
		if (step != 1 || usesof(p) != 1 || usesof(next) != 2)
			continue;
		e = &in[bl[in[next].blk].last];
		if (e->op != BR || (int)e->a != next || e->k != LT && e->k != LO || e->x != h || at[e->mo] || !outside((int)e->b))
			continue;
		limit = e->b;
		start = phifrom(p, 0);
		if (!guarded(start, limit, (int)e->k) || !room(12) || !poolroom(4))
			continue;
		bring(limit);
		bring(start);
		n = atentry(SUB, lowword(limit), lowword(start));
		for (q = bl[h].first; q && in[q].op == PHI; q = in[q].next) {
			c = q != p && in[q].t == 'w' ? counter(q, &qnext) : 0;
			if (c <= 0 || (int)in[qnext].blk != (int)in[next].blk)
				continue;
			for (i = 1; i <= nrpo; i++)
				if (at[rpo[i]] && certain((int)rpo[i], h))
					for (k = bl[rpo[i]].first; k; k = x->next) {
						x = &in[k];
						if ((x->op == LOAD || x->op == STORE) && x->mk == 'v' && ((int)x->mb == q || (int)x->mb == qnext) &&
						    bytes((int)x->t) <= c && !x->ms)
							goto found;
					}
		}
		if (in[p].t == 'l')
			continue;
		/* n, n - 1 ... 0 */
		for (k = 0; k < 2; k++)
			if (!at[pool[in[p].x + 2 * k]])
				pool[in[p].x + 2 * k + 1] = n;
		in[p].ms = 0;		/* ranges() has seen the other direction */
		in[next].b = constant(-1);
		e->k = NE;
		e->b = constant(0);
		continue;
found:
		k = phifrom(q, 0);
		bring(k);
		n = atentry(ADD, k, c == 1 ? n : atentry(MUL, n, constant(c)));
		/* the additions can be behind each other: the test needs the later one */
		e->t = 'w';
		e->k = NE;
		e->a = qnext;
		e->b = n;
	}
}

/* ---- The range of a counter ---- */

/*
 * p = PHI(start, p + 1), and the loop goes on only if p + 1 is below a limit: p has no other bits than the start and the
 * limit. The addition can have the type of a byte.
 */
static int range(int h)		/* 1 if there is one */
{
	int p, k, e, start;
	i32 a, b;
	u16 m;
	int some = 0;

	for (p = bl[h].first; p && in[p].op == PHI; p = in[p].next) {
		if (in[p].t != 'w' || in[p].mo != 2 || at[pool[in[p].x]] == at[pool[in[p].x + 2]] || in[p].ms)
			continue;
		k = phifrom(p, 1);
		start = phifrom(p, 0);
		if (!numberof(start, &a) || a < 0)
			continue;
		e = bl[pool[in[p].x + (at[pool[in[p].x]] ? 0 : 2)]].last;
		if (in[e].op != BR || (int)in[e].a != k || in[e].x != h || in[e].mo == h || in[e].k != LT && in[e].k != LO)
			continue;
		if (!numberof((int)in[e].b, &b))
			b = in[e].k == LT ? 0x7fff : 0;
		if (in[k].op == CV && in[k].k <= CW_) {
			if (in[k].k == BW && (a >= 127 || b > 127))
				continue;	/* 127 + 1 is -128, and the loop goes on */
			k = in[k].a;
		}
		if (in[k].op != ADD || (int)in[k].a != p || in[in[k].b].op != CW || in[in[k].b].mo != 1 || b <= 0)
			continue;
		/* the largest value is one below the limit */
		b = b - 1 > a ? b - 1 : a;
		for (m = 1; (i32)m < b; m = m << 1 | 1)
			;
		in[p].ms = m;
		some = 1;
	}
	return some;
}

int ranges(void)
{
	register int i, some = 0;

	for (i = 1; i <= nrpo; i++)
		if (loopbody((int)rpo[i]))
			some |= range((int)rpo[i]);
	return some;
}

/* ---- All loops ---- */

#define MAXLOOP 50

static u16 heads[MAXLOOP];

void lasttests(void)
{
	register int i, k, q;
	int one;

	loopdepth();
	for (i = nrpo; i > 0; i--) {
		if (!loopbody((int)rpo[i]))
			continue;
		one = entry = 0;
		for (k = 0; k < (int)bl[rpo[i]].npred; k++) {
			q = preds[bl[rpo[i]].pred + k];
			if (!at[q]) {
				one++;
				entry = q;
			}
		}
		if (one == 1 && nsucc(entry) == 1)
			lasttest((int)rpo[i]);
	}
}

int loops(void)			/* the number of loops */
{
	int i, k, n = 0, deep;

	loopdepth();
	for (i = 1; i <= nrpo && n < MAXLOOP; i++)
		if (loopbody((int)rpo[i]))
			heads[n++] = rpo[i];
	if (n == 0)
		return 0;
	for (deep = 9; deep > 0; deep--)
		for (k = 0; k < n; k++) {
			if ((int)bl[heads[k]].depth != deep && !(deep == 9 && bl[heads[k]].depth > 9) || nbl + 2 >= maxbl || !room(40) || !poolroom(60))
				continue;
			loopbody((int)heads[k]);
			makeentry((int)heads[k]);
			findorder();
			dominators();
			loopdepth();
			loopbody((int)heads[k]);
			lookstores();
			invariants((int)heads[k]);
			if (carried((int)heads[k])) {
				findorder();
				dominators();
				promoteall();
				loopdepth();
				loopbody((int)heads[k]);
				lookstores();
				invariants((int)heads[k]);
			}
			counters((int)heads[k]);
		}
	return n;
}

/* ---- The place of an addition ---- */

/*
 * v = x + c, with other accesses at the address x in the same block: the addition goes behind the last one that is below
 * x + c, and the later ones use v. Then x and v can be the same register, and an access can do the addition. If c is negative,
 * it goes behind the last one that is not below x.
 */
static void swapbase(int k, int n, int c)
{
	in[k].mb = n;
	in[k].mo -= c;
}

/* If the instruction k is an access at x, behind n on each way: then it can use n = x + c. */
static int canswap(register int k, int x, int n)
{
	return in[k].mk == 'v' && (int)in[k].mb == x && (in[k].op == LOAD || in[k].op == STORE) && (int)in[k].a != x &&
	    dominates((int)in[n].blk, (int)in[k].blk);
}

/* If the value x can still have a use behind the block of n, except for those that canswap() accepts. */
static int needed(int x, int n)
{
	register int k, i;
	int b, m = 0, home_ = in[x].blk, here = in[n].blk;
	register struct ins *u;

	for (b = 0; b < nbl; b++)
		at[b] = 0;		/* 1: a use, 2: the walk was there */
	for (k = 1; k < nin; k++) {
		u = &in[k];
		if (u->op == PHI) {
			for (i = 0; i < u->mo; i++)
				if (pool[u->x + 2 * i + 1] == x)
					at[pool[u->x + 2 * i]] = 1;
		} else if (u->op != NOP && (int)u->blk != here && ((int)u->a == x || (int)u->b == x || u->mk == 'v' && (int)u->mb == x) &&
		    !canswap(k, x, n))
			at[u->blk] = 1;
	}
	if (at[here])
		return 1;
	stack[m++] = here;
	while (m) {
		b = stack[--m];
		for (i = 0; i < nsucc(b); i++) {
			k = succ(b, i);
			if (k == home_ || at[k] == 2)
				continue;
			if (at[k] == 1)
				return 1;
			at[k] = 2;
			stack[m++] = k;
		}
	}
	return 0;
}

static void move(register int n)
{
	register int k;
	int x = in[n].a, c = in[in[n].b].mo, place = 0, first = 0, behind = 0, v;
	register struct ins *u;

	for (k = bl[in[n].blk].first; k; k = in[k].next) {
		u = &in[k];
		if (k == n) {
			behind = 1;
			continue;
		}
		if (u->op == PHI) {
			if (k == x)
				place = k;
			continue;
		}
		if (u->mk == 'v' && (int)u->mb == n || (int)u->a == n || (int)u->b == n)
			behind = 2;
		if (k == x || (int)u->a == x || (int)u->b == x || u->mk == 'v' && (int)u->mb == x && ((c > 0 ? u->mo < c : u->mo >= 0) || u->op != LOAD && u->op != STORE)) {
			place = k;
			first = 0;
			if (behind == 2)
				return;		/* a use of v is before this place */
		} else if (u->mk == 'v' && (int)u->mb == x && first == 0 && behind != 2)
			first = k;
	}
	if (place && in[place].next == 0 || !room(4) || needed(x, n))
		return;
	k = place ? (int)in[place].next : first ? first : n;
	while (in[k].op == PHI || k == n)
		k = in[k].next;
	movebefore(k, n);
	v = newins(CW, 0);	/* the old constant can be behind this place */
	in[v].mo = c;
	before(n, v);
	in[n].b = v;
	for (k = 1; k < nin; k++)
		if (in[k].blk != in[n].blk && in[k].op != NOP && canswap(k, x, n))
			swapbase(k, n, c);
	for (k = in[n].next; k; k = in[k].next)
		if (in[k].mk == 'v' && (int)in[k].mb == x)
			swapbase(k, n, c);
}

void sink(void)
{
	register int i, n, count;
	int k;
	static u16 list[30];

	for (i = 1; i <= nrpo; i++) {
		count = 0;
		for (n = bl[rpo[i]].first; n; n = in[n].next)
			if (in[n].op == ADD && in[n].t == 'w' && in[in[n].b].op == CW && in[in[n].b].mo && count < 30)
				list[count++] = n;
		for (k = 0; k < count; k++)
			move((int)list[k]);
	}
}
