/* The statements, and the start of the program. */
#include "k1.h"
#include "irfile.h"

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
static int depth, loops;		/* statements and loops around this one */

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
			error("the second label ", textof(n));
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
	loops++;
	statement();
	loops--;
	breakto = b;
	continueto = c;
}

static int closing;		/* the line of the last } */

static void block(void)
{
	enter();
	while (tok != '}' && tok != T_EOF)
		if (isdecl() && !(tok == T_NAME && peek() == ':')) {
			genline(tokline);
			localdecl();
		} else
			statement();
	closing = tokline;
	need('}');
	leave();
}

/* The end of a loop: a small test is there a second time, so that each turn has only one jump. */
static void bottom(struct node *test, int top, int work, int end)
{
	if (test && nodes(test) <= 8)
		gencond(test, work, end);
	else
		jump(top);
}

static void forloop(void)
{
	struct node *test = 0, *step = 0;
	int top = newlabel(), work = newlabel(), again = newlabel(), end = newlabel(), line = tokline;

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
	genline(line);
	if (step)
		genvoid(step);
	bottom(test, top, work, end);
	label(end);
	leave();
}

/*
 * The jump for the cases from p on to the one before `end`; there are n. Many cases become two halves, so that the optimizer
 * can cut the function between them.
 */
#define MANY 64
static void choose(int v, struct swcase *p, int n, int no)
{
	struct swcase *q;
	int k, low, high;

	between(depth, loops);
	if (n > MANY) {
		for (q = p, k = 0; k < n / 2; k++)
			q = q->next;
		low = newlabel();
		high = newlabel();
		genless(v, (int)q->v, low, high);
		label(low);
		choose(v, p, k, no);
		label(high);
		choose(v, q, n - k, no);
		return;
	}
	genswitch(v, no, n);
	for (; n > 0; n--, p = p->next) {
		putop(X_CASE);
		putnums((int)p->v, p->l);
	}
}

static struct swcase *sorted(struct swcase *p)
{
	struct swcase *all = 0, **q, *next;

	for (; p; p = next) {
		next = p->next;
		for (q = &all; *q && (*q)->v < p->v; q = &(*q)->next)
			;
		p->next = *q;
		*q = p;
	}
	return all;
}

static void switchstatement(void)
{
	struct swcase *outer = cases, *p;
	int o = other, i = inswitch, b = breakto, v, n = 0, table = newlabel(), end = newlabel(), line = tokline;
	struct node *e = condition();
	int wide = inlong;

	if (e->t->k == K_PTR)
		only("a switch with a pointer", (char *)0);
	else if (!isint(e->t))
		error("a switch needs a whole number", (char *)0);
	inlong = e->t->k >= K_LONG && e->t->k <= K_ULONG;
	v = genkeep(cast(e, inlong ? &tlong : &tint));
	jump(table);
	cases = 0;
	other = 0;
	inswitch = 1;
	breakto = end;
	statement();
	jump(end);
	label(table);
	genline(line);
	for (p = cases; p; p = p->next)
		n++;
	if (inlong) {
		for (p = cases; p; p = p->next)
			gencase(v, p->v, p->l);
		jump(other ? other : end);
	} else {
		choose(v, n > MANY ? sorted(cases) : cases, n, other ? other : end);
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
	int a, b, c, again, line = tokline;
	struct node *n;
	struct swcase *p, *q;
	struct name *name;

	switch (tok) {
	case ';':
		next();
		return;
	case T_ASM:
		genasm();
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
		genline(line);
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
		line = tokline;
		need(T_WHILE);
		jump(b);
		label(b);
		genline(line);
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

	between(++depth, loops);
	mark(&m);
	genline(tokline);
	onestatement();
	release(&m);
	depth--;
}

void body(struct type *t)
{
	struct sym *p;

	result = t;
	labels = 0;
	breakto = continueto = inswitch = depth = loops = 0;
	need('{');
	block();
	genline(closing);
	genreturn((struct node *)0);
	for (p = labels; p; p = p->next)
		if ((p->flags & F_DEFINED) == 0)
			error("no label ", textof(p->name));
}

/* k1 <the output of cpp >the items of docs/ir.md */
int main(int argc, char **argv)
{
	int c;
	/*
	 * On a PDP-11 the stack has 8 KiB in any case, and the rest of the memory is for the names of large headers. So the
	 * buffers are here. Those of stdio would be larger.
	 */
	char buffers[2][256], strings[STRMAX];

	for (c = 1; c < argc; c++)
		if (strcmp(argv[c], "-trad") == 0)
			traditional = 1;
		else if (strcmp(argv[c], "-vol") == 0)
			written = 1;
		else if (argv[c][1] == 'g') {
			debugging = 1;
			placing = argv[c][2] == '0';
		}
	strbuf = strings;
	xout = stdout;
	data = tmpfile();
	strs = tmpfile();
	if (data == 0 || strs == 0)
		fatal("no temporary file");
	setvbuf(data, buffers[0], _IOFBF, sizeof buffers[0]);
	setvbuf(strs, buffers[1], _IOFBF, sizeof buffers[1]);
	lexinit();
	program();
	rewind(data);
	while ((c = getc(data)) != EOF)
		putc(c, stdout);
	rewind(strs);
	while ((c = getc(strs)) != EOF)
		putc(c, stdout);
	fclose(data);		/* exit() must not find the buffers of this function */
	fclose(strs);
	if (fflush(stdout) != 0 || ferror(stdout))
		fatal("the output is not complete");
	return errors != 0;
}
