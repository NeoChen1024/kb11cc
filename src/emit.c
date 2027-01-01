/* Better pairs of instructions, the order of the blocks, and the text for the assembler. */
#include "k4.h"

char *pass = "k4";
int frame;
static int base, highest, number, ntables;	/* of the labels, of this function, and of its ntables */
static u16 *order_;			/* the blocks in the order of the text */
static int norder;
static u8 reach[2];			/* what else the function needs: constants, floating point */

/*
 * The frame of csv is only necessary if longjmp() or a call from another overlay can need it. A function without it has its
 * places at a distance from sp, and keeps r2 to r4 itself. r5 always points to the last frame of csv.
 */
static int bare;			/* this function has no such frame */
static int saved;			/* the registers that it keeps, as bits */
static int fixed;			/* bytes between the return address and the variables and arguments */
static int depth;			/* bytes on the stack above that */
static int wide;			/* the FP11 works with `long` */
static int xbase, xhighest;		/* of the labels LX, for the places of the pieces */
static int fnumber;			/* the number of the function; `number` is another one for each piece */

#define MI 10				/* conditions for N alone */
#define PL 11

static int same(struct opnd *a, struct opnd *b)
{
	return a->m == b->m && a->r == b->r && a->o == b->o && a->s == b->s;
}

static int isnumber(struct opnd *o, int n)
{
	return o->m == M_IMM && o->s == 0 && o->o == n;
}

/* ---- Jumps ---- */

static int target(int b)	/* the block to which a jump to b really goes */
{
	int n;

	for (n = 0; n < 50 && mi[mfirst[b]].op == I_JMP; n++)
		b = mi[mfirst[b]].d.o;
	return b;
}

static int isout(int b)		/* the block only leaves the piece */
{
	return mi[mfirst[b]].op == I_JX;
}

static void locate(int b)
{
	at[b] = 1;
	order_[norder++] = b;
}

static int opposite(int k)
{
	static char list[] = {NE, EQ, GE, GT, LE, LT, HS, HI, LS, LO, PL, MI};

	return list[k];
}

static int isfree(int b)
{
	return at[b] == 2 && !isout(b);
}

/*
 * The block that comes behind b, or 0: one to which b goes, so that a jump is not necessary. If there are two of them, it is
 * the one that is next in the program.
 */
static int behind(int b)
{
	struct mi *i = &mi[mlast[b]], *k = &mi[i->prev];
	int other = 0, t, next;

	if (piece && b == 1)
		return isfree(pool[i->d.o + 1]) ? pool[i->d.o + 1] : 0;
	if (i->op != I_JMP)
		return 0;
	t = i->d.o;
	if (i->prev && k->op == I_J && mi[k->prev].op != I_J)
		other = k->d.o;
	for (next = bl[b].next; next && !isfree(next); next = bl[next].next)
		;
	if (other && isfree(other) && next != t && (next == other || !isfree(t) || bl[t].depth < bl[other].depth)) {
		k->x = opposite((int)k->x);
		k->d.o = t;
		i->d.o = other;
		t = other;
	}
	return isfree(t) && (t == next || bl[t].depth >= bl[b].depth) ? t : 0;
}

/*
 * If a loop starts with its test at the block t, and b comes from outside: the first block of its body, or 0. Then b jumps
 * to the test, the test comes behind the end of the body, and each turn has only one jump.
 */
static int bodyof(int t, int b)
{
	struct mi *i = &mi[mlast[t]], *k = &mi[i->prev];
	int x, y;

	if (bl[t].depth <= bl[b].depth || i->op != I_JMP || i->prev == 0 || k->op != I_J || mi[k->prev].op == I_J)
		return 0;
	x = k->d.o;
	y = i->d.o;
	if (bl[x].depth >= bl[t].depth) {
		x = i->d.o;
		y = k->d.o;
	}
	return bl[x].depth < bl[t].depth && y != t && isfree(y) ? y : 0;
}

static void layout(void)
{
	int b, n, k, t, next;
	struct mi *i;

	for (b = 0; b < nbl; b++)
		at[b] = 0;
	/* which blocks a jump reaches */
	n = 0;
	at[1] = 2;
	stack[n++] = 1;
	while (n) {
		b = stack[--n];
		for (k = mfirst[b]; k; k = mi[k].next) {
			i = &mi[k];
			if (i->op == I_J || i->op == I_JMP) {
				t = i->d.o = target(i->d.o);
				if (at[t] == 0) {
					at[t] = 2;
					stack[n++] = t;
				}
			} else if (i->op == I_SWITCH)
				for (t = 1; t <= pool[i->d.o]; t++) {
					next = pool[i->d.o + t] = target(pool[i->d.o + t]);
					if (at[next] == 0) {
						at[next] = 2;
						stack[n++] = next;
					}
				}
		}
	}
	norder = 0;
	for (b = 1; b; ) {
		locate(b);
		t = behind(b);
		if (t) {
			/* the text before a piece goes on to its first block without a jump */
			k = piece && b == 1 ? 0 : bodyof(t, b);
			b = k ? k : t;
			continue;
		}
		for (b = 1; b && !isfree(b); b = bl[b].next)
			;
	}
}

/* ---- Pairs of instructions ---- */

/* The bytes that an instruction moves through an operand, or 0 if that is not sure. */
static int width(int op)
{
	switch (op) {
	case I_MOVB: case I_BISB: case I_BICB: case I_CMPB: case I_BITB: case I_TSTB: case I_CLRB: case I_INCB: case I_DECB: case I_ASLB: case I_NEGB:
	case I_COMB:
		return 1;
	case I_MOV: case I_CLR: case I_ADD: case I_SUB: case I_BIS: case I_BIC: case I_XOR: case I_CMP: case I_BIT: case I_TST: case I_INC: case I_DEC:
	case I_ASL: case I_ASR: case I_NEG: case I_COM: case I_MUL: case I_MULP:
		return 2;
	case I_MOVF: case I_ADDF: case I_SUBF: case I_MULF: case I_DIVF: case I_CMPF: case I_TSTF: case I_CLRF:
		return 8;
	case I_MOVOF: case I_MOVFO:
		return 4;
	}
	return 0;
}

static int hasreg(struct opnd *o, int r)
{
	return ((o->m & ~DEFER) == M_REG || (o->m & ~DEFER) >= M_IDX && (o->m & ~DEFER) <= M_DEC) && (int)o->r == r;
}

/* If the instruction n uses the register r in any way. */
static int touches(int n, int r)
{
	struct mi *i = &mi[n];

	if (hasreg(&i->s, r) || hasreg(&i->d, r))
		return 1;
	if (r > 1)
		return 0;
	return i->op == I_JSR || i->op == I_RET || i->op == I_DIV || i->op == I_ASHC || i->op == I_MULP || i->op == I_COPY || i->op == I_CLEAR;
}

/* The operand of n that is o(r), if r is nowhere else in n. */
static struct opnd *only(int n, int r)
{
	struct mi *i = &mi[n];
	int a = hasreg(&i->s, r), b = hasreg(&i->d, r);
	struct opnd *o = a ? &i->s : &i->d;

	if (a && b || !a && !b || o->m != M_IDX || o->s || i->op == I_JSR || i->op == I_DIV || i->op == I_ASHC || i->op == I_MULP || i->op == I_COPY || i->op == I_CLEAR)
		return 0;
	return o;
}

static int isjump(int op)
{
	return op == I_J || op == I_JMP || op == I_SWITCH || op == I_RET;
}

/* `add $k,r` behind the accesses 0(r), 2(r) ... becomes a part of them. */
static int increment(int b, int n, int r, int k)
{
	int m, at_ = k, dry;
	struct opnd *o;

	for (dry = 1; dry >= 0; dry--) {
		at_ = k;
		for (m = mi[n].prev; m && at_ > 0; m = mi[m].prev) {
			if (isjump((int)mi[m].op))
				return 0;
			if (!touches(m, r))
				continue;
			o = only(m, r);
			if (o == 0 || width((int)mi[m].op) == 0 || o->o != at_ - width((int)mi[m].op))
				return 0;
			at_ = o->o;
			if (!dry) {
				o->m = M_INC;
				o->o = 0;
			}
		}
		if (at_)
			return 0;
	}
	mdrop(b, n);
	return 1;
}

/* `sub $k,r` before an access (r), or for k < 0 `add $-k,r` before k(r) */
static int decrement(int b, int n, int r, int k)
{
	int m;
	struct opnd *o;

	for (m = mi[n].next; m; m = mi[m].next) {
		if (isjump((int)mi[m].op))
			return 0;
		if (touches(m, r))
			break;
	}
	if (m == 0 || (o = only(m, r)) == 0 || width((int)mi[m].op) != (k < 0 ? -k : k) || o->o != (k < 0 ? k : 0))
		return 0;
	o->m = k < 0 ? M_INC : M_DEC;	/* `add $k,r` before -k(r) is (r)+ */
	o->o = 0;
	mdrop(b, n);
	return 1;
}

/* 1 if the instruction i changes the register r. */
static int changes(struct mi *i, int r)
{
	int s_ = i->s.m & ~DEFER, d = i->d.m & ~DEFER;

	if (i->op == I_COPY || i->op == I_CLEAR)
		return 1;
	if (r < 2 && (i->op == I_JSR || i->op == I_DIV || i->op == I_ASHC || i->op == I_MULP))
		return 1;
	if ((s_ == M_INC || s_ == M_DEC) && (int)i->s.r == r)
		return 1;
	return (d == M_INC || d == M_DEC || i->d.m == M_REG && prop[i->op] & P_DW) && (int)i->d.r == r;
}

#define ISHOME(o) ((o)->m == M_MEM && (o)->r == B_HOME)

/* A value that went to its place in the frame, or came from there, is still in the register for the next instructions. */
static void inregisters(int b)
{
	struct opnd have[5], *o;	/* the place whose value is in the register, or M_NONE */
	struct mi *i;
	int n, k, r, next;

	for (r = 0; r < 5; r++)
		have[r].m = M_NONE;
	for (n = mfirst[b]; n; n = next) {
		i = &mi[n];
		next = i->next;
		for (k = 0; k < 2; k++) {
			o = k ? &i->d : &i->s;
			if ((o->m & ~DEFER) != M_MEM || o->r != B_HOME || !(o->m & DEFER) && (k && prop[i->op] & P_DW || width((int)i->op) != 2))
				continue;
			for (r = 0; r < 5; r++)
				if (have[r].m && have[r].o == o->o) {
					o->m = o->m & DEFER ? M_IDX : M_REG;
					o->r = r;
					o->o = o->s = 0;
					break;
				}
		}
		if (i->op == I_MOV && i->s.m == M_REG && same(&i->s, &i->d)) {
			mdrop(b, n);
			continue;
		}
		for (r = 0; r < 5; r++)
			if (changes(i, r) || have[r].m && prop[i->op] & P_DW && ISHOME(&i->d) && have[r].o == i->d.o)
				have[r].m = M_NONE;
		if (i->op == I_MOV && i->d.m == M_REG && i->d.r < 5 && ISHOME(&i->s))
			ocopy(&have[i->d.r], &i->s);
		else if (i->op == I_MOV && i->s.m == M_REG && i->s.r < 5 && ISHOME(&i->d))
			ocopy(&have[i->s.r], &i->d);
	}
}

/*
 * If the instruction p_ leaves the flags of its result in the register r of the floating point: 0, or P_NOV if V can be 1 then (an
 * overflow). -1: it does not.
 */
static int flagsof(struct mi *p_, int r)
{
	if (p_->d.m != M_REG || (int)p_->d.r != r)
		return -1;
	switch (p_->op) {
	case I_MOVF:		/* from a register, this is a store (stf), which leaves the flags as they were */
		return p_->s.m == M_REG ? -1 : 0;
	case I_CLRF: case I_NEGF: case I_MOVIF: case I_MOVOF:
		return 0;
	case I_ADDF: case I_SUBF: case I_MULF: case I_DIVF:
		return P_NOV;
	}
	return -1;
}

/* tstf behind the operation that gave the value. Between it and the jumps is only cfcc. */
static void testf(int b, int n)
{
	struct mi *i = &mi[n];
	int m, over;

	if (i->prev == 0 || i->d.m != M_REG || i->next == 0 || mi[i->next].op != I_CFCC)
		return;
	over = flagsof(&mi[i->prev], (int)i->d.r);
	if (over < 0)
		return;
	/* N is the sign. The other conditions also need V */
	for (m = mi[i->next].next; m && (mi[m].op == I_J || mi[m].op == I_JMP); m = mi[m].next)
		if (over && mi[m].op == I_J && (mi[m].x == LE || mi[m].x == GT))
			return;
	for (m = mi[i->next].next; m && (mi[m].op == I_J || mi[m].op == I_JMP); m = mi[m].next)
		if (mi[m].op == I_J && (mi[m].x == LT || mi[m].x == GE))
			mi[m].x = mi[m].x == LT ? MI : PL;
	mdrop(b, n);
}

static void pairs(int b)
{
	int n, next, q, m, k;
	struct mi *i, *p_;

	for (n = mfirst[b]; n; n = next) {
		next = mi[n].next;
		i = &mi[n];
		if ((i->op == I_ADD || i->op == I_SUB) && i->d.m == M_REG && i->s.m == M_IMM && i->s.s == 0) {
			k = i->op == I_ADD ? i->s.o : -i->s.o;
			if (i->x)
				continue;
			if (k > 0 && k <= 8 && increment(b, n, (int)i->d.r, k) || k >= -8 && k <= 8 && decrement(b, n, (int)i->d.r, -k))
				continue;
		}
	}
	for (n = mfirst[b]; n; n = next) {
		next = mi[n].next;
		i = &mi[n];
		if (i->op == I_TSTF)
			testf(b, n);
		if (i->op != I_TST)
			continue;
		/* N is the sign for a comparison with 0 */
		q = 0;		/* the flags of p_ are sufficient. P_NOV: if it leaves V 0; -1: never */
		for (m = i->next; m; m = mi[m].next)
			if (mi[m].op == I_J) {
				k = mi[m].x;
				if (k == LT || k == GE)
					mi[m].x = k == LT ? MI : PL;
				else if (k == LE || k == GT)
					q |= P_NOV;
				else if (k > NE)
					q = -1;
			} else if (mi[m].op != I_JMP)
				break;
		p_ = &mi[i->prev];
		/* `movb x,r; movb r,y; tst r` without another use of r is `movb x,y` */
		k = p_->prev;
		if (i->x && k && i->d.m == M_REG && p_->op == I_MOVB && same(&p_->s, &i->d) && mi[k].op == I_MOVB && same(&mi[k].d, &i->d) &&
		    q == 0) {
			ocopy(&p_->s, &mi[k].s);
			mdrop(b, k);
			mdrop(b, n);
			continue;
		}
		if (i->prev == 0 || !(prop[p_->op] & P_CC) || p_->op == I_MOVB && p_->d.m != M_REG)
			continue;
		if (!(same(&p_->d, &i->d) || p_->op == I_MOV && same(&p_->s, &i->d)) || p_->d.m == M_PUSH || i->d.m == M_INC || i->d.m == M_DEC)
			continue;
		/* `mov (r4),r4` changes what (r4) is */
		if (p_->d.m == M_REG && i->d.m != M_REG && hasreg(&i->d, (int)p_->d.r))
			continue;
		if (p_->d.m == M_REG && i->d.m == M_REG && !same(&p_->d, &i->d) && !same(&p_->s, &i->d))
			continue;
		if (q == 0 || q == P_NOV && prop[p_->op] & P_NOV)
			mdrop(b, n);
	}
}

/* ---- The text ---- */

static int registers(void)	/* the bytes of the registers that a function without a frame keeps */
{
	return (saved & 4) / 2 + (saved & 8) / 4 + (saved & 16) / 8;
}

/* The same place from sp on. The variables are from -frame(r5) on. */
static int distance(int k)
{
	return depth + (k > 0 ? k - 2 + registers() + fixed : k + fixed + 8);
}

/* The bytes that the instruction i puts on the stack or takes from it with one operand. */
static int stacked(struct mi *i)
{
	switch (i->op) {
	case I_MOVF:
		return 8;
	case I_MOVOF: case I_MOVFO:
		return 4;
	case I_MOVIF: case I_MOVFI:
		return wide ? 4 : 2;
	}
	return 2;
}

static int size_;		/* that of the instruction that put() prints */

static void sym_(char *s)	/* as symbol() of asm.c, but without memory */
{
	s = PLAINNAME(s);
	puttext(*s == '.' ? "LD" : "_");
	puttext(*s == '.' ? s + 1 : s);
}

static void digits(unsigned u)
{
	if (u > 9)
		digits(u / 10);
	putop('0' + u % 10);
}

static void number_(int k)
{
	if (k < 0) {
		putop('-');
		k = -k;
	}
	digits((u16)k);
	putop('.');
}

static void plus(int k)
{
	putop('+');
	number_(k);
}

/* The text, with n in the place of each '%' */
static void say(char *f, int n)
{
	for (; *f; f++)
		if (*f == '%')
			digits(n);
		else
			putop(*f);
}

static void around(int r)
{
	putop('(');
	putop('r');
	putop('0' + r);
	putop(')');
}

static void atframe(int k)	/* a distance from r5 with the frame of csv */
{
	if (bare)
		k = distance(k);
	if (!bare || k)
		number_(k);
	puttext(bare ? "(sp)" : "(r5)");
}

static void operand(struct opnd *o)
{
	int k = o->o, m = o->m & ~DEFER;

	if (o->m & DEFER)
		putop(m == M_REG ? '(' : '*');
	switch (m) {
	case M_REG:
		putop('r');
		putop('0' + (o->r & 7));
		if (o->m & DEFER)
			putop(')');
		return;
	case M_IMM:
		putop('$');
		if (o->s) {
			sym_(syms[o->s]);
			if (k)
				plus(k);
		} else
			number_(k);
		return;
	case M_MEM:
		if (o->r == B_SYM) {
			if (o->s == 0) {
				puttext("*$");
				number_(k);
			} else {
				sym_(syms[o->s]);
				if (k)
					plus(k);
			}
		} else if (o->r == B_CON) {
			say("LK%", number);
			plus(8 * o->s - 8 + k);	/* there is no constant 0 */
		} else if (o->r == B_RET) {
			say("LS%", fnumber);
			plus(k);
		} else
			atframe(o->r == B_ARG ? k + 4 : o->r == B_SLOT ? k - (int)sl[o->s].size : k);
		return;
	case M_IDX:
		if (o->s) {
			sym_(syms[o->s]);
			plus(k);
		} else if (k)
			number_(k);
		around(o->r);
		return;
	case M_INC:
		around(o->r);
		putop('+');
		return;
	case M_DEC:
		putop('-');
		around(o->r);
		return;
	case M_PUSH:
		puttext("-(sp)");
		depth += size_;
		return;
	case M_POP:
		puttext("(sp)+");
		depth -= size_;
		return;
	case M_TOP:
		puttext("(sp)");
	}
}

static char *names[] = {
	"", "mov", "movb", "clr", "clrb", "add", "sub", "bis", "bisb", "bic", "bicb", "xor", "cmp", "cmpb", "bit", "bitb", "tst", "tstb",
	"asl", "aslb", "asr", "rol", "ror", "neg", "negb", "com", "comb", "swab", "inc", "incb", "dec", "decb", "adc", "sbc", "clc", "sxt",
	"mul", "mul", "div", "ashc", "ash", "", "jsr", "", "", "jbr", "", "jmp\tcret", "", "", "", "movf", "clrf", "addf", "subf", "mulf", "divf",
	"negf", "cmpf", "tstf", "cfcc", "movof", "movfo", "movif", "movfi", "setl", "seti", "sob", ""
};
static char *jumps[] = {"jeq", "jne", "jlt", "jle", "jgt", "jge", "jlo", "jlos", "jhi", "jhis", "jmi", "jpl"};

static void line(char *op, struct opnd *s, struct opnd *d)
{
	puttext(op);
	putop('\t');
	if (s && s->m) {
		operand(s);
		putop(',');
	}
	operand(d);
	putop('\n');
}

static void stackpointer(int n)
{
	if (n == 2)
		puttext("tst\t(sp)+\n");
	else if (n == 4)
		puttext("cmp\t(sp)+,(sp)+\n");
	else if (n == -2)
		puttext("tst\t-(sp)\n");
	else if (n == -4)
		/* not `sub`: the kernel makes the stack longer only for an access at sp, and (sp)+ is not at sp behind it */
		puttext("cmp\t-(sp),-(sp)\n");
	else if (n < 0)
		say("sub\t$%.,sp\n", -n);
	else if (n)
		say("add\t$%.,sp\n", n);
}

static void leave(void)
{
	int k;
	static int end;			/* the function that has this label already */

	if (!bare) {
		puttext("jmp\tcret\n");
		return;
	}
	if (end == number) {
		say("jbr\tLE%\n", number);
		return;
	}
	if (registers() + (fixed ? 2 : 0) > 2) {
		end = number;
		say("LE%:", number);
	}
	stackpointer(fixed);
	for (k = 4; k >= 2; k--)
		if (saved >> k & 1)
			say("mov\t(sp)+,r%\n", k);
	puttext("rts\tpc\n");
}

static void place_(int x)		/* a place of the pieces */
{
	if (x > xhighest)
		xhighest = x;
	say("LX%", xbase + x);
}

static void label(int b)
{
	if (isout(b))
		place_(mi[mfirst[b]].d.o);
	else
		say("LM%", base + b);
}

static void lea(struct mi *i)
{
	int k;

	k = i->s.r == B_ARG ? i->s.o + 4 : i->s.r == B_SLOT ? i->s.o - (int)sl[i->s.s].size : i->s.o;
	if (i->s.r == B_RET) {
		say("mov\t$LS%,", fnumber);
		operand(&i->d);
		putop('\n');
		return;
	}
	if (bare)
		k = distance(k);
	if (bare && i->d.m == M_PUSH) {
		/* `mov sp,-(sp)` is not the same on all PDP-11 */
		puttext("tst\t-(sp)\n");
		depth += 2;
		k += 2;
		i->d.m = M_TOP;
	}
	puttext(bare ? "mov\tsp," : "mov\tr5,");
	operand(&i->d);
	if (i->d.m == M_PUSH)
		i->d.m = M_TOP;
	say(k < 0 ? "\nsub\t$%.," : "\nadd\t$%.,", k < 0 ? -k : k);
	operand(&i->d);
	putop('\n');
}

static void jsr(struct mi *i)
{
	if (i->s.m == M_IMM && i->s.s) {
		char *s = syms[i->s.s];

		if (*s == '"') {
			puttext(s + 1);	/* asm */
			putop('\n');
			return;
		}
		puttext("jsr\tpc,");
		if (*s == '~')
			puttext(s + 1);
		else
			sym_(s);
		putop('\n');
		return;
	}
	puttext("jsr\tpc,");
	if (i->s.m == M_IMM) {
		puttext("*$");
		number_(i->s.o);
	} else if (i->s.m == M_REG)
		around(i->s.r);
	else {
		i->s.m |= DEFER;
		operand(&i->s);
	}
	putop('\n');
}

static int byconstant(struct mi *i)	/* I_ADD and I_SUB: 1 if there is a better instruction, and it is done */
{
	int op = i->op, k;

	if (i->s.m == M_IMM && i->s.s == 0 && i->x == 0) {
		k = op == I_ADD ? i->s.o : -i->s.o;
		if (k == 1 || k == -1) {
			line(k == 1 ? "inc" : "dec", (struct opnd *)0, &i->d);
			return 1;
		}
		if (k < 0 && k != -32767 - 1) {
			i->s.o = -k;
			line("sub", &i->s, &i->d);
			return 1;
		}
		if (op == I_SUB) {
			i->s.o = k;
			line("add", &i->s, &i->d);
			return 1;
		}
	}
	return 0;
}

/*
 * A line of the source, for kas -g. It must be a line of its own, but a label must not: tails.c looks at both. So the mark waits if
 * a label is there already.
 */
static u16 shown;

static void mark(int n)
{
	if (linelist && linelist[n] && linelist[n] != shown && linestart()) {
		puttext("/#");
		digits(shown = linelist[n]);
		putop('\n');
	}
}

static void put(int n)
{
	struct mi *i = &mi[n], *p_ = &mi[i->prev];
	int op = i->op, k;

	size_ = stacked(i);
	switch (op) {
	case I_NOP:
		return;
	case I_MOV:
		if (isnumber(&i->s, 0)) {
			line("clr", (struct opnd *)0, &i->d);
			return;
		}
		if (i->s.m == M_PUSH || same(&i->s, &i->d) && i->s.m == M_REG)
			return;
		break;
	case I_MOVB:
		if (isnumber(&i->s, 0)) {
			line(i->d.m == M_REG ? "clr" : "clrb", (struct opnd *)0, &i->d);
			return;
		}
		break;
	case I_MOVF:
		if (i->s.m == M_IMM && (i->s.o & 077600) == 0) {
			line("clrf", (struct opnd *)0, &i->d);
			return;
		}
		if (i->s.m == M_REG && i->d.m == M_REG && i->d.r >= 12) {
			line("movf", &i->s, &i->d);
			return;
		}
		break;
	case I_ADD:
	case I_SUB:
		if (byconstant(i))
			return;
		break;
	case I_EXT:
		if (!(i->prev && prop[p_->op] & P_CC && same(&p_->d, &i->s) && (p_->op != I_MOVB || p_->d.m == M_REG)))
			line("tst", (struct opnd *)0, &i->s);
		line("sxt", (struct opnd *)0, &i->d);
		return;
	case I_LEA:
		lea(i);
		return;
	case I_JSR:
		jsr(i);
		return;
	case I_ADDSP:
		stackpointer(i->s.o);
		depth -= i->s.o;
		return;
	case I_J:
		puttext(jumps[i->x]);
		putop('\t');
		label(i->d.o);
		putop('\n');
		return;
	case I_JMP:
		puttext("jbr\t");
		label(i->d.o);
		putop('\n');
		return;
	case I_JX:
		puttext("jbr\t");
		place_(i->d.o);
		putop('\n');
		return;
	case I_SOB:
		say("sob\tr%,", i->s.r);
		say("LM%\n", base + i->d.o);
		return;
	case I_SWITCH:
		ntables++;
		say("asl\tr%\njmp\t*", i->s.r);
		say("LT%", ntables);
		say("(r%)\n.data\n.even\n", i->s.r);
		say("LT%:", ntables);
		for (k = 1; k <= pool[i->d.o]; k++)
			label(pool[i->d.o + k]), putop('\n');
		puttext(".text\n");
		return;
	case I_COPY:
	case I_CLEAR:
		say(op == I_COPY ? "1:mov\t(r1)+,(r0)+\nsob\tr%,1b\n" : "1:clr\t(r0)+\nsob\tr%,1b\n", i->s.r);
		if (i->x)
			puttext(op == I_COPY ? "movb\t(r1)+,(r0)+\n" : "clrb\t(r0)+\n");
		return;
	case I_MOVSP:
		puttext("mov\tsp,");
		operand(&i->d);
		putop('\n');
		return;
	case I_RET:
		leave();
		return;
	case I_SETL: case I_SETI:
		wide = op == I_SETL;
		/* fall through */
	case I_CLC: case I_CFCC:
		puttext(names[op]);
		putop('\n');
		return;
	}
	line(names[op], &i->s, &i->d);
}

static int words(int n)		/* the most words that an instruction can need */
{
	struct mi *i = &mi[n];
	int k = 1, j;
	struct opnd *o;

	if (i->op == I_J)
		return 3;
	if (i->op == I_RET)
		return 8;
	if (i->op == I_JMP || i->op == I_JX)
		return 2;
	if (i->op == I_COPY || i->op == I_LEA || i->op == I_SWITCH)
		return 5;
	if (i->op == I_EXT)
		k = 2;
	for (j = 0; j < 2; j++) {
		o = j ? &i->d : &i->s;
		if (o->m == M_IMM || (o->m & ~DEFER) == M_MEM || o->m == (M_IDX | DEFER) || o->m == M_IDX && (o->s || o->o))
			k++;
	}
	return k;
}

/* `dec r` and a jump back to a near block, if r is not 0 */
static void counted(int b, int n, int far_)
{
	struct mi *i = &mi[n], *p_ = &mi[i->prev];

	if (i->x != NE || i->prev == 0 || p_->d.m != M_REG || (int)p_->d.r > 4 || far_ > 60 || far_ < 0)
		return;
	if (!(p_->op == I_ADD && isnumber(&p_->s, -1) || p_->op == I_SUB && isnumber(&p_->s, 1)))
		return;
	i->op = I_SOB;
	i->s.m = M_REG;
	i->s.r = p_->d.r;
	mdrop(b, (int)i->prev);
}

static void prepare(void)	/* the places of the variables, and if the function needs constants */
{
	int k, n, j;
	struct opnd *o;

	for (k = nshared; k < nsl; k++)
		sl[k].fl = 0;
	reach[0] = reach[1] = 0;
	for (k = 0; k < norder; k++)
		for (n = mfirst[order_[k]]; n; n = mi[n].next) {
			if (mi[n].op >= I_MOVF && mi[n].op <= I_SETI)
				reach[1] = 1;
			for (j = 0; j < 2; j++) {
				o = j ? &mi[n].d : &mi[n].s;
				if ((o->m & ~DEFER) != M_MEM)
					continue;
				if (o->r == B_SLOT && (int)o->s >= nshared && sl[o->s].fl == 0) {
					sl[o->s].fl = 1;
					frame += (sl[o->s].size + 1) & ~1;
					sl[o->s].size = frame;
				} else if (o->r == B_CON)
					reach[0] = 1;
			}
		}
}

/*
 * A bit for each name whose address this file takes. Two names can have the same one: then a function has a frame that it does not
 * need.
 */
static u8 taken[256];

static u8 *bitof(char *name, int *mask)
{
	u16 h = 0;

	while (*name)
		h = h * 31 + *name++;
	*mask = 1 << (h & 7);
	return &taken[h >> 3 & 255];
}

static void take(char *name, int c)
{
	int mask;
	u8 *p = bitof(name, &mask);

	if (c >= X_PLAIN ? c != X_FUNC && c != X_SEES && c != X_OWN : c >> 3 != X_CALL)
		*p |= mask;
}

/*
 * If a pointer can call this function. The caller can then be in an overlay. After a call of another overlay, only cret maps that of
 * the caller again, with the number in the frame of csv. The address can also be behind the function in the file, so this reads
 * the whole file, one time.
 */
static int bypointer(char *name)
{
	static int known;
	int c, mask;
	i32 here = place();
	u8 *p;

	if (!known) {
		known = 1;
		goback((i32)0);
		onname = take;
		while ((c = next()) != X_EOF)
			skip(c);
		onname = 0;
		goback(here);
	}
	p = bitof(name, &mask);
	return *p & mask;
}

/* If the function can be without the frame of csv: `bare`, `saved` and `fixed`. */
static void frameless(char *name)
{
	int k, n, j;
	struct opnd *o;
	struct mi *i;
	char *s;

	bare = saved = fixed = depth = wide = 0;
	if (isglobal && ownabi != 1 || profile || piece)
		return;
	for (k = 0; k < norder; k++) {
		for (n = mfirst[order_[k]]; n; n = i->next) {
			i = &mi[n];
			if (depth && (i->op == I_J || i->op == I_JMP || i->op == I_SOB || i->op == I_SWITCH || i->op == I_RET))
				return;
			if (i->op == I_SETL || i->op == I_SETI)
				wide = i->op == I_SETL;
			if (i->op == I_ADDSP)
				depth -= i->s.o;
			if (i->op == I_JSR && i->s.m == M_IMM && i->s.s) {
				s = syms[i->s.s];
				/* a line for the assembler can use r5 for an argument */
				if (*s == '"' || strcmp(s, "setjmp") == 0 || strcmp(s, "_setjmp") == 0 || strcmp(s, "sigsetjmp") == 0 || strcmp(s, "alloca") == 0)
					return;
			}
			for (j = 0; j < 2; j++) {
				o = j ? &i->d : &i->s;
				if (o->m == M_PUSH && !(i->op == I_MOV && j == 0))
					depth += stacked(i);
				else if (o->m == M_POP)
					depth -= stacked(i);
				else if (o->m == M_TOP)
					fixed = 2;
				else if ((o->m & ~DEFER) >= M_IDX || (o->m & ~DEFER) == M_REG || i->op == I_SOB || i->op == I_SWITCH || i->op == I_COPY || i->op == I_CLEAR)
					if (o->r >= 2 && o->r <= 4)
						saved |= 1 << o->r;
			}
		}
		if (depth)
			return;
	}
	fixed += frame - 8;
	wide = 0;
	bare = ownabi || saved == 0 && !bypointer(name);
	/* csv and cret have 8 bytes for any number of registers, but csv does not keep arguments in registers */
	if (tight && !argregs && (saved & saved - 1 || saved && fixed))
		bare = 0;
}

static void enter(char *name)
{
	int k;

	/* as cc: the second label is for the debuggers. ld changes the first one for a function in an overlay */
	puttext(".even\n");
	sym_(name);
	puttext(":~~");
	puttext(PLAINNAME(name));
	putop(':');
	if (!bare) {
		if (argregs)
			puttext(ownframe);
		else
			puttext("jsr\tr5,csv\n");
		if (profile) {
			puttext(mcount1);
			sym_(name);
			puttext(mcount2);
		}
		if (piece) {
			say("sub\t$LV%,sp\n", fnumber);
			for (k = 0; k < argregs; k++)
				say(k ? "mov\tr1,-%.(r5)\n" : "mov\tr0,-%.(r5)\n", argplace - 2 * k);
		}
		else
			stackpointer(-(frame - 8));
		return;
	}
	for (k = 2; k <= 4; k++)
		if (saved >> k & 1)
			say("mov\tr%,-(sp)\n", k);
	stackpointer(-fixed);
}

static void bss(int n, int size)	/* the place for the results that are structures */
{
	say(".bss\n.even\nLS%:", n);
	say(".=.+%.\n", size + 1 & ~1);
}

/* The jumps from other pieces to blocks that only leave this one. */
static void stubs(int targets, int from)
{
	int k;

	for (k = from; k <= pool[targets]; k++)
		if (isout(pool[targets + k])) {
			place_(pool[entries + 2 * k - 1]);
			puttext(":jbr\t");
			label(pool[targets + k]);
			putop('\n');
		}
}

/* name: 0 for the second piece of a function and those behind it. */
void emit(char *name)
{
	int k, n, b, next, at_, m, depth, targets = 0;
	static u16 *start;

	if (order_ == 0) {
		order_ = (u16 *)table(maxbl, 2);
		start = (u16 *)table(maxbl, 2);
	}
	for (b = 1; b; b = bl[b].next)
		if (mfirst[b]) {
			inregisters(b);
			pairs(b);
		}
	layout();
	at_ = 0;
	for (b = 0; b < nbl; b++)
		start[b] = 0;
	for (k = 0; k < norder; k++) {
		b = order_[k];
		next = k + 1 < norder ? order_[k + 1] : 0;
		start[b] = at_ + 1;
		n = mlast[b];
		if (mi[n].op == I_JMP) {
			m = mi[n].prev;
			if (m && mi[m].op == I_J && mi[m].d.o == next) {
				mi[m].x = opposite((int)mi[m].x);
				mi[m].d.o = mi[n].d.o;
				mdrop(b, n);
			} else if (mi[n].d.o == next)
				mdrop(b, n);
		}
		for (n = mfirst[b]; n; n = m) {
			m = mi[n].next;
			if (mi[n].op == I_J) {
				for (next = 0; next <= k && order_[next] != (u16)mi[n].d.o; next++)
					;
				if (next <= k)
					counted(b, n, at_ + 1 - (int)start[mi[n].d.o] + 1);
			}
			at_ += words(n);
		}
	}
	prepare();
	/* now start[b] is 0 for the target of a jump */
	for (k = 0; k < norder; k++)
		for (n = mfirst[order_[k]]; n; n = mi[n].next)
			if (mi[n].op == I_J || mi[n].op == I_JMP || mi[n].op == I_SOB)
				start[mi[n].d.o] = 0;
			else if (mi[n].op == I_SWITCH)
				for (m = 1; m <= pool[mi[n].d.o]; m++)
					start[pool[mi[n].d.o + m]] = 0;
	number++;
	base = highest;
	putop(X_TEXT);
	putop(reach[1]);
	puttext(".text\n");
	shown = 0;
	if (name) {
		mark(1);
		if (argregs && shown)		/* this function has lines */
			say("/#r%\n", argregs);
		fnumber = number;
		frameless(name);
		enter(name);
	}
	k = 0;
	if (piece) {
		/* block 1 is not in the text */
		k = 1;
		targets = mi[mlast[1]].d.o;
		b = order_[norder - 1];
		n = mlast[b];
		if (isout(pool[targets + 1]))
			stubs(targets, 1);
		else {
			/* the next piece is behind this one */
			m = mi[n].op == I_JMP && isout(mi[n].d.o) ? mfirst[mi[n].d.o] : n;
			if (norder > 1 && mi[m].op == I_JX && mi[m].d.o == pool[entries + 1] + 1) {
				for (m = 2; m <= pool[targets] && !isout(pool[targets + m]); m++)
					;
				if (m > pool[targets])
					mdrop(b, n);
			}
		}
	}
	for (depth = 0; k < norder; k++) {
		b = order_[k];
		if (mline && mfirst[b])
			mark((int)mline[mfirst[b]]);
		if ((int)bl[b].depth != depth)
			/* for tails.c. Labels can be in front of this. */
			say("\n=%\n", depth = bl[b].depth);
		for (n = 1; targets && n <= pool[targets]; n++)
			if (pool[targets + n] == b) {
				place_(pool[entries + 2 * n - 1]);
				puttext(":\n");
			}
		if (start[b] == 0)
			say("LM%:", base + b);
		for (n = mfirst[b]; n; n = mi[n].next) {
			if (mline)
				mark((int)mline[n]);
			put(n);
		}
	}
	if (targets && !isout(pool[targets + 1]))
		stubs(targets, 2);
	highest += nbl;
	if (reach[0]) {
		say(".data\n.even\nLK%:", number);
		for (k = 1; k < ndcon; k++)
			for (n = 0; n < 4; n++) {
				number_(dcon[k][n]);
				putop('\n');
			}
	}
	if (sl[0].size && !piece)
		bss(number, (int)sl[0].size);
	puttext("=\n");
}

static void code(char *name)
{
	findorder();
	dominators();
	loopdepth();
	select_();
	allocate();
	emit(name);
}

/* The variables of all pieces are first in the frame. Its size is not known before the last piece. */
static void allpieces(char *name)
{
	int k, most = 0, shared, area = 0;

	argplace = frame += 2 * argregs;
	for (k = 1; k < nshared; k++)
		if (sl[k].fl & INREG)
			fixedregs |= 1 << sl[k].size;
		else {
			frame += (sl[k].size + 1) & ~1;
			sl[k].size = frame;
		}
	shared = frame;
	for (;;) {
		code(name);
		if (frame > most)
			most = frame;
		if ((int)sl[0].size > area)
			area = sl[0].size;
		if (waiting == 0)
			break;
		name = 0;
		release();
		readfunction(name);
		frame = shared;
	}
	putop(X_TEXT);
	putop(0);
	say("LV%=", fnumber);
	say("%.\n", most - 8);
	if (area)
		bss(fnumber, area);
	puttext("=\n");
	xbase += xhighest + 1;
	xhighest = 0;
}

void function(char *name)
{
	frame = 8;
	fixedregs = 0;
	argregs = INREGS(name);
	if (piece)
		allpieces(name);
	else
		code(name);
}

int main(int argc, char **argv)
{
	maxin = 500;
	maxread = 490;
	maxbl = 200;
	worksize = 19000;
	maxpool = 1100;
	options(argc, argv);
	homes = (struct opnd *)table(MAXHOME, (int)sizeof(struct opnd));
	filter();
	return 0;
}
