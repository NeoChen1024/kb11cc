/* kdb: the program, its code and its names */
#include <fcntl.h>
#include <unistd.h>
#include "kdb.h"

int opened(struct file *f, char *name)
{
	if (f->fd >= 0 && f->p)
		close(f->fd);
	f->fd = open(name, 0);
	if (f->fd >= 0)
		fcntl(f->fd, F_SETFD, 1);	/* not for the program */
	f->next = f->left = 0;
	f->p = f->buf;
	return f->fd >= 0;
}

int refill(struct file *f)
{
	int n;

	f->left = 0;
	lseek(f->fd, (off_t)f->next, 0);
	n = read(f->fd, (char *)f->buf, sizeof f->buf);
	if (n <= 0)
		return EOF;
	f->next += n;
	f->left = n - 1;
	f->p = f->buf + 1;
	return f->buf[0];
}

i32 tell_(struct file *f)
{
	return f->next - f->left;
}

void seek_(struct file *f, i32 at)
{
	i32 back = f->next - at;
	int all = f->p - f->buf + f->left;

	if (back >= 0 && back <= (i32)all) {
		f->left = (int)back;
		f->p = f->buf + all - f->left;
		return;
	}
	f->next = at & ~511L;		/* so that it is in one block of the file */
	f->left = 0;
	f->p = f->buf;
	for (all = (int)at & 511; all && get(f) != EOF; all--)
		;
	if (f->left <= 0) {		/* the file ends here or before: the buffer has nothing of it */
		f->next = at;
		f->left = 0;
		f->p = f->buf;
	}
}

u16 getword(struct file *f)
{
	int a = get(f);

	return a & 0377 | get(f) << 8;
}

i32 getlong(struct file *f)		/* the high word first */
{
	i32 a = (i32)getword(f) << 16;

	return a | getword(f);
}

/* ---- The program ---- */

char *program;
u16 textsize, database, dataend, ovbase;
int onespace;
static u16 datasize, head[24];
static i32 ovplace[16], dataplace, symplace, symend, strplace;
static struct file codefile, symbols, strings;

static u16 page(u16 n)
{
	return n + 8191 & ~8191;
}

static void readsymbols(void);

void openprogram(char *name)
{
	int k;
	i32 at;
	u16 most = 0;

	codefile.fd = symbols.fd = strings.fd = -1;
	if (!opened(&codefile, name) || !opened(&symbols, name) || !opened(&strings, name)) {
		perror(name);
		exit(1);
	}
	program = name;
	for (k = 0; k < 24; k++)
		head[k] = getword(&codefile);
	if (head[0] != 0407 && (head[0] & ~021) != 0410) {
		fprintf(stderr, "%s: no program\n", name);
		exit(1);
	}
	textsize = head[1];
	datasize = head[2];
	at = 16;
	if (head[0] & 020) {
		ovbase = page(textsize);
		at = 48;
	}
	ovplace[0] = at;
	at += textsize;
	for (k = 1; k < 16; k++) {
		ovplace[k] = at;
		if (ovbase) {
			at += head[8 + k];
			if (head[8 + k] > most)
				most = head[8 + k];
		}
	}
	dataplace = at;
	onespace = head[0] == 0407;
	database = head[0] & 1 && !onespace ? 0 : onespace ? textsize : page(textsize) + page(most);
	dataend = database + datasize + head[3];
	at += datasize;
	if (!(head[7] & 1))
		at += (i32)textsize + datasize;
	symplace = at;
	symend = strplace = at + head[4];
	readsymbols();
}

/* The sum of all words of the code. */
i32 codesum(void)
{
	i32 sum = 0, left = dataplace - ovplace[0];
	u16 *p;
	int n;

	lseek(codefile.fd, (off_t)ovplace[0], 0);	/* refill() does this again for its own place */
	while (left > 0) {
		n = read(codefile.fd, (char *)codefile.buf, left < (i32)sizeof codefile.buf ? (int)left : sizeof codefile.buf);
		if (n <= 0)
			break;
		left -= n;
		for (p = (u16 *)codefile.buf, n >>= 1; n--; )
			sum += *p++;
	}
	codefile.next = codefile.left = 0;
	codefile.p = codefile.buf;
	return sum;
}

int code(struct place *p, u16 *word)
{
	u16 at = p->at & ~1;
	int k = 0;

	if (ovbase && at >= ovbase) {
		k = p->ov;
		at -= ovbase;
		if (k < 1 || k > 15 || at >= head[8 + k])
			return 0;
	} else if (at >= textsize)
		return 0;
	seek_(&codefile, ovplace[k] + at);
	*word = getword(&codefile);
	return 1;
}

int filedata(u16 at, u16 *word)
{
	at &= ~1;
	if (at < database || at >= dataend)
		return 0;
	*word = 0;
	if ((u16)(at - database) < datasize) {
		seek_(&codefile, dataplace + (u16)(at - database));
		*word = getword(&codefile);
	}
	return 1;
}

/* ---- The names ---- */

static unsigned count, nextsymbol;
static u16 *values;
static u8 *types, *ovs, *marks;		/* a mark is a sum over the name, so that most of the others stay in the file */

static u8 *room(unsigned n)
{
	char *p = malloc(n);

	if (p == 0) {
		fprintf(stderr, "%s has too many symbols\n", program);
		exit(1);
	}
	return (u8 *)p;
}

static void nameplace(unsigned n)
{
	seek_(&symbols, symplace + 8L * n);
	seek_(&strings, strplace + getlong(&symbols));
}

static void readsymbols(void)
{
	unsigned k;
	int c, mark;

	count = (unsigned)(symend - symplace >> 3);
	values = (u16 *)room(2 * count + 2);
	types = room(3 * count + 2);
	ovs = types + count;
	marks = ovs + count;
	for (k = 0; k < count; k++) {
		nameplace(k);
		types[k] = get(&symbols);
		ovs[k] = get(&symbols);
		values[k] = getword(&symbols);
		for (mark = 0; (c = get(&strings)) > 0; )
			mark = mark * 5 + c;
		marks[k] = mark;
	}
}

static void startsymbols(void)
{
	nextsymbol = 0;
}

static int readsymbol(struct symbol *s)
{
	unsigned k = nextsymbol;

	if (k >= count)
		return 0;
	nextsymbol++;
	s->n = k;
	s->type = types[k];
	s->ov = ovs[k];
	s->value = values[k];
	return 1;
}

char *symname(struct symbol *s)
{
	static char name[MAXNAME];
	int k, c;

	nameplace(s->n);
	for (k = 0; k < MAXNAME - 1 && (c = get(&strings)) > 0; k++)
		name[k] = c;
	name[k] = 0;
	return name;
}

/* The name is this one behind the first character, if `first` is not 0. */
static int same(struct symbol *s, int first, char *name)
{
	static char last[MAXNAME];
	static int before = -1;
	static u8 mark;
	char *p;

	if (first != before || strcmp(name, last)) {
		mark = first;
		for (p = name; *p; p++)
			mark = mark * 5 + *p;
		before = -1;
		if (p - name < MAXNAME) {
			strcpy(last, name);
			before = first;
		}
	}
	if (marks[s->n] != mark)
		return 0;
	nameplace(s->n);
	if (first && get(&strings) != first)
		return 0;
	for (; *name; name++)
		if (get(&strings) != *name)
			return 0;
	return get(&strings) == 0;
}

#define ABSOLUTE (S_EXT | 1)
#define ISCODE(s) (((s)->type & 037) == S_TEXT)
#define ISDATA(s) (((s)->type & 037) == S_DATA || ((s)->type & 037) == S_BSS || (s)->type == ABSOLUTE)

int findsymbol(char *name, int data, struct symbol *s)
{
	static struct symbol found;
	int any = 0;

	startsymbols();
	while (readsymbol(s)) {
		if (data ? !ISDATA(s) : !ISCODE(s))
			continue;
		if (same(s, '_', name))
			return 1;
		if (!any && same(s, 0, name)) {
			any = 1;
			found = *s;
		}
	}
	*s = found;
	return any;
}

#define FILENAME 037			/* the linker puts one before the symbols of each object */

int findobject(char *name, int data, struct place *user, struct symbol *s)
{
	struct symbol found;
	int file = 0, own = -1, best = 0, good;

	if (user) {
		startsymbols();
		while (own < 0 && readsymbol(s))
			if (s->type == FILENAME)
				file++;
			else if (ISCODE(s) && !(s->type & S_EXT) && s->value == user->at && s->ov == user->ov)
				own = file;
	}
	file = 0;
	startsymbols();
	while (readsymbol(s)) {
		if (s->type == FILENAME) {
			file++;
			continue;
		}
		if (data ? !ISDATA(s) : !ISCODE(s))
			continue;
		good = s->type & S_EXT ? 2 : file == own ? 3 : 1;
		if (good > best && same(s, '_', name)) {
			best = good;
			found = *s;
		}
	}
	if (best == 0)
		return findsymbol(name, data, s);	/* a name of the assembler */
	*s = found;
	return 1;
}

/* cc gives each function the name `~name`, which is its place also in an overlay. */
int findcode(char *name, struct place *p)
{
	struct symbol s;

	startsymbols();
	while (readsymbol(&s))
		if (ISCODE(&s) && !(s.type & S_EXT) && same(&s, '~', *name == '_' ? name + 1 : name)) {
			p->at = s.value;
			p->ov = s.ov;
			return 1;
		}
	if (!findsymbol(name, 0, &s))
		return 0;
	p->at = s.value;
	p->ov = 0;
	return 1;
}

struct place fstart;
u16 fend;
int fnumber;
static char fname[MAXNAME];
static int known;

char *function(struct place *p)
{
	struct symbol s, best;
	int in = ovbase && p->at >= ovbase, mine, some = 0;
	u16 end;

	if (known && p->ov == fstart.ov && p->at >= fstart.at && p->at < fend)
		return fname;
	if (in && (p->ov < 1 || p->ov > 15))
		return 0;
	end = in ? ovbase + head[8 + p->ov] : textsize;
	if (p->at >= end)
		return 0;
	startsymbols();
	while (readsymbol(&s)) {
		if (!ISCODE(&s))
			continue;
		/* the global name of a function in an overlay is its thunk in the base */
		mine = in ? s.ov == p->ov && s.value >= ovbase : s.value < end;
		if (!mine)
			continue;
		if (s.value > p->at) {
			if (s.value < end)
				end = s.value;
		} else if (!some || s.value > best.value || s.value == best.value && s.type & S_EXT) {
			some = 1;
			best = s;
		}
	}
	if (!some)
		return 0;
	strcpy(fname, symname(&best));
	if (*fname == '~')
		*fname = '_';
	fstart.at = best.value;
	fstart.ov = in ? p->ov : 0;
	fend = end;
	known = 1;
	/* static functions of more than one file can have this name */
	fnumber = 0;
	startsymbols();
	while (readsymbol(&s))
		if (ISCODE(&s) && !(s.type & S_EXT) && same(&s, '~', fname + 1)) {
			if (s.value == fstart.at && s.ov == fstart.ov)
				break;
			fnumber++;
		}
	return fname;
}

static char *distance(char *name, u16 n)
{
	static char text[2][MAXNAME + 10];
	static int k;

	k ^= 1;
	strcpy(text[k], name);
	if (n)
		sprintf(text[k] + strlen(text[k]), "+%o", n);
	return text[k];
}

char *whereback(struct place *p, int back)
{
	char *s = function(p);

	return s ? distance(s, (u16)(p->at + back - fstart.at)) : octal((u16)(p->at + back));
}

char *where(struct place *p)
{
	return whereback(p, 0);
}

#define NEAR 256		/* bytes: a name far before an address says nothing about it. Only the kernel has large tables */

char *dataname(u16 at)
{
	struct symbol s, best;
	int some = 0;
	char *name;

	startsymbols();
	while (readsymbol(&s)) {
		if (!ISDATA(&s) || s.value > at || some && s.value <= best.value)
			continue;
		/* a symbol without a section is an object only if it has a name of C, for example `_u` */
		if (s.type == ABSOLUTE ? at - s.value >= NEAR || *symname(&s) != '_' : !kernel && at - s.value >= NEAR)
			continue;
		some = 1;
		best = s;
	}
	if (!some)
		return 0;
	name = symname(&best);
	return strcmp(name, "_end") && strcmp(name, "_edata") ? distance(name, (u16)(at - best.value)) : (char *)0;
}

/* A thunk is `mov $function+4,r1; jsr r5,ovhndlrN`. */
int thunk(u16 at, struct place *p)
{
	static char handler[] = "ovhndlr1";
	static u16 handlers[16];
	struct place q;
	struct symbol s;
	u16 w[4];
	int k;

	if (ovbase == 0)
		return 0;
	q.ov = 0;
	for (k = 0; k < 4; k++) {
		q.at = at + 2 * k;
		if (q.at >= ovbase || !code(&q, &w[k]))
			return 0;
	}
	if (w[0] != 012701 || w[2] != 004537)
		return 0;
	if (handlers[0] == 0)
		for (k = handlers[0] = 1; k < 16; k++) {
			handler[7] = "0123456789abcdef"[k];
			if (findsymbol(handler, 0, &s))
				handlers[k] = s.value;
		}
	for (k = 1; k < 16; k++)
		if (handlers[k] && handlers[k] == w[3]) {
			p->at = w[1] - 4;
			p->ov = k;
			return 1;
		}
	return 0;
}

int afterframe(struct place *p)
{
	u16 word;

	/* JSR R5,csv, also with an absolute address */
	if (function(p) == 0 || p->at != fstart.at || !code(p, &word) || word != 004567 && word != 004537)
		return 0;
	p->at += 4;
	return 1;
}
