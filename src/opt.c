/* The rounds of the optimizer: common expressions, loads that are not necessary, code without a use, and the flow graph. */
#include "k2.h"

u8 *uses;

static void use(register int v)
{
	if (v && uses[v] < 255)
		uses[v]++;
}

/* Which slots and arguments a pointer can reach; uses[] has the number of uses of each LA. */
static void taken(register u8 *uses)
{
	register int n;

	argtaken = argalways;
	for (n = 1; n < nsl; n++)
		if (!(sl[n].fl & ALWAYS))
			sl[n].fl &= ~TAKEN;
	/* an address that only a COPY reads from is not taken */
	for (n = 1; n < nin; n++)
		if (in[n].op == COPY)
			uses[in[n].a]--;
	for (n = 1; n < nin; n++)
		if (in[n].op == LA && uses[n]) {
			if (in[n].mk == 's')
				sl[in[n].mb].fl |= TAKEN;
			else if (in[n].mk == 'p')
				argtaken = 1;
		}
	for (n = 1; n < nin; n++)
		if (in[n].op == COPY)
			uses[in[n].a]++;
}

void countuses(void)
{
	register int n, k;
	register struct ins *i;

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

/* ---- Common expressions ---- */

#define HASH 128
static u16 *heads, *chain;

int pure(int n)
{
	register int op = in[n].op;

	return op >= CW && op <= LA || op >= ADD && op <= CV || op == WMUL || op == HSB;
}

static int equal(register struct ins *i, register struct ins *j)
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

int callchanges(register struct ins *j)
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
	register int k;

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
	register struct ins *i = &in[n], *j;
	register int k;
	int v;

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
	register int n, v;
	int i, b, next, changed = 0, last = 0;
	register struct ins *x;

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
				uses[v] = uses[v] + uses[n] > 255 ? 255 : uses[v] + uses[n];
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

static void keep(register int n)
{
	if (n && !(in[n].fl & KEEP)) {
		in[n].fl |= KEEP;
		chain[nkeep++] = n;
	}
}

static void keepall(void)
{
	register struct ins *i;
	register int k;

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
	register int n, i, next;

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
void phiway(int s, int from, int to)
{
	register int n, k;
	register struct ins *i;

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
	register int k, b;
	int i, s, n, q, j, joined = 0;
	register struct blk *r;
	struct blk *p;
	struct ins *x;

	jumps = 0;
	for (i = 1; i <= nrpo; i++) {
		b = rpo[i];
		for (k = 0; k < nsucc(b); k++)
			for (n = 0; n < 20 && empty(s = succ(b, k)) && in[bl[in[bl[s].last].x].first].op != PHI; n++)
				setsucc(b, k, in[bl[s].last].x);
		x = &in[bl[b].last];
		if (x->op == BR && x->x == x->mo)
			tojump((int)bl[b].last, x->x);
	}
	findorder();
	/* arguments from blocks that are not there any more */
	for (i = 1; i <= nrpo; i++) {
		b = rpo[i];
		p = &bl[b];
		for (n = p->first; n && (x = &in[n])->op == PHI; n = x->next)
			for (k = x->mo - 1; k >= 0; k--) {
				q = pool[x->x + 2 * k];
				for (j = 0; j < (int)p->npred; j++)
					if ((int)preds[p->pred + j] == q)
						break;
				if (j == (int)p->npred) {
					phiway(b, q, 0);
					k = x->mo;
				}
			}
	}
	/* a block with one way in, from a block with one way out, is a part of it */
	for (i = 2; i <= nrpo; i++) {
		s = rpo[i];
		r = &bl[s];
		b = preds[r->pred];
		p = &bl[b];
		if (r->npred != 1 || nsucc(b) != 1 || b == s || in[r->first].op == PHI)
			continue;
		joined = 1;
		drop((int)p->last);
		for (n = r->first; n; n = in[n].next)
			in[n].blk = b;
		if (p->last) {
			in[p->last].next = r->first;
			in[r->first].prev = p->last;
		} else
			p->first = r->first;
		p->last = r->last;
		r->first = r->last = 0;
		for (k = 0; k < nsucc(b); k++) {
			q = succ(b, k);
			phiway(q, s, b);
			r = &bl[q];
			for (j = 0; j < (int)r->npred; j++)
				if ((int)preds[r->pred + j] == s)
					preds[r->pred + j] = b;
		}
	}
	if (joined)
		findorder();
	dominators();
}

void improve(void)
{
	register int k;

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
