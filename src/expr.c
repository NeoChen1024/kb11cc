/* The expressions: from the tokens to a tree, with the types and the constants. */
#include "k1.h"

struct node *mk(int op, struct type *t, struct node *l, struct node *r)
{
	struct node *n = (struct node *)nalloc((int)sizeof(struct node));

	n->op = op;
	n->t = t;
	n->l = l;
	n->r = r;
	return n;
}

struct node *con(i32 v, struct type *t)
{
	struct node *n = mk(O_CON, t, (struct node *)0, (struct node *)0);

	switch (t->k) {
	case K_CHAR:
		v = (v & 0377) - ((v & 0200) << 1);
		break;
	case K_UCHAR:
		v &= 0377;
		break;
	case K_SHORT:
	case K_INT:
		v = (i16)v;
		break;
	case K_USHORT:
	case K_UINT:
	case K_PTR:
		v = (i32)(u16)v;
		break;
	}
	n->v = v;
	return n;
}

struct node *fcon(u16 *w, struct type *t)
{
	struct node *n = mk(O_FCON, t, (struct node *)0, (struct node *)0);

	n->f = (u16 *)nalloc(8);
	memcpy((char *)n->f, (char *)w, 8);
	return n;
}

struct node *nameof(struct sym *s)
{
	struct node *n;

	if (s->sc == C_ENUM)
		return con((i32)s->off, &tint);
	s->flags |= F_SEEN;
	n = mk(O_NAME, s->type, (struct node *)0, (struct node *)0);
	n->s = s;
	return n;
}

static int isobject(struct node *n)
{
	return n->op == O_NAME || n->op == O_DEREF || n->op == O_FIELD || n->op == O_STR;
}

static struct node *addressof(struct node *n, struct type *t)
{
	if (n->op == O_DEREF) {
		n = n->l;
		if (n->op == O_CON)
			return con(n->v, t);
		return n->t == t ? n : mk(O_CAST, t, n, (struct node *)0);
	}
	return mk(O_ADDR, t, n, (struct node *)0);
}

/* An array becomes the address of its first element, and a function its address. */
struct node *value(struct node *n)
{
	if (n->t->k == K_ARRAY)
		return addressof(n, ptrto(n->t->to));
	if (n->t->k == K_FUNC)
		return addressof(n, ptrto(n->t));
	return n;
}

struct node *deref(struct node *n)
{
	n = value(n);
	if (n->t->k != K_PTR) {
		error("this needs a pointer", (char *)0);
		return con((i32)0, &tint);
	}
	if (n->op == O_ADDR && same(n->l->t, n->t->to) && n->l->t->q == n->t->to->q)
		return n->l;
	return mk(O_DEREF, n->t->to, n, (struct node *)0);
}

/* The value with another type, which the program permits. */
struct node *cast(struct node *n, struct type *t)
{
	struct type *f = n->t;
	u16 w[4];

	t = plain(t);
	if (t->q & Q_BOOL && !(f->q & Q_BOOL)) {
		/* a comparison has the values 0 and 1 already */
		if (n->op < O_EQ || n->op > O_NOT)
			n = binary(O_NE, n, con((i32)0, &tint));
		if (n->op == O_CON)
			return con(n->v, t);
		n->t = t;
		return n;
	}
	if (t->k == K_VOID || f->k == t->k && f->k != K_PTR)
		return t->k == K_VOID ? mk(O_CAST, t, n, (struct node *)0) : n->t == t || !(f->q & 3) ? n : mk(O_CAST, t, n, (struct node *)0);
	if (!isscalar(f) || !isscalar(t)) {
		error("no such conversion", (char *)0);
		return con((i32)0, &tint);
	}
	if (n->op == O_CON) {
		if (isfloat(t)) {
			d_int(n->v, isunsigned(f), w);
			if (t->k == K_FLOAT)
				d_round(w);
			return fcon(w, t);
		}
		return con(n->v, t);
	}
	if (n->op == O_FCON) {
		if (!isfloat(t))
			return con(d_long(n->f), t);
		memcpy((char *)w, (char *)n->f, 8);
		if (t->k == K_FLOAT)
			d_round(w);
		return fcon(w, t);
	}
	return mk(O_CAST, t, n, (struct node *)0);
}

/* The integer types that are smaller than int become int. */
static struct node *promote(struct node *n)
{
	n = value(n);
	if (n->t->k < K_INT)
		return cast(n, wider(n->t));
	return n;
}

static int isnull(struct node *n)
{
	return n->op == O_CON && n->v == 0 && (isint(n->t) || n->t->to->k == K_VOID);
}

/* The value for an object of the type t: an assignment, an argument, a result. */
struct node *convert(struct node *n, struct type *t, char *where)
{
	n = value(n);
	if (isarith(t) && (isarith(n->t) || t->q & Q_BOOL && isscalar(n->t)))
		return cast(n, t);
	if (t->k == K_STRUCT && same(n->t, t))
		return n;
	if (t->k == K_PTR && n->t->k == K_PTR) {
		if (n->t->to->k != K_VOID && t->to->k != K_VOID && !same(plain(n->t->to), plain(t->to)) &&
		    !(isint(n->t->to) && isint(t->to) && (n->t->to->k | 1) == (t->to->k | 1)))
			warn("another type of pointer in ", where);
		return cast(n, t);
	}
	if (t->k == K_PTR && isint(n->t) || isint(t) && n->t->k == K_PTR) {
		if (!isnull(n))
			warn("a pointer and an integer in ", where);
		return cast(n, t);
	}
	error("a wrong type in ", where);
	return con((i32)0, &tint);
}

/* ---- Binary operators ---- */

static struct type *common(struct type *a, struct type *b)
{
	if (isfloat(a) || isfloat(b))
		return &tdouble;
	return basic[a->k > b->k ? a->k : b->k];
}

static struct node *foldint(int op, struct node *l, struct node *r, struct type *t)
{
	i32 a = l->v, b = r->v;
	u32 u = (u32)a, v = (u32)b;
	int uns = isunsigned(l->t), k = (int)b & 31;

	switch (op) {
	case O_ADD: u = u + v; break;
	case O_SUB: u = u - v; break;
	case O_MUL: u = u * v; break;
	case O_DIV:
	case O_REM:
		if (b == 0)
			return 0;
		if (uns)
			u = op == O_DIV ? u / v : u % v;
		else if (b == -1)
			u = op == O_DIV ? -u : 0;
		else {
			/* the sign of a rest is that of a */
			u = a < 0 ? -(u32)a : (u32)a;
			v = b < 0 ? -(u32)b : (u32)b;
			u = op == O_DIV ? u / v : u % v;
			if (a < 0 ^ (op == O_DIV && b < 0))
				u = -u;
		}
		break;
	case O_AND: u &= v; break;
	case O_OR: u |= v; break;
	case O_XOR: u ^= v; break;
	case O_SHL: u <<= k; break;
	case O_SHR:
		if (uns || a >= 0)
			u >>= k;
		else
			u = ~(~u >> k);
		break;
	case O_EQ: u = a == b; break;
	case O_NE: u = a != b; break;
	case O_LT: u = uns ? u < v : a < b; break;
	case O_LE: u = uns ? u <= v : a <= b; break;
	case O_GT: u = uns ? u > v : a > b; break;
	case O_GE: u = uns ? u >= v : a >= b; break;
	default: return 0;
	}
	return con((i32)u, t);
}

static struct node *foldreal(int op, struct node *l, struct node *r)
{
	u16 w[4];
	int k = 0;

	if (op >= O_EQ && op <= O_GE) {
		k = d_cmp(l->f, r->f);
		k = op == O_EQ ? k == 0 : op == O_NE ? k != 0 : op == O_LT ? k < 0 : op == O_LE ? k <= 0 : op == O_GT ? k > 0 : k >= 0;
		return con((i32)k, &tint);
	}
	switch (op) {
	case O_ADD:
		d_add(l->f, r->f, w);
		break;
	case O_SUB:
		memcpy((char *)w, (char *)r->f, 8);
		if (w[0] & 077600)
			w[0] ^= 0100000;
		d_add(l->f, w, w);
		break;
	case O_MUL:
		d_mul(l->f, r->f, w);
		break;
	case O_DIV:
		d_div(l->f, r->f, w);
		break;
	default:
		return 0;
	}
	return fcon(w, &tdouble);
}

static struct node *scale(struct node *i, struct type *t)
{
	i = cast(promote(i), &tint);
	return binary(O_MUL, i, con((i32)size(t), &tint));
}

struct node *binary(int op, struct node *l, struct node *r)
{
	struct type *t;
	struct node *n;

	l = promote(l);
	r = promote(r);
	if (!isscalar(l->t) || !isscalar(r->t)) {
		error("a wrong type for an operator", (char *)0);
		return con((i32)0, &tint);
	}
	if (op == O_ADD && r->t->k == K_PTR) {
		n = l;
		l = r;
		r = n;
	}
	if (l->t->k == K_PTR && (op == O_ADD || op == O_SUB)) {
		t = l->t;
		if (r->t->k == K_PTR) {
			u16 bytes = size(t->to);

			if (op == O_ADD || bytes == 0 || !same(plain(t->to), plain(r->t->to)))
				error("a wrong operation with pointers", (char *)0);
			n = mk(O_SUB, &tint, cast(l, &tint), cast(r, &tint));
			n = binary(O_DIV, n, con(bytes ? (i32)bytes : (i32)1, &tint));
			if (n->op == O_DIV)
				n->sub = 1;
			return n;
		}
		if (!isint(r->t))
			error("a wrong operation with a pointer", (char *)0);
		r = scale(r, t->to);
		if (op == O_SUB && r->op == O_CON) {
			op = O_ADD;
			r = con(-r->v, &tint);
		}
		if (r->op == O_CON) {
			if (r->v == 0)
				return l;
			if (l->op == O_CON)
				return con(l->v + r->v, t);
			if (l->op == O_ADD && l->t->k == K_PTR && l->r->op == O_CON)
				return mk(O_ADD, t, l->l, con(l->r->v + r->v, &tint));
		}
		return mk(op, t, l, r);
	}
	if (op >= O_EQ && op <= O_GE) {
		if (l->t->k == K_PTR || r->t->k == K_PTR) {
			if (l->t->k != r->t->k && !isnull(l) && !isnull(r))
				warn("a comparison of a pointer and an integer", (char *)0);
			t = l->t->k == K_PTR ? l->t : r->t;
		} else
			t = common(l->t, r->t);
		l = cast(l, t);
		r = cast(r, t);
		t = &tint;
	} else {
		if (!isarith(l->t) || !isarith(r->t) || op >= O_REM && (isfloat(l->t) || isfloat(r->t))) {
			error("a wrong type for an operator", (char *)0);
			return con((i32)0, &tint);
		}
		if (op == O_SHL || op == O_SHR) {
			t = plain(l->t);
			r = cast(r, &tint);
		} else {
			t = common(l->t, r->t);
			l = cast(l, t);
			r = cast(r, t);
		}
	}
	n = 0;
	if (l->op == O_CON && r->op == O_CON)
		n = foldint(op, l, r, t);
	else if (l->op == O_FCON && r->op == O_FCON)
		n = foldreal(op, l, r);
	if (n)
		return n;
	/* a constant of an operator without an order goes to the right */
	if (l->op == O_CON && (op == O_ADD || op == O_MUL || op >= O_AND && op <= O_XOR)) {
		n = l;
		l = r;
		r = n;
	}
	if (r->op == O_CON && isint(t)) {
		if (r->v == 0 && (op == O_ADD || op == O_SUB || op == O_OR || op == O_XOR || op == O_SHL || op == O_SHR))
			return l;
		if (r->v == 1 && (op == O_MUL || op == O_DIV))
			return l;
	}
	return mk(op, t, l, r);
}

/* ---- Unary operators ---- */

/* A tree for a condition: a comparison, && || !, or any scalar. */
static struct node *condition(struct node *n)
{
	n = value(n);
	if (!isscalar(n->t))
		error("a condition needs a number or a pointer", (char *)0);
	return n;
}

static int truth(struct node *n)	/* 0, 1, or -1 if it is not known */
{
	if (n->op == O_CON)
		return n->v != 0;
	if (n->op == O_FCON)
		return (n->f[0] & 077600) != 0;
	return -1;
}

static struct node *unary(void);

static struct node *temporary(struct type *t)
{
	struct sym *s = newsym((struct name *)0, t, C_AUTO);

	s->off = newslot(t);
	return nameof(s);
}

static struct node *then(struct node *l, struct node *r)
{
	return l ? mk(O_COMMA, r->t, l, r) : r;
}

/* n op= r for a _Bool, where each value but 0 becomes 1. With post, the result is the old value. */
static struct node *changebool(int op, struct node *n, struct node *r, int post)
{
	struct node *o = n->op == O_FIELD ? n->l : n, *first = 0, *old = 0, *p;

	/* the address of the object can have effects */
	if (o->op != O_NAME) {
		p = temporary(ptrto(o->t));
		first = mk(O_ASSIGN, p->t, p, mk(O_ADDR, p->t, o, (struct node *)0));
		o = mk(O_DEREF, o->t, p, (struct node *)0);
		if (n->op == O_FIELD) {
			p = mk(O_FIELD, n->t, o, (struct node *)0);
			p->s = n->s;
			o = p;
		}
		n = o;
	}
	o = cast(value(n), &tint);
	if (post) {
		old = temporary(&tint);
		first = then(first, mk(O_ASSIGN, &tint, old, o));
		o = old;
	}
	n = mk(O_ASSIGN, plain(n->t), n, cast(binary(op, o, r), n->t));
	n = then(first, n);
	return post ? then(n, old) : n;
}

static struct node *step(int op, struct node *n, int post)
{
	struct node *r;

	if (!isobject(n) || !isscalar(n->t)) {
		error("++ and -- need a variable", (char *)0);
		return n;
	}
	r = con((i32)(n->t->k == K_PTR ? size(n->t->to) : 1), &tint);
	if (n->t->q & Q_BOOL)
		return changebool(op, n, r, post);
	n = mk(post ? O_POST : O_ASGOP, plain(n->t), n, r);
	n->sub = op;
	return n;
}

static struct node *call(struct node *f)
{
	struct type *t;
	struct param *p;
	struct node *args = 0, *a, *n;

	f = value(f);
	if (f->t->k != K_PTR || f->t->to->k != K_FUNC) {
		error("this is not a function", (char *)0);
		t = newtype(K_FUNC, &tint);
		t->q = Q_OLD;
	} else
		t = f->t->to;
	p = t->q & Q_OLD ? 0 : t->u.arg;
	/* the list has the last argument first */
	while (tok != ')') {
		a = value(assignment());
		if (p) {
			a = convert(a, p->type, "an argument");
			p = p->next;
			if (a->t->k < K_INT)
				a = promote(a);
		} else {
			if (!(t->q & (Q_OLD | Q_DOTS)))
				error("too many arguments", (char *)0);
			if (a->t->k == K_FLOAT)
				a = cast(a, &tdouble);
			else if (a->t->k < K_INT)
				a = promote(a);
			else if (a->t->k == K_VOID)
				error("an argument without a value", (char *)0);
		}
		args = mk(O_ARG, a->t, a, args);
		if (!accept(','))
			break;
	}
	need(')');
	if (p)
		error("too few arguments", (char *)0);
	n = mk(O_CALL, plain(t->to), f, args);
	return n;
}

/* The old C: a member of any structure, if it is at the same place in all structures that have it. The last one is in *first. */
static unsigned anymember(struct name *name, struct member *first)
{
	struct member *m;
	unsigned k, found = 0;

	for (k = nmembers; k; k--)
		if ((m = memberof(k, 0))->name != name)
			continue;
		else if (found == 0) {
			*first = *m;
			found = k;
		} else if (m->off != first->off || m->bits != first->bits || m->bits && m->bit != first->bit || !same(m->type, first->type))
			error("not the same in each structure: ", textof(name));
	return found;
}

static struct node *member(struct node *n, struct name *name)
{
	struct member m, *r;
	struct node *p;
	struct type *t;
	unsigned k = 0;

	if (n->t->k == K_STRUCT)
		for (k = n->t->u.tag->mem; k; k = r->next)
			if ((r = memberof(k, 0))->name == name) {
				m = *r;
				break;
			}
	if (k == 0 && traditional && (n->t->k == K_STRUCT || isobject(n)))
		k = anymember(name, &m);
	if (k == 0) {
		error(n->t->k == K_STRUCT ? "no member " : "this has no member ", textof(name));
		return con((i32)0, &tint);
	}
	if (n->t->k == K_STRUCT)
		n->t->u.tag->flags |= F_SHOW;
	t = m.type;
	if (n->t->q & 3) {
		t = newtype(t->k, t->to);
		*t = *m.type;
		t->ptr = 0;
		t->q |= n->t->q & 3;
	}
	if (n->op == O_CALL || n->op == O_ASSIGN || n->op == O_COND || n->op == O_COMMA)
		p = mk(O_CAST, ptrto(t), n, (struct node *)0);	/* the value of a structure is its address */
	else
		p = addressof(n, ptrto(t));
	if (m.off) {
		if (p->op == O_CAST && p->l->op == O_ADD && p->l->t->k == K_PTR && p->l->r->op == O_CON)
			p = mk(O_ADD, p->t, p->l->l, con(p->l->r->v + m.off, &tint));
		else if (p->op == O_CON)
			p = con(p->v + m.off, p->t);
		else
			p = mk(O_ADD, p->t, p, con((i32)m.off, &tint));
	}
	n = mk(O_DEREF, t, p, (struct node *)0);
	if (m.bits) {
		n = mk(O_FIELD, t, n, (struct node *)0);
		n->s = fieldsym(&m);
	}
	return n;
}

static struct node *primary(void)
{
	struct node *n;
	struct name *name;

	switch (tok) {
	case T_NUM:
		n = con(tokval, toktype);
		next();
		return n;
	case T_FNUM:
		n = fcon(tokf, toktype);
		next();
		return n;
	case T_STR:
		n = mk(O_STR, newtype(K_ARRAY, &tchar), (struct node *)0, (struct node *)0);
		n->t->u.n = toklen;
		n->v = strnode(tokstr, toklen);
		next();
		return n;
	case '(':
		next();
		n = expr();
		need(')');
		return n;
	case T_NAME:
		name = tokname;
		next();
		if (name->sym == 0) {
			struct type *t = newtype(K_FUNC, &tint);

			t->q = Q_OLD;
			t = shared(t);
			if (tok != '(') {
				error("not declared: ", textof(name));
				t = &tint;
			}
			declare(name, t, tok == '(' ? C_EXTERN : C_AUTO);
		}
		if (name->sym->sc == C_TYPEDEF) {
			error("a type in an expression: ", textof(name));
			return con((i32)0, &tint);
		}
		return nameof(name->sym);
	}
	error("a wrong expression", (char *)0);
	next();
	return con((i32)0, &tint);
}

static struct node *postfix(struct node *n)
{
	for (;;)
		switch (tok) {
		case '[':
			next();
			n = deref(binary(O_ADD, n, expr()));
			need(']');
			continue;
		case '(':
			next();
			n = call(n);
			continue;
		case T_ARROW:
			n = value(n);
			if (traditional && isint(n->t))
				n = cast(n, ptrto(&tchar));
			n = deref(n);
			/* fall through */
		case '.':
			next();
			if (tok != T_NAME) {
				error("a member needs a name", (char *)0);
				return n;
			}
			n = member(n, tokname);
			next();
			continue;
		case T_INC:
		case T_DEC:
			n = step(tok == T_INC ? O_ADD : O_SUB, n, 1);
			next();
			continue;
		default:
			return n;
		}
}

static struct node *unary(void)
{
	struct node *n;
	struct type *t;
	int k = tok;
	u16 w[4];

	switch (k) {
	case T_INC:
	case T_DEC:
		next();
		return step(k == T_INC ? O_ADD : O_SUB, unary(), 0);
	case '&':
		next();
		n = unary();
		if (!isobject(n) || n->op == O_FIELD)
			error("& needs an object", (char *)0);
		return addressof(n, ptrto(n->t));
	case '*':
		next();
		return deref(unary());
	case '+':
		next();
		return promote(unary());
	case '-':
		next();
		n = promote(unary());
		if (!isarith(n->t))
			error("a wrong type for an operator", (char *)0);
		if (n->op == O_CON)
			return con(-n->v, n->t);
		if (n->op == O_FCON) {
			memcpy((char *)w, (char *)n->f, 8);
			if (w[0] & 077600)
				w[0] ^= 0100000;
			return fcon(w, n->t);
		}
		n = isfloat(n->t) ? cast(n, &tdouble) : n;
		return mk(O_NEG, plain(n->t), n, (struct node *)0);
	case '~':
		next();
		n = promote(unary());
		if (!isint(n->t))
			error("a wrong type for an operator", (char *)0);
		return n->op == O_CON ? con(~n->v, n->t) : mk(O_COM, plain(n->t), n, (struct node *)0);
	case '!':
		next();
		n = condition(unary());
		if (truth(n) >= 0)
			return con((i32)!truth(n), &tint);
		return mk(O_NOT, &tint, n, (struct node *)0);
	case T_SIZEOF:
		next();
		if (tok == '(') {
			next();
			if (isdecl()) {
				t = typename();
				need(')');
			} else {
				n = expr();
				need(')');
				t = postfix(n)->t;
			}
		} else
			t = unary()->t;
		return con((i32)size(t), &tuint);
	case '(':
		next();
		if (!isdecl()) {
			n = expr();
			need(')');
			return postfix(n);
		}
		t = typename();
		need(')');
		n = value(unary());
		if (t->k == K_PTR && n->t->k == K_PTR && n->op != O_CON)
			return mk(O_CAST, plain(t), n, (struct node *)0);
		return t->k == K_STRUCT && same(t, n->t) ? n : cast(n, t);
	}
	return postfix(primary());
}

/* ---- Precedence ---- */

static int rank(int t)
{
	switch (t) {
	case '*': case '/': case '%': return 10;
	case '+': case '-': return 9;
	case T_SHL: case T_SHR: return 8;
	case '<': case '>': case T_LE: case T_GE: return 7;
	case T_EQ: case T_NE: return 6;
	case '&': return 5;
	case '^': return 4;
	case '|': return 3;
	case T_ANDAND: return 2;
	case T_OROR: return 1;
	}
	return 0;
}

static int operator(int t)
{
	switch (t) {
	case '*': return O_MUL;
	case '/': return O_DIV;
	case '%': return O_REM;
	case '+': return O_ADD;
	case '-': return O_SUB;
	case T_SHL: return O_SHL;
	case T_SHR: return O_SHR;
	case '<': return O_LT;
	case '>': return O_GT;
	case T_LE: return O_LE;
	case T_GE: return O_GE;
	case T_EQ: return O_EQ;
	case T_NE: return O_NE;
	case '&': return O_AND;
	case '^': return O_XOR;
	}
	return O_OR;
}

static struct node *operands(int least)
{
	struct node *l = unary(), *r;
	int t, k;

	while ((k = rank(t = tok)) >= least && k) {
		next();
		r = operands(k + 1);
		if (k > 2) {
			l = binary(operator(t), l, r);
			continue;
		}
		l = condition(l);
		r = condition(r);
		k = truth(l);
		if (k >= 0 && k == (t == T_OROR))
			l = con((i32)k, &tint);
		else if (k >= 0 && truth(r) >= 0)
			l = con((i32)truth(r), &tint);
		else
			l = mk(t == T_OROR ? O_OROR : O_ANDAND, &tint, l, r);
	}
	return l;
}

struct node *conditional(void)
{
	struct node *n = operands(1), *l, *r;
	struct type *t;

	if (tok != '?')
		return n;
	next();
	n = condition(n);
	l = value(expr());
	need(':');
	r = value(conditional());
	if (isarith(l->t) && isarith(r->t))
		t = common(promote(l)->t, promote(r)->t);
	else if (l->t->k == K_PTR && isnull(r))
		t = l->t;
	else if (r->t->k == K_PTR && isnull(l))
		t = r->t;
	else if (l->t->k == K_PTR && r->t->k == K_PTR)
		t = l->t->to->k == K_VOID ? l->t : r->t;
	else if (l->t->k == K_VOID || r->t->k == K_VOID)
		t = &tvoid;
	else if (l->t->k == K_PTR && isint(r->t) || isint(l->t) && r->t->k == K_PTR) {
		warn("a pointer and an integer at the two sides of :", (char *)0);
		t = l->t->k == K_PTR ? l->t : r->t;
	} else {
		if (!same(l->t, r->t))
			error("the two sides of : have different types", (char *)0);
		t = plain(l->t);
	}
	if (t->k != K_STRUCT) {
		l = cast(l, t);
		r = cast(r, t);
	}
	if (truth(n) >= 0)
		return truth(n) ? l : r;
	return mk(O_COND, t, n, mk(O_COLON, t, l, r));
}

struct node *assignment(void)
{
	struct node *l = conditional(), *r;
	int t = tok, op;

	if (t != '=' && (t < T_ADDA || t > T_SHRA))
		return l;
	next();
	r = value(assignment());
	/* (type)x = v: the variable x gets v as a value of this type */
	if (traditional && l->op == O_CAST && isobject(l->l) && size(l->t) == size(l->l->t)) {
		r = convert(r, l->t, "an assignment");
		l = l->l;
		r = cast(r, l->t);
	}
	if (!isobject(l) || l->t->k == K_ARRAY || l->t->k == K_FUNC) {
		error("the left side is not a variable", (char *)0);
		return l;
	}
	if (t == '=')
		return mk(O_ASSIGN, plain(l->t), l, convert(r, plain(l->t), "an assignment"));
	op = t - T_ADDA + O_ADD;
	if (l->t->k == K_PTR && op <= O_SUB && isint(r->t))
		r = scale(r, l->t->to);
	else if (isarith(l->t) && isarith(r->t) && (op <= O_DIV || isint(l->t) && isint(r->t)))
		r = promote(r);
	else {
		error("a wrong type for an operator", (char *)0);
		return l;
	}
	if (l->t->q & Q_BOOL)
		return changebool(op, l, r, 0);
	l = mk(O_ASGOP, plain(l->t), l, r);
	l->sub = op;
	return l;
}

struct node *expr(void)
{
	struct node *n = assignment();

	while (tok == ',') {
		next();
		n = mk(O_COMMA, (struct type *)0, n, value(assignment()));
		n->t = n->r->t;
	}
	return n;
}

i32 constant(void)
{
	struct node *n = conditional();

	if (n->op != O_CON) {
		error("this needs a constant", (char *)0);
		return 0;
	}
	return n->v;
}
