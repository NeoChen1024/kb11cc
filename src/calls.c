/* Functions in the place of their calls: the reader reads the items of a small function again, where another one calls it. */
#include "k2.h"
#include "read.h"

/* A small function, for later calls. */
struct body {
	struct body *next;
	char *name;
	u8 *text;
	int nvalues, nslots, nlabels, t;
	char kinds[ARGS];	/* the class of the argument at each word, or 0 */
	int weight;
	i32 at;			/* ONCE: 1 + its place in the file, if it is not in the output yet */
	int late;		/* its call stays: 1 if the caller can be read again, 2 if the caller is in the output */
};
static struct body *bodies;	/* inlining == 2: not for this function */
static int kept;		/* bytes of all bodies */

/*
 * The size of a function in instructions, about. A small one is never larger than its call. For the others, a caller has a
 * budget, so that it does not grow without a limit.
 */
#define CHEAP 4
#define DEAR 16
#define BUDGET 32
#define MAXTEXT 500
#define MAXKEPT 2500
static u8 *text;		/* the items of the function that the reader reads */
static int ntext, weight;
static char kinds[ARGS];
static int rtype;

void openbody(void)
{
	if (text == 0)
		text = (u8 *)table(MAXTEXT, 1);
	ntext = weight = 0;
	small_ = !noinline && back == 0 && kept < MAXKEPT * big;	/* back: the only call of this function was before */
	memset(kinds, 0, ARGS);
	rtype = 'v';
}

static int weightof(register struct ins *i)
{
	switch (i->op) {
	case JP: case CW: case CL: case CD: case CV: case RET:
		return 0;
	case CALL: case CALLI:
		return 3;
	case LOAD: case STORE:
		return i->mk != 's' && i->mk != 'p';
	case LA: case REM: case CLEAR: case COPY:
		return 1;
	}
	return i->t == 'l' ? 2 : 1;		/* the floating point has one instruction for a double */
}

/* An argument that is only read or written as a whole can be a value. */
static void argumentof(register struct ins *i)
{
	register int o = i->mo, c = i->t == 'l' ? 'l' : i->t == 'd' || i->t == 'f' ? 'd' : 'w';

	if (i->mk != 'p')
		return;
	if (i->op != LOAD && i->op != STORE || i->fl & VOLATILE || o & 1 || o / 2 >= ARGS || kinds[o / 2] && kinds[o / 2] != c)
		small_ = 0;
	else
		kinds[o / 2] = c;
}

/* One more item: a variable, a label, or the instruction n. small_ becomes 0 if the function cannot be in the place of a call. */
void keepitem(u8 *from, int n, char *name)
{
	struct ins *i = &in[n];
	int k = ip - from;

	if (n) {
		weight += weightof(i);
		if (weight > DEAR && !ONCE(name) || i->op == SW || i->op == RETM)
			small_ = 0;
		if (i->op == CALL && (syms[i->ms][0] == '"' || strcmp(syms[i->ms], name) == 0 || strcmp(syms[i->ms], "setjmp") == 0 || strcmp(syms[i->ms], "_setjmp") == 0))
			small_ = 0;
		if (i->op == RET && i->t != 'v') {
			if (rtype != 'v' && rtype != i->t)
				small_ = 0;
			rtype = i->t;
		}
		argumentof(i);
		if (i->op == COPY)
			argumentof(&in[i->a]);
	}
	if (ntext + k + 1 > MAXTEXT)
		small_ = 0;
	if (small_) {
		memcpy((char *)text + ntext, (char *)from, k);
		ntext += k;
	}
}

void closebody(char *name)
{
	register struct body *b;

	text[ntext++] = X_END;
	b = (struct body *)table(1, (int)sizeof(struct body));
	b->name = table((int)strlen(name) + 1, 1);
	strcpy(b->name, name);
	b->text = (u8 *)table(ntext, 1);
	memcpy((char *)b->text, (char *)text, ntext);
	b->nvalues = cur->nvalues;
	b->nslots = cur->nslots;
	b->weight = weight;
	b->nlabels = cur->nlabels;
	b->t = rtype;
	memcpy(b->kinds, kinds, ARGS);
	b->at = b->late = 0;
	b->next = bodies;
	bodies = b;
	kept += ntext;
}

static int kindof(register int t)
{
	return t == 'l' ? 'l' : t == 'd' || t == 'f' ? 'd' : 'w';
}

/* ---- Functions with one call ---- */

/* If the function that the reader has read is not in the output now, but its call gets it. */
int waits(char *name)
{
	hidden = ONCE(name) && small_ && back == 0;
	if (hidden)
		bodies->at = itemat + 1;
	return hidden;
}

i32 refused(void)		/* 1 + the place of such a function whose call stays, or 0 */
{
	struct body *f, *found = 0;
	i32 at_ = 0;

	for (f = bodies; f; f = f->next)
		if (f->late && f->at) {
			f->late = 2;
			found = f;
		}
	if (found) {
		at_ = found->at;
		found->at = 0;
	}
	return at_;
}

void refuse(int late)
{
	register struct body *f;

	for (f = bodies; f; f = f->next)
		if (f->late < 2)
			f->late = late;
}

/* ---- The calls ---- */

static int enter(int n, register struct body *f)
{
	register struct context *c;
	int k, o, deep = 0, s;
	register struct ins *x;
	struct ins *i = &in[n];
	u16 push[ARGS];

	o = ONCE(f->name) ? maxread / 4 - 4 * f->weight : 0;
	if (inlining == 2 || naming || i->t != 'v' && i->t != f->t || i->t == 'm' || nin > maxread / 2 + o || nbl > maxbl / 2)
		return 0;
	for (c = cur; c; c = c->up)
		if (++deep > 4 || c->body == f)
			return 0;
	/* the arguments: the last push has the first one */
	memset((char *)push, 0, sizeof(push));
	o = 0;
	for (k = i->prev; k && o < i->x; k = x->prev) {
		x = &in[k];
		if (x->op == PUSHM || x->op == CALL || x->op == CALLI)
			return 0;
		if (x->op != PUSH)
			continue;
		s = o / 2;
		if (s >= ARGS || f->kinds[s] && f->kinds[s] != kindof((int)x->t))
			return 0;
		push[s] = k;
		o += x->t == 'w' ? 2 : x->t == 'l' ? 4 : 8;
	}
	if (o != i->x)
		return 0;
	for (k = 0; k < ARGS; k++)
		if (f->kinds[k] && push[k] == 0)
			return 0;
	if (f->weight > CHEAP + o / 2 && !ONCE(f->name)) {
		if (tight || spent + f->weight > BUDGET)
			return 0;
		spent += f->weight;
	}
	c = newcontext(f->nvalues, f->nslots, f->nlabels);
	for (k = 0; k < ARGS; k++)
		if (push[k]) {
			s = newslot();
			c->args[k] = s;
			x = &in[push[k]];
			sl[s].t = x->t;
			sl[s].size = bytes((int)x->t);
			x->op = STORE;
			x->mk = 's';
			x->mb = s;
		}
	c->body = f;
	c->rest = ip;
	c->end = newblk();
	c->t = i->t;
	if (c->t != 'v') {
		c->result = newslot();
		sl[c->result].t = c->t;
		sl[c->result].size = bytes(c->t);
	}
	drop(n);
	ip = f->text;
	source = 1;
	cur = c;
	return 1;
}

/* The call n is at the end of its block. If its function is a small one, the next items are those of this function. */
int entercall(int n)
{
	register struct body *f;

	for (f = bodies; f; f = f->next)
		if (strcmp(f->name, syms[in[n].ms]) == 0) {
			if (enter(n, f))
				return 1;
			if (f->late < 2)
				f->late = !naming;
			break;
		}
	return 0;
}

/* An access to an argument of such a function: its slot has the type of the call. */
int argument(int b, int n)
{
	register struct ins *i = &in[n];
	register int t = i->t, k;

	i->mk = 's';
	i->mb = cur->args[i->mo / 2];
	i->mo = 0;
	if (kindof(t) == t)
		return n;
	i->t = kindof(t);
	k = newins(CV, 0);
	in[k].k = t == 'b' ? BW : t == 'u' ? CW_ : DF;
	if (i->op == LOAD) {
		in[k].a = n;
		addlast(b, k);
		return k;
	}
	in[k].a = i->a;
	i->a = k;
	before(n, k);
	return n;
}
