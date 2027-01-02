/* The linker: the tables and what its parts share. */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "port.h"
#include "tmpmem.h"

#define MAXSYM 32000		/* symbols that more than one file can see. The 64 KiB of names hold fewer */
#define DENSE 2048		/* of them in the memory. The later ones are in a table of libtmpmem */
#define MAXNAME 32		/* longer names are cut, as as and ld do */
#define MAXMEMBER 450		/* files that come from libraries */
#define MAXOV 15
#define BUFFER 1024

/* ---- The files ---- */

/* The header of an object or a program. The PDP-11 has the low byte of a word first, and the high word of a long. */
struct header {
	u16 magic, text, data, bss, syms, entry, unused, flag;
};

#define NORMAL 0407
#define PURE 0410
#define SEPARATE 0411
#define OVERLAY 0405
#define WITHOV 020		/* PURE or SEPARATE with overlays */

/* A place in the current input file, with its own buffer. */
struct in {
	i32 at;			/* the place of the byte behind the buffer; -1: the buffer has nothing */
	u8 *p;
	int left;		/* bytes in the buffer */
	u8 *buf;
};
extern struct in in[4];
#define TABLE 0			/* pass 1: the table of contents of a library, and its names */
#define TABNAMES 1
#define TEXT 0			/* pass 2: the text or the data, and its relocation */
#define RELOC 1
#define SYMBOLS 2
#define STRINGS 3

void inseek(struct in *s, i32 at);
void infill(struct in *s);
u16 inword(struct in *s);
i32 inlong(struct in *s);
void inname(struct in *s, i32 at, char *name);

/* The first word of a symbol in a file: its name. Then come the type, the overlay and the value. */
#define UNDEF 0
#define ABS 1
#define TXT 2
#define DAT 3
#define BSS 4
#define COMMON 5		/* only here: an object without a value at the start, after it has a place */
#define FILENAME 037
#define TYPE 037
#define EXT 040

int openfile(char *name, int fatal);	/* 0: an object, 1: a library, -1: it is not there */
void closefile(void);
int header(i32 at);			/* the header of the object at this place */
i32 symplace(void);			/* the places of its parts, behind its start */
int member(i32 at);			/* the header of the member of a library */
i32 nextmember(void);
extern i32 membersize;			/* or that of the file, if it is no library */
/* What an object can have behind its names. Each part has a head: `kl`, one of these, and its length as a long. */
#define SECOND ('t' | 'o' << 8)		/* the second form */
#define LINES ('i' | 'n' << 8)		/* the lines of the source */
#define TYPES ('t' | 'y' << 8)		/* the types of a debugger */
extern int hastypes;		/* one of the objects has them */
extern u16 partkind;
i32 firstpart(i32 at, i32 size, i32 *len);	/* its contents, or 0 */
i32 nextpart(i32 at, i32 size, i32 here, i32 *len);
i32 irplace(i32 at, i32 size, i32 *len);	/* only the second forms */
i32 irnext(i32 at, i32 size, i32 here, i32 *len);
void defaultdirs(void);
int contents(void);			/* 1: the first member is a table of contents, 2: an old one */
extern struct header head;
extern char membername[256];
extern i32 inside;			/* the length of the header of the member */
extern char *filename;
void startcontents(void);		/* the symbols in its table of contents */
int nextentry(char *name, i32 done);
extern i32 entryplace;
int hash(char *s);			/* of a name, below 512 */
extern u8 mark;				/* 8 other bits of it. So only equal names are compared, because they can be in a file */
#define NAMEPAGE 512			/* bytes in a page of the table of names (tmstr of tmpmem.h) */
u16 tmput(struct tmstr *t, char *s);	/* tmstr_put and tmstr_get, but an error ends the program */
char *tmget(struct tmstr *t, u16 n);
#define HASTEXT(c) ((c) == 'o' || (c) == 'u' || (c) == 'e' || (c) == 'D')	/* the next argument belongs to this option */
#define MAXDIR 25
extern char *dirs[MAXDIR];
extern int ndirs;
void adddir(char *s);

/* ---- klto and ldlto.c ---- */

#define MAXUNIT 60
#define PRINTING 128		/* in the byte of a unit: no unit has to ask for the functions that write floating point */

/* ---- The symbols ---- */

struct sym {
	u16 name;		/* in `names` */
	u16 value;
	u16 place;		/* of a function in an overlay: its address there. `value` is that of its thunk */
	u16 next;		/* with the same hash */
	u8 type, ov, mark;
};
extern struct sym sym[DENSE];
struct sym *latersym(int n, int changes);
/* symbol n, up to the next SYMFRAMES calls of latersym(); changes: the caller writes it. n is evaluated two times */
#define symof(n, changes) ((n) < DENSE ? &sym[n] : latersym(n, changes))
#define SYMFRAMES 6
extern int nsym;
struct symbol {			/* the last symbol of a file */
	char name[MAXNAME + 1];
	u8 type, ov;
	u16 value;
};
extern struct symbol cur;

int find(char *name);		/* the number of the symbol, or -1 */
int enter(void);		/* the symbol `cur` in the table; 1 if it is new */
extern int last;		/* the number of the symbol of enter() */
void forget(int n);		/* all symbols from n on */
int readsymbol(int want);	/* the next symbol of the object; 0 at its end */
void startsymbols(i32 at);
extern u16 rtext, rdata, rbss;	/* what the addresses of the object get in addition */

/* ---- The output ---- */

struct out {
	int fd;
	i32 at;
	u8 *p, *end, *buf;
};
extern struct out out[7];
#define OTEXT 0
#define OOVERLAY 1
#define ODATA 2
#define OTREL 3
#define ODREL 4
#define OSYMS 5
#define ONAMES 6
void outword(struct out *o, u16 w);
void outplace(int k, i32 at);
void outstart(char *name);
void outsymbol(char *name, int type, int ov, u16 value);
void outend(struct header *h, u16 *overlays);

void error(int how, char *text);
#define WARN -1			/* go on */
#define WRONG 0			/* go on, but the output is no program */
#define FATAL 1
extern int errors;
extern int xflag, Xflag, sflag, Sflag, rflag, trace;
extern int rgiven;		/* -r is an option, also if the output has no relocation because of its overlays */
extern int overlay, within;	/* the overlay of the files that come now, and if there is one */
extern u16 atext, adata, abss;	/* pass 2: the addresses for the next object */
void load(i32 at);		/* pass 2 */
void copytypes(i32 at);		/* pass 3 without -r: the types into the file of the lines */
void copyparts(i32 at, int forms);	/* pass 3: behind the output, what an object has behind its names, also the second forms */
extern char *output;
void endlines(struct header *h, u16 *overlays);	/* PROGRAM.kdbg, if there are lines */
char **lto(int argc, char **argv);	/* ldlto.c */
char *objectname(char *name);
void ltoclean(void);
void smaller(void);		/* the program is too large: once more with less text, if that is possible */
extern int localbase;		/* the number of the first symbol of the table in the output */
