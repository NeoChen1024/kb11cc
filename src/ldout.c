/*
 * The second pass of the linker: the text and the data with their addresses. The first pass gives the place of each part of the
 * output, so all parts go directly to their places in the file.
 */
#include <fcntl.h>
#include <unistd.h>
#include "kld.h"

struct out out[7];
u16 atext, adata, abss;

static int fd;
static u8 outbuf[7][BUFFER / 2];
static i32 namesize;			/* of the names of the symbols */
static u16 written;			/* symbols */
static i32 end;				/* of the names in the file */

/* The symbols of the object that have a number in its relocation: their number there, and in the table. */
#define EXTERNALS 900
static u16 number[EXTERNALS], which[EXTERNALS];
static int nexternals;

/* ---- Writing ---- */

static void flush(struct out *o)
{
	int n = o->p - o->buf;

	if (n) {
		lseek(fd, (long)o->at, 0);
		if (write(fd, (char *)o->buf, n) != n)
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
	fd = open(name, 1 | O_CREAT | O_TRUNC, 0666);
	if (fd < 0)
		error(FATAL, "cannot create output");
	namesize = 4;
}

void outsymbol(char *name, int type, int ov, u16 value)
{
	struct out *o = &out[OSYMS];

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
				y = &sym[k];
				if (y->type == EXT + UNDEF) {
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
		y = &sym[k];
		if (cur.type != y->type || cur.value != (y->ov ? y->place : y->value)) {
			printf("%s: ", cur.name);
			error(WRONG, "multiply defined");
		}
	}
	words(place, place + head.text + head.data, head.text, rtext, &out[within ? OOVERLAY : OTEXT], rflag ? &out[OTREL] : (struct out *)0);
	place += head.text;
	words(place, place + head.text + head.data, head.data, rdata, &out[ODATA], rflag ? &out[ODREL] : (struct out *)0);
	atext += head.text;
	adata += head.data;
	abss += head.bss;
}

/* With -r, the second forms go behind the names. */
void copyforms(i32 at)
{
	struct out *o = &out[OTREL];
	struct in *s = &in[TEXT];
	i32 here, len, k;

	header(at);
	for (here = irplace(at, membersize, &len); here; here = irnext(at, membersize, here + len, &len)) {
		end += end & 1;
		outplace(OTREL, end);
		outword(o, (u16)('k' | 'l' << 8));
		outword(o, (u16)('t' | 'o' << 8));
		outword(o, (u16)(len >> 16));
		outword(o, (u16)len);
		inseek(s, here);
		for (k = len; k; k--) {
			if (s->left == 0)
				infill(s);
			s->left--;
			outbyte(o, *s->p++);
		}
		flush(o);
		end += 8 + len;
	}
}
