/* The readers of the items: what read.c, read2.c, read4.c and calls.c share. */

/* read.c */
int dispatch(int count, int first);	/* the switch at the start of a piece; the place of its first entry in pool[] */
void jumpto(int b, int to);
int readins(int c);		/* the instruction of the item c, in no block */
void lengths(void);		/* at the end */
void copyfunction(void);

/* read2.c and read4.c */
int labelblock(int l);
void toolarge(char *name, int first);

/* What the numbers in the items mean: for the function itself, and for each function in it. */
#define ARGS 12
struct context {
	struct context *up;
	u16 *values;		/* the instruction of a value, with `inlining` */
	small *slots;		/* the number of its slot, or 0 */
	i16 *labels;		/* its block, or 0 */
	int nvalues, nslots, nlabels;
	struct body *body;	/* 0: the function itself */
	u8 *rest;		/* the next item of the outer function */
	int end, result, t;	/* the block behind the call, and the slot and the type of the result */
	small args[ARGS];		/* the slot of each argument, for each word */
};
extern struct context *cur;
struct context *newcontext(int nvalues, int nslots, int nlabels);

/* calls.c */
void openbody(void);		/* a function starts */
void keepitem(u8 *from, int n, char *name);	/* one more item of it, the instruction n or 0, while small_ is not 0 */
void closebody(char *name);	/* its end, if small_ is not 0 */
int entercall(int n);		/* 1: the next items are those of the function that the call n needs */
void refuse(int late);		/* 1: no call in the function that is read now gets its function, 0: this is not known yet */
int argument(int b, int n);	/* the access n to an argument of such a function */
extern int small_;			/* the function can be in the place of a call */
extern int spent;			/* of the budget of this function */
