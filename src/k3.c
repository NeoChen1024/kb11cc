/*
 * The simple code generator: the items of docs/ir.md to the assembler of 2.11BSD. Each value has a place in the frame, and
 * each item loads its operands into registers. Its code is slow, and it is the reference for the optimizer.
 */
#include <stdlib.h>
#include <string.h>
#include "irin.h"

char *alloc(int n);
void release(void);
void fatal(char *s);
char *symbol(char *s, int n);
extern int profile;
void tails(void);		/* tails.c */
char *table(int n, int size);
extern char ownframe[], mcount1[], mcount2[];

char *pass = "k3";
static int floats;		/* the file has floating point */

struct addr {
	char k;			/* s p v, or g */
	i16 n;
	char *s;		/* a symbol in the assembler, or 0. With k == 'v' the value n adds to it */
	i16 off;
};

struct ins {
	char op[4];
	char t[4];		/* the type, the condition, the kind of a conversion */
	i16 d, a, b, c;		/* values and labels, in the order of the item */
	struct addr *m, *m2;
	i16 *w;			/* the words of a constant */
};

static int argregs;		/* the words of the arguments of this function that come in r0 and r1. They go to the variable 0 */

static struct addr *addr(void)
{
	struct addr *a = (struct addr *)alloc((int)sizeof(struct addr));
	int c = *ip++, n;
	char *s;

	a->k = "spgv"[c & 3];
	if (a->k == 'g') {
		s = name_();
		a->s = symbol(s, (int)strlen(s));
	} else {
		n = c < 0360 ? c >> 4 : num();
		if (a->k == 'p')
			a->off = n;
		else
			a->n = n;
	}
	if (c & X_OFFSET)
		a->off += num();
	if (a->k == 'p') {
		if (a->off < 2 * argregs)
			a->k = 's';
		else
			a->off -= 2 * argregs;
	}
	if (c & X_INDEX) {
		a->k = 'v';
		a->n = num();
	}
	return a;
}

/* ---- The frame ---- */

#define MAXSLOT 400
static u16 slots[MAXSLOT];	/* the place of each variable: the number of bytes below r5 */
static int frame;
static u16 srcline;		/* X_LINE of the next instruction */
static i16 *places, *last;	/* of each value, and the number of the item with its last use */
static char *types;
static int nvalues;
static char *fixed;	/* the value keeps its place: it has more than one definition, or a use in another block */
static i16 spare[3][60];	/* places of 2, 4 and 8 bytes that are free again */
static int nspare[3];

static int room(int n)
{
	frame += (n + 1) & ~1;
	return frame + 8;
}

static int kind(int t)
{
	return t == 'w' ? 0 : t == 'l' ? 1 : 2;
}

static void place_(int v, int t)
{
	int k = kind(t);

	if (fixed[v] && places[v])
		return;
	types[v] = t;
	places[v] = nspare[k] ? spare[k][--nspare[k]] : room(2 << k);
}

static void unplace(int v, int now)
{
	int k;

	if (v == 0 || last[v] != now || fixed[v])
		return;
	last[v] = -1;
	k = kind(types[v]);
	if (nspare[k] < 60)
		spare[k][nspare[k]++] = places[v];
}

/* ---- Operands ---- */

static void val(int v, int more)	/* a value, `more` bytes behind its start */
{
	printf("-%d.(r5)", places[v] - more);
}

static void prep(struct addr *a, char *r)	/* the pointer of an address goes to a register */
{
	if (a->k == 'v') {
		printf("mov\t");
		val(a->n, 0);
		printf(",%s\n", r);
	}
}

static void ea(struct addr *a, char *r, int more)
{
	int n = a->off + more;

	switch (a->k) {
	case 'g':
		if (n)
			printf("%s+%d.", a->s, n);
		else
			printf("%s", a->s);
		return;
	case 'v':
		if (a->s)
			printf("%s+%d.(%s)", a->s, n, r);
		else if (n)
			printf("%d.(%s)", n, r);
		else
			printf("(%s)", r);
		return;
	case 's':
		n -= slots[a->n];
		break;
	default:
		n += 4;
	}
	printf("%d.(r5)", n);
}

static void op1(char *op, int v, int more, char *to)	/* an operation from a value */
{
	printf("%s\t", op);
	val(v, more);
	printf(",%s\n", to);
}

static void op2(char *op, char *from, int v, int more)	/* and to a value */
{
	printf("%s\t%s,", op, from);
	val(v, more);
	putchar('\n');
}

static void loadaddr(struct addr *a, char *to)
{
	prep(a, to);
	if (a->k == 'g') {
		printf("mov\t$");
		ea(a, to, 0);
		printf(",%s\n", to);
	} else if (a->k == 'v') {
		if (a->s)
			printf("add\t$%s+%d.,%s\n", a->s, a->off, to);
		else if (a->off)
			printf("add\t$%d.,%s\n", a->off, to);
	} else
		printf("mov\tr5,%s\nadd\t$%d.,%s\n", to, a->k == 's' ? a->off - slots[a->n] : a->off + 4, to);
}

/* ---- Items ---- */

static int base;		/* the labels of this function start here */
static int highest;
static int number;		/* of this function */

static void copy(u16 n)		/* n bytes from (r1) to (r0) */
{
	static int k;

	k++;
	if (n > 12)
		printf("mov\t$%u.,r2\nLC%d:mov\t(r1)+,(r0)+\nsob\tr2,LC%d\n", n / 2, k, k);
	else
		for (; n > 1; n -= 2)
			printf("mov\t(r1)+,(r0)+\n");
	if (n & 1)
		printf("movb\t(r1)+,(r0)+\n");
}

static void conversion(struct ins *i)
{
	static int k;
	int d = i->d, a = i->a;

	switch (i->t[0] << 8 | i->t[1]) {
	case 'b' << 8 | 'w':
		op1("movb", a, 0, "r0");
		op2("mov", "r0", d, 0);
		return;
	case 'c' << 8 | 'w':
		printf("clr\tr0\n");
		op1("bisb", a, 0, "r0");
		op2("mov", "r0", d, 0);
		return;
	case 'w' << 8 | 'l':
		op1("mov", a, 0, "r1");
		printf("sxt\tr0\n");
		break;
	case 'u' << 8 | 'l':
		op1("mov", a, 0, "r1");
		printf("clr\tr0\n");
		break;
	case 'l' << 8 | 'w':
		op1("mov", a, 2, "r0");
		op2("mov", "r0", d, 0);
		return;
	case 'w' << 8 | 'd':
		op1("movif", a, 0, "r0");
		op2("movf", "r0", d, 0);
		return;
	case 'u' << 8 | 'd':
		op1("mov", a, 0, "-(sp)");
		printf("clr\t-(sp)\nsetl\nmovif\t(sp)+,r0\nseti\n");
		op2("movf", "r0", d, 0);
		return;
	case 'l' << 8 | 'd':
		printf("setl\n");
		op1("movif", a, 0, "r0");
		printf("seti\n");
		op2("movf", "r0", d, 0);
		return;
	case 'n' << 8 | 'd':
		op1("mov", a, 2, "-(sp)");
		op1("mov", a, 0, "-(sp)");
		printf("jsr\tpc,ultof\ncmp\t(sp)+,(sp)+\n");
		op2("movf", "r0", d, 0);
		return;
	case 'd' << 8 | 'w':
		op1("movf", a, 0, "r0");
		printf("movfi\tr0,r0\n");
		op2("mov", "r0", d, 0);
		return;
	case 'd' << 8 | 'u':
		op1("movf", a, 0, "r0");
		printf("setl\nmovfi\tr0,-(sp)\nseti\ntst\t(sp)+\n");
		op2("mov", "(sp)+", d, 0);
		return;
	case 'd' << 8 | 'n':
		/* a number from 2**31 on has no signed form */
		k++;
		op1("movf", a, 0, "r0");
		printf("clr\tr2\ncmpf\t$050000,r0\ncfcc\njgt\tLU%d\nsubf\t$050000,r0\nmov\t$100000,r2\nLU%d:", k, k);
		printf("setl\nmovfi\tr0,-(sp)\nseti\nmov\t(sp)+,r0\nmov\t(sp)+,r1\nadd\tr2,r0\n");
		break;
	case 'd' << 8 | 'l':
		op1("movf", a, 0, "r0");
		printf("setl\nmovfi\tr0,-(sp)\nseti\nmov\t(sp)+,r0\nmov\t(sp)+,r1\n");
		break;
	case 'd' << 8 | 'f':
		op1("movf", a, 0, "r0");
		printf("movfo\tr0,-(sp)\nmovof\t(sp)+,r0\n");
		op2("movf", "r0", d, 0);
		return;
	default:
		fatal("a conversion");
	}
	op2("mov", "r0", d, 0);
	op2("mov", "r1", d, 2);
}

static void longcall(char *name, int a, int b)
{
	op1("mov", b, 2, "-(sp)");
	op1("mov", b, 0, "-(sp)");
	op1("mov", a, 2, "-(sp)");
	op1("mov", a, 0, "-(sp)");
	printf("jsr\tpc,%s\nadd\t$8.,sp\n", name);
}

/* d = a op b; the names are add sub mul div rem udv urm and or xor shl shr usr */
static void arith(struct ins *i)
{
	int a = i->a, b = i->b, d = i->d, o = i->op[0], q = i->op[1];

	if (i->t[0] == 'd') {
		op1("movf", a, 0, "r0");
		op1(o == 'a' ? "addf" : o == 's' ? "subf" : o == 'm' ? "mulf" : "divf", b, 0, "r0");
		op2("movf", "r0", d, 0);
		return;
	}
	if (i->t[0] == 'l') {
		if (o == 'm' || o == 'd' || o == 'r' || o == 'u' && i->op[2] != 'r')
			longcall(o == 'm' ? "lmul" : o == 'd' ? "ldiv" : o == 'r' ? "lrem" : q == 'd' ? "uldiv" : "ulrem", a, b);
		else {
			if (o == 'u') {
				op1("mov", b, 0, "r2");
				printf("neg\tr2\nmov\tr2,-(sp)\n");
			}
			op1("mov", a, 0, "r0");
			op1("mov", a, 2, "r1");
			if (o == 'u')
				printf("jsr\tpc,ulsh\ntst\t(sp)+\n");
			else if (o == 's' && q == 'h') {
				op1("mov", b, 0, "r2");
				if (i->op[2] == 'r')
					printf("neg\tr2\n");
				printf("ashc\tr2,r0\n");
			} else if (o == 'a' && q == 'd' || o == 's') {
				op1(o == 'a' ? "add" : "sub", b, 2, "r1");
				printf("%s\tr0\n", o == 'a' ? "adc" : "sbc");
				op1(o == 'a' ? "add" : "sub", b, 0, "r0");
			} else if (o == 'o') {
				op1("bis", b, 0, "r0");
				op1("bis", b, 2, "r1");
			} else {
				op1("mov", b, 0, "r2");
				op1("mov", b, 2, "r3");
				if (o == 'a')
					printf("com\tr2\ncom\tr3\nbic\tr2,r0\nbic\tr3,r1\n");
				else
					printf("xor\tr2,r0\nxor\tr3,r1\n");
			}
		}
		op2("mov", "r0", d, 0);
		op2("mov", "r1", d, 2);
		return;
	}
	if (o == 'm' || o == 'd' || o == 'r') {
		op1("mov", a, 0, "r1");
		if (o == 'm')
			op1("mul", b, 0, "r1");
		else {
			printf("sxt\tr0\n");
			op1("div", b, 0, "r0");
		}
		op2("mov", o == 'd' ? "r0" : "r1", d, 0);
		return;
	}
	op1("mov", a, 0, "r0");
	if (o == 'u' && i->op[2] == 'r') {
		op1("mov", b, 0, "r2");
		printf("mov\tr0,r1\nclr\tr0\nneg\tr2\nashc\tr2,r0\nmov\tr1,r0\n");
	} else if (o == 'u') {
		op1("mov", b, 0, "r1");
		printf("jsr\tpc,%s\n", q == 'd' ? "udiv" : "urem");
	} else if (o == 's' && q == 'h') {
		op1("mov", b, 0, "r1");
		if (i->op[2] == 'r')
			printf("neg\tr1\n");
		printf("ash\tr1,r0\n");
	} else if (o == 'a' && q == 'd')
		op1("add", b, 0, "r0");
	else if (o == 's' || o == 'h') {
		op1("sub", b, 0, "r0");
		if (o == 'h')
			printf("ror\tr0\n");		/* half of the distance of two pointers */
	}
	else if (o == 'o')
		op1("bis", b, 0, "r0");
	else {
		op1("mov", b, 0, "r1");
		printf(o == 'a' ? "com\tr1\nbic\tr1,r0\n" : "xor\tr1,r0\n");
	}
	op2("mov", "r0", d, 0);
}

static void jump(char *op, int l)
{
	printf("%s\tL%d\n", op, base + l);
}

static void branch(struct ins *i)
{
	static char *jumps[] = {"jeq", "jne", "jlt", "jle", "jgt", "jge", "jlo", "jlos", "jhi", "jhis"};
	static int not[] = {1, 0, 5, 4, 3, 2, 9, 8, 7, 6}, swap[] = {0, 1, 4, 5, 2, 3, 8, 9, 6, 7}, low[] = {0, 1, 6, 7, 8, 9, 6, 7, 8, 9};
	int k = i->w[0], a = i->d, b = i->a, yes = i->b, no = i->c;
	int n = nextlabel(&srcline);

	if (n && n == yes) {
		k = not[k];
		yes = no;
		no = n;
	}
	if (i->t[0] == 'd') {
		op1("movf", a, 0, "r0");
		op1("cmpf", b, 0, "r0");
		printf("cfcc\n");
		jump(jumps[swap[k]], yes);
	} else {
		op1("mov", a, 0, "r0");
		printf("cmp\tr0,");
		val(b, 0);
		putchar('\n');
		if (i->t[0] == 'l') {
			/* the high words decide if they are not the same */
			if (k > 1)
				jump(k < 4 || k == 6 || k == 7 ? k < 4 ? "jlt" : "jlo" : k < 6 ? "jgt" : "jhi", yes);
			jump("jne", k == 1 ? yes : no);
			op1("mov", a, 2, "r0");
			printf("cmp\tr0,");
			val(b, 2);
			putchar('\n');
			k = low[k];
		}
		jump(jumps[k], yes);
	}
	if (n != no)
		jump("jbr", no);
}

static void memory(struct ins *i)	/* load and store */
{
	int t = i->op[1];

	prep(i->m, "r4");
	if (i->op[0] == 'L') {
		if (t == 'u')
			printf("clr\tr0\n");
		printf(t == 'b' ? "movb\t" : t == 'u' ? "bisb\t" : t == 'f' ? "movof\t" : t == 'd' ? "movf\t" : "mov\t");
		ea(i->m, "r4", 0);
		printf(",r0\n");
		if (t == 'l') {
			printf("mov\t");
			ea(i->m, "r4", 2);
			printf(",r1\n");
			op2("mov", "r1", i->d, 2);
		}
		op2(t == 'f' || t == 'd' ? "movf" : "mov", "r0", i->d, 0);
		return;
	}
	op1(t == 'f' || t == 'd' ? "movf" : "mov", i->d, 0, "r0");
	printf(t == 'b' || t == 'u' ? "movb\tr0," : t == 'f' ? "movfo\tr0," : t == 'd' ? "movf\tr0," : "mov\tr0,");
	ea(i->m, "r4", 0);
	putchar('\n');
	if (t == 'l') {
		op1("mov", i->d, 2, "r0");
		printf("mov\tr0,");
		ea(i->m, "r4", 2);
		putchar('\n');
	}
}

static int passing(struct ins *i)	/* arguments, calls and results; 0: it is another instruction */
{
	int t = i->t[0];
	static int results;

	switch (i->op[0] << 8 | i->op[1]) {
	case 'p' << 8 | 's':
		if (t == 'd') {
			op1("movf", i->d, 0, "r0");
			printf("movf\tr0,-(sp)\n");
			return 1;
		}
		if (t == 'l')
			op1("mov", i->d, 2, "-(sp)");
		op1("mov", i->d, 0, "-(sp)");
		return 1;
	case 'p' << 8 | 'm':
		loadaddr(i->m, "r1");
		printf("sub\t$%d.,sp\nmov\tsp,r0\n", i->d);
		copy((u16)i->d);
		return 1;
	case 'c' << 8 | 'g':
	case 'c' << 8 | 'i':
		if (i->op[1] == 'g') {
			for (t = 0; t < i->c; t++)
				printf("mov\t(sp)+,r%d\n", t);
			t = i->t[0];
			i->b -= 2 * i->c;
			printf("jsr\tpc,%s\n", (char *)i->w);
		} else {
			op1("mov", i->a, 0, "r0");
			printf("jsr\tpc,(r0)\n");
		}
		if (i->b)
			printf("add\t$%d.,sp\n", i->b);
		if (t == 'd')
			op2("movf", "r0", i->d, 0);
		else if (t != 'v') {
			op2("mov", "r0", i->d, 0);
			if (t == 'l')
				op2("mov", "r1", i->d, 2);
		}
		return 1;
	case 'r' << 8 | 't':
		if (t == 'd')
			op1("movf", i->d, 0, "r0");
		else if (t != 'v') {
			op1("mov", i->d, 0, "r0");
			if (t == 'l')
				op1("mov", i->d, 2, "r1");
		}
		printf("jmp\tcret\n");
		return 1;
	case 'r' << 8 | 'm':
		results++;
		printf(".bss\n.even\nLR%d:.=.+%d.\n.text\n", results, i->d);
		loadaddr(i->m, "r1");
		printf("mov\t$LR%d,r0\n", results);
		copy((u16)i->d);
		printf("mov\t$LR%d,r0\njmp\tcret\n", results);
		return 1;
	}
	return 0;
}

static void item(struct ins *i)
{
	static int results;
	int t = i->t[0], k;

	switch (i->op[0]) {
	case ':':
		printf("L%d:", base + i->d);
		return;
	case 'L': case 'S':
		memory(i);
		return;
	}
	switch (i->op[0] << 8 | i->op[1]) {
	case 'c' << 8 | 'w':
	case 'c' << 8 | 'l':
	case 'c' << 8 | 'd':
		for (k = 0; k < (i->op[1] == 'w' ? 1 : i->op[1] == 'l' ? 2 : 4); k++) {
			printf("mov\t$%d.,", i->w[k]);
			val(i->d, 2 * k);
			putchar('\n');
		}
		return;
	case 'm' << 8 | 'v':
		op1(t == 'd' ? "movf" : "mov", i->a, 0, "r0");
		op2(t == 'd' ? "movf" : "mov", "r0", i->d, 0);
		if (t == 'l') {
			op1("mov", i->a, 2, "r0");
			op2("mov", "r0", i->d, 2);
		}
		return;
	case 'w' << 8 | 'm':
		op1("mov", i->a, 0, "r0");
		op1("mul", i->b, 0, "r0");
		op2("mov", "r0", i->d, 0);
		op2("mov", "r1", i->d, 2);
		return;
	case 'l' << 8 | 'a':
		loadaddr(i->m, "r0");
		op2("mov", "r0", i->d, 0);
		return;
	case 'm' << 8 | 'c':
		prep(i->m, "r0");
		if (i->m2->k == 'v')
			prep(i->m2, "r1");
		loadaddr(i->m, "r0");
		loadaddr(i->m2, "r1");
		copy((u16)i->d);
		return;
	case 'm' << 8 | 'z':
		loadaddr(i->m, "r0");
		results++;
		printf("mov\t$%u.,r1\nLZ%d:clrb\t(r0)+\nsob\tr1,LZ%d\n", (u16)i->d, results, results);
		return;
	case 'a' << 8 | 's':
		puts((char *)i->w + 1);
		return;
	case 'n' << 8 | 'e':
	case 'c' << 8 | 'o':
		if (t == 'd') {
			op1("movf", i->a, 0, "r0");
			printf("negf\tr0\n");
			op2("movf", "r0", i->d, 0);
			return;
		}
		op1("mov", i->a, 0, "r0");
		if (t == 'l') {
			op1("mov", i->a, 2, "r1");
			printf(i->op[0] == 'n' ? "neg\tr0\nneg\tr1\nsbc\tr0\n" : "com\tr0\ncom\tr1\n");
			op2("mov", "r1", i->d, 2);
		} else
			printf(i->op[0] == 'n' ? "neg\tr0\n" : "com\tr0\n");
		op2("mov", "r0", i->d, 0);
		return;
	case 'c' << 8 | 'v':
		conversion(i);
		return;
	case 'b' << 8 | 'r':
		branch(i);
		return;
	case 'j' << 8 | 'p':
		if (nextlabel(&srcline) != i->d)
			jump("jbr", i->d);
		return;
	case 's' << 8 | 'w':
		op1("mov", i->d, 0, "r0");
		for (k = 0; k < i->b; k++) {
			printf("cmp\tr0,$%d.\n", i->w[2 * k]);
			jump("jeq", i->w[2 * k + 1]);
		}
		jump("jbr", i->a);
		return;
	}
	if (!passing(i))
		arith(i);
}

/* ---- A function ---- */

static char *names[] = {
	"L", "S", "L", "S", "add", "sub", "mul", "div", "rem", "and", "or", "xor", "shl", "shr", "udv", "urm", "usr", "neg", "com",
	"mv", "wml", "ps", "cg", "ci", "br", "rt",
	"cw", "cl", "cd", "la", "mc", "mz", "cv", "pm", "sw", "rm", "jp", "jx", "as", ":"
};

static struct ins *read_(int code)
{
	struct ins *i = (struct ins *)alloc((int)sizeof(struct ins));
	char *s;
	int k = code < X_PLAIN ? code >> 3 : code;

	if (code < X_PLAIN)
		i->t[0] = XTYPES[code & 7];
	if (code == X_HSB || k == X_SUB && i->t[0] == 'u') {	/* the second one: as in read.c */
		strcpy(i->op, "hsb");
		i->t[0] = 'w';
	} else
		strcpy(i->op, names[code < X_PLAIN ? k : code - X_PLAIN + X_RET + 1]);
	switch (k) {
	case X_LOAD: case X_LOADV:
		i->op[1] = i->t[0];
		i->d = num();
		i->m = addr();
		return i;
	case X_STORE: case X_STOREV:
		i->op[1] = i->t[0];
		i->m = addr();
		i->d = num();
		return i;
	case X_ASM:
		s = name_();
		i->w = (i16 *)strcpy(alloc((int)strlen(s) + 1), s);
		return i;
	case X_CW: case X_CL:
		i->d = num();
		i->w = (i16 *)alloc(4);
		i->w[0] = num();
		if (k == X_CL)
			i->w[1] = num();
		return i;
	case X_CD:
		i->d = num();
		i->w = (i16 *)alloc(8);
		for (k = 0; k < 4; k++, ip += 2)
			i->w[k] = ip[0] | ip[1] << 8;
		return i;
	case X_LA:
		i->d = num();
		i->m = addr();
		return i;
	case X_COPY:
		i->m = addr();
		i->m2 = addr();
		i->d = num();
		return i;
	case X_CLEAR: case X_PUSHM: case X_RETM:
		i->m = addr();
		i->d = num();
		return i;
	case X_BR:
		i->w = (i16 *)alloc(2);
		i->w[0] = *ip++;
		i->d = num();
		i->a = num();
		i->b = num();
		i->c = num();
		return i;
	case X_SW:
		i->d = num();
		i->a = num();
		i->b = num();
		i->w = i->b ? (i16 *)alloc(i->b * 2 * (int)sizeof(i16)) : 0;
		for (k = 0; k < i->b; k++) {
			next();
			i->w[2 * k] = num();
			i->w[2 * k + 1] = num();
		}
		return i;
	case X_CALL: case X_CALLI:
		i->d = num();
		if (k == X_CALL) {
			s = name_();
			i->w = (i16 *)symbol(s, (int)strlen(s));
			i->c = INREGS(s);
		} else
			i->a = num();
		i->b = num();
		return i;
	case X_CV:
		memcpy(i->t, "bwcwwlullwwdudldnddwdudldndf" + 2 * *ip++, 2);
		break;
	case X_LABEL: case X_JP: case X_PUSH: case X_RET:
		i->d = num();
		return i;
	}
	i->d = num();
	i->a = num();
	if (k != X_CV && k != X_NEG && k != X_COM && k != X_MV)
		i->b = num();
	return i;
}

static i16 *defblock;		/* the number of its block, for each value */
static int block;

static void use(int v, int now)
{
	if (v > 0 && v <= nvalues) {
		last[v] = now;
		if (defblock[v] != block)
			fixed[v] = 1;	/* also if the definition comes later */
	}
}

/* The values that an item uses: calls f for each one. */
static void uses(struct ins *i, void (*f)(int, int), int now)
{
	if (i->m && i->m->k == 'v')
		(*f)(i->m->n, now);
	if (i->m2 && i->m2->k == 'v')
		(*f)(i->m2->n, now);
	switch (i->op[0] << 8 | i->op[1]) {
	case 'c' << 8 | 'w': case 'c' << 8 | 'l': case 'c' << 8 | 'd': case 'c' << 8 | 'g': case 'j' << 8 | 'p': case 'm' << 8 | 'c':
	case 'm' << 8 | 'z': case 'p' << 8 | 'm': case 'r' << 8 | 'm': case 'l' << 8 | 'a': case ':' << 8:
		return;
	case 'r' << 8 | 't': case 'p' << 8 | 's': case 's' << 8 | 'w':
		(*f)(i->d, now);
		return;
	case 'b' << 8 | 'r':
		(*f)(i->d, now);
		(*f)(i->a, now);
		return;
	}
	if (i->op[0] == 'L')
		return;
	if (i->op[0] == 'S') {
		(*f)(i->d, now);
		return;
	}
	(*f)(i->a, now);
	if (i->op[0] != 'c' || i->op[1] != 'i')
		(*f)(i->b, now);
}

/* The class of the value that an item defines, or 0. */
static int defines(struct ins *i)
{
	int t = i->op[1];

	switch (i->op[0] << 8 | t) {
	case 'c' << 8 | 'w': case 'c' << 8 | 'l': case 'c' << 8 | 'd':
		return t;
	case 'l' << 8 | 'a':
		return 'w';
	case 'c' << 8 | 'v':
		t = i->t[1];
		return t == 'u' ? 'w' : t == 'n' ? 'l' : t == 'f' ? 'd' : t;
	case 'c' << 8 | 'g': case 'c' << 8 | 'i':
		return i->t[0] == 'v' ? 0 : i->t[0] == 'm' ? 'w' : i->t[0];
	case 'j' << 8 | 'p': case 'm' << 8 | 'c': case 'm' << 8 | 'z': case 'p' << 8 | 'm': case 'r' << 8 | 'm': case ':' << 8:
	case 'r' << 8 | 't': case 'p' << 8 | 's': case 's' << 8 | 'w': case 'b' << 8 | 'r':
		return 0;
	}
	if (i->op[0] == 'L')
		return t == 'b' || t == 'u' || t == 'w' ? 'w' : t == 'f' ? 'd' : t;
	return i->op[0] == 'S' ? 0 : i->t[0];
}

static u16 sizes[MAXSLOT];
static i32 start;		/* of the function in the input */

static u16 shown;		/* and that of the last one */

static void mark(u16 n)		/* for kas -g */
{
	if (n != shown)
		printf("/#%u\n", shown = n);
}

/* A line of the types, for kas -g. The variable in slot n has its distance from r5. */
static void typeline(int n)
{
	printf("/#");
	if (n)
		printf("l%d ", -slots[n]);
	printf("%s\n", name_());
	release();
}

/* The next instruction, or 0 at the end. The one before it is not there any more. */
static struct ins *nextins(void)
{
	int c;

	release();
	while ((c = next()) == X_SLOT || c == X_BETWEEN || c == X_LINE || c == X_TYPE || c == X_PLACE)
		if (c == X_LINE)
			srcline = num();
		else
			skip(c);
	return c == X_END ? 0 : read_(c);
}

/* It reads the function three times, so that a function of any size has a place in the memory. */
static void function(char *name)
{
	struct ins *i;
	int n, k, c, dead = 0;

	start = place();
	shown = srcline = 0;
	argregs = INREGS(name);
	if (next() == X_LINE) {
		mark((u16)num());
		if (argregs)
			printf("/#r%d\n", argregs);
	}
	goback(start);
	printf(".text\n.even\n%s:", symbol(name, (int)strlen(name)));
	printf("~~%s:", PLAINNAME(name));
	if (argregs)
		printf("%s", ownframe);
	else
		printf("jsr\tr5,csv\n");
	printf("sub\t$LF%d,sp\n", ++number);
	if (profile)
		printf("%s%s%s", mcount1, symbol(name, (int)strlen(name)), mcount2);
	frame = nvalues = 0;
	slots[0] = room(4);
	for (k = 0; k < argregs; k++)
		printf("mov\tr%d,%d.(r5)\n", k, 2 * k - slots[0]);
	nspare[0] = nspare[1] = nspare[2] = 0;
	base = highest;
	for (;;) {
		c = next();
		if (c == X_EOF)
			fatal("a function without an end");
		if (c == X_END)
			break;
		if (c == X_BETWEEN || c == X_LINE) {
			skip(c);
			continue;
		}
		if (c == X_PLACE || c == X_TYPE) {
			n = c == X_PLACE ? num() : 0;
			typeline(n);
			continue;
		}
		if (c == X_SLOT) {
			n = num();
			if (n >= MAXSLOT)
				fatal("too many variables");
			sizes[n] = num();
			slots[n] = room((int)sizes[n]);
			ip++;
			continue;
		}
		i = read_(c);
		if (i->op[0] == ':' && base + i->d > highest)
			highest = base + i->d;
		if (defines(i)) {
			if (i->d > nvalues)
				nvalues = i->d;
			if (defines(i) == 'd')
				floats = 1;
		}
		release();
	}
	places = (i16 *)table(nvalues + 1, 2);
	last = (i16 *)table(nvalues + 1, 2);
	types = table(nvalues + 1, 1);
	fixed = table(nvalues + 1, 1);
	defblock = (i16 *)table(nvalues + 1, 2);
	goback(start);
	block = 1;
	for (n = 1; (i = nextins()) != 0; n++) {
		if (i->op[0] == ':')
			block++;
		uses(i, use, n);
		if (defines(i)) {
			if (defblock[i->d])
				fixed[i->d] = 1;
			defblock[i->d] = block;
			types[i->d] = defines(i);
		}
	}
	/* the definition of a value can be behind a use in the text, if they are in different blocks */
	for (n = 1; n <= nvalues; n++)
		if (types[n] && fixed[n])
			place_(n, types[n]);
	goback(start);
	for (n = 1; (i = nextins()) != 0; n++) {
		if (i->op[0] == ':')
			dead = 0;
		if (i->op[0] == 'm' && i->op[1] == 'z' && i->d == 0)
			i->d = sizes[i->m->n];
		if (dead)
			continue;
		mark(srcline);
		k = defines(i);
		if (k && i->d) {
			place_(i->d, k);
			if (last[i->d] == 0)
				last[i->d] = n;
		}
		item(i);
		uses(i, unplace, n);
		if (k && i->d)
			unplace(i->d, n);
		if (i->op[0] == 'j' || i->op[0] == 'r' && i->op[1] != 'e' || i->op[0] == 'b' || i->op[0] == 's' && i->op[1] == 'w')
			dead = 1;
	}
	printf("LF%d=%d.\n", number, frame);
	free((char *)places);
	free((char *)last);
	free(types);
	free(fixed);
	free((char *)defblock);
}

/* ---- -slim: only the symbols of the file, from the output of the front end ---- */

static struct ident {
	struct ident *next;
	char s[1];
} *idents[64];

static int known(char *s)		/* 0: the first time */
{
	struct ident *n, **head;
	char *p;
	u16 h = 0;

	for (p = s; *p; )
		h = h * 31 + *p++;
	head = &idents[h & 63];
	for (n = *head; n; n = n->next)
		if (strcmp(n->s, s) == 0)
			return 1;
	n = (struct ident *)malloc(sizeof(struct ident) + (unsigned)(p - s));
	if (n == 0)
		fatal("no memory");
	strcpy(n->s, s);
	n->next = *head;
	*head = n;
	return 0;
}

static void refer(char *s, int c)
{
	(void)c;
	if (*s != '.' && !known(s))
		printf(".globl\t%s\n", symbol(s, (int)strlen(s)));
}

static void symbols(void)
{
	static char seen[80];
	char *s;
	int c;

	/* all names of this file are known before the first use: that of a static one does not make it a symbol for others */
	while ((c = next()) != X_EOF) {
		if (c == X_FUNC || c >= X_COMMON && c <= X_DATA)
			known((char *)ip);
		skip(c);
	}
	goback((i32)0);
	onname = refer;
	while ((c = next()) != X_EOF) {
		s = (char *)ip;
		if (c == X_SEES)
			strncpy(seen, s, sizeof seen - 1);
		else if ((c == X_FUNC || c == X_DATA || c == X_ZERO) && strcmp(s, seen) == 0) {
			s = symbol(s, (int)strlen(s));
			printf("%s\n.globl\t%s\n%s:\n", c == X_FUNC ? ".text" : c == X_DATA ? ".data" : ".bss", s, s);
		}
		if (c == X_COMMON) {
			s = name_();
			s = symbol(s, (int)strlen(s));
			printf(".comm\t%s,%o\n", s, (u16)num());
		} else if (c == X_TYPE)
			typeline(0);
		else
			skip(c);
		release();
	}
	printf(".globl\t%s\n", SLIM);
}

/* ---- The file ---- */

int main(int argc, char **argv)
{
	char *s;
	int c, n, k, inprogram;

	/* -p, or -lto: the linker has the functions of printf() that write floating point, if the program needs them */
	inprogram = argc > 1 && argv[1][1] == 'l';
	profile = argc > 1 && !inprogram;
	if (argc > 1 && argv[1][1] == 's') {
		symbols();
		ip--;			/* the end, once more */
	}
	while ((c = next()) != X_EOF) {
		s = 0;
		if (c == X_SEES || c == X_OWN || c >= X_COMMON && c <= X_DATA || c == X_ADDRESS) {
			s = name_();
			s = symbol(s, (int)strlen(s));
		}
		switch (c) {
		case X_SEES: case X_OWN:
			printf(".globl\t%s\n", s);
			break;
		case X_COMMON:
			printf(".comm\t%s,%o\n", s, (u16)num());	/* as cc: the Makefile of the kernel changes these lines */
			break;
		case X_ZERO:
			printf(".bss\n.even\n%s:.=.+%u.\n", s, (u16)num());
			break;
		case X_DATA:
			printf(".data\n.even\n%s:", s);
			break;
		case X_BYTES:
			for (n = *ip++, k = 0; k < n; k++)
				printf("%s%d.", k % 16 ? "," : k ? "\n.byte\t" : ".byte\t", *ip++);
			putchar('\n');
			break;
		case X_WORDS:
			for (n = *ip++; n; n--, ip += 2)
				printf("%d.\n", (i16)(ip[0] | ip[1] << 8));
			break;
		case X_ADDRESS:
			printf("%s+%u.\n", s, (u16)num());
			break;
		case X_SKIP:
			printf(".=.+%u.\n", (u16)num());
			break;
		case X_FUNC:
			s = name_();
			function(strcpy(alloc((int)strlen(s) + 1), s));
			break;
		case X_FILE:
			printf("/#\"%s\"\n", name_());
			break;
		case X_TYPE:
			typeline(0);
			break;
		case X_TEXT:		/* a function that k4 has finished */
			floats |= *ip++;
			tails();
			break;
		default:
			fatal("a wrong item");
		}
		if (c != X_FUNC)
			release();
	}
	if (floats && !inprogram)
		printf(".globl\tfltused\n");
	if (fflush(stdout) != 0 || ferror(stdout))
		fatal("the output is not complete");
	return 0;
}
