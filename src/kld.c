/*
 * kld: the linker. It has the options of ld of 2.11BSD, and with the same objects it writes the same program.
 *
 * The first pass reads the symbols of all files, and decides which members of the libraries are necessary. Then the size and the
 * place of each part is known. The second pass (ldout.c) writes the text and the data.
 */
#include <unistd.h>
#include <sys/types.h>
#include <sys/stat.h>
#include "kld.h"

struct sym sym[DENSE];
static struct tmpmem *later;		/* the later symbols, with its frames, from the first of them */
#define PER (NAMEPAGE / (int)sizeof(struct sym))	/* in a page of `later` */
int nsym, last;
struct symbol cur;
#define NAMEPAGES 12			/* in the memory */
static struct tmstr names;
static char nameroom[NAMEPAGES * NAMEPAGE];
static u16 heads[512];			/* 1 + the number of the last symbol with this hash */

static i32 members[MAXMEMBER];		/* the places of the members, and -1 behind those of each library */
static int nmembers, nextone;

int xflag, Xflag, sflag, Sflag, rflag, trace;
static int dflag, nflag, iflag, Oflag, quiet, map;
int rgiven;
static int forms = 1;			/* all objects have a second form (docs/linker.md) */
int errors;
static int leaves = 4;			/* the exit code of a fatal error */
char *output = "l.out";
static int entry = -1;

static u16 tsize, dsize, bsize;		/* the sizes until now */
u16 rtext, rdata, rbss;
static u16 locals;			/* symbols that only one file has, with the names of the files */
static u16 empties;			/* objects without anything: they have a name too */

int overlay, within;
static int noverlays;
static u16 baseline;			/* pass 1: the size of the text outside of the overlays; pass 2: its address */
static u16 ovhead[MAXOV + 1];		/* the largest one, and the size of each one */

/* ---- Errors ---- */

static void leave(void)
{
	int mask;

	ltoclean();
	unlink("l.out");
	if (leaves == 0) {
		mask = umask(0);
		chmod(output, 0777 & ~mask);
	}
	exit(leaves);
}

void error(int how, char *text)
{
	if (errors == 0)
		printf("ld:");
	if (filename) {
		printf("%s", filename);
		if (how != WARN && membername[0])
			printf("(%s)", membername);
		printf(": ");
	}
	printf("%s\n", text);
	if (how == WARN)
		return;
	errors = 2;
	if (how == FATAL)
		leave();
}

static u16 add(u16 a, u16 b, char *text)
{
	if ((u16)(a + b) < a) {
		smaller();
		printf("%s", text);
		error(FATAL, " overflow");
	}
	return a + b;
}

/* ---- Symbols ---- */

struct sym *latersym(int n, int changes)
{
	char *p;

	n -= DENSE;
	if (later == 0) {
		if ((later = (struct tmpmem *)malloc(sizeof(struct tmpmem) + SYMFRAMES * NAMEPAGE)) == 0)
			error(FATAL, "no memory");
		tmpmem_init(later, (char *)(later + 1), NAMEPAGE, SYMFRAMES);
	}
	if ((p = tmpmem_get(later, (unsigned long)(n / PER), changes)) == 0)
		error(FATAL, "cannot use the file for a large table");
	return (struct sym *)p + n % PER;
}

int find(char *name)
{
	struct sym *y;
	int n;

	for (n = heads[hash(name)]; n; n = y->next) {
		y = symof(n - 1, 0);
		if (y->mark == mark && strcmp(tmget(&names, y->name), name) == 0)
			return n - 1;
	}
	return -1;
}

int enter(void)
{
	struct sym *y;
	int h;

	last = find(cur.name);
	if (last >= 0)
		return 0;
	if (nsym == MAXSYM)
		error(FATAL, "symbol table overflow");
	last = nsym++;
	y = symof(last, 1);
	y->name = tmput(&names, cur.name);
	y->type = cur.type;
	y->value = cur.value;
	/* also 0: forget() leaves the overlay of a member of before in this place, and ld keeps it there */
	y->ov = y->type == EXT + TXT ? overlay : 0;
	h = hash(cur.name);
	y->mark = mark;
	y->next = heads[h];
	heads[h] = nsym;
	return 1;
}

void forget(int n)
{
	struct sym *y;

	if (nsym <= n)
		return;
	while (nsym > n) {
		nsym--;
		y = symof(nsym, 0);
		heads[hash(tmget(&names, y->name))] = y->next;
	}
	tmstr_back(&names, symof(n, 0)->name);
}

static int undefined(char *name)	/* the program needs this symbol */
{
	strncpy(cur.name, name, MAXNAME);
	cur.name[MAXNAME] = 0;
	cur.type = EXT + UNDEF;
	cur.value = 0;
	enter();
	return last;
}

/* ---- The first pass ---- */

static char *slim;		/* the first object in the program without code (kb11cc -slim) */

/* The symbols of an object. The member of a library is only used (result 1) if it defines what the program needs. */
static int scan(int library, i32 at)
{
	struct sym *y;
	int start = nsym, defines = 0, lean = 0;
	u16 n = 1;

	if (!header(at)) {
		empties += !library;
		return 0;
	}
	rtext = tsize;
	rdata = dsize - head.text;
	rbss = bsize - head.text - head.data;
	startsymbols(at);
	while (readsymbol(0)) {
		if (Sflag && ((cur.type & TYPE) == ABS || (cur.type & TYPE) > BSS))
			continue;
		if (!(cur.type & EXT)) {
			n += !Xflag || cur.name[0] != 'L';
			continue;
		}
		if (cur.type == EXT + UNDEF && strcmp(cur.name, SLIM) == 0)
			lean = 1;
		if (enter())
			continue;
		y = symof(last, 1);
		if (y->type != EXT + UNDEF)
			continue;
		if (cur.type == EXT + UNDEF) {
			if (cur.value > y->value)	/* the size of a common object */
				y->value = cur.value;
			continue;
		}
		if (y->value && cur.type == EXT + TXT)
			continue;
		defines++;
		y->type = cur.type;
		y->value = cur.value;
		y->ov = cur.type == EXT + TXT ? overlay : 0;
	}
	if (library && !defines) {
		forget(start);
		return 0;
	}
	if (lean && slim == 0) {
		slim = malloc((unsigned)(strlen(filename) + strlen(membername) + 3));
		if (slim == 0)
			error(FATAL, "no memory");
		sprintf(slim, library ? "%s(%s)" : "%s", filename, membername);
	}
	tsize = add(tsize, head.text, "text");
	dsize = add(dsize, head.data, "data");
	bsize = add(bsize, head.bss, "bss");
	locals += n;
	return 1;
}

static int scanmember(i32 at)
{
	if (!member(at))
		return 0;
	if (scan(1, at + inside)) {
		if (nmembers >= MAXMEMBER - 1)
			error(FATAL, "too many files from libraries");
		members[nmembers++] = at;
		if (map)
			printf("\t%s\n", membername);
	}
	return 1;
}

/* One time through the table of contents. The result is 1 if the program got a member, because this one can need others. */
static int scantable(void)
{
	char name[MAXNAME + 1];
	i32 place = 0;
	int k, before = nmembers;

	startcontents();
	while (nextentry(name, place)) {
		k = find(name);
		if (k >= 0 && symof(k, 0)->type == EXT + UNDEF)
			scanmember(place = entryplace);
	}
	return nmembers != before;
}

static void first(char *name, int fatal)
{
	i32 at, len;
	int k = openfile(name, fatal);

	if (map)
		printf("%s\n", filename);
	if (k < 0)
		return;
	if (k == 0) {
		scan(0, (i32)0);
		forms &= irplace((i32)0, membersize, &len) != 0;
	} else {
		forms = 0;
		k = contents();
		if (k == 1)
			while (scantable())
				;
		else {
			error(WARN, k ? "warning: table of contents for archive is out of date; rerun ranlib(1)" :
			    "warning: archive has no table of contents; add one using ranlib(1)");
			at = 8;
			if (k)
				at += nextmember();
			while (scanmember(at))
				at += nextmember();
		}
		members[nmembers++] = -1;
	}
	closefile();
}

/* ---- Between the passes ---- */

static i32 page(i32 n)			/* the next multiple of 8 KiB */
{
	return n + 8191 & ~(i32)8191;
}

/* A symbol of the linker, if the program uses it. */
static void own(int n, u16 value, int type)
{
	struct sym *y;

	if (n < 0)
		return;
	y = symof(n, 1);
	if (y->type != EXT + UNDEF || y->value) {
		printf("%s: ", tmget(&names, y->name));
		error(WRONG, "attempt to redefine loader-defined symbol");
		return;
	}
	y->type = type;
	y->value = value;
}

/* The addresses of all symbols, and the places of all parts of the output. */
static void addresses(struct header *h)
{
	int etext = find("_etext"), edata = find("_edata"), end = find("_end"), n, k, unknown = 0;
	struct sym *y;
	u16 common = 0, endtext, acommon;
	i32 at;

	/* a program without all of its functions keeps its relocation, so that it can be completed later */
	if (!rflag && !noverlays)
		for (n = 0; n < nsym; n++)
			if ((y = symof(n, 0))->type == EXT + UNDEF && y->value == 0 && n != etext && n != edata && n != end) {
				rflag = 1;
				dflag = 0;
				break;
			}
	if (rflag)
		nflag = sflag = iflag = Oflag = 0;
	if (dflag || !rflag) {
		own(etext, tsize, EXT + TXT);
		own(edata, dsize, EXT + DAT);
		own(end, bsize, EXT + BSS);
		for (n = 0; n < nsym; n++)
			if ((y = symof(n, 1))->type == EXT + UNDEF && y->value) {
				k = y->value + 1 & ~1;
				y->value = common;
				y->type = EXT + COMMON;
				common = add(common, (u16)k, "bss");
			}
	}
	/* the address of a function in an overlay is that of its thunk in the base */
	if (noverlays)
		for (n = 0; n < nsym; n++)
			if ((y = symof(n, 1))->ov && y->type == EXT + TXT) {
				y->place = y->value;
				y->value = tsize;
				tsize = add(tsize, (u16)8, "text");
			}
	if (nflag || iflag)
		tsize = add(tsize, (u16)63, "text") & ~63;
	endtext = tsize;
	if (noverlays) {
		baseline = (u16)page((i32)tsize);
		for (n = 0; n < nsym; n++)
			if ((y = symof(n, 1))->ov && y->type == EXT + TXT)
				y->place += baseline;
		for (k = 1; k <= MAXOV; k++) {
			ovhead[k] = ovhead[k] + 63 & ~63;
			if (ovhead[k] > ovhead[0])
				ovhead[0] = ovhead[k];
		}
		endtext = (u16)page((i32)(u16)(baseline + ovhead[0]));
	}
	adata = nflag ? (u16)page((i32)endtext) : endtext;
	if (iflag)
		adata = 0;
	acommon = adata + dsize;
	abss = acommon + common;
	for (n = 0; n < nsym; n++)
		switch ((y = symof(n, 1))->type) {
		case EXT + UNDEF:
			if (!rgiven)
				errors |= 1;
			if ((!rgiven || dflag) && y->value == 0 && n != etext && n != edata && n != end && !quiet) {
				if (!unknown++)
					printf("Undefined:\n");
				printf("%s\n", tmget(&names, y->name));
			}
			break;
		case EXT + DAT:
			y->value += adata;
			break;
		case EXT + BSS:
			y->value += abss;
			break;
		case EXT + COMMON:
			y->type = EXT + BSS;
			y->value += acommon;
		}
	bsize = add(bsize, common, "bss");
	if (sflag || xflag)
		locals = empties = 0;
	localbase = locals;

	h->magic = Oflag ? OVERLAY : iflag ? SEPARATE : nflag ? PURE : NORMAL;
	if (noverlays) {
		if (h->magic == NORMAL)
			error(FATAL, "-n or -i must be used with overlays");
		h->magic |= WITHOV;
	}
	h->text = tsize;
	h->data = dsize;
	h->bss = bsize;
	h->entry = 0;
	h->unused = 0;
	h->flag = !rflag;
	if (entry >= 0) {
		y = symof(entry, 0);
		if (y->type != EXT + TXT)
			error(WRONG, "entry point not in text");
		else if (y->ov)
			error(WRONG, "entry point in overlay");
		else
			h->entry = y->value | 1;
	}

	at = noverlays ? 48 : 16;
	outplace(OTEXT, at);
	at += tsize;
	outplace(OOVERLAY, at);
	for (k = 1; k <= MAXOV; k++)
		at += ovhead[k];
	outplace(ODATA, at);
	at += dsize;
	if (rflag) {
		outplace(OTREL, at);
		outplace(ODREL, at + tsize);
		at += (i32)tsize + dsize;
	}
	if (!sflag) {
		outplace(OSYMS, at);
		outplace(ONAMES, at + 8 * ((i32)locals + empties + nsym) + 4);
	}
}

/* ---- The second pass ---- */

static void nameof(char *s)		/* the name of a file is a symbol too */
{
	char name[MAXNAME + 1];

	if (sflag || xflag)
		return;
	strncpy(name, s, MAXNAME);
	name[MAXNAME] = 0;
	/* ld leaves the number of the last symbol here: nobody reads it, but the program is the same */
	outsymbol(name, FILENAME, (int)cur.ov, atext);
}

static void tables(i32 at)
{
	if (rgiven)
		copyparts(at, forms);
	else
		copytypes(at);
}

/* The pass 2, or 3: what the files have behind their names goes behind the output. */
static void second(char *name, int pass)
{
	i32 at;
	int k = openfile(name, 2);

	if (k < 0)
		return;
	if (k == 0) {
		if (pass == 3)
			tables((i32)0);
		else {
			nameof(objectname(name));
			load((i32)0);
		}
	} else
		while ((at = members[nextone++]) != -1) {
			member(at);
			if (pass == 3)
				tables(at + inside);
			else {
				nameof(membername);
				load(at + inside);
			}
		}
	closefile();
}

static void endoverlay(void)
{
	while (atext & 63) {
		outword(&out[OOVERLAY], (u16)0);
		atext += 2;
	}
}

/* The end of the text: a function in an overlay gets a thunk, which calls the function of the kernel or of crt0 for overlays. */
static void thunks(void)
{
	static char handler[] = "ovhndlr1";
	u16 address[MAXOV + 1];
	struct sym *y;
	int n, k;

	filename = 0;
	for (k = 1; k <= noverlays; k++) {
		handler[7] = "0123456789abcdef"[k];
		n = find(handler);
		if (n < 0) {
			printf("%s: ", handler);
			error(FATAL, "undefined");
		}
		address[k] = symof(n, 0)->value;
	}
	if (noverlays)
		for (n = 0; n < nsym; n++)
			if ((y = symof(n, 0))->ov && y->type == EXT + TXT) {
				outword(&out[OTEXT], (u16)012701);	/* mov $~name+4,r1: behind the call of csv */
				outword(&out[OTEXT], (u16)(y->place + 4));
				outword(&out[OTEXT], (u16)004537);	/* jsr r5,ovhndlr */
				outword(&out[OTEXT], address[y->ov]);
				atext += 8;
			}
	if (nflag || iflag)
		for (; atext & 63; atext += 2)
			outword(&out[OTEXT], (u16)0);
}

/* ---- The options ---- */

static char *argument(char *s, int option)
{
	if (s == 0) {
		printf(option == 'o' ? "ld:-o where?\n" : option == 'D' ? "ld:-D: arg missing\n" : "ld:-u or -c: arg missing\n");
		leave();
	}
	return s;
}

static void newoverlay(void)
{
	if (++noverlays > MAXOV)
		error(FATAL, "too many overlays, max is 15");
	overlay++;
	within = 1;
}

/* All arguments, for one of the passes. */
static void arguments(char **p, int pass)
{
	char *s, *name;
	int n;

	while ((s = *p++) != 0) {
		filename = 0;
		membername[0] = 0;
		if (trace && pass < 3)
			printf("%s:\n", s);
		if (*s != '-') {
			if (pass == 1)
				first(s, 1);
			else
				second(s, pass);
			continue;
		}
		while (*++s) {
			switch (*s) {
			case 'L':
				goto next;
			case 'l':
				name = malloc((unsigned)strlen(s) + 2);
				if (name == 0)
					error(FATAL, "no memory");
				sprintf(name, "-%s", s);
				if (pass == 1)
					first(name, 0);
				else
					second(name, pass);
				free(name);
				goto next;
			case 'o':
				output = argument(*p++, *s);
				continue;
			case 'u': case 'e':
				n = undefined(argument(*p++, *s));
				if (*s == 'e')
					entry = n;
				continue;
			case 'D':
				n = atoi(argument(*p++, *s));
				if (pass == 1) {
					if (dsize > (u16)n)
						error(FATAL, "-D: too small");
					dsize = n;
				} else
					for (; adata < (u16)n; adata += 2) {
						outword(&out[ODATA], (u16)0);
						if (rflag)
							outword(&out[ODREL], (u16)0);
					}
				continue;
			case 'Y':
				if (pass == 3)
					continue;
				if (!within)
					error(FATAL, "-Y: Not in overlay");
				if (pass == 1) {
					ovhead[overlay] = tsize;
					tsize = baseline;
				} else {
					endoverlay();
					atext = baseline;
				}
				overlay = within = 0;
				continue;
			case 'Z':
				if (pass == 3)
					continue;
				if (pass == 1) {
					if (within)
						ovhead[overlay] = tsize;
					else {
						baseline = tsize;
						if (noverlays == 0)
							cur.ov = 0, undefined("ovhndlr1");
					}
					tsize = 0;
					newoverlay();
				} else {
					static u16 start;

					if (within)
						endoverlay();
					else {
						start = baseline;
						baseline = atext;
					}
					atext = start;
					within = 1;
					overlay++;
				}
				continue;
			}
			if (pass == 1)
				switch (*s) {
				case 'x': xflag = 1; break;
				case 'X': Xflag = 1; break;
				case 'S': Sflag = 1; break;
				case 'r': rflag = rgiven = 1; break;
				case 's': sflag = xflag = 1; break;
				case 'n': nflag = 1; break;
				case 'd': dflag = 1; break;
				case 'i': case 'z': iflag = 1; break;
				case 't': trace = 1; break;
				case 'q': quiet = 1; break;
				case 'O': Oflag = 1; break;
				case 'M': map = 1; break;
				case 'v': case 'g': break;
				default:
					printf("ld:bad flag %c\n", *s);
					leave();
				}
		}
next:		;
	}
}

int main(int argc, char **argv)
{
	static struct header h;
	struct sym *y;
	int k;
	i32 all;
	char **files = argv;	/* -lto links others */

	if (argc == 1)
		return 4;
	tmstr_init(&names, nameroom, NAMEPAGE, NAMEPAGES);
	for (k = 1; k < argc; k++)
		if (argv[k][0] == '-' && argv[k][1] == 'L') {
			if (argv[k][2] == 0)
				error(FATAL, "-L: pathname missing");
			adddir(argv[k] + 2);
		}
	defaultdirs();
	argv = lto(argc, argv);
	arguments(argv + 1, 1);
	membername[0] = 0;
	filename = slim;
	if (slim && !(rgiven && forms))		/* -r can put such objects together */
		error(FATAL, rgiven ? "no code: -r needs the output of -lto or -slim in all objects" : "no code: this object is only for -lto");
	filename = 0;
	if (noverlays)
		rflag = 0;
	addresses(&h);
	outstart(output);
	arguments(argv + 1, 2);
	thunks();
	filename = 0;
	if (!sflag)
		for (k = 0; k < nsym; k++) {
			y = symof(k, 0);
			outsymbol(tmget(&names, y->name), (int)y->type, (int)y->ov, y->value);
		}
	outend(&h, noverlays ? ovhead : (u16 *)0);
	if (rgiven ? !sflag : hastypes) {
		nextone = 0;
		arguments(files + 1, 3);
	}
	endlines(&h, noverlays ? ovhead : (u16 *)0);
	if (strcmp(output, "l.out") == 0) {
		if (rename("l.out", "a.out") < 0)
			error(FATAL, "cannot move l.out to a.out");
		output = "a.out";
	}
	all = (i32)dsize + bsize;
	if (!rflag && (nflag ? page((i32)tsize) + page((i32)ovhead[0]) + all > 57344 :
	    iflag ? page((i32)tsize) + page((i32)ovhead[0]) > 65536 || all > 57344 : tsize + all > 57344)) {
		smaller();
		fprintf(stderr, "ld: too big for type %o\n", h.magic);
		errors = 2;
	}
	leaves = errors;
	leave();
	return 0;
}
