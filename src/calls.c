/* Functions in the place of their calls: the reader reads the items of a small function again, where another one calls it. */
#include "k2.h"
#include "read.h"
#include "tmpmem.h"

/*
 * A small function, for later calls. Its name, its numbers and its items are in `saved`, a table of libtmpmem (docs/tmpmem.md), and
 * the memory has only this.
 */
struct body {
	struct body *next;
	u16 hash;		/* of the name */
	u16 head, items;	/* its `struct head` with the name behind it, and its items: their numbers in `saved` */
	i32 at;			/* ONCE: 1 + its place in the file, if it is not in the output yet */
	char late;		/* its call stays: 1 if the caller can be read again, 2 if the caller is in the output */
	char once;		/* ONCE(name) */
};
struct head {
	int nvalues, nslots, nlabels, t, weight, ntext;
	char kinds[ARGS];	/* the class of the argument at each word, or 0 */
};
static struct body *bodies;	/* inlining == 2: not for this function */
static int kept, nbodies;	/* bytes of the items of all bodies, and their number */
static struct tmstr saved;
#define PAGE 512		/* the items of a function, or its head and name, are one part of a page */
#define FRAMES 2
#define MAXBODY 256		/* the memory for them; a file with more small functions ran out of memory before */
#define DEEP 4			/* functions in the place of a call in another one */
static u8 *copies[DEEP];	/* the items of the functions that the reader reads now, one for each depth */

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
	small_ = !noinline && back == 0 && kept < MAXKEPT * big && nbodies < MAXBODY * big;	/* back: the only call was before */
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

static u16 hashof(register char *s)
{
	register u16 h = 0;

	while (*s)
		h = h * 31 + *s++;
	return h;
}

static int named(struct body *f, char *name, struct head *h);

/* If `saved` has no room, or its file has an error, the function is not small. */
void closebody(char *name)
{
	register struct body *b;
	struct {
		struct head h;
		char name[80];	/* NAME of read.c */
	} r;
	u16 head, items;

	text[ntext++] = X_END;
	if (saved.mem.frames == 0)
		tmstr_init(&saved, table(FRAMES * PAGE, 1), PAGE, FRAMES);
	/* toolarge() reads the function again: its records of before are the last ones in `saved` */
	if (bodies && bodies->hash == hashof(name) && named(bodies, name, &r.h)) {
		kept -= r.h.ntext;
		nbodies--;
		tmstr_back(&saved, bodies->head);
		bodies = bodies->next;
	}
	r.h.nvalues = cur->nvalues;
	r.h.nslots = cur->nslots;
	r.h.nlabels = cur->nlabels;
	r.h.t = rtype;
	r.h.weight = weight;
	r.h.ntext = ntext;
	memcpy(r.h.kinds, kinds, ARGS);
	strcpy(r.name, name);
	head = tmstr_putn(&saved, (char *)&r, (unsigned)(sizeof(r.h) + strlen(name) + 1));
	items = head == TMSTR_NONE ? head : tmstr_putn(&saved, (char *)text, (unsigned)ntext);
	if (items == TMSTR_NONE) {
		if (head != TMSTR_NONE)
			tmstr_back(&saved, head);
		small_ = 0;
		return;
	}
	b = (struct body *)table(1, (int)sizeof(struct body));
	b->hash = hashof(name);
	b->head = head;
	b->items = items;
	b->once = ONCE(name) != 0;
	b->at = b->late = 0;
	b->next = bodies;
	bodies = b;
	kept += ntext;
	nbodies++;
}

/*
 * Its head, if its name is this one. An error of the file of `saved` ends the pass: a function that waits for its call would
 * not come out.
 */
static int named(struct body *f, char *name, struct head *h)
{
	char *p = tmstr_get(&saved, f->head);

	if (p == 0)
		fatal("cannot use the file for the small functions");
	if (strcmp(p + sizeof(*h), name))
		return 0;
	memcpy((char *)h, p, sizeof(*h));
	return 1;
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

static int enter(int n, register struct body *f, register struct head *h)
{
	register struct context *c;
	int k, o, deep = 0, s, dear;
	register struct ins *x;
	struct ins *i = &in[n];
	u16 push[ARGS];
	char *p;

	o = f->once ? maxread / 4 - 4 * h->weight : 0;
	if (inlining == 2 || naming || i->t != 'v' && i->t != h->t || i->t == 'm' || nin > maxread / 2 + o || nbl > maxbl / 2)
		return 0;
	for (c = cur; c; c = c->up)
		if (++deep > DEEP || c->body == f)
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
		if (s >= ARGS || h->kinds[s] && h->kinds[s] != kindof((int)x->t))
			return 0;
		push[s] = k;
		o += x->t == 'w' ? 2 : x->t == 'l' ? 4 : 8;
	}
	if (o != i->x)
		return 0;
	for (k = 0; k < ARGS; k++)
		if (h->kinds[k] && push[k] == 0)
			return 0;
	dear = h->weight > CHEAP + o / 2 && !f->once;
	if (dear && (tight || spent + h->weight > BUDGET))
		return 0;
	/* a copy of its items, because the reader can read other functions before their end */
	if ((p = tmstr_get(&saved, f->items)) == 0)
		fatal("cannot use the file for the small functions");
	if (copies[deep - 1] == 0)
		copies[deep - 1] = (u8 *)table(MAXTEXT, 1);
	memcpy((char *)copies[deep - 1], p, h->ntext);
	if (dear)
		spent += h->weight;
	c = newcontext(h->nvalues, h->nslots, h->nlabels);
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
	ip = copies[deep - 1];
	source = 1;
	cur = c;
	return 1;
}

/* The call n is at the end of its block. If its function is a small one, the next items are those of this function. */
int entercall(int n)
{
	register struct body *f;
	char *name = syms[in[n].ms];
	u16 h = hashof(name);
	struct head head;

	for (f = bodies; f; f = f->next)
		if (f->hash == h && named(f, name, &head)) {
			if (enter(n, f, &head))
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
