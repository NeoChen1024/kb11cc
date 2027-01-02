/* The declarations and the values at the start. */
#include "k1.h"
#include "irfile.h"

/* ---- Structures and enumerations ---- */

static struct type *declarator(struct type *t, struct name **np);
static struct type *specs(int *sc);

static int inside;		/* a structure: `struct x;` is then no new tag */

static struct type *structure(int isunion)
{
	struct sym *tag = 0;
	struct member m;
	struct name *n = 0;
	struct type *t, *s;
	i32 bits;
	u16 off = 0, most = 0, sz;
	unsigned k, last = 0;
	int bit = 0, small;

	if (tok == T_NAME) {
		n = tokname;
		next();
	}
	if (n)
		tag = tagof(n);
	/* `struct x;` and a definition are for this block */
	if (tag == 0 || (tok == '{' || tok == ';' && !inside) && tag->level != level) {
		if (n == 0)
			tag = newsym(n, (struct type *)0, C_TAG);
		else
			tag = declare(n, (struct type *)0, C_TAG);
		tag->type = newtype(K_STRUCT, (struct type *)0);
		tag->type->u.tag = tag;
		if (isunion)
			tag->flags |= F_UNION;
	}
	if (tag->type->k != K_STRUCT) {
		error("this tag is another one: ", textof(n));
		return &tint;
	}
	if (tok != '{')
		return tag->type;
	if (tag->flags & F_DEFINED)
		error("the second definition of ", n ? textof(n) : "a structure");
	next();
	inside++;
	while (tok != '}' && tok != T_EOF) {
		s = specs((int *)0);
		do {
			n = 0;
			t = tok == ':' ? s : declarator(s, &n);
			if (t->k == K_FUNC)
				error("a member cannot be a function: ", n ? textof(n) : "");
			memset((char *)&m, 0, (int)sizeof(m));
			m.name = n;
			m.type = t;
			if (isunion)
				off = bit = 0;
			if (accept(':')) {
				bits = constant();
				small = align(t) == 1;
				if (!isint(t) || bits < 0 || bits > (small ? 8 : 16) || bits == 0 && n)
					error("a wrong bit field", (char *)0);
				m.type = t->q ? t : &tuint;
				/* as cc: a field of a character is in one byte, and all others in one word */
				if (bits == 0 || bit + (int)bits > (small ? 8 : 16) || off & 1 && !small) {
					off += (bit + 7) >> 3;
					if (!small)
						off = (off + 1) & ~1;
					bit = 0;
				}
				m.off = off & ~1;
				m.bit = off & 1 ? bit + 8 : bit;
				m.bits = (u8)bits;
				bit += (int)bits;
				sz = small ? bit != 0 : bit ? 2 : 0;
			} else {
				/* as cc: a character can be in the second byte of the word of the fields */
				off += (bit + 7) >> 3;
				bit = 0;
				if (align(t) == 2)
					off = (off + 1) & ~1;
				m.off = off;
				sz = size(t);
				if (sz == 0) {
					error("a member without a size: ", n ? textof(n) : "");
					m.type = &tint;	/* a structure must not contain itself */
				}
				off += sz;
				sz = 0;
			}
			if (off + sz > most)
				most = off + sz;
			/* the members of an inner structure can be between them: the numbers go from one to the next */
			if (n) {
				k = newmember(&m);
				if (last)
					memberof(last, 1)->next = k;
				else
					tag->mem = k;
				last = k;
			}
		} while (accept(','));
		/* a header of 2.11BSD has no `;` after its last member */
		if (tok != '}')
			need(';');
	}
	need('}');
	inside--;
	tag->off = (most + 1) & ~1;
	tag->flags |= F_DEFINED;
	return tag->type;
}

static struct type *enumeration(void)
{
	i32 v = 0;
	struct name *n;
	struct sym *s;

	if (tok == T_NAME) {
		if (tagof(tokname) == 0 || peek() == '{')
			declare(tokname, &tint, C_TAG);
		next();
	}
	if (!accept('{'))
		return &tint;
	while (tok == T_NAME) {
		n = tokname;
		next();
		if (accept('='))
			v = constant();
		if (v != (i16)v)
			error("the value does not fit: ", textof(n));
		s = declare(n, &tint, C_ENUM);
		s->off = (i16)v++;
		if (!accept(','))
			break;
	}
	need('}');
	return &tint;
}

/* ---- The words before a declarator ---- */

int isdecl(void)
{
	switch (tok) {
	case T_NAME:
		return tokname->sym && tokname->sym->sc == C_TYPEDEF;
	case T_AUTO: case T_CHAR: case T_CONST: case T_DOUBLE: case T_ENUM: case T_EXTERN: case T_FLOAT: case T_INLINE: case T_INT:
	case T_LONG: case T_REGISTER: case T_SHORT: case T_SIGNED: case T_STATIC: case T_STRUCT: case T_TYPEDEF: case T_UNION:
	case T_UNSIGNED: case T_VOID: case T_VOLATILE: case T_BOOL:
		return 1;
	}
	return 0;
}

static struct type *specs(int *sc)
{
	static int told;
	struct type *t = 0, *u;
	int q = 0, c = C_NONE, k = -1, uns = 0, sgn = 0, lng = 0, shrt = 0, any = 0;

	for (;; any = 1) {
		switch (tok) {
		case T_AUTO: case T_REGISTER:
			c = C_AUTO;
			break;
		case T_EXTERN:
			c = C_EXTERN;
			break;
		case T_INLINE:
			if (c == C_NONE)
				c = C_STATIC;
			break;
		case T_STATIC:
			c = C_STATIC;
			break;
		case T_TYPEDEF:
			c = C_TYPEDEF;
			break;
		case T_CONST:
			q |= Q_CONST;
			break;
		case T_VOLATILE:
			q |= Q_VOLATILE;
			break;
		case T_CHAR: k = K_CHAR; break;
		case T_INT: k = k < 0 ? K_INT : k; break;
		case T_FLOAT: k = K_FLOAT; break;
		case T_DOUBLE: k = K_DOUBLE; break;
		case T_VOID: k = K_VOID; break;
		case T_LONG:
			if (lng && !told) {
				told = 1;
				warn("long long has only 32 bits", (char *)0);
			}
			lng = 1;
			break;
		case T_SHORT: shrt = 1; break;
		case T_SIGNED: sgn = 1; break;
		case T_UNSIGNED: uns = 1; break;
		case T_BOOL:
			t = &tbool;
			k = 100;
			break;
		case T_STRUCT:
		case T_UNION:
			k = tok;
			next();
			t = structure(k == T_UNION);
			k = 100;
			continue;
		case T_ENUM:
			next();
			t = enumeration();
			k = 100;
			continue;
		case T_NAME:
			if (k < 0 && !uns && !sgn && !lng && !shrt && tokname->sym && tokname->sym->sc == C_TYPEDEF) {
				t = tokname->sym->type;
				k = 100;
				break;
			}
			/* the old C: `unsigned` before the name of a type */
			if (k < 0 && uns && traditional && tokname->sym && tokname->sym->sc == C_TYPEDEF && isint(tokname->sym->type)) {
				k = tokname->sym->type->k;
				break;
			}
			/* fall through */
		default:
			goto end;
		}
		next();
	}
end:
	if (!any)
		error("this needs a declaration", (char *)0);
	if (t == 0) {
		if (k < 0)
			k = K_INT;
		if (lng && k == K_INT)
			k = K_LONG;
		else if (shrt && k == K_INT)
			k = K_SHORT;
		if (uns && k <= K_LONG)
			k |= 1;
		t = basic[k];
	}
	if (q) {
		u = newtype(t->k, t->to);
		*u = *t;
		u->ptr = 0;
		u->q |= q;
		t = shared(u);
	}
	if (sc)
		*sc = c;
	else if (c != C_NONE)
		error("no storage class here", (char *)0);
	return t;
}

/* ---- Declarators ---- */

/* For now the arguments are in the memory of the trees: finish() finds out if they are necessary. */
static struct param *newparam(struct name *n, struct type *t)
{
	struct param *p = (struct param *)nalloc((int)sizeof(struct param));

	p->name = n;
	p->type = t;
	return p;
}

/* The arguments of the function *f: with types, or only the names of the old style. */
static void arguments(struct type *f)
{
	struct type *t;
	struct param *s, **last = &f->u.arg;
	struct name *n;
	int sc;

	memset((char *)f, 0, (int)sizeof(struct type));
	f->k = K_FUNC;
	if (tok == ')') {
		f->q = Q_OLD;
		next();
		return;
	}
	if (tok == T_NAME && !isdecl()) {
		f->q = Q_OLD;
		do {
			if (tok != T_NAME) {
				error("this needs the name of an argument", (char *)0);
				break;
			}
			*last = s = newparam(tokname, (struct type *)0);
			last = &s->next;
			next();
		} while (accept(','));
		need(')');
		return;
	}
	enter();
	do {
		if (accept(T_DOTS)) {
			f->q |= Q_DOTS;
			break;
		}
		n = 0;
		t = declarator(specs(&sc), &n);
		if (t->k == K_VOID && n == 0 && f->u.arg == 0)
			break;
		if (t->k == K_ARRAY)
			t = ptrto(t->to);
		else if (t->k == K_FUNC)
			t = ptrto(t);
		*last = s = newparam(n, t);
		last = &s->next;
	} while (accept(','));
	leave();
	need(')');
}

/*
 * The type of a definition in the old style has the names of its arguments only for its body. If function() finds that no
 * other one has this type and its arguments, it gives them back, and finish() takes them again for the next type with names.
 */
static struct type *named;	/* the last type with names of the complete file */
static struct type *sparetype;
static struct param *spare;

/* The type *f to stay. Headers have many functions of the same type; only a function with a body needs the names. */
static struct type *finish(struct type *f)
{
	struct param *p, *q, **last;
	struct type *t;
	int names = f->u.arg && tok != ';' && tok != ',', again = names && !inblock;

	if (!names && (t = known(f)) != 0)
		return t;
	if (again && sparetype) {
		t = sparetype;
		sparetype = 0;
		memset((char *)t, 0, (int)sizeof(struct type));
		t->k = K_FUNC;
		t->to = f->to;
	} else
		t = newtype(K_FUNC, f->to);
	t->q = f->q;
	last = &t->u.arg;
	for (p = f->u.arg; p; p = p->next) {
		q = (struct param *)0;
		if (again && spare) {
			q = spare;
			spare = q->next;
			q->next = 0;
		} else
			q = (struct param *)alloc(names ? (int)sizeof(struct param) : (int)((char *)&q->name - (char *)0));
		*last = q;
		q->type = p->type;
		if (names)
			q->name = p->name;
		last = &q->next;
	}
	if (again)
		named = t;
	return names ? t : shared(t);
}

static struct type *suffix(struct type *t)
{
	struct type *a, f;
	struct mark m;
	i32 n = 0;

	if (accept('[')) {
		if (tok != ']') {
			n = constant();
			if (n <= 0)
				error("a wrong size of an array", (char *)0);
		}
		need(']');
		t = suffix(t);
		if (t->k == K_FUNC || t->k == K_VOID && (t->q & Q_LATER) == 0)
			error("no array of this type", (char *)0);
		a = newtype(K_ARRAY, t);
		a->u.n = (u16)n;
		if (n && t->k != K_FUNC && n * (i32)size(t) > 0xffffL)
			error("an array is too large", (char *)0);
		return shared(a);
	}
	if (accept('(')) {
		mark(&m);
		arguments(&f);
		t = suffix(t);
		if (t->k == K_FUNC || t->k == K_ARRAY)
			error("a function cannot return this", (char *)0);
		f.to = t;
		a = finish(&f);
		release(&m);
		return a;
	}
	return t;
}

/* *np gets the name; without one it stays 0. */
static struct type *declarator(struct type *t, struct name **np)
{
	struct type *inner, *r, *ptr;

	while (accept('*')) {
		if (tok != T_CONST && tok != T_VOLATILE) {
			t = ptrto(t);
			continue;
		}
		t = newtype(K_PTR, t);
		while (tok == T_CONST || tok == T_VOLATILE) {
			t->q |= tok == T_CONST ? Q_CONST : Q_VOLATILE;
			next();
		}
	}
	if (tok == '(') {
		int k = peek();

		/* the start of the arguments of a function without a name, or a declarator */
		if (k == '*' || k == '(' || k == '[' || k == T_NAME && !(peekname()->sym && peekname()->sym->sc == C_TYPEDEF)) {
			next();
			inner = newtype(K_VOID, (struct type *)0);
			inner->q = Q_LATER;
			r = declarator(inner, np);
			ptr = inner->ptr;
			need(')');
			*inner = *suffix(t);
			inner->ptr = ptr;
			for (t = r; t->k == K_ARRAY; t = t->to)
				;
			if (r->k == K_ARRAY && (t->k == K_FUNC || t->k == K_VOID))
				error("no array of this type", (char *)0);
			return r == inner ? inner : r;
		}
		return suffix(t);
	}
	if (tok == T_NAME) {
		*np = tokname;
		next();
	}
	return suffix(t);
}

struct type *typename(void)
{
	struct name *n = 0;
	struct type *t = declarator(specs((int *)0), &n);

	if (n)
		error("no name here: ", textof(n));
	return t;
}

/* ---- Values at the start ---- */

static struct sym *autovar;	/* the values go to this variable, or to `data` */
static u16 pos;			/* the bytes in `data` so far */
static u16 heldoff, heldword;	/* a word with bit fields */
static int held;

/* Words that follow each other are one item. */
#define MOST 100
static u16 words[MOST];
static int nwords;

static void putwords(void)
{
	int k;

	if (nwords) {
		putop(X_WORDS);
		putop(nwords);
		for (k = 0; k < nwords; k++) {
			putop(words[k] & 0377);
			putop(words[k] >> 8);
		}
	}
	nwords = 0;
}

static void putword(u16 w)
{
	if (nwords == MOST)
		putwords();
	words[nwords++] = w;
}

static void putbytes(int n, i32 v)		/* a number with 1, 2 or 4 bytes */
{
	if (n == 1) {
		putwords();
		putop(X_BYTES);
		putop(1);
		putop((int)v & 0377);
		return;
	}
	if (n == 4)
		putword((u16)(v >> 16));
	putword((u16)v);
}

static void fill(u16 off)
{
	if (held) {
		held = 0;
		fill(heldoff);
		if (off == heldoff + 1)		/* a character is in the second byte */
			putbytes(1, (i32)heldword);
		else
			putbytes(2, (i32)heldword);
		pos += off == heldoff + 1 ? 1 : 2;
	}
	if (off > pos) {
		putwords();
		putop(X_SKIP);
		putnum((int)(off - pos));
	}
	pos = off;
}

/* An address that is known when the program starts. */
static int address(struct node *n, struct node **base, i32 *off)
{
	switch (n->op) {
	case O_ADDR:
		n = n->l;
		if (n->op == O_DEREF)
			return address(n->l, base, off);
		if (n->op != O_STR && (n->op != O_NAME || n->s->sc == C_AUTO || n->s->sc == C_PARAM))
			return 0;
		*base = n;
		return 1;
	case O_ADD:
	case O_SUB:
		if (n->r->op != O_CON || !address(n->l, base, off))
			return 0;
		*off += n->op == O_ADD ? n->r->v : -n->r->v;
		return 1;
	case O_CAST:
		return class(n->t) == 'w' && n->t->k > K_UCHAR && class(n->l->t) == 'w' && address(n->l, base, off);
	}
	return 0;
}

/*
 * Values with a place ({ [5] = 1, .name = 2 }) can come in any order. They wait in this list, in the order of the places, until
 * their braces end.
 */
struct item {
	struct item *next;
	struct type *t;
	struct sym *field;
	struct node *n;
	u16 off;
};
static struct item *items, *lastitem;
static int collecting;
static struct mark start;
#define isplace(k) ((k) == '.' || (k) == '[')

/* A later value for the same place replaces the first one. */
static void later(struct type *t, struct sym *field, u16 off, struct node *n)
{
	struct item **p = lastitem && lastitem->off < off ? &lastitem->next : &items, *i;

	while (*p && ((*p)->off < off || (*p)->off == off && field && (*p)->field && (*p)->field->bit_ < field->bit_))
		p = &(*p)->next;
	i = *p;
	/* each value of a field has a symbol of its own (fieldsym()): the same field has the same bit */
	if (i == 0 || i->off != off || (i->field ? !field || i->field->bit_ != field->bit_ : field != 0)) {
		i = (struct item *)nalloc((int)sizeof(struct item));
		i->next = *p;
		*p = i;
		if (i->next == 0)
			lastitem = i;
	}
	i->t = t;
	i->field = field;
	i->off = off;
	i->n = n;
}

/* A new value for a complete object: the values of its parts are not necessary. */
static void drop(u16 off, u16 bytes)
{
	struct item **p = &items;

	lastitem = 0;
	while (*p)
		if ((u16)((*p)->off - off) < bytes)
			*p = (*p)->next;
		else
			p = &(*p)->next;
}

static void put(struct type *t, struct sym *field, u16 off, struct node *n)
{
	struct node *base = 0, *l;
	i32 v = 0;
	int k;

	n = convert(n, plain(t), "the value at the start");
	if (collecting) {
		later(t, field, off, n);
		return;
	}
	if (autovar) {
		l = mk(O_ADDR, ptrto(t), nameof(autovar), (struct node *)0);
		if (off)
			l = mk(O_ADD, l->t, l, con((i32)off, &tint));
		l = mk(O_DEREF, t, l, (struct node *)0);
		if (field) {
			l = mk(O_FIELD, t, l, (struct node *)0);
			l->s = field;
		}
		genvoid(mk(O_ASSIGN, plain(t), l, n));
		return;
	}
	if (field) {
		if (n->op != O_CON)
			error("this needs a constant", (char *)0);
		if (held && heldoff != off)
			fill(off);
		if (!held) {
			fill(off);
			held = 1;
			heldoff = off;
			heldword = 0;
		}
		heldword |= ((u16)n->v & (field->bits_ == 16 ? 0177777 : ((u16)1 << field->bits_) - 1)) << field->bit_;
		return;
	}
	fill(off);
	pos += size(t);
	if (n->op == O_CON)
		putbytes((int)size(t), n->v);
	else if (n->op == O_FCON)
		for (k = 0; k < (int)size(t) / 2; k++)
			putword(n->f[k]);
	else if (size(t) == 2 && address(n, &base, &v)) {
		putwords();
		putaddressof(base, (int)v);
	} else
		error("this needs a constant", (char *)0);
}

/* At the first [ or . of some braces. The result is 0 if outer braces had one before. */
static int collect(void)
{
	if (collecting)
		return 0;
	mark(&start);
	items = lastitem = 0;
	return collecting = 1;
}

static void putitems(void)
{
	struct item *i;

	collecting = 0;
	for (i = items; i; i = i->next) {
		if (autovar == 0 && i->off < pos)
			error("this place has a value from before the first [ or .", (char *)0);
		put(i->t, i->field, i->off, i->n);
	}
	release(&start);
}

/* After [n] or .name: the next part of the place, or the = before the value. */
static void place(struct type *t, u16 off)
{
	if (isplace(tok))
		return;
	need('=');
	if (tok == '{')
		drop(off, size(t));
}

/* The values for an object of the type t at the distance `off`. The braces of an inner object can be missing. */
static void initial(struct type *t, struct sym *field, u16 off)
{
	struct member mb;
	struct mark m;
	unsigned k;
	int brace, i, mine = 0;
	u16 n = 0, most = 0;

	if (t->k == K_ARRAY) {
		if (t->to->k <= K_UCHAR && (tok == T_STR || tok == '{' && peek() == T_STR)) {
			brace = accept('{');
			if (t->u.n == 0)
				t->u.n = toklen;
			if ((u16)(toklen - 1) > t->u.n)
				error("a string is too long for its array", (char *)0);
			mark(&m);
			for (i = 0; i < toklen && (u16)i < t->u.n; i++)
				if (autovar == 0 || tokstr[i]) {
					put(t->to, (struct sym *)0, off + i, con((i32)tokstr[i], &tint));
					if (!collecting)
						release(&m);
				}
			next();
			if (brace) {
				accept(',');
				need('}');
			}
			return;
		}
		brace = accept('{');
		if (!brace && t->u.n == 0)
			only("this needs {", (char *)0);
		while (tok != '}' && tok != T_EOF) {
			if (tok == '[') {
				mine |= collect();
				next();
				n = (u16)constant();
				need(']');
				place(t->to, off + n * size(t->to));
			}
			if (t->u.n && n >= t->u.n) {
				error("too many values", (char *)0);
				break;
			}
			initial(t->to, (struct sym *)0, off + n * size(t->to));
			if (++n > most)
				most = n;
			if (!brace && (n >= t->u.n || tok == ',' && isplace(peek())))
				break;
			if (!accept(','))
				break;
		}
		if (t->u.n == 0)
			t->u.n = most;
		if (mine)
			putitems();
		if (brace)
			need('}');
		return;
	}
	if (t->k == K_STRUCT) {
		struct node *e;

		brace = accept('{');
		if (!brace && autovar && !isplace(tok)) {
			/* a structure can come from an expression */
			e = assignment();
			if (e->t->k == K_STRUCT) {
				put(t, (struct sym *)0, off, e);
				return;
			}
			error("this needs {", (char *)0);
			return;
		}
		/* the inner values take other members from the table: the member is a copy */
		for (k = t->u.tag->mem; tok != '}' && tok != T_EOF; ) {
			if (tok == '.') {
				mine |= collect();
				next();
				for (k = t->u.tag->mem; k && memberof(k, 0)->name != tokname; k = memberof(k, 0)->next)
					;
				if (tok != T_NAME || k == 0) {
					error("this needs a member", (char *)0);
					break;
				}
				next();
				if (t->u.tag->flags & F_UNION)
					drop(off, size(t));
				mb = *memberof(k, 0);
				place(mb.type, off + mb.off);
			}
			if (k == 0)
				break;
			mb = *memberof(k, 0);
			initial(mb.type, mb.bits ? fieldsym(&mb) : (struct sym *)0, off + mb.off);
			k = t->u.tag->flags & F_UNION ? 0 : mb.next;
			if (!brace && (k == 0 || tok == ',' && isplace(peek())))
				break;
			if (!accept(','))
				break;
		}
		if (mine)
			putitems();
		if (brace) {
			if (tok != '}')
				error("too many values", (char *)0);
			need('}');
		}
		return;
	}
	brace = accept('{');
	mark(&m);
	put(t, field, off, assignment());
	if (!collecting)
		release(&m);
	if (brace) {
		accept(',');
		need('}');
	}
}

/* An object in `data`, with its values. */
static void object(struct sym *s)
{
	xout = data;
	putop(X_DATA);
	putsymbol(s);
	pos = 0;
	autovar = 0;
	initial(s->type, (struct sym *)0, 0);
	fill(size(s->type));
	putwords();
	xout = stdout;
}

/* A type whose size the values give must not change for others. */
static struct type *own(struct type *t)
{
	struct type *u;

	if (t->k != K_ARRAY || t->u.n)
		return t;
	u = newtype(K_ARRAY, t->to);
	u->q = t->q;
	return u;
}

/* ---- Declarations in a function ---- */

static void oldlinkage(struct name *n, struct sym *s)
{
	struct sym *o;

	for (o = s->outer; o; o = o->level ? o->outer : 0)
		if (o->level == 0) {
			if (!same(o->type, s->type))
				error("another type than before: ", textof(n));
			s->flags |= o->flags & F_LOCAL;
			o->flags |= F_SEEN;
		}
}

void localdecl(void)
{
	struct type *base, *t;
	struct name *n;
	struct sym *s;
	struct node *e;
	struct mark m;
	int sc, c;

	base = specs(&sc);
	if (accept(';'))
		return;
	mark(&m);
	do {
		release(&m);
		n = 0;
		t = declarator(base, &n);
		if (n == 0) {
			error("a declaration without a name", (char *)0);
			break;
		}
		c = sc == C_NONE ? C_AUTO : sc;
		if (t->k == K_FUNC && c != C_TYPEDEF)
			c = C_EXTERN;
		if (c == C_AUTO || c == C_STATIC)
			t = own(t);
		if (n->sym && n->sym->level == level && c != C_EXTERN)
			error("declared two times: ", textof(n));
		s = declare(n, t, c);
		if (c == C_EXTERN) {
			oldlinkage(n, s);
			continue;
		}
		if (c == C_TYPEDEF)
			continue;
		if (c == C_STATIC) {
			s->flags |= F_LOCAL;
			s->off = newnumber();
			if (accept('='))
				object(s);
			else {
				xout = data;
				putobject(s->off, size(t));
				xout = stdout;
			}
			continue;
		}
		s->off = slotnumber();
		if (accept('=')) {
			if (isscalar(t)) {
				c = accept('{');
				e = convert(assignment(), plain(t), "the value at the start");
				genvoid(mk(O_ASSIGN, plain(t), nameof(s), e));
				if (c)
					need('}');
			} else {
				if (tok == '{' || tok == T_STR) {
					genclear(s);
					autovar = s;
					initial(t, (struct sym *)0, 0);
					autovar = 0;
				} else {
					e = convert(assignment(), plain(t), "the value at the start");
					genvoid(mk(O_ASSIGN, plain(t), nameof(s), e));
				}
			}
		}
		if (size(t) == 0) {
			if (t->k == K_ARRAY && size(t->to))
				only("a variable without a size: ", textof(n));
			else
				error("a variable without a size: ", textof(n));
		}
		putslot(s->off, t);
	} while (accept(','));
	need(';');
}

/* ---- The file ---- */

static struct sym *filename(struct name *n, struct type *t, int sc)
{
	struct sym *s = n->sym;

	if (s == 0) {
		s = declare(n, t, sc);
		if (sc != C_STATIC && sc != C_TYPEDEF)
			s->flags |= F_GLOBAL;
		return s;
	}
	if (s->sc == C_TYPEDEF || s->sc == C_ENUM || sc == C_TYPEDEF) {
		if (s->sc != sc || !same(s->type, t))
			error("declared two times: ", textof(n));
		return s;
	}
	if (!same(s->type, t))
		error("another type than before: ", textof(n));
	if (sc == C_STATIC) {
		s->sc = C_STATIC;
		s->flags &= ~F_GLOBAL;
	} else if (s->sc == C_EXTERN && sc == C_NONE)
		s->sc = C_NONE;
	/* the more complete type */
	if (t->k == K_ARRAY && s->type->u.n == 0 || t->k == K_FUNC && (s->type->q & Q_OLD) && !(t->q & Q_OLD))
		s->type = t;
	return s;
}

static void function(struct sym *f, struct type *t)
{
	struct sym *q;
	struct param *p, *args = t->u.arg;
	struct name *n;
	struct type *base, *u;
	unsigned before = nmembers;	/* the structures of the function end with it */
	int off = 0, sc;

	if (f->flags & F_DEFINED)
		error("the second definition of ", textof(f->name));
	f->flags |= F_DEFINED;
	startblock();
	enter();
	/* the declarations of the arguments in the old style */
	while (tok != '{' && isdecl()) {
		base = specs(&sc);
		do {
			n = 0;
			u = declarator(base, &n);
			for (p = t->u.arg; p && p->name != n; p = p->next)
				;
			if (p == 0)
				error("this is not an argument: ", n ? textof(n) : "");
			else
				p->type = u->k == K_ARRAY ? ptrto(u->to) : u->k == K_FUNC ? ptrto(u) : u;
		} while (accept(','));
		need(';');
	}
	for (p = t->u.arg; p; p = p->next) {
		if (p->name == 0) {
			error("an argument without a name", (char *)0);
			break;
		}
		if (p->type == 0)
			p->type = &tint;
		q = declare(p->name, p->type, C_PARAM);
		q->off = off;
		off += p->type->k == K_STRUCT ? size(p->type) : class(p->type) == 'w' ? 2 : class(p->type) == 'l' ? 4 : 8;
	}
	if (debugging)
		showfunction(f, t);
	genstart(f);
	if (tok == '{')
		body(t->to);
	else
		need('{');
	genend();
	if (debugging) {
		structures(inner);
		structures(filenames());
	}
	inner = 0;
	leave();
	if (t->q & Q_OLD)
		t->u.arg = 0;	/* the types of the old style do not check a call */
	freeblock();
	nmembers = before;
	/* finish() made t for this definition. Then only t has its arguments, and without a pointer to t only f has t */
	if (t == named && t->q & Q_OLD) {
		if (args) {
			for (p = args; p->next; p = p->next)
				;
			p->next = spare;
			spare = args;
		}
		if (t->ptr == 0) {
			if (f->type == t) {
				u = newtype(K_FUNC, t->to);
				u->q = t->q;
				f->type = shared(u);
			}
			sparetype = t;
		}
	}
	named = 0;
}

void program(void)
{
	struct type *base, *t;
	struct name *n;
	struct sym *s;
	struct mark m;
	int sc, first;

	/* the trees of a declaration, as the sizes of arrays, are free again after it. Their first chunk stays. */
	nalloc(0);
	mark(&m);
	while (tok != T_EOF) {
		release(&m);
		named = 0;	/* only a type of this declaration: a typedef of before keeps its own */
		if (accept(';'))
			continue;
		sc = C_NONE;
		/* `main() {` has no type */
		base = isdecl() ? specs(&sc) : &tint;
		if (accept(';'))
			continue;
		for (first = 1; ; first = 0) {
			n = 0;
			t = declarator(base, &n);
			if (n == 0) {
				error("a declaration without a name", (char *)0);
				next();
				break;
			}
			t = sc == C_TYPEDEF ? t : own(t);
			s = filename(n, t, sc);
			if (first && t->k == K_FUNC && (tok == '{' || isdecl())) {
				function(s, t);
				break;
			}
			if (tok == '=') {
				next();
				if (s->flags & F_DEFINED)
					error("the second definition of ", textof(n));
				s->flags |= F_DEFINED;
				if (s->sc == C_EXTERN)
					s->sc = C_NONE;
				if (s->flags & F_GLOBAL) {
					xout = data;
					putop(X_SEES);
					putname(textof(n));
					xout = stdout;
				}
				if (t->k == K_ARRAY && t->u.n == 0)
					s->type = t;
				object(s);
			} else if (t->k != K_FUNC && sc != C_TYPEDEF && sc != C_EXTERN)
				s->flags |= F_TENTATIVE;
			if (!accept(',')) {
				need(';');
				break;
			}
		}
	}
	if (debugging)
		showfile(filenames());
	xout = data;
	for (s = filenames(); s; s = s->next)
		if ((s->flags & (F_TENTATIVE | F_DEFINED)) == F_TENTATIVE) {
			/* `end[]` with -trad is only a reference, also to a symbol of ld: the size is 0 */
			if (s->type->k == K_ARRAY && s->type->u.n == 0 && !(traditional && s->flags & F_GLOBAL))
				s->type->u.n = 1;
			putop(s->flags & F_GLOBAL ? X_COMMON : X_ZERO);
			putname(textof(s->name));
			putnum((int)size(s->type));
		}
}
