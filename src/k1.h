/* The front end: C to the items of docs/ir.md. */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "port.h"
#include "tmpmem.h"

/* The tokens. One character is its own token. */
enum {
	T_EOF = 256, T_NAME, T_NUM, T_FNUM, T_STR,
	T_ARROW, T_INC, T_DEC, T_SHL, T_SHR, T_LE, T_GE, T_EQ, T_NE, T_ANDAND, T_OROR, T_DOTS,
	/* the operators with an assignment, in the order of the operators of the tree */
	T_ADDA, T_SUBA, T_MULA, T_DIVA, T_REMA, T_ANDA, T_ORA, T_XORA, T_SHLA, T_SHRA,
	/* the words of the language */
	T_ASM, T_AUTO, T_BREAK, T_CASE, T_CHAR, T_CONST, T_CONTINUE, T_DEFAULT, T_DO, T_DOUBLE, T_ELSE, T_ENUM, T_EXTERN,
	T_FLOAT, T_FOR, T_GOTO, T_IF, T_INLINE, T_INT, T_LONG, T_REGISTER, T_RESTRICT, T_RETURN, T_SHORT, T_SIGNED, T_SIZEOF,
	T_STATIC, T_STRUCT, T_SWITCH, T_TYPEDEF, T_UNION, T_UNSIGNED, T_VOID, T_VOLATILE, T_WHILE, T_BOOL
};

/* The types. The order is important: all integers, then the floating point, then the others. */
enum { K_CHAR, K_UCHAR, K_SHORT, K_USHORT, K_INT, K_UINT, K_LONG, K_ULONG, K_FLOAT, K_DOUBLE, K_VOID, K_PTR, K_ARRAY, K_FUNC, K_STRUCT };
#define Q_CONST 1
#define Q_VOLATILE 2
#define Q_OLD 4			/* a function whose arguments are not known */
#define Q_DOTS 8		/* a function with "..." */
#define Q_BOOL 32		/* a K_UCHAR that is _Bool */
#define Q_LATER 16		/* the type around a declarator in parentheses, which is not known yet */

struct type {
	u8 k, q;
	struct type *to;	/* of a pointer, an array, the result of a function */
	struct type *ptr;	/* the pointer to this type, if there is one */
	union {
		u16 n;		/* the elements of an array, 0: not known */
		struct sym *tag;	/* of a structure */
		struct param *arg;	/* the arguments of a function */
	} u;
};

struct param {
	struct param *next;
	struct type *type;
	struct name *name;	/* only in the type of a function with a body */
};

/* The storage classes. C_MEMBER and the later ones are not variables. */
enum { C_NONE, C_AUTO, C_PARAM, C_EXTERN, C_STATIC, C_TYPEDEF, C_ENUM, C_MEMBER, C_TAG, C_LABEL, C_WORD };
#define F_DEFINED 1
#define F_TENTATIVE 2
#define F_LOCAL 4		/* its symbol is a number: a static variable of a function */
#define F_UNION 8
#define F_SEEN 16		/* the program uses it */
#define F_GLOBAL 32		/* other files see it */
#define F_SHOW 64		/* -g: the table of the types needs this structure */
#define F_SHOWN 128		/* and has it */

/* newsym() gives a symbol only the first fields that its class needs: the headers of a large program have many names. */
struct sym {
	struct name *name;
	struct sym *next;	/* in its block or its structure */
	struct type *type;
	u8 sc, level, flags;
	/* not for variables, functions, types and words of the complete file */
	i16 off;		/* a slot, an offset, a label, the value of an enum; the size of a structure */
	struct sym *outer;	/* the one with the same name outside of this block */
	/* only for tags */
	u16 mem;		/* the first member of a structure, or 0: see memberof() */
};
#define word_ level		/* of a word of the language: its token - T_ASM */
#define bits_ flags		/* of a field (fieldsym()): the number of bits */
#define bit_ level		/* and the lowest one */

/* A member of a structure with a name. The members are in a table of libtmpmem (docs/tmpmem.md), in the order of their start. */
struct member {
	struct name *name;
	struct type *type;
	i16 off;
	u16 next;		/* the next member of the structure, or 0 */
	u8 bits, bit;		/* of a field: the number of bits, or 0, and the lowest one */
};

struct name {
	struct name *link;
	struct sym *sym;	/* what it is here. For tags and labels see tagof() */
	char text[2];		/* or LATER, its number in a table of libtmpmem, and 8 bits of its hash: see textof() */
};
#define LATER 1

/* The operators of a tree. A binary operator + (T_ADDA - O_ADD) is the token of its assignment. */
enum {
	O_ADD, O_SUB, O_MUL, O_DIV, O_REM, O_AND, O_OR, O_XOR, O_SHL, O_SHR,
	O_EQ, O_NE, O_LT, O_LE, O_GT, O_GE, O_ANDAND, O_OROR, O_NOT, O_NEG, O_COM,
	O_CON, O_FCON, O_NAME, O_STR, O_DEREF, O_ADDR, O_FIELD, O_CAST, O_ASSIGN, O_ASGOP, O_POST,
	O_COND, O_COLON, O_COMMA, O_CALL, O_ARG
};

struct node {
	u8 op, sub;		/* sub: the operator of O_ASGOP and O_POST; 1 for the O_DIV of a distance of pointers */
	struct type *t;
	struct node *l, *r;
	i32 v;			/* of a constant; the number of a string */
	struct sym *s;		/* of a name and of a field */
	u16 *f;			/* the words of a floating constant */
};

/* lex.c */
extern int tok;
extern struct name *tokname;
extern i32 tokval;
extern struct type *toktype;
extern u16 tokf[4];
#define STRMAX 2100
extern char *strbuf;		/* the text of a string; main() has the place */
extern char *tokstr;		/* the characters of a string */
extern int toklen;		/* their number, with the 0 at the end */
extern int errors;
extern int debugging;		/* -g */
extern int traditional;		/* the C of before C89 (README.md) */
extern int written;		/* -vol: all of the memory is volatile, apart from the frame */
void lexinit(void);
void next(void);
int peek(void);
struct name *peekname(void);	/* after peek() */
void need(int t);
int accept(int t);
void error(char *text, char *arg);
void warn(char *text, char *arg);
void only(char *text, char *arg);	/* an error, but only a warning with -trad */
void fatal(char *text);
struct name *intern(char *s, int n);
char *textof(struct name *n);	/* its text, up to the next call */
/*
 * The memory. alloc() is for the complete file, or with inblock for the function. nalloc() is for a tree: it is free again
 * after its statement.
 */
char *alloc(int n);
char *nalloc(int n);
extern int inblock;
extern int tokline;		/* the line of `tok` */
extern struct name *source;
struct name *sourcename(void);	/* its file. The name stays up to the end of the function: then `source` must be 0 */
struct mark {
	struct chunk *k;
	int used;
};
void mark(struct mark *m);
void release(struct mark *m);
void unalloc(char *p, int n);	/* the last one of alloc() */
void startblock(void);		/* what alloc() and intern() give from now on is only for this function */
void freeblock(void);

/* type.c */
extern struct type tbool, tchar, tuchar, tint, tuint, tlong, tulong, tfloat, tdouble, tvoid;
extern struct type *basic[];
struct type *newtype(int k, struct type *to);
struct type *ptrto(struct type *t);
struct type *plain(struct type *t);
u16 size(struct type *t);
int align(struct type *t);
int same(struct type *a, struct type *b);
int letter(struct type *t);	/* in the memory */
int class(struct type *t);	/* in a value */
#define isint(t) ((t)->k <= K_ULONG)
#define isarith(t) ((t)->k <= K_DOUBLE)
#define isfloat(t) ((t)->k == K_FLOAT || (t)->k == K_DOUBLE)
#define isscalar(t) (isarith(t) || (t)->k == K_PTR)
#define isunsigned(t) (((t)->k & 1) && (t)->k <= K_ULONG || (t)->k == K_PTR)
extern int level;
struct sym *declare(struct name *n, struct type *t, int sc);
struct sym *newsym(struct name *n, struct type *t, int sc);
struct sym *tagof(struct name *n);
struct type *known(struct type *t);	/* an older type that is the same, or 0 */
struct type *shared(struct type *t);	/* the same, but t if there is none. t is the last one of alloc() */
void enter(void);
void leave(void);
struct sym *filenames(void);	/* the names that the complete file sees */
extern struct sym *inner;	/* the structures of the blocks that ended in this function */
extern unsigned nmembers;	/* of all structures. A smaller number forgets the later ones */
struct member *memberof(unsigned k, int changes);	/* member k from 1, up to the next call; changes: the caller writes it */
unsigned newmember(struct member *m);	/* a copy of m; the result is its number */
struct sym *fieldsym(struct member *m);	/* a symbol with the field m, in the memory of the trees */
struct type *wider(struct type *t);	/* the type of the value of a small integer */

/* expr.c */
struct node *mk(int op, struct type *t, struct node *l, struct node *r);
struct node *con(i32 v, struct type *t);
struct node *fcon(u16 *w, struct type *t);
struct node *expr(void);
struct node *assignment(void);
struct node *conditional(void);
struct node *value(struct node *n);
struct node *cast(struct node *n, struct type *t);
struct node *convert(struct node *n, struct type *t, char *where);
struct node *deref(struct node *n);
struct node *binary(int op, struct node *l, struct node *r);
struct node *nameof(struct sym *s);
i32 constant(void);
struct node *string(struct type *elem);
int strnode(char *s, int n);

/* gen.c */
extern FILE *data, *strs;	/* the objects and the strings. The functions go to the output */
struct addr {
	char k;			/* s p g v, or . for g with a number */
	i16 n;
	struct name *s;
	i16 off;
};
int gen(struct node *n);
void genvoid(struct node *n);
void gencond(struct node *n, int yes, int no);
void genaddr(struct node *n, struct addr *a);
int newlabel(void);
int newnumber(void);
int newslot(struct type *t);
int slotnumber(void);
void putslot(int n, struct type *t);
void label(int l);
void jump(int l);
void genreturn(struct node *n);
void genstart(struct sym *f);
void genend(void);
void genline(int n);		/* -g: the next items come from this line */
void between(int depth, int loops);	/* two statements: no value is alive here */
void genclear(struct sym *s);
void gencase(int s, i32 c, int l);	/* to the label l if the long in the slot s is c */
void genasm(void);		/* asm ( "text" ) ; */
int genkeep(struct node *n);	/* the slot that gets the value */
void genswitch(int s, int other, int count);	/* the items for the cases come next */
void genless(int s, int c, int yes, int no);	/* the word in the slot s < c */
void putsymbol(struct sym *s);
void putobject(int n, u16 size);
void putaddressof(struct node *n, int off);

/* decl.c */
int isdecl(void);
struct type *typename(void);
void localdecl(void);
void program(void);

/* stmt.c */
void body(struct type *result);

/* show.c: the types for a debugger */
extern int placing;		/* -g0: also the places of the variables of a function, for k3 */
void showfunction(struct sym *f, struct type *t);
void showplaces(struct sym *block);
void structures(struct sym *block);
void showfile(struct sym *block);

/* dfloat.c: numbers in the D format of the PDP-11, the word with the sign first */
void d_parse(char *s, u16 *r);
void d_int(i32 v, int uns, u16 *r);
i32 d_long(u16 *a);
void d_add(u16 *a, u16 *b, u16 *r);
void d_mul(u16 *a, u16 *b, u16 *r);
void d_div(u16 *a, u16 *b, u16 *r);
int d_cmp(u16 *a, u16 *b);
void d_round(u16 *a);		/* to the bits of a float */
