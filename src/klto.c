/*
 * klto: the first step of the optimization of a complete program (docs/linker.md). kld runs it.
 * Usage: klto PREFIX <the arguments of the link>
 *
 * It reads the objects that have a second form, and those members of the libraries that the program needs. From the functions
 * that other code uses, it marks all that the program can reach. This goes to the files PREFIX0, PREFIX1 and so on: a unit is so
 * small that the assembler has room for it. PREFIXp has a byte for each unit, the number of its overlay.
 */
#include <fcntl.h>
#include <unistd.h>
#include "kld.h"
#include "irin.h"

#define MAXMOD 180		/* files with a second form */
#define MAXFILE 120
#define MAXDEF 1700		/* functions and objects with a name */
#define NAMEPAGES 10		/* of these names, in the memory */
#define MAXNONE 1600		/* objects without one */
#define NONE 8192		/* the number of the first of them */
#define MAXREF 1600
#define FULL 14000		/* bytes of a unit */

static char *files[MAXFILE];
static int nfiles, thisfile;

struct module {
	i32 at, len;
	u16 base;		/* of the objects without a name */
	u8 file, ov;
};
static struct module mod[MAXMOD];
static int nmods;

/* The flags of a function or an object */
#define DEFINED 1
#define STATIC 2
#define FUNC 4
#define NATIVE 8		/* an object without a second form uses or defines it */
#define NEEDED 16
#define VISITED 32
#define LISTED 64
#define FAR 128			/* another unit uses it */
struct def {
	u16 name;		/* in `names` */
	u16 size;
	u16 next;		/* with the same hash */
	u8 mod, flags;
	u8 unit, kind;
	u8 regs;		/* a function: the words of its arguments that are in registers */
	u8 mark;		/* of the name */
};
#define COMMON_ 1		/* in `kind`: an object without a value at the start, which other files can have too */
#define FOREIGN 2		/* its definition has no second form */
#define ADDRESS 4		/* something takes its address */
/* only in a program with overlays: */
#define CHANGES 8		/* a function: another overlay can be there when it returns to the base */
#define CALLED 16		/* a function: an overlay calls it */
/* for the functions with only one call: */
#define CALL1 32		/* there is a call, from a function of the same unit behind this one */
#define CALL2 64		/* there is another one, or the function must stay for another reason */
#define PASSED 128		/* calls() was there */
static struct def def[MAXDEF + 1];
static int ndefs;
static u8 noneflags[MAXNONE], noneunit[MAXNONE];
static int nnone;
static u16 heads[512];
static struct tmstr names;
static char nameroom[NAMEPAGES * NAMEPAGE];

/*
 * The place of each function and object in its module, with 32 bits: the second form of a file can have more than 64 KiB. Only
 * the start and the end need them, so they are in a table of libtmpmem (docs/tmpmem.md).
 */
#define PLACEFRAMES 2
#define PLACES (NAMEPAGE / (int)sizeof(i32))	/* in a page */
static struct tmpmem places;
static char placeroom[PLACEFRAMES * NAMEPAGE];
void fatal(char *s);

static i32 *placeof(int n, int changes)
{
	static i32 *page;
	static int pageno = -1, written;
	int k = n < NONE ? n : MAXDEF + 1 + n - NONE;

	if (k / PLACES != pageno || changes && !written) {
		pageno = k / PLACES;
		written = changes;
		if ((page = (i32 *)tmpmem_get(&places, (unsigned long)pageno, changes)) == 0)
			fatal("cannot use the file for the places");
	}
	return page + k % PLACES;
}

static u16 order[MAXDEF + MAXNONE];
static int norder;
static u16 refs[MAXREF];
static int nrefs;

static char *libs[30];
static u8 libov[30];
static int libfile[30];		/* 1 + its number in files[], or 0 */
static int nlibs;

int errors, xflag, Xflag, sflag, Sflag, rflag, trace, overlay, within;
u16 rtext, rdata, rbss;
struct symbol cur;

void error(int how, char *text)
{
	if (how == WARN)
		return;		/* kld says it */
	fprintf(stderr, "klto: %s%s%s\n", filename ? filename : "", filename ? ": " : "", text);
	exit(1);
}

void fatal(char *s)
{
	error(FATAL, s);
}

static void full(void)		/* no message: kld makes the program from the usual forms */
{
	exit(2);
}

static char *keep(char *s)		/* the name of a file */
{
	char *t = malloc((unsigned)strlen(s) + 1);

	if (t == 0)
		full();
	return strcpy(t, s);
}

/* ---- The table ---- */

/* The object with this name that all files see (m = -1), or that of the module if it has its own one; or 0. */
static int known(char *s, int m)
{
	int n, all = 0;

	for (n = heads[hash(s)]; n; n = def[n].next)
		if (def[n].mark == mark && strcmp(tmget(&names, def[n].name), s) == 0) {
			if (!(def[n].flags & STATIC))
				all = n;
			else if ((int)def[n].mod == m)
				return n;
		}
	return all;
}

static int newdef(char *s)
{
	int h = hash(s), n;

	if (ndefs == MAXDEF)
		full();
	n = ++ndefs;
	def[n].name = tmput(&names, s);
	def[n].mark = mark;
	def[n].next = heads[h];
	heads[h] = n;
	return n;
}

/* The assembler has only MAXNAME characters for a name, with the `_`. */
static char *cutname(char *s)
{
	static char t[MAXNAME];

	if (strlen(s) < MAXNAME)
		return s;
	memcpy(t, s, MAXNAME - 1);
	return t;
}

/* The number of a name in a module. A new name has no flags. */
static int look(char *s, int m)
{
	int n;

	if (*s == '.')
		return NONE + mod[m].base + atoi(s + 1);
	s = cutname(s);
	n = known(s, m);
	return n ? n : newdef(s);
}

/* The name of a symbol in the table: without the `_` of C, or with a blank in front of it. */
static char *ofsymbol(char *s)
{
	int k;

	if (*s == '_')
		return s + 1;
	for (k = MAXNAME - 1; k > 0; k--)
		s[k] = s[k - 1];
	s[MAXNAME] = 0;
	*s = ' ';
	return s;
}

static int flagsof(int n)
{
	return n < NONE ? def[n].flags : noneflags[n - NONE];
}

static void set(int n, int flag)
{
	if (n < NONE)
		def[n].flags |= flag;
	else
		noneflags[n - NONE] |= flag;
}

static void clear(int n, int flag)
{
	if (n < NONE)
		def[n].flags &= ~flag;
	else
		noneflags[n - NONE] &= ~flag;
}

static int moduleof(int n)
{
	int m = 0;

	if (n < NONE)
		return def[n].mod;
	for (n -= NONE; m + 1 < nmods && (int)mod[m + 1].base <= n; m++)
		;
	return m;
}

/* ---- Reading a second form ---- */

static int opened = -1;		/* the file that is the input */

static void go(int m, i32 at)
{
	if (opened != (int)mod[m].file) {
		close(0);
		opened = mod[m].file;
		if (open(files[opened], 0) != 0)
			fatal("cannot open an object again");
		newinput();
	}
	goback(mod[m].at + at);
}

/* The next item is the file of the lines of a function. */
static int isfile(i32 end)
{
	if (place() >= end)
		return 0;
	if (next() == X_FILE)
		return 1;
	ip--;
	return 0;
}

/* The size of an object, or the end of a function: then the result is the size of its lines, which -g gives */
static i32 pass(int c, i32 end)
{
	i32 n = 0;
	i32 here;

	if (c == X_FUNC) {
		while ((c = next()) != X_END) {
			here = place();
			skip(c);
			if (c == X_LINE || c == X_TYPE || c == X_PLACE)
				n += place() - here + 1;
		}
		here = place();
		while (isfile(end))
			skip(X_FILE);
		return n + place() - here;
	}
	while (place() < end) {
		c = next();
		if (c < X_BYTES || c > X_SKIP) {
			ip--;
			break;
		}
		skip(c);
		n++;
	}
	return n;
}

/* All that a module defines. */
static void addmodule(i32 at, i32 len, int ov)
{
	static char seen[80];
	struct def *d;
	char *s;
	int c, m, n;
	u16 size;
	i32 here, all;

	if (nmods == MAXMOD)
		full();
	m = nmods++;
	mod[m].at = at;
	mod[m].len = len;
	mod[m].ov = ov;
	mod[m].file = thisfile;
	mod[m].base = nnone;
	seen[0] = 0;
	onname = onasm = 0;		/* this is no use of the names */
	go(m, 0);
	while ((here = place()) < at + len) {
		c = next();
		s = name_();
		if (c == X_TYPE)
			continue;	/* kld takes the types from the first form */
		if (c == X_SEES) {
			strncpy(seen, s, sizeof seen - 1);
			continue;
		}
		if (c < X_FUNC || c > X_DATA)
			fatal("a wrong second form");
		size = c == X_COMMON || c == X_ZERO ? num() : 0;
		if (*s == '.') {
			n = mod[m].base + atoi(s + 1);
			if (n >= MAXNONE)
				full();
			if (n >= nnone)
				nnone = n + 1;
			*placeof(NONE + n, 1) = here - at;
			noneflags[n] = DEFINED;
			if (c == X_DATA)
				pass(c, at + len);
			continue;
		}
		d = 0;
		if (c == X_COMMON || strcmp(s, seen) == 0) {
			d = &def[look(s, -1)];
			/* as ld: the first function with this name is that of all other files, and this file has its own one */
			if (c == X_FUNC && d->flags & DEFINED && !(d->kind & COMMON_))
				d = 0;
		}
		if (d == 0) {
			d = &def[newdef(cutname(s))];
			d->flags = STATIC;
		}
		if (c == X_DATA)
			pass(c, at + len);
		else if (c == X_FUNC) {
			all = pass(c, at + len);
			all = place() - here - all;	/* so that the units are the same without -g */
			size = all > 0177777 ? 0177777 : (u16)all;	/* it fills a unit (FULL) anyway */
		}
		if (c == X_COMMON) {
			if (d->flags & DEFINED && !(d->kind & COMMON_) || size == 0)
				continue;
			if (d->kind & COMMON_ && d->size > size)
				size = d->size;
			d->kind |= COMMON_;
		} else {
			if (d->flags & DEFINED && !(d->kind & COMMON_)) {
				fprintf(stderr, "%s: ", tmget(&names, d->name));
				fatal("multiply defined");
			}
			d->kind &= ~COMMON_;
		}
		if (d->kind & FOREIGN) {
			/* both have it without a value at the start, or this one gives the value */
			d->kind &= ~FOREIGN;
			d->flags &= ~VISITED;
		}
		d->flags |= c == X_FUNC ? DEFINED | FUNC : DEFINED;
		d->mod = m;
		*placeof((int)(d - def), 1) = here - at;
		d->size = size;
	}
}

/* The object at this place of the file: its second form, or its symbols if it has none. */
static void object(i32 at, i32 size, int ov)
{
	i32 place_, len;
	struct def *d;
	int kind = FOREIGN;

	if (!header(at))
		return;
	place_ = irplace(at, size, &len);
	if (place_) {
		for (; place_; place_ = irnext(at, size, place_ + len, &len))
			addmodule(place_, len, ov);
		return;
	}
	/* a function in C can call a function at an address, and one for the assembler does not */
	startsymbols(at);
	while (readsymbol(0))
		if (ov || cur.type == EXT + UNDEF && strcmp(cur.name, "csv") == 0)
			kind |= CHANGES;
	startsymbols(at);
	while (readsymbol(0))
		if (cur.type & EXT) {
			d = &def[look(ofsymbol(cur.name), -1)];
			d->flags |= NATIVE;
			if (cur.type == EXT + UNDEF)
				d->flags |= NEEDED;
			/* an undefined symbol with a value is an object without a value at the start */
			if ((cur.type != EXT + UNDEF || cur.value) && !(d->flags & DEFINED)) {
				d->flags |= DEFINED | VISITED;	/* there is nothing to visit */
				d->kind |= cur.type == EXT + UNDEF ? FOREIGN | COMMON_ : kind;
			}
		}
}

/* ---- What the program reaches ---- */

static int from;		/* the module of the item */

/* A name in an item. */
static void refer(char *s, int c)
{
	int n;

	n = look(s, from);
	if ((c >= X_PLAIN || c >> 3 != X_CALL) && n < NONE)
		def[n].kind |= ADDRESS;
	if (c == X_ASM)
		set(n, NATIVE);
	if (flagsof(n) & (VISITED | LISTED))
		return;
	set(n, NEEDED);
	if (!(flagsof(n) & DEFINED))
		return;
	set(n, LISTED);
	if (nrefs == MAXREF)
		full();
	refs[nrefs++] = n;
}

/* The lines for the assembler can have names. */
static void inasm(char *s)
{
	char name[MAXNAME + 1];
	int k;

	for (; *s; s++)
		if (*s == '_') {
			for (k = 0; s++, *s == '_' || *s == '.' || *s >= 'a' && *s <= 'z' || *s >= 'A' && *s <= 'Z' || *s >= '0' && *s <= '9'; )
				if (k < MAXNAME)
					name[k++] = *s;
			name[k] = 0;
			if (k)
				refer(name, X_ASM);
			if (*s == 0)
				break;
		}
}

static int floats;		/* a function calculates with floating point */
static int indirect;		/* it calls a function at an address, or it has a line for the assembler */

/* Calls the functions for all names in a function or an object. */
static void names_(int n, void (*f)(), void (*g)())
{
	int c;
	i32 end;

	onname = onasm = 0;
	from = moduleof(n);
	go(from, *placeof(n, 0));
	c = next();
	name_();
	onname = f;
	onasm = g;
	if (c == X_FUNC)
		while ((c = next()) != X_END) {
			floats |= c < X_PLAIN && (XTYPES[c & 7] == 'd' || XTYPES[c & 7] == 'f');
			indirect |= c < X_PLAIN && c >> 3 == X_CALLI || c == X_ASM;
			skip(c);
		}
	else if (c == X_DATA) {
		end = mod[from].at + mod[from].len;
		pass(c, end);
	}
}

static void visit(int n)
{
	int start = nrefs, k;

	if (flagsof(n) & VISITED)
		return;
	set(n, VISITED);
	names_(n, refer, inasm);
	for (k = start; k < nrefs; k++)
		clear((int)refs[k], LISTED);
	for (k = start; k < nrefs; k++)
		visit((int)refs[k]);
	nrefs = start;
	order[norder++] = n;
}

static void visitall(void)
{
	int n;

	for (n = 1; n <= ndefs; n++)
		if ((def[n].flags & (NEEDED | DEFINED | VISITED | NATIVE)) == (NEEDED | DEFINED | NATIVE))
			visit(n);
}

/* The number of a symbol that the program needs and nothing has yet, or 0. */
static int missing(char *symbol)
{
	int n = known(cutname(ofsymbol(symbol)), -1);

	return n && (def[n].flags & (NEEDED | DEFINED)) == NEEDED ? n : 0;
}

static int printing;

/* The member of a library at this place, which has the symbol n, and what it needs. */
static void addmember(i32 at, int l, int n)
{
	int k, before = nmods;

	if (!member(at))
		fatal("a wrong library");
	if (libfile[l] == 0) {
		if (nfiles == MAXFILE)
			full();
		files[nfiles++] = keep(filename);
		libfile[l] = nfiles;
	}
	thisfile = libfile[l] - 1;
	object(at + inside, membersize, (int)libov[l]);
	if (!(def[n].flags & DEFINED)) {
		/* only a use in the second form, for example `extern int x[]`: this is the work of the usual link */
		def[n].flags |= DEFINED | VISITED;
		def[n].kind |= FOREIGN;
		if (nmods > before && n == known(" fltused", -1))
			printing = PRINTING;
		/* or a line for the assembler in one of its functions defines it */
		if (def[n].flags & NATIVE)
			for (k = 1; k <= ndefs; k++)
				if (def[k].flags & FUNC && (int)def[k].mod >= before && !(def[k].flags & STATIC))
					def[k].flags |= NEEDED | NATIVE;
	}
	for (k = 1; k <= ndefs; k++)
		if ((def[k].flags & (NEEDED | DEFINED | VISITED)) == (NEEDED | DEFINED))
			visit(k);
}

/* Members of a library that define what the program needs. The result is 1 if there was one. */
static int search(int l)
{
	char name[MAXNAME + 2];
	i32 at = 0;
	int k, some = 0;

	/* printf() can only write floating point if a program needs this symbol. k3 makes it a part of each unit with floating point */
	if (floats)
		def[look(" fltused", -1)].flags |= NEEDED;
	if (openfile(libs[l], 0) != 1)
		return 0;
	if (contents() != 1) {		/* no table, or an old one */
		for (at = 8; member(at); at += nextmember()) {
			if (!header(at + inside))
				continue;
			startsymbols(at + inside);
			for (k = 0; !k && readsymbol(0); )
				k = cur.type & EXT && cur.type != EXT + UNDEF ? missing(cur.name) : 0;
			if (k) {
				addmember(at, l, k);
				some = 1;
			}
		}
		closefile();
		return some;
	}
	startcontents();
	while (nextentry(name, at)) {
		k = missing(name);
		if (k) {
			addmember(at = entryplace, l, k);
			some = 1;
		}
	}
	closefile();
	return some;
}

/* ---- The units ---- */

static u16 bytes_[MAXUNIT];
static u8 unitov[MAXUNIT];
static int nunits;

static void units(void)
{
	int k, n, u, ov;
	struct def *d;
	i32 all;

	for (k = 0; k < norder; k++) {
		n = order[k];
		d = n < NONE ? &def[n] : (struct def *)0;
		ov = mod[moduleof(n)].ov;
		for (u = nunits - 1; u >= 0; u--)
			if ((int)unitov[u] == ov)
				break;
		if (u < 0 || bytes_[u] > FULL) {
			if (nunits == MAXUNIT)
				full();
			u = nunits++;
			unitov[u] = ov;
		}
		if (d) {
			all = (i32)bytes_[u] + (d->flags & FUNC ? d->size : 20);
			d->unit = u;
		} else {
			all = (i32)bytes_[u] + 20;
			noneunit[n - NONE] = u;
		}
		bytes_[u] = all > 0177777 ? 0177777 : (u16)all;	/* a unit is full (FULL) before its 16 bits are */
	}
}

static int unit;		/* of the item */

static int unitof(int n)
{
	return n < NONE ? def[n].unit : noneunit[n - NONE];
}

static void across(char *s, int c)
{
	int n = look(s, from);

	(void)c;
	if (flagsof(n) & VISITED && unitof(n) != unit)
		set(n, FAR);
}

/* ---- Arguments in registers ---- */

/*
 * A function gets the first two words of its arguments in r0 and r1 if all of its calls are known and have these words as
 * numbers, and if the function only reads and writes them. Its name in the units then starts with the byte 1 or 2.
 */
#define LARGE 250		/* the code generator can have to divide a function with more instructions. Its arguments stay */

static void atmost(int n, int k)
{
	if (n < NONE && (int)def[n].regs > k)
		def[n].regs = k;
}

/* An address in the item: an argument with the type t, or 0 for all other uses. */
static void argument(int n, int t)
{
	int c = *ip++, o;

	if ((c & 3) == X_G)
		name_();
	else {
		o = c < 0360 ? c >> 4 : num();
		if ((c & 3) == X_P) {
			if (t != 'w' && t != 'b' && t != 'u' || o & 1 || o < 0)
				atmost(n, o < 2 ? 0 : 1);
		}
	}
	if (c & X_OFFSET)
		num();
	if (c & X_INDEX)
		num();
}

/* The calls in a function, and its own arguments. */
static void calls(int n)
{
	int c, t, words = 0, count = 0, k;
	char *s;

	from = def[n].mod;
	go(from, *placeof(n, 0));
	next();
	name_();
	while ((c = next()) != X_END) {
		if (c != X_LINE && c != X_TYPE && c != X_PLACE)
			count++;	/* -g does not change the code */
		t = c < X_PLAIN ? XTYPES[c & 7] : 0;
		switch (c < X_PLAIN ? c >> 3 : c) {
		case X_PUSH:
			num();
			/* the first word is that of the last item. The code generator looks for the call only in the same block */
			words = t != 'w' ? 0 : words ? 2 : 1;
			break;
		case X_CALL:
			num();
			s = name_();
			k = num() / 2;
			atmost(t = look(s, from), words < k ? words : k);
			if (t < NONE)
				def[t].kind |= def[t].kind & CALL1 || !(def[t].kind & PASSED) || unitof(t) != unitof(n) ? CALL2 : CALL1;
			words = 0;
			break;
		case X_CALLI:
			skip(c);
			words = 0;
			break;
		case X_PUSHM:
			argument(n, 0);
			num();
			words = 0;
			break;
		case X_LOAD:
			num();
			argument(n, t);
			break;
		case X_STORE:
			argument(n, t);
			num();
			break;
		case X_LOADV: case X_LA:
			num();
			argument(n, 0);
			break;
		case X_COPY:
			argument(n, 0);
			/* and as the others */
		case X_STOREV: case X_CLEAR: case X_RETM:
			argument(n, 0);
			num();
			break;
		case X_ASM:
			atmost(n, 0);
			skip(c);
			break;
		case X_LABEL: case X_BR: case X_JP: case X_SW:
			words = 0;
			/* and as the others */
		default:
			skip(c);
		}
	}
	if (count > LARGE)
		atmost(n, 0);
	def[n].kind |= PASSED;
}

/* ---- Overlays ---- */

static int caller, changed;

static void overlaycall(char *s, int c)
{
	int n = look(s, from);

	if (n >= NONE || c >= X_PLAIN || c >> 3 != X_CALL)
		return;
	if (mod[from].ov)
		def[n].kind |= CALLED;
	indirect |= def[n].kind & CHANGES;
}

/*
 * `cret` maps the overlay of the caller again, but only if it returns to an overlay. So a function of the base cannot be without
 * `csv` and `cret` if an overlay calls it and the calls in it can change the overlay.
 */
static void overlays(void)
{
	int k;
	struct def *d;

	for (k = 1; k <= ndefs; k++)
		if (def[k].flags & FUNC && mod[def[k].mod].ov)
			def[k].kind |= CHANGES;
	do {
		changed = 0;
		for (k = 0; k < norder; k++) {
			if ((caller = order[k]) >= NONE || !((d = &def[caller])->flags & FUNC))
				continue;
			indirect = 0;
			names_(caller, overlaycall, (void (*)())0);
			if (indirect && !(d->kind & CHANGES)) {
				d->kind |= CHANGES;
				changed = 1;
			}
		}
	} while (changed);
}

/*
 * It needs the frame of `csv`, and its arguments on the stack. A function of an overlay whose address is in use is one of them:
 * the linker gives the address of its thunk, as in the usual link. If it is static, the source takes care of the overlay.
 */
static int usual(int n)
{
	struct def *d = &def[n];

	if (d->flags & NATIVE || !(d->flags & FUNC))
		return d->flags & NATIVE;
	if (mod[d->mod].ov)
		return d->flags & FAR || d->kind & ADDRESS && !(d->flags & STATIC);
	return d->kind & CHANGES && d->kind & (CALLED | ADDRESS);
}

/* All of this after the units: then FAR shows which functions of an overlay need their usual form. */
static void registers(void)
{
	int k, n;
	struct def *d;

	onname = onasm = 0;
	for (k = 0; k < norder; k++)
		if ((n = order[k]) < NONE) {
			d = &def[n];
			d->regs = d->flags & FUNC && !(d->kind & ADDRESS) && !usual(n) ? 2 : 0;
		}
	for (k = 0; k < norder; k++)
		if ((n = order[k]) < NONE && def[n].flags & FUNC)
			calls(n);
}

static int once(int n)
{
	return n < NONE && (def[n].kind & (CALL1 | CALL2 | ADDRESS)) == CALL1 && !usual(n);
}

/* The name in the output: other objects can have the same one. */
static char *newname(int n)
{
	static char s[MAXNAME + 10];
	char *t = s;
	int k, same = 0;

	if (n >= NONE) {
		sprintf(s, ".%d", n - NONE);
		return s;
	}
	if ((k = def[n].regs | once(n) << 2) != 0)
		*t++ = k;
	strcpy(t, tmget(&names, def[n].name));
	if (!(def[n].flags & STATIC) || def[n].flags & NATIVE)
		return s;
	for (k = heads[hash(t)]; k; k = def[k].next)
		same += def[k].mark == def[n].mark && strcmp(tmget(&names, def[k].name), t) == 0;
	if (same == 1 && !(def[n].flags & FAR) && !usual(n))
		return s;
	t[MAXNAME - 7] = 0;
	sprintf(t + strlen(t), ".%d", n);
	return s;
}

static u8 *copied;		/* up to here the item is in the output */

static void copyup(u8 *end)
{
	for (; copied < end; copied++)
		putop(*copied);
}

static void rename_(char *s, int c)
{
	(void)c;
	copyup((u8 *)s);
	putname(newname(look(s, from)));
	copied = ip;
}

static void copyitem(int c)
{
	copied = ip - 1;
	skip(c);
	copyup(ip);
}

static void writeone(int n)
{
	int c, flags = flagsof(n);
	struct def *d = n < NONE ? &def[n] : (struct def *)0;
	i32 end;
	char *s;

	from = moduleof(n);
	go(from, *placeof(n, 0));
	end = mod[from].at + mod[from].len;
	c = next();
	name_();
	if (d && d->kind & COMMON_) {
		/* another file without a second form can have it too */
		putop(X_COMMON);
		putname(tmget(&names, d->name));
		putnum((int)d->size);
		return;
	}
	s = newname(n);
	if (d ? usual(n) : flags & NATIVE) {
		putop(X_SEES);
		putname(s);
	} else if (flags & FAR || !once(n) && !(mod[from].ov && flags & FUNC) && d && !(flags & STATIC)) {
		putop(X_OWN);
		putname(s);
	}
	putop(c);
	putname(s);
	if (c == X_ZERO)
		putnum(num());
	else if (c == X_FUNC) {
		do {
			c = next();
			if (c != X_TYPE && c != X_PLACE) {
				copyitem(c);
				continue;
			}
			skip(c);
			copied = ip;
		} while (c != X_END);
		while (isfile(end))
			copyitem(X_FILE);
	} else
		while (place() < end && (c = next()) >= X_BYTES && c <= X_SKIP)
			copyitem(c);
}

/* The files of the link, with the flags of the symbols that its options need. The result is the number of overlays. */
static int arguments(int argc, char **argv)
{
	char *s;
	int i, k, n, ov = 0, last = 0, lib;

	for (i = 0; i < argc; i++)
		if (argv[i][0] == '-' && argv[i][1] == 'L')
			adddir(argv[i] + 2);
	defaultdirs();
	for (i = 0; i < argc; i++) {
		s = argv[i];
		lib = 0;
		if (*s == '-') {
			while (*++s && *s != 'L') {
				if (*s == 'l') {
					*--s = '-';
					lib = 1;
					break;
				}
				if (*s == 'Z')
					ov = ++last;
				else if (*s == 'Y')
					ov = 0;
				else if (HASTEXT(*s) && ++i < argc && (*s == 'u' || *s == 'e')) {
					strncpy(cur.name, argv[i], MAXNAME);
					n = look(ofsymbol(cur.name), -1);
					def[n].flags |= NEEDED | NATIVE;
				}
			}
			if (!lib)
				continue;
		}
		/* some libraries of 2.11BSD are only an object with the name of a library */
		k = openfile(s, 0);
		if (k < 0)
			continue;	/* kld gives the message */
		if (k == 0) {
			if (nfiles == MAXFILE)
				full();
			thisfile = nfiles;
			files[nfiles++] = lib ? keep(filename) : s;
			object((i32)0, membersize, ov);
		} else {
			if (nlibs == 30)
				full();
			libov[nlibs] = ov;
			libs[nlibs++] = s;
		}
		closefile();
	}
	return last;
}

/* A file for each unit, and the last one with one byte for each of them. */
static void writefiles(char *prefix)
{
	static char buffer[512], name[40];
	int k;

	if (strlen(prefix) > sizeof name - 4)	/* the number of a unit (MAXUNIT) and the 0 behind */
		fatal("the name of the files is too long");
	for (unit = 0; unit <= nunits; unit++) {
		sprintf(name, unit < nunits ? "%s%d" : "%sp", prefix, unit);
		xout = fopen(name, "w");
		if (xout == 0)
			fatal("cannot write the files");
		setvbuf(xout, buffer, _IOFBF, sizeof buffer);
		if (unit < nunits) {
			for (k = 0; k < norder; k++)
				if (unitof((int)order[k]) == unit)
					writeone((int)order[k]);
		} else
			for (k = 0; k < nunits; k++)
				putop((int)unitov[k] | printing);
		if (fflush(xout) != 0 || ferror(xout))
			fatal("cannot write the files");
		fclose(xout);
	}
}

int main(int argc, char **argv)
{
	int i, k, n, withov;

	filename = 0;
	tmstr_init(&names, nameroom, NAMEPAGE, NAMEPAGES);
	tmpmem_init(&places, placeroom, NAMEPAGE, PLACEFRAMES);
	withov = arguments(argc - 2, argv + 2);
	/* first all files, and then once more from the start, so that each function comes behind those that it calls */
	do {
		visitall();
		for (k = i = 0; i < nlibs; i++)
			k |= search(i);
	} while (k);
	for (n = 1; n <= ndefs; n++)
		if (!(def[n].kind & FOREIGN))
			def[n].flags &= ~VISITED;
	for (n = 0; n < nnone; n++)
		noneflags[n] &= ~VISITED;
	norder = 0;
	visitall();
	units();
	for (k = 0; k < norder; k++) {
		unit = unitof((int)order[k]);
		names_((int)order[k], across, (void (*)())0);
	}
	if (withov)
		overlays();
	registers();
	onname = rename_;
	onasm = 0;
	writefiles(argv[1]);
	return 0;
}
