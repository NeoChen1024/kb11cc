/*
 * The second pass of the linker: the text and the data with their addresses. The first pass gives the place of each part of the
 * output, so all parts go directly to their places in the file.
 */
#include <fcntl.h>
#include <unistd.h>
#include "kld.h"

struct out out[7];
u16 atext, adata, abss;

static u8 outbuf[7][BUFFER / 2];
static i32 namesize;			/* of the names of the symbols */
static u16 written;			/* symbols */
static i32 end;				/* of the names in the file */

/* The symbols of the object that have a number in its relocation: their number there, and in the table. */
#define EXTERNALS 1700		/* a table in a unit of klto can have all the strings of the program (MAXNONE there) */
static u16 number[EXTERNALS], which[EXTERNALS];
static int nexternals;

/* ---- Writing ---- */

static void flush(struct out *o)
{
	int n = o->p - o->buf;

	if (n) {
		lseek(o->fd, (long)o->at, 0);
		if (write(o->fd, (char *)o->buf, n) != n)
			error(FATAL, "cannot write the output");
		o->at += n;
		o->p = o->buf;
	}
}

void outword(struct out *o, u16 w)
{
	if (o->p == o->end)
		flush(o);
#ifdef pdp11
	*(u16 *)o->p = w;
#else
	o->p[0] = w;
	o->p[1] = w >> 8;
#endif
	o->p += 2;
}

static void outbyte(struct out *o, int c)
{
	if (o->p == o->end)
		flush(o);
	*o->p++ = c;
}

void outplace(int k, i32 at)
{
	out[k].at = at;
	out[k].p = out[k].buf = outbuf[k];
	out[k].end = out[k].buf + BUFFER / 2;
}

void outstart(char *name)
{
	int k, fd = open(name, 1 | O_CREAT | O_TRUNC, 0666);

	if (fd < 0)
		error(FATAL, "cannot create output");
	for (k = 0; k < 7; k++)
		out[k].fd = fd;
	namesize = 4;
}

void outsymbol(char *name, int type, int ov, u16 value)
{
	struct out *o = &out[OSYMS];

	if (written == 8191)	/* the header has 16 bits for 8 bytes of each one */
		error(FATAL, "too many symbols for the output");
	outword(o, (u16)(namesize >> 16));
	outword(o, (u16)namesize);
	outword(o, (u16)(type | ov << 8));
	outword(o, value);
	written++;
	do {
		outbyte(&out[ONAMES], *name);
		namesize++;
	} while (*name++);
}

/* The headers come last, because only then the number of the symbols is certain. */
void outend(struct header *h, u16 *overlays)
{
	int k;

	for (k = 0; k < 7; k++)
		if (out[k].buf)
			flush(&out[k]);
	if (!sflag) {
		k = ONAMES;
		end = out[k].at;
		outplace(k, out[k].at - (namesize - 4) - 4);
		outword(&out[k], (u16)(namesize >> 16));
		outword(&out[k], (u16)namesize);
		flush(&out[k]);
	}
	outplace(OTEXT, (i32)0);
	outword(&out[OTEXT], h->magic);
	outword(&out[OTEXT], h->text);
	outword(&out[OTEXT], h->data);
	outword(&out[OTEXT], h->bss);
	outword(&out[OTEXT], (u16)(written * 8));
	outword(&out[OTEXT], h->entry);
	outword(&out[OTEXT], h->unused);
	outword(&out[OTEXT], h->flag);
	if (overlays)
		for (k = 0; k <= MAXOV; k++)
			outword(&out[OTEXT], overlays[k]);
	flush(&out[OTEXT]);
}

/* ---- An object ---- */

/* The symbol for a relocation word. */
static int external(u16 r)
{
	int low = 0, high = nexternals, k;

	r >>= 4;
	while (low < high) {
		k = (low + high) >> 1;
		if (number[k] < r)
			low = k + 1;
		else
			high = k;
	}
	if (low == nexternals || number[low] != r)
		error(FATAL, "local symbol botch");
	return which[low];
}

int localbase;

/* The text or the data of an object, n bytes, which has the address `at` in the program. */
static void words(i32 from, i32 relocation, u16 n, u16 at, struct out *o, struct out *o2)
{
	struct in *s = &in[TEXT], *q = &in[RELOC];
	struct sym *y;
	u16 w, r;
	int k;

	if (n == 0)
		return;
	inseek(s, from);
	inseek(q, relocation);
	for (n >>= 1; n; n--) {
		w = inword(s);
		r = inword(q);
		if (r) {
			switch (r & 016) {
			case 2:
				w += rtext;
				break;
			case 4:
				w += rdata;
				break;
			case 6:
				w += rbss;
				break;
			case 010:
				k = external(r);
				y = symof(k, 0);
				if (y->type == EXT + UNDEF) {
					if (localbase + k > 07777)	/* a relocation has 12 bits for it */
						error(FATAL, "too many symbols before an undefined one");
					r = (r & 1) + (localbase + k << 4) + 010;
					break;
				}
				w += y->value;
				r = (r & 1) + (y->type - (EXT + ABS) << 1);
			}
			if (r & 1)
				w -= at;
		}
		outword(o, w);
		if (o2)
			outword(o2, r);
	}
}

/* ---- What is behind the names of an object ---- */

/* The part at `here`. The code of the object is `text` bytes higher now. */
static void copypart(struct out *o, i32 here, i32 len, int ov, u16 text)
{
	struct in *s = &in[TEXT];

	outword(o, (u16)('k' | 'l' << 8));
	outword(o, partkind);
	outword(o, (u16)(len >> 16));
	outword(o, (u16)len);
	inseek(s, here);
	if (partkind == LINES) {
		inword(s);
		outword(o, (u16)ov);
		outword(o, (u16)(inword(s) + text));
		len -= 4;
	}
	for (; len; len--) {
		if (s->left == 0)
			infill(s);
		s->left--;
		outbyte(o, *s->p++);
	}
}

/* With -r, behind the names of the output. */
void copyparts(i32 at, int forms)
{
	static u16 text;
	struct out *o = &out[OTREL];
	i32 here, len;

	header(at);
	for (here = firstpart(at, membersize, &len); here; here = nextpart(at, membersize, here + len, &len)) {
		if (partkind == SECOND ? !forms : !rflag)
			continue;
		end += end & 1;
		outplace(OTREL, end);
		copypart(o, here, len, 0, text);
		flush(o);
		end += 8 + len;
	}
	text += head.text;
}

/*
 * The lines of a program are in a file of their own, so that strip and install -s do not remove them (docs/debug.md). No program
 * has a relocation: its buffer is free.
 */
static int lines = -1;

static char *linename(void)
{
	char *s = strcmp(output, "l.out") ? output : "a.out", *q = malloc((unsigned)strlen(s) + 6);

	if (q == 0)
		error(FATAL, "no memory");
	strcpy(q, s);
	return strcat(q, ".kdbg");
}

static void openlines(void)
{
	if (lines >= 0)
		return;
	lines = open(linename(), 1 | O_CREAT | O_TRUNC, 0666);
	if (lines < 0)
		error(FATAL, "cannot create the file of the lines");
	outplace(OTREL, (i32)16);
	out[OTREL].fd = lines;
}

static void copylines(i32 at)
{
	i32 here, len;

	for (here = firstpart(at, membersize, &len); here; here = nextpart(at, membersize, here + len, &len)) {
		if (partkind != LINES)
			continue;
		openlines();
		copypart(&out[OTREL], here, len, within ? overlay : 0, rtext);
	}
}

/*
 * Most objects have the same structures, from the headers. The program gets a structure or a variable of an object only if it is
 * another one than the first one with this name. So a debugger first looks at the object, and then takes the first one
 * (docs/debug.md). This table has two words for the text of each first one. The relocation does not need its memory any more.
 */
#define FIRST (EXTERNALS * 2 / 3)
#define KEY(n) number[n]
#define TEXT0(n) which[n]
#define TEXT1(n) (n < FIRST / 2 ? number : which)[FIRST + (n < FIRST / 2 ? n : n - FIRST / 2)]
#define MAXTYPE 340

static int different(char *line)
{
	char *s = *line == 'v' ? line + 1 : strrchr(line, ' ') + 1;
	u16 key = *line == 'v', h = 0, g = 0;
	int n;

	for (; *s && *s != ' '; s++)
		key = key * 31 + *s;
	key |= key == 0;
	for (s = line; *s; s++) {
		h = h * 33 ^ *s;
		g = g * 31 + *s;
	}
	/* the members of a structure without a tag are in the next lines */
	if (*line == 'v' && (s[-1] == '{' || s[-1] == '<'))
		return 1;
	for (n = key % FIRST; KEY(n); n = n ? n - 1 : FIRST - 1)
		if (KEY(n) == key)
			return TEXT0(n) != h || TEXT1(n) != g;
	if (nexternals < FIRST - 1) {
		nexternals++;
		KEY(n) = key;
		TEXT0(n) = h;
		TEXT1(n) = g;
	}
	return 1;
}

static void typepart(i32 here, i32 len)
{
	struct out *o = &out[OTREL];
	struct in *s = &in[TEXT];
	char line[MAXTYPE];
	i32 start, all;
	int n, c, inall = 0, keep = 1;

	flush(o);
	start = o->at;
	outword(o, (u16)('k' | 'l' << 8));
	outword(o, (u16)TYPES);
	outword(o, (u16)0);
	outword(o, (u16)0);
	inseek(s, here);
	while (len > 0) {
		for (n = 0; len > 0; ) {
			if (s->left == 0)
				infill(s);
			s->left--;
			len--;
			c = *s->p++;
			if (c == '\n')
				break;
			if (n < MAXTYPE - 1)
				line[n++] = c;
		}
		line[n] = 0;
		if (n == 0)
			continue;
		if (*line == 'e')
			inall = 1;	/* those before it are of a function */
		if (*line != 'm' && *line != '}')
			keep = !inall || *line != 's' && *line != 'u' && *line != 'v' || different(line);
		if (keep) {
			for (n = 0; line[n]; n++)
				outbyte(o, line[n]);
			outbyte(o, '\n');
		}
	}
	if (o->p - o->buf & 1)
		outbyte(o, '\n');
	flush(o);
	all = o->at;
	o->at = start + 4;
	outword(o, (u16)(all - start - 8 >> 16));
	outword(o, (u16)(all - start - 8));
	flush(o);
	o->at = all;
}

void copytypes(i32 at)
{
	static int started;
	i32 here, len;

	if (!started++) {
		nexternals = 0;
		memset((char *)number, 0, sizeof number);
	}
	header(at);
	for (here = firstpart(at, membersize, &len); here; here = nextpart(at, membersize, here + len, &len))
		if (partkind == TYPES) {
			openlines();
			typepart(here, len);
		}
}

/* The head: the sizes and the sum of the text, so that a debugger can see if the program is another one. */
void endlines(struct header *h, u16 *overlays)
{
	struct out *o = &out[OTREL];
	i32 n = h->text;
	u32 sum = 0;
	FILE *f;
	int k;

	if (lines < 0)
		return;
	flush(o);
	f = fopen(output, "r");
	if (f == 0)
		error(FATAL, "cannot read the output");
	fseek(f, overlays ? 48L : 16L, 0);
	if (overlays)
		for (k = 1; k <= MAXOV; k++)
			n += overlays[k];
	for (; n > 0; n -= 2) {
		k = getc(f);
		sum += (u16)(k | getc(f) << 8);
	}
	fclose(f);
	o->at = 0;
	outword(o, (u16)('k' | 'd' << 8));
	outword(o, (u16)('b' | 'g' << 8));
	outword(o, (u16)1);
	outword(o, h->text);
	outword(o, h->data);
	outword(o, h->bss);
	outword(o, (u16)(sum >> 16));
	outword(o, (u16)sum);
	flush(o);
}

/* The object at this place of the file. */
void load(i32 at)
{
	struct sym *y;
	int n, k;
	i32 place = at + 16;

	if (!header(at))
		return;
	rtext = atext;
	rdata = adata - head.text;
	rbss = abss - head.text - head.data;
	startsymbols(at);
	nexternals = 0;
	for (n = 0; k = readsymbol(xflag ? 0 : Xflag ? 2 : 1); n++) {
		if (Sflag && ((cur.type & TYPE) == ABS || (cur.type & TYPE) > BSS))
			continue;
		if (!(cur.type & EXT)) {
			if (k == 2)
				continue;
			if (cur.type == TXT && within)
				cur.ov = overlay;
			outsymbol(cur.name, (int)cur.type, (int)cur.ov, cur.value);
			continue;
		}
		k = find(cur.name);
		if (k < 0)
			error(FATAL, "internal error: symbol not found");
		if (cur.type == EXT + UNDEF || cur.type == EXT + TXT) {
			if (nexternals == EXTERNALS)
				error(FATAL, "Local symbol overflow");
			number[nexternals] = n;
			which[nexternals++] = k;
			continue;
		}
		y = symof(k, 0);
		if (cur.type != y->type || cur.value != (y->ov ? y->place : y->value)) {
			printf("%s: ", cur.name);
			error(WRONG, "multiply defined");
		}
	}
	words(place, place + head.text + head.data, head.text, rtext, &out[within ? OOVERLAY : OTEXT], rflag ? &out[OTREL] : (struct out *)0);
	place += head.text;
	words(place, place + head.text + head.data, head.data, rdata, &out[ODATA], rflag ? &out[ODREL] : (struct out *)0);
	if (!rgiven)
		copylines(at);
	atext += head.text;
	adata += head.data;
	abss += head.bss;
}
