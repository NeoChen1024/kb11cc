/* The statements, and the start of the program. */
#include "k1.h"

struct swcase {
	struct swcase *next;
	i16 v;
	int l;
};
static struct swcase *cases;	/* of the inner switch, the last one first */
static int inswitch, other;	/* its label for `default`, or 0 */
static int breakto, continueto;
static struct sym *labels;
static struct type *result;

static void statement(void);

static int target(struct name *n, int defined)
{
	if (n->label == 0) {
		n->label = newsym(n, (struct type *)0, C_LABEL);
		n->label->off = newlabel();
		n->label->next = labels;
		labels = n->label;
	}
	if (defined) {
		if (n->label->flags & F_DEFINED)
			error("the second label ", n->s);
		n->label->flags |= F_DEFINED;
	}
	return n->label->off;
}

static struct node *condition(void)
{
	struct node *n;

	need('(');
	n = value(expr());
	need(')');
	if (!isscalar(n->t))
		error("a condition needs a number or a pointer", (char *)0);
	return n;
}

static void loop(int again, int end)
{
	int b = breakto, c = continueto;

	breakto = end;
	continueto = again;
	statement();
	breakto = b;
	continueto = c;
}

static void block(void)
{
	enter();
	while (tok != '}' && tok != T_EOF)
		if (isdecl() && !(tok == T_NAME && peek() == ':'))
			localdecl();
		else
			statement();
	need('}');
	leave();
}

static void forloop(void)
{
	struct node *test = 0, *step = 0;
	int top = newlabel(), work = newlabel(), again = newlabel(), end = newlabel();

	need('(');
	enter();
	if (isdecl())
		localdecl();
	else if (!accept(';')) {
		genvoid(expr());
		need(';');
	}
	if (tok != ';')
		test = value(expr());
	need(';');
	if (tok != ')')
		step = expr();
	need(')');
	jump(top);
	label(top);
	if (test)
		gencond(test, work, end);
	else
		jump(work);
	label(work);
	loop(again, end);
	jump(again);
	label(again);
	if (step)
		genvoid(step);
	jump(top);
	label(end);
	leave();
}

static void switchstatement(void)
{
	struct swcase *outer = cases, *p;
	int o = other, i = inswitch, b = breakto, v, n = 0, table = newlabel(), end = newlabel();
	struct node *e = condition();

	if (!isint(e->t))
		error("a switch needs a whole number", (char *)0);
	v = gen(cast(e, &tint));
	jump(table);
	cases = 0;
	other = 0;
	inswitch = 1;
	breakto = end;
	statement();
	jump(end);
	label(table);
	for (p = cases; p; p = p->next)
		n++;
	fprintf(out, "sw %d %d %d\n", v, other ? other : end, n);
	for (p = cases; p; p = p->next)
		fprintf(out, "k %d %d\n", p->v, p->l);
	label(end);
	cases = outer;
	other = o;
	inswitch = i;
	breakto = b;
}

static void onestatement(void)
{
	int a, b, c;
	struct node *n;
	struct swcase *p, *q;
	struct name *name;

	switch (tok) {
	case ';':
		next();
		return;
	case '{':
		next();
		block();
		return;
	case T_IF:
		next();
		a = newlabel();
		b = newlabel();
		gencond(condition(), a, b);
		label(a);
		statement();
		if (tok == T_ELSE) {
			next();
			c = newlabel();
			jump(c);
			label(b);
			statement();
			b = c;
		}
		jump(b);
		label(b);
		return;
	case T_WHILE:
		next();
		a = newlabel();
		b = newlabel();
		c = newlabel();
		jump(a);
		label(a);
		gencond(condition(), b, c);
		label(b);
		loop(a, c);
		jump(a);
		label(c);
		return;
	case T_DO:
		next();
		a = newlabel();
		b = newlabel();
		c = newlabel();
		jump(a);
		label(a);
		loop(b, c);
		need(T_WHILE);
		jump(b);
		label(b);
		gencond(condition(), a, c);
		label(c);
		need(';');
		return;
	case T_FOR:
		next();
		forloop();
		return;
	case T_SWITCH:
		next();
		switchstatement();
		return;
	case T_CASE:
	case T_DEFAULT:
		if (!inswitch)
			error("not in a switch", (char *)0);
		a = newlabel();
		if (tok == T_CASE) {
			next();
			p = (struct swcase *)alloc((int)sizeof(struct swcase));
			p->v = (i16)constant();
			p->l = a;
			for (q = cases; q; q = q->next)
				if (q->v == p->v)
					error("the same number two times in a switch", (char *)0);
			p->next = cases;
			cases = p;
		} else {
			next();
			if (other)
				error("two defaults", (char *)0);
			other = a;
		}
		need(':');
		jump(a);
		label(a);
		statement();
		return;
	case T_BREAK:
	case T_CONTINUE:
		a = tok == T_BREAK ? breakto : continueto;
		if (a == 0)
			error("no loop here", (char *)0);
		next();
		jump(a);
		need(';');
		return;
	case T_GOTO:
		next();
		if (tok == T_NAME)
			jump(target(tokname, 0));
		next();
		need(';');
		return;
	case T_RETURN:
		next();
		n = 0;
		if (tok != ';') {
			n = value(expr());
			if (result->k == K_VOID) {
				genvoid(n);
				n = 0;
			} else
				n = convert(n, plain(result), "return");
		}
		genreturn(n);
		need(';');
		return;
	case T_NAME:
		if (peek() == ':') {
			name = tokname;
			next();
			next();
			a = target(name, 1);
			jump(a);
			label(a);
			if (tok != '}')
				statement();
			return;
		}
	}
	genvoid(expr());
	need(';');
}

static void statement(void)
{
	struct mark m;

	mark(&m);
	onestatement();
	release(&m);
}

void body(struct type *t)
{
	struct sym *p;

	result = t;
	labels = 0;
	breakto = continueto = inswitch = 0;
	need('{');
	block();
	genreturn((struct node *)0);
	for (p = labels; p; p = p->next) {
		if ((p->flags & F_DEFINED) == 0)
			error("no label ", p->name->s);
		p->name->label = 0;
	}
}

/* k1 <the output of cpp >the lines of docs/ir.md */
int main(void)
{
	int c;

	out = stdout;
	data = tmpfile();
	strs = tmpfile();
	if (data == 0 || strs == 0)
		fatal("no temporary file");
	lexinit();
	program();
	rewind(data);
	while ((c = getc(data)) != EOF)
		putc(c, out);
	rewind(strs);
	while ((c = getc(strs)) != EOF)
		putc(c, out);
	if (fflush(out) != 0 || ferror(out))
		fatal("the output is not complete");
	return errors != 0;
}
