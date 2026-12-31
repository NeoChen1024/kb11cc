/* The lines of a function, from the trees. */
#include "k1.h"

FILE *out, *data, *strs;
static int lastlabel, lastvalue, lastslot;
static int since, lastdepth, lastloops;	/* the last value before the last place of between(), and its depth */
static int lastnumber;		/* of the objects without a name, in the complete file */

int newlabel(void)
{
	return ++lastlabel;
}

int newnumber(void)
{
	return ++lastnumber;
}

int slotnumber(void)
{
	return ++lastslot;
}

void putslot(int n, struct type *t)
{
	fprintf(out, "l %d %u %c\n", n, size(t), letter(t));
}

/* The optimizer can cut a large function here. */
void between(int depth, int loops)
{
	if (lastvalue - since >= 20 || (depth < lastdepth || loops != lastloops) && lastvalue > since) {
		fprintf(out, "n %d %d\n", depth, loops);
		since = lastvalue;
		lastdepth = depth;
		lastloops = loops;
	}
}

int newslot(struct type *t)
{
	putslot(++lastslot, t);
	return lastslot;
}

void label(int l)
{
	fprintf(out, ": %d\n", l);
}

void jump(int l)
{
	fprintf(out, "jp %d\n", l);
}

void symbol(FILE *f, struct sym *s)
{
	if (s->flags & F_LOCAL)
		fprintf(f, ".%d", s->off);
	else
		fputs(s->name->s, f);
}

void genstart(struct sym *f)
{
	lastlabel = lastvalue = lastslot = since = lastloops = 0;
	if (f->flags & F_GLOBAL)
		fprintf(out, "x %s\n", f->name->s);
	fprintf(out, "F %s\n", f->name->s);
}

void genend(void)
{
	fputs("E\n", out);
}

/* The characters of a string as an object of its own. */
int strnode(char *s, int n)
{
	int i, k = newnumber();

	fprintf(strs, "D .%d", k);
	for (i = 0; i < n; i++)
		fprintf(strs, i % 16 ? " %d" : "\nb %d", s[i] & 0377);
	putc('\n', strs);
	return k;
}

/* ---- Addresses ---- */

static void putaddr(struct addr *a)
{
	switch (a->k) {
	case 'g':
		fprintf(out, " g%s", a->s->s);
		break;
	case '.':
		fprintf(out, " g.%d", a->n);
		break;
	case 'p':
		fprintf(out, " p%d", a->off);
		return;
	default:
		fprintf(out, " %c%d", a->k, a->n);
	}
	if (a->off)
		fprintf(out, a->off < 0 ? "%d" : "+%d", a->off);
}

int written;

static void memory(char *op, struct addr *a, struct type *t)
{
	fprintf(out, "%s%c%s", op, letter(t), t->q & Q_VOLATILE || written && a->k != 's' && a->k != 'p' ? "!" : "");
}

static int load(struct addr *a, struct type *t)
{
	int v = ++lastvalue;

	memory("L", a, t);
	fprintf(out, " %d", v);
	putaddr(a);
	putc('\n', out);
	return v;
}

static void store(struct addr *a, struct type *t, int v)
{
	memory("S", a, t);
	putaddr(a);
	fprintf(out, " %d\n", v);
}

static int constword(int n)
{
	fprintf(out, "cw %d %d\n", ++lastvalue, (i16)n);
	return lastvalue;
}

static int two(char *op, int c, int a, int b)
{
	fprintf(out, "%s %c %d %d %d\n", op, c, ++lastvalue, a, b);
	return lastvalue;
}

static int one(char *op, int a)
{
	fprintf(out, "cv %s %d %d\n", op, ++lastvalue, a);
	return lastvalue;
}

static void copy(struct addr *to, struct addr *from, u16 n)
{
	fputs("mc", out);
	putaddr(to);
	putaddr(from);
	fprintf(out, " %u\n", n);
}

/* The address of a structure that is a value. */
static void structure(struct node *n, struct addr *a)
{
	struct addr b;
	int slot, yes, no, end, v;

	switch (n->op) {
	case O_NAME:
	case O_DEREF:
		genaddr(n, a);
		return;
	case O_ASSIGN:
		structure(n->r, &b);
		genaddr(n->l, a);
		copy(a, &b, size(n->t));
		return;
	case O_COMMA:
		genvoid(n->l);
		structure(n->r, a);
		return;
	case O_COND:
		slot = newslot(&tuint);
		yes = newlabel();
		no = newlabel();
		end = newlabel();
		gencond(n->l, yes, no);
		b.k = 's';
		b.n = slot;
		b.off = 0;
		for (v = 0; v < 2; v++) {
			label(v ? no : yes);
			structure(v ? n->r->r : n->r->l, a);
			fprintf(out, "la %d", ++lastvalue);
			putaddr(a);
			putc('\n', out);
			store(&b, &tuint, lastvalue);
			jump(end);
		}
		label(end);
		a->k = 'v';
		a->n = load(&b, &tuint);
		a->off = 0;
		return;
	}
	a->k = 'v';
	a->n = gen(n);
	a->off = 0;
}

/* The address in a pointer. */
static void pointer(struct node *n, struct addr *a)
{
	if (n->op == O_ADD && n->t->k == K_PTR && n->r->op == O_CON) {
		pointer(n->l, a);
		a->off += (i16)n->r->v;
		return;
	}
	if (n->op == O_ADDR) {
		genaddr(n->l, a);
		return;
	}
	if (n->op == O_CAST && n->l->t->k == K_STRUCT) {
		structure(n->l, a);
		return;
	}
	if (n->op == O_CAST && n->l->t->k == K_PTR) {
		pointer(n->l, a);
		return;
	}
	a->k = 'v';
	a->n = gen(n);
	a->off = 0;
}

void genaddr(struct node *n, struct addr *a)
{
	struct sym *s;

	a->off = 0;
	switch (n->op) {
	case O_NAME:
		s = n->s;
		if (s->sc == C_AUTO) {
			a->k = 's';
			a->n = s->off;
		} else if (s->sc == C_PARAM) {
			a->k = 'p';
			a->off = s->off;
		} else if (s->flags & F_LOCAL) {
			a->k = '.';
			a->n = s->off;
		} else {
			a->k = 'g';
			a->s = s->name;
		}
		return;
	case O_STR:
		a->k = '.';
		a->n = (int)n->v;
		return;
	case O_DEREF:
		pointer(n->l, a);
		return;
	case O_FIELD:
		genaddr(n->l, a);
		return;
	}
	error("this has no address", (char *)0);
	a->k = 's';
	a->n = 0;
}

/* ---- Conversions ---- */

static int conv(int v, struct type *f, struct type *t)
{
	int a = class(f), b = class(t);

	if (b == 'v' || a == 'm')
		return v;
	if (a == 'd') {
		if (b == 'd')
			return f->k == K_DOUBLE && t->k == K_FLOAT ? one("df", v) : v;
		if (b == 'l')
			return one(isunsigned(t) ? "dn" : "dl", v);
		v = one(isunsigned(t) && t->k != K_UCHAR ? "du" : "dw", v);
	} else if (b == 'd') {
		if (a == 'w')
			return one(isunsigned(f) ? "ud" : "wd", v);
		v = one(isunsigned(f) ? "nd" : "ld", v);
		return t->k == K_FLOAT ? one("df", v) : v;
	} else if (a == 'w' && b == 'l')
		return one(isunsigned(f) ? "ul" : "wl", v);
	else if (a == 'l' && b == 'w')
		v = one("lw", v);
	else if (f->k == t->k)
		return v;
	if (t->k <= K_UCHAR)
		return one(t->k == K_CHAR ? "bw" : "cw", v);
	return v;
}

/* ---- Bit fields ---- */

static u16 mask(struct sym *m)
{
	return m->bits_ == 16 ? 0177777 : ((u16)1 << m->bits_) - 1;
}

/* The word of a field, which is volatile if the field is. */
static struct type *fieldword(struct node *n)
{
	static struct type t = {K_UINT, Q_VOLATILE};

	return n->t->q & Q_VOLATILE ? &t : &tuint;
}

static int loadfield(struct addr *a, struct sym *m, struct type *t)
{
	int v = load(a, t);

	if (m->bit_)
		v = two("usr", 'w', v, constword(m->bit_));
	if (m->bits_ + m->bit_ < 16)
		v = two("and", 'w', v, constword((int)mask(m)));
	return v;
}

/* The result is the new value of the field. */
static int storefield(struct addr *a, struct sym *m, int v, struct type *t)
{
	int w, r;

	r = m->bits_ < 16 ? two("and", 'w', v, constword((int)mask(m))) : v;
	v = m->bit_ ? two("shl", 'w', r, constword(m->bit_)) : r;
	if (m->bits_ < 16) {
		w = load(a, t);
		w = two("and", 'w', w, constword((int)~(mask(m) << m->bit_)));
		v = two("or", 'w', w, v);
	}
	store(a, t, v);
	return r;
}

/* ---- Values ---- */

static char *arith[] = {"add", "sub", "mul", "div", "rem", "and", "or", "xor", "shl", "shr"};

static int operate(int op, struct type *t, int a, int b)
{
	char *s = arith[op];

	if (isunsigned(t) && (op == O_DIV || op == O_REM || op == O_SHR))
		s = op == O_DIV ? "udv" : op == O_REM ? "urm" : "usr";
	return two(s, class(t), a, b);
}

/* The type in which `a op= b` calculates. */
static struct type *middle(struct type *a, struct type *b, int op)
{
	if (a->k == K_PTR)
		return a;
	if (isfloat(a) || isfloat(b))
		return &tdouble;
	if (a->k < K_INT)
		a = wider(a);
	if (op == O_SHL || op == O_SHR)
		return basic[a->k];
	return basic[a->k > b->k ? a->k : b->k];
}

/* `a op= b`, and a++ with post. The result is the value of a, the old one with post. */
static int change(struct node *n, int post)
{
	struct type *t = plain(n->l->t), *m = middle(t, n->r->t, n->sub), *r = n->r->t;
	struct addr a;
	int v, old, b;

	b = gen(n->r);
	b = n->sub == O_SHL || n->sub == O_SHR ? conv(b, r, &tint) : conv(b, r, m);
	genaddr(n->l, &a);
	old = n->l->op == O_FIELD ? loadfield(&a, n->l->s, fieldword(n->l)) : load(&a, n->l->t);
	v = operate(n->sub, m, conv(old, t, m), b);
	if (n->l->op == O_FIELD)
		v = storefield(&a, n->l->s, conv(v, m, t), fieldword(n->l));
	else {
		if (t->k > K_UCHAR || post != 2)
			v = conv(v, m, t);
		else if (class(m) != 'w')
			v = conv(v, m, &tint);
		store(&a, n->l->t, v);
	}
	return post == 1 ? old : v;
}

static int assign(struct node *n, int want)
{
	struct addr a;
	struct node *r = n->r;
	int v;

	if (n->t->k == K_STRUCT) {
		structure(n, &a);
		fprintf(out, "la %d", ++lastvalue);
		putaddr(&a);
		putc('\n', out);
		return lastvalue;
	}
	/* a store of a byte does the conversion to a char */
	if (!want && n->l->op != O_FIELD && n->t->k <= K_UCHAR)
		while (r->op == O_CAST && r->t->k <= K_UCHAR && class(r->l->t) == 'w')
			r = r->l;
	v = gen(r);
	genaddr(n->l, &a);
	if (n->l->op == O_FIELD)
		return storefield(&a, n->l->s, v, fieldword(n->l));
	store(&a, n->l->t, v);
	return v;
}

/* A tree without calls and without jumps. */
static int simple(struct node *n)
{
	return n == 0 || n->op != O_CALL && n->op != O_COND && !(n->op >= O_EQ && n->op <= O_NOT) && n->t->k != K_STRUCT && simple(n->l) && simple(n->r);
}

static int push(struct node *p, int v, struct addr *s)
{
	int c = class(p->t);

	if (c == 'm') {
		fputs("pm", out);
		putaddr(s);
		fprintf(out, " %u\n", size(p->t));
		return size(p->t);
	}
	fprintf(out, "ps %c %d\n", c, v);
	return c == 'w' ? 2 : c == 'l' ? 4 : 8;
}

static int call(struct node *n)
{
	struct node *p, *last = 0, *q;
	int *v, i = 0, k, count = 0, bytes = 0, f = 0, pointer_ = 0, c = class(n->t);
	struct addr a, *s;

	for (p = n->r; p; p = p->r) {
		count++;
		if (p->t->k == K_STRUCT || !simple(p->l))
			last = p;
	}
	v = (int *)nalloc((int)sizeof(int) * (count + 1));
	s = (struct addr *)nalloc((int)sizeof(struct addr) * (count + 1));
	if (n->l->op != O_ADDR || n->l->l->op != O_NAME || n->l->l->t->k != K_FUNC)
		pointer_ = 1;
	/* up to the last argument with a call, all values come first: the call needs the stack */
	if (pointer_ && !simple(n->l))
		for (last = n->r; last && last->r; last = last->r)
			;
	for (p = n->r; p; p = p->r, i++) {
		if (p->t->k == K_STRUCT) {
			structure(p->l, &s[i]);
			if (p->l->op != O_NAME && p->l->op != O_DEREF) {
				/* another call can use the same place for its result */
				a.k = 's';
				a.n = newslot(p->t);
				a.off = 0;
				copy(&a, &s[i], size(p->t));
				memcpy((char *)&s[i], (char *)&a, sizeof(a));
			}
		} else
			v[i] = gen(p->l);
		if (p == last) {
			if (pointer_ && p->r == 0)
				f = gen(n->l);
			for (k = 0, q = n->r; k <= i; k++, q = q->r)
				bytes += push(q, v[k], &s[k]);
			last = 0;
		} else if (last == 0)
			bytes += push(p, v[i], &s[i]);
	}
	if (pointer_ && f == 0)
		f = gen(n->l);
	i = c == 'v' ? 0 : ++lastvalue;
	if (f)
		fprintf(out, "ci %c %d %d %d\n", c, i, f, bytes);
	else {
		fprintf(out, "cg %c %d ", c, i);
		symbol(out, n->l->l->s);
		fprintf(out, " %d\n", bytes);
	}
	return i;
}

static int noeffect(struct node *n)
{
	return n == 0 || n->op != O_CALL && n->op != O_ASSIGN && n->op != O_ASGOP && n->op != O_POST && !(n->t->q & Q_VOLATILE) && noeffect(n->l) &&
	    noeffect(n->r);
}

static int isboth(struct node *n);

/* A value that comes from two ways through the function goes through a slot. */
static int choice(struct node *n)
{
	struct addr a;
	int yes = newlabel(), no = newlabel(), end = newlabel(), v, i;
	struct type *t = n->t;

	if (t->k <= K_FLOAT)
		t = t->k == K_FLOAT ? &tdouble : class(t) == 'l' ? &tlong : &tint;
	a.k = 's';
	a.off = 0;
	a.n = t->k == K_VOID ? 0 : newslot(t);
	gencond(n->op == O_COND ? n->l : n, yes, no);
	for (i = 0; i < 2; i++) {
		label(i ? no : yes);
		if (n->op != O_COND)
			store(&a, t, constword(!i));
		else if (t->k == K_VOID)
			genvoid(i ? n->r->r : n->r->l);
		else {
			v = gen(i ? n->r->r : n->r->l);
			store(&a, t, v);
		}
		jump(end);
	}
	label(end);
	return t->k == K_VOID ? 0 : load(&a, t);
}

int gen(struct node *n)
{
	struct addr a;
	int v;

	switch (n->op) {
	case O_CON:
		if (class(n->t) != 'l')
			return constword((int)(i16)n->v);
		fprintf(out, "cl %d %ld\n", ++lastvalue, (long)n->v);
		return lastvalue;
	case O_FCON:
		fprintf(out, "cd %d %u %u %u %u\n", ++lastvalue, n->f[0], n->f[1], n->f[2], n->f[3]);
		return lastvalue;
	case O_FIELD:
		genaddr(n, &a);
		return loadfield(&a, n->s, fieldword(n));
	case O_NAME:
	case O_DEREF:
	case O_STR:
		genaddr(n, &a);
		if (n->t->k != K_STRUCT)
			return load(&a, n->t);
		fprintf(out, "la %d", ++lastvalue);
		putaddr(&a);
		putc('\n', out);
		return lastvalue;
	case O_ADDR:
		genaddr(n->l, &a);
		fprintf(out, "la %d", ++lastvalue);
		putaddr(&a);
		putc('\n', out);
		return lastvalue;
	case O_CAST:
		if (n->t->k == K_VOID) {
			genvoid(n->l);
			return 0;
		}
		v = gen(n->l);
		return n->l->t->k == K_STRUCT ? v : conv(v, n->l->t, n->t);
	case O_NEG:
	case O_COM:
		v = gen(n->l);
		fprintf(out, "%s %c %d %d\n", n->op == O_NEG ? "neg" : "com", class(n->t), ++lastvalue, v);
		return lastvalue;
	case O_ASSIGN:
		return assign(n, 1);
	case O_ASGOP:
		return change(n, 0);
	case O_POST:
		return change(n, 1);
	case O_COMMA:
		genvoid(n->l);
		return gen(n->r);
	case O_CALL:
		return call(n);
	case O_COND:
		if (n->t->k == K_STRUCT) {
			structure(n, &a);
			return a.n;
		}
		return choice(n);
	case O_EQ: case O_NE: case O_LT: case O_LE: case O_GT: case O_GE:
	case O_ANDAND: case O_OROR: case O_NOT:
		return choice(n);
	}
	if (isboth(n) && class(n->t) == 'w')
		return choice(n);
	v = gen(n->l);
	return operate(n->op, n->t, v, gen(n->r));
}

/* Only the effects. */
void genvoid(struct node *n)
{
	switch (n->op) {
	case O_CON: case O_FCON: case O_ADDR: case O_STR:
		return;
	case O_NAME:
		if ((n->t->q & Q_VOLATILE || written) && n->t->k != K_STRUCT)
			gen(n);
		return;
	case O_CAST:
		genvoid(n->l);
		return;
	case O_ASSIGN:
		assign(n, 0);
		return;
	case O_ASGOP:
	case O_POST:
		change(n, 2);
		return;
	case O_COMMA:
		genvoid(n->l);
		genvoid(n->r);
		return;
	case O_COND:
		if (n->t->k != K_STRUCT) {
			n->t = &tvoid;
			choice(n);
			return;
		}
		break;
	case O_ANDAND:
	case O_OROR: {
		int yes = newlabel(), end = newlabel();

		gencond(n->l, n->op == O_ANDAND ? yes : end, n->op == O_ANDAND ? end : yes);
		label(yes);
		genvoid(n->r);
		jump(end);
		label(end);
		return;
	}
	}
	gen(n);
}

/* A value that is 0 or 1. */
static int isbool(struct node *n)
{
	while (n->op == O_CAST && isint(n->t) && isint(n->l->t))
		n = n->l;
	return n->op >= O_EQ && n->op <= O_NOT;
}

/* `a & b` and `a | b` of two conditions are the same as && and ||, if b has no effect. */
static int isboth(struct node *n)
{
	return (n->op == O_AND || n->op == O_OR) && isbool(n->l) && isbool(n->r) && noeffect(n->r);
}

void gencond(struct node *n, int yes, int no)
{
	static char *names[] = {"eq", "ne", "lt", "le", "gt", "ge", "eq", "ne", "lo", "ls", "hi", "hs"};
	int a, b, c;

	if (n->op == O_CAST && isbool(n) && n->t->k != K_VOID) {
		gencond(n->l, yes, no);
		return;
	}
	switch (isboth(n) ? n->op == O_AND ? O_ANDAND : O_OROR : n->op) {
	case O_CON:
		jump(n->v ? yes : no);
		return;
	case O_NOT:
		gencond(n->l, no, yes);
		return;
	case O_ANDAND:
		c = newlabel();
		gencond(n->l, c, no);
		label(c);
		gencond(n->r, yes, no);
		return;
	case O_OROR:
		c = newlabel();
		gencond(n->l, yes, c);
		label(c);
		gencond(n->r, yes, no);
		return;
	case O_EQ: case O_NE: case O_LT: case O_LE: case O_GT: case O_GE:
		a = gen(n->l);
		b = gen(n->r);
		fprintf(out, "br %s %c %d %d %d %d\n", names[n->op - O_EQ + (isunsigned(n->l->t) ? 6 : 0)], class(n->l->t),
		    a, b, yes, no);
		return;
	}
	a = gen(n);
	c = class(n->t);
	if (c == 'w')
		b = constword(0);
	else {
		fprintf(out, c == 'l' ? "cl %d 0\n" : "cd %d 0 0 0 0\n", ++lastvalue);
		b = lastvalue;
	}
	fprintf(out, "br ne %c %d %d %d %d\n", c, a, b, yes, no);
}

/* ---- For the statements ---- */

void genreturn(struct node *n)
{
	struct addr a;

	if (n == 0)
		fputs("rt v 0\n", out);
	else if (n->t->k == K_STRUCT) {
		structure(n, &a);
		fputs("rm", out);
		putaddr(&a);
		fprintf(out, " %u\n", size(n->t));
	} else {
		int v = gen(n);

		fprintf(out, "rt %c %d\n", class(n->t), v);
	}
}

/* All bytes of a variable become 0. */
void genclear(struct sym *s)
{
	fprintf(out, "mz s%d 0\n", s->off);
}

/* A line for the assembler. In a function, it can change r0 and r1, as a call. */
void genasm(void)
{
	next();
	need('(');
	if (tok == T_STR && strlen(tokstr) < 250 && strchr(tokstr, '\n') == 0)
		fprintf(out, "as %s\n", tokstr);
	else
		error("asm needs a line of text", (char *)0);
	next();
	need(')');
	need(';');
}

int genkeep(struct node *n)
{
	struct addr a;
	struct type *t = plain(n->t);

	a.k = 's';
	a.off = 0;
	a.n = newslot(t);
	store(&a, t, gen(n));
	return a.n;
}

void gencase(int s, i32 c, int l)
{
	int next_ = newlabel();

	fprintf(out, "Ll %d s%d\ncl %d %ld\n", lastvalue + 1, s, lastvalue + 2, (long)c);
	lastvalue += 2;
	fprintf(out, "br eq l %d %d %d %d\n", lastvalue - 1, lastvalue, l, next_);
	label(next_);
}

void genless(int s, int c, int yes, int no)
{
	fprintf(out, "Lw %d s%d\ncw %d %d\n", lastvalue + 1, s, lastvalue + 2, c);
	lastvalue += 2;
	fprintf(out, "br lt w %d %d %d %d\n", lastvalue - 1, lastvalue, yes, no);
	since = lastvalue - 20;		/* the optimizer can cut the function behind this */
}

void genswitch(int s, int other, int count)
{
	fprintf(out, "Lw %d s%d\n", ++lastvalue, s);
	fprintf(out, "sw %d %d %d\n", lastvalue, other, count);
	since = lastvalue - 20;
}
