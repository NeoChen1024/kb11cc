/*
 * kdb: the debugger for the programs of 2.11BSD (docs/kdb.md). The tables of a program can be as large as all of the memory, so
 * they stay in their files. Each look at them reads only what it needs. Only the numbers of the symbols are in the memory.
 */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "port.h"

#define MAXNAME 33		/* with the NUL. as cuts longer names */
#define WORDS 512		/* characters of a command */

/* ---- dbfile.c: the program ---- */

struct file {
	int fd;			/* or -1 */
	i32 next;		/* the place of the byte behind the buffer */
	int left;		/* bytes of the buffer from `p` on */
	u8 *p;
	u8 buf[512];
};
int opened(struct file *f, char *name);	/* 0: it is not there */
void seek_(struct file *f, i32 at);
int refill(struct file *f);		/* the next byte, or EOF */
#define get(f) (--(f)->left >= 0 ? *(f)->p++ : refill(f))
i32 tell_(struct file *f);		/* the place of the next byte */
u16 getword(struct file *f);
i32 getlong(struct file *f);

struct place {			/* an address of the code. The overlay is 0 below ovbase, and without overlays */
	u16 at;
	int ov;
};
struct symbol {
	u16 value;
	int type, ov;
	unsigned n;		/* its number in the file */
};
#define S_TEXT 2
#define S_DATA 3
#define S_BSS 4
#define S_EXT 040

extern char *program;
extern u16 textsize, database, dataend;	/* of the base, and where the data and the bss are */
extern u16 ovbase;			/* the first address of the overlays, or 0 */
extern int onespace;			/* the code is in the space of the data, and can change (0407) */
void openprogram(char *name);
i32 codesum(void);
int code(struct place *p, u16 *word);	/* a word of the code, from the file. 0: there is none */
int filedata(u16 at, u16 *word);	/* a word of the data as the program has it at its start */
char *symname(struct symbol *s);
int findsymbol(char *name, int data, struct symbol *s);	/* a name of C or of the assembler. data: also an object, or only code */
/* A name as the function `user`, or 0, sees it: first that of its file. A function in an overlay has the address of its thunk. */
int findobject(char *name, int data, struct place *user, struct symbol *s);
int findcode(char *name, struct place *p);		/* the function, and not its thunk */
char *function(struct place *p);	/* the name of the function of this place, or 0. Then: */
extern struct place fstart;		/* where it starts */
extern u16 fend;			/* and ends */
extern int fnumber;			/* the functions with the same name before it */
char *where(struct place *p);		/* name+distance, or the number */
char *whereback(struct place *p, int back);	/* the function of this place, and the distance of that `back` bytes behind it */
char *dataname(u16 at);			/* the same for an object, or 0 */
int thunk(u16 at, struct place *p);	/* whether it is the thunk of a function in an overlay, and its place */
int afterframe(struct place *p);	/* from the start of a function with a frame to behind the call of csv. 1: it has one */

/* ---- dblines.c: PROGRAM.kdbg, and the source ---- */

struct part {
	i32 at;
	u16 base;		/* of the lines */
	u8 ov, types;
};
#define MAXPART 300
extern struct part parts[MAXPART];
extern int nparts;
extern struct file table;
extern i32 partend;		/* of the part that openpart() gave */
void opentable(void);
void openpart(int n);

struct line {
	char file[80];
	int line;
	u16 from, to;		/* the code of it */
	int regs;		/* the words of the arguments of this function that came in r0 and r1 (-lto) */
};
int lineat(struct place *p, struct line *l);
int findline(char *file, int line, struct place *p);
char *linetext(struct place *p);	/* "  overlay N  FILE:LINE", or the part of it that exists */
void showsource(char *file, int from, int to, int mark);
void nearline(struct line *l);	/* where the program is, or its main() */

/* ---- dbtypes.c ---- */

/* A type: its text in the table, or a basic one, with some `*` more. All names of structures in it start at its context. */
struct type {
	u8 stars, basic;
	i32 at;
	int part;		/* the context: a part, and a function of it or 0 */
	i32 func;
};
struct member {
	char name[MAXNAME];
	struct type type;
	i16 place;
	u8 low, bits;		/* of a bit field: 0 bits: it is none */
};
void basic(struct type *t, int letter);
int kindof(struct type *t);		/* the letter of docs/debug.md. `S`: with members, also without a name */
void target(struct type *t);		/* to what it points, its element or its result */
u16 elements(struct type *t);
i32 sizeoftype(struct type *t);		/* -1: it is not known */
i32 members(struct type *t);		/* the place of the first member, or 0 */
i32 nextmember(i32 at, struct type *of, struct member *m);	/* the place of the next one. 0: there is no more */
int findmember(struct type *t, char *name, struct member *m, int depth);
int findfunction(char *name, int number, struct type *t);	/* t: only the context */
i32 nextvariable(i32 at, struct type *of, struct member *m, int *local);	/* the arguments and variables of a function */
int findvariable(char *name, struct type *from, struct type *t);
void functiontype(char *name, struct type *from, struct type *t);
int findtag(char *name, struct type *from, struct type *t);	/* the structure with this name */
char *typetext(struct type *t);

/* ---- dbproc.c: the process or its core ---- */

#define SP 6
#define PC 7
extern int pid;			/* 0: no process */
extern int alive;		/* there are registers: a process or a core */
extern int moment;		/* it changes with them */
extern u16 reg[8], ps;
extern int overlay;		/* the one that the program has now */
extern int signal_;		/* that stopped it, or 0 */
void nobody(void);		/* the message that there is none */
void opencore(char *name);
int peek(u16 at, u16 *word);		/* a word of the data. 0: there is none */
void start(char *arguments);
void killit(void);
void here(struct place *p);
void addbreak(char *s, int once);
void showbreaks(void);
void delbreak(int n);
void onbreak(int n, int on);
void go(int signal);
void step(int lines, int over, int count);
void finish(void);
void settle(void);
void showplace(int number);

/* ---- dbkern.c: -k ---- */

extern int kernel;
void openkernel(void);
int kernelword(u16 at, u16 *word);	/* 0: there is none */
void forget(void);			/* before each command: the kernel goes on */
void processes(void);
void process(int id);			/* the registers, the stack and the user structure are then those of this process */

/* ---- dbcalls.c ---- */

struct call {
	struct place place;
	int back;		/* it is behind a JSR with so many bytes, and waits for it. 0: it is at this instruction */
	int ov;			/* the overlay that the program had there, also if the place is in the base */
	u16 sp, r5, after;	/* after: SP behind the return, or 0 */
	u16 args;		/* the address of the arguments, or 0 */
	int words;		/* of the arguments, as the caller put them. -1: it is not known */
	int missing;		/* calls between this one and the next one can be missing */
};
void firstcall(struct call *c);
int nextcall(struct call *c);		/* 0: there is no more, or it is not known */
void incall(struct call *c, struct place *p);	/* the instruction itself: what is behind the last JSR can be another function */
char *wherecall(struct call *c);
void backtrace_(void);

/* ---- dbexpr.c ---- */

extern int frame;			/* the names are those in this call of `bt` */
void setframe(int n);
void print(char *s, int form);		/* form: 'o', 'd', 'x', 'c' or 0 */
void printall(void);			/* the arguments and the variables */
void printtype(char *s);
int condition(char *s);
void showshort(struct type *t, u16 at);	/* the value of an argument in one line */
void shownumber(struct type *t, u16 n);
u16 addressof(char *s);
i32 memberof(struct type *t, u16 at, char *name);	/* of a structure at this address */

/* ---- kdb.c ---- */

void fail(char *text, char *name);	/* a message. Then comes the next command */
int truth(char *s);			/* the value of a condition. An error in it is a reason to stop */
extern int stopped;			/* an interrupt from the terminal came during a command that runs the program */
extern char *sources[];
char *octal(u16 n);
