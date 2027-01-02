/*
 * The preprocessor: the text and its macros. scan() looks at the characters where they are, in the buffer of the file, and
 * copies all of the text up to a macro or a comment at once. The text of a macro is a source above the file, so that scan()
 * reads it next.
 */
#include <string.h>
#include <stdlib.h>
#include <time.h>
#include "kcpp.h"
#include "tmpmem.h"

#define HEADS 256
static struct macro *heads[HEADS];
#define MAXPAR 126

u8 class_[256], inname[256];
int inif;			/* the line of an #if: `defined` has a meaning */
struct source *src;
u8 *ip;
static struct source *unused;	/* sources of texts that ended */

/*
 * The work area. A text that scan() reads lies there, and behind it what comes out of it, if that is not for the output but
 * for the memory (`within`). At the end of the text, the result moves to its place.
 */
u8 *work, *top;
static u8 *workend;
static int within;
#ifdef pdp11
#define WORK 4000		/* the macros of some files need nearly all of the memory */
#else
#define WORK 200000
#endif
#define MAXARGS 260
static u8 *args[MAXARGS];	/* of all macros whose text is not complete */
static int nargs, moved;

static int edge;		/* before the next character of the output, there was an EDGE */

void room(int n)
{
	if (work == 0) {
		work = top = (u8 *)malloc(WORK);
		if (work == 0)
			fatal("no memory", (char *)0);
		workend = work + WORK - 8;
	}
	if (workend - top < n)
		fatal("a macro or its arguments are too long", (char *)0);
}

void append(int c)
{
	if (top >= workend)
		room(9);
	*top++ = c;
}

/* If the characters a and b are next to each other, could they be one token or a comment? */
static int clash(int a, int b)
{
	/* no blank between a number and a point: as wants `42.` for a decimal number */
	if (inname[a])
		return inname[b] || a == 'L' && (b == '"' || b == '\'') || (b == '+' || b == '-') && (a == 'e' || a == 'E' || a == 'p' || a == 'P');
	switch (a) {
	case '+': case '&': case '|': case '=': case '#': case ':':
		return b == a || b == '=';
	case '-': case '<': case '>':
		return b == a || b == '=' || b == '>' || b == ':' || b == '%';
	case '/':
		return b == '/' || b == '*' || b == '=';
	case '*': case '!': case '^': case '%':
		return b == '=' || b == '>' || b == ':';
	case '.':
		return b == '.' || inname[b];
	}
	return 0;
}

static void emit(u8 *s, int n)
{
	if (n <= 0)
		return;
	if (within) {
		room(n);
		memcpy((char *)top, (char *)s, n);
		top += n;
		return;
	}
	if (edge) {
		edge = 0;
		if (clash(last_, (int)*s))
			put((u8 *)" ", 1);
	}
	put(s, n);
}

static void emitedge(void)
{
	if (old)
		return;
	if (!within)
		edge = 1;
	else if (top == work || top[-1] != EDGE)
		append(EDGE);
}

/* ---- The table ---- */

/*
 * The first MACROS bytes of macros are in the memory. The name and the body of a later macro are one text in a table of
 * libtmpmem (docs/tmpmem.md), and its name[] has the number of that text. A macro with more than MACROPAGE bytes stays in the
 * memory.
 */
#define MACROS 24576
#define MACROPAGE 512
#define MACROFRAMES 8
static unsigned inmemory;	/* bytes of the macros in the memory */
static struct tmstr *later;	/* with its frames, from the first macro in it */

/* The name of m, up to the next MACROFRAMES calls of nameof() and bodyof(). The body is behind it. */
static char *nameof(struct macro *m)
{
	u8 *t = (u8 *)m->name;	/* 2 bytes with LATER */
	char *s;

	if (!(m->flags & LATER))
		return m->name;
	if ((s = tmstr_get(later, (unsigned)t[0] | (unsigned)t[1] << 8)) == 0)
		fatal("cannot use the file for the macros", (char *)0);
	return s;
}

static int named(struct macro *m, u8 *s, int n)	/* for a macro with LATER */
{
	char *t = nameof(m);

	return strncmp(t, (char *)s, n) == 0 && t[n] == 0;
}

static unsigned hashof(u8 *s, int n)
{
	unsigned h = 0;

	while (--n >= 0)
		h = (h << 1) + *s++;
	return h & 0177777;
}

static struct macro *find(u8 *s, int n, unsigned h)
{
	struct macro *m;

	/* with the same head and the same 8 bits, the 16 bits of the hash are the same: only such names are compared */
	for (m = heads[(h ^ h >> 8) & HEADS - 1]; m; m = m->next)
		if (m->hash == (u8)h && (m->flags & LATER ? named(m, s, n) : strncmp(m->name, (char *)s, n) == 0 && m->name[n] == 0))
			return m;
	return 0;
}

struct macro *lookup(u8 *s, int n)
{
	return find(s, n, hashof(s, n));
}

void undefine(u8 *s, int n)
{
	unsigned h = hashof(s, n);
	struct macro *m = find(s, n, h), **p = &heads[(h ^ h >> 8) & HEADS - 1];

	if (m == 0)
		return;
	if (m->flags & NEVER) {
		complain("no #undef or #define for this name", nameof(m));
		return;
	}
	while (*p != m)
		p = &(*p)->next;
	*p = m->next;
}

/* A new macro with the name at s. Its body is the text behind `body` up to the top of the work area. */
static struct macro *enter(u8 *s, int n, u8 *body, int flags, int npar)
{
	static u8 *pool;
	static unsigned left;
	unsigned h = hashof(s, n), size = sizeof(struct macro) + n + 1 + (top - body), k = 0, len = n + 1 + (top - body) + 1;
	struct macro *m;

	if (inmemory + size > MACROS && len <= MACROPAGE && !(flags & BUILTIN)) {
		/* the name and the body, as one text behind the top of the work area */
		room((int)len);
		memcpy((char *)top, (char *)s, n);
		top[n] = 0;
		memcpy((char *)top + n + 1, (char *)body, top - body);
		top[len - 1] = 0;
		if (later == 0) {
			if ((later = (struct tmstr *)malloc(sizeof(struct tmstr) + MACROFRAMES * MACROPAGE)) == 0)
				fatal("no memory for the macros", (char *)0);
			tmstr_init(later, (char *)(later + 1), MACROPAGE, MACROFRAMES);
		}
		if ((k = tmstr_putn(later, (char *)top, len)) == TMSTR_NONE)
			fatal(later->mem.err ? "cannot use the file for the macros" : "the macros have more than 64 KiB", (char *)0);
		flags |= LATER;
		size = sizeof(struct macro) + 1;
	} else
		inmemory += size;
	size = size + sizeof(char *) - 1 & ~(sizeof(char *) - 1);
	if (size > left) {
		left = size > 2040 ? size : 2040;
		pool = (u8 *)malloc(left);
		if (pool == 0)
			fatal("no memory for the macros", (char *)0);
	}
	m = (struct macro *)pool;
	pool += size;
	left -= size;
	m->flags = flags;
	m->npar = npar;
	m->hash = h;
	if (flags & LATER) {
		((u8 *)m->name)[0] = k;
		((u8 *)m->name)[1] = k >> 8;
	} else {
		memcpy(m->name, (char *)s, n);
		m->name[n] = 0;
		memcpy(m->name + n + 1, (char *)body, top - body);
		m->name[n + 1 + (top - body)] = 0;
	}
	h = (h ^ h >> 8) & HEADS - 1;
	m->next = heads[h];
	heads[h] = m;
	return m;
}

void builtin(char *name, int which)
{
	room(1);
	enter((u8 *)name, (int)strlen(name), top, which == B_PRAGMA ? BUILTIN | NEVER | FUNCTION : BUILTIN | NEVER, which);
}

static u8 *bodyof(struct macro *m)
{
	char *s = m->flags & LATER ? nameof(m) : m->name;

	return (u8 *)s + strlen(s) + 1;
}

u8 *blanks(u8 *s)
{
	while (*s == ' ' || *s == '\t' || *s == '\f' || *s == 013 || *s == '\r')
		s++;
	return s;
}

u8 *nameend(u8 *s)
{
	while (inname[*s])
		s++;
	return s;
}

/* The end of a string or a character constant that starts at s, or 0. */
u8 *literal(u8 *s)
{
	int q = *s++;

	for (; *s != q; s++) {
		if (*s == '\\' && s[1])
			s++;
		else if (*s == 0 || *s == '\n')
			return 0;
	}
	return s + 1;
}

/* The end of a number of the preprocessor */
static u8 *number(u8 *s)
{
	for (s++; inname[*s] || *s == '.' || (*s == '+' || *s == '-') && (s[-1] == 'e' || s[-1] == 'E' || s[-1] == 'p' || s[-1] == 'P'); s++)
		if (old && (*s == '+' || *s == '-'))
			break;
	return s;
}

static u8 *par[MAXPAR + 1];	/* the names of the parameters */
static int npar;

static int parameter(u8 *s, u8 *e)	/* 1 + its number, or 0 */
{
	int k, n = e - s;

	for (k = 0; k < npar; k++)
		if (nameend(par[k]) - par[k] == n && strncmp((char *)par[k], (char *)s, n) == 0)
			return k + 1;
	return 0;
}

/* The body with the codes in the place of the parameters, at the top of the work area. The result has PLAIN or not. */
static int body(u8 *s, int flags)
{
	u8 *e, *start = top, *more = 0;
	int k, plain = PLAIN, paste = 0, deep = 0;

	while (*s) {
		if (*s == ' ' || *s == '\t' || *s == '\f' || *s == 013 || *s == '\r') {
			e = blanks(s);
			if (old)
				while (s < e)
					append((int)*s++);
			else if (*e && top > start && !paste)
				append(' ');
			s = e;
			continue;
		}
		if (*s == EDGE) {	/* -t: a comment was there */
			s++;
			continue;
		}
		if (*s == '#' && s[1] == '#' && !old) {
			while (top > start && top[-1] == ' ')
				top--;
			s = blanks(s + 2);
			if (top == start || *s == 0) {
				complain("## at the start or the end of a macro", (char *)0);
				return 0;
			}
			paste = 1;
			continue;
		}
		if (*s == '#' && flags & FUNCTION && !old) {
			s = blanks(s + 1);
			e = nameend(s);
			k = parameter(s, e);
			if (k == 0) {
				complain("# must be before a parameter", (char *)0);
				return 0;
			}
			append(STR);
			append(k);
			s = e;
		} else if (class_[*s] == C_NAME) {
			e = nameend(s);
			k = parameter(s, e);
			plain = 0;
			if (k) {
				u8 *next = blanks(e);
				int left = !old && next[0] == '#' && next[1] == '#';

				if (paste && !left && flags & VARIADIC && k == npar && top > start && top[-1] == ',') {
					/* the argument keeps its macros, as an operand of ## */
					top[-1] = COMMA;
					append(EDGE);
				} else if (!paste && !old && top > start)
					append(EDGE);
				append(paste || left ? RAW : PAR);
				append(k);
				if (!left && !old && *e)
					append(EDGE);
			} else if (flags & VARIADIC && !old && e - s == 10 && strncmp((char *)s, "__VA_OPT__", 10) == 0 && *blanks(e) == '(') {
				if (more) {
					complain("__VA_OPT__ in __VA_OPT__", (char *)0);
					return 0;
				}
				append(OPT);
				more = s;
				deep = 0;
				s = blanks(blanks(e) + 1);
				paste = 0;
				continue;
			} else
				for (; s < e; s++)
					append((int)*s);
			s = e;
		} else if (class_[*s] == C_DIGIT || *s == '.' && class_[s[1]] == C_DIGIT) {
			for (e = number(s); s < e; s++)
				append((int)*s);
		} else if (class_[*s] == C_QUOTE && (e = literal(s)) != 0) {
			while (s < e) {
				/* the old rule: also in a string */
				if (old && class_[*s] == C_NAME) {
					u8 *f = nameend(s);

					k = parameter(s, f);
					if (k) {
						append(RAW);
						append(k);
						s = f;
						continue;
					}
					while (s < f)
						append((int)*s++);
				} else
					append((int)*s++);
			}
		} else {
			if (*s == '(')
				deep++;
			if (*s == ')' && more && deep-- == 0) {
				while (top[-1] == ' ')
					top--;
				append(ENDOPT);
				more = 0;
			} else
				append((int)*s);
			s++;
		}
		paste = 0;
	}
	if (more)
		complain("__VA_OPT__ has no end", (char *)0);
	while (!old && top > start && top[-1] == ' ')
		top--;
	return plain;
}

/* #define, with the text behind it. `quiet`: a macro of the command line or of the machine. */
void define(u8 *s, int quiet)
{
	u8 *e = nameend(s = blanks(s)), *t, *start;
	int flags = 0;
	struct macro *m;

	if (e == s || class_[*s] != C_NAME) {
		complain("#define needs a name", (char *)0);
		return;
	}
	npar = 0;
	t = e;
	if (*e == '(') {
		flags = FUNCTION;
		for (t = blanks(e + 1); *t != ')'; t = blanks(t + 1)) {
			par[npar] = t;
			if (class_[*t] == C_NAME)
				t = blanks(nameend(t));
			else if (t[0] == '.' && t[1] == '.' && t[2] == '.')
				par[npar] = (u8 *)"__VA_ARGS__";
			else
				break;
			if (parameter(par[npar], nameend(par[npar]))) {
				t = (u8 *)"";		/* two with the same name */
				break;
			}
			if (t[0] == '.' && t[1] == '.' && t[2] == '.') {
				t = blanks(t + 3);
				flags |= VARIADIC;
			}
			if (++npar == MAXPAR || *t != ',' || flags & VARIADIC)
				break;
		}
		if (*t != ')') {
			complain("wrong parameters of a macro", (char *)0);
			return;
		}
		t++;
	}
	start = top;
	if (!old)
		t = blanks(t);
	else if (*t == ' ' || *t == '\t')
		t++;
	flags |= body(t, flags);
	append(0);
	top--;
	m = lookup(s, (int)(e - s));
	if (m) {
		if (m->flags & NEVER) {
			undefine(s, (int)(e - s));	/* the message */
			top = start;
			return;
		}
		if ((m->flags & ~(BUSY | LATER)) == flags && (int)m->npar == npar && strcmp((char *)bodyof(m), (char *)start) == 0) {
			top = start;
			return;
		}
		if (!quiet)
			warn("a second #define is not the same as the first one", nameof(m));
		undefine(s, (int)(e - s));
	}
	enter(s, (int)(e - s), start, flags, npar);
	top = start;
}

void listall(void)			/* -dM */
{
	int h, k;
	struct macro *m;
	u8 *s;

	for (h = 0; h < HEADS; h++)
		for (m = heads[h]; m; m = m->next) {
			if (m->flags & BUILTIN)
				continue;
			printf("#define %s", nameof(m));
			if (m->flags & FUNCTION) {
				for (k = 0; k < (int)m->npar; k++)
					printf(k ? ",%c" : "(%c", k < 26 ? 'a' + k : '?');
				printf(m->npar ? ")" : "()");
			}
			printf(" ");
			for (s = bodyof(m); *s; s++)
				if (*s > PAINT)
					putchar(*s);
				else if (*s == PAR || *s == RAW || *s == STR) {
					if (*s == STR)
						putchar('#');
					putchar('a' + *++s - 1);
				} else if (*s == COMMA)
					printf(", ## ");
			printf("\n");
		}
}

/* ---- The sources ---- */

static void push(u8 *s, u8 *mark, struct macro *m, int stop)
{
	struct source *n = unused;

	if (n)
		unused = n->up;
	else {
		n = (struct source *)malloc(sizeof(struct source));
		if (n == 0)
			fatal("no memory", (char *)0);
	}
	src->p = ip;
	n->up = src;
	n->isfile = 0;
	n->stop = stop;
	n->macro = m;
	n->mark = mark;
	n->buf = top;		/* the end of the text, if it is in the work area */
	if (m)
		m->flags |= BUSY;
	src = n;
	ip = s;
}

static void pop(void)
{
	struct source *n = src;

	if (n->macro)
		n->macro->flags &= ~BUSY;
	moved = 0;
	if (n->mark) {
		moved = n->buf - n->mark;
		if (top > n->buf)
			memmove((char *)n->mark, (char *)n->buf, top - n->buf);
		top -= moved;
	}
	src = n->up;
	ip = src->p;
	n->up = unused;
	unused = n;
}

/* Behind the backslash at p, a line ends: the text from *start to there moves over both. The result is the new p. */
static u8 *join(u8 **start, u8 *p)
{
	int n = p - *start;

	memmove((char *)*start + 2, (char *)*start, n);
	*start += 2;
	file->line++;
	return p + 2;
}

static u8 stops[256];		/* what the search for the end of a comment looks at */

/* ip is behind the start of a comment, whose second character is c. */
void comment(int c)
{
	u8 *p = ip;

	if (stops['*'] == 0)
		stops['*'] = stops['\n'] = stops[0] = 1;
	if (c == '/') {
		while (*p != '\n' || p[-1] == '\\') {
			if (*p++ == '\n')
				file->line++;
		}
		ip = p;
		return;
	}
	for (;;) {
		while (!stops[*p++])
			;
		if (p[-1] == '*') {
			if (*p == '/')
				break;
			if (*p == '\\' && p[1] == '\n' && p[2] == '/') {
				file->line++;
				p += 2;
				break;
			}
		} else if (p[-1] == '\n') {
			file->line++;
			if (*p == 0 && p == file->safe && (p = refill(p)) == 0) {
				ip = file->safe;
				complain("a comment has no end", (char *)0);
				return;
			}
		}
	}
	ip = p + 1;
}

/* ---- Calls of macros ---- */

/*
 * Is the next token a `(`? Then ip goes behind it, and all texts that end before it are done. If not, nothing changes, but
 * the buffer of the file can move: *name, the start of the name in it, moves too.
 */
static int paren(u8 **name)
{
	struct source *s = src;
	u8 *p = ip, *t;
	int lines = 0, n, line = 0;	/* line: in a comment up to the end of the line */

	for (;;) {
		if (line && *p && *p != '\n')
			p++;
		else if (*p == ' ' || *p == '\t' || *p == EDGE && !s->isfile || *p == '\f' || *p == '\r')
			p++;
		else if (*p == 0 && !s->isfile) {
			if (s->stop)
				return 0;
			s = s->up;
			p = s->p;
		} else if (s->isfile && *p == '\\' && p[1] == '\n') {
			lines++;
			p += 2;
		} else if (s->isfile && *p == '/' && p[1] == '/')
			line = 1;
		else if (s->isfile && *p == '\n') {
			line = 0;
			lines++;
			p++;
			if (*p == 0 && p == s->safe) {
				/* the text from the name on, or from the end of the call of the outer macro on, must stay */
				t = s == src ? *name : s->p;
				n = p - t;
				if ((p = refill(t)) == 0)
					return 0;
				if (s == src) {
					ip = p + (ip - *name);
					*name = p;
				} else
					s->p = p;
				p += n;
			}
		} else if (s->isfile && *p == '/' && p[1] == '*') {
			for (p += 2; *p != '*' || p[1] != '/'; p++) {
				if (*p == '\n')
					lines++;
				if (*p == 0 && p == s->safe) {
					t = s == src ? *name : s->p;
					n = p - t;
					if ((p = refill(t)) == 0)
						return 0;
					if (s == src) {
						ip = p + (ip - *name);
						*name = p;
					} else
						s->p = p;
					p += n - 1;
				}
			}
			p += 2;
		} else
			break;
	}
	if (*p != '(')
		return 0;
	while (src != s)
		pop();
	ip = p + 1;
	if (s->isfile)
		s->line += lines;
	return 1;
}

/* One character of an argument. Comments and the ends of lines are blanks. 0: the end */
static int nextc(void)
{
	int c;

	moved = 0;
	for (;;) {
		c = *ip++;
		if (!src->isfile) {
			if (c)
				return c;
			ip--;
			if (src->stop)
				return 0;
			c = moved;
			pop();
			moved += c;
			continue;
		}
		switch (c) {
		case '\\':
			if (*ip != '\n')
				return c;
			ip++;
			src->line++;
			continue;
		case '/':
			if (*ip != '*' && *ip != '/')
				return c;
			c = *ip++;
			comment(c);
			if (old)
				continue;
			return ' ';
		case '\n':
			src->line++;
			for (;;) {
				u8 *q;

				if (*ip == 0 && ip == src->safe) {
					q = refill(ip);
					ip = q ? q : src->safe;
				}
				q = blanks(ip);
				if (*q != '#' || q[1] == '#' && !old)
					break;
				ip = q + 1;
				/* the texts of a directive end in it, above the arguments: it must not lose how far these moved */
				c = moved;
				directive();
				moved = c;
			}
			return ' ';
		case 0:
			if (ip - 1 != src->safe)
				continue;
			ip--;
			return 0;
		}
		return c;
	}
}

/* The arguments of a call go to the work area, and their places to a[]. The result is their number, or -1. */
static int collect(struct macro *m, u8 **a, int max)
{
	int c, n = 0, deep = 0, k, q;
	u8 *s;
	struct macro *o;
	int first = file->line;
	char *name = file->name;

	a[0] = top;
	for (;;) {
		c = nextc();
		if (moved)
			for (k = 0; k <= n; k++)
				a[k] -= moved;
		switch (c < 0200 ? class_[c] : 0) {
		case C_ZERO:
			k = file->line;
			if (name == file->name)
				file->line = first;
			complain("the arguments of a macro have no end", nameof(m));
			file->line = k;
			return -1;
		case C_MARK:
			append(c);
			if (c == PAINT)
				while (inname[*ip])
					append((int)*ip++);
			continue;
		case C_NAME:
			s = top;
			append(c);
			for (;;) {
				while (inname[*ip])
					append((int)*ip++);
				if (*ip != '\\' || ip[1] != '\n')
					break;
				ip += 2;
				file->line++;
			}
			o = lookup(s, (int)(top - s));
			if (o && o->flags & BUSY) {
				room(2);
				memmove((char *)s + 1, (char *)s, top - s);
				*s = PAINT;
				top++;
			}
			continue;
		case C_DIGIT:
			append(c);
			while (inname[*ip])
				append((int)*ip++);
			continue;
		case C_QUOTE:
			append(c);
			if (literal(ip - 1) == 0)
				continue;	/* it has no end in this line */
			for (q = c; (c = *ip++) != q; ) {
				if (c == '\\') {
					if (*ip == '\n') {
						ip++;
						file->line++;
						continue;
					}
					append(c);
					c = *ip++;
				}
				append(c);
			}
			append(c);
			continue;
		}
		if (c == ' ' || c == '\t' || c == '\f' || c == '\r' || c == 013) {
			if (old || top > a[n] && top[-1] != ' ')
				append(old ? c : ' ');
			continue;
		}
		if (c == '(')
			deep++;
		else if (c == ')' && deep-- == 0)
			break;
		else if (c == ',' && deep == 0 && n < max) {
			while (!old && top > a[n] && top[-1] == ' ')
				top--;
			append(0);
			a[++n] = top;
			continue;
		}
		append(c);
	}
	while (!old && top > a[n] && top[-1] == ' ')
		top--;
	append(0);
	return n + 1;
}

static int empty(u8 *s)
{
	while (*s == ' ' || *s == EDGE)
		s++;
	return *s == 0;
}

/* The argument as a string. A \ or " in a string of it gets another \. */
static void stringof(u8 *s)
{
	u8 *e;
	int gap = 0;		/* a blank before the next character, but not before the first one */

	append('"');
	for (;;) {
		while (*s == ' ' || *s == EDGE || *s == PAINT)
			if (*s++ == ' ')
				gap |= 1;
		if (*s == 0)
			break;
		if (gap == 3)
			append(' ');
		gap = 2;
		if (class_[*s] == C_QUOTE && (e = literal(s)) != 0)
			while (s < e) {
				if (*s == '\\' || *s == '"')
					append('\\');
				append((int)*s++);
			}
		else {
			if (*s == '"')
				append('\\');
			append((int)*s++);
		}
	}
	append('"');
}

/* An operand of ##: the name at its end that touches the other one is a new name, so it has no mark. */
static void operand(u8 *s, int left, int right)
{
	u8 *start = top, *k;

	if (right) {
		while (*s == EDGE || *s == ' ')
			s++;
		if (*s == PAINT)
			s++;
	}
	while (*s)
		append((int)*s++);
	while (left && top > start && (top[-1] == EDGE || top[-1] == ' '))
		top--;
	if (left && top > start) {
		for (k = top; k > start && inname[k[-1]]; k--)
			;
		if (k > start && k < top && k[-1] == PAINT) {
			memmove((char *)k - 1, (char *)k, top - k);
			top--;
		}
	}
}

/* Puts the text of the macro with its arguments at the top. a[k] is the argument, and a[max + k] the one without macros in it. */
static void substitute(u8 *s, u8 **a, int n, int omitted)
{
	int c, k;
	u8 *t, *start = top;

	while ((c = *s++) != 0) {
		if (c > PAINT) {
			append(c);
			continue;
		}
		switch (c) {
		case EDGE:
			if (top == start || top[-1] != EDGE)
				append(c);
			break;
		case PAR:
			for (t = a[*s++ - 1 + n]; *t; t++)
				if (*t != EDGE || top[-1] != EDGE)
					append((int)*t);
			break;
		case STR:
			stringof(a[*s++ - 1]);
			break;
		case RAW:
			k = *s++ - 1;
			operand(a[k], *s != EDGE && *s != 0, top > start && top[-1] != EDGE);
			break;
		case COMMA:
			if (!omitted)
				append(',');
			break;
		case OPT:
			if (empty(a[2 * n - 1]))
				while (*s++ != ENDOPT)
					;
			break;
		}
	}
}

static u8 *replaced(u8 *s)		/* the text s with its macros replaced */
{
	u8 *r = top;

	push(s, (u8 *)0, (struct macro *)0, 1);
	within++;
	scan();
	within--;
	append(0);
	return r;
}

void expandline(u8 *s)
{
	replaced(s);
}

/* The text of __LINE__ and the others */
static void special(struct macro *m)
{
	static int counter;
	static char when[26];
	char *s;
	time_t now;

	if (when[0] == 0) {
		time(&now);
		strncpy(when, ctime(&now), 25);
	}
	room(30);
	s = (char *)top;
	switch (m->npar) {
	case B_FILE:
		append('"');
		for (s = file->name; *s; s++) {
			if (*s == '\\' || *s == '"')
				append('\\');
			append((int)*s);
		}
		append('"');
		append(0);
		return;
	case B_LINE:
		sprintf(s, "%u", file->line);
		break;
	case B_DATE:
		sprintf(s, "\"%.6s %.4s\"", when + 4, when + 20);
		break;
	case B_TIME:
		sprintf(s, "\"%.8s\"", when + 11);
		break;
	case B_COUNTER:
		sprintf(s, "%d", counter++);
		break;
	}
	top += strlen(s) + 1;
}

/* _Pragma("text") is a line of its own in the output. */
static void pragma(u8 *s)
{
	while (*s && *s != '"')
		s++;
	if (last_ != '\n')
		put((u8 *)"\n", 1);
	put((u8 *)"#pragma ", 8);
	if (*s)
		for (s++; *s && *s != '"'; s++) {
			if (*s == '\\' && s[1])
				s++;
			put(s, 1);
		}
	put((u8 *)"\n", 1);
	outline = -1;
}

/* The place s in the body of m after replaced(), which can take the frame of a body in `later`. *t is the start of the body. */
static u8 *again(struct macro *m, u8 **t, u8 *s)
{
	u8 *b;

	if (!(m->flags & LATER))
		return s;
	b = bodyof(m);
	s = b + (s - *t);
	*t = b;
	return s;
}

/* The text of the macro is the next source. ip is behind its name, or behind its `(`. */
static void expand(struct macro *m)
{
	u8 *mark = top, *r, *s, *t, **a = &args[nargs];
	int n = m->npar, k, got, variadic = m->flags & VARIADIC, omitted;

	if (m->flags & BUILTIN && m->npar != B_PRAGMA) {
		special(m);
		push(mark, mark, m, 0);
		return;
	}
	if (!(m->flags & FUNCTION)) {
		if (!(m->flags & LATER)) {
			push(bodyof(m), (u8 *)0, m, 0);
			return;
		}
		/* its frame can have another page before the end of the body: the body is read from the work area */
		s = bodyof(m);
		k = strlen((char *)s) + 1;
		room(k);
		memcpy((char *)top, (char *)s, k);
		top += k;
		push(mark, mark, m, 0);
		return;
	}
	if (m->flags & BUILTIN)
		n = 1;
	if (nargs + 2 * n + 2 > MAXARGS)
		fatal("too many arguments", nameof(m));
	nargs += 2 * n + 2;
	k = within;
	got = collect(m, a, variadic || m->flags & BUILTIN ? n - 1 : MAXARGS - 3 - (int)(a - args));
	if (got < 0) {
		nargs = a - args;
		top = a[0];
		return;
	}
	mark = a[0];
	if (m->flags & BUILTIN) {
		pragma(a[0]);
		nargs = a - args;
		top = mark;
		return;
	}
	if (got == 1 && n == 0 && empty(a[0]))
		got = 0;
	omitted = got < n || n == 1 && empty(a[0]);
	if (got != n) {
		if (got < n - 1 || got > n || !variadic)
			complain("wrong number of arguments for the macro", nameof(m));
		for (; got < n; got++) {
			a[got] = top;
			append(0);
		}
	}
	for (k = 0; k < n; k++)
		a[n + k] = 0;
	if (n)
		for (s = t = bodyof(m); *s; s++) {
			if (*s == PAR && a[n + (k = s[1] - 1)] == 0) {
				a[n + k] = replaced(a[k]);
				s = again(m, &t, s);
			}
			if (*s == OPT && a[2 * n - 1] == 0) {
				a[2 * n - 1] = replaced(a[n - 1]);
				s = again(m, &t, s);
			}
			if (*s <= STR)
				s++;
		}
	r = top;
	substitute(bodyof(m), a, n, omitted);
	append(0);
	nargs = a - args;
	memmove((char *)mark, (char *)r, top - r);
	top = mark + (top - r);
	push(mark, mark, m, 0);
}

/* ---- The text ---- */

/* The output is at the start of a line, and so is ip. The result is 0 at the end of all files. */
static int newline(void)
{
	u8 *q;
	int n;

	for (;;) {
		if (*ip == 0 && ip == file->safe) {
			if ((q = refill(ip)) != 0)
				ip = q;
			else if (!endfile())
				return 0;
			continue;
		}
		q = blanks(ip);
		if (*q == '#' && (q[1] != '#' || old)) {
			ip = q + 1;
			directive();
			continue;
		}
		if (*q == '\n') {
			ip = q + 1;
			file->line++;
			continue;
		}
		n = file->line - outline;
		if (n)
			newplace(n);
		return 1;
	}
}

/*
 * In a line of an #if, `defined NAME` and `__has_include (...)` stay as they are. The result is their end. If the name of the
 * file comes from a macro, only the name `__has_include` stays.
 */
static u8 *kept(u8 *s, u8 *p)
{
	u8 *q = blanks(p);

	if (*s == 'd') {
		if (*q == '(')
			q = blanks(nameend(blanks(q + 1)));
		else
			return nameend(q);
		return *q == ')' ? q + 1 : q;
	}
	if (*q != '(')
		return p;
	q = blanks(q + 1);
	if (*q != '"' && *q != '<')
		return p;
	while (*q && *q != ')')
		q++;
	return q;
}

/* -C: the comment whose second character is at p goes to the output. The result is its end. */
static u8 *keep(u8 **start, u8 *p)
{
	int c = *p++;
	u8 *s = *start;

	for (;;) {
		if (*p == '\n') {
			if (c == '/' && p[-1] != '\\')
				break;
			p++;
			outline++;
			file->line++;
			emit(s, (int)(p - s));
			s = p;
			if (*p == 0 && p == file->safe) {
				p = refill(p);
				if (p == 0) {
					ip = p = s = file->safe;
					break;
				}
				s = p;
			}
		} else if (c == '*' && *p == '*' && p[1] == '/') {
			p += 2;
			break;
		} else
			p++;
	}
	emit(s, (int)(p - s));
	*start = p;
	return p;
}

/* The macro m from s to p, and the text from *start on is not written yet. The result is the place behind the call. */
static u8 *usemacro(struct macro *m, u8 **start, u8 *s, u8 *p)
{
	ip = p;
	if (m->flags & FUNCTION) {
		if (*p == '(')
			ip++;
		else {
			emit(*start, (int)(s - *start));
			*start = s;
			if (!paren(start))
				return ip;
			s = *start;
		}
	}
	emit(*start, (int)(s - *start));
	emitedge();
	if (m->flags & PLAIN && !(m->flags & FUNCTION)) {
		s = bodyof(m);
		emit(s, (int)strlen((char *)s));
		emitedge();
	} else
		expand(m);
	return *start = ip;
}

/*
 * The text up to the end of a source with `stop`, or up to the end of all files. `start` is the start of the text that is not in the
 * output yet.
 */
void scan(void)
{
	register u8 *p;
	register unsigned h;
	register int c;
	u8 *start, *s;
	struct macro *m;

	if (src->isfile && !newline())
		return;
	p = start = ip;
	for (;;) {
		while ((c = class_[*p++]) == 0)
			;
		switch (c) {
		case C_NAME:
			s = p - 1;
			h = *s;
			for (;;) {
				while (inname[c = *p]) {
					h = (h << 1) + c;
					p++;
				}
				if (c != '\\' || p[1] != '\n' || !src->isfile)
					break;
				p = join(&start, p);
				s += 2;
			}
			h &= 0177777;
			for (m = heads[(h ^ h >> 8) & HEADS - 1]; m; m = m->next)
				if (m->hash == (u8)h && (m->flags & LATER ? named(m, s, (int)(p - s)) :
				    strncmp(m->name, (char *)s, p - s) == 0 && m->name[p - s] == 0))
					break;
			if (m == 0)
				continue;
			if (m->flags & BUSY) {
				if (within) {
					emit(start, (int)(s - start));
					append(PAINT);
					start = s;
				}
				continue;
			}
			if (m->flags & BUILTIN && (m->npar == B_PRAGMA && within || m->npar == B_KEEP)) {
				if (m->npar == B_KEEP && inif)
					p = kept(s, p);
				continue;
			}
			p = usemacro(m, &start, s, p);
			continue;
		case C_DIGIT:
			p = number(p - 1);
			continue;
		case C_POINT:
			if (class_[*p] == C_DIGIT)
				p = number(p);
			continue;
		case C_QUOTE:
			if (old && p[-1] == '\'')
				continue;
			for (s = p, h = p[-1]; (c = *s) != h; s++) {
				if (c == '\\') {
					if (s[1] == '\n') {
						s = join(&start, s) - 1;
						continue;
					}
					s++;
				} else if (c == '\n' || c == 0)
					break;
			}
			if (c == h)
				p = s + 1;
			continue;
		case C_SLASH:
			c = *p;
			if (!src->isfile || c != '*' && c != '/')
				continue;
			if (comments) {
				p = keep(&start, p);
				continue;
			}
			emit(start, (int)(p - 1 - start));
			ip = p + 1;
			comment(c);
			if (!old)
				emit((u8 *)" ", 1);
			p = start = ip;
			continue;
		case C_LINE:
			emit(start, (int)(p - start));
			outline++;
			file->line++;
			ip = p;
			if (!newline())
				return;
			p = start = ip;
			continue;
		case C_BACK:
			if (*p == '\n' && src->isfile)
				p = join(&start, p - 1);
			continue;
		case C_MARK:
			if (src->isfile)
				continue;
			emit(start, (int)(p - 1 - start));
			start = p;
			if (p[-1] == EDGE)
				emitedge();
			else {
				if (within)
					append(PAINT);
				while (inname[*p])
					p++;
			}
			continue;
		case C_ZERO:
			if (src->isfile) {
				if (p - 1 != src->safe)
					continue;	/* a 0 in the file */
				/* something without an end went on up to here */
				ip = p - 1;
				if (!newline())
					return;
				p = start = ip;
				continue;
			}
			emit(start, (int)(p - 1 - start));
			c = src->stop;
			h = src->macro != 0;
			pop();
			if (c)
				return;
			if (h)
				emitedge();
			/* a call can have more than one line: what is behind it has the right line again */
			if (src->isfile && !within && file->line != outline)
				newplace(file->line - outline);
			p = start = ip;
		}
	}
}
