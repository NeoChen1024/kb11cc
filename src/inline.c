/* Copies of code from before the variables become values: a block for a way on which its branch is known. */
#include "k2.h"

/* The constant that the block b leaves in the slot s: 1 if it is known. */
static int leaves(int b, int s, int *c)
{
	register int n;
	register struct ins *i, *x;

	for (n = bl[b].last; n; n = i->prev) {
		i = &in[n];
		if (i->op == STORE && i->mk == 's' && (int)i->mb == s) {
			x = &in[i->a];
			*c = x->mo;
			return x->op == CW && i->t == sl[s].t && i->mo == 0;
		}
	}
	return 0;
}

static int decided(int k, int a, int c)		/* the result of a comparison, or -1 */
{
	switch (k) {
	case EQ: return a == c;
	case NE: return a != c;
	case LT: return a < c;
	case LE: return a <= c;
	case GT: return a > c;
	case GE: return a >= c;
	}
	return -1;
}

/*
 * The block b is small and ends with a branch on a variable, and the block q before it leaves a constant in this variable:
 * then q gets a copy of b that jumps to the right place.
 */
static void copyblock(int b, int q, int to)
{
	register int n;
	int k, m, new_ = newblk();
	register struct ins *i;
	register struct blk *p = &bl[new_];
	u16 *o;

	p->next = bl[q].next;
	bl[q].next = new_;
	for (n = bl[b].first; n; n = in[n].next) {
		k = newins(JP, 0);
		i = &in[k];
		if (n == (int)bl[b].last)
			i->x = to;
		else {
			*i = in[n];
			rep[n] = k;
			for (m = 0; m < 3; m++) {
				o = m == 0 ? &i->a : m == 1 ? &i->b : &i->mb;
				if (*o && (m < 2 || i->mk == 'v') && in[*o].blk == (u16)b)
					*o = rep[*o];
			}
		}
		i->blk = new_;
		i->prev = p->last;
		i->next = 0;
		if (p->last)
			in[p->last].next = k;
		else
			p->first = k;
		p->last = k;
	}
	setsucc(q, 0, new_);
}

void threads(void)
{
	int b, q, n, k, s, c, size, old = nbl, made = 0;
	register struct ins *i, *x, *u;

	for (n = 1; n < nin; n++) {
		u = &in[n];
		if (u->mk == 's' && (u->op != LOAD && u->op != STORE || u->fl & VOLATILE))
			sl[u->mb].fl |= MEMORY;
	}
	for (b = 2; b < old; b++) {
		i = &in[bl[b].last];
		if (i->op != BR || i->t != 'w' || in[i->b].op != CW || i->k > GE)
			continue;
		x = &in[i->a];
		if (x->op == CV && x->k <= CW_)
			x = &in[x->a];
		if (x->op != LOAD || x->mk != 's' || x->blk != (u16)b || sl[x->mb].fl & MEMORY || x->t != sl[x->mb].t || x->t == 'l')
			continue;
		s = x->mb;
		size = 0;
		for (n = bl[b].first; n; n = u->next) {
			u = &in[n];
			size++;
			if (u->op == STORE && u->mk == 's' && (int)u->mb == s || u->op == PUSH || u->op == PUSHM ||
			    u->op == CALL && syms[u->ms][0] == '"')
				size = 100;
		}
		if (size > 14)
			continue;
		/* its values must have no use in another block */
		for (n = 1; n < nin; n++) {
			u = &in[n];
			if (u->op != NOP && u->blk != (u16)b && (u->a && in[u->a].blk == (u16)b || u->b && in[u->b].blk == (u16)b ||
			    u->mk == 'v' && in[u->mb].blk == (u16)b))
				break;
		}
		if (n < nin)
			continue;
		for (q = 1; q < old; q++) {
			if (q == b || bl[q].last == 0)
				continue;
			u = &in[bl[q].last];
			if (u->op != JP || u->x != b || !leaves(q, s, &c))
				continue;
			x = &in[i->a];
			if (x->op == CV)
				c = x->k == BW ? (c & 0377 ^ 0200) - 0200 : c & 0377;
			k = decided((int)i->k, c, in[i->b].mo);
			if (k < 0 || !room(size + 100) || nbl + 40 >= maxbl || made++ > 20)
				continue;
			copyblock(b, q, k ? i->x : i->mo);
		}
	}
	for (n = nshared; n < nsl; n++)
		sl[n].fl = 0;
	if (made)
		memset((char *)rep, 0, nin * 2);
}
