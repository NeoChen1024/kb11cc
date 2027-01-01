/* Variables of the function become values: each value has one definition, and PHI joins them. And back again. */
#include "k2.h"

/* ---- PHI ---- */

/* The arguments of a PHI are pairs in pool: a block and a value. x is their place, mo their number. */
int newphi(register int b, int t, int n)
{
	register int i = newins(PHI, t);

	in[i].x = poolget(2 * n);
	in[i].mo = 0;
	if (bl[b].first)
		before((int)bl[b].first, i);
	in[i].blk = b;
	return i;
}

void phiarg(register int i, int from, int v)
{
	pool[in[i].x + 2 * in[i].mo] = from;
	pool[in[i].x + 2 * in[i].mo + 1] = v;
	in[i].mo++;
}

/* ---- Slots to values ---- */

/* rep[v] is the value that replaces v, or 0. */
u16 *rep;

int find(register int v)
{
	while (rep[v])
		v = rep[v];
	return v;
}

/* All operands get their final values. */
void replace(void)
{
	register int n, k;
	register struct ins *i;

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

/*
 * The accesses of each variable and argument are in a list, in the order of rpo[] and of the text: list[n] is the next one
 * after the instruction n.
 */
static u16 *list, *slotlist, *slotend;
#define ARGS 200			/* the last byte of an argument that can become a value */
static u16 arglist[ARGS / 2], argend[ARGS / 2];

static void lists(void)
{
	register int k;
	int i;
	register u16 *start;
	u16 *end;
	register struct ins *x;

	list = (u16 *)work_(nin, 2);
	slotlist = (u16 *)zeros(2 * nsl, 2);
	slotend = slotlist + nsl;
	memset((char *)arglist, 0, sizeof(arglist));
	for (i = 1; i <= nrpo; i++)
		for (k = bl[rpo[i]].first; k; k = in[k].next) {
			x = &in[k];
			if (x->op != LOAD && x->op != STORE)
				continue;
			if (x->mk == 's') {
				start = &slotlist[x->mb];
				end = &slotend[x->mb];
			} else if (x->mk == 'p' && x->mo >= 0 && x->mo < ARGS && !(x->mo & 1)) {
				start = &arglist[x->mo / 2];
				end = &argend[x->mo / 2];
			} else
				continue;
			if (*start)
				list[*end] = k;
			else
				*start = k;
			*end = k;
			list[k] = 0;
		}
}

static int undefined(int t)
{
	register int i = newins(UNDEF, t);

	before((int)bl[1].first, i);
	return i;
}

static int memory(int t)		/* the class of a value for a type in the memory */
{
	return t == 'b' || t == 'u' || t == 'w' ? 'w' : t == 'l' ? 'l' : 'd';
}

/* The access k of a variable of the type t that has the value v goes away. The result is the value after it. */
static int accessed(int k, register int t, register int v)
{
	register struct ins *x = &in[k];

	if (x->op == STORE && x->k == 0 && (t == 'b' || t == 'u' || t == 'f')) {
		/* the store of a small type is a conversion */
		x->op = CV;
		x->k = t == 'b' ? BW : t == 'u' ? CW_ : DF;
		x->t = 0;
		x->mk = 0;
		x->mb = x->mo = 0;
		return k;
	}
	if (x->op == STORE)
		v = x->a;
	else {
		if (v == 0)
			v = undefined(memory(t));
		rep[k] = v;
	}
	drop(k);
	return v;
}

/* If each block writes the variable before it reads it, no block needs a value of another one. */
static int local(int start, int t)
{
	register int k, b = 0, v = 0;
	int next;

	for (k = start; k; k = list[k])
		if ((int)in[k].blk != b) {
			b = in[k].blk;
			if (in[k].op != STORE)
				return 0;
		}
	b = 0;
	for (k = start; k; k = next) {
		next = list[k];
		if ((int)in[k].blk != b) {
			b = in[k].blk;
			v = 0;
		}
		v = accessed(k, t, v);
	}
	return 1;
}

/* flag[]: the blocks at whose start a variable is alive. work[] is a stack of blocks. */
static void livestarts(int start)
{
	register int k, b, n = 0;
	int i, q;

	for (i = 1; i <= nrpo; i++) {
		b = rpo[i];
		flag[b] = 0;
		now[b] = 0;
	}
	for (k = start; k; k = list[k]) {
		b = in[k].blk;
		if (in[k].op == STORE)
			flag[b] |= DEF;
		else if (!(flag[b] & (DEF | UP))) {
			flag[b] |= UP | LIVE;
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
}

/* flag[]: a PHI at each join behind a definition. The result is their number; args gets the places that they need. */
static int joins(int *args)
{
	register int i, b, n = 0;
	int k, q, w, phis = 0;

	*args = 0;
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
			*args += 2 * bl[b].npred;
			if (!(flag[b] & DEF))
				work[n++] = b;
		}
	}
	return phis;
}

/* The variable s (> 0), or the argument at the distance -s - 1. */
static void promote(int s, int t)
{
	register int i, b, start = s > 0 ? slotlist[s] : arglist[(-s - 1) / 2];
	int k, q, v, w, c = memory(t), first = 0, phis = 0, args = 0;
	struct blk *p;

	if (local(start, t))
		return;		/* a piece: the same is true in the others */
	livestarts(start);
	phis = joins(&args);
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
		for (; start && (int)in[start].blk == b; start = w) {
			w = list[start];
			v = accessed(start, t, v);
		}
		now[b] = v;
	}
	for (i = 1; i <= nrpo; i++) {
		b = rpo[i];
		p = &bl[b];
		if (flag[b] & JOIN)
			for (k = 0; k < (int)p->npred; k++) {
				q = preds[p->pred + k];
				if (now[q] == 0)
					now[q] = undefined(c);
				phiarg((int)p->first, q, (int)now[q]);
			}
	}
}

/* The first distance of the arguments that a pointer can reach, or that a structure has. */
static int reach;

static void look(register struct ins *i, int only)
{
	register int t = i->t;

	if (i->mk == 's') {
		if (only || i->mo || t != sl[i->mb].t || (i->fl & VOLATILE))
			sl[i->mb].fl |= MEMORY;
	} else if (i->mk == 'p' && (only || (i->fl & VOLATILE)) && i->mo < reach)
		reach = i->mo;
}

/* The arguments: all accesses of one must have the same type, and nothing else can overlap it. */
static void arguments(void)
{
	static char types[ARGS + 8], sizes[ARGS + 8];	/* of the accesses at each byte; the type is 1 if there are different ones */
	register int n, off, k;
	int t, size;

	memset(types, 0, sizeof(types));
	memset(sizes, 0, sizeof(sizes));
	for (n = 1; n < nin; n++)
		if ((in[n].op == LOAD || in[n].op == STORE) && in[n].mk == 'p' && in[n].mo >= 0 && in[n].mo < ARGS + 8) {
			off = in[n].mo;
			t = in[n].t;
			types[off] = types[off] && types[off] != t ? 1 : t;
			if (sizes[off] < bytes(t))
				sizes[off] = bytes(t);
		}
	for (off = 0; off < reach && off < ARGS; off += 2) {
		t = types[off];
		if (t <= 1)
			continue;
		size = bytes(t);
		for (k = 1; k < size && types[off + k] == 0; k++)
			;
		if (k < size)
			continue;
		for (k = 1; k < 8 && k <= off && sizes[off - k] <= k; k++)
			;
		if (k == 8 || k > off)
			promote(-off - 1, t);
	}
}

void incoming(void)
{
	register int n;
	register unsigned mark = workmark();

	if (flag == 0)
		flag = (u8 *)table(maxbl, 1);
	lists();
	for (n = 1; n < nsl; n++)
		if (slotlist[n]) {
			livestarts((int)slotlist[n]);
			if (flag[1] & LIVE)
				info[sl[n].size].fl |= ENTERS;
		}
	workfree(mark);
}

void promoteall(void)
{
	int n;
	unsigned mark = workmark();
	struct ins *i;
	struct slot *s;

	if (flag == 0)
		flag = (u8 *)table(maxbl, 1);
	reach = 32767;
	for (n = 1; n < nin; n++) {
		i = &in[n];
		if (i->op == CALL && (strcmp(syms[i->ms], "setjmp") == 0 || strcmp(syms[i->ms], "_setjmp") == 0))
			return;		/* longjmp does not know what is in the registers */
		if (i->mk)
			look(i, i->op != LOAD && i->op != STORE);
	}
	lists();
	for (n = 1; n < nsl; n++)
		if (slotlist[n] && (s = &sl[n])->size && s->t != 'm' && !(s->fl & MEMORY))
			promote(n, (int)s->t);
	if (!piece)
		arguments();	/* they are in the memory at the start of each piece */
	workfree(mark);
	replace();
}

/* ---- Back to lines ---- */

/*
 * The PHIs of the block s get copies at the end of each block before it. All copies of one place happen at once: one whose
 * goal another copy still reads comes later, and a circle needs a value of its own.
 */
#define MAXCOPY 200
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
	register int i, b, m;
	int n, s, k, j;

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
