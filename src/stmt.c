/* The statements, and the start of the program. */
#include "k1.h"

struct swcase {
	struct swcase *next;
	i32 v;
	int l;
};
static struct swcase *cases;	/* of the inner switch, the last one first */
static int inswitch, other;	/* its label for `default`, or 0 */
static int inlong;		/* its number is a long */
static int breakto, continueto;
static struct sym *labels;
static struct type *result;

static void statement(void);

static int target(struct name *n, int defined)
{
	struct sym *l;

	for (l = labels; l && l->name != n; l = l->next)
		;
	if (l == 0) {
		l = newsym(n, (struct type *)0, C_LABEL);
		l->off = newlabel();
		l->next = labels;
		labels = l;
	}
	if (defined) {
		if (l->flags & F_DEFINED)
			error("the second label ", n->s);
		l->flags |= F_DEFINED;
	}
	return l->off;
}

static int nodes(struct node *n)
{
	return n == 0 ? 0 : n->op == O_CALL ? 100 : 1 + nodes(n->l) + nodes(n->r);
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

/* The end of a loop: a small test is there a second time, so that each turn has only one jump. */
static void bottom(struct node *test, int top, int work, int end)
{
	if (test && nodes(test) <= 16)
		gencond(test, work, end);
	else
		jump(top);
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
	bottom(test, top, work, end);
	label(end);
	leave();
}

static void switchstatement(void)
{
	struct swcase *outer = cases, *p;
	int o = other, i = inswitch, b = breakto, v, n = 0, table = newlabel(), end = newlabel();
	struct node *e = condition();
	int wide = inlong;

	if (!isint(e->t))
		error("a switch needs a whole number", (char *)0);
	inlong = e->t->k >= K_LONG && e->t->k <= K_ULONG;
	v = gen(cast(e, inlong ? &tlong : &tint));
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
	if (inlong) {
		for (p = cases; p; p = p->next)
			gencase(v, p->v, p->l);
		jump(other ? other : end);
	} else {
		fprintf(out, "sw %d %d %d\n", v, other ? other : end, n);
		for (p = cases; p; p = p->next)
			fprintf(out, "k %d %d\n", (int)p->v, p->l);
	}
	inlong = wide;
	label(end);
	cases = outer;
	other = o;
	inswitch = i;
	breakto = b;
}

static void onestatement(void)
{
	int a, b, c, again;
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
		n = condition();
		gencond(n, b, c);
		label(b);
		again = newlabel();
		loop(again, c);
		jump(again);
		label(again);
		bottom(n, a, b, c);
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
			p->v = constant();
			if (!inlong)
				p->v = (i16)p->v;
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
	for (p = labels; p; p = p->next)
		if ((p->flags & F_DEFINED) == 0)
			error("no label ", p->name->s);
}

/* k1 <the output of cpp >the lines of docs/ir.md */
int main(int argc, char **argv)
{
	int c;

	if (argc > 1 && strcmp(argv[1], "-traditional") == 0)
		traditional = 1;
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
