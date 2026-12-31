/* What read.c and calls.c share: the reader, and the functions that it reads in the place of their calls. */

/* What the numbers in the lines mean: for the function itself, and for each function in it. */
#define ARGS 12
struct context {
	struct context *up;
	u16 *values;		/* the instruction of a value, with `inlining` */
	small *slots;		/* the number of its slot, or 0 */
	i16 *labels;		/* its block, or 0 */
	int nvalues, nslots, nlabels;
	struct body *body;	/* 0: the function itself */
	char *rest;		/* the lines of the outer function, or 0 for the file */
	int end, result, t;	/* the block behind the call, and the slot and the type of the result */
	small args[ARGS];		/* the slot of each argument, for each word */
};
extern struct context *cur;
struct context *newcontext(int nvalues, int nslots, int nlabels);

/* The work of calls.c. The code generator is without it, and its `expand` is 0. */
struct expand {
	void (*open)();		/* a function starts */
	void (*keep)();		/* (char *name): one more line of it, while small_ is not 0 */
	void (*close)();	/* (char *name): its end, if small_ is not 0 */
	int (*enter)();		/* (int n, int b): 1: the next lines are those of the function that the call n needs */
	int (*argument)();	/* (int b, int n): the access n to an argument of such a function */
};
extern struct expand *expand;
extern struct expand calls;
extern int small_;			/* the function can be in the place of a call */
extern int spent;			/* of the budget of this function */
