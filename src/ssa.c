/* Variables of the function become values: each value has one definition, and PHI joins them. And back again. */
#include "k2.h"

/*
 * The dominators [Cooper, Harvey, Kennedy: "A Simple, Fast Dominance Algorithm"], and numbers of a walk through their tree:
 * a dominates b if the numbers of b are inside of those of a.
 */
void dominators(void)
{
	int i, k, b, q, d, more = 1, n;

	for (i = 1; i <= nrpo; i++)
		bl[rpo[i]].idom = 0;
	bl[1].idom = 1;
	while (more) {
		more = 0;
		for (i = 2; i <= nrpo; i++) {
			b = rpo[i];
			d = 0;
			for (k = 0; k < (int)bl[b].npred; k++) {
				q = preds[bl[b].pred + k];
				if (bl[q].idom == 0)
					continue;
				if (d == 0) {
					d = q;
					continue;
				}
				while (q != d) {
					while (bl[q].order > bl[d].order)
						q = bl[q].idom;
					while (bl[d].order > bl[q].order)
						d = bl[d].idom;
				}
			}
			if ((int)bl[b].idom != d) {
				bl[b].idom = d;
				more = 1;
			}
		}
	}
	/* out gets the number of blocks below each one; then in is the place in the walk */
	for (i = 1; i <= nrpo; i++)
		bl[rpo[i]].out = 1;
	for (i = nrpo; i > 1; i--)
		bl[bl[rpo[i]].idom].out += bl[rpo[i]].out;
	bl[1].in = 1;
	for (i = 1; i <= nrpo; i++)
		bl[rpo[i]].depth = 1;	/* for now: the next free place below this block */
	for (i = 2; i <= nrpo; i++) {
		b = rpo[i];
		d = bl[b].idom;
		n = bl[d].in + bl[d].depth;
		bl[d].depth += bl[b].out;
		bl[b].in = n;
	}
	for (i = 1; i <= nrpo; i++) {
		b = rpo[i];
		bl[b].out += bl[b].in - 1;
		bl[b].depth = 0;
	}
}

int dominates(int a, int b)
{
	return bl[a].in <= bl[b].in && bl[b].in <= bl[a].out;
}

/* ---- PHI ---- */

/* The arguments of a PHI are pairs in pool: a block and a value. x is their place, mo their number. */
int newphi(int b, int t, int n)
{
	int i = newins(PHI, t);

	in[i].x = poolget(2 * n);
	in[i].mo = 0;
	if (bl[b].first)
		before((int)bl[b].first, i);
	in[i].blk = b;
	return i;
}

void phiarg(int i, int from, int v)
{
	pool[in[i].x + 2 * in[i].mo] = from;
	pool[in[i].x + 2 * in[i].mo + 1] = v;
	in[i].mo++;
}

/* ---- Slots to values ---- */

/* rep[v] is the value that replaces v, or 0. */
u16 *rep;

int find(int v)
{
	while (rep[v])
		v = rep[v];
	return v;
}

/* All operands get their final values. */
void replace(void)
{
	int n, k;
	struct ins *i;

	for (n = 1; n < nin; n++) {
		i = &in[n];
		if (i->op == NOP)
			continue;
		if (i->a)
			i->a = find((int)i->a);
		if (i->b)
			i->b = find((int)i->b);
		if (i->mk == 'v')
			i->mb = find((int)i->mb);
		if (i->op == PHI)
			for (k = 0; k < i->mo; k++)
				pool[i->x + 2 * k + 1] = find(pool[i->x + 2 * k + 1]);
	}
	for (n = 1; n < nin; n++)
		rep[n] = 0;
}

#define UP 1			/* the block reads the variable before it writes it */
#define DEF 2
#define LIVE 4			/* the variable is alive at the start */
#define JOIN 8			/* the block needs a PHI */
static u8 *flag;
#define work stack
#define now at

/* An access of the variable s (>0) or of the argument at the distance -s-1. */
static int accesses(struct ins *i, int s)
{
	return (i->op == LOAD || i->op == STORE) && (s > 0 ? i->mk == 's' && (int)i->mb == s : i->mk == 'p' && i->mo == -s - 1);
}

static int undefined(int t)
{
	int i = newins(UNDEF, t);

	before((int)bl[1].first, i);
	return i;
}

static int memory(int t)		/* the class of a value for a type in the memory */
{
	return t == 'b' || t == 'u' || t == 'w' ? 'w' : t == 'l' ? 'l' : 'd';
}

static void promote(int s, int t)
{
	int i, k, b, q, n = 0, v, w, c = memory(t), first = 0, phis = 0, args = 0;
	struct ins *x;

	for (i = 1; i <= nrpo; i++) {
		b = rpo[i];
		flag[b] = 0;
		now[b] = 0;
		for (k = bl[b].first; k; k = in[k].next)
			if (accesses(&in[k], s)) {
				if (in[k].op == STORE)
					flag[b] |= DEF;
				else if (!(flag[b] & DEF))
					flag[b] |= UP;
			}
		if (flag[b] & UP) {
			flag[b] |= LIVE;
			work[n++] = b;
		}
	}
	while (n) {
		b = work[--n];
		for (k = 0; k < (int)bl[b].npred; k++) {
			q = preds[bl[b].pred + k];
			if (!(flag[q] & (DEF | LIVE))) {
				flag[q] |= LIVE;
				work[n++] = q;
			}
		}
	}
	/* a PHI at each join behind a definition */
	for (i = 1; i <= nrpo; i++)
		if (flag[rpo[i]] & DEF || rpo[i] == 1)
			work[n++] = rpo[i];
	while (n) {
		w = work[--n];
		for (i = 1; i <= nrpo; i++) {
			b = rpo[i];
			if (bl[b].npred < 2 || (flag[b] & (LIVE | JOIN)) != LIVE)
				continue;
			for (k = 0; k < (int)bl[b].npred; k++)
				for (q = preds[bl[b].pred + k]; q != (int)bl[b].idom; q = bl[q].idom)
					if (q == w)
						goto join;
			continue;
join:
			flag[b] |= JOIN;
			phis++;
			args += 2 * bl[b].npred;
			if (!(flag[b] & DEF))
				work[n++] = b;
		}
	}
	if (!room(phis + 3) || !poolroom(args))
		return;		/* the variable stays in the memory */
	if (s < 0 && (flag[1] & LIVE)) {
		/* the argument comes from the memory at the start */
		first = newins(LOAD, t);
		in[first].mk = 'p';
		in[first].mo = -s - 1;
		before((int)bl[1].first, first);
	}
	for (i = 1; i <= nrpo; i++) {
		b = rpo[i];
		v = b == 1 ? first : (int)now[bl[b].idom];
		if (flag[b] & JOIN)
			v = newphi(b, c, (int)bl[b].npred);
		for (k = bl[b].first; k; k = w) {
			w = in[k].next;
			x = &in[k];
			if (!accesses(x, s) || k == first)
				continue;
			if (x->op == STORE && (t == 'b' || t == 'u' || t == 'f')) {
				/* the store of a small type is a conversion */
				x->op = CV;
				x->k = t == 'b' ? BW : t == 'u' ? CW_ : DF;
				x->t = 0;
				x->mk = 0;
				x->mb = x->mo = 0;
				v = k;
				continue;
			}
			if (x->op == STORE)
				v = x->a;
			else {
				if (v == 0)
					v = undefined(c);
				rep[k] = v;
			}
			drop(k);
		}
		now[b] = v;
	}
	for (i = 1; i <= nrpo; i++) {
		b = rpo[i];
		if (flag[b] & JOIN)
			for (k = 0; k < (int)bl[b].npred; k++) {
				q = preds[bl[b].pred + k];
				if (now[q] == 0)
					now[q] = undefined(c);
				phiarg((int)bl[b].first, q, (int)now[q]);
			}
	}
}

/* The first distance of the arguments that a pointer can reach, or that a structure has. */
static int reach;

static void look(struct ins *i, int only)
{
	int t = i->t;

	if (i->mk == 's') {
		if (only || i->mo || t != sl[i->mb].t || (i->fl & VOLATILE))
			sl[i->mb].fl |= MEMORY;
	} else if (i->mk == 'p' && (only || (i->fl & VOLATILE)) && i->mo < reach)
		reach = i->mo;
}

void promoteall(void)
{
	int n, k, m, off, t;

	if (flag == 0) {
		flag = (u8 *)table(maxbl, 1);
	}
	memset((char *)rep, 0, maxin * 2);
	reach = 32767;
	for (n = 1; n < nin; n++) {
		if (in[n].op == CALL && (strcmp(syms[in[n].ms], "setjmp") == 0 || strcmp(syms[in[n].ms], "_setjmp") == 0))
			return;		/* longjmp does not know what is in the registers */
		if (in[n].mk)
			look(&in[n], in[n].op != LOAD && in[n].op != STORE);
	}
	for (n = 1; n < nsl; n++)
		if (sl[n].size && sl[n].t != 'm' && !(sl[n].fl & MEMORY))
			promote(n, (int)sl[n].t);
	m = nin;
	for (off = 0; off < reach && off < 200; off += 2) {
		/* an argument whose accesses have one type, and nothing else overlaps it */
		t = 0;
		for (n = 1; n < m; n++)
			if ((in[n].op == LOAD || in[n].op == STORE) && in[n].mk == 'p' && rep[n] == 0) {
				k = in[n].mo - off;
				if (k == 0 && (t == 0 || t == (int)in[n].t))
					t = in[n].t;
				else if (k > -8 && k < 8 && k + bytes((int)in[n].t) > 0 && (k <= 0 || k < 8))
					if (k == 0 || k < 0 && k + bytes((int)in[n].t) > 0) {
						t = -1;
						break;
					}
			}
		if (t <= 0)
			continue;
		for (n = 1; n < m; n++)
			if ((in[n].op == LOAD || in[n].op == STORE) && in[n].mk == 'p' && in[n].mo > off && in[n].mo < off + bytes(t))
				t = -1;
		if (t > 0)
			promote(-off - 1, t);
	}
	replace();
}

/* ---- Back to lines ---- */

/*
 * The PHIs of the block s get copies at the end of each block before it. All copies of one place happen at once: one whose
 * goal another copy still reads comes later, and a circle needs a value of its own.
 */
#define MAXCOPY 100
static void copies(int b, int at, int s)	/* for the way from b to s, at the end of the block `at` */
{
	static int from[MAXCOPY], to[MAXCOPY];
	int n = 0, i, k, m;

	for (i = bl[s].first; i && in[i].op == PHI; i = in[i].next)
		for (k = 0; k < in[i].mo; k++)
			if (pool[in[i].x + 2 * k] == b) {
				m = pool[in[i].x + 2 * k + 1];
				if (m == i || in[m].op == UNDEF)
					continue;
				if (n >= MAXCOPY)
					giveup();
				from[n] = m;
				to[n++] = i;
			}
	while (n) {
		for (i = 0; i < n; i++) {
			for (k = 0; k < n; k++)
				if (k != i && from[k] == to[i])
					break;
			if (k == n)
				break;
		}
		if (i == n) {
			/* a circle: the value of the first goal moves away */
			m = newins(MV, (int)in[to[0]].t);
			in[m].a = to[0];
			in[m].d = m;
			append(at, m);
			for (k = 0; k < n; k++)
				if (from[k] == to[0])
					from[k] = m;
			continue;
		}
		m = newins(MV, (int)in[to[i]].t);
		in[m].a = from[i];
		in[m].d = to[i];
		append(at, m);
		n--;
		from[i] = from[n];
		to[i] = to[n];
	}
}

void leavessa(void)
{
	int i, b, n, s, k, m, j;

	for (i = 1; i < nin; i++)
		in[i].d = i;
	for (i = 1; i <= nrpo; i++) {
		b = rpo[i];
		k = nsucc(b);
		for (n = 0; n < k; n++) {
			s = succ(b, n);
			if (in[bl[s].first].op != PHI)
				continue;
			if (k == 1) {
				copies(b, b, s);
				continue;
			}
			/* the copies are only for this way: they need a block */
			m = newblk();
			bl[m].next = bl[b].next;
			bl[b].next = m;
			setsucc(b, n, m);
			j = newins(JP, 0);
			in[j].x = s;
			in[j].blk = m;
			bl[m].first = bl[m].last = j;
			copies(b, m, s);
		}
	}
}
