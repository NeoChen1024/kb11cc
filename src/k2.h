/* The optimizer: the lines of docs/ir.md to better ones. */
#include "ir.h"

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

/* write.c */
void optimize(void);
void writefunction(char *name);

/* piece.c */
int pieces(char *name);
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
void improve(void);
int pure(int n);

