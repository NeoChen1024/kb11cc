/* The tokens, the names, and the memory. */
#include "k1.h"
#include "tmpmem.h"

#define HASH 128

int tok, errors, inblock;
int traditional;
struct name *tokname;
i32 tokval;
struct type *toktype;
u16 tokf[4];
char *tokstr;
int toklen;

static struct name *names[HASH], *before[HASH];	/* and those before the function */
char *strbuf;
static int c = '\n';		/* the next character */
static int line = 1;
static char file[80];
int tokline;
int debugging;
struct name *source;		/* the file of the line, or 0: see sourcename() */
static int peeked;		/* a token after this one is known */
static struct { int tok, line; struct name *name; i32 val; struct type *type; } ahead;

/* ---- The memory ---- */

/* Three chains of blocks: for the complete file, for the function, and for the trees. */
#define CHUNK 504
#ifdef pdp11
#define ALIGN 1
#else
#define ALIGN 7
#endif
struct chunk {
	struct chunk *next;
	int used, size;
};
#define HEAD ((sizeof(struct chunk) + ALIGN) & ~ALIGN)
static struct chunk *chunks[3];

static char *get_(int a, int n)
{
	struct chunk *k = chunks[a];
	char *p;
	int want;

	n = (n + ALIGN) & ~ALIGN;
	if (k == 0 || k->used + n > k->size) {
		want = n > CHUNK ? n : CHUNK;
		k = (struct chunk *)malloc((unsigned)(want + HEAD));
		if (k == 0)
			fatal("no memory");
		k->next = chunks[a];
		k->used = 0;
		k->size = want;
		chunks[a] = k;
	}
	p = (char *)k + HEAD + k->used;
	k->used += n;
	memset(p, 0, n);
	return p;
}

char *alloc(int n)
{
	return get_(inblock, n);
}

char *nalloc(int n)
{
	return get_(2, n);
}

void mark(struct mark *m)
{
	m->k = chunks[2];
	m->used = m->k ? m->k->used : 0;
}

static void freeto(int a, struct chunk *last)
{
	struct chunk *k;

	while ((k = chunks[a]) != last) {
		chunks[a] = k->next;
		free((char *)k);
	}
}

void release(struct mark *m)
{
	freeto(2, m->k);
	if (m->k)
		m->k->used = m->used;
}

void unalloc(char *p, int n)
{
	struct chunk *k = chunks[inblock];

	n = (n + ALIGN) & ~ALIGN;
	if (p + n == (char *)k + HEAD + k->used)
		k->used -= n;
}

void startblock(void)
{
	inblock = 1;
	memcpy((char *)before, (char *)names, sizeof(names));
}

void freeblock(void)
{
	/* the token behind the function can have a name that is new */
	if (tok == T_NAME)
		strcpy(strbuf, textof(tokname));
	inblock = 0;
	freeto(1, (struct chunk *)0);
	memcpy((char *)names, (char *)before, sizeof(names));
	if (tok == T_NAME)
		tokname = intern(strbuf, (int)strlen(strbuf));
}

/* ---- Messages ---- */

void error(char *text, char *arg)
{
	fprintf(stderr, "%s:%d: %s%s\n", file, line, text, arg ? arg : "");
	if (++errors > 20)
		exit(1);
}

void warn(char *text, char *arg)
{
	fprintf(stderr, "warning: %s:%d: %s%s\n", file, line, text, arg ? arg : "");
}

void only(char *text, char *arg)
{
	if (traditional)
		warn(text, arg);
	else
		error(text, arg);
}

void fatal(char *text)
{
	error(text, (char *)0);
	exit(1);
}

/* ---- Names ---- */

/*
 * The texts of the names of the complete file are in the memory up to NAMES bytes of them. The text of a later one is in a table
 * of libtmpmem (docs/tmpmem.md): then its text[] has LATER, its number in two bytes, and 8 other bits of its hash.
 */
#define NAMES 8192
#define NAMEPAGE 512
#define NAMEFRAMES 4
static unsigned kept;		/* bytes of the texts of names of the complete file in the memory */
static struct tmstr *later;	/* with its frames, from the first name in it */

char *textof(struct name *n)
{
	u8 *t = (u8 *)n->text;	/* more than 2 bytes */
	char *s;

	if (t[0] != LATER)
		return n->text;
	if ((s = tmstr_get(later, (unsigned)t[1] | (unsigned)t[2] << 8)) == 0)
		fatal("cannot use the file for the names");
	return s;
}

struct name *intern(char *s, int n)
{
	static char *text;	/* behind the frames of `later` */
	unsigned h = 0, k, first = n ? (u8)*s : 0;
	int i;
	struct name *p;
	char *q;
	u8 *t;

	for (i = 0; i < n; i++)
		h = (h * 31 + (s[i] & 0177)) & 077777;
	/* a name with its text in `later` starts with LATER. So a name that starts with it (#line) is always there */
	for (p = names[h % HASH]; p; p = p->link) {
		t = (u8 *)p->text;
		if (*t != LATER ? *t == first && strncmp(p->text, s, n) == 0 && p->text[n] == 0 :
		    t[3] == (u8)(h >> 7) && strncmp(q = textof(p), s, n) == 0 && q[n] == 0)
			return p;
	}
	if (first == LATER && n >= NAMEPAGE)
		fatal("a name is too long");
	if (first != LATER && (inblock || kept + n + 1 <= NAMES || n >= NAMEPAGE)) {
		p = (struct name *)alloc((int)sizeof(struct name) + n - 1);
		strncpy(p->text, s, n);
		if (!inblock)
			kept += n + 1;
	} else {
		if (later == 0) {
			if ((later = (struct tmstr *)malloc(sizeof(struct tmstr) + (NAMEFRAMES + 1) * NAMEPAGE)) == 0)
				fatal("no memory");
			q = (char *)(later + 1);
			tmstr_init(later, q, NAMEPAGE, NAMEFRAMES);
			text = q + NAMEFRAMES * NAMEPAGE;
		}
		memcpy(text, s, n);
		text[n] = 0;
		if ((k = tmstr_put(later, text)) == TMSTR_NONE)
			fatal(later->mem.err ? "cannot use the file for the names" : "the names have more than 64 KiB");
		p = (struct name *)alloc((int)sizeof(struct name) + 2);
		t = (u8 *)p->text;
		t[0] = LATER;
		t[1] = (u8)k;
		t[2] = (u8)(k >> 8);
		t[3] = (u8)(h >> 7);
	}
	p->link = names[h % HASH];
	names[h % HASH] = p;
	return p;
}

struct name *sourcename(void)
{
	if (source == 0)
		source = intern(file, (int)strlen(file));
	return source;
}

static char *words[] = {
	"asm", "auto", "break", "case", "char", "const", "continue", "default", "do", "double", "else", "enum", "extern", "float",
	"for", "goto", "if", "inline", "int", "long", "register", "restrict", "return", "short", "signed", "sizeof", "static", "struct",
	"switch", "typedef", "union", "unsigned", "void", "volatile", "while", "_Bool", 0
};

void lexinit(void)
{
	int i;
	struct sym *s;

	for (i = 0; words[i]; i++)
		if (!traditional || i != T_INLINE - T_ASM) {
			s = newsym(intern(words[i], (int)strlen(words[i])), (struct type *)0, C_WORD);
			s->name->sym = s;
			s->word_ = i;
		}
	next();
}

/* ---- Characters ---- */

static void get(void)
{
	c = getchar();
	if (c == '\n')
		line++;
}

/* A line of cpp: # NUMBER "FILE" ... */
static void directive(void)
{
	int n = 0, i = 0;

	get();
	while (c == ' ' || c == '\t' || (c >= 'a' && c <= 'z'))
		get();
	if (c >= '0' && c <= '9') {
		while (c >= '0' && c <= '9') {
			n = n * 10 + c - '0';
			get();
		}
		while (c == ' ')
			get();
		if (c == '"') {
			get();
			while (c != '"' && c != '\n' && c != EOF) {
				if (i < (int)sizeof(file) - 1)
					file[i++] = c;
				get();
			}
			file[i] = 0;
			source = 0;
		}
		line = n;
		while (c != '\n' && c != EOF)
			c = getchar();
		return;
	}
	while (c != '\n' && c != EOF)
		get();
}

static int isletter(int k)
{
	return (k >= 'a' && k <= 'z') || (k >= 'A' && k <= 'Z') || k == '_';
}

static int digit(int k)
{
	if (k >= '0' && k <= '9')
		return k - '0';
	if (k >= 'a' && k <= 'f')
		return k - 'a' + 10;
	if (k >= 'A' && k <= 'F')
		return k - 'A' + 10;
	return 99;
}

/* A character of a string or of a character constant, after the first look at it. */
static int character(void)
{
	int k = c, n;

	get();
	if (k != '\\')
		return k;
	k = c;
	get();
	switch (k) {
	case 'n': return '\n';
	case 't': return '\t';
	case 'b': return '\b';
	case 'r': return '\r';
	case 'f': return '\f';
	case 'v': return 013;
	case 'a': return 07;
	case 'x':
		n = 0;
		while (digit(c) < 16) {
			n = (n << 4 | digit(c)) & 0377;
			get();
		}
		return n;
	}
	if (k < '0' || k > '7')
		return k;
	n = k - '0';
	for (k = 0; k < 2 && c >= '0' && c <= '7'; k++) {
		n = n * 8 + c - '0';
		get();
	}
	return n & 0377;
}

/* ---- Numbers ---- */

static int number(void)
{
	char s[60];
	int n = 0, base = 10, real = 0, i, uns = 0, lng = 0, big = 0;
	u32 v = 0, limit;

	for (;;) {
		if (n < (int)sizeof(s) - 1)
			s[n++] = c;
		i = c;
		get();
		if (c == '.')
			real = 1;
		else if ((i == 'e' || i == 'E') && !(s[0] == '0' && (s[1] == 'x' || s[1] == 'X'))) {
			real = 1;
			if (c != '+' && c != '-' && !(c >= '0' && c <= '9'))
				break;
		} else if (!isletter(c) && !(c >= '0' && c <= '9'))
			break;
	}
	s[n] = 0;
	if (s[0] == '.')
		real = 1;
	if (real) {
		i = s[n - 1];
		toktype = i == 'f' || i == 'F' ? &tfloat : &tdouble;
		d_parse(s, tokf);
		if (toktype == &tfloat)
			d_round(tokf);
		return T_FNUM;
	}
	i = 0;
	if (s[0] == '0') {
		base = 8;
		if (s[1] == 'x' || s[1] == 'X') {
			base = 16;
			i = 2;
		}
	}
	limit = (u32)0xffffffffL / base;
	for (; digit(s[i]) < base; i++) {
		if (v > limit || v == limit && digit(s[i]) > (base == 10 ? 5 : base - 1))
			big = 1;
		v = v * base + digit(s[i]);
	}
	for (; s[i]; i++)
		if (s[i] == 'u' || s[i] == 'U')
			uns = 1;
		else if (s[i] == 'l' || s[i] == 'L')
			lng = 1;
		else {
			error("a wrong number: ", s);
			break;
		}
	if (big)
		only("this number is too large: ", s);
	if (v & (u32)0x80000000L)
		toktype = &tulong;
	else if (lng || v > (u32)0xffffL)
		toktype = uns ? &tulong : &tlong;
	else if (v > (u32)0x7fffL)
		toktype = uns || base != 10 ? &tuint : &tlong;
	else
		toktype = uns ? &tuint : &tint;
	tokval = (i32)v;
	return T_NUM;
}

/* ---- Tokens ---- */

static int two(int second, int yes, int no)
{
	if (c != second)
		return no;
	get();
	return yes;
}

static int quoted(void)			/* a character constant */
{
	int n, k;

	get();
	tokval = 0;
	n = 0;
	while (c != '\'' && c != '\n' && c != EOF) {
		k = character();
		/* one character has a sign, and the first of two is the low byte */
		if (n == 0)
			tokval = k & 0200 ? k - 0400 : k;
		else
			tokval = (i16)((tokval & 0377) | k << 8);
		n++;
	}
	if (n == 0 || n > 2 || c != '\'')
		error("a wrong character constant", (char *)0);
	get();
	toktype = &tint;
	return T_NUM;
}

static int stringof(void)
{
	int n, k;

	n = 0;
	for (;;) {
		get();
		while (c != '"') {
			if (c == '\n' || c == EOF)
				fatal("a string without an end");
			k = character();
			if (n < STRMAX - 1)
				strbuf[n++] = k;
			else
				fatal("a string is too long");
		}
		get();
		while (c == ' ' || c == '\t' || c == '\n') {
			k = c;
			get();
			if (k == '\n' && c == '#')
				directive();
		}
		if (c != '"')
			break;
	}
	strbuf[n] = 0;
	tokstr = strbuf;
	toklen = n + 1;
	return T_STR;
}

static int lex(void)
{
	char s[70];
	int n, k;

	for (;;) {
		if (c == '\n') {
			while (c == '\n')
				get();
			if (c == '#')
				directive();
			continue;
		}
		if (c != ' ' && c != '\t' && c != '\f' && c != '\r' && c != 013)
			break;
		get();
	}
	tokline = line;
	if (c == EOF)
		return T_EOF;
	if (isletter(c)) {
		n = 0;
		while (isletter(c) || (c >= '0' && c <= '9')) {
			if (n < (int)sizeof(s) - 1)
				s[n++] = c;
			get();
		}
		s[n] = 0;
		if (s[0] == 'L' && n == 1 && (c == '\'' || c == '"'))
			error("no wide characters", (char *)0);
		tokname = intern(s, n);
		if (tokname->sym == 0 || tokname->sym->sc != C_WORD)
			return T_NAME;
		n = T_ASM + tokname->sym->word_;
		return n == T_RESTRICT ? lex() : n;	/* that one promises something, and changes no type */
	}
	if (c >= '0' && c <= '9')
		return number();
	k = c;
	if (k == '\'')
		return quoted();
	if (k == '"')
		return stringof();
	get();
	switch (k) {
	case '.':
		if (c >= '0' && c <= '9') {
			/* give the point back: number() starts with it */
			ungetc(c, stdin);
			c = '.';
			return number();
		}
		if (c == '.') {
			get();
			if (c != '.')
				error("a wrong token", (char *)0);
			get();
			return T_DOTS;
		}
		return '.';
	case '+':
		return c == '+' ? two('+', T_INC, 0) : two('=', T_ADDA, '+');
	case '-':
		if (c == '>')
			return two('>', T_ARROW, 0);
		return c == '-' ? two('-', T_DEC, 0) : two('=', T_SUBA, '-');
	case '*': return two('=', T_MULA, '*');
	case '%': return two('=', T_REMA, '%');
	case '^': return two('=', T_XORA, '^');
	case '=': return two('=', T_EQ, '=');
	case '!': return two('=', T_NE, '!');
	case '&': return c == '&' ? two('&', T_ANDAND, 0) : two('=', T_ANDA, '&');
	case '|': return c == '|' ? two('|', T_OROR, 0) : two('=', T_ORA, '|');
	case '<':
		if (c == '<') {
			get();
			return two('=', T_SHLA, T_SHL);
		}
		return two('=', T_LE, '<');
	case '>':
		if (c == '>') {
			get();
			return two('=', T_SHRA, T_SHR);
		}
		return two('=', T_GE, '>');
	case '/':
		if (c == '/') {
			while (c != '\n' && c != EOF)
				get();
			return lex();
		}
		if (c == '*') {
			get();
			for (k = 0; c != EOF && !(k == '*' && c == '/'); get())
				k = c;
			get();
			return lex();
		}
		return two('=', T_DIVA, '/');
	case '(': case ')': case '{': case '}': case '[': case ']': case ';': case ':': case ',': case '?': case '~':
		return k;
	}
	s[0] = k;
	s[1] = 0;
	error("a wrong character: ", s);
	return lex();
}

void next(void)
{
	if (peeked) {
		peeked = 0;
		tok = ahead.tok;
		tokname = ahead.name;
		tokline = ahead.line;
		tokval = ahead.val;
		toktype = ahead.type;
		return;
	}
	tok = lex();
}

/* The token after this one. This one must be a name or one character. */
int peek(void)
{
	struct name *n = tokname;
	int t = tok, l = tokline;

	if (!peeked) {
		ahead.tok = lex();
		ahead.line = tokline;
		ahead.name = tokname;
		ahead.val = tokval;
		ahead.type = toktype;
		peeked = 1;
		tokname = n;
		tokline = l;
		tok = t;
	}
	return ahead.tok;
}

struct name *peekname(void)
{
	return ahead.name;
}

static char *spell(int t)
{
	static char s[4];

	if (t >= T_ASM)
		return words[t - T_ASM];
	if (t >= 256)
		return t == T_EOF ? "the end of the file" : t == T_NAME ? "a name" : "another token";
	s[0] = '\'';
	s[1] = t;
	s[2] = '\'';
	return s;
}

void need(int t)
{
	if (tok == t) {
		next();
		return;
	}
	error("before this place, it needs ", spell(t));
	/* go on at a place at which a statement can end */
	while (tok != T_EOF && tok != ';' && tok != '}' && tok != t)
		next();
	if (tok == t)
		next();
}

int accept(int t)
{
	if (tok != t)
		return 0;
	next();
	return 1;
}
