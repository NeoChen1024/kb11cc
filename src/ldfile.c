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
char *dirs[25];
int ndirs;

static int fd;
static u8 inbuf[4][BUFFER];
static i32 filedate, memberdate, membersize;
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

/* The buffers start at even places, so a word is never in two of them. */
void inseek(struct in *s, i32 at)
{
	int k;

	if (s->at >= 0 && at < s->at && at >= s->at - (s->p - s->buf) - s->left) {
		k = (int)(at - (s->at - s->left));
		s->p += k;
		s->left -= k;
		return;
	}
	k = (int)at & 1;
	s->at = at - k;
	infill(s);
	s->p += k;
	s->left -= k;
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

	inseek(s, at);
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
		inseek(&in[STRINGS], at);
		if (in[STRINGS].left == 0)
			infill(&in[STRINGS]);
		cur.name[0] = *in[STRINGS].p;
		if (want == 0 || cur.name[0] == 'L')
			return 2;
	}
	inname(&in[STRINGS], at, cur.name);
	return 1;
}
