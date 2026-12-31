/* Lines of docs/ir.md, words and numbers, and the memory for one function. */
#include "ir.h"

static char line[300];
char *p;
static int lineno;

void fatal(char *s)
{
	fprintf(stderr, "%s: line %d: %s: %s\n", pass, lineno, s, line);
	exit(1);
}

#define CHUNK 500
#define ALIGN 8			/* of a pointer on each computer */
struct chunk {
	struct chunk *next;
	int used, size;
};
#define HEAD 16
static struct chunk *chunks;

char *alloc(int n)
{
	struct chunk *k = chunks;
	char *q;
	int want;

	n = (n + ALIGN - 1) & ~(ALIGN - 1);
	if (k == 0 || k->used + n > k->size) {
		want = n > CHUNK ? n : CHUNK;
		k = (struct chunk *)malloc((unsigned)(want + HEAD));
		if (k == 0)
			fatal("no memory");
		k->next = chunks;
		k->used = 0;
		k->size = want;
		chunks = k;
	}
	q = (char *)k + HEAD + k->used;
	k->used += n;
	memset(q, 0, n);
	return q;
}

/* The oldest chunk stays: a pass that works on one line at a time then needs no more calls of malloc(). */
void release(void)
{
	struct chunk *k;

	while ((k = chunks) != 0 && k->next) {
		chunks = k->next;
		free((char *)k);
	}
	if (k)
		k->used = 0;
}

static char ahead[300];
static int isahead;

static int read_(char *to)
{
	int c, n = 0;

	while ((c = getchar()) != '\n') {
		if (c == EOF)
			return 0;
		if (n >= (int)sizeof(line) - 1)
			fatal("a line is too long");
		to[n++] = c;
	}
	to[n] = 0;
	return 1;
}

char *source;

int getline_(void)
{
	int n;

	if (source) {
		for (n = 0; *source && *source != '\n'; )
			line[n++] = *source++;
		if (*source)
			source++;
		line[n] = 0;
		p = line;
		return 1;
	}
	if (isahead)
		strcpy(line, ahead);
	else if (!read_(line))
		return 0;
	isahead = 0;
	lineno++;
	p = line;
	return 1;
}

/* The label in the next line, or 0. */
int nextlabel(void)
{
	if (!isahead)
		do
			isahead = read_(ahead);
		while (isahead && ahead[0] == 'n' && ahead[1] == ' ');
	return isahead && ahead[0] == ':' ? atoi(ahead + 1) : 0;
}

char *word(void)
{
	char *s;

	while (*p == ' ')
		p++;
	s = p;
	while (*p && *p != ' ')
		p++;
	if (*p)
		*p++ = 0;
	return s;
}

i32 num(void)
{
	char *s = word();
	i32 v = 0;
	int neg = *s == '-';

	if (neg)
		s++;
	if (*s < '0' || *s > '9')
		fatal("this needs a number");
	while (*s >= '0' && *s <= '9')
		v = (i32)((u32)v * 10 + (*s++ - '0'));
	return neg ? (i32)-(u32)v : v;
}

/* The name in the assembler: _name, or LD5 for .5 */
char *symbol(char *s, int n)
{
	char *r = alloc(n + 3);

	if (*s == '.') {
		strcpy(r, "LD");
		strncat(r, s + 1, n - 1);
	} else {
		strcpy(r, "_");
		strncat(r, s, n);
	}
	return r;
}

int profile;

/* With -p, a function first counts its calls. mcount is a part of the C library. */
void countcalls(char *name)
{
	if (profile)
		printf(".data\n1:%s+1\n.text\nmov\t$1b,r0\njsr\tpc,mcount\n", symbol(name, (int)strlen(name)));
}
