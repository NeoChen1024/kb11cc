/* The types, and the names in the blocks. */
#include "k1.h"

struct type tbool = {K_UCHAR, Q_BOOL}, tchar = {K_CHAR}, tuchar = {K_UCHAR}, tshort = {K_SHORT}, tushort = {K_USHORT}, tint = {K_INT}, tuint = {K_UINT},
	tlong = {K_LONG}, tulong = {K_ULONG}, tfloat = {K_FLOAT}, tdouble = {K_DOUBLE}, tvoid = {K_VOID};
struct type *basic[] = {
	&tchar, &tuchar, &tshort, &tushort, &tint, &tuint, &tlong, &tulong, &tfloat, &tdouble, &tvoid
};
static char sizes[] = {1, 1, 2, 2, 2, 2, 4, 4, 4, 8, 1, 2};

struct type *newtype(int k, struct type *to)
{
	struct type *t = (struct type *)alloc((int)sizeof(struct type));

	t->k = k;
	t->to = to;
	return t;
}

/* Headers have many types that are the same. */
#define KNOWN 64
static struct type *types[KNOWN];

static struct type **placeof(struct type *t)
{
	unsigned h = ((unsigned)((char *)t->to - (char *)0) >> 1) + t->k * 5 + t->q;
	struct param *p;

	if (t->k == K_FUNC)
		for (p = t->u.arg; p; p = p->next)
			h = h * 3 + ((unsigned)((char *)p->type - (char *)0) >> 1);
	else
		h += t->u.n * 3;
	return &types[h & KNOWN - 1];
}

struct type *known(struct type *t)
{
	struct type *o = *placeof(t);
	struct param *p, *q;

	if (o == 0 || o->k != t->k || o->q != t->q || o->to != t->to)
		return 0;
	if (o->k != K_FUNC)
		return o->u.tag == t->u.tag ? o : 0;
	for (p = o->u.arg, q = t->u.arg; p && q; p = p->next, q = q->next)
		if (p->type != q->type)
			return 0;
	return p == q ? o : 0;
}

struct type *shared(struct type *t)
{
	struct type *o = known(t);

	if (o) {
		unalloc((char *)t, (int)sizeof(struct type));
		return o;
	}
	if (!inblock)
		*placeof(t) = t;
	return t;
}

/* A type has only one pointer type, except for those with a const or volatile of their own. */
struct type *ptrto(struct type *t)
{
	int keep = inblock;

	if (t->ptr == 0) {
		/* t can live longer than this function */
		inblock = 0;
		t->ptr = newtype(K_PTR, t);
		inblock = keep;
	}
	return t->ptr;
}

/* The type without const and volatile. */
struct type *plain(struct type *t)
{
	struct type *u;

	if ((t->q & (Q_CONST | Q_VOLATILE)) == 0)
		return t;
	if (t->k <= K_VOID)
		return t->q & Q_BOOL ? &tbool : basic[t->k];
	u = newtype(t->k, t->to);
	*u = *t;
	u->ptr = 0;
	u->q &= ~(Q_CONST | Q_VOLATILE);
	return u;
}

u16 size(struct type *t)
{
	switch (t->k) {
	case K_ARRAY:
		return t->u.n * size(t->to);
	case K_FUNC:
		return 1;
	case K_STRUCT:
		if ((t->u.tag->flags & F_DEFINED) == 0)
			error("the contents of this structure are not known", (char *)0);
		return t->u.tag->off;
	}
	return sizes[t->k];
}

int align(struct type *t)
{
	while (t->k == K_ARRAY)
		t = t->to;
	return t->k <= K_UCHAR ? 1 : 2;
}

/* If two types are the same, without a look at the const and volatile of the outer one. */
int same(struct type *a, struct type *b)
{
	struct param *p, *q;

	if (a == b)
		return 1;
	if (a->k != b->k || (a->q ^ b->q) & Q_BOOL)
		return 0;
	switch (a->k) {
	case K_PTR:
		return same(a->to, b->to);
	case K_ARRAY:
		return (a->u.n == b->u.n || a->u.n == 0 || b->u.n == 0) && same(a->to, b->to);
	case K_STRUCT:
		return a->u.tag == b->u.tag;
	case K_FUNC:
		if (!same(a->to, b->to))
			return 0;
		if ((a->q | b->q) & Q_OLD)
			return 1;
		for (p = a->u.arg, q = b->u.arg; p && q; p = p->next, q = q->next)
			if (!same(p->type, q->type))
				return 0;
		return p == q;
	}
	return 1;
}

struct type *wider(struct type *t)
{
	return t->k == K_USHORT || t->k == K_UCHAR && traditional ? &tuint : &tint;
}

int letter(struct type *t)
{
	return t->k <= K_PTR ? "buwwwwllfd?w"[t->k] : 'm';
}

int class(struct type *t)
{
	return t->k <= K_PTR ? "wwwwwwllddvw"[t->k] : t->k == K_STRUCT ? 'm' : 'w';
}

/* ---- The blocks ---- */

int level;
unsigned nmembers;

/* ---- The members of the structures ---- */

#define MEMBERPAGE 512
#define MEMBERFRAMES 8
#define PER (MEMBERPAGE / (int)sizeof(struct member))	/* in a page */
static struct tmpmem *table;	/* with its frames, from the first member */

struct member *memberof(unsigned k, int changes)
{
	static unsigned page = 0177777;
	static char *frame;

	/* the frame of the last call stays until the next call: only a change needs tmpmem_get() for it again */
	k--;
	if (k / PER != page || changes) {
		if ((frame = tmpmem_get(table, (unsigned long)(k / PER), changes)) == 0)
			fatal("cannot use the file for the members");
		page = k / PER;
	}
	return (struct member *)frame + k % PER;
}

unsigned newmember(struct member *m)
{
	if (table == 0) {
		if ((table = (struct tmpmem *)malloc(sizeof(struct tmpmem) + MEMBERFRAMES * MEMBERPAGE)) == 0)
			fatal("no memory");
		tmpmem_init(table, (char *)(table + 1), MEMBERPAGE, MEMBERFRAMES);
	}
	if (nmembers == 0177777)
		fatal("too many members");
	*memberof(++nmembers, 1) = *m;
	return nmembers;
}

struct sym *fieldsym(struct member *m)
{
	struct sym *s = (struct sym *)nalloc((int)sizeof(struct sym));

	s->name = m->name;
	s->type = m->type;
	s->sc = C_MEMBER;
	s->off = m->off;
	s->bits_ = m->bits;
	s->bit_ = m->bit;
	return s;
}
static struct sym *block;	/* the names of this block */
static struct sym *tags[16];	/* the last one first, in 16 lists */
#define TAGS(n) (&tags[(unsigned)((char *)(n) - (char *)0) >> 1 & 15])
static struct sym *blocks[40];

void enter(void)
{
	if (level >= 39)
		fatal("too many blocks");
	blocks[level++] = block;
	block = 0;
}

struct sym *inner;

void leave(void)
{
	struct sym *s;

	if (placing)
		showplaces(block);
	for (; (s = block) != 0; ) {
		block = s->next;
		if (s->sc != C_TAG)
			s->name->sym = s->outer;
		else {
			*TAGS(s->name) = s->outer;
			if (level > 1) {
				s->next = inner;
				inner = s;
			}
		}
	}
	block = blocks[--level];
}

struct sym *filenames(void)
{
	return block;
}

struct sym *newsym(struct name *n, struct type *t, int sc)
{
	struct sym *s = (struct sym *)0;
	char *end = (char *)&s->mem;

	if (level == 0 && (sc <= C_TYPEDEF || sc == C_WORD))
		end = (char *)&s->off;
	s = (struct sym *)alloc(sc == C_TAG ? (int)sizeof(struct sym) : (int)(end - (char *)0));
	s->name = n;
	s->type = t;
	s->sc = sc;
	s->level = level;
	return s;
}

struct sym *tagof(struct name *n)
{
	struct sym *s;

	for (s = *TAGS(n); s && s->name != n; s = s->outer)
		;
	return s;
}

/* Puts a name into this block. C_TAG has names of its own. */
struct sym *declare(struct name *n, struct type *t, int sc)
{
	struct sym *s = newsym(n, t, sc);

	if (sc == C_TAG) {
		s->outer = *TAGS(n);
		*TAGS(n) = s;
	} else {
		if (level)
			s->outer = n->sym;
		n->sym = s;
	}
	s->next = block;
	block = s;
	return s;
}
