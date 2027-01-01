/*
 * The text of a function from k4, with fewer copies of the same code: if two places have the same lines before a jump to the
 * same place, one of them jumps to the lines of the other one. A copy of lines does the same, wherever it is, so nothing else
 * is necessary to know.
 */
#include <stdlib.h>
#include <string.h>
#include "irin.h"

char *table(int n, int size);

void tails(void);

#define MAXTEXT 11000
#define MAXLINES 1000
#define MAXENDS 300
/* The bytes that must go away. In a loop, one more jump costs more. */
static u8 least[] = {2, 6, 12};
static char *text;
static char **line;		/* 0: the line is not there any more */
static u16 *hash;		/* of the instruction, 0 for a line that ends a search */
static small *target;		/* 1 + the number of the new label at the line */
static u16 *ends;
static char *loops;		/* the number of loops around each of them, up to 2 */
#define NPLACES 512
static u16 *places;		/* the lines of the labels LM */
static small *jump;		/* the number of the new label to which the line jumps, or 0 */
static u16 *marks;		/* of the lines of the source (`/#`), or 0 if there are none */
static int nlines, nlabels, nends, first;	/* first: the new labels of the functions before this one */

static char *code(char *s)	/* behind the labels */
{
	char *q;

	while ((q = strchr(s, ':')) != 0)
		s = q + 1;
	return s;
}

/* 1 for an instruction whose work depends on the one before it: it cannot be the first one of a copy. */
static int second(char *s)
{
	if (*s == 'j')
		return strncmp(s, "jsr", 3) != 0;
	return strncmp(s, "adc", 3) == 0 || strncmp(s, "sbc", 3) == 0 || strncmp(s, "sxt", 3) == 0 || strncmp(s, "ro", 2) == 0 ||
	    strncmp(s, "cfcc", 4) == 0 || strncmp(s, "set", 3) == 0 || strncmp(s, "sob", 3) == 0;
}

static int operandsize(char *s)
{
	if (*s == '*')
		s++;
	return *s == 'r' || *s == '(' || *s == '-' && s[1] == '(' ? 0 : 2;
}

static int bytes(char *s)
{
	char *q = strchr(s, '\t');
	int n = 2;

	if (q == 0)
		return n;
	n += operandsize(q + 1);
	if ((q = strchr(q, ',')) != 0)
		n += operandsize(q + 1);
	return n;
}

/* The lines before `to` that are the same as those before `from`. The result is their number, and *size their bytes. */
static int common(int from, int to, int *size)
{
	int n, best = 0, sum = 0, most = from > to ? from - to : to - from;
	char *a, *b;

	*size = 0;
	for (n = 1; n < most && from - n >= 0 && to - n >= 0; n++) {
		if (hash[from - n] == 0 || hash[from - n] != hash[to - n] || target[from - n + 1] || line[from - n + 1] != code(line[from - n + 1]))
			break;
		a = code(line[from - n]);
		b = code(line[to - n]);
		if (strcmp(a, b))
			break;
		sum += bytes(a);
		if (!second(a)) {
			best = n;
			*size = sum;
		}
	}
	return best;
}

/* The line with the label to which the line n jumps, or 0. */
static int goal(int n)
{
	char *s = code(line[n]) + 4, *q;
	int l, k;

	if (strncmp(s - 4, "jbr\tLM", 6))
		return 0;
	l = places[atoi(s + 2) & NPLACES - 1];
	if (l == 0 || line[l] == 0)
		return 0;
	k = strlen(s);
	for (q = line[l]; (q = strchr(q, 'L')) != 0; q++)
		if (strncmp(q, s, k) == 0 && q[k] == ':')
			return l;
	return 0;
}

/*
 * `jmp cret` has two words, and a jump to another one that is near has only one. The result is the line of such a jump that
 * stays, or 0.
 */
#define NEAR 200
static int nearest(int n)
{
	int d, k, sum;

	if (strncmp(code(line[n]), "jmp\tcret", 8))
		return 0;
	for (d = -1; d <= 1; d += 2)
		for (k = n + d, sum = 0; k > 0 && k <= nlines && sum < NEAR; k += d) {
			if (line[k] == 0)
				continue;
			if (jump[k] == 0 && hash[k] == hash[n] && strcmp(code(line[k]), code(line[n])) == 0)
				return k;
			sum += bytes(code(line[k]));
		}
	return 0;
}

#define MOST 250			/* new labels */
static void become(int n, int where)		/* the line n is now a jump to the line `where` */
{
	if (target[where] == 0)
		target[where] = ++nlabels;
	hash[n] = 0;
	*code(line[n]) = 0;
	jump[n] = target[where];
}

static void merge(void)
{
	int i, j, n, k, best, where = 0, most, size;

	for (i = 0; i < nends; i++) {
		if (ends[i] == 0)
			continue;
		best = 0;
		most = least[(int)loops[i]] - 1;
		/* the lines that go on to this place without a jump */
		n = goal((int)ends[i]);
		if (n) {
			best = common((int)ends[i], n, &size);
			if (size > most) {
				most = size;
				where = n - best;
			} else
				best = 0;
		}
		for (j = 0; j < nends; j++) {
			if (j == i || ends[j] == 0 || hash[ends[i]] != hash[ends[j]] || hash[ends[i] - 1] != hash[ends[j] - 1] ||
			    strcmp(code(line[ends[i]]), code(line[ends[j]])))
				continue;
			n = common((int)ends[i], (int)ends[j], &size);
			if (size > most) {
				best = n;
				most = size;
				where = ends[j] - n;
			}
		}
		if (best == 0 || nlabels >= MOST)
			continue;
		/* the first line of the copy keeps its labels, and jumps */
		k = ends[i] - best;
		for (n = k + 1; n <= (int)ends[i]; n++) {
			line[n] = 0;
			hash[n] = 0;
		}
		become(k, where);
		ends[i] = 0;
	}
	for (i = 0; i < nends && nlabels < MOST; i++)
		if (ends[i] && loops[i] == 0 && (where = nearest((int)ends[i])) != 0)
			become((int)ends[i], where);
}

static void print(void)
{
	int n;
	u16 shown = 0;

	for (n = 1; n <= nlines; n++) {
		if (line[n] == 0)
			continue;
		if (marks && marks[n] != shown)
			printf("/#%u\n", shown = marks[n]);
		if (target[n])
			printf("LY%d:", first + target[n]);
		if (jump[n])
			printf("%sjbr\tLY%d\n", line[n], first + jump[n]);
		else
			puts(line[n]);
	}
	first += nlabels;
}

/* The lines up to a `=` alone. */
void tails(void)
{
	int used = 0, n, data = 0, depth = 0;
	char *s, *p;
	unsigned h;
	u16 mark = 0;

	if (text == 0) {
		text = table(MAXTEXT, 1);
		line = (char **)table(MAXLINES, (int)sizeof(char *));
		hash = (u16 *)table(MAXLINES, 2);
		target = (small *)table(MAXLINES, (int)sizeof(small));
		jump = (small *)table(MAXLINES, (int)sizeof(small));
		ends = (u16 *)table(MAXENDS, 2);
		loops = table(MAXENDS, 1);
		places = (u16 *)table(NPLACES, 2);
	}
	nlines = nlabels = nends = 0;
	memset((char *)places, 0, NPLACES * (int)sizeof(u16));
	hash[0] = 0;
	while (p = textline(), p[0] != '=' || p[1]) {
		if (*p == '=') {
			depth = atoi(p + 1);
			continue;
		}
		if (*p == 0)
			continue;
		if (*p == '/' && p[1] == '#' && p[2] == 'r') {
			puts(p);		/* it belongs to the complete function */
			continue;
		}
		if (*p == '/' && p[1] == '#') {
			if (marks == 0)
				marks = (u16 *)table(MAXLINES, 2);
			mark = atoi(p + 2);
			continue;
		}
		n = strlen(p) + 1;
		if (used + n > MAXTEXT || nlines >= MAXLINES - 1) {
			/* too large: as it is */
			print();
			do
				if (*p != '=')
					puts(p);
			while (p = textline(), p[0] != '=' || p[1]);
			return;
		}
		s = strcpy(text + used, p);
		used += n;
		line[++nlines] = s;
		if (marks)
			marks[nlines] = mark;
		target[nlines] = jump[nlines] = 0;
		for (; *s == 'L' && s[1] == 'M' && strchr(s, ':'); s = strchr(s, ':') + 1)
			places[atoi(s + 2) & NPLACES - 1] = nlines;
		s = code(s);
		if (strncmp(s, ".text", 5) == 0)
			data = 0;
		else if (strncmp(s, ".data", 5) == 0 || strncmp(s, ".bss", 4) == 0)
			data = 1;
		h = 0;
		if (!data && *s != '.' && *s)
			for (h = 1; *s; s++)
				h = h * 5 + *s | 1;
		hash[nlines] = h;
		s = code(line[nlines]);
		if (h && nends < MAXENDS && (strncmp(s, "jbr", 3) == 0 || strncmp(s, "jmp\tcret", 8) == 0 || strncmp(s, "rts", 3) == 0)) {
			loops[nends] = depth > 2 ? 2 : depth;
			ends[nends++] = nlines;
		}
	}
	merge();
	print();
}
