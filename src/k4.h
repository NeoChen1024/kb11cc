/* The code generator: instructions of the PDP-11 with registers that have no number yet. */
#include "ir.h"

/*
 * The operands. r: 0 to 4 are r0 to r4, 8 to 11 are ac0 to ac3, and from VREG on they are values. s is a symbol, or 0.
 * With DEFER, the place has the address of the operand.
 */
enum {
	M_NONE, M_REG, M_IMM,		/* r; $s+o */
	M_MEM,				/* s+o, or a place of the frame: r is one of the B_ */
	M_IDX,				/* s+o(r) */
	M_INC, M_DEC, M_PUSH, M_POP, M_TOP	/* (r)+  -(r)  -(sp)  (sp)+  (sp) */
};
#define DEFER 16
enum { B_SYM, B_SLOT, B_ARG, B_HOME, B_CON, B_RET };	/* s: a symbol, a slot, -, a value that has no register, a constant, - */
struct opnd {
	small m, s;
	u16 r;
	i16 o;
};

enum {
	I_NOP, I_MOV, I_MOVB, I_CLR, I_CLRB, I_ADD, I_SUB, I_BIS, I_BISB, I_BIC, I_BICB, I_XOR, I_CMP, I_CMPB, I_BIT, I_BITB, I_TST, I_TSTB,
	I_ASL, I_ASLB, I_ASR, I_ROL, I_ROR, I_NEG, I_NEGB, I_COM, I_COMB, I_SWAB, I_INC, I_INCB, I_DEC, I_DECB, I_ADC, I_SBC, I_CLC,
	I_EXT,				/* d = the sign of s */
	I_MUL,				/* d is an odd register */
	I_MULP, I_DIV, I_ASHC,		/* d is r0, with r1 */
	I_ASH, I_LEA,			/* LEA: d = the address of s in the frame */
	I_JSR,				/* x: 1 reads r0, 2 reads r1; s is the function */
	I_ADDSP, I_J, I_JMP, I_SWITCH, I_RET,
	I_COPY, I_CLEAR,		/* s: a counter; from (r1) to (r0) */
	I_MOVSP,			/* d = sp */
	I_MOVF, I_CLRF, I_ADDF, I_SUBF, I_MULF, I_DIVF, I_NEGF, I_CMPF, I_TSTF, I_CFCC, I_MOVOF, I_MOVFO, I_MOVIF, I_MOVFI, I_SETL,
	I_SETI, I_SOB,
	I_JX				/* to the place d.o of another piece */
};

/* What an instruction does with its operands, in prop[] */
#define P_SR 1			/* reads s */
#define P_DR 2			/* reads d */
#define P_DW 4			/* writes d */
#define P_SREG 8			/* s must be a register */
#define P_DREG 16			/* d must be a register */
#define P_ONEMEM 32		/* not two operands in the memory */
#define P_CC 64			/* N and Z are those of the result, V too if P_NOV */
#define P_NOV 128
extern u8 prop[];

struct mi {
	u8 op, x;		/* x: the condition of I_J, what I_JSR and I_RET read, 1 for a volatile load,
				   and 1 for an addition whose carry is necessary */
	u16 next, prev;
	struct opnd s, d;	/* the target of a jump is d.o */
};
extern struct mi *mi;
extern int nmi;
extern u8 *mline;		/* as in[].line for each one, or 0 */
extern u16 *mfirst, *mlast;	/* of each block */

#define VREG 16
#define MAXV (400 * big)
#define MAXMI (800 * big)
extern u8 *vmask;		/* the registers that a value can have, one bit for each. FP: also VFP */
#define VFP 128
extern int nv;
extern int frame, nhomes;
extern struct opnd *homes;	/* the places of values without a register: M_MEM with B_HOME (o: below r5) or B_ARG */
#define MAXHOME (200 * big)

extern int waiting;		/* read4.c: the entries of the next piece, or 0 */
int isfp(int r);
int newv(int fp);
int minsert(int at, int op, struct opnd *s, struct opnd *d);	/* before `at` */
void mdrop(int b, int n);
struct opnd *opnd(int m, int s, int r, int o);
void ocopy(struct opnd *to, struct opnd *from);

/* fold.c */
#define FOLD 4			/* in ins.fl: the instruction that uses this load does it */
#define LATE 8			/* the store or branch that uses this operation does it */
extern u16 *def;		/* the instruction of a value that has only one definition */
extern u16 *goal;		/* the value that gets this one with MV, or 0 */
extern u8 *cnt, *ndef;		/* uses and definitions */
struct ins *defof(int v);	/* a NOP if there is more than one definition */
int single(int v);
void counts(void);
void lookahead(int b);

void select_(void);		/* sel.c */
extern int argregs;		/* the words of the arguments of this function that come in r0 and r1 */
extern int argplace;		/* of a function in pieces: their place below r5 */
extern u8 fixedregs;		/* bits for r2 to r4: the variables of all pieces in registers */
extern int entries;		/* the entries of a piece in pool[]: their number, then the place and the block of each one */
extern int irblocks;		/* the blocks from this number on are not in rpo[] and preds[] */
void allocate(void);		/* ra.c */
void emit(char *name);		/* emit.c */
