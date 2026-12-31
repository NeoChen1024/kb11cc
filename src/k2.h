/* The optimizer: the lines of docs/ir.md to better ones. */
#include "ir.h"

/* ssa.c */
extern u16 *rep;		/* the value that replaces another one, or 0 */
int find(int v);
void replace(void);
void dominators(void);
int dominates(int a, int b);	/* blocks */
int newphi(int b, int t, int n);
void phiarg(int i, int from, int v);
void promoteall(void);
void leavessa(void);

/* opt.c */
void improve(void);
int mayalias(struct ins *i, struct ins *k);
int pure(int n);

