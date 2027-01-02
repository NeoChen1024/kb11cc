/* The optimizer: the items of docs/ir.md to better ones. */
#include "ir.h"

/* read2.c. A large function comes in pieces */
extern int places;		/* the numbers of the places are below this one */
extern u8 *lab;			/* for each label its piece, and ENTRY if another piece jumps to it; 0 if `marks` has them */
#define ENTRY 128
/*
 * With more labels, their tables would need more of the work area than a piece can give. Then each label has a mark in `marks`, a
 * table of libtmpmem (docs/tmpmem.md).
 */
struct mark {
	u8 lab;			/* as lab[] */
	u8 reading;		/* `block` is that of this reading of a piece */
	i16 block;
};
extern struct tmpmem *marks;
#define MARKPAGE 512
#define MARKFRAMES 2
extern u8 reading;
void startmarks(char *room);	/* read2.c: `marks` in room, which has sizeof(struct tmpmem) + MARKFRAMES * MARKPAGE bytes */
struct mark *markof(int l, int changes);	/* changes != 0: the caller writes it. It stays valid until the next call */
void nextreading(void);		/* before each reading of a piece */
extern int rootlabels;		/* labels in the function itself, with its pieces: places, or 0 with `marks` */
extern int cut;			/* the item behind the piece, or 0 */
extern int vbase;		/* the values of the piece are above this one */
#define NREG 2
extern int inreg[NREG];		/* the variables (numbers in info[]) that are in r4 and r3 in all pieces, or 0 */
extern int naming;		/* the size of a variable is its number in info[] */
struct slotinfo {
	u16 size, uses;		/* the weight of all accesses */
	small map;		/* its number in all pieces, or 0 */
	u8 t, fl;
};
extern struct slotinfo *info;	/* for each variable of the front end, and from ARGINFO on for the words of the arguments */
#define ARGINFO 230
#define ARGWORDS 20

/* change.c */
int room(int n);		/* if n more instructions have a place */
int poolroom(int n);
void recycle(void);
void before(int at, int i);
void after(int at, int i);
void append(int b, int i);	/* before the jump */
void drop(int i);
void moveto(int b, int i);	/* the end of another block */
void movebefore(int at, int i);
void setsucc(int b, int n, int to);

/* ssa.c */
extern u16 *rep;		/* the value that replaces another one, or 0 */
int find(int v);
void replace(void);
int newphi(int b, int t, int n);
void phiarg(int i, int from, int v);
void promoteall(void);
void incoming(void);		/* marks the variables that a piece reads before it writes them, in info[] */
void leavessa(void);

/* loop.c */
int loops(void);
int ranges(void);
void lasttests(void);
void sink(void);

/* calls.c */
int waits(char *name);

/* write.c */
void optimize(void);
void writefunction(char *name);

/* piece.c */
int pieces(char *name);	/* reads a large function and does it in pieces. The result is 0 if that is not possible */
extern int smallest, largest;

/* inline.c */
void threads(void);

/* simple.c */
extern int jumps;		/* the flow graph is not that of preds[] and of the dominators any more */
void tojump(int n, int to);
int simplify(int n);		/* the value that is the same as n, or 0. The instruction can change */

/* opt.c */
extern u8 *uses;		/* of each value, up to 255 */
void countuses(void);
int callchanges(struct ins *j);
void phiway(int s, int from, int to);	/* the arguments of the PHIs of s: the way from `from` is one from `to` now, or away */
void improve(void);
int pure(int n);

