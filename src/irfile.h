/*
 * The files between the passes (docs/ir.md): the codes of the items, and the writer (irout.c). irin.h has the reader.
 */
#include <stdio.h>
#include "port.h"

/*
 * A name of a function can start with a byte below 8, which only klto makes, for functions with calls that are all known. Its low
 * two bits are the words of the arguments that are in r0 and r1. The other arguments are on the stack as if these did not exist.
 * ONCE: the function has only one call, behind it in the same file. k2 puts it in the place of this call if it can.
 */
#define INREGS(name) (*(name) < 8 ? *(name) & 3 : 0)
#define ONCE(name) (*(name) < 8 && *(name) & 4)
#define PLAINNAME(name) ((name) + (*(name) < 8))

/* An item starts with its code. The first ones have a type in the low 3 bits. */
#define XTYPES "wldfbuvm"
enum {
	X_LOAD, X_STORE, X_LOADV, X_STOREV,	/* V: volatile */
	X_ADD, X_SUB, X_MUL, X_DIV, X_REM, X_AND, X_OR, X_XOR, X_SHL, X_SHR, X_UDV, X_URM, X_USR, X_NEG, X_COM,	/* as in ir.h */
	X_MV, X_WMUL, X_PUSH, X_CALL, X_CALLI, X_BR, X_RET
};
#define X_PLAIN 208		/* from here on they have no type */
enum {
	X_CW = X_PLAIN, X_CL, X_CD, X_LA, X_COPY, X_CLEAR, X_CV, X_PUSHM, X_SW, X_RETM, X_JP, X_JX, X_ASM,
	X_LABEL, X_CASE, X_SLOT, X_BETWEEN, X_PIECE, X_ENTRY, X_END,
	X_FUNC, X_TEXT, X_SEES, X_COMMON, X_ZERO, X_DATA, X_BYTES, X_WORDS, X_ADDRESS, X_SKIP,
	X_OWN,			/* as X_SEES, but no function in this file needs the frame of csv because of it */
	X_HSB,			/* half of the 17 bits of a - b */
	X_LINE,			/* -g: the next instructions are of this line, see LINEBITS */
	X_FILE,			/* behind a function: a file of its lines */
	X_TYPE,			/* -g: a line of the table of the types (docs/debug.md) */
	X_PLACE,		/* -g0: a variable of a function in this slot, with its type. Only for k3 */
	X_EOF = 255
};

/*
 * A line of the source has 14 bits. The 2 bits above it are the number of the X_FILE behind the function. Only the front end and the
 * debugger need to know this. 0: no line.
 */
#define LINEBITS 14
#define LINEFILES 4

/* The first byte of an address: the kind, what follows, and its number if that is below 15. */
enum { X_S, X_P, X_G, X_V };
#define X_OFFSET 4
#define X_INDEX 8

/* The byte of a slot behind its type */
#define X_ALWAYS 8		/* another piece takes its address */
#define X_INREG 16		/* and the number of the register from here on */

#define X_LONGEST 340		/* bytes of an item, or of a line of X_TEXT */

void putop(int c);		/* one byte of the output: out.c or xout.c */
extern FILE *xout;		/* xout.c: the file that gets the items */
void flushout(void);		/* out.c */
void puttext(char *s);
int linestart(void);

/* irout.c */
extern char xcodes[];
#define TY(op, letter) ((op) << 3 | xcodes[(letter) - 'b'])
void putnum(int n);		/* 16 bits */
void putnums(int a, int b);
void putname(char *s);
void putaddress(int kind, char *name, int n, int off, int index);	/* kind: s p g v */
