/* Copies of code from before the variables become values: a block for a way on which its branch is known. */
#include "k2.h"

/* The constant that the block b leaves in the slot s: 1 if it is known. */
static int leaves(int b, int s, int *c)
{
	int n;

	for (n = bl[b].last; n; n = in[n].prev)
		if (in[n].op == STORE && in[n].mk == 's' && (int)in[n].mb == s) {
			*c = in[in[n].a].mo;
			return in[in[n].a].op == CW && in[n].t == sl[s].t && in[n].mo == 0;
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
	int n, k, m, new_ = newblk();

	bl[new_].next = bl[q].next;
	bl[q].next = new_;
	for (n = bl[b].first; n; n = in[n].next) {
		if (n == (int)bl[b].last) {
			k = newins(JP, 0);
			in[k].x = to;
		} else {
			k = newins(NOP, 0);
			memcpy((char *)&in[k], (char *)&in[n], sizeof(struct ins));
			rep[n] = k;
			for (m = 0; m < 3; m++) {
				u16 *o = m == 0 ? &in[k].a : m == 1 ? &in[k].b : &in[k].mb;

				if (*o && (m < 2 || in[k].mk == 'v') && in[*o].blk == (u16)b)
					*o = rep[*o];
			}
		}
		in[k].blk = new_;
		in[k].prev = bl[new_].last;
		in[k].next = 0;
		if (bl[new_].last)
			in[bl[new_].last].next = k;
		else
			bl[new_].first = k;
		bl[new_].last = k;
	}
	setsucc(q, 0, new_);
}

void threads(void)
{
	int b, q, n, k, s, c, size, old = nbl, made = 0;
	struct ins *i, *x;

	for (n = 1; n < nin; n++)
		if (in[n].op != LOAD && in[n].op != STORE && in[n].mk == 's' || in[n].fl & VOLATILE && in[n].mk == 's')
			sl[in[n].mb].fl |= MEMORY;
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
		for (n = bl[b].first; n; n = in[n].next) {
			size++;
			if (in[n].op == STORE && in[n].mk == 's' && (int)in[n].mb == s || in[n].op == PUSH || in[n].op == PUSHM ||
			    in[n].op == CALL && syms[in[n].ms][0] == '"')
				size = 100;
		}
		if (size > 14)
			continue;
		/* its values must have no use in another block */
		for (n = 1; n < nin; n++)
			if (in[n].op != NOP && in[n].blk != (u16)b && (in[n].a && in[in[n].a].blk == (u16)b || in[n].b && in[in[n].b].blk == (u16)b ||
			    in[n].mk == 'v' && in[in[n].mb].blk == (u16)b))
				break;
		if (n < nin)
			continue;
		for (q = 1; q < old; q++) {
			if (q == b || bl[q].last == 0 || in[bl[q].last].op != JP || in[bl[q].last].x != b || !leaves(q, s, &c))
				continue;
			if (in[in[bl[b].last].a].op == CV)
				c = in[in[bl[b].last].a].k == BW ? (c & 0377 ^ 0200) - 0200 : c & 0377;
			k = decided((int)in[bl[b].last].k, c, in[in[bl[b].last].b].mo);
			if (k < 0 || !room(size + 100) || nbl + 40 >= maxbl || made++ > 20)
				continue;
			copyblock(b, q, k ? in[bl[b].last].x : in[bl[b].last].mo);
		}
	}
	for (n = nshared; n < nsl; n++)
		sl[n].fl = 0;
	if (made)
		memset((char *)rep, 0, nin * 2);
}
