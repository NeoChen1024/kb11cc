/* From the items of a function to instructions. The optimizer reads the items of a small function in the place of its call. */
#include <setjmp.h>
#include "ir.h"
#include "read.h"

extern jmp_buf start;		/* ir.c */

struct expand *expand;		/* only the optimizer has it */
int small_;
int spent;
#define NAME 80
#define MAXLABEL (300 * big)
#define MAXVARS 256
#define MAXVALUE (900 * big)	/* the numbers of the front end; not all of them have an instruction */
int inlining;			/* the optimizer: values get the numbers of their instructions, and small functions replace calls */

struct context *cur;

static void readaddr(struct ins *i)
{
	int c = *ip++, n;
	char *s;

	i->mk = "spgv"[c & 3];
	if ((c & 3) == X_G) {
		s = name_();
		i->ms = sym(s, (int)strlen(s));
	} else {
		n = c < 0360 ? c >> 4 : num();
		if ((c & 3) == X_P)
			i->mo = n;
		else
			i->mb = n;
	}
	if (c & X_OFFSET)
		i->mo += num();
	if (c & X_INDEX) {
		i->mk = 'v';
		i->mb = num();
	}
}

/* ---- Pieces ---- */

int inreg[NREG];
int places, cut, argalways, waiting, items, vbase, naming;
u8 *lab;
struct slotinfo *info;
static int outs;		/* the blocks that leave the piece, at the end of the text */

static int leaving(int place)	/* a new one of them */
{
	int b = newblk(), n = newins(JX, 0);

	in[n].x = place;
	addlast(b, n);
	bl[b].next = outs;
	outs = b;
	return b;
}

/* Block 1 gets the switch for `count` entries. The result is the place of the first one in pool[]. */
static int dispatch(int count, int first)
{
	int n = newins(SW, 0);

	in[n].mo = poolget(2 * count + 1);
	in[n].x = first;
	pool[in[n].mo] = count;
	addlast(1, n);
	return in[n].mo + 1;
}

static int labelblock(int l)
{
	if (l >= (piece && inlining ? places : MAXLABEL))
		giveup();
	if (cur->labels[l] == 0)
		cur->labels[l] = piece && inlining && cur->body == 0 && (lab[l] & ~ENTRY) != piece ? leaving(l) : newblk();
	if (l > cur->nlabels)
		cur->nlabels = l;
	return cur->labels[l];
}

static void jumpto(int b, int to)
{
	int n = newins(JP, 0);

	in[n].x = to;
	addlast(b, n);
}

/*
 * A variable that is in a register in all pieces is a normal variable in each one. It gets its value from the register at
 * each entry, and gives it back at each place that leaves the piece, if the piece changes it.
 */
static int changed;		/* bits for the variables of inreg[] that the piece changes */

static void access_(int b, int op, int t, int kind, int s, int o, int v)
{
	int n = newins(op, t);

	in[n].mk = kind;
	in[n].mb = s;
	in[n].mo = o;
	in[n].a = v;
	if (op == STORE)
		in[n].k = 1;		/* the value has the type already */
	if (bl[b].last)
		append(b, n);
	else
		addlast(b, n);
}

static int fromregisters(int to, int start)
{
	int b = newblk(), k, v, t, s;

	jumpto(b, to);
	for (k = 0; k < NREG; k++)
		if ((v = inreg[k]) != 0 && (s = cur->slots[v]) != 0) {
			t = info[v].t;
			if (start && v >= ARGINFO)
				access_(b, LOAD, t, 'p', 0, 2 * (v - ARGINFO), 0);
			else
				access_(b, LOAD, 'w', 's', (int)info[v].map, 0, 0);
			access_(b, STORE, t, 's', s, 0, nin - 1);
		}
	bl[b].next = bl[1].next;
	bl[1].next = b;
	return b;
}

static void toregisters(void)
{
	int b, k, v;

	for (b = outs; b; b = bl[b].next)
		for (k = 0; k < NREG; k++)
			if (changed >> k & 1) {
				v = inreg[k];
				access_(b, LOAD, (int)info[v].t, 's', (int)cur->slots[v], 0, 0);
				access_(b, STORE, 'w', 's', (int)info[v].map, 0, nin - 1);
			}
}

/* The optimizer: all labels of the piece to which another one jumps. `first` is the block at its start. */
static void enterlabels(int first)
{
	int l, n = 0, k, any = 0;

	for (k = 0; k < NREG; k++)
		any |= inreg[k] && cur->slots[inreg[k]];
	for (l = 1; l < places; l++)
		n += lab[l] == (piece | ENTRY) && cur->labels[l];
	/* the first block of the text is that of the first entry */
	k = dispatch(n, 0);
	for (l = 1; l < places; l++)
		if (lab[l] == (piece | ENTRY) && cur->labels[l]) {
			pool[k++] = l;
			pool[k++] = any ? fromregisters(cur->labels[l], 0) : cur->labels[l];
		}
	in[bl[1].last].x = any ? fromregisters(first, piece == 1) : first;
}

/* The code generator: the entries of a piece. */
static void entries(void)
{
	int k = dispatch(waiting, 0);

	for (; waiting; waiting--) {
		next();
		pool[k++] = num();
		pool[k++] = labelblock(num());
	}
	in[bl[1].last].x = pool[in[bl[1].last].mo + 2];
}

/* The instruction with this code. The result is its number. */
static int readins(int c)
{
	int n, k, j, t;
	struct ins *i;
	char *s;

	if (c < X_PLAIN) {
		t = XTYPES[c & 7];
		c >>= 3;
		switch (c) {
		case X_LOAD: case X_LOADV: case X_STORE: case X_STOREV:
			n = newins(c == X_LOAD || c == X_LOADV ? LOAD : STORE, t);
			i = &in[n];
			if (c >= X_LOADV)
				i->fl = VOLATILE;
			if (i->op == LOAD)
				i->d = num();
			readaddr(i);
			if (i->op == STORE)
				i->a = num();
			return n;
		case X_NEG: case X_COM: case X_MV:
			n = newins(c == X_MV ? MV : c - X_ADD + ADD, t);
			in[n].d = num();
			in[n].a = num();
			return n;
		case X_PUSH: case X_RET:
			n = newins(c == X_PUSH ? PUSH : RET, t);
			in[n].a = num();
			return n;
		case X_CALL: case X_CALLI:
			n = newins(c == X_CALL ? CALL : CALLI, t);
			i = &in[n];
			i->d = num();
			if (c == X_CALL) {
				s = name_();
				i->ms = sym(s, (int)strlen(s));
			} else
				i->a = num();
			i->x = num();
			return n;
		case X_BR:
			n = newins(BR, t);
			in[n].k = *ip++;
			in[n].a = num();
			in[n].b = num();
			k = labelblock(num());
			in[n].x = k;
			k = labelblock(num());
			in[n].mo = k;
			return n;
		}
		if (c == X_SUB && t == 'u')
			n = newins(HSB, 'w');
		else
			n = newins(c == X_WMUL ? WMUL : c - X_ADD + ADD, t);
		i = &in[n];
		i->d = num();
		i->a = num();
		i->b = num();
		return n;
	}
	switch (c) {
	case X_CW:
		n = newins(CW, 0);
		in[n].d = num();
		in[n].mo = num();
		return n;
	case X_CL:
		n = newins(CL, 0);
		in[n].d = num();
		in[n].x = num();
		in[n].mo = num();
		return n;
	case X_CD:
		n = newins(CD, 0);
		in[n].d = num();
		in[n].x = j = newdcon();
		for (k = 0; k < 4; k++, ip += 2)
			dcon[j][k] = ip[0] | ip[1] << 8;
		return n;
	case X_LA:
		n = newins(LA, 0);
		in[n].d = num();
		readaddr(&in[n]);
		return n;
	case X_COPY:		/* the second address is a value of its own */
		n = newins(COPY, 0);
		readaddr(&in[n]);
		k = newins(LA, 'w');
		readaddr(&in[k]);
		in[n].a = k;	/* see readfunction() */
		in[n].x = num();
		return n;
	case X_CLEAR: case X_PUSHM: case X_RETM:
		n = newins(c == X_CLEAR ? CLEAR : c == X_PUSHM ? PUSHM : RETM, 0);
		readaddr(&in[n]);
		in[n].x = num();
		return n;
	case X_CV:
		n = newins(CV, 0);
		in[n].k = *ip++;
		in[n].d = num();
		in[n].a = num();
		return n;
	case X_JP:
		n = newins(JP, 0);
		k = labelblock(num());
		in[n].x = k;
		return n;
	case X_JX:
		n = newins(JX, 0);
		in[n].x = num();
		return n;
	case X_SW:
		n = newins(SW, 0);
		in[n].a = num();
		k = labelblock(num());
		in[n].x = k;
		k = num();
		in[n].mo = t = poolget(2 * k + 1);
		pool[t++] = k;
		for (; k; k--) {
			next();
			items++;
			pool[t++] = num();
			j = labelblock(num());
			pool[t++] = j;
		}
		return n;
	}
	fatal("an unknown item");
	return 0;
}

struct context *newcontext(int nvalues, int nslots, int nlabels)
{
	struct context *c = (struct context *)alloc((int)sizeof(struct context));
	char *q;
	int n;

	c->up = cur;
	n = (nlabels + 1) * 2 + (nslots + 1) * (int)sizeof(small);
	q = cur ? alloc(n) : zeros(n, 1);
	c->labels = (i16 *)q;
	c->slots = (small *)(q + (nlabels + 1) * 2);
	if (inlining) {
		n = (nvalues + 1) * 2;
		c->values = (u16 *)(cur ? alloc(n) : work_(n, 1));
		c->values[0] = 0;
	}
	return c;
}

/* ---- A function ---- */

static u16 *valueof(u16 *v)
{
	if (*v)
		*v = cur->values[*v];
	return v;
}

static void slotof(struct ins *i)
{
	int n;

	if (i->mk != 's')
		return;
	if (inlining) {
		if ((int)i->mb >= MAXVARS)
			giveup();
		if (cur->slots[i->mb] == 0) {
			if (piece && cur->body == 0 && info[i->mb].map && !(info[i->mb].fl & INREG))
				cur->slots[i->mb] = info[i->mb].map;
			else {
				cur->slots[i->mb] = n = newslot();
				if (piece && cur->body == 0) {
					sl[n].size = naming ? (int)i->mb : info[i->mb].fl & INREG ? 2 : info[i->mb].size;
					sl[n].t = info[i->mb].t;
				}
			}
		}
		if ((int)i->mb > cur->nslots)
			cur->nslots = i->mb;
		i->mb = cur->slots[i->mb];
	} else
		while (nsl <= (int)i->mb)
			newslot();
}

/* The numbers of the values of a piece start at 1. */
static void rebase(int n)
{
	struct ins *i = &in[n];

	if (i->d)
		i->d -= vbase;
	if (i->a && i->op != COPY)
		i->a -= vbase;
	if (i->b)
		i->b -= vbase;
	if (i->mk == 'v')
		i->mb -= vbase;
}

static int callvalue[5], ncalls;	/* the value of each call that is a function in its place */

void readfunction(char *name)
{
	int c, n, k, d, b, ended = 0;
	unsigned mark;
	u8 *from;

	tables();
	source = 0;
	ncalls = 0;
	cur = 0;
	mark = workmark();
	cur = newcontext(MAXVALUE, MAXVARS - 1, piece && inlining ? places : MAXLABEL);
	small_ = spent = 0;
	if (expand)
		(*expand->open)();
	b = newblk();
	if (piece) {
		small_ = outs = changed = 0;
		if (inlining) {
			b = bl[1].next = newblk();
			for (n = 0; piece == 1 && n < NREG; n++)
				if (inreg[n] >= ARGINFO) {
					/* the first piece brings the argument to its register */
					struct ins i;

					i.mk = 's';
					i.mb = inreg[n];
					slotof(&i);
					changed |= 1 << n;
				}
		} else {
			entries();
			ended = 1;
		}
	}
	for (;;) {
		c = next();
		from = ip - 1;
		if (cur->body == 0)
			items++;
		if (c == X_BETWEEN) {
			skip(c);
			if (piece && items == cut)
				break;
			continue;
		}
		if (c == X_END) {
			if (cur->body == 0)
				break;
			/* back behind the call */
			if (!ended)
				jumpto(b, cur->end);
			n = cur->end;
			k = cur->result;
			d = cur->t;
			bl[b].next = n;
			b = n;
			ended = 0;
			ip = cur->rest;
			cur = cur->up;
			source = cur->body != 0;
			if (k) {
				n = newins(LOAD, d);
				in[n].mk = 's';
				in[n].mb = k;
				addlast(b, n);
				cur->values[callvalue[--ncalls]] = n;
			} else
				ncalls--;
			continue;
		}
		if (c == X_SLOT) {
			struct ins i;

			i.mb = num();
			k = num();
			c = *ip++;
			if (piece && inlining && cur->body == 0)
				continue;	/* info[] has it */
			i.mk = 's';
			slotof(&i);
			sl[i.mb].size = k;
			sl[i.mb].t = XTYPES[c & 7];
			if (c & X_ALWAYS)
				sl[i.mb].fl |= ALWAYS | TAKEN;
			if (c >= X_INREG) {
				sl[i.mb].fl |= INREG;
				sl[i.mb].size = c / X_INREG;
			}
			if (small_ && cur->body == 0)
				(*expand->keep)(from, 0, name);
			continue;
		}
		if (c == X_PIECE) {
			/* a piece for the code generator, or the end of one */
			waiting = num();
			argalways = num();
			if (piece)
				break;
			piece = 1;
			nshared = nsl;
			entries();
			ended = 1;
			continue;
		}
		if (c == X_LABEL) {
			n = labelblock(num());
			if (small_ && cur->body == 0)
				(*expand->keep)(from, 0, name);
			if (!ended)
				jumpto(b, n);
			bl[b].next = n;
			b = n;
			ended = 0;
			continue;
		}
		if (ended) {	/* no way leads to this item */
			skip(c);
			continue;
		}
		if (c == X_ASM) {
			/* a call of a function without arguments, whose name is '"' and the text */
			char *s = name_();

			small_ = 0;
			n = newins(CALL, 'v');
			in[n].ms = sym(s, (int)strlen(s));
			addlast(b, n);
			continue;
		}
		if (nin >= maxread)
			longjmp(start, spent ? 1 : 2);	/* 2: without other functions in it too */
		n = readins(c);
		if (small_ && cur->body == 0)
			(*expand->keep)(from, n, name);
		if (piece && inlining && cur->body == 0) {
			rebase(n);
			if (in[n].op == COPY)
				rebase((int)in[n].a);
			if (in[n].mk == 'p' && (in[n].op == LOAD || in[n].op == STORE) && in[n].mo < 2 * ARGWORDS && info[ARGINFO + in[n].mo / 2].fl & INREG) {
				in[n].mk = 's';
				in[n].mb = ARGINFO + in[n].mo / 2;
				in[n].mo = 0;
			}
			if (in[n].op == STORE && in[n].mk == 's' && info[in[n].mb].fl & INREG)
				changed |= 1 << (inreg[1] == (int)in[n].mb);
		}
		slotof(&in[n]);
		if (in[n].op == COPY) {
			k = in[n].a;
			slotof(&in[k]);
			if (inlining && in[k].mk == 'v')
				valueof(&in[k].mb);
			addlast(b, k);
		}
		d = isvalue(n) ? in[n].d : 0;
		if (d > nval && cur->body == 0)
			nval = d;
		if (!inlining) {
			addlast(b, n);
			if (in[n].op >= BR)
				ended = 1;
			continue;
		}
		if (d >= MAXVALUE)
			giveup();
		if (d > cur->nvalues)
			cur->nvalues = d;
		if (in[n].op != COPY)
			valueof(&in[n].a);
		valueof(&in[n].b);
		if (in[n].mk == 'v')
			valueof(&in[n].mb);
		if (cur->body && in[n].op == RET) {
			if (in[n].t != 'v' && cur->result) {
				in[n].op = STORE;
				in[n].mk = 's';
				in[n].mb = cur->result;
				addlast(b, n);
			}
			jumpto(b, cur->end);
			ended = 1;
			continue;
		}
		addlast(b, n);
		if (cur->body && in[n].mk == 'p')
			n = (*expand->argument)(b, n);
		if (d)
			cur->values[d] = n;
		if (in[n].op >= BR)
			ended = 1;
		if (in[n].op == CALL && ncalls < 5) {
			callvalue[ncalls] = d;
			if ((*expand->enter)(n, b))
				ncalls++;
		}
	}
	if (piece && inlining) {
		if (!ended)
			jumpto(b, leaving(places + piece + 1));
		bl[b].next = outs;
		toregisters();
		enterlabels(2);
	} else if (small_)
		(*expand->close)(name);
	cur = 0;
	workfree(mark);
	/* a length of 0 is the complete variable: its slot can come later */
	for (n = 1; n < nin; n++)
		if (in[n].op == CLEAR && in[n].x == 0)
			in[n].x = sl[in[n].mb].size;
}

/* ---- The file ---- */

static void copyitem(int c)
{
	u8 *from = ip - 1;

	skip(c);
	fwrite((char *)from, 1, ip - from, stdout);
}

static void copyfunction(void)
{
	int c;

	do {
		c = next();
		if (c == X_EOF)
			fatal("a function without an end");
		copyitem(c);
	} while (c != X_END);
}

void filter(void)
{
	static i32 at;
	static char name[NAME];	/* static: longjmp() must not change these */
	static int tried, again;
	static char seen[NAME];		/* the last symbol that other files see: this item comes before the function */
	int c;
	char *s;

	xout = stdout;
	for (at = place(); (c = next()) != X_EOF; at = place()) {
		if (c != X_FUNC) {
			s = (char *)ip;
			copyitem(c);
			if (c == X_SEES)
				strncpy(seen, s, NAME - 1);
			continue;
		}
		strncpy(name, name_(), NAME - 1);
		isglobal = strcmp(name, seen) == 0;
		piece = argalways = 0;
		nshared = 1;
		again = setjmp(start);
		if (again) {
			if (piece)
				exit(3);	/* kb11cc runs the optimizer again, with another option */
			/* too large: once more without the functions in it, and then only a copy */
			source = 0;
			goback(at);
			if (inlining && again == 1 && !tried) {
				tried = 1;
				inlining = 2;
				skip(next());	/* its name */
				readfunction(name);
				function(name);
			} else if (large == 0 || !(*large)(name))
				copyfunction();
			if (inlining)
				inlining = 1;
		} else {
			tried = 0;
			readfunction(name);
			function(name);
		}
		release();
	}
	if (fflush(stdout) != 0 || ferror(stdout))
		fatal("the output is not complete");
}
