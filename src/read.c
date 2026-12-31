/* From the lines of a function to instructions. The optimizer reads the lines of a small function in the place of its call. */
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

static struct { char s[4]; char op; } names[] = {
	{"cw", CW}, {"cl", CL}, {"cd", CD}, {"la", LA}, {"mc", COPY}, {"mz", CLEAR}, {"add", ADD}, {"sub", SUB}, {"mul", MUL},
	{"div", DIV}, {"rem", REM}, {"and", AND}, {"or", OR}, {"xor", XOR}, {"shl", SHL}, {"shr", SHR}, {"udv", UDV}, {"urm", URM},
	{"usr", USR}, {"neg", NEG}, {"com", COM}, {"cv", CV}, {"mv", MV}, {"wml", WMUL}, {"ps", PUSH}, {"pm", PUSHM}, {"cg", CALL}, {"ci", CALLI},
	{"br", BR}, {"jp", JP}, {"sw", SW}, {"rt", RET}, {"rm", RETM}, {"jx", JX}, {"", 0}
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

/* ---- Pieces ---- */

int inreg[NREG];
int places, cut, argalways, waiting, lines, vbase, naming;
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

/* The code generator: the lines `e PLACE L`. */
static void enterlines(void)
{
	int k = dispatch(waiting, 0);

	for (; waiting; waiting--) {
		if (!getline_())
			fatal("the end");
		word();
		pool[k++] = (i16)num();
		pool[k++] = labelblock((int)num());
	}
	in[bl[1].last].x = pool[in[bl[1].last].mo + 2];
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
	case JX:
		i->x = (i16)num();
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
			lines++;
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
	char *op;
	int n, k, d, b, ended = 0;
	unsigned mark;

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
			enterlines();
			ended = 1;
		}
	}
	for (;;) {
		if (!getline_())
			fatal("a function without an end");
		if (source == 0 && cur->body == 0)
			lines++;
		if (p[0] == 'n' && p[1] == ' ') {
			if (piece && lines == cut)
				break;
			continue;
		}
		if (small_ && cur->body == 0 && p[0] != 'E')
			(*expand->keep)(name);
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

			if (piece && inlining && cur->body == 0)
				continue;	/* info[] has it */
			i.mk = 's';
			i.mb = (u16)num();
			slotof(&i);
			sl[i.mb].size = (u16)num();
			sl[i.mb].t = *word();
			while (*p)
				if (*(op = word()) == 'a')
					sl[i.mb].fl |= ALWAYS | TAKEN;
				else {
					sl[i.mb].fl |= INREG;
					sl[i.mb].size = *op - '0';
				}
			continue;
		}
		if (op[0] == 'P') {
			/* a piece for the code generator, or the end of one */
			waiting = (int)num();
			argalways = (int)num();
			if (piece)
				break;
			piece = 1;
			nshared = nsl;
			enterlines();
			ended = 1;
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
		if (op[0] == 'a' && op[1] == 's' && op[2] == 0) {
			/* a call of a function without arguments, whose name is '"' and the text */
			n = newins(CALL, 'v');
			p[-1] = '"';
			in[n].ms = sym(p - 1, (int)strlen(p) + 1);
			addlast(b, n);
			continue;
		}
		if (nin >= maxread)
			longjmp(start, spent ? 1 : 2);	/* 2: without other functions in it too */
		n = readins(op);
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
	static char name[NAME];	/* static: longjmp() must not change these */
	static int tried, again;
	static char seen[NAME];		/* the last symbol that other files see: its line comes before the function */

	for (at = ftell(stdin); getline_(); at = ftell(stdin)) {
		if (p[0] != 'F') {
			puts(p);
			if (p[0] == 'x')
				strncpy(seen, p + 2, NAME - 1);
			continue;
		}
		word();
		strncpy(name, word(), NAME - 1);
		isglobal = strcmp(name, seen) == 0;
		piece = argalways = 0;
		nshared = 1;
		again = setjmp(start);
		if (again) {
			if (piece)
				exit(3);	/* kb11cc runs the optimizer again, with another option */
			/* too large: once more without the functions in it, and then only a copy */
			source = 0;
			if (at < 0 || fseek(stdin, at, 0) < 0)
				fatal("the input must be a file");
			if (inlining && again == 1 && !tried) {
				tried = 1;
				inlining = 2;
				getline_();	/* its first line */
				readfunction(name);
				function(name);
			} else if (large == 0 || !(*large)(name))
				copylines();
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
