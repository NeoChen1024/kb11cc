/* kdb: the lines of the source (docs/debug.md) */
#include "kdb.h"

struct part parts[MAXPART];
int nparts;
struct file table;
i32 partend;
static struct file source;

/* The table has the size and the sum of the code of its program. */
static int belongs(void)
{
	u16 size;

	if (getword(&table) != ('k' | 'd' << 8) || getword(&table) != ('b' | 'g' << 8) || getword(&table) != 1)
		return 0;
	size = getword(&table);
	getlong(&table);
	return size == textsize && getlong(&table) == codesum();
}

void opentable(void)
{
	static char name[200];
	i32 at = 16, length;
	u16 kind;
	int types;

	table.fd = source.fd = -1;
	sprintf(name, "%.190s.kdbg", program);
	if (!opened(&table, name))
		return;
	if (!belongs()) {
		printf("%s belongs to another program\n", name);
		return;
	}
	for (;;) {
		seek_(&table, at);
		if (getword(&table) != ('k' | 'l' << 8))
			break;
		kind = getword(&table);
		length = getlong(&table);
		if (length < 0)
			break;
		if (nparts == MAXPART) {
			printf("%s: only the first %d parts\n", name, MAXPART);
			break;
		}
		types = kind == ('t' | 'y' << 8);
		if (types || kind == ('i' | 'n' << 8)) {
			parts[nparts].at = at;
			parts[nparts].types = types;
			if (!types) {
				parts[nparts].ov = getword(&table);
				parts[nparts].base = getword(&table);
			}
			nparts++;
		}
		at += 8 + length + (length & 1);
	}
}

void openpart(int n)
{
	seek_(&table, parts[n].at + 4);
	partend = getlong(&table);
	partend += parts[n].at + 8;
	if (!parts[n].types)
		getlong(&table);
}

#define BITS 037777

static u16 address, line;
static int regs;

/* The next address with its line. 0: the end of the part, 2: the end of a function, then its files can come. */
static int nextline(void)
{
	int c;

	while (tell_(&table) < partend) {
		c = get(&table);
		if (c == 1) {
			address = getword(&table);
			line = getword(&table);
			return 1;
		}
		if (c == 2) {
			address = getword(&table);
			line = 0;
			return 2;
		}
		if (c == 5 || c == 6)
			regs = c - 4;
		if (c == 3)
			while (tell_(&table) < partend && get(&table) > 0)
				;
		else if (c >= 16) {
			address += (c - 16) / 10 * 2;
			line += (c - 16) % 10 - 3;
			return 1;
		}
	}
	return 0;
}

static i32 files;		/* those of the last function that has some */

/* Behind the end of a function: whether it has files of its own. */
static void readfiles(void)
{
	i32 at = tell_(&table);

	if (at < partend && get(&table) == 3)
		files = at;
	seek_(&table, at);		/* nextline() goes over them */
}

static int filename_(int n, char *name)
{
	i32 back = tell_(&table);
	int k, c;

	name[0] = 0;
	if (files == 0)
		return 0;
	seek_(&table, files);
	for (; tell_(&table) < partend && get(&table) == 3; n--) {
		for (k = 0; tell_(&table) < partend && (c = get(&table)) > 0; )
			if (k < 79)
				name[k++] = c;
		name[k] = 0;
		if (n == 0)
			break;
		name[0] = 0;
	}
	seek_(&table, back);
	return name[0] != 0;
}

int lineat(struct place *p, struct line *l)
{
	int n, k, best = -1, over;
	u16 found = 0;

	for (n = 0; n < nparts; n++)
		if (!parts[n].types && parts[n].ov == p->ov && parts[n].base <= p->at && (best < 0 || parts[n].base >= parts[best].base))
			best = n;
	if (best < 0)
		return 0;
	openpart(best);
	address = line = regs = 0;
	files = 0;
	l->to = 0;
	for (over = 0; k = nextline(); ) {
		if (!over && (u16)(parts[best].base + address) > p->at) {
			over = 1;
			l->to = parts[best].base + address;
		}
		if (!over) {
			found = line;
			l->from = parts[best].base + address;
		}
		if (k == 2) {
			readfiles();
			if (over)
				break;
			regs = 0;
		}
	}
	l->regs = regs;
	l->line = found & BITS;
	return over && found && filename_(found >> 14, l->file);
}

static char *last(char *name)
{
	char *s = strrchr(name, '/');

	return s ? s + 1 : name;
}

/* The first code of this line, or of the next one with code. */
int findline(char *file, int wanted, struct place *p)
{
	int n, k, some = 0, which, nearest = BITS + 1, i;
	i32 begin;
	u16 a, b;
	char name[80];

	for (n = 0; n < nparts; n++) {
		if (parts[n].types)
			continue;
		openpart(n);
		address = line = 0;
		files = 0;
		for (;;) {
			begin = tell_(&table);
			a = address;
			while ((k = nextline()) == 1)
				;
			if (k == 0)
				break;
			b = address;
			readfiles();
			for (which = i = 0; i < 4 && filename_(i, name); i++)
				if (strcmp(name, file) == 0 || strcmp(last(name), file) == 0)
					which |= 1 << i;
			if (which == 0)
				continue;
			some = 1;
			seek_(&table, begin);
			address = a;
			line = 0;
			while (nextline() == 1)
				if (which >> (line >> 14) & 1 && line && (line & BITS) >= wanted && (line & BITS) < nearest) {
					nearest = line & BITS;
					p->at = parts[n].base + address;
					p->ov = parts[n].ov;
				}
			address = b;
			line = 0;
		}
	}
	return some && nearest <= BITS;
}

int issource(char *name)		/* so that `b x.c:3` is no name */
{
	struct place p;

	return findline(name, 1, &p);
}

char *linetext(struct place *p)
{
	static char text[120];
	struct line l;

	text[0] = 0;
	if (p->ov)
		sprintf(text, "  overlay %d", p->ov);
	if (lineat(p, &l))
		sprintf(text + strlen(text), "  %s:%d", l.file, l.line);
	return text;
}

/* ---- The source ---- */

static char sourcename[80];
static int nextsource;		/* the number of the line at the place of the file */

static int opensource(char *file)
{
	static char name[200];
	int k;

	if (source.fd >= 0 && strcmp(sourcename, file) == 0)
		return 1;
	*sourcename = 0;
	if (!opened(&source, file)) {
		/* the program can come from another directory */
		for (k = 0; sources[k]; k++) {
			sprintf(name, "%.100s/%s", sources[k], last(file));
			if (opened(&source, name))
				break;
		}
		if (sources[k] == 0 && !opened(&source, last(file)))
			return 0;
	}
	strcpy(sourcename, file);
	nextsource = 1;
	return 1;
}

/* These lines, with a mark at one of them. */
void showsource(char *file, int from, int to, int mark)
{
	int c;

	if (!opensource(file))
		return;
	if (from < nextsource) {
		seek_(&source, (i32)0);
		nextsource = 1;
	}
	while (nextsource <= to) {
		if ((c = get(&source)) == EOF)
			return;
		if (nextsource >= from)
			printf("%c%5d\t", nextsource == mark ? '>' : ' ', nextsource);
		for (; c != '\n' && c != EOF; c = get(&source))
			if (nextsource >= from)
				putchar(c);
		if (nextsource++ >= from)
			putchar('\n');
	}
}

void nearline(struct line *l)
{
	struct place p;

	if (alive)
		here(&p);
	else if (!findcode("main", &p))
		p.at = p.ov = 0;
	if (!lineat(&p, l))
		fail("no line is known here: give FILE:LINE", "");
}
