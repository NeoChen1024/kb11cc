/*
 * The preprocessor. It has the options and the output of /lib/cpp of 2.11BSD, and the C of 1999 with some later additions.
 * This file has the files, the lines that start with #, and the options. kmac.c has the text and the macros.
 */
#include <string.h>
#include <stdlib.h>
#include <fcntl.h>
#include "kcpp.h"
#ifndef pdp11
#include <unistd.h>
#endif

struct source *file;
int old, comments, outline, last_ = '\n';
static int markers = 1, depends, macros, assembler, errors;
static int wrong;		/* -E: a warning makes the exit code 1 */

/* ---- Messages ---- */

static void where(char *kind, char *s, char *t)
{
	if (file)
		fprintf(stderr, "%s:%u: ", file->name, file->line);
	fprintf(stderr, t ? "%s%s: %s\n" : "%s%s\n", kind, s, t);
}

void complain(char *s, char *t)
{
	where("", s, t);
	errors = 1;
}

void warn(char *s, char *t)
{
	where("warning: ", s, t);
	errors |= wrong;
}

void fatal(char *s, char *t)
{
	where("", s, t);
	exit(1);
}

/* ---- The output ---- */

static u8 out[1024];
static int nout, outfile = 1;

static void flush(void)
{
	if (nout && !depends && !macros && write(outfile, (char *)out, nout) != nout)
		fatal("the output is not complete", (char *)0);
	nout = 0;
}

void put(u8 *s, int n)
{
	int k;

	if (n == 0)
		return;
	last_ = s[n - 1];
	while (n) {
		k = sizeof(out) - nout;
		if (k > n)
			k = n;
		memcpy((char *)out + nout, (char *)s, k);
		nout += k;
		s += k;
		n -= k;
		if (nout == sizeof(out))
			flush();
	}
}

static void marker(void)		/* the line and the name of the file */
{
	char s[24];

	if (last_ != '\n')
		put((u8 *)"\n", 1);
	outline = file->line;
	if (!markers)
		return;
	sprintf(s, "# %u \"", file->line);
	put((u8 *)s, (int)strlen(s));
	put((u8 *)file->name, (int)strlen(file->name));
	put((u8 *)"\"\n", 2);
}

void newplace(int n)
{
	if (n < 0 || n > 8 || !markers)
		marker();
	else {
		put((u8 *)"\n\n\n\n\n\n\n\n", n);
		outline = file->line;
	}
}

/* ---- Files ---- */

#define BLOCK 512		/* bytes for a read(). The buffer of a file has two of them, or more for a long line */
#define MAXDIR 40
static char *dirs[MAXDIR];	/* -I, then -S and the one of the system */
static int ndirs, nown;
static char *object;		/* -M: the name of the object */

/* #if, #ifdef and the others that have no #endif yet */
#define MAXIF 60
static u8 ifs[MAXIF];
static int nifs;
#define TAKEN 1			/* one of the parts was in the program */
#define LAST 2			/* #else was there */

/* The last end of a line in the buffer, or 0. A line that goes on after it does not count. */
static u8 *lastline(struct source *f)
{
	u8 *p;

	for (p = f->end; --p >= f->buf; )
		if (*p == '\n' && (p == f->buf || p[-1] != '\\'))
			return p + 1;
	return 0;
}

u8 *refill(u8 *keep)
{
	struct source *f = file;
	int n = f->end - keep, k;
	u8 *b;

	*f->safe = f->held;
	if (f->eof && keep == f->end) {
		*f->safe = 0;
		return 0;
	}
	memmove((char *)f->buf, (char *)keep, n);
	f->end = f->buf + n;
	for (;;) {
		k = f->size - (f->end - f->buf);
		if (k < BLOCK) {
			n = f->end - f->buf;
			f->size += BLOCK;
			b = (u8 *)realloc((char *)f->buf, f->size + 3);
			if (b == 0)
				fatal("no memory for a long line", (char *)0);
			f->buf = b;
			f->end = b + n;
			continue;
		}
		k = f->eof ? 0 : read(f->fd, (char *)f->end, BLOCK);
		if (k <= 0) {
			f->eof = 1;
			if (f->end > f->buf && f->end[-1] != '\n')
				*f->end++ = '\n';
			f->safe = f->end;
			break;
		}
		n = f->end - f->buf;
		f->end += k;
		f->safe = lastline(f);
		/* there must be more than what was there before: the reader waits for it */
		if (f->safe && f->safe - f->buf > n)
			break;
	}
	f->held = *f->safe;
	*f->safe = 0;
	if (f->safe == f->buf)
		return 0;
	return f->buf;
}

static void openfile(char *name, int fd, int system)
{
	struct source *f = (struct source *)calloc(1, sizeof(struct source));
	int n = 0;

	if (f)
		f->buf = (u8 *)malloc(2 * BLOCK + 3);
	if (f == 0 || f->buf == 0)
		fatal("no memory for the file", name);
	for (src = file; src; src = src->up)
		if (++n > 40)
			fatal("too many files in files", name);
	src = file;
	if (src)
		src->p = ip;
	f->up = src;
	f->isfile = 1;
	f->size = 2 * BLOCK;
	f->end = f->safe = f->buf;
	f->held = 0;
	*f->safe = 0;
	f->fd = fd;
	f->line = 1;
	f->ifs = nifs;
	f->name = f->path = name;
	f->system = system;
	src = file = f;
	ip = f->buf;
	if (depends)
		printf("%s: %s\n", object, name);
	marker();
}

int endfile(void)
{
	struct source *f = file;

	if (nifs > f->ifs) {
		complain("#if has no #endif", (char *)0);
		nifs = f->ifs;
	}
	close(f->fd);
	if (f->up == 0)
		return 0;
	src = file = f->up;
	ip = file->p;
	free((char *)f->buf);
	free((char *)f);
	marker();
	return 1;
}

static char *copy(char *s)
{
	char *t = malloc(strlen(s) + 1);

	if (t == 0)
		fatal("no memory", (char *)0);
	return strcpy(t, s);
}

/* Looks for the name behind an #include, with its first character " or <. The result is an open file, or -1, and its name in path. */
static int search(char *s, char *path, int *system)
{
	int k, fd, n;
	char *t;

	for (k = *s == '"' ? -1 : 0; k < ndirs; k++) {
		if (s[1] == '/')
			*path = 0;
		else if (k < 0) {
			t = strrchr(file->path, '/');
			n = t ? t + 1 - file->path : 0;
			strncpy(path, file->path, n);
			path[n] = 0;
		} else {
			strcpy(path, dirs[k]);
			strcat(path, "/");
		}
		if (strlen(path) + strlen(s) > 250)
			fatal("the name of a file is too long", s);
		strcat(path, s + 1);
		fd = open(path, 0);
		if (fd >= 0) {
			*system = k;
			return fd;
		}
		if (s[1] == '/')
			break;
	}
	return -1;
}

/* ---- The lines with # ---- */

/* The rest of the line without comments, at the top of the work area. ip goes to the next line. */
static u8 *rest(void)
{
	register u8 *p = ip;
	u8 *r, *e;
	int c;

	room(9);
	r = top;
	for (;;) {
		c = *p++;
		if (c == '\n')
			break;
		if (c == '\\' && *p == '\n') {
			p++;
			file->line++;
			continue;
		}
		if (c == '/' && (*p == '*' || *p == '/')) {
			c = *p;
			ip = p + 1;
			comment(c);
			p = ip;
			append(old ? EDGE : ' ');	/* -t: a comment in a macro ends a name, but nothing is in its place */
			if (*p == 0 && p == file->safe)
				break;		/* a comment without an end */
			continue;
		}
		if (class_[c] == C_QUOTE && (!old || c == '"')) {
			/* its end can be behind the end of a line that goes on */
			for (e = p; *e != c && *e != '\n' && *e; e++)
				if (*e == '\\')
					e++;
			if (*e == c || *e == '\n' && 0) {
				append(c);
				while (p < e)
					if (*p == '\\' && p[1] == '\n') {
						p += 2;
						file->line++;
					} else {
						if (*p <= PAINT && *p) {
							append('\\');
							append('0');
							append('0');
							append('0' + *p++);
							if (top[-1] == '8') {
								top -= 2;
								append('1');
								append('0');
							}
							continue;
						}
						if (*p == '\\')
							append((int)*p++);
						append((int)*p++);
					}
				p++;
			}
		}
		append(c);
	}
	append(0);
	ip = p;
	file->line++;
	return r;
}

/* ---- #if ---- */

static u8 *e_;			/* the text */
struct number {
	i32 n;
	int isunsigned;
};
static int dead;		/* the value has no use: a division by 0 is no error */

static int peek_(void)
{
	while (*e_ == ' ' || *e_ == '\t' || *e_ == EDGE || *e_ == PAINT || *e_ == '\f' || *e_ == '\r')
		e_++;
	return *e_;
}

static void conditional(struct number *r);

static i32 character(void)	/* behind the ' */
{
	i32 n = 0;
	int c, k;

	while (*e_ && *e_ != '\'') {
		c = *e_++;
		if (c == '\\') {
			c = *e_++;
			switch (c) {
			case 'n': c = '\n'; break;
			case 't': c = '\t'; break;
			case 'r': c = '\r'; break;
			case 'b': c = '\b'; break;
			case 'f': c = '\f'; break;
			case 'v': c = 013; break;
			case 'a': c = 7; break;
			case 'x':
				for (c = 0; (k = *e_) >= '0' && k <= '9' || (k |= 040) >= 'a' && k <= 'f'; e_++)
					c = c << 4 | (k <= '9' ? k - '0' : k - 'a' + 10);
				break;
			default:
				if (c >= '0' && c <= '7')
					for (c -= '0', k = 1; k < 3 && *e_ >= '0' && *e_ <= '7'; k++)
						c = c << 3 | *e_++ - '0';
			}
		}
		n = n << 8 | c & 0377;
	}
	if (*e_)
		e_++;
	return n < 256 && n > 127 ? n - 256 : n;
}

/* Behind `__has_include`. A function of its own, because primary() calls itself and these names need much of the stack. */
static int hasinclude(void)
{
	char name[250], path[256];
	int c, fd, k;

	e_++;
	c = peek_();
	if (c == '<' || c == '"') {
		name[0] = *e_++;
		c = c == '<' ? '>' : c;
		for (k = 1; *e_ && *e_ != c && k < 249; e_++)
			if (*e_ != EDGE && *e_ != PAINT)
				name[k++] = *e_;
		name[k] = 0;
	} else
		c = 0;
	if (*e_ != c || peek_() == 0) {
		complain("#if: __has_include needs the name of a file", (char *)0);
		*e_ = 0;
		return 0;
	}
	e_++;
	if (peek_() != ')') {
		complain("#if: a ) is missing", (char *)0);
		*e_ = 0;
		return 0;
	}
	e_++;
	fd = search(name, path, &k);
	if (fd >= 0)
		close(fd);
	return fd >= 0;
}

static void primary(struct number *r)
{
	int c = peek_(), base, k;
	u8 *s;

	r->n = 0;
	r->isunsigned = 0;
	if (c == '(') {
		e_++;
		conditional(r);
		if (peek_() != ')')
			complain("#if: a ) is missing", (char *)0);
		else
			e_++;
	} else if (c == '-' || c == '+' || c == '~' || c == '!') {
		e_++;
		primary(r);
		if (c == '-')
			r->n = -(u32)r->n;
		else if (c == '~')
			r->n = ~r->n;
		else if (c == '!') {
			r->n = r->n == 0;
			r->isunsigned = 0;
		}
	} else if (class_[c] == C_DIGIT) {
		base = 10;
		if (c == '0') {
			base = 8;
			if ((e_[1] | 040) == 'x') {
				base = 16;
				e_ += 2;
			}
		}
		for (; inname[c = *e_]; e_++) {
			k = c <= '9' ? c - '0' : (c | 040) - 'a' + 10;
			if (k >= base)
				break;
			if ((u32)r->n >> 28 && base == 16 || (u32)r->n >> 29 && base == 8 ||
			    base == 10 && ((u32)r->n > 429496729L || (u32)r->n == 429496729L && k > 5))
				warn("#if: a number is too large", (char *)0);
			r->n = (u32)r->n * base + k;
		}
		if (r->n < 0)
			r->isunsigned = 1;
		for (; (c = *e_ | 040) == 'u' || c == 'l'; e_++)
			if (c == 'u')
				r->isunsigned = 1;
		if (inname[*e_] || *e_ == '.')
			complain("#if: wrong number", (char *)0);
	} else if (c == '\'') {
		e_++;
		r->n = character();
	} else if (class_[c] == C_NAME) {
		s = e_;
		e_ = nameend(s);
		if (e_ - s == 7 && strncmp((char *)s, "defined", 7) == 0) {
			c = peek_() == '(';
			if (c)
				e_++;
			peek_();
			s = e_;
			e_ = nameend(s);
			if (s == e_)
				complain("#if: `defined` needs a name", (char *)0);
			r->n = lookup(s, (int)(e_ - s)) != 0;
			if (c && peek_() == ')')
				e_++;
		} else if (e_ - s == 13 && strncmp((char *)s, "__has_include", 13) == 0 && peek_() == '(') {
			r->n = hasinclude();
		}
	} else
		complain("#if: wrong expression", (char *)0);
}

/* An operator with two operands: its code and in *level how strong it is, or 0. */
static int operator_(int *level)
{
	int a = peek_(), b = a ? e_[1] : 0;

	switch (a) {
	case '*': case '/': case '%':
		*level = 10;
		return a;
	case '+': case '-':
		*level = 9;
		return a;
	case '<': case '>':
		*level = 7;
		if (b == a) {
			*level = 8;
			return a == '<' ? 'l' : 'r';
		}
		return b != '=' ? a : a == '<' ? 'k' : 'g';
	case '=': case '!':
		*level = 6;
		return b != '=' ? 0 : a == '=' ? 'e' : 'n';
	case '&':
		*level = b == a ? 2 : 5;
		return b == a ? 'a' : a;
	case '^':
		*level = 4;
		return a;
	case '|':
		*level = b == a ? 1 : 3;
		return b == a ? 'o' : a;
	}
	return 0;
}

static void binary(struct number *l, int least)
{
	struct number r;
	int op, level, u, was;
	i32 a, b;

	primary(l);
	while ((op = operator_(&level)) != 0 && level >= least) {
		e_ += op >= 'a' && op <= 'z' ? 2 : 1;
		was = dead;
		if (op == 'a' && l->n == 0 || op == 'o' && l->n != 0)
			dead = 1;
		binary(&r, level + 1);
		dead = was;
		a = l->n;
		b = r.n;
		u = l->isunsigned || r.isunsigned;
		if (level < 3 || level == 6 || level == 7)
			l->isunsigned = 0;
		else if (level != 8)
			l->isunsigned = u;
		switch (op) {
		case '*': a = (u32)a * (u32)b; break;
		case '/': case '%':
			if (b == 0) {
				if (!dead)
					complain("#if: a division by 0", (char *)0);
				a = 0;
			} else if (u)
				a = op == '/' ? (u32)a / (u32)b : (u32)a % (u32)b;
			else if (b == -1)
				a = op == '/' ? (i32)-(u32)a : 0;
			else
				a = op == '/' ? a / b : a % b;
			break;
		case '+': a = (u32)a + (u32)b; break;
		case '-': a = (u32)a - (u32)b; break;
		case 'l': a = (u32)a << (int)(b & 31); break;
		case 'r': a = l->isunsigned ? (u32)a >> (int)(b & 31) : a >> (int)(b & 31); break;
		case '<': a = u ? (u32)a < (u32)b : a < b; break;
		case '>': a = u ? (u32)a > (u32)b : a > b; break;
		case 'k': a = u ? (u32)a <= (u32)b : a <= b; break;
		case 'g': a = u ? (u32)a >= (u32)b : a >= b; break;
		case 'e': a = a == b; break;
		case 'n': a = a != b; break;
		case '&': a &= b; break;
		case '^': a ^= b; break;
		case '|': a |= b; break;
		case 'a': a = a && b; break;
		case 'o': a = a || b; break;
		}
		l->n = a;
	}
}

static void conditional(struct number *r)
{
	struct number a, b;
	int was = dead;

	binary(r, 1);
	if (peek_() != '?')
		return;
	e_++;
	if (r->n == 0)
		dead = 1;
	conditional(&a);
	dead = was;
	if (peek_() != ':') {
		complain("#if: a : is missing", (char *)0);
		return;
	}
	e_++;
	if (r->n)
		dead = 1;
	conditional(&b);
	dead = was;
	r->n = r->n ? a.n : b.n;
	r->isunsigned = a.isunsigned || b.isunsigned;
}

static int value(void)			/* of the rest of the line */
{
	u8 *mark = top, *s;
	struct number r;

	s = rest();
	file->line--;		/* for the messages */
	inif = 1;
	e_ = top;
	expandline(s);
	inif = 0;
	conditional(&r);
	if (peek_())
		complain("#if: wrong expression", (char *)0);
	file->line++;
	top = mark;
	return r.n != 0;
}

static int isdefined(void)		/* the name in the rest of the line */
{
	u8 *mark = top, *s = blanks(rest()), *e = nameend(s);

	if (s == e)
		complain("#ifdef needs a name", (char *)0);
	top = mark;
	return lookup(s, (int)(e - s)) != 0;
}

static void restofline(void)
{
	u8 *mark = top;

	rest();
	top = mark;
}

/* The number of the word behind the #, and ip goes behind it. */
enum { D_NONE, D_DEFINE, D_INCLUDE, D_IFDEF, D_IFNDEF, D_IF, D_ENDIF, D_ELSE, D_UNDEF, D_ELIF, D_ELIFDEF, D_ELIFNDEF, D_LINE, D_ERROR, D_WARNING, D_PRAGMA, D_IDENT };
static char *words[] = {
	"", "define", "include", "ifdef", "ifndef", "if", "endif", "else", "undef", "elif", "elifdef", "elifndef", "line", "error", "warning",
	"pragma", "ident"
};

static int word(void)
{
	u8 *s = blanks(ip);
	int n, k;

	ip = nameend(s);
	n = ip - s;
	for (k = 1; k <= D_IDENT; k++)
		if (*s == (u8)words[k][0] && strncmp((char *)s, words[k], n) == 0 && words[k][n] == 0)
			return k;
	ip = s;
	return D_NONE;
}

/* Goes over the lines up to the part of an #if that belongs to the program, or behind the #endif. */
static void skipping(void)
{
	register u8 *p;
	u8 *q, *s;
	int deep = 0, k, c;

	for (;;) {
		if (*ip == 0 && ip == file->safe) {
			q = refill(ip);
			if (q == 0)
				return;
			ip = q;
		}
		p = blanks(ip);
		if (*p == '#') {
			ip = p + 1;
			k = word();
			switch (k) {
			case D_IF: case D_IFDEF: case D_IFNDEF:
				deep++;
				break;
			case D_ENDIF:
				if (deep-- == 0) {
					nifs--;
					restofline();
					return;
				}
				break;
			case D_ELSE:
				if (deep)
					break;
				if (ifs[nifs - 1] & LAST)
					warn("a second #else", (char *)0);
				k = ifs[nifs - 1];
				ifs[nifs - 1] |= TAKEN | LAST;
				if (k & TAKEN)
					break;
				restofline();
				return;
			case D_ELIF: case D_ELIFDEF: case D_ELIFNDEF:
				if (deep || ifs[nifs - 1] & TAKEN)
					break;
				if (k == D_ELIF ? value() : isdefined() == (k == D_ELIFDEF)) {
					ifs[nifs - 1] |= TAKEN;
					return;
				}
				continue;
			}
			p = ip;
		}
		for (;;) {
			while ((c = class_[*p++]) < C_QUOTE)
				;
			if (c == C_LINE) {
				file->line++;
				break;
			}
			if (c == C_QUOTE && (p[-1] == '"' || !old)) {
				for (s = p, k = p[-1]; *s != k && *s != '\n' && *s; s++)
					if (*s == '\\' && *++s == '\n')
						file->line++;
				if (*s == k)
					p = s + 1;
			} else if (c == C_SLASH && (*p == '*' || *p == '/')) {
				c = *p;
				ip = p + 1;
				comment(c);
				p = ip;
				if (*p == 0 && p == file->safe)
					break;
			} else if (c == C_BACK && *p == '\n') {
				p++;
				file->line++;
			}
		}
		ip = p;
	}
}

static void condition(int yes)
{
	if (nifs == MAXIF)
		fatal("too many #if in #if", (char *)0);
	ifs[nifs++] = yes ? TAKEN : 0;
	if (!yes)
		skipping();
}

static void include(void)
{
	u8 *mark = top, *s, *e;
	char path[256];
	int fd, system, q;

	s = blanks(ip);
	q = *s == '<' ? '>' : *s;
	if (q == '>' || q == '"') {
		/* not rest(): a name can have the start of a comment in it */
		for (e = s + 1; *e != q && *e != '\n'; e++)
			;
		if (*e == q) {
			ip = e + 1;
			for (; s < e; s++)
				append((int)*s);
			append(0);
			s = mark;
			restofline();
		} else
			s = rest();
	} else {
		s = rest();
		e_ = top;
		expandline(s);
		peek_();
		for (s = e = e_; *e_; e_++)
			if (*e_ != EDGE && *e_ != PAINT)
				*e++ = *e_;
		*e = 0;
		q = *s == '<' ? '>' : *s;
		for (e = s + 1; *s && *e && *e != q; e++)
			;
		*e = 0;
	}
	top = mark;
	if (*s != '"' && *s != '<') {
		file->line--;
		complain("#include needs the name of a file", (char *)0);
		file->line++;
		return;
	}
	fd = search((char *)s, path, &system);
	if (fd < 0) {
		file->line--;
		fatal("no such file", (char *)s + 1);
	}
	openfile(copy(path), fd, system);
}

static void newline_(u8 *s)		/* #line, or `# NUMBER "file"` */
{
	u8 *mark = top;
	unsigned n = 0;
	int k;

	e_ = top;
	expandline(s);
	if (class_[peek_()] != C_DIGIT) {
		complain("#line needs a number", (char *)0);
		top = mark;
		return;
	}
	for (; class_[*e_] == C_DIGIT; e_++)
		n = n * 10 + *e_ - '0';
	file->line = n;
	if (peek_() == '"') {
		for (k = 1; e_[k] && e_[k] != '"'; k++)
			;
		e_[k] = 0;
		file->name = copy((char *)e_ + 1);
	}
	top = mark;
	marker();
}

/* ip is behind the #. At the end, it is at the start of a line, perhaps of another file. */
void directive(void)
{
	u8 *mark = top, *s;
	int k = word();

	if (src != file && k != D_NONE)
		k = D_NONE;
	switch (k) {
	case D_DEFINE:
		s = rest();
		file->line--;
		top--;
		append(0);
		define(s, 0);
		file->line++;
		break;
	case D_UNDEF:
		s = blanks(rest());
		undefine(s, (int)(nameend(s) - s));
		break;
	case D_INCLUDE:
		include();
		return;
	case D_IFDEF: case D_IFNDEF:
		condition(isdefined() == (k == D_IFDEF));
		break;
	case D_IF:
		condition(value());
		break;
	case D_ELSE: case D_ELIF: case D_ELIFDEF: case D_ELIFNDEF: case D_ENDIF:
		if (nifs == file->ifs) {
			complain("there is no #if for this line", words[k]);
			restofline();
			break;
		}
		restofline();
		if (k == D_ENDIF)
			nifs--;
		else {
			if (ifs[nifs - 1] & LAST) {
				file->line--;
				warn("a second #else", (char *)0);
				file->line++;
			}
			if (k == D_ELSE)
				ifs[nifs - 1] |= LAST;
			skipping();
		}
		break;
	case D_LINE:
		newline_(rest());
		break;
	case D_ERROR: case D_WARNING:
		s = blanks(rest());
		file->line--;
		(k == D_ERROR ? complain : warn)(k == D_ERROR ? "#error" : "#warning", (char *)s);
		file->line++;
		break;
	case D_PRAGMA:
		s = rest();
		file->line--;
		if (file->line != outline || last_ != '\n')
			newplace(file->line - outline);
		put((u8 *)"#pragma", 7);
		put(s, (int)strlen((char *)s));
		put((u8 *)"\n", 1);
		file->line++;
		outline++;
		break;
	case D_IDENT:
		restofline();
		break;
	default:
		s = blanks(rest());
		if (class_[*s] == C_DIGIT)
			newline_(s);
		else if (*s && !assembler) {
			file->line--;
			complain("wrong line with #", (char *)s);
			file->line++;
		}
	}
	top = mark;
}

/* ---- The options ---- */

static void characters(void)
{
	int c;

	for (c = 0; c < 256; c++) {
		if (c >= 'a' && c <= 'z' || c >= 'A' && c <= 'Z' || c == '_')
			class_[c] = C_NAME;
		if (c >= '0' && c <= '9')
			class_[c] = C_DIGIT;
		inname[c] = class_[c] != 0;
	}
	class_['"'] = class_['\''] = C_QUOTE;
	class_['/'] = C_SLASH;
	class_['\n'] = C_LINE;
	class_['\\'] = C_BACK;
	class_['.'] = C_POINT;
	class_[0] = C_ZERO;
	class_[EDGE] = class_[PAINT] = C_MARK;
}

static void option(char *s)		/* -D: NAME or NAME=VALUE */
{
	u8 *mark, *t;

	room(9);
	mark = top;
	for (; *s && *s != '='; s++)
		append((int)*s & 0377);
	append(' ');
	if (*s)
		s++;
	else
		s = "1";
	while (*s)
		append((int)*s++ & 0377);
	append(0);
	t = mark;
	define(t, 1);
	top = mark;
}

static void adddir(char *s)
{
	if (ndirs == MAXDIR)
		fatal("too many directories", s);
	dirs[ndirs++] = s;
}

static void usage(void)
{
	fatal("usage: kcpp [-ACEMPt] [-dM] [-D NAME[=TEXT]] [-U NAME] [-I DIRECTORY] [-S DIRECTORY] [-i FILE] [FILE [OUTPUT]]", (char *)0);
}

#define MAXEARLY 10
static char *early[MAXEARLY];	/* the files of -i */
static int nearly;
#define MAXPATH 256

static char *names[2] = { "-", "-" };

static void arguments(int argc, char **argv)
{
	int i, k, n = 0;
	char *s, *t;
	static char *first[] = { "pdp11", "unix", "BSD2_11", "__pdp11__", "__BSD2_11__" };

	/* first the directories, because -i needs them, and the old rules, because -D needs them */
	for (k = 0; k < 3; k++) {
		if (k == 2) {
			for (i = 0; i < 5; i++)
				option(first[i]);
			builtin("__FILE__", B_FILE);
			builtin("__LINE__", B_LINE);
			builtin("__COUNTER__", B_COUNTER);
			builtin("_Pragma", B_PRAGMA);
			builtin("defined", B_KEEP);
			builtin("__has_include", B_KEEP);
			if (!old) {
				builtin("__DATE__", B_DATE);
				builtin("__TIME__", B_TIME);
				option("__STDC__=1");
				option("__STDC_VERSION__=199901L");
			}
		}
		for (i = 1, n = 0; i < argc; i++) {
			s = argv[i];
			if (*s != '-' || s[1] == 0) {
				if (n == 2)
					usage();
				names[n++] = s;
				continue;
			}
			while (*++s) {
				if (strchr("DUISi", *s)) {
					t = s[1] ? s + 1 : ++i < argc ? argv[i] : (char *)0;
					if (t == 0)
						usage();
					if (*s == 'I' && k == 0 || *s == 'S' && k == 1)
						adddir(t);
					else if (*s == 'D' && k == 2)
						option(t);
					else if (*s == 'U' && k == 2)
						undefine((u8 *)t, (int)strlen(t));
					else if (*s == 'i' && k == 2) {
						if (nearly == MAXEARLY || strlen(t) > MAXPATH - 2)
							usage();
						early[nearly++] = t;
					}
					break;
				}
				if (*s == 'd') {
					macros = strchr(s, 'M') != 0;
					break;
				}
				if (*s == 'C')
					comments = 1;
				else if (*s == 'P')
					markers = 0;
				else if (*s == 't')
					old = 1;
				else if (*s == 'M')
					depends = 1;
				else if (*s == 'A')
					assembler = 1;
				else if (*s == 'E')
					wrong = 1;
				else if (*s != 'v' && *s != 'V')
					usage();
			}
		}
		if (k == 0)
			nown = ndirs;
	}
#ifdef pdp11
	adddir("/usr/include");
#endif
}

int main(int argc, char **argv)
{
	int fd, system;
	char *s, *t, path[MAXPATH];

	characters();
	room(1);
	arguments(argc, argv);
	if (strcmp(names[0], "-") == 0) {
		fd = 0;
		names[0] = "";
	} else if ((fd = open(names[0], 0)) < 0)
		fatal("cannot open", names[0]);
	if (strcmp(names[1], "-") && (outfile = creat(names[1], 0666)) < 0)
		fatal("cannot write", names[1]);
	if (depends) {
		s = strrchr(names[0], '/');
		object = copy(s ? s + 1 : names[0]);
		s = strrchr(object, '.');
		if (s && s[1])
			strcpy(s, ".o");
	}
	outline = 1;
	openfile(names[0], fd, -1);
	/* -i, the last one first */
	while (nearly) {
		path[0] = '"';
		strcpy(path + 1, early[--nearly]);
		t = copy(path);
		fd = search(t, path, &system);
		if (fd < 0)
			fatal("no such file", t + 1);
		openfile(copy(path), fd, system);
	}
	scan();
	flush();
	if (macros)
		listall();
	if (fflush(stdout) != 0 || ferror(stdout))
		errors = 1;
	return errors;
}
