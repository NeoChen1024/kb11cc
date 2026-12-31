/* What the optimizer and the code generator know about the flow graph and the memory. */
#include "ir.h"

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

/* If a loop starts at the block h: at[b] is 1 for each block b of it, and 0 for the others. */
int loopbody(int h)
{
	int k, b, q, n = 0;

	for (k = 0; k < (int)bl[h].npred; k++) {
		q = preds[bl[h].pred + k];
		if (q == h || dominates(h, q))
			break;
	}
	if (k == (int)bl[h].npred)
		return 0;
	for (b = 1; b < nbl; b++)
		at[b] = 0;
	at[h] = 1;
	for (k = 0; k < (int)bl[h].npred; k++) {
		q = preds[bl[h].pred + k];
		if (q == h)
			n = -1;
		else if (dominates(h, q)) {
			at[q] = 1;
			stack[n < 0 ? 0 : n] = q;
			n = n < 0 ? 1 : n + 1;
		}
	}
	if (n <= 0)
		return n;	/* -1: only this block */
	while (n) {
		b = stack[--n];
		for (k = 0; k < (int)bl[b].npred; k++) {
			q = preds[bl[b].pred + k];
			if (!at[q]) {
				at[q] = 1;
				stack[n++] = q;
			}
		}
	}
	return 1;
}

/* bl[].depth: the number of loops around each block. */
void loopdepth(void)
{
	int i, k;

	for (i = 1; i <= nrpo; i++)
		bl[rpo[i]].depth = 0;
	for (i = 1; i <= nrpo; i++)
		if (loopbody((int)rpo[i]))
			for (k = 1; k <= nrpo; k++)
				bl[rpo[k]].depth += at[rpo[k]];
}

/* ---- Memory ---- */

int argtaken;			/* a pointer can have the address of an argument */

/* Which slots and arguments a pointer can reach; uses[] has the number of uses of each LA. */
void taken(u8 *uses)
{
	int n;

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

int length(struct ins *i)
{
	return i->op == COPY || i->op == CLEAR ? (u16)i->x : (u16)bytes((int)i->t);
}

/* If a store, copy or clear can change the memory of the load j, or both can be the same place. */
int mayalias(struct ins *i, struct ins *j)
{
	int hidden;

	if (i->mk == j->mk && i->mb == j->mb && i->ms == j->ms)
		return (i32)i->mo < (i32)j->mo + length(j) && (i32)j->mo < (i32)i->mo + length(i);
	if (i->mk == 's' && j->mk == 's' || i->mk == 'g' && j->mk == 'g')
		return i->mk == 'g' && i->ms == j->ms;
	if (i->ms && j->ms)
		return i->ms == j->ms;
	if (i->mk == 'v' && j->mk == 'v')
		return 1;
	if (j->mk == 'v') {
		struct ins *k = i;

		i = j;
		j = k;
	}
	if (i->mk != 'v')
		return 0;
	/* a pointer, and an object with a name */
	hidden = j->mk == 's' ? !(sl[j->mb].fl & TAKEN) : j->mk == 'p' ? !argtaken : 0;
	return !hidden && !(i->ms && j->mk != 'g');
}
