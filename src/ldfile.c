/* The files that the linker reads: objects, libraries, and their symbols. */
#include <fcntl.h>
#include <unistd.h>
#include <sys/types.h>
#include <sys/stat.h>
#include "kld.h"

struct in in[4];
struct header head;
char membername[256];
i32 inside;
char *filename;
char *dirs[MAXDIR];
int ndirs;

static int fd;
static u8 inbuf[4][BUFFER];
static i32 filedate, memberdate;
i32 membersize;
static i32 strings;		/* the place of the names of this object */
static u16 symsleft;

/* ---- Reading ---- */

void infill(struct in *s)
{
	lseek(fd, (long)s->at, 0);
	s->left = read(fd, (char *)s->buf, BUFFER);
	if (s->left <= 0)
		error(FATAL, "premature EOF");
	s->p = s->buf;
	s->at += s->left;
}

/*
 * An object in a library can start at an odd place. Words must be at even places of the buffer, so that a PDP-11 can read them
 * and a word is never in two buffers.
 */
static void seek_(struct in *s, i32 at, int names)
{
	int k;

	if (s->at >= 0 && at < s->at && at >= s->at - (s->p - s->buf) - s->left) {
		k = (int)(at - (s->at - s->left));
		if (names || !(s->p - s->buf + k & 1)) {
			s->p += k;
			s->left -= k;
			return;
		}
	}
	s->at = at;
	infill(s);
}

void inseek(struct in *s, i32 at)
{
	seek_(s, at, 0);
}

u16 inword(struct in *s)
{
	u16 w;

	if (s->left < 2)
		infill(s);
#ifdef pdp11
	w = *(u16 *)s->p;
#else
	w = s->p[0] | s->p[1] << 8;
#endif
	s->p += 2;
	s->left -= 2;
	return w;
}

i32 inlong(struct in *s)
{
	u16 high = inword(s);

	return (i32)((u32)high << 16 | inword(s));
}

/* A name of at most MAXNAME characters. */
void inname(struct in *s, i32 at, char *name)
{
	int k;

	seek_(s, at, 1);
	for (k = 0; k < MAXNAME; k++) {
		if (s->left == 0)
			infill(s);
		s->left--;
		if ((*name++ = *s->p++) == 0)
			return;
	}
	*name = 0;
}

/* ---- Libraries ---- */

static i32 number(char *s, int n)
{
	char text[16];

	memcpy(text, s, n);
	text[n] = 0;
	return (i32)atol(text);
}

int member(i32 at)
{
	char h[60];
	int n;

	lseek(fd, (long)at, 0);
	if (read(fd, h, 60) != 60 || h[58] != '`' || h[59] != '\n' || h[0] == ' ')
		return 0;
	memberdate = number(h + 16, 12);
	membersize = number(h + 48, 10);
	inside = 60;
	if (strncmp(h, "#1/", 3) == 0) {
		/* the name is behind the header, as a part of the size */
		n = (int)number(h + 3, 13);
		if (n <= 0 || n > 255 || read(fd, membername, n) != n)
			return 0;
		membername[n] = 0;
		inside += n;
		membersize -= n;
	} else {
		for (n = 16; n && h[n - 1] == ' '; n--)
			;
		memcpy(membername, h, n);
		membername[n] = 0;
	}
	return 1;
}

i32 nextmember(void)		/* the distance to the next one */
{
	return inside + membersize + (membersize + inside & 1);
}

int contents(void)
{
	if (!member((i32)8) || strcmp(membername, "__.SYMDEF"))
		return 0;
	return filedate > memberdate ? 2 : 1;
}

/* ---- Files ---- */

int openfile(char *name, int fatal)
{
	static char path[200];
	struct stat st;
	char magic[8];
	int k;

	filename = name;
	membername[0] = 0;
	if (name[0] == '-') {
		for (k = 0, fd = -1; k < ndirs && fd < 0; k++) {
			if (strlen(dirs[k]) + strlen(name) + 6 > sizeof path)
				continue;
			strcpy(path, dirs[k]);
			strcat(path, "/lib");
			strcat(path, name + 2);
			strcat(path, ".a");
			fd = open(path, 0);
		}
		if (fd >= 0)
			filename = path;
	} else
		fd = open(name, 0);
	if (fd < 0) {
		if (fatal != 2)
			error(fatal ? FATAL : WARN, "cannot open");
		return -1;
	}
	fstat(fd, &st);
	filedate = (i32)st.st_mtime;
	membersize = (i32)st.st_size;
	for (k = 0; k < 4; k++) {
		in[k].buf = inbuf[k];
		in[k].at = -1;
	}
	if (read(fd, magic, 8) != 8)
		error(FATAL, "premature EOF");
	return memcmp(magic, "!<arch>\n", 8) == 0;
}

void closefile(void)
{
	close(fd);
}

/* ---- Objects ---- */

int header(i32 at)
{
	struct in *s = &in[TEXT];

	inseek(s, at);
	head.magic = inword(s);
	head.text = inword(s);
	head.data = inword(s);
	head.bss = inword(s);
	head.syms = inword(s);
	head.entry = inword(s);
	head.unused = inword(s);
	head.flag = inword(s);
	if (head.magic != NORMAL)
		error(FATAL, "bad magic number");
	head.text += head.text & 1;
	head.data += head.data & 1;
	head.bss += head.bss & 1;
	if (head.syms == 0) {
		if (head.text + head.data == 0)
			return 0;
		error(FATAL, "no namelist");
	}
	if (head.flag & 1)
		error(FATAL, "No relocation bits");
	return 1;
}

i32 symplace(void)
{
	return 16 + 2 * ((i32)head.text + head.data);
}

/*
 * The parts of an object behind its names (docs/linker.md) are at an even distance from its start. `ld -r` can put more than one
 * of a kind into an object. The result is the place of the contents, or 0 if there are no more.
 */
u16 partkind;
int hastypes;

i32 nextpart(i32 at, i32 size, i32 here, i32 *len)
{
	struct in *s = &in[SYMBOLS];

	here += here - at & 1;
	if (here + 8 > at + size)
		return 0;
	inseek(s, here);
	if (inword(s) != ('k' | 'l' << 8))
		return 0;
	partkind = inword(s);
	*len = inlong(s);
	if (partkind == TYPES)
		hastypes = 1;
	return partkind == SECOND || partkind == LINES || partkind == TYPES ? here + 8 : 0;
}

i32 firstpart(i32 at, i32 size, i32 *len)		/* header() has read the object */
{
	i32 here = at + symplace() + head.syms;

	if (here + 4 > at + size)
		return 0;
	inseek(&in[SYMBOLS], here);
	return nextpart(at, size, here + inlong(&in[SYMBOLS]), len);
}

static i32 onlysecond(i32 at, i32 size, i32 here, i32 *len)
{
	while (here && partkind != SECOND)
		here = nextpart(at, size, here + *len, len);
	return here && *len > 65000 ? 0 : here;		/* klto has only 16 bits for a place in it */
}

i32 irnext(i32 at, i32 size, i32 here, i32 *len)
{
	return onlysecond(at, size, nextpart(at, size, here, len), len);
}

i32 irplace(i32 at, i32 size, i32 *len)
{
	return onlysecond(at, size, firstpart(at, size, len), len);
}

/* The places of libraries. On another computer, those of 2.11BSD are in KB11_ROOT. */
static char *places[] = {"/lib", "/usr/lib", "/usr/local/lib"};

/* ---- The table of contents of a library ---- */

static i32 entry, entries, entrynames;
i32 entryplace;

void startcontents(void)
{
	member((i32)8);
	entry = 8 + inside;
	inseek(&in[TABLE], entry);
	entries = inlong(&in[TABLE]);
	entry += 4;
	entrynames = entry + entries + 4;
	entries /= 8;
}

/* The next symbol that is not of the member at `done`; its own member is at entryplace. The result is 0 at the end. */
int nextentry(char *name, i32 done)
{
	i32 at;

	for (; entries; entries--, entry += 8) {
		/* a user of the table can need the buffers too */
		inseek(&in[TABLE], entry);
		at = inlong(&in[TABLE]);
		entryplace = inlong(&in[TABLE]);
		if (entryplace == done && done)
			continue;
		inname(&in[TABNAMES], entrynames + at, name);
		entries--;
		entry += 8;
		return 1;
	}
	return 0;
}

/* ---- Names ---- */

u8 mark;

int hash(char *s)
{
	u16 h = 0;

	while (*s)
		h = h * 5 + *s++;
	mark = h >> 8;
	return (h ^ h >> 7) & 511;
}

static void tmfail(struct tmstr *t, char *s)
{
	error(FATAL, t->mem.err ? "cannot use the file for a large table" : s && strlen(s) >= NAMEPAGE ? "a name is too long" :
	    "a table has more than 64 KiB");
}

u16 tmput(struct tmstr *t, char *s)
{
	unsigned n = tmstr_put(t, s);

	if (n == TMSTR_NONE)
		tmfail(t, s);
	return n;
}

char *tmget(struct tmstr *t, u16 n)
{
	char *s = tmstr_get(t, n);

	if (s == 0)
		tmfail(t, (char *)0);
	return s;
}

void adddir(char *s)
{
	if (ndirs == MAXDIR)
		error(FATAL, "-L: too many directories");
	dirs[ndirs++] = s;
}

void defaultdirs(void)
{
	int k;
	char *s;

	for (k = 0; k < 3; k++) {
		s = places[k];
#ifndef pdp11
		if (getenv("KB11_ROOT")) {
			s = malloc(strlen(getenv("KB11_ROOT")) + 20);
			if (s == 0)
				error(FATAL, "no memory");
			strcpy(s, getenv("KB11_ROOT"));
			strcat(s, places[k]);
		}
#endif
		adddir(s);
	}
}

void startsymbols(i32 at)
{
	at += symplace();
	inseek(&in[SYMBOLS], at);
	strings = at + head.syms;
	symsleft = head.syms / 8;
}

/*
 * The next symbol, in `cur`, with its address in the program. The names of the symbols that only this object has: all of them
 * (want = 1), not those that start with L (2), or only the first character (0). The result is 0 at the end, and 2 without the
 * complete name.
 */
int readsymbol(int want)
{
	struct in *s = &in[SYMBOLS];
	i32 at;
	u16 w;

	if (symsleft == 0)
		return 0;
	symsleft--;
	at = strings + inlong(s);
	w = inword(s);
	cur.type = w & 0377;
	cur.ov = w >> 8;
	cur.value = inword(s);
	switch (cur.type) {
	case TXT: case EXT + TXT:
		cur.value += rtext;
		break;
	case DAT: case EXT + DAT:
		cur.value += rdata;
		break;
	case BSS: case EXT + BSS:
		cur.value += rbss;
		break;
	case EXT + UNDEF:
		break;
	default:
		if (cur.type & EXT)
			cur.type = EXT + ABS;
	}
	if (!(cur.type & EXT) && want != 1) {
		seek_(&in[STRINGS], at, 1);
		if (in[STRINGS].left == 0)
			infill(&in[STRINGS]);
		cur.name[0] = *in[STRINGS].p;
		if (want == 0 || cur.name[0] == 'L')
			return 2;
	}
	inname(&in[STRINGS], at, cur.name);
	return 1;
}
