/* From the lines of a function to instructions. The optimizer reads the lines of a small function in the place of its call. */
#include <setjmp.h>
#include "ir.h"

extern jmp_buf start;		/* ir.c */

#define NAME 80
#define MAXLABEL (300 * big)
#define MAXVALUE (900 * big)	/* the numbers of the front end; not all of them have an instruction */
int inlining;			/* the optimizer: values get the numbers of their instructions, and small functions replace calls */

/* What the numbers in the lines mean: for the function itself, and for each function in it. */
#define ARGS 12
struct context {
	struct context *up;
	u16 *values;		/* the instruction of a value, with `inlining` */
	small *slots;		/* the number of its slot, or 0 */
	i16 *labels;		/* its block, or 0 */
	int nvalues, nslots, nlabels;
	struct body *body;	/* 0: the function itself */
	char *rest;		/* the lines of the outer function, or 0 for the file */
	int end, result, t;	/* the block behind the call, and the slot and the type of the result */
	small args[ARGS];		/* the slot of each argument, for each word */
};
static struct context *cur;

/* A small function, for later calls. */
struct body {
	struct body *next;
	char *name, *text;
	int nvalues, nslots, nlabels, t;
	char kinds[ARGS];	/* the class of the argument at each word, or 0 */
	int weight;
};
static struct body *bodies;
static int kept;		/* bytes of all bodies */

static struct { char s[4]; char op; } names[] = {
	{"cw", CW}, {"cl", CL}, {"cd", CD}, {"la", LA}, {"mc", COPY}, {"mz", CLEAR}, {"add", ADD}, {"sub", SUB}, {"mul", MUL},
	{"div", DIV}, {"rem", REM}, {"and", AND}, {"or", OR}, {"xor", XOR}, {"shl", SHL}, {"shr", SHR}, {"udv", UDV}, {"urm", URM},
	{"usr", USR}, {"neg", NEG}, {"com", COM}, {"cv", CV}, {"mv", MV}, {"wml", WMUL}, {"ps", PUSH}, {"pm", PUSHM}, {"cg", CALL}, {"ci", CALLI},
	{"br", BR}, {"jp", JP}, {"sw", SW}, {"rt", RET}, {"rm", RETM}, {"", 0}
};
static char conds[] = "eqneltlegtgelolshihs", convs[] = "bwcwwlullwwdudldnddwdudldndf";

static int pair(char *list, char *s)
{
	int i;

	for (i = 0; list[i]; i += 2)
		if (list[i] == s[0] && list[i + 1] == s[1])
			return i / 2;
	fatal("a wrong name");
	return 0;
}

static void readaddr(struct ins *i)
{
	char *s = word(), *q;
	int n = 0;

	i->mk = *s++;
	for (q = s; *q && *q != '+' && *q != '-' && *q != ':'; q++)
		n = n * 10 + *q - '0';
	if (i->mk == 'g')
		i->ms = sym(s, (int)(q - s));
	else if (i->mk == 'p')
		i->mo = n;
	else
		i->mb = n;
	if (*q == '+' || *q == '-')
		i->mo += atoi(*q == '+' ? q + 1 : q);
	while (*q && *q != ':')
		q++;
	if (*q) {
		i->mk = 'v';
		i->mb = atoi(q + 2);
	}
}

static int labelblock(int l)
{
	if (l >= MAXLABEL)
		giveup();
	if (cur->labels[l] == 0)
		cur->labels[l] = newblk();
	if (l > cur->nlabels)
		cur->nlabels = l;
	return cur->labels[l];
}

/* One line. The result is the number of the instruction. */
static int readins(char *op)
{
	int n, k, j;
	struct ins *i;
	i32 v;
	char *s;

	if (op[0] == 'L' || op[0] == 'S') {
		n = newins(op[0] == 'L' ? LOAD : STORE, op[1]);
		i = &in[n];
		if (op[2] == '!')
			i->fl = VOLATILE;
		if (op[0] == 'L')
			i->d = (u16)num();
		readaddr(i);
		if (op[0] == 'S')
			i->a = (u16)num();
		return n;
	}
	for (k = 0; strcmp(names[k].s, op); k++)
		if (names[k].op == 0)
			fatal("an unknown instruction");
	n = newins(names[k].op, 0);
	i = &in[n];
	switch (names[k].op) {
	case CW:
		i->d = (u16)num();
		i->mo = (i16)num();
		break;
	case CL:
		i->d = (u16)num();
		v = num();
		i->x = (i16)(v >> 16);
		i->mo = (i16)v;
		break;
	case CD:
		i->d = (u16)num();
		j = newdcon();
		i->x = j;
		for (k = 0; k < 4; k++)
			dcon[j][k] = (i16)num();
		break;
	case LA:
		i->d = (u16)num();
		readaddr(i);
		break;
	case COPY:		/* the second address is a value of its own */
		readaddr(i);
		k = newins(LA, 'w');
		readaddr(&in[k]);
		in[n].a = k;	/* see readfunction() */
		in[n].x = (i16)num();
		break;
	case CLEAR: case PUSHM: case RETM:
		readaddr(i);
		i->x = (i16)num();
		break;
	case NEG: case COM: case MV:
		i->t = *word();
		i->d = (u16)num();
		i->a = (u16)num();
		break;
	case CV:
		i->k = pair(convs, word());
		i->d = (u16)num();
		i->a = (u16)num();
		break;
	case PUSH: case RET:
		i->t = *word();
		i->a = (u16)num();
		break;
	case CALL: case CALLI:
		i->t = *word();
		i->d = (u16)num();
		if (i->op == CALL) {
			s = word();
			i->ms = sym(s, (int)strlen(s));
		} else
			i->a = (u16)num();
		i->x = (i16)num();
		break;
	case BR:
		i->k = pair(conds, word());
		i->t = *word();
		i->a = (u16)num();
		i->b = (u16)num();
		k = labelblock((int)num());
		in[n].x = k;
		k = labelblock((int)num());
		in[n].mo = k;
		break;
	case JP:
		i->x = labelblock((int)num());
		break;
	case SW:
		i->a = (u16)num();
		i->x = labelblock((int)num());
		k = (int)num();
		i->mo = poolget(2 * k + 1);
		pool[i->mo] = k;
		for (j = 0; j < k; j++) {
			if (!getline_())
				fatal("the end");
			word();
			v = num();
			n = labelblock((int)num());
			pool[i->mo + 2 * j + 1] = (i16)v;
			pool[i->mo + 2 * j + 2] = n;
		}
		n = i - in;
		break;
	default:
		i->t = *word();
		i->d = (u16)num();
		i->a = (u16)num();
		i->b = (u16)num();
	}
	return n;
}


/* ---- Functions in the place of their calls ---- */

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
static int ntext, weight, small_;
static int spent;		/* of the budget of this function */
static char kinds[ARGS];
static int rtype;

static void openbody(void)
{
	if (text == 0 && inlining)
		text = table(MAXTEXT, 1);
	ntext = weight = spent = 0;
	small_ = inlining && kept < MAXKEPT * big;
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
	if (weight > DEAR || ntext + n + 2 > MAXTEXT || strncmp(p, "sw", 2) == 0 || strncmp(p, "rm", 2) == 0) {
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

	if (!small_)
		return;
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

static struct context *newcontext(int nvalues, int nslots, int nlabels)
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
	if (f == 0 || in[n].t != 'v' && in[n].t != f->t || in[n].t == 'm' || nin > maxread / 2 || nbl > maxbl / 2)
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

/* ---- A function ---- */

static u16 *valueof(u16 *v)
{
	if (*v)
		*v = cur->values[*v];
	return v;
}

static void slotof(struct ins *i)
{
	if (i->mk != 's')
		return;
	if (inlining) {
		if (cur->slots[i->mb] == 0)
			cur->slots[i->mb] = newslot();
		if ((int)i->mb > cur->nslots)
			cur->nslots = i->mb;
		i->mb = cur->slots[i->mb];
	} else
		while (nsl <= (int)i->mb)
			newslot();
}

static void jumpto(int b, int to)
{
	int n = newins(JP, 0);

	in[n].x = to;
	addlast(b, n);
}

static int callvalue[5], ncalls;	/* the value of each call that is a function in its place */

void readfunction(char *name)
{
	char *op;
	int n, k, d, b, ended = 0;
	unsigned mark;

	tables();
	source = 0;
	ncalls = 0;
	cur = 0;
	mark = workmark();
	cur = newcontext(MAXVALUE, 250, MAXLABEL);
	openbody();
	b = newblk();
	for (;;) {
		if (!getline_())
			fatal("a function without an end");
		if (small_ && cur->body == 0 && p[0] != 'E')
			keepline(name);
		op = word();
		if (op[0] == 'E') {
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
			source = cur->rest;
			cur = cur->up;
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
		if (op[0] == 'l' && op[1] == 0) {
			struct ins i;

			i.mk = 's';
			i.mb = (u16)num();
			slotof(&i);
			sl[i.mb].size = (u16)num();
			sl[i.mb].t = *word();
			continue;
		}
		if (op[0] == ':') {
			n = labelblock((int)num());
			if (!ended)
				jumpto(b, n);
			bl[b].next = n;
			b = n;
			ended = 0;
			continue;
		}
		if (ended)	/* no way leads to this line */
			continue;
		if (nin >= maxread)
			giveup();
		n = readins(op);
		slotof(&in[n]);
		if (in[n].op == COPY) {
			k = in[n].a;
			slotof(&in[k]);
			if (inlining && in[k].mk == 'v')
				valueof(&in[k].mb);
			addlast(b, k);
		}
		d = isvalue(n) ? in[n].d : 0;
		if (d > nval)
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
			n = argument(b, n);
		if (d)
			cur->values[d] = n;
		if (in[n].op >= BR)
			ended = 1;
		if (in[n].op == CALL && ncalls < 5) {
			callvalue[ncalls] = d;
			if (enter(n, b))
				ncalls++;
		}
	}
	closebody(name);
	cur = 0;
	workfree(mark);
	/* a length of 0 is the complete variable: its line can come later */
	for (n = 1; n < nin; n++)
		if (in[n].op == CLEAR && in[n].x == 0)
			in[n].x = sl[in[n].mb].size;
}

/* ---- The file ---- */

static void copylines(void)
{
	do {
		if (!getline_())
			fatal("a function without an end");
		puts(p);
	} while (p[0] != 'E' || p[1]);
}

void filter(void)
{
	static long at;
	static char *name;	/* static: longjmp() must not change these */
	static int tried, again;
	static struct body *off;
	static char seen[NAME];		/* the last symbol that other files see: its line comes before the function */

	for (at = ftell(stdin); getline_(); at = ftell(stdin)) {
		if (p[0] != 'F') {
			puts(p);
			if (p[0] == 'x')
				strncpy(seen, p + 2, NAME - 1);
			continue;
		}
		word();
		name = word();
		name = strcpy(alloc((int)strlen(name) + 1), name);
		isglobal = strcmp(name, seen) == 0;
		again = setjmp(start);
		if (again) {
			/* too large: once more without the functions in it, and then only a copy */
			source = 0;
			if (at < 0 || fseek(stdin, at, 0) < 0)
				fatal("the input must be a file");
			if (inlining && again == 1 && !tried) {
				tried = 1;
				off = bodies;
				bodies = 0;
				getline_();	/* its first line */
				readfunction(name);
				bodies = off;
				function(name);
			} else {
				if (tried)
					bodies = off;
				copylines();
			}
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
