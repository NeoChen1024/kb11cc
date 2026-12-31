/* The optimizer: the lines of docs/ir.md to better ones. */
#include "ir.h"

/* ssa.c */
extern u16 *rep;		/* the value that replaces another one, or 0 */
int find(int v);
void replace(void);
int newphi(int b, int t, int n);
void phiarg(int i, int from, int v);
void promoteall(void);
void leavessa(void);

/* loop.c */
void loops(void);
void ranges(void);
void lasttests(void);
void sink(void);

/* inline.c */
void threads(void);

/* opt.c */
extern u8 *uses;		/* of each value, up to 255 */
void countuses(void);
int callchanges(struct ins *j);
void improve(void);
int pure(int n);

