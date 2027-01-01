/* kdb: expressions of C, and the values that they show. They change nothing. */
#include "kdb.h"

#define ELEMENTS 64		/* of an array, and characters of a string, that `p` shows */
#define CHARACTERS 200
#define DEPTH 6			/* structures in structures */

struct val {
	struct type t;
	u8 memory;		/* it is at `at`. Else it is a number */
	u8 low, bits;		/* of a bit field */
	u16 at;
	i32 n;
	double d;
};

/* ---- The call whose names are known ---- */

int frame;
static int current = -1, then;	/* the call of these, and its moment */
static struct call now;		/* with the arguments in `args` */
static struct type scope;	/* the context */
static int infunction, regs;	/* the words of its arguments that came in registers */
static int starts;		/* it did nothing yet, so they are still there */
static struct place home;	/* its start */

void setframe(int n)
{
	struct call c, next;
	struct place p;
	struct line l;
	char *name;
	int k;

	frame = n;
	current = -1;
	scope.stars = 0;
	scope.basic = 'i';
	scope.part = -1;
	scope.func = 0;
	infunction = 0;
	if (n < 0)
		fail("`bt` has no such call", "");
	if (!alive)
		return;
	firstcall(&c);
	for (k = 0; ; k++) {
		now = c;
		next = c;
		if (!nextcall(&next)) {
			next.args = 0;
			if (k < n) {
				frame = 0;
				fail("`bt` has no such call", "");
			}
		}
		if (k == n)
			break;
		c = next;
	}
	now.args = next.args;
	incall(&now, &p);
	name = function(&p);
	starts = n == 0 && name && p.at == fstart.at;
	home = fstart;
	if (name && *name == '_' && nparts && findfunction(name + 1, fnumber, &scope))
		infunction = 1;
	regs = lineat(&p, &l) ? l.regs : 0;
	current = n;
	then = moment;
}

static void needscope(void)
{
	if (current != frame || then != moment || !alive)
		setframe(frame);
}

/* ---- Values ---- */

static i32 cut(int kind, i32 n)
{
	switch (kind) {
	case 'c':
		return n & 0200 ? n | ~0377L : n & 0377;
	case 'C':
		return n & 0377;
	case 'h': case 'i':
		return (i16)n;
	case 'l': case 'L':
		return n;
	}
	return (u16)n;
}

static void setnumber(struct val *v, int kind, i32 n)
{
	v->t.stars = 0;
	v->t.basic = kind;
	v->memory = v->bits = 0;
	v->n = cut(kind, n);
}

/* The number of a value. 0: it has none, and `why` says why. */
static char *why;

static int load(struct val *v)
{
	union {
		u16 w[4];
		double d;
		float f;
	} x;
	int k, count, kind = kindof(&v->t);

	if (!v->memory)
		return 1;
	if (kind == 'S' || kind == 'v') {
		why = kind == 'S' ? "a structure is no number" : "no type is known: use a cast, for example *(int *)&NAME";
		return 0;
	}
	if (kind == '[' || kind == '(') {
		v->n = v->at;
		return 1;
	}
	count = kind == 'd' ? 4 : kind == 'f' || kind == 'l' || kind == 'L' ? 2 : 1;
	for (k = 0; k < count; k++)
		if (!peek((u16)(v->at + 2 * k), &x.w[k])) {
			why = "no memory";
			return 0;
		}
	if ((kind == 'd' || kind == 'f') && (x.w[0] & 0177600) == 0100000) {
		why = "no number for the floating point";	/* an instruction that reads it ends kdb */
		return 0;
	}
	if (kind == 'd')
		v->d = x.d;
	else if (kind == 'f')
		v->d = x.f;
	else if (v->bits)
		v->n = x.w[0] >> v->low & (u16)((1L << v->bits) - 1);
	else if (count == 2)
		v->n = (i32)x.w[0] << 16 | x.w[1];
	else if (kind == 'c' || kind == 'C')
		v->n = cut(kind, (i32)(x.w[0] >> (v->at & 1) * 8));
	else
		v->n = cut(kind, (i32)x.w[0]);
	return 1;
}

static i32 integer(struct val *v)
{
	int kind = kindof(&v->t);

	if (!load(v))
		fail(why, "");
	if (kind == 'd' || kind == 'f')
		fail("only integers have operators here", "");
	return v->n;
}

static int points(struct val *v)
{
	int kind = kindof(&v->t);

	return kind == '*' || kind == '[';
}

static i32 elementsize(struct val *v)
{
	struct type t;
	i32 n;
	int kind;

	t = v->t;
	target(&t);
	kind = kindof(&t);
	n = kind == 'v' || kind == '(' ? 1 : sizeoftype(&t);
	if (n <= 0)
		fail("the size is not known: ", typetext(&t));
	return n;
}

static void star(struct val *v)
{
	int kind = kindof(&v->t);

	if (kind == '(')
		return;
	if (kind == 'i' || kind == 'I') {	/* the address of a word */
		v->at = integer(v);
		basic(&v->t, 'i');
	} else {
		if (kind != '*' && kind != '[')
			fail("no pointer: ", typetext(&v->t));
		v->at = integer(v);
		target(&v->t);
	}
	v->memory = 1;
	v->bits = 0;
}

static void member(struct val *v, char *name)
{
	struct member m;

	if (kindof(&v->t) != 'S')
		fail("no members: ", typetext(&v->t));
	if (members(&v->t) == 0)
		fail("the members are not known: ", typetext(&v->t));
	if (!findmember(&v->t, name, &m, 0))
		fail("no such member: ", name);
	v->at += m.place;
	v->t = m.type;
	v->low = m.low;
	v->bits = m.bits;
}

i32 memberof(struct type *t, u16 at, char *name)
{
	struct val v;

	v.t = *t;
	v.memory = 1;
	v.bits = 0;
	v.at = at;
	member(&v, name);
	return integer(&v);
}

/* ---- The names ---- */

/* The value of an argument or a variable of the function. 0: it is not known. */
static int argument(struct val *v, struct member *m, int local)
{
	int place = local ? m->place : m->place - 2 * regs;

	v->bits = 0;
	v->memory = 1;
	v->at = (local ? now.r5 : now.args) + place;
	if (local)
		return 1;
	if (now.args == 0)
		return 0;
	if (place >= 0)
		return 1;
	if (!starts)
		return 0;
	v->memory = 0;			/* at the start of the function, it is still there */
	v->n = cut(kindof(&m->type), (i32)reg[place / 2 + regs]);
	return 1;
}

static void byname(struct val *v, char *name)
{
	static char *registers[] = { "r0", "r1", "r2", "r3", "r4", "r5", "sp", "pc", "ps" };
	struct member m;
	struct symbol s;
	struct place p;
	i32 at = 0;
	int k, local;

	v->bits = 0;
	v->memory = 1;
	needscope();
	if (infunction)
		while (at = nextvariable(at, &scope, &m, &local))
			if (strcmp(m.name, name) == 0) {
				v->t = m.type;
				if (argument(v, &m, local))
					return;
				fail(now.args ? "this argument came in a register, which can have something else now: " :
				    "the place of the arguments is not known", now.args ? name : "");
			}
	if (finddata(name, infunction ? &home : (struct place *)0, &s)) {
		v->at = s.value;
		if (!findvariable(name, &scope, &v->t)) {
			v->t = scope;
			basic(&v->t, 'v');
		}
		return;
	}
	if (findcode(name, &p)) {
		v->at = p.at;
		/* as in the program: a function in an overlay has the address of its thunk */
		if (p.ov && findsymbol(name, 0, &s) && thunk(s.value, &p))
			v->at = s.value;
		functiontype(name, &scope, &v->t);
		return;
	}
	for (k = 0; k < 9; k++)
		if (alive && strcmp(registers[k], name) == 0) {
			v->t = scope;
			setnumber(v, 'I', (i32)(k < 8 ? reg[k] : ps));
			return;
		}
	fail("no such name: ", name);
}

/* ---- The operators ---- */

static char *s;			/* the rest of the expression */

static void blanks(void)
{
	while (*s == ' ' || *s == '\t')
		s++;
}

static int accept(char *text)
{
	int n = strlen(text);

	if (strncmp(s, text, n))
		return 0;
	s += n;
	blanks();
	return 1;
}

static void need(char *text)
{
	if (!accept(text))
		fail(text, *s ? " expected before the rest" : " expected at the end");
}

static int letter(int c)
{
	return c >= 'a' && c <= 'z' || c >= 'A' && c <= 'Z' || c == '_' || c >= '0' && c <= '9';
}

static char *word(void)
{
	static char text[MAXNAME];
	int k = 0;

	while (letter(*s)) {
		if (k < MAXNAME - 1)
			text[k++] = *s;
		s++;
	}
	text[k] = 0;
	blanks();
	return text;
}

/* A type in parentheses. 0: it is none, and nothing is read. */
static int cast(struct type *t)
{
	static char *names[] = { "char", "short", "int", "long", "float", "double", "void", "unsigned", "struct", "union" };
	char *begin = s, *before, *w;
	int k, no_sign = 0, kind = 0;

	*t = scope;
	for (;;) {
		before = s;
		w = word();
		for (k = 0; k < 10 && strcmp(w, names[k]); k++)
			;
		if (k == 10) {
			s = before;
			break;
		}
		if (k >= 8) {
			w = word();
			if (!findtag(w, &scope, t))
				fail("no such structure: ", w);
			kind = 's';
		} else if (k == 7)
			no_sign = 1;
		else if (k != 2 || !kind)
			kind = "chilfdv"[k == 2 ? 2 : k == 1 ? 1 : k];
	}
	if (!kind && !no_sign) {
		s = begin;
		return 0;
	}
	if (kind != 's') {
		if (!kind)
			kind = 'i';
		basic(t, no_sign && kind != 'f' && kind != 'd' && kind != 'v' ? kind - 'a' + 'A' : kind);
	}
	while (accept("*"))
		t->stars++;
	need(")");
	return 1;
}

static void binary(struct val *v, int level);

static void constant(struct val *v)
{
	u32 n = 0;
	int base = 10, k, big;

	if (*s == '\'') {
		s++;
		n = *s ? *s++ : 0;
		if (n == '\\') {
			n = *s ? *s++ : 0;
			if (n >= '0' && n <= '7')
				for (n -= '0', k = 0; k < 2 && *s >= '0' && *s <= '7'; k++)
					n = n * 8 + *s++ - '0';
			else
				n = n == 'n' ? '\n' : n == 't' ? '\t' : n == 'r' ? '\r' : n == 'b' ? '\b' : n;
		}
		need("'");
		setnumber(v, 'i', (i32)n);
		return;
	}
	if (*s == '0') {
		base = 8;
		s++;
		if (*s == 'x' || *s == 'X') {
			base = 16;
			s++;
		}
	}
	for (;; s++) {
		k = *s >= '0' && *s <= '9' ? *s - '0' : *s >= 'a' && *s <= 'f' ? *s - 'a' + 10 : *s >= 'A' && *s <= 'F' ? *s - 'A' + 10 : 99;
		if (k >= base)
			break;
		n = n * base + k;
	}
	for (big = 0; *s == 'l' || *s == 'L' || *s == 'u' || *s == 'U'; s++)
		big |= *s == 'u' || *s == 'U' ? 2 : 1;
	if (letter(*s) || *s == '.')
		fail("no number of C: ", s);
	if (big & 2)
		k = big & 1 || n > 65535L ? 'L' : 'I';
	else
		k = (i32)n < 0 ? 'L' : big || n > 65535L || n > 32767 && base == 10 ? 'l' : n > 32767 ? 'I' : 'i';
	setnumber(v, k, (i32)n);
	blanks();
}

/* The type of an operation with these sides: that of the larger one, and unsigned if one is. */
static int common(struct val *a, struct val *b)
{
	static char order[] = "ichCHI*[(lL";	/* the first four become int, and the next five unsigned */
	char *x = strchr(order, kindof(&a->t)), *y = strchr(order, kindof(&b->t));
	char *most = x == 0 || y && y > x ? y : x;

	return most == 0 || most < order + 4 ? 'i' : most < order + 9 ? 'I' : *most;
}

static void unary(struct val *v)
{
	struct type t;
	i32 n;
	int c = *s, kind;

	v->t = scope;
	if (c == '*' || c == '-' || c == '~' || c == '!') {
		s++;
		if (c == '-' && *s == '-')
			fail("no operator of `p`: --", "");
		blanks();
		unary(v);
		if (c == '*') {
			star(v);
			return;
		}
		n = integer(v);
		setnumber(v, c == '!' ? 'i' : common(v, v), c == '-' ? -n : c == '~' ? ~n : (i32)(n == 0));
		return;
	}
	if (c == '&') {
		s++;
		if (*s == '&')
			fail("no operator of `p`: &&", "");
		blanks();
		unary(v);
		if (!v->memory || v->bits)
			fail("& of something without an address", "");
		v->n = v->at;
		v->memory = 0;
		v->t.stars++;
		return;
	}
	if (accept("(")) {
		if (cast(&t)) {
			unary(v);
			kind = kindof(&t);
			if (kind == 'S' || kind == 'v')
				fail("no value has this type. For a structure, use *(struct NAME *)ADDRESS", "");
			if (!load(v))
				fail(why, "");
			c = kindof(&v->t);
			if (kind == 'f' || kind == 'd') {
				if (c == 'L')
					v->d = (u32)v->n >> 1, v->d = v->d * 2 + (v->n & 1);
				else if (c != 'f' && c != 'd')
					v->d = v->n;
				if (kind == 'f')
					v->d = (float)v->d;
			} else {
				if (c == 'f' || c == 'd')
					v->n = v->d >= 2147483648.0 ? (i32)(v->d - 2147483648.0) ^ 0x80000000L : (i32)v->d;
				v->n = cut(kind, v->n);
			}
			v->t = t;
			v->memory = v->bits = 0;
			return;
		}
		binary(v, 0);
		need(")");
	} else if (c >= '0' && c <= '9' || c == '\'')
		constant(v);
	else if (strncmp(s, "sizeof", 6) == 0 && !letter(s[6])) {
		char *begin;

		s += 6;
		blanks();
		begin = s;
		if (!accept("(") || !cast(&t)) {
			s = begin;
			unary(v);
			t = v->t;
		}
		n = sizeoftype(&t);
		if (n < 0)
			fail("the size is not known: ", typetext(&t));
		v->t = scope;
		setnumber(v, 'I', n);
	} else {
		if (!letter(c))
			fail(c ? "a name or a number expected: " : "the expression is not complete", s);
		byname(v, word());
	}
	for (;;) {
		if (accept("[")) {
			struct val k;

			binary(&k, 0);
			need("]");
			if (!points(v))
				fail("no array: ", typetext(&v->t));
			n = elementsize(v) * integer(&k);
			star(v);
			v->at += (u16)n;
		} else if (accept("->")) {
			if (points(v))
				star(v);
			member(v, word());
		} else if (*s == '.' && letter(s[1])) {
			s++;
			member(v, word());
		} else
			return;
	}
}

/* The operators with two sides, the weakest first. In each text, the longer ones come before their start. */
static char *levels[] = { "|", "^", "&", "== !=", "<= >= < >", "<< >>", "+ -", "* / %" };

static int operator(int level)		/* its first character, or that with the bit 7 if it has two; 0: none */
{
	char *o = levels[level];
	int two;

	if (*s == '+' && s[1] == '+' || *s == '-' && s[1] == '-' || *s == '&' && s[1] == '&' || *s == '|' && s[1] == '|')
		fail("no operator of `p`: ", s);
	for (; *o; o += two + 1, o += *o == ' ') {
		two = o[1] && o[1] != ' ';
		if (*s != *o || two && s[1] != o[1])
			continue;
		if (!two && (*s == '<' || *s == '>') && s[1] == *s)
			return 0;
		two = *o | two << 7;
		s += two >> 7 ? 2 : 1;
		blanks();
		return two;
	}
	return 0;
}

static void binary(struct val *v, int level)
{
	struct val w;
	int o, left, right, kind;
	i32 a, b;

	if (level == 8) {
		unary(v);
		return;
	}
	binary(v, level + 1);
	while (o = operator(level)) {
		binary(&w, level + 1);
		a = integer(v);
		b = integer(&w);
		left = points(v);
		right = points(&w);
		if (o == '+' && left && right)
			fail("the sum of two pointers", "");
		if ((o == '+' || o == '-') && (left || right)) {
			if (o == '-' && left && right) {
				a = (a - b) / elementsize(v);
				setnumber(v, 'i', a);
				continue;
			}
			if (o == '-' && right)
				fail("a number minus a pointer", "");
			if (right) {
				a = b + a * elementsize(&w);
				*v = w;
			} else
				a += (o == '-' ? -b : b) * elementsize(v);
			if (kindof(&v->t) == '[') {
				target(&v->t);
				v->t.stars++;
			}
			v->n = (u16)a;
			v->memory = v->bits = 0;
			continue;
		}
		o &= 0377;
		kind = common(v, level == 5 ? v : &w);	/* a shift has the type of its left side */
		a = cut(kind, a);
		if (level != 5)
			b = cut(kind, b);
		if ((o == '/' || o == '%') && b == 0)
			fail("a division by 0", "");
		switch (o) {
		case '|': a |= b; break;
		case '^': a ^= b; break;
		case '&': a &= b; break;
		case '=' | 0200: a = a == b; kind = 'i'; break;
		case '!' | 0200: a = a != b; kind = 'i'; break;
		case '<' | 0200:
			if (level == 5)
				a <<= (int)b & 31;
			else
				a = kind == 'L' ? (u32)a <= (u32)b : a <= b, kind = 'i';
			break;
		case '>' | 0200:
			if (level == 5)
				a = kind == 'L' ? (i32)((u32)a >> ((int)b & 31)) : a >> ((int)b & 31);
			else
				a = kind == 'L' ? (u32)a >= (u32)b : a >= b, kind = 'i';
			break;
		case '<': a = kind == 'L' ? (u32)a < (u32)b : a < b; kind = 'i'; break;
		case '>': a = kind == 'L' ? (u32)a > (u32)b : a > b; kind = 'i'; break;
		case '+': a += b; break;
		case '-': a -= b; break;
		case '*': a *= b; break;
		case '/': a = kind == 'L' ? (i32)((u32)a / (u32)b) : a / b; break;
		case '%': a = kind == 'L' ? (i32)((u32)a % (u32)b) : a % b; break;
		}
		v->t = scope;
		setnumber(v, kind, a);
	}
}

static void evaluate(struct val *v, char *text)
{
	needscope();
	s = text;
	blanks();
	binary(v, 0);
	if (*s)
		fail("an operator expected: ", s);
}

/* ---- The text of a value ---- */

static void character(int c)
{
	c &= 0377;
	if (c >= ' ' && c < 0177)
		printf("'%c'", c);
	else
		printf("'\\%o'", c);
}

/* The text in the memory, up to its end or `size` characters. A pointer (`all`) shows it behind a blank, and only if all is text. */
static int string(u16 at, u16 size, int all)
{
	u16 k, w;
	int c, turn;

	for (turn = all ? 0 : 1; turn < 2; turn++) {
		if (turn)
			printf(all ? " \"" : "\"");
		for (k = 0; k < size && k < CHARACTERS; k++) {
			if (!peek((u16)(at + k), &w)) {
				if (!turn)
					return 0;
				break;
			}
			c = w >> (at + k & 1) * 8 & 0377;
			if (c == 0)
				break;
			if (!turn) {
				if ((c < ' ' || c > 0176) && c != '\n' && c != '\t')
					return 0;
			} else if (c == '\n')
				printf("\\n");
			else if (c == '\t')
				printf("\\t");
			else if (c < ' ' || c > 0176)
				printf("\\%03o", c);
			else
				printf(c == '"' ? "\\\"" : "%c", c);
		}
	}
	printf(k == CHARACTERS && k < size ? "\"..." : "\"");
	return 1;
}

static int equal(u16 a, u16 b, u16 size)
{
	u16 v, w, k;

	for (k = 0; k < size; k++)
		if (!peek((u16)(a + k), &v) || !peek((u16)(b + k), &w)
		    || (v >> (a + k & 1) * 8 & 0377) != (w >> (b + k & 1) * 8 & 0377))
			return 0;
	return 1;
}

static void show(struct val *v, int form, int depth);

static void showmembers(struct val *v, int form, int depth)
{
	struct member m;
	struct val in;
	i32 at = members(&v->t);

	if (at == 0) {
		printf("<the members are not known: %s>", typetext(&v->t));
		return;
	}
	if (depth == DEPTH) {
		printf("{...}");
		return;
	}
	printf("{\n");
	while (at = nextmember(at, &v->t, &m)) {
		in.t = m.type;
		in.memory = 1;
		in.at = v->at + m.place;
		in.low = m.low;
		in.bits = m.bits;
		printf("%*s%s = ", 2 * depth + 2, "", m.name);
		show(&in, form, depth + 1);
		printf("\n");
	}
	printf("%*s}", 2 * depth, "");
}

static void showelements(struct val *v, int form, int depth)
{
	struct val in;
	u16 count = elements(&v->t), k, same;
	i32 size;
	int kind;

	in.t = v->t;
	target(&in.t);
	kind = kindof(&in.t);
	if ((kind == 'c' || kind == 'C') && !form) {
		string(v->at, count, 0);
		return;
	}
	size = sizeoftype(&in.t);
	if (size <= 0) {
		printf("<the size is not known: %s>", typetext(&in.t));
		return;
	}
	in.memory = 1;
	in.bits = 0;
	printf("{");
	for (k = 0; k < count && k < ELEMENTS; k += same) {
		in.at = v->at + k * (u16)size;
		if (k)
			printf(", ");
		show(&in, form, depth);
		for (same = 1; k + same < count && k + same < ELEMENTS && equal(in.at, (u16)(in.at + same * (u16)size), (u16)size); same++)
			;
		if (same > 1)
			printf(" <%u times>", same);
		in.memory = 1;
	}
	printf(count > ELEMENTS ? ", ...}" : "}");
}

static void show(struct val *v, int form, int depth)
{
	struct type to;
	struct place p;
	int kind = kindof(&v->t);
	u32 bits;
	char *name = 0;

	if (kind == 'S' && v->memory) {
		showmembers(v, form, depth);
		return;
	}
	if (kind == '[' && v->memory) {
		showelements(v, form, depth);
		return;
	}
	if (!load(v)) {
		printf("<%s>", why);
		return;
	}
	if (kind == 'd' || kind == 'f') {
		printf(kind == 'd' ? "%.16g" : "%.7g", v->d);
		return;
	}
	bits = v->n;
	if (kind == 'c' || kind == 'C')
		bits &= 0377;
	else if (kind != 'l' && kind != 'L')
		bits &= 0177777L;
	if (form == 'c') {
		character((int)v->n);
		return;
	}
	if (form == 'x')
		printf("0x%lx", (long)bits);
	else if (form == 'd' || !form && !v->bits && (kind == 'c' || kind == 'h' || kind == 'i' || kind == 'l')) {
		printf(kind == 'L' ? "%lu" : "%ld", (long)v->n);
		if (!form && kind == 'c' && v->n) {
			printf(" ");
			character((int)v->n);
		}
	} else
		printf(bits ? "0%lo" : "0", (long)bits);
	if (form || v->n == 0)
		return;
	if (kind == '(') {
		p.at = v->n;
		p.ov = 0;
		thunk(p.at, &p);
		printf(" <%s>", where(&p));
	}
	if (kind != '*')
		return;
	to = v->t;
	target(&to);
	kind = kindof(&to);
	if ((kind == 'c' || kind == 'C') && string((u16)v->n, (u16)0177777, 1))
		return;
	if (kind == '(') {
		p.at = v->n;
		p.ov = 0;
		if (thunk(p.at, &p) || function(&p))
			name = where(&p);
	} else
		name = dataname((u16)v->n);
	if (name)
		printf(" <%s>", name);
}

/* ---- The commands ---- */

void print(char *text, int form)
{
	struct val v;

	evaluate(&v, text);
	show(&v, form, 0);
	printf("\n");
}

void printtype(char *text)
{
	struct val v;
	struct member m;
	i32 at;

	evaluate(&v, text);
	printf("%s", typetext(&v.t));
	if (kindof(&v.t) == 'S' && (at = members(&v.t))) {
		printf(" {\n");
		while (at = nextmember(at, &v.t, &m)) {
			printf("  %s %s", typetext(&m.type), m.name);
			if (m.bits)
				printf(" : %d", m.bits);
			printf("  (%d)\n", m.place);
		}
		printf("}");
	}
	printf("\n");
}

void printall(void)
{
	struct member m;
	struct val v;
	i32 at = 0;
	int local;

	needscope();
	if (!infunction)
		fail("the types of this function are not known", "");
	while (at = nextvariable(at, &scope, &m, &local)) {
		v.t = m.type;
		printf("%s = ", m.name);
		if (argument(&v, &m, local))
			show(&v, 0, 0);
		else
			printf("?");
		printf("\n");
	}
}

int condition(char *text)
{
	struct val v;

	setframe(0);
	evaluate(&v, text);
	return integer(&v) != 0;
}

u16 addressof(char *text)
{
	struct val v;

	evaluate(&v, text);
	return integer(&v);
}

void showshort(struct type *t, u16 at)
{
	struct val v;
	int kind = kindof(t);

	if (kind == 'S' || kind == '[') {
		printf("{...}");
		return;
	}
	v.t = *t;
	v.memory = 1;
	v.bits = 0;
	v.at = at;
	show(&v, 0, 0);
}

void shownumber(struct type *t, u16 n)
{
	struct val v;

	v.t = *t;
	v.memory = v.bits = 0;
	v.n = cut(kindof(t), (i32)n);
	show(&v, 0, 0);
}
