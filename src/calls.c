/* Functions in the place of their calls: the reader reads the lines of a small function again, where another one calls it. */
#include "ir.h"
#include "read.h"

/* A small function, for later calls. */
struct body {
	struct body *next;
	char *name, *text;
	int nvalues, nslots, nlabels, t;
	char kinds[ARGS];	/* the class of the argument at each word, or 0 */
	int weight;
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
#define MAXTEXT 900
#define MAXKEPT 2500
static char *text;		/* the lines of the function that the reader reads */
static int ntext, weight;
static char kinds[ARGS];
static int rtype;

static void openbody(void)
{
	if (text == 0)
		text = table(MAXTEXT, 1);
	ntext = weight = 0;
	small_ = kept < MAXKEPT * big;
	memset(kinds, 0, ARGS);
	rtype = 'v';
}

static int weightof(char *s)
{
	char *a;

	switch (*s) {
	case ':': case 'j':
		return 0;
	case 'l':
		return s[1] != ' ';
	case 'c':
		return s[1] == 'g' || s[1] == 'i' ? 3 : 0;
	case 'L': case 'S':
		a = s + 3;
		if (*s == 'L')
			while (*a++ != ' ')
				;
		return *a != 's' && *a != 'p';
	case 'r':
		return s[1] != 't';
	}
	for (a = s; *a != ' '; a++)
		;
	return a[1] == 'l' || a[1] == 'd' ? 2 : 1;
}

/* One more line. small_ becomes 0 if the function cannot be in the place of a call. */
static void keepline(char *name)
{
	char *s;
	int n = strlen(p), o, c;

	weight += weightof(p);
	if (weight > DEAR || ntext + n + 2 > MAXTEXT || strncmp(p, "sw", 2) == 0 || strncmp(p, "rm", 2) == 0 || strncmp(p, "as ", 3) == 0) {
		small_ = 0;
		return;
	}
	strcpy(text + ntext, p);
	ntext += n;
	text[ntext++] = '\n';
	if (strncmp(p, "cg", 2) == 0) {
		for (s = p + 5; *s != ' '; s++)
			;
		n = strlen(name);
		if (strncmp(s + 1, name, n) == 0 && s[n + 1] == ' ' || strncmp(s + 1, "setjmp ", 7) == 0 || strncmp(s + 1, "_setjmp ", 8) == 0)
			small_ = 0;
	}
	if (strncmp(p, "rt", 2) == 0 && p[3] != 'v') {
		if (rtype != 'v' && rtype != p[3])
			small_ = 0;
		rtype = p[3];
	}
	/* arguments: only simple accesses */
	for (s = p; *s; s++)
		if (s[0] == ' ' && s[1] == 'p' && s[2] >= '0' && s[2] <= '9' && strncmp(p, "cg", 2)) {
			o = atoi(s + 2);
			c = p[1] == 'l' ? 'l' : p[1] == 'd' || p[1] == 'f' ? 'd' : 'w';
			if (p[0] != 'L' && p[0] != 'S' || p[2] == '!' || o & 1 || o / 2 >= ARGS || kinds[o / 2] && kinds[o / 2] != c) {
				small_ = 0;
				return;
			}
			kinds[o / 2] = c;
		}
}

static void closebody(char *name)
{
	struct body *b;

	text[ntext++] = 'E';
	text[ntext++] = 0;
	b = (struct body *)table(1, (int)sizeof(struct body));
	b->name = table((int)strlen(name) + 1, 1);
	strcpy(b->name, name);
	b->text = table(ntext, 1);
	memcpy(b->text, text, ntext);
	b->nvalues = cur->nvalues;
	b->nslots = cur->nslots;
	b->weight = weight;
	b->nlabels = cur->nlabels;
	b->t = rtype;
	memcpy(b->kinds, kinds, ARGS);
	b->next = bodies;
	bodies = b;
	kept += ntext;
}

static int kindof(int t)
{
	return t == 'l' ? 'l' : t == 'd' || t == 'f' ? 'd' : 'w';
}

/* The call n is at the end of the block b. If its function is a small one, the next lines are those of this function. */
static int enter(int n, int b)
{
	struct body *f;
	struct context *c;
	int k, o, deep = 0, s;
	char *name = syms[in[n].ms];
	u16 push[ARGS];

	for (f = bodies; f && strcmp(f->name, name); f = f->next)
		;
	if (f == 0 || inlining == 2 || naming || in[n].t != 'v' && in[n].t != f->t || in[n].t == 'm' || nin > maxread / 2 || nbl > maxbl / 2)
		return 0;
	for (c = cur; c; c = c->up)
		if (++deep > 4 || c->body == f)
			return 0;
	/* the arguments: the last push has the first one */
	memset((char *)push, 0, sizeof(push));
	o = 0;
	for (k = in[n].prev; k && o < in[n].x; k = in[k].prev) {
		if (in[k].op == PUSHM || in[k].op == CALL || in[k].op == CALLI)
			return 0;
		if (in[k].op != PUSH)
			continue;
		if (o / 2 >= ARGS || f->kinds[o / 2] && f->kinds[o / 2] != kindof((int)in[k].t))
			return 0;
		push[o / 2] = k;
		o += in[k].t == 'w' ? 2 : in[k].t == 'l' ? 4 : 8;
	}
	if (o != in[n].x)
		return 0;
	for (k = 0; k < ARGS; k++)
		if (f->kinds[k] && push[k] == 0)
			return 0;
	if (f->weight > CHEAP + o / 2) {
		if (spent + f->weight > BUDGET)
			return 0;
		spent += f->weight;
	}
	c = newcontext(f->nvalues, f->nslots, f->nlabels);
	for (k = 0; k < ARGS; k++)
		if (push[k]) {
			s = newslot();
			c->args[k] = s;
			sl[s].t = in[push[k]].t;
			sl[s].size = bytes((int)sl[s].t);
			in[push[k]].op = STORE;
			in[push[k]].mk = 's';
			in[push[k]].mb = s;
		}
	c->body = f;
	c->rest = source;
	c->end = newblk();
	c->t = in[n].t;
	if (c->t != 'v') {
		c->result = newslot();
		sl[c->result].t = c->t;
		sl[c->result].size = bytes(c->t);
	}
	drop(n);
	source = f->text;
	cur = c;
	(void)b;
	return 1;
}

/* An access to an argument of such a function: its slot has the type of the call. */
static int argument(int b, int n)
{
	struct ins *i = &in[n];
	int t = i->t, k;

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

struct expand calls = {openbody, keepline, closebody, enter, argument};
