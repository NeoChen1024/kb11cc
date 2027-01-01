/* The functions of docs/ir.md in the memory, for the optimizer and the code generators. */
#include <stdlib.h>
#include <string.h>
#include "irin.h"

/* mem.c: memory that release() gives back */
extern char *pass;		/* the name for messages */
char *alloc(int n);
char *table(int n, int size);	/* memory that stays, with n objects of 0 */
void release(void);
void fatal(char *s);
char *symbol(char *s, int n);	/* the name in the assembler */
extern int profile;		/* -p */
extern char ownframe[], mcount1[], mcount2[];

/*
 * A function that is too large comes in pieces (docs/design.md, "Large functions"). `piece` is the number of the one in the
 * memory, or 0. Its block 1 is only a switch without a value: it goes to all places at which other pieces enter, and each
 * case has the number of the place. JX leaves the piece, to the place x. The variables below nshared are those of all pieces.
 */
extern int piece, nshared;
extern int argalways;		/* another piece takes the address of an argument */
extern unsigned worked_;	/* the optimizer: the tables of all pieces are below this */
extern int items;		/* of the function that are read */
/* Copies all items of a file. For each function it calls function(), or it copies the function if that is too large. */
void filter(void);
extern i32 itemat;		/* the place of this function in the file */
extern i32 back;		/* if it is one that refused() gave: where the reader goes on behind it */
extern int hidden;		/* k2: this function is not in the output, as its call gets it */
i32 refused(void);
void options(int argc, char **argv);	/* sets the limits */
void function(char *name);
void readfunction(char *name);

/* ---- A function ---- */

enum {
	NOP, UNDEF, CW, CL, CD, LA, LOAD, STORE, COPY, CLEAR,
	ADD, SUB, MUL, DIV, REM, AND, OR, XOR, SHL, SHR, UDV, URM, USR, NEG, COM, CV, MV, WMUL,
	HSB,			/* half of the 17 bits of a - b */
	PHI,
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
#define NAMED 8			/* for the items at the end */

/*
 * An instruction. Its number is also the number of its value in the optimizer. The address has a kind (0: none), its base
 * (mb: a slot or a value), a symbol (ms, or 0) and a distance (mo). An address of the kind 'v' can also have a symbol.
 */
struct ins {
	u8 op, t, k, fl;
	u16 d;			/* the number of the value in the text */
	u16 a, b;		/* values */
	u16 next, prev, blk;
	u8 mk, line;		/* line: its place in linelist[], or 0 */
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
int dconroom(void);
void addlast(int b, int i);
extern int maxpool, maxslot;
#define MAXPOOL (maxpool * big)
extern int insize;		/* the places in in[] */

extern int cutting, whole, inmemory;	/* -cut, -whole, -mem */
extern int noinline;		/* -ninl: no function replaces its calls */
extern int tight;		/* -size: the number of bytes is more important than the time */
extern int ownabi;		/* the calls of functions in this program need no frame of csv: 1 for all, 2 for those without X_SEES */
extern int isglobal;		/* other files see the function */
extern unsigned worksize;
char *work_(int n, int size);	/* memory for a part of the pass */
char *zeros(int n, int size);	/* the same, and all bytes are 0 */
unsigned workmark(void);
void workfree(unsigned mark);
extern u16 *linelist;		/* the lines of the function, from 1 on (X_LINE), or 0 if the input has none */
extern int srcline;		/* the place there for a new instruction */
void addline(int n);
int newins(int op, int t);
int newblk(void);
int nsucc(int b);
int succ(int b, int n);
void findorder(void);		/* order, rpo, pred */
int poolget(int n);
int sym(char *s, int n);
int bytes(int t);

/* flow.c */
extern int argtaken;
void dominators(void);
int dominates(int a, int b);	/* blocks */
int loopbody(int h);
void loopdepth(void);
int length(struct ins *i);	/* the bytes that it reads or writes */
int mayalias(struct ins *i, struct ins *j);
