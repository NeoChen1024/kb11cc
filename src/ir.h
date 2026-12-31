/* The lines of docs/ir.md in the memory, for the optimizer and the code generators. */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "port.h"

/* text.c: the lines, and memory that release() gives back */
extern char *p;			/* the rest of the line */
extern char *pass;		/* the name for messages */
int getline_(void);
extern char *source;		/* the next lines, or 0: they are in the file */
char *word(void);
i32 num(void);
char *alloc(int n);
void release(void);
void fatal(char *s);
char *symbol(char *s, int n);	/* the name in the assembler */
extern int profile;		/* -p */
void countcalls(char *name);

/*
 * A function that is too large comes in pieces (docs/design.md, "Large functions"). `piece` is the number of the one in the
 * memory, or 0. Its block 1 is only a switch without a value: it goes to all places at which other pieces enter, and each
 * case has the number of the place. JX leaves the piece, to the place x. The variables below nshared are those of all pieces.
 */
extern int piece, nshared;
extern int places;		/* the numbers of the places are below this one */
extern u8 *lab;			/* the optimizer: for each label its piece, and ENTRY if another piece jumps to it */
#define ENTRY 128
extern int cut;			/* the line behind the piece, or 0 */
extern int argalways;		/* another piece takes the address of an argument */
extern int waiting;		/* the code generator: the entries of the next piece, or 0 */
extern unsigned worked_;	/* the optimizer: the tables of all pieces are below this */
extern int lines, vbase;	/* of the function that are read, and of the values */
#define NREG 2
extern int inreg[NREG];		/* the variables (numbers in info[]) that are in r4 and r3 in all pieces, or 0 */
extern int naming;		/* the size of a variable is its number in info[] */
extern int (*large)(char *name);	/* reads a large function and does it in pieces. The result is 0 if that is not possible */
struct slotinfo {
	u16 size, uses;		/* the weight of all accesses */
	small map;		/* its number in all pieces, or 0 */
	u8 t, fl;
};
extern struct slotinfo *info;	/* for each variable of the front end, and from ARGINFO on for the words of the arguments */
#define ARGINFO 230
#define ARGWORDS 20

/* Copies all items of a file. For each function it calls function(), or it copies the function if that is too large. */
void filter(void);
void options(int argc, char **argv);	/* sets the limits */
void function(char *name);
void readfunction(char *name);

/* ---- A function ---- */

enum {
	NOP, UNDEF, CW, CL, CD, LA, LOAD, STORE, COPY, CLEAR,
	ADD, SUB, MUL, DIV, REM, AND, OR, XOR, SHL, SHR, UDV, URM, USR, NEG, COM, CV, MV, WMUL, PHI,
	PUSH, PUSHM, CALL, CALLI, BR, JP, SW, RET, RETM, JX
};

enum { EQ, NE, LT, LE, GT, GE, LO, LS, HI, HS };	/* conditions, in ins.k */
enum { BW, CW_, WL, UL, LW, WD, UD, LD, ND, DW, DU, DL, DN, DF };	/* conversions, in ins.k */

#define VOLATILE 1		/* in ins.fl */
#define KEEP 2			/* dead code elimination found a use */
#define MEMORY 1		/* in slot.fl: it cannot become a value */
#define TAKEN 2			/* a pointer can have its address */
#define ALWAYS 4		/* another piece of the function takes its address */
#define INREG 16			/* in a register in all pieces; its size is the number of the register */
#define ENTERS 32		/* a piece reads it before it writes it */
#define NAMED 8			/* for the lines at the end */

/*
 * An instruction. Its number is also the number of its value in the optimizer. The address has a kind (0: none), its base
 * (mb: a slot or a value), a symbol (ms, or 0) and a distance (mo). An address of the kind 'v' can also have a symbol.
 */
struct ins {
	u8 op, t, k, fl;
	u16 d;			/* the number of the value in the text */
	u16 a, b;		/* values */
	u16 next, prev, blk;
	u8 mk, pad;
	u16 mb, ms;
	i16 mo;			/* also: CW, the low word of CL, the false label of BR, the table of SW */
	i16 x;			/* the high word of CL, bytes of a call or copy, a label, the arguments of PHI */
};

struct blk {
	u16 first, last;	/* instructions; the last one is the jump */
	u16 next;		/* the order in the text */
	u16 pred, npred;	/* in preds */
	u16 idom;
	u16 in, out;		/* the numbers of a walk through the tree of dominators */
	u16 order;		/* in reverse postorder, from 1 on; 0: no way leads here */
	u16 depth;		/* of loops */
};

struct slot {
	u16 size;
	u8 t;
	u8 fl;
};

extern struct ins *in;
extern struct blk *bl;
extern struct slot *sl;
extern u16 *rpo;		/* the blocks in reverse postorder, from 1 on */
extern i16 *pool;		/* the lists of all kinds */
extern u16 *stack, *at;		/* two numbers for each block, for one function at a time */
extern u16 *preds;		/* the lists of predecessors, see blk.pred */
extern i16 (*dcon)[4];		/* the words of CD */
extern char **syms;
extern int nin, nbl, nsl, npool, nsyms, nrpo, ndcon, nval;
extern int maxin, maxbl, maxread, big, inlining;
#define BIG 8

int isvalue(int i);		/* the class of the value that an instruction gives, or 0 */
void giveup(void);
extern int nfree;
void tables(void);
int newslot(void);
int newdcon(void);
void addlast(int b, int i);
int room(int n);		/* if n more instructions have a place */
void recycle(void);
extern int maxpool, maxslot;

extern int cutting, inmemory;	/* -cut, -mem */
extern int ownabi;		/* the calls of functions in this program need no frame of csv */
extern int isglobal;		/* other files see the function */
extern unsigned worksize;
char *work_(int n, int size);	/* memory for a part of the pass */
char *zeros(int n, int size);	/* the same, and all bytes are 0 */
unsigned workmark(void);
void workfree(unsigned mark);
int newins(int op, int t);
int newblk(void);
void before(int at, int i);
void after(int at, int i);
void append(int b, int i);	/* before the jump */
void drop(int i);
void moveto(int b, int i);	/* the end of another block */
void movebefore(int at, int i);
int nsucc(int b);
int succ(int b, int n);
void setsucc(int b, int n, int to);
void findorder(void);		/* order, rpo, pred */
int poolget(int n);
int poolroom(int n);
char *table(int n, int size);	/* memory that stays */
int sym(char *s, int n);
int bytes(int t);

/* flow.c */
extern int argtaken;
void dominators(void);
int dominates(int a, int b);	/* blocks */
int loopbody(int h);
void loopdepth(void);
void taken(u8 *uses);
int length(struct ins *i);	/* the bytes that it reads or writes */
int mayalias(struct ins *i, struct ins *j);
