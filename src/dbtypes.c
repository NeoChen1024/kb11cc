/* kdb: the types of C (docs/debug.md, "Type table") */
#include "kdb.h"

#define DEPTH 8			/* structures inside of structures. In a damaged file, one can have itself as a member */
#define LINE 200

void basic(struct type *t, int letter)
{
	t->stars = 0;
	t->basic = letter;
}

static int at(i32 place)
{
	seek_(&table, place);
	return get(&table);
}

static i32 number(int *end)	/* at the place of the table */
{
	i32 n = 0;
	int c = get(&table), minus = c == '-';

	if (minus)
		c = get(&table);
	for (; c >= '0' && c <= '9'; c = get(&table))
		n = n * 10 + c - '0';
	*end = c;
	return minus ? -n : n;
}

static void toline(void)	/* the next line */
{
	int c;

	while ((c = get(&table)) != '\n' && c != EOF)
		;
}

/* The word at the place of the table is this one, up to the character `end`. */
static int isword(char *s, int end)
{
	int c;

	while ((c = get(&table)) == *s && *s)
		s++;
	if (*s == 0 && c == end)
		return 1;
	while (c != end && c != '\n' && c != EOF)
		c = get(&table);
	if (c == '\n')
		seek_(&table, tell_(&table) - 1);
	return 0;
}

int kindof(struct type *t)
{
	int c;

	if (t->stars)
		return '*';
	if (t->basic)
		return t->basic == 's' ? 'S' : t->basic;
	c = at(t->at);
	return c == 'U' || c == '{' || c == '<' ? 'S' : c;
}

void target(struct type *t)
{
	int c;

	if (t->stars) {
		t->stars--;
		return;
	}
	if (t->basic) {			/* a function: functiontype() */
		t->basic = t->at ? 0 : 'i';
		return;
	}
	c = at(t->at);
	t->at++;
	if (c == '[')
		while ((c = get(&table)) != ';' && c != '\n' && c != EOF)
			;
	if (c == ';')
		t->at = tell_(&table);
}

u16 elements(struct type *t)
{
	int end;

	at(t->at);
	return number(&end);
}

/* Behind a type in the table: also behind the members of a structure without a name. */
static void skiptype(void)
{
	int c, open = 0, before = 0;

	for (;;) {
		for (c = get(&table); c != '\n' && c != EOF; c = get(&table))
			before = c;
		if (before == '{' || before == '<')
			open++;
		else if (before == '}')
			open--;
		if (open <= 0 || c == EOF || tell_(&table) >= partend)
			return;
		before = 0;
	}
}

/* The line of the structure with this name in the function at `from`, or outside of all functions of a part. */
static i32 record(char *name, i32 from)
{
	int c, end, outside = from == 0;
	i32 start;

	if (from) {
		seek_(&table, from);
		skiptype();
	}
	while (tell_(&table) < partend) {
		c = get(&table);
		if (c == EOF)
			return 0;
		if (c == 'e') {
			if (!outside)
				return 0;
			outside = 2;
		} else if (c == 'f' && !outside)
			return 0;
		else if ((c == 's' || c == 'u') && outside != 1) {
			start = tell_(&table) - 1;
			number(&end);
			while ((end = get(&table)) != ' ' && end != '\n' && end != EOF)
				;
			if (isword(name, '\n'))
				return start;
		}
		if (c == '\n')
			continue;
		if (c == 'm' || c == 'a' || c == 'l' || c == 'v' || c == 'w' || c == 'f')
			skiptype();
		else
			toline();
	}
	return 0;
}

/* Its function, its part, and then the first one of the program. The context of `t` is then that of the structure. */
static i32 search(char *name, struct type *t)
{
	i32 found;
	int n;

	if (t->part >= 0) {
		openpart(t->part);
		if (t->func && (found = record(name, t->func)))
			return found;
		openpart(t->part);
		if (found = record(name, (i32)0)) {
			t->func = 0;
			return found;
		}
	}
	for (n = 0; n < nparts; n++)
		if (parts[n].types) {
			openpart(n);
			if (found = record(name, (i32)0)) {
				t->part = n;
				t->func = 0;
				return found;
			}
		}
	return 0;
}

static u16 recordsize;

/*
 * A type with the letter `s` in `basic` is the structure of the line at its place. The others with a name have to be looked
 * for, and one without a name begins at its `{`. The context of `t` is then that of the structure, for the names in it.
 */
i32 members(struct type *t)
{
	static char name[MAXNAME], last[MAXNAME];
	static struct type known, result;
	int c, k;

	if (t->stars || t->basic && t->basic != 's')
		return 0;
	c = at(t->at);
	recordsize = 0;
	if (c == 'S' || c == 'U') {
		for (k = 0; (c = get(&table)) != '\n' && c != EOF; )
			if (k < MAXNAME - 1)
				name[k++] = c;
		name[k] = 0;
		/* the elements of an array have the same one */
		if (known.at == 0 || strcmp(name, last) || known.part != t->part || known.func != t->func) {
			known.at = 0;
			result = *t;
			result.at = search(name, &result);
			strcpy(last, name);
			known = *t;
			known.at = result.at;
		}
		if (known.at == 0)
			return 0;
		t->part = result.part;
		t->func = result.func;
		seek_(&table, known.at + 1);
		recordsize = number(&c);
	} else if (t->basic)
		recordsize = number(&c);
	toline();
	return tell_(&table);
}

i32 nextmember(i32 from, struct type *of, struct member *m)
{
	int c, k, end;

	if (from == 0 || at(from) != 'm')
		return 0;
	m->place = number(&end);
	m->low = m->bits = 0;
	if (end == ':') {
		m->low = number(&end);
		m->bits = number(&end);
		if (m->low > 15 || m->bits > 16 - m->low)
			fail("the table of the types is damaged", "");
	}
	for (k = 0; (c = get(&table)) != ' ' && c != '\n' && c != EOF; )
		if (k < MAXNAME - 1)
			m->name[k++] = c;
	m->name[k] = 0;
	m->type = *of;
	m->type.stars = m->type.basic = 0;
	m->type.at = tell_(&table);
	partend = tell_(&table) + 32767;
	skiptype();
	return tell_(&table);
}

static i32 sized(struct type *t, int depth)
{
	struct type of;
	struct member m;
	i32 size, place, most = 0;

	of = *t;
	switch (kindof(t)) {
	case 'c': case 'C':
		return 1;
	case 'h': case 'H': case 'i': case 'I': case '*':
		return 2;
	case 'l': case 'L': case 'f':
		return 4;
	case 'd':
		return 8;
	case '[':
		target(&of);
		size = sized(&of, depth);
		return size < 0 ? size : size * elements(t);
	case 'S':
		place = members(&of);
		if (place == 0)
			return -1;
		if (recordsize)
			return recordsize;
		if (depth == DEPTH)
			return -1;
		while (place = nextmember(place, &of, &m)) {
			size = m.bits ? 2 : sized(&m.type, depth + 1);
			if (size >= 0 && size + (u16)m.place > most)
				most = size + (u16)m.place;
		}
		return most + 1 & ~1L;
	}
	return -1;
}

i32 sizeoftype(struct type *t)
{
	return sized(t, 0);
}

/*
 * A member, also one of a structure inside of this one: macros hide the way to it, as `p_addr` for `p_un.p_alive.P_addr`. Its
 * place is then that from the start of this one.
 */
int findmember(struct type *t, char *name, struct member *m, int depth)
{
	struct member in;
	i32 place, start = members(t);

	for (place = start; place = nextmember(place, t, m); )
		if (strcmp(m->name, name) == 0)
			return 1;
	if (depth == DEPTH)
		return 0;
	for (place = start; place = nextmember(place, t, &in); )
		if (kindof(&in.type) == 'S' && findmember(&in.type, name, m, depth + 1)) {
			m->place += in.place;
			return 1;
		}
	return 0;
}

/* -lto gives a static function or object the name `name.N` if two files have one. */
static int isname(char *name, i32 from)
{
	char plain[MAXNAME], *s;

	seek_(&table, from);
	if (isword(name, ' '))
		return 1;
	strcpy(plain, name);
	s = strrchr(plain, '.');
	if (s == 0 || s[1] < '0' || s[1] > '9')
		return 0;
	*s = 0;
	seek_(&table, from);
	return isword(plain, ' ');
}

int findfunction(char *name, int count, struct type *t)
{
	int n, c, some = 0;
	i32 here;

	for (n = 0; n < nparts; n++) {
		if (!parts[n].types)
			continue;
		openpart(n);
		while (tell_(&table) < partend) {
			c = get(&table);
			if (c == 'e' || c == EOF)
				break;
			if (c == '\n')
				continue;
			here = tell_(&table);
			if (c == 'f' && isname(name, here)) {
				if (!some++ || count == 0) {
					t->part = n;
					t->func = here - 1;
				}
				if (count-- == 0)
					return 1;
			}
			seek_(&table, here);
			if (c == 's' || c == 'u' || c == '}')
				toline();
			else
				skiptype();
		}
	}
	return some;
}

i32 nextvariable(i32 from, struct type *of, struct member *m, int *local)
{
	int c;

	openpart(of->part);
	seek_(&table, from ? from : of->func);
	if (from == 0)
		skiptype();
	while (tell_(&table) < partend) {
		c = get(&table);
		if (c == 'f' || c == 'e' || c == EOF)
			return 0;
		if (c == 'a' || c == 'l') {
			*local = c == 'l';
			m->low = m->bits = 0;
			m->place = number(&c);
			for (from = 0; (c = get(&table)) != ' ' && c != '\n' && c != EOF; )
				if (from < MAXNAME - 1)
					m->name[(int)from++] = c;
			m->name[(int)from] = 0;
			m->type = *of;
			m->type.stars = m->type.basic = 0;
			m->type.at = tell_(&table);
			skiptype();
			return tell_(&table);
		}
		if (c == 's' || c == 'u')
			toline();
		else if (c != '\n')
			skiptype();
	}
	return 0;
}

/* A variable in this part. `kind`: only an external one (`v`), only a static one (`w`), or 0 for both. */
static int inpart(char *name, int n, int kind, struct type *t)
{
	int c, outside = 0;
	i32 here;

	openpart(n);
	while (tell_(&table) < partend) {
		c = get(&table);
		if (c == '\n')
			continue;
		if (c == EOF)
			return 0;
		here = tell_(&table);
		if (c == 'e')
			outside = 1;
		if (outside && (c == 'v' || c == 'w') && (kind == 0 || c == kind) && isname(name, here)) {
			t->stars = t->basic = 0;
			t->at = tell_(&table);
			t->part = n;
			t->func = 0;
			return 1;
		}
		seek_(&table, here);
		if (c == 's' || c == 'u' || c == 'e' || c == '}')
			toline();
		else
			skiptype();
	}
	return 0;
}

/* `extern int x[]` in one file says less than the definition in another one. */
static int complete(struct type *t)
{
	return kindof(t) != '[' || elements(t);
}

/* That of the file of `from`, or the external one, or the first static one: as findobject(). */
int findvariable(char *name, struct type *from, struct type *t)
{
	struct type other;
	int n, k, some = 0;

	if (from->part >= 0 && inpart(name, from->part, 0, t)) {
		if (complete(t))
			return 1;
		some = 1;
	}
	for (k = 0; k < 2 && (k == 0 || !some); k++)
		for (n = 0; n < nparts; n++)
			if (parts[n].types && inpart(name, n, "vw"[k], &other)) {
				if (!some || complete(&other))
					*t = other;
				some = 1;
				if (complete(t))
					return 1;
			}
	return some;
}

/* The function with this name. Its result is an int if the table does not have it. */
void functiontype(char *name, struct type *from, struct type *t)
{
	int c;

	*t = *from;
	t->stars = 0;
	t->basic = '(';
	t->at = 0;
	if (!findfunction(name, 0, t))
		return;
	seek_(&table, t->func);
	while ((c = get(&table)) != ' ' && c != EOF)
		;
	t->at = tell_(&table);
}

int findtag(char *name, struct type *from, struct type *t)
{
	*t = *from;
	t->stars = 0;
	t->basic = 's';
	t->at = search(name, t);
	return t->at != 0;
}

char *typetext(struct type *t)
{
	static char text[LINE];
	static char *names[] = {
		"c", "char", "C", "unsigned char", "h", "short", "H", "unsigned short", "i", "int", "I", "unsigned",
		"l", "long", "L", "unsigned long", "f", "float", "d", "double", "v", "void"
	};
	struct type of;
	char more[60], inner[60];
	int k, c;

	of = *t;
	more[0] = 0;
	while (strlen(more) < 40) {
		k = kindof(&of);
		strcpy(inner, more);
		if (k == '*')
			sprintf(more, "*%s", inner);
		else if (k == '[')
			sprintf(more, *inner == '*' ? "(%s)[%u]" : "%s[%u]", inner, elements(&of));
		else if (k == '(')
			sprintf(more, *inner == '*' ? "(%s)()" : "%s()", inner);
		else
			break;
		target(&of);
	}
	text[0] = 0;
	if (k == 'S') {
		c = at(of.at);
		strcpy(text, c == 'U' || c == '<' || c == 'u' ? "union " : "struct ");
		if (of.basic)		/* behind its size and its sum */
			for (k = 0; k < 2; k++)
				while ((c = get(&table)) != ' ' && c != EOF)
					;
		if (c == '{' || c == '<')
			strcat(text, "{...}");
		else
			for (k = strlen(text); (c = get(&table)) != '\n' && c != EOF && k < 60; text[k] = 0)
				text[k++] = c;
	} else
		for (c = 0; c < sizeof names / sizeof *names; c += 2)
			if (*names[c] == k)
				strcpy(text, names[c + 1]);
	if (*more)
		strcat(text, " ");
	return strcat(text, more);
}
