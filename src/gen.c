/* The items of a function, from the trees. */
#include "k1.h"
#include "irfile.h"

FILE *data, *strs;
static int lastlabel, lastvalue, lastslot;
static int since, lastdepth, lastloops;	/* the last value before the last place of between(), and its depth */
static int lastline;		/* the last X_LINE */
static struct name *files[LINEFILES];	/* of the lines of the function */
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
	putop(X_SLOT);
	putnums(n, (int)size(t));
	putop(xcodes[letter(t) - 'b']);
}

/* The optimizer can cut a large function here. */
void between(int depth, int loops)
{
	if (lastvalue - since >= 20 || (depth < lastdepth || loops != lastloops) && lastvalue > since) {
		putop(X_BETWEEN);
		putnums(depth, loops);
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
	putop(X_LABEL);
	putnum(l);
}

void jump(int l)
{
	putop(X_JP);
	putnum(l);
}

/* The name of an object without one is its number behind a point. */
static void putnumber(int n)
{
	char s[8];

	sprintf(s, ".%d", n);
	putname(s);
}

void putsymbol(struct sym *s)
{
	if (s->flags & F_LOCAL)
		putnumber(s->off);
	else
		putname(textof(s->name));
}

void putobject(int n, u16 size)
{
	putop(X_ZERO);
	putnumber(n);
	putnum((int)size);
}

void putaddressof(struct node *n, int off)	/* a word with the address of an object or a string */
{
	putop(X_ADDRESS);
	if (n->op == O_STR)
		putnumber((int)n->v);
	else
		putsymbol(n->s);
	putnum(off);
}

void genstart(struct sym *f)
{
	lastlabel = lastvalue = lastslot = since = lastloops = 0;
	if (f->flags & F_GLOBAL) {
		putop(X_SEES);
		putname(textof(f->name));
	}
	putop(X_FUNC);
	putname(textof(f->name));
	lastline = 0;
	genline(tokline);
}

void genend(void)
{
	int k;

	putop(X_END);
	for (k = 0; k < LINEFILES && files[k]; k++) {
		putop(X_FILE);
		putname(textof(files[k]));
		files[k] = 0;
	}
	source = 0;
}

void genline(int n)
{
	int k;

	if (!debugging || n >> LINEBITS)
		return;
	sourcename();
	/* yacc puts lines of another file into a function */
	for (k = 0; k < LINEFILES && files[k] && files[k] != source; k++)
		;
	if (k == LINEFILES)
		return;
	files[k] = source;
	n |= k << LINEBITS;
	if (n != lastline) {
		putop(X_LINE);
		putnum(lastline = n);
	}
}

/* The characters of a string as an object of its own. */
int strnode(char *s, int n)
{
	int i, k = newnumber();
	FILE *old = xout;

	xout = strs;
	putop(X_DATA);
	putnumber(k);
	for (; n > 0; n -= 128) {
		putop(X_BYTES);
		putop(n < 128 ? n : 128);
		for (i = 0; i < n && i < 128; i++)
			putop(*s++);
	}
	xout = old;
	return k;
}

/* ---- Addresses ---- */

static void putaddr(struct addr *a)
{
	char s[8];

	if (a->k == '.')
		sprintf(s, ".%d", a->n);
	if (a->k == 'p')
		putaddress('p', (char *)0, a->off, 0, 0);
	else
		putaddress(a->k == '.' ? 'g' : a->k, a->k == '.' ? s : a->k == 'g' ? textof(a->s) : (char *)0, a->n, a->off, 0);
}

int written;

static void memory(int op, struct addr *a, struct type *t)
{
	if (t->q & Q_VOLATILE || written && a->k != 's' && a->k != 'p')
		op += X_LOADV - X_LOAD;
	putop(TY(op, letter(t)));
}

static int load(struct addr *a, struct type *t)
{
	int v = ++lastvalue;

	memory(X_LOAD, a, t);
	putnum(v);
	putaddr(a);
	return v;
}

static void store(struct addr *a, struct type *t, int v)
{
	memory(X_STORE, a, t);
	putaddr(a);
	putnum(v);
}

static int constword(int n)
{
	putop(X_CW);
	putnums(++lastvalue, n);
	return lastvalue;
}

static int constlong(i32 n)
{
	putop(X_CL);
	putnums(++lastvalue, (int)(n >> 16));
	putnum((int)n);
	return lastvalue;
}

static int constdouble(u16 *f)
{
	int k;

	putop(X_CD);
	putnum(++lastvalue);
	for (k = 0; k < 4; k++) {
		putop(f[k] & 0377);
		putop(f[k] >> 8);
	}
	return lastvalue;
}

static int two(int op, int c, int a, int b)
{
	putop(TY(op, c));
	putnums(++lastvalue, a);
	putnum(b);
	return lastvalue;
}

static int one(char *op, int a)
{
	static char convs[] = "bwcwwlullwwdudldnddwdudldndf";
	int k;

	for (k = 0; convs[2 * k] != op[0] || convs[2 * k + 1] != op[1]; k++)
		;
	putop(X_CV);
	putop(k);
	putnums(++lastvalue, a);
	return lastvalue;
}

static void copy(struct addr *a, struct addr *from, u16 n)
{
	putop(X_COPY);
	putaddr(a);
	putaddr(from);
	putnum((int)n);
}

static int addressof(struct addr *a)
{
	putop(X_LA);
	putnum(++lastvalue);
	putaddr(a);
	return lastvalue;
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
			store(&b, &tuint, addressof(a));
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
		v = two(X_USR, 'w', v, constword(m->bit_));
	if (m->bits_ + m->bit_ < 16)
		v = two(X_AND, 'w', v, constword((int)mask(m)));
	return v;
}

/* The result is the new value of the field. */
static int storefield(struct addr *a, struct sym *m, int v, struct type *t)
{
	int w, r;

	r = m->bits_ < 16 ? two(X_AND, 'w', v, constword((int)mask(m))) : v;
	v = m->bit_ ? two(X_SHL, 'w', r, constword(m->bit_)) : r;
	if (m->bits_ < 16) {
		w = load(a, t);
		w = two(X_AND, 'w', w, constword((int)~(mask(m) << m->bit_)));
		v = two(X_OR, 'w', w, v);
	}
	store(a, t, v);
	return r;
}

/* ---- Values ---- */

static int operate(int op, struct type *t, int a, int b)	/* O_ADD to O_SHR have the order of the X_ */
{
	if (isunsigned(t) && (op == O_DIV || op == O_REM || op == O_SHR))
		op = op == O_DIV ? X_UDV : op == O_REM ? X_URM : X_USR;
	else
		op += X_ADD - O_ADD;
	return two(op, class(t), a, b);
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
		return addressof(&a);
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
		putop(X_PUSHM);
		putaddr(s);
		putnum((int)size(p->t));
		return size(p->t);
	}
	putop(TY(X_PUSH, c));
	putnum(v);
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
	putop(TY(f ? X_CALLI : X_CALL, c));
	putnum(i);
	if (f)
		putnum(f);
	else
		putsymbol(n->l->l->s);
	putnum(bytes);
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

/*
 * p - q for objects of more than one byte. The distance in bytes can have 17 bits, but the result has 16. X_HSB gives half
 * of the distance, with its carry.
 */
static int distance(struct node *n)
{
	int p = gen(n->l->l), q = gen(n->l->r), v, k = 0;
	u16 s = (u16)n->r->v;

	if (s & 1) {
		v = two(X_SUB, 'l', conv(p, &tuint, &tlong), conv(q, &tuint, &tlong));
		return conv(two(X_DIV, 'l', v, constlong((i32)s)), &tlong, &tint);
	}
	putop(X_HSB);
	putnums(v = ++lastvalue, p);
	putnum(q);
	while (((s >>= 1) & 1) == 0)
		k++;
	if (k)
		v = two(X_SHR, 'w', v, constword(k));
	return s == 1 ? v : two(X_DIV, 'w', v, constword((int)s));
}

int gen(struct node *n)
{
	struct addr a;
	int v;

	switch (n->op) {
	case O_CON:
		if (class(n->t) != 'l')
			return constword((int)(i16)n->v);
		return constlong(n->v);
	case O_FCON:
		return constdouble(n->f);
	case O_FIELD:
		genaddr(n, &a);
		return loadfield(&a, n->s, fieldword(n));
	case O_NAME:
	case O_DEREF:
	case O_STR:
		genaddr(n, &a);
		if (n->t->k != K_STRUCT)
			return load(&a, n->t);
		return addressof(&a);
	case O_ADDR:
		genaddr(n->l, &a);
		return addressof(&a);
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
		putop(TY(n->op == O_NEG ? X_NEG : X_COM, class(n->t)));
		putnums(++lastvalue, v);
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
	if (n->op == O_DIV && n->sub)
		return distance(n);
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

static void branch(int k, int c, int a, int b, int yes, int no)
{
	putop(TY(X_BR, c));
	putop(k);
	putnums(a, b);
	putnums(yes, no);
}

void gencond(struct node *n, int yes, int no)
{
	static u16 zero[4];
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
		/* eq ne lt le gt ge, and without sign eq ne lo ls hi hs */
		branch(n->op - O_EQ + (n->op > O_NE && isunsigned(n->l->t) ? 4 : 0), class(n->l->t), a, b, yes, no);
		return;
	}
	a = gen(n);
	c = class(n->t);
	if (c == 'w')
		b = constword(0);
	else
		b = c == 'l' ? constlong((i32)0) : constdouble(zero);
	branch(1, c, a, b, yes, no);
}

/* ---- For the statements ---- */

void genreturn(struct node *n)
{
	struct addr a;

	if (n == 0) {
		putop(TY(X_RET, 'v'));
		putnum(0);
	} else if (n->t->k == K_STRUCT) {
		structure(n, &a);
		putop(X_RETM);
		putaddr(&a);
		putnum((int)size(n->t));
	} else {
		int v = gen(n);

		putop(TY(X_RET, class(n->t)));
		putnum(v);
	}
}

/* All bytes of a variable become 0. */
void genclear(struct sym *s)
{
	putop(X_CLEAR);
	putaddress('s', (char *)0, s->off, 0, 0);
	putnum(0);
}

/* A line for the assembler. In a function, it can change r0 and r1, as a call. */
void genasm(void)
{
	next();
	need('(');
	if (tok == T_STR && strlen(tokstr) < 250 && strchr(tokstr, '\n') == 0) {
		putop(X_ASM);
		putop('"');		/* the optimizer has it as a function with this name */
		putname(tokstr);
	} else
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

static int loadslot(int c, int s)
{
	putop(TY(X_LOAD, c));
	putnum(++lastvalue);
	putaddress('s', (char *)0, s, 0, 0);
	return lastvalue;
}

void gencase(int s, i32 c, int l)
{
	int next_ = newlabel(), v = loadslot('l', s);

	branch(0, 'l', v, constlong(c), l, next_);
	label(next_);
}

void genless(int s, int c, int yes, int no)
{
	int v = loadslot('w', s);

	branch(2, 'w', v, constword(c), yes, no);
	since = lastvalue - 20;		/* the optimizer can cut the function behind this */
}

void genswitch(int s, int other, int count)
{
	int v = loadslot('w', s);

	putop(X_SW);
	putnums(v, other);
	putnum(count);
	since = lastvalue - 20;
}
