/*
 * The types for a debugger (-g): the lines of docs/debug.md. A structure is in the table if this file uses one of its members, or if a
 * variable, an argument or another structure of the table has it in its type.
 */
#include "k1.h"
#include "irfile.h"

int placing;
static int hashing;
static u16 hash[2];

static void out(int c)
{
	if (hashing) {
		hash[0] = hash[0] * 33 ^ c;
		hash[1] = hash[1] * 31 + c;
	} else
		putop(c);
}

static void text(char *s)
{
	while (*s)
		out(*s++);
}

static void number(u16 n)
{
	if (n > 9)
		number(n / 10);
	out('0' + n % 10);
}

static void start(int kind)
{
	out(X_TYPE);
	out(kind);
}

static void type(struct type *t);

static void fields(unsigned k)
{
	struct member m;	/* type() can take other members from the table */

	for (; k; k = m.next) {
		m = *memberof(k, 0);
		start('m');
		number((u16)m.off);
		if (m.bits) {
			out(':');
			number(m.bit);
			out(':');
			number(m.bits);
		}
		out(' ');
		text(textof(m.name));
		out(' ');
		type(m.type);
		out(0);
	}
}

/* The rest of a line. A structure without a tag has its members in the next lines, up to `}`. */
static void type(struct type *t)
{
	struct sym *tag;

	for (; t->k == K_PTR || t->k == K_ARRAY || t->k == K_FUNC; t = t->to)
		if (t->k == K_ARRAY) {
			out('[');
			number(t->u.n);
			out(';');
		} else
			out(t->k == K_PTR ? '*' : '(');
	if (t->k != K_STRUCT) {
		out("cChHiIlLfdv"[t->k]);
		return;
	}
	tag = t->u.tag;
	if (tag->name) {
		tag->flags |= F_SHOW;
		out(tag->flags & F_UNION ? 'U' : 'S');
		text(textof(tag->name));
		return;
	}
	out(tag->flags & F_UNION ? '<' : '{');
	out(0);
	fields(tag->mem);
	start('}');
}

/* The structures of a block with F_SHOW. One can need another one. */
void structures(struct sym *block)
{
	struct sym *s;
	int more;

	do {
		more = 0;
		for (s = block; s; s = s->next) {
			if (s->sc != C_TAG || (s->flags & (F_SHOW | F_SHOWN | F_DEFINED)) != (F_SHOW | F_DEFINED))
				continue;
			s->flags |= F_SHOWN;
			more = 1;
			/* kld needs to see at the first line if it has this structure already */
			hash[0] = hash[1] = 0;
			hashing = 1;
			fields(s->mem);
			hashing = 0;
			start(s->flags & F_UNION ? 'u' : 's');
			number((u16)s->off);
			out(' ');
			number(hash[0]);
			out(':');
			number(hash[1]);
			out(' ');
			text(textof(s->name));
			out(0);
			fields(s->mem);
		}
	} while (more);
}

/* kld drops a `v` that another object has too. A static variable can have the type of a structure that only this file has. */
static void named(int kind, struct sym *s, struct type *t)
{
	start(kind);
	text(textof(s->name));
	out(' ');
	type(t);
	out(0);
}

void showfunction(struct sym *f, struct type *t)
{
	struct param *p;
	struct sym *s;

	named('f', f, t->to);
	for (p = t->u.arg; p && p->name; p = p->next) {
		s = p->name->sym;
		start('a');
		number((u16)s->off);
		out(' ');
		text(textof(s->name));
		out(' ');
		type(s->type);
		out(0);
	}
}

/* The variables of a block inside of a function. k3 knows their places. */
void showplaces(struct sym *s)
{
	for (; s; s = s->next)
		if (s->sc == C_AUTO) {
			putop(X_PLACE);
			putnum(s->off);
			text(textof(s->name));
			out(' ');
			type(s->type);
			out(0);
		}
}

/* At the end of the file */
void showfile(struct sym *block)
{
	struct sym *s;

	start('e');
	out(0);
	for (s = block; s; s = s->next)
		if (s->sc <= C_STATIC && s->type->k != K_FUNC && s->flags & (F_DEFINED | F_TENTATIVE | F_SEEN))
			named(s->flags & F_GLOBAL ? 'v' : 'w', s, s->type);
	structures(block);
}
