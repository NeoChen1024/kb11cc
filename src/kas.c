/*
 * The assembler. It takes the place of `as` of 2.11BSD: the same options, the same language, and the same object, byte for
 * byte (docs/assembler.md).
 *
 * The input becomes 16-bit tokens, which three passes read. Pass -1 makes the tokens and gives the first estimate of each
 * label. Pass 0 finds out which jumps are long, and the final place of each label. Pass 1 writes the object.
 */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "port.h"
#include "tmpmem.h"
#ifndef pdp11
#include <unistd.h>
#include <fcntl.h>
#include <sys/stat.h>
#else
#include <sys/file.h>
#endif

/* Types. Those up to T_BSS are also in the object, together with T_EXT. */
enum {
	T_UNDEF, T_ABS, T_TEXT, T_DATA, T_BSS,
	T_FSTORE, T_BRANCH, T_JSR, T_RTS, T_SYS, T_MOVF, T_DOUBLE, T_FLOP, T_SINGLE, T_BYTE, T_STRING, T_EVEN, T_IF, T_ENDIF, T_GLOBL,
	T_REG, T_SEGMENT, T_SEGMENT2, T_SEGMENT3, T_MUL, T_SOB, T_COMM, T_TEXT_, T_DATA_, T_JBR, T_JCC,
	T_EXT = 040
};
#define KIND 037		/* the type without T_EXT */

/* Tokens: a character, or one of these */
#define NUMBER 1		/* its value follows */
#define LINE 2			/* -g: the line of the source for the next instructions follows */
#define NAME 3			/* and the characters of the name of its file, and -1 */
#define REGS 6			/* and the words of the arguments of the next function that are in registers */
#define END 4
#define START 5			/* of a file: the characters of its name and -1 follow */
#define SHL 035
#define SHR 036
#define OR 037
#define LABEL 0141		/* 0b to 9b, and 0f to 9f */
#define CHARACTER 0400		/* of a string, plus its code; -1 is the end */
#define SYMBOL 01000		/* plus the number of the symbol */

struct sym {
	u16 name;		/* its place in `room`, or its number in `later` */
	u16 next;		/* with the same hash */
	u16 value;
	u8 type;
	u8 mark;		/* 8 other bits of the hash. So only names that are almost certainly equal are compared */
};

/*
 * The first DENSE symbols are in the memory. The later ones are in a table of libtmpmem (docs/tmpmem.md), PER in a page. SYM()
 * gives a symbol to read and SYMW() one to change; they use n two times. A later one stays up to the next SYMFRAMES calls.
 */
#define DENSE 2048
#define PER 64
#define SYMFRAMES 8
static struct sym *dense;
static struct tmpmem *latersyms;	/* with its frames, from the first symbol there */
static int nsyms, nfixed;	/* all, and those that are there from the start */
static struct sym *latersym(int n, int changes);
#define SYM(n) ((unsigned)(n) < DENSE ? &dense[n] : latersym(n, 0))
#define SYMW(n) ((unsigned)(n) < DENSE ? &dense[n] : latersym(n, 1))
#define HASH 1024
static u16 hash[HASH];

struct label {			/* a label that is a digit */
	u8 type, digit;
	u16 value;
};
static struct label *labels;
static int nlabels, maxlabels, now[10], behind[10];	/* the last one with this digit, and the next one */

static int pass = -1, line = 1, mode = 0777, undefined = T_UNDEF, overlay, failed;
static char *output = "a.out";
static int tok, saved;
static u16 number, savednumber;	/* of a NUMBER */
static struct sym *dot, *base;	/* `.` and `..` */
static u16 segment[3], sizes[3];	/* the value of dot in each segment, and the largest one */

static void leave(void);

/* ---- Messages ---- */

static char file[100];

static void error(char *text)
{
	fprintf(stderr, "%s:%d: %s\n", file, line, text);
	failed = 1;
}

static void fatal(char *text, char *arg)
{
	fprintf(stderr, "kas: %s%s\n", text, arg);
	failed = 1;
	leave();
}

static char *memory(unsigned n)
{
	char *p = calloc(n, 1);

	if (p == 0)
		fatal("no memory", "");
	return p;
}

/* ---- Files ---- */

static int object = -1;
static int typefile = -1;	/* the lines of the types (docs/debug.md): the place of `table` for them is not known in the first pass */

struct stream {			/* a part of the object */
	i32 at;			/* in the file, of the start of the buffer */
	int n;
	char buf[512];
};
static void flush(struct stream *s)
{
	int to = pass < 0 ? typefile : object;

	if (s->n == 0)
		return;
	lseek(to, (long)s->at, 0);
	if (write(to, s->buf, s->n) != s->n)
		fatal("cannot write ", output);
	s->at += s->n;
	s->n = 0;
}

static void byte(struct stream *s, int c)
{
	if (s->n == sizeof s->buf)
		flush(s);
	s->buf[s->n++] = c;
}

static struct stream table;

static int temporary(void)
{
	static char name[] = "/tmp/kaXXXXXX";
	int f;

	strcpy(name + sizeof name - 7, "XXXXXX");
#ifdef pdp11
	f = mkstemp(name);
#else
	f = mkstemp(strcpy(name, "kaXXXXXX"));
#endif
	if (f < 0)
		fatal("cannot make a temporary file", "");
	unlink(name);
	return f;
}

/* ---- The tokens between the passes ---- */

#define TOKENS 4096
static u16 *tokens;		/* the last ones, or all of them, are only here */
static u16 *tp, *te;		/* the next one, and the end of the memory or of the tokens in it */
static int spilled, tokenfile = -1;
static int skipping;		/* behind an .if that is not true */

static void spill(void)
{
	int n = (char *)tp - (char *)tokens;

	if (tokenfile < 0)
		tokenfile = temporary();
	if (write(tokenfile, (char *)tokens, n) != n)
		fatal("cannot write the temporary file", "");
	spilled = 1;
	tp = tokens;
}

static void put(int t)
{
	if (skipping && t != '\n')
		return;
	if (tp == te)
		spill();
	*tp++ = t;
}

static void fill(void)
{
	int n = read(tokenfile, (char *)tokens, TOKENS * 2);

	if (n <= 0)
		fatal("the temporary file is not complete", "");
	tp = tokens;
	te = tokens + n / 2;
}

static int get(void)
{
	if (tp == te)
		fill();
	return (i16)*tp++;
}

static void rewind_(void)
{
	tp = tokens;
	if (spilled) {
		te = tp;
		lseek(tokenfile, 0L, 0);
	}
}

/* ---- From characters to tokens ---- */

#define INPUT 1024
static u8 input[INPUT + 1], *ip = input;	/* with a 0 behind its end */
static u8 *ie = input;
static int fd = -1;
static char **files;		/* that are not open yet, up to a 0 */
static u8 class_[256];
enum { C_BAD, C_SELF, C_BLANK, C_STRING, C_QUOTE, C_QUOTES, C_COMMENT, C_ESCAPE, C_OR, C_NAME, C_DIGIT, C_WORD = 0100 };

/* The next buffer of the input. The result is its first character, or END. */
static int refill(void)
{
	int n;
	char *s;

	for (;;) {
		n = fd < 0 ? 0 : read(fd, (char *)input, INPUT);
		if (n > 0) {
			ip = input;
			ie = input + n;
			*ie = 0;
			return 1;
		}
		if (fd > 0)
			close(fd);
		fd = -1;
		s = *files;
		if (s == 0)
			return 0;
		files++;
		if (skipping)
			error("an .if has no .endif");
		if (strcmp(s, "-") && strcmp(s, "--")) {
			fd = open(s, 0);
			if (fd < 0)
				fatal("cannot read ", s);
		} else
			fd = 0;
		line = 1;
		put(START);
		strncpy(file, s, sizeof file - 1);
		while (*s)
			put(*s++);
		put(-1);
	}
}

static int character(void)
{
	int c;

	while ((c = *ip++ & 0177) == 0)
		if (ip > ie) {
			ip--;
			if (refill() == 0)
				return END;
		}
	return c;
}

static struct sym *latersym(int n, int changes)
{
	char *p;

	n -= DENSE;
	if ((p = tmpmem_get(latersyms, (unsigned long)(n / PER), changes)) == 0)
		fatal("cannot use a file in /tmp for the symbols", "");
	return (struct sym *)p + n % PER;
}

static u16 newsym(u16 name)
{
	struct sym *s;
	int n = nsyms++;

	/* the header of the object has 16 bits for 8 bytes of each one; tokens also take them as numbers with a sign */
	if (n - nfixed >= 8191)
		fatal("too many symbols", "");
	if (n == 0)
		dense = (struct sym *)memory(DENSE * sizeof(struct sym));
	if (n == DENSE) {
		latersyms = (struct tmpmem *)memory(sizeof(struct tmpmem) + SYMFRAMES * PER * sizeof(struct sym));
		tmpmem_init(latersyms, (char *)(latersyms + 1), PER * sizeof(struct sym), SYMFRAMES);
	}
	s = SYMW(n);
	s->name = name;
	return n;
}

/*
 * The names of the first symbols are in the memory, with those from the start that each instruction needs. If a file has more
 * names, those of the later symbols are in a table of libtmpmem (docs/tmpmem.md), with its file in /tmp. If that one has 64 KiB,
 * the names of the symbols behind go to a second table.
 */
#define NAMES 8192		/* the names of the largest files of kb11cc fit */
static char *room;
static u16 roomat;
static unsigned laterfrom[2] = {~0U, ~0U};	/* the first symbol with a name in later[k] */
static struct tmstr later[2];
#define NAMEPAGE 512
#define NAMEFRAMES 4

static char *othername(int k, u16 n)
{
	char *s = tmstr_get(&later[k], n);

	if (s == 0)
		fatal("cannot use a file in /tmp for the names", "");
	return s;
}
#define NAMEOF(k, s) ((unsigned)(k) < laterfrom[0] ? room + (s)->name : othername((unsigned)(k) >= laterfrom[1], (s)->name))

static void startnames(int k)	/* the symbol behind the last one starts to use later[k] */
{
	char *p;

	laterfrom[k] = nsyms;
	if ((p = malloc(NAMEFRAMES * NAMEPAGE)) == 0)
		fatal("no memory", "");
	tmstr_init(&later[k], p, NAMEPAGE, NAMEFRAMES);
}

/* The symbol with this name of n characters. `alone`: always a new one, which nothing finds. */
static int symbol(char *name, int n, unsigned h, int alone)
{
	struct sym *s;
	int k, t;
	u8 mark;
	u16 at;

	name[n++] = 0;		/* also for an empty name of ~ */
	mark = (u8)(h >> 8 ^ *name);
	h = h + (h >> 7) & HASH - 1;
	if (!alone)
		for (k = hash[h]; k; k = s->next) {
			s = SYM(k - 1);
			if (s->mark == mark && strcmp(NAMEOF(k - 1, s), name) == 0)
				return k - 1;
		}
	if (laterfrom[0] == ~0U && n <= NAMES - roomat) {
		memcpy(room + roomat, name, n);
		at = roomat;
		roomat += n;
	} else {
		t = laterfrom[1] != ~0U;
		if (laterfrom[t] == ~0U)
			startnames(t);
		if ((at = (u16)tmstr_put(&later[t], name)) == TMSTR_NONE && !t && !later[0].mem.err) {
			startnames(t = 1);
			at = (u16)tmstr_put(&later[1], name);
		}
		if (at == TMSTR_NONE)
			fatal(later[t].mem.err ? "cannot use a file in /tmp for the names" : "the names have more than 128 KiB", "");
	}
	k = newsym(at);
	s = SYMW(k);
	s->mark = mark;
	if (!alone) {
		s->next = hash[h];
		hash[h] = k + 1;
	}
	return k;
}

static int name(int c)
{
	char text[34], *t = text;
	int alone = c == '~';
	unsigned h = 0;

	if (alone)
		c = character();
	while (class_[c] & C_WORD) {
		if (t < text + 32) {
			*t++ = c;
			h += h + c;
		}
		c = *ip++;
		if (class_[c] == C_BAD) {	/* perhaps the end of the buffer */
			ip--;
			c = character();
		}
	}
	if (c != END)
		ip--;
	return symbol(text, t - text, h, alone);
}

/* A number, or a label that is a digit: the result is then its token. */
static int digits(int c)
{
	u16 octal = 0, decimal = 0;

	for (; c >= '0' && c <= '9'; c = character()) {
		decimal = decimal * 10 + c - '0';
		octal = (octal << 3) + c - '0';
	}
	if (c == 'b' || c == 'f') {
		if (decimal > 9) {
			error("a label has only one digit");
			decimal = 0;
		}
		return LABEL + decimal + (c == 'f' ? 10 : 0);
	}
	if (c == '.')
		octal = decimal;
	else if (c != END)
		ip--;
	number = octal;
	return NUMBER;
}

static int ended;		/* a '>' without a '\\' */

static int inquotes(void)	/* a character of a string or behind a quote */
{
	static char escapes[] = "n\ns\040t\te\0040\000r\015a\006p\033";
	int c = character(), k;

	ended = c == '>';
	if (c == '\n' || c == END) {
		error("a string has no end");
		if (c == '\n')
			ip--;
		ended = 1;
		return 0;
	}
	if (c != '\\')
		return c;
	c = character();
	for (k = 0; k < 16; k += 2)
		if (escapes[k] == c)
			return escapes[k + 1];
	return c;
}

/*
 * With -g, some comments of the compiler are more than that: `/#NUMBER` is the line of the source for the next instructions,
 * `/#"NAME"` behind a function is the file of these lines, and `/#rNUMBER` before one says how many words of its arguments are in
 * registers. The result is the next character.
 */
static int debugging;

static int linemark(void)
{
	int c = character();
	u16 n = 0;

	if (c == '"') {
		put(NAME);
		while ((c = character()) != '"' && c != '\n' && c != END)
			put(c);
		put(-1);
	} else if (c >= '0' && c <= '9' || c == 'r') {
		put(c == 'r' ? REGS : LINE);
		if (c == 'r')
			c = character();
		for (; c >= '0' && c <= '9'; c = character())
			n = n * 10 + c - '0';
		put((int)n);
	} else if (c > ' ') {
		if (typefile < 0)
			typefile = temporary();
		for (; c != '\n' && c != END; c = character())
			byte(&table, c);
		byte(&table, '\n');
	}
	return c;
}

static int lex(void)
{
	int c, t;

	for (;;) {
		c = *ip++;
		t = class_[c];
		if (t == C_SELF) {
			put(c);
			return c;
		}
		if (t & C_WORD && c > '9') {
			t = SYMBOL + name(c);
			put(t);
			return t;
		}
		if (t == C_BAD) {
			ip--;
			c = character();
		}
		switch (class_[c] & ~C_WORD) {
		case C_BLANK:
			continue;
		case C_NAME:
			t = SYMBOL + name(c);
			break;
		case C_DIGIT:
			t = digits(c);
			break;
		case C_COMMENT:
			c = character();
			if (c == '#' && debugging)
				c = linemark();
			while (c != '\n' && c != END)
				if ((c = *ip++) == 0) {
					ip--;
					c = character();
				}
			t = c;
			break;
		case C_QUOTE:
		case C_QUOTES:
			t = NUMBER;
			number = inquotes();
			if (c == '"')
				number |= inquotes() << 8;
			break;
		case C_STRING:
			put('<');
			number = 0;
			for (c = inquotes(); !ended; c = inquotes()) {
				put(CHARACTER + c);
				number++;
			}
			put(-1);
			return '<';
		case C_ESCAPE:
			c = character();
			t = c == '/' ? '/' : c == '<' ? SHL : c == '>' ? SHR : c == '%' ? OR : '\\';
			break;
		case C_OR:
			t = OR;
			break;
		case C_BAD:
			error("a wrong character");
			continue;
		default:
			t = c;
		}
		put(t);
		if (t == NUMBER)
			put((int)number);
		return t;
	}
}

static void sourceline(u16 n);
static void inregisters(int n);
static char *sourcefile(void);

static void next(void)
{
	int c, n;
	char *s;

	if (saved) {
		tok = saved;
		number = savednumber;
		saved = 0;
		return;
	}
	if (pass < 0) {
		tok = lex();
		return;
	}
	for (;;) {
		if (tp == te)
			fill();
		tok = *tp++;
		if (tok == REGS) {
			inregisters(get());
			continue;
		}
		if (tok > START)
			return;
		if (tok == NUMBER) {
			number = get();
			return;
		}
		if (tok == LINE) {
			sourceline((u16)get());
			continue;
		}
		if (tok != START && tok != NAME)
			return;
		s = tok == NAME ? sourcefile() : file;
		for (n = 0; (c = get()) >= 0; )
			if (n < (int)sizeof file - 1)
				s[n++] = c;
		s[n] = 0;
		if (tok == START)
			line = 1;
	}
}

/* ---- The object ---- */

static struct stream text, data, textrel, datarel, *contents, *relocation;

static void word(struct stream *s, int w)
{
	if (s->n == sizeof s->buf)
		flush(s);
	s->buf[s->n++] = w;
	s->buf[s->n++] = w >> 8;
}

/* ---- The lines of the source (docs/debug.md) ---- */

#define L_CODE 1		/* the codes of the table: the address and the line of the next instructions */
#define L_FUNCTION 2		/* the address behind a function */
#define L_FILE 3		/* the name of a file of this function */
#define L_REGS 4		/* plus 1 or 2: the words of the arguments of this function that come in registers */
#define L_SHORT 16		/* from here on: L_MOST words more than the last address, and L_BACK lines back or more */
#define L_BACK 3
#define L_LINES 10
#define L_WORDS 24
static i32 typesize;
static u16 lastplace, lastline, newplace, newline;	/* what the table has, and what it gets next */
#define FILES 4
static char names[2][FILES][sizeof file];		/* of the last function in the table, and of this one */
static int nnames;		/* of this one, if its end was there */

static u16 textplace(void)
{
	return dot->type == T_TEXT ? dot->value : segment[0];
}

static void tableword(int code, u16 w)
{
	if (code)
		byte(&table, code);
	byte(&table, (int)w);
	byte(&table, w >> 8);
}

static void putline(void)
{
	u16 words = newplace - lastplace >> 1, lines = newline - lastline + L_BACK;

	if (newline == 0 || newline == lastline)
		return;
	if (words < L_WORDS && lines < L_LINES)
		byte(&table, L_SHORT + words * L_LINES + lines);
	else {
		tableword(L_CODE, newplace);
		tableword(0, newline);
	}
	lastplace = newplace;
	lastline = newline;
	newline = 0;
}

static void putfiles(void)
{
	int k;
	char *s;

	/* a function has the files of the one before it, if the table has none for it */
	for (k = 0; k < nnames && strcmp(names[0][k], names[1][k]) == 0; k++)
		;
	if (k < nnames || k < FILES && names[0][k][0])
		for (k = 0; k < nnames; k++) {
			byte(&table, L_FILE);
			s = names[1][k];
			do
				byte(&table, *s);
			while (*s++);
		}
	memcpy((char *)names[0], (char *)names[1], sizeof names[0]);
	memset((char *)names[1], 0, sizeof names[1]);
	nnames = 0;
}

static void sourceline(u16 n)
{
	if (pass != 1)
		return;
	if (nnames)
		putfiles();
	if (newline && textplace() != newplace)
		putline();
	newplace = textplace();
	newline = n;
}

static void inregisters(int n)
{
	if (pass != 1)
		return;
	if (nnames)
		putfiles();
	byte(&table, L_REGS + n);
}

/* The place for the name of a file. The first one is at the end of the function. */
static char *sourcefile(void)
{
	if (pass == 1 && nnames == 0) {
		putline();
		tableword(L_FUNCTION, textplace());
		lastplace = textplace();
		lastline = 0;
	}
	return names[1][pass == 1 && nnames < FILES ? nnames++ : FILES - 1];
}

static int external;		/* of the last expression: the number of the symbol of another file */

/*
 * A relocation has 12 bits for the number of a symbol of another file (with -V also of a function of the text). If one of them
 * is behind the first 4096 symbols, all of them come first in the object, in their order, and their `next`, which only the
 * first pass needs, is 1 + the new number. /bin/as stops before so many symbols, so the other objects stay those of as.
 */
static int reorder;

static int foreign(int type)
{
	return type == T_EXT || overlay && type == (T_TEXT | T_EXT);
}

static void numbers(void)
{
	struct sym *s;
	int k, n = 0, last = nfixed;

	for (k = nfixed; k < nsyms; k++)
		if (foreign(SYM(k)->type))
			last = k;
	reorder = last - nfixed > 07777;
	if (reorder)
		for (k = nfixed; k < nsyms; k++) {
			s = SYMW(k);
			s->next = foreign(s->type) && n <= 07777 ? ++n : 0;
		}
}

static int inround(int k, int round)	/* symbol k is in the object in this round */
{
	return reorder ? (SYM(k)->next != 0) == (round == 0) : round == 0;
}

static void outbyte(u16 v, int type)
{
	if (pass < 0) {
		dot->value++;
		return;
	}
	if (dot->type == T_BSS) {
		error("bss cannot have contents");
		return;
	}
	if (type > T_ABS)
		error("a wrong use of an address");
	if (pass == 1)
		if (dot->value & 1)
			contents->buf[contents->n - 1] = v;
		else {
			word(contents, (int)v);		/* the high byte stays if no other byte follows */
			word(relocation, 0);
		}
	dot->value++;
}

/* relative: the word is a distance from the program counter */
static void outword(u16 v, int type, int relative)
{
	int r;

	if (pass < 0) {
		dot->value += 2;
		return;
	}
	if (dot->type == T_BSS) {
		error("bss cannot have contents");
		return;
	}
	if (dot->value & 1) {
		error("a word at an odd address");
		outbyte(v, T_UNDEF);
		return;
	}
	dot->value += 2;
	if (pass != 1)
		return;
	if (type == T_EXT) {
		mode = 0666;
		r = reorder ? SYM(external)->next - 1 : external - nfixed;
		if (r < 0 || r > 07777)
			error("too many symbols of other files");
		r = r << 4 | 010;
	} else {
		type &= KIND;
		if (type > T_BSS) {
			if (type == T_TEXT_ || type == T_DATA_)
				error("a wrong use of an address");
			type = T_ABS;
		}
		if (type >= T_TEXT ? !relative : relative)
			v += relative ? -base->value : base->value;
		r = type ? type - 1 << 1 : 0;
	}
	word(contents, (int)v);
	word(relocation, r | relative);
}

/* ---- Expressions ---- */

static int etype;		/* the type and the value of the last expression */
static u16 evalue;

/* The type of `a op b`. The first passes only need to know if it is an address in a segment. */
static int combine(int op, int a, int b)
{
	int x = a & KIND, y = b & KIND, most = x > y ? x : y, r;

	if (pass < 1) {
		r = x == 0 || y == 0 ? T_UNDEF : op == '-' && x == y ? T_ABS : most;
		return r | (a | b) & T_EXT;
	}
	if (a == T_EXT)
		x = T_EXT;
	else if (x > T_BSS)
		x = T_ABS;
	if (b == T_EXT)
		y = T_EXT;
	else if (y > T_BSS)
		y = T_ABS;
	if (x == T_UNDEF || y == T_UNDEF)
		return T_UNDEF;
	if (x == T_ABS && y == T_ABS)
		return most;
	if ((op == '+' || op == '-') && y == T_ABS)
		return x;
	if (op == '+' && x == T_ABS)
		return y;
	if (op == '-' && x == y && x != T_EXT)
		return T_ABS;
	error("a wrong use of an address");
	return most;
}

static u16 shift(u16 a, int count)	/* as `ash`: the count has 6 bits, and a negative one is a shift to the right */
{
	count &= 077;
	if (count < 040)
		return count > 15 ? 0 : a << count;
	count = 0100 - count;
	return count > 15 ? (a & 0x8000 ? 0xffff : 0) : a >> count | (a & 0x8000 ? ~(0xffff >> count) : 0);
}

static u8 role[LABEL];		/* of a token in an expression: NUMBER, or one of these, or 0 for its end */
#define OPERATOR 2
#define BRACKET 3

static void expression(void)
{
	int op = '+', type = T_ABS, t, found = 0, k;
	u16 a = 0, b;
	struct sym *s;
	struct label *l;

	for (;; next()) {
		if (tok >= SYMBOL) {
			k = tok - SYMBOL;
			s = SYM(k);
			t = s->type;
			b = s->value;
			if (pass >= 0) {
				if (t == T_UNDEF && pass == 1)
					error("a symbol is not defined");
				if (overlay && t == (T_TEXT | T_EXT))
					t = T_EXT;
				if (t == T_EXT) {
					external = k;
					b = 0;
				}
			}
		} else if (tok < LABEL) {
			k = role[tok];
			if (k == 0)
				break;
			if (k == NUMBER) {
				t = T_ABS;
				b = number;
			} else if (k == OPERATOR) {
				if (op != '+')
					error("a wrong expression");
				op = tok;
				continue;
			} else {
				next();
				expression();
				if (tok != ']')
					error("a ] is missing");
				t = etype;
				b = evalue;
			}
		} else {
			k = tok - LABEL;
			k = k < 10 ? now[k] : pass < 0 ? nlabels : behind[k - 10];
			l = k >= 0 && k < nlabels ? &labels[k] : 0;
			if (l == 0 && (k < 0 || pass >= 0))
				error("a label is not there");
			t = l ? l->type : T_UNDEF;
			b = l ? l->value : 0;
		}
		if (!found) {
			found = 1;
			if (op == '+') {	/* as the sum with the 0 before it */
				type = pass == 1 && t != T_EXT ? t & KIND : t;
				a = b;
				continue;
			}
		}
		if (op == '^')
			type = t;
		else
			type = combine(op, type, t);
		switch (op) {
		case '+': a += b; break;
		case '-': a -= b; break;
		case '*': a *= b; break;
		case '/': a = b ? a / b : 0; break;
		case '%': a = b ? a % b : 0; break;
		case '&': a &= b; break;
		case OR: a |= b; break;
		case '!': a += ~b; break;
		case SHL: a = shift(a, (int)b); break;
		case SHR: a = b ? shift((u16)(a >> 1), 1 - (int)b) : a; break;
		}
		op = '+';
	}
	if (!found && pass < 0)
		error("a wrong expression");
	etype = type;
	evalue = a;
}

static void newexpression(void)
{
	external = 0;
	expression();
}

/* ---- Operands ---- */

static struct {
	u16 value;
	int type, relative;
	int external;
} extra[2];			/* the words behind an instruction */
static int nextra;

static void addword(u16 v, int type, int relative)
{
	extra[nextra].value = v;
	extra[nextra].type = type;
	extra[nextra].relative = relative;
	extra[nextra++].external = external;
}

static int reg(void)		/* the last expression as the number of a register */
{
	if (evalue > 7 || etype > T_ABS && etype <= T_BSS || pass < 0 && etype == T_UNDEF) {
		error("a wrong operand");
		return 0;
	}
	return evalue;
}

static int inparentheses(void)	/* behind the '(' */
{
	next();
	newexpression();
	if (tok != ')')
		error("a ) is missing");
	else
		next();
	return reg();
}

static int operand(void)	/* the result is the mode and the register */
{
	int r, deferred = 0;

	if (tok >= SYMBOL)
		goto value;
	while (tok == '*') {
		if (deferred)
			error("two times *");
		deferred = 010;
		next();
	}
	switch (tok) {
	case '(':
		r = inparentheses();
		if (tok == '+') {
			next();
			return 020 | deferred | r;
		}
		if (deferred) {
			addword(0, T_UNDEF, 0);
			return 070 | r;
		}
		return 010 | r;
	case '$':
		next();
		newexpression();
		addword(evalue, etype, 0);
		return 027 | deferred;
	case '-':
		next();
		if (tok == '(')
			return 040 | deferred | inparentheses();
		saved = tok;
		savednumber = number;
		tok = '-';
	}
value:
	newexpression();
	if (tok == '(') {
		addword(evalue, etype, 0);
		return 060 | deferred | inparentheses();
	}
	if (etype == T_REG)
		return deferred | reg();
	addword((u16)(evalue - dot->value - 4 - 2 * nextra), etype, 1);
	return 067 | deferred;
}

/* ---- Statements ---- */

#define JUMPS 1024
static u8 far_[JUMPS / 8];	/* a bit for each jump that is long */
static int njumps;
static int moved;		/* how much lower the last label is than its estimate */

static int comma(void)
{
	if (tok == ',') {
		next();
		return 1;
	}
	return 0;
}

static void branch(u16 op)	/* to the last expression */
{
	int d = (i16)(evalue - dot->value);

	if (pass == 1) {
		if (d < -254 || d > 256 || d & 1 || etype != dot->type) {
			error("a branch is too long");
			d = 2;
		}
		op |= (d >> 1) - 1 & 0377;
	}
	outword(op, T_UNDEF, 0);
}

/*
 * jbr and the others: a branch if it is not too long. `as` compares the addresses as numbers with a sign, so some jumps over
 * the address 32768 are long there. The same comparison here gives the same objects.
 */
static void jump(u16 op)
{
	int d, k = op == 0400 ? 4 : 6, long_, ahead;

	newexpression();
	d = (i16)(evalue - dot->value);
	ahead = (i16)evalue > (i16)dot->value;
	if (pass < 0) {
		dot->value += etype == dot->type && (i16)evalue < (i16)dot->value && d >= -254 ? 2 : k;
		return;
	}
	long_ = njumps >= JUMPS;
	if (pass == 0) {
		if (!long_) {
			if (ahead)
				d -= moved;
			long_ = d < -254 || d > 256;
			if (long_)
				far_[njumps >> 3] |= 1 << (njumps & 7);
			njumps++;
		}
		dot->value += long_ ? k : 2;
		return;
	}
	if (!long_) {
		long_ = far_[njumps >> 3] >> (njumps & 7) & 1;
		njumps++;
	}
	if (!long_) {
		branch(op);
		return;
	}
	if (op != 0400)
		outword(op ^ 0402, T_ABS, 0);	/* the opposite one, over the jmp */
	outword(0137, T_ABS, 0);
	outword(evalue, etype, 0);
}

/* An instruction with its second operand. The first one is `a`. */
static void finish(u16 op, int a, int swapped, unsigned limit)
{
	int b = operand(), k;

	if (swapped) {
		k = a;
		a = b;
		b = k;
	}
	if ((unsigned)a << 6 >= limit)
		error("a wrong operand");
	outword(op | a << 6 | b, T_UNDEF, 0);
	for (k = 0; k < nextra; k++) {
		external = extra[k].external;
		outword(extra[k].value, extra[k].type, extra[k].relative);
	}
}

static void second(u16 op, int a, int swapped, unsigned limit)
{
	if (!comma() && pass < 0)
		error("an operand is missing");
	finish(op, a, swapped, limit);
}

static void tosegment(int type)
{
	if (pass >= 0)
		dot->value = dot->value + 1 & ~1;
	segment[dot->type - T_TEXT] = dot->value;
	dot->type = type;
	dot->value = segment[type - T_TEXT];
	contents = type == T_TEXT ? &text : &data;
	relocation = type == T_TEXT ? &textrel : &datarel;
}

static void keyword(int type, u16 op)
{
	struct sym *s;
	int a, k;

	nextra = 0;
	switch (type) {
	case T_DOUBLE:
		second(op, operand(), 0, 0xffff);
		return;
	case T_SINGLE:
		finish(op, 0, 0, 0xffff);
		return;
	case T_MUL:
		second(op, operand(), 1, 01000);
		return;
	case T_FLOP:
		second(op, operand(), 1, 0400);
		return;
	case T_FSTORE:
		second(op, operand(), 0, 0400);
		return;
	case T_MOVF:
		a = operand();
		if (a < 4)
			second(0174000, a, 0, 0400);
		else
			second(op, a, 1, 0400);
		return;
	case T_JSR:
		newexpression();
		second(op, reg(), 0, 0xffff);
		return;
	case T_RTS:
		newexpression();
		outword(op | reg(), T_ABS, 0);
		return;
	case T_SYS:
		newexpression();
		if (evalue > 255 || etype > T_ABS)
			error("a wrong operand");
		outword(op | evalue, etype, 0);
		return;
	case T_BRANCH:
		newexpression();
		branch(op);
		return;
	case T_SOB:
		newexpression();
		a = reg();
		if (!comma() && pass < 0)
			error("an operand is missing");
		newexpression();
		k = (i16)(dot->value - evalue);
		if (pass == 1) {
			if (k < -2 || k > 0175 || k & 1 || etype != dot->type) {
				error("a branch is too long");
				k = -2;
			}
			op |= k + 2 >> 1;
		}
		outword(op | a << 6, T_UNDEF, 0);
		return;
	case T_JBR:
	case T_JCC:
		jump(op);
		return;
	case T_BYTE:
		do {
			newexpression();
			outbyte(evalue, pass == 1 ? etype : T_UNDEF);
		} while (comma());
		return;
	case T_EVEN:
		if (dot->value & 1)
			if (pass < 0 || dot->type == T_BSS)
				dot->value++;
			else
				outbyte(0, T_UNDEF);
		return;
	case T_IF:
		newexpression();
		if (pass < 0) {
			if (etype == T_UNDEF)
				error("an .if needs a value that is known");
			if (evalue == 0)
				skipping = 1;
		}
		return;
	case T_GLOBL:
		while (tok >= SYMBOL) {
			SYMW(tok - SYMBOL)->type |= T_EXT;
			next();
			if (!comma())
				break;
		}
		return;
	case T_SEGMENT: case T_SEGMENT2: case T_SEGMENT3:
		tosegment(type - T_SEGMENT + T_TEXT);
		return;
	case T_COMM:
		if (tok < SYMBOL) {
			error("a name is missing");
			return;
		}
		k = tok - SYMBOL;
		next();
		comma();
		newexpression();
		s = SYMW(k);	/* the expression can take its frame */
		if (pass < 0)
			s->type |= T_EXT;
		else if ((s->type & KIND) == 0) {
			s->type |= T_EXT;
			s->value = evalue;
		}
		return;
	}
}

static void string(void)
{
	int c;

	if (pass < 0)
		dot->value += number;
	else
		while ((c = get()) >= 0)
			outbyte(c & 0377, T_ABS);
	next();
}

/* ---- Labels ---- */

static void nextlabel(int digit)
{
	int k = behind[digit];

	now[digit] = k;
	while (++k < nlabels && labels[k].digit != digit)
		;
	behind[digit] = k;
}

static void digitlabel(void)
{
	int d = number;
	struct label *l;

	if (d > 9) {
		error("a label has only one digit");
		d = 0;
	}
	if (pass < 0) {
		if (nlabels == maxlabels) {
			maxlabels += 64;
			l = (struct label *)memory(maxlabels * sizeof(struct label));
			if (nlabels) {
				memcpy((char *)l, (char *)labels, nlabels * sizeof(struct label));
				free((char *)labels);
			}
			labels = l;
		}
		now[d] = nlabels++;
		labels[now[d]].digit = d;
	} else
		nextlabel(d);
	l = &labels[now[d]];
	moved = l->value - dot->value;
	l->type = dot->type;
	l->value = dot->value;
}

static void label(int t)
{
	struct sym *s;
	int k;

	if (t == NUMBER) {
		digitlabel();
		return;
	}
	if (t < SYMBOL) {
		error("a wrong label");
		return;
	}
	s = SYMW(t - SYMBOL);
	if (pass == 1) {
		if (s->value != dot->value)
			error("a label has another value than before");
		return;
	}
	k = s->type & KIND;
	if (pass < 0 ? k : k && k != T_TEXT_ && k != T_DATA_)
		error("a label is there two times");
	moved = s->value - dot->value;
	s->type = s->type & ~KIND | dot->type;
	s->value = dot->value;
}

static void assignment(int t)
{
	struct sym *s;

	next();
	newexpression();
	if (t < SYMBOL) {
		error("a wrong assignment");
		return;
	}
	s = SYMW(t - SYMBOL);
	if (s == dot) {
		if ((etype & ~T_EXT) != dot->type || pass >= 0 && dot->type != T_BSS && (i16)(evalue - dot->value) < 0)
			error("a wrong value for .");
		else if (pass < 0 || dot->type == T_BSS)
			dot->value = evalue;
		else
			while (dot->value != evalue)
				outbyte(0, T_ABS);
		return;
	}
	if (pass >= 0 && etype == T_EXT)
		error("a wrong use of an address");
	s->type = s->type & ~KIND | etype & KIND;
	s->value = etype & KIND ? evalue : 0;
}

/* ---- A pass ---- */

static int isend(int t)
{
	return t == '\n' || t == ';' || t == END;
}

static void dopass(void)
{
	int first, k;
	u16 value;
	struct sym *s;

	line = 1;
	for (;;) {
		next();
		if (!isend(tok)) {
			if (skipping) {
				k = tok - SYMBOL;
				if (tok >= SYMBOL && SYM(k)->type == T_IF)
					skipping++;
				else if (tok >= SYMBOL && SYM(k)->type == T_ENDIF)
					skipping--;
				continue;
			}
			first = tok;
			value = number;
			if (tok == '<') {
				string();
				goto end;
			}
			next();
			if (tok == ':') {
				if (first == NUMBER)
					number = value;
				label(first);
				continue;
			}
			if (tok == '=') {
				assignment(first);
				goto end;
			}
			if (first >= SYMBOL) {
				k = first - SYMBOL;
				s = SYM(k);
				k = s->type;
				if (k > T_BSS && k <= T_JCC && k != T_REG && k != T_TEXT_ && k != T_DATA_) {
					keyword(k, s->value);
					goto end;
				}
			}
			saved = tok;
			savednumber = number;
			tok = first;
			number = value;
			newexpression();
			outword(evalue, etype, 0);
		}
	end:
		k = dot->type - T_TEXT;
		if (pass == 0 && k >= 0 && k < 3 && dot->value > sizes[k])
			sizes[k] = dot->value;
		if (pass < 0)
			while (!isend(tok)) {
				error("a wrong statement");
				next();
			}
		if (tok == '\n')
			line++;
		else if (tok == END) {
			if (skipping)
				error("an .if has no .endif");
			return;
		}
	}
}

static void begin(void)		/* what each pass starts with */
{
	int k;

	dot->type = T_TEXT;
	dot->value = 0;
	base->value = 0;
	contents = &text;
	relocation = &textrel;
	njumps = moved = 0;
	saved = 0;
	rewind_();
	for (k = 0; k < 10; k++) {
		behind[k] = -1;
		nextlabel(k);
	}
}

static void relocate(u8 *type, u16 *value)	/* data and bss come behind the text */
{
	if ((*type & KIND) == T_DATA)
		*value += segment[1];
	else if ((*type & KIND) == T_BSS)
		*value += segment[2];
}

static i32 namesize(void)
{
	i32 n = 4;
	int k;

	for (k = nfixed; k < nsyms; k++)
		n += strlen(NAMEOF(k, SYM(k))) + 1;
	return n;
}

static void symbols(void)
{
	struct stream *s = &text;
	struct sym *p;
	i32 at = 4;
	int k, round;
	char *t;

	for (round = 0; round < 2; round++)
		for (k = nfixed; k < nsyms; k++) {
			if (!inround(k, round))
				continue;
			p = SYM(k);
			word(s, (int)(at >> 16));
			word(s, (int)at);
			word(s, (int)p->type);
			word(s, (int)p->value);
			at += strlen(NAMEOF(k, p)) + 1;
		}
	word(s, (int)(at >> 16));
	word(s, (int)at);
	for (round = 0; round < 2; round++)
		for (k = nfixed; k < nsyms; k++)
			if (inround(k, round))
				for (t = NAMEOF(k, SYM(k)); ; t++) {
					byte(s, *t);
					if (*t == 0)
						break;
				}
	if (at & 1)
		byte(s, 0);
	flush(s);
}

/*
 * The tables for a debugger are behind the names. The head is that of all parts there (docs/linker.md). For the lines, kld changes
 * the two words behind it: the overlay and the address.
 */
static i32 partstart;

static void parthead(int kind, i32 size)
{
	struct stream *s = &table;

	word(s, 'k' | 'l' << 8);
	word(s, kind);
	word(s, (int)(size >> 16));
	word(s, (int)size);
}

static void lines(void)
{
	i32 end;

	if (nnames)
		putfiles();
	flush(&table);
	if (table.at == partstart + 12)
		return;
	byte(&table, 0);
	if (table.at + table.n & 1)
		byte(&table, 0);
	flush(&table);
	end = table.at;
	table.at = partstart;
	parthead('i' | 'n' << 8, end - partstart - 8);
	word(&table, 0);
	word(&table, 0);
	flush(&table);
	partstart = end;
}

static void types(void)
{
	i32 n = typesize;
	int k;

	if (n == 0)
		return;
	table.at = partstart;
	parthead('t' | 'y' << 8, n + 1 & ~(i32)1);
	flush(&table);
	lseek(typefile, 0L, 0);
	for (; n > 0; n -= k) {
		k = table.n = read(typefile, table.buf, sizeof table.buf);
		if (k <= 0)
			fatal("cannot read the temporary file", "");
		flush(&table);
	}
	if (typesize & 1) {
		byte(&table, '\n');
		flush(&table);
	}
}

static void leave(void)
{
	if (failed && object >= 0)
		unlink(output);
	exit(failed ? 2 : 0);
}

/* ---- The names that are there ---- */

/* `type value name...`: each name after the first one has the value of the one before plus the step */
static char *fixed[] = {
	". ..",
	"24 0 1 r0 r1 r2 r3 r4 r5 sp pc", "24 0 1 fr0 fr1 fr2 fr3 fr4 fr5",
	"13 10000 10000 mov cmp bit bic bis add", "13 110000 10000 movb cmpb bitb bicb bisb sub",
	"6 400 400 br bne beq bge blt bgt ble", "6 100000 400 bpl bmi bhi blos bvc bvs bcc bcs", "6 103000 0 bhis bec", "6 103400 0 blo bes",
	"35 400 0 jbr", "36 1000 400 jne jeq jge jlt jgt jle", "36 100000 400 jpl jmi jhi jlos jvc jvs jcc jcs", "36 103000 0 jhis jec",
	"36 103400 0 jlo jes",
	"15 5000 100 clr com inc dec neg adc sbc tst ror rol asr asl", "15 105000 100 clrb comb incb decb negb adcb sbcb tstb rorb rolb asrb aslb",
	"15 100 200 jmp swab", "15 6500 100 mfpi mtpi sxt", "15 106400 100 mtps mfpd mtpd mfps", "15 170300 0 stst", "15 7000 200 csm tstset", "15 7300 0 wrtlck",
	"7 4000 0 jsr", "10 200 0 rts", "11 104400 0 sys", "11 230 0 spl", "11 6400 0 mark", "31 77000 0 sob",
	"1 240 1 nop clc clv", "1 244 4 clz cln", "1 257 2 ccc sec", "1 262 2 sev sez", "1 270 7 sen scc",
	"1 0 1 halt wait rti bpt iot reset rtt mfpt",
	"1 170000 1 cfcc setf seti", "1 170011 1 setd setl",
	"15 170100 100 ldfps stfps", "15 170400 100 clrf tstf absf negf",
	"12 172400 0 movf", "14 177000 400 movif movof", "5 175400 400 movfi movfo", "14 171000 400 mulf modf addf", "14 173000 400 subf cmpf",
	"14 174400 0 divf", "14 176400 0 movie", "5 175000 0 movei",
	"30 70000 1000 mul div ash ashc", "7 74000 0 xor",
	"16 0 0 .byte", "20 0 0 .even", "21 0 0 .if", "22 0 0 .endif", "23 0 0 .globl", "25 0 0 .text", "26 0 0 .data", "27 0 0 .bss", "32 0 0 .comm",
	0
};

static int octal(char **p)
{
	int n = 0;
	char *s = *p;

	while (*s != ' ')
		n = n * 8 + *s++ - '0';
	*p = s + 1;
	return n;
}

static void prepare(void)
{
	char **f, *s, *t, name_[10];
	int type, value, step, k, n;
	unsigned h;

	for (k = 1; k < 128; k++)
		class_[k] = k >= 'a' && k <= 'z' || k >= 'A' && k <= 'Z' || k == '_' || k == '.' || k == '~' ? C_NAME | C_WORD :
		    k >= '0' && k <= '9' ? C_DIGIT | C_WORD : strchr("!$%&()*+,-:;=[]^\n\004", k) ? C_SELF : strchr(" \t\r", k) ? C_BLANK : C_BAD;
	for (s = "+-*/&%^!\035\036\037"; *s; s++)
		role[(int)*s] = OPERATOR;
	role[NUMBER] = NUMBER;
	role['['] = BRACKET;
	class_['<'] = C_STRING;
	class_['\''] = C_QUOTE;
	class_['"'] = C_QUOTES;
	class_['/'] = C_COMMENT;
	class_['\\'] = C_ESCAPE;
	class_['|'] = C_OR;
	if ((room = malloc(NAMES)) == 0)
		fatal("no memory", "");
	for (f = fixed; (s = *f) != 0; f++) {
		type = T_ABS;
		value = step = 0;
		if (f != fixed) {
			type = octal(&s);
			value = octal(&s);
			step = octal(&s);
		}
		while (*s) {
			for (t = s, n = 0, h = 0; *t && *t != ' '; t++) {
				name_[n++] = *t;
				h += h + *t;
			}
			k = symbol(name_, n, h, 0);
			SYMW(k)->type = type;
			SYMW(k)->value = value;
			value += step;
			s = *t ? t + 1 : t;
		}
	}
	nfixed = nsyms;
	dot = SYM(0);
	base = SYM(1);
}

int main(int argc, char **argv)
{
	static char *nofiles[] = { "-", 0 };
	struct sym *s;
	int k, umask_;
	i32 at;

	for (k = 1; k < argc && argv[k][0] == '-' && strcmp(argv[k], "--"); k++)
		if (argv[k][1] == 0 || argv[k][1] == 'u')
			undefined = T_EXT;
		else if (argv[k][1] == 'V')
			overlay = 1;
		else if (argv[k][1] == 'g')
			debugging = 1;
		else if (argv[k][1] == 'o' && k + 1 < argc)
			output = argv[++k];
		else
			break;
	files = argv[k] ? argv + k : nofiles;
	tokens = tp = (u16 *)memory(TOKENS * 2);
	te = tokens + TOKENS;
	for (k = 0; k < 10; k++)
		now[k] = -1;
	prepare();
	dot->type = T_TEXT;
	contents = &text;
	relocation = &textrel;
	dopass();
	if (spilled && tp != tokens)
		spill();
	else
		te = tp;
	flush(&table);
	typesize = table.at;
	if (failed)
		leave();

	pass = 0;
	for (k = nfixed; k < nsyms; k++) {
		s = SYMW(k);
		if ((s->type & KIND) == T_TEXT || (s->type & KIND) == T_DATA)
			s->type = (s->type & KIND) - T_TEXT + T_TEXT_;
		else
			s->type = s->value = 0;
	}
	for (k = 0; k < nlabels; k++)
		labels[k].type += T_TEXT_ - T_TEXT;
	segment[0] = segment[1] = segment[2] = 0;
	begin();
	dopass();
	if (failed)
		leave();

	pass = 1;
	for (k = 0; k < 3; k++)
		sizes[k] = sizes[k] + 1 & ~1;
	segment[0] = 0;
	segment[1] = sizes[0];
	segment[2] = sizes[0] + sizes[1];
	for (k = nfixed; k < nsyms; k++) {
		s = SYMW(k);
		if (s->type == T_UNDEF)
			s->type = undefined;
		relocate(&s->type, &s->value);
	}
	numbers();
	for (k = 0; k < nlabels; k++)
		relocate(&labels[k].type, &labels[k].value);
	object = open(output, 1 | O_CREAT | O_TRUNC, 0666);
	if (object < 0)
		fatal("cannot write ", output);
	data.at = 16 + (i32)sizes[0];
	textrel.at = data.at + sizes[1];
	datarel.at = textrel.at + sizes[0];
	at = datarel.at + sizes[1] + 8L * (nsyms - nfixed) + (namesize() + 1 & ~1);
	partstart = at;
	table.at = at + 12;
	word(&text, 0407);
	for (k = 0; k < 3; k++)
		word(&text, (int)sizes[k]);
	word(&text, (int)(8L * (nsyms - nfixed)));
	for (k = 0; k < 3; k++)
		word(&text, 0);
	begin();
	dopass();
	flush(&text);
	flush(&data);
	flush(&textrel);
	flush(&datarel);
	text.at = datarel.at;
	symbols();
	lines();
	types();
	if (!failed) {
		umask_ = umask(0);
		umask(umask_);
		fchmod(object, mode & ~umask_);
	}
	leave();
	return 0;
}
