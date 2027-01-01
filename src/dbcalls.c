/*
 * kdb: the calls that wait. A function of cc has the frame of csv, in which R5 points to the old R5, with the return address and
 * the arguments above it, and the overlay of the caller below it. For the others, the code says how much the stack has above the
 * return address: each instruction changes SP by a number, and all ways to an instruction give the same depth.
 */
#include "kdb.h"

/* The distance from SP and from R5 up to the return address. */
struct depth {
	u16 sp, r5;
	u8 known;
};
#define KNOWNSP 1
#define KNOWNR5 2
#define KEPT 4			/* R5 is still that of the caller */
#define LONGS 8			/* the integers of the floating point instructions have 32 bits */

#define MOST 250		/* places in a function to which something jumps */
static struct block {
	u16 at;
	struct depth d;
	u8 done;
} blocks[MOST];
static int nblocks;
static struct place fn;		/* the function, with the next word of the code */
static u16 last;		/* its end */
static struct depth d;		/* at the instruction */

static u16 nextword(void)
{
	u16 word;

	if (!code(&fn, &word))
		word = 0;
	fn.at += 2;
	return word;
}

static void both(struct depth *a, struct depth *b)	/* what two ways have in common */
{
	a->known &= b->known | LONGS;
	if (a->sp != b->sp)
		a->known &= ~KNOWNSP;
	if (a->r5 != b->r5)
		a->known &= ~KNOWNR5;
}

static void jumps(u16 to)
{
	struct block *b;
	struct depth old;

	if (to & 1 || to < fstart.at || to >= last)
		return;
	for (b = blocks; b < blocks + nblocks && b->at != to; b++)
		;
	if (b == blocks + MOST)
		return;
	if (b == blocks + nblocks) {
		nblocks++;
		b->at = to;
		b->d = d;
		b->done = 0;
		return;
	}
	old = b->d;
	both(&b->d, &d);
	if (b->d.known != old.known)
		b->done = 0;
}

static void set(int r, int some, u16 distance)
{
	int bit = r == 5 ? KNOWNR5 : KNOWNSP;

	if (r == 5) {
		d.known &= ~KEPT;
		d.r5 = distance;
	} else if (r == SP)
		d.sp = distance;
	else
		return;
	if (some)
		d.known |= bit;
	else
		d.known &= ~bit;
}

static void add(int r, int n)
{
	u16 distance;

	if (r != 5 && r != SP)
		return;
	distance = (r == 5 ? d.r5 : d.sp) - n;
	/* above the return address: some functions of the assembler take it from the stack */
	set(r, d.known & (r == 5 ? KNOWNR5 : KNOWNSP) && distance < 0100000, distance);
}

enum { O_REG, O_NUMBER, O_ADDRESS, O_TABLE, O_OTHER };
static u16 value;		/* of the last operand: the register, the number or the address */

static int operand(int spec, int size)
{
	int mode = spec >> 3 & 7, r = spec & 7, n;

	value = r;
	if (mode == 0)
		return O_REG;
	if (mode >= 6 || r == PC && (mode == 2 || mode == 3)) {
		value = nextword();
		if (r != PC)
			return mode == 7 ? O_TABLE : O_OTHER;
		if (mode == 6)
			value += fn.at;
		return mode == 2 ? O_NUMBER : mode == 7 ? O_OTHER : O_ADDRESS;
	}
	if (mode >= 2) {
		n = mode & 1 || r == SP && size < 2 ? 2 : size;
		add(r, mode < 4 ? n : -n);
	}
	return O_OTHER;
}

static void writes(int kind)
{
	if (kind == O_REG)
		set((int)value, 0, (u16)0);
}

/* One instruction. 0: the next one in the memory does not follow. */
static int instruction(void)
{
	u16 w = nextword(), from, at;
	int op = w >> 12 & 7, r = w >> 6 & 7, k, size;
	struct depth old;

	if (op >= 1 && op <= 6) {
		size = w >> 15 && op != 6 ? 1 : 2;
		k = operand((int)(w >> 6), size);
		from = value;
		size = operand((int)w, size);
		if (op == 2 || op == 3)
			return 1;			/* CMP and BIT */
		if (w >> 12 == 1 && k == O_REG && size == O_REG) {
			if (from == 5)
				set((int)value, d.known & KNOWNR5, d.r5);
			else
				set((int)value, from == SP && d.known & KNOWNSP, d.sp);
		} else if (op == 6 && k == O_NUMBER && size == O_REG)
			add((int)value, w >> 15 ? -(int)from : (int)from);
		else
			writes(size);
		return 1;
	}
	if (op == 7 && w >> 15 == 0) {
		k = w >> 9 & 7;
		if (k == 7) {				/* SOB */
			set(r, 0, (u16)0);
			jumps((u16)(fn.at - 2 * (w & 077)));
			return 1;
		}
		size = operand((int)w, 2);
		if (k == 4)
			writes(size);			/* XOR */
		else {
			set(r, 0, (u16)0);
			if (k != 2)
				set(r | 1, 0, (u16)0);
		}
		return 1;
	}
	if (op == 7) {
		k = w >> 8 & 017;
		if (k == 0) {
			if (w == 0170002)
				d.known &= ~LONGS;
			else if (w == 0170012)
				d.known |= LONGS;
			if (w & 0300) {
				size = operand((int)w, r == 3 ? 4 : 2);
				if (r != 1)
					writes(size);
			}
		} else if (k == 1)
			operand((int)w, 8);
		else {
			size = k == 014 || k == 017 || (k == 013 || k == 016) && d.known & LONGS ? 4 : 8;
			if (size == 8 && (k == 012 || k == 013 || k == 015 || k == 016))
				size = 2;
			size = operand((int)w, size);
			if (k == 012 || k == 013)
				writes(size);
		}
		return 1;
	}
	w &= 0107777;
	k = w >> 6;
	if ((w & 07777) < 04000 && w >= 0400 && (w < 04000 || w >> 15)) {
		at = fn.at + 2 * (char)(w & 0377);
		jumps(at);
		return w >> 8 != 1;			/* BR */
	}
	if (w >> 9 == 04) {				/* JSR */
		operand((int)w, 2);
		return r == PC;
	}
	if (w < 010)
		return w != 0 && w != 2 && w != 6;	/* HALT, RTI, RTT */
	if (k == 1) {					/* JMP */
		size = operand((int)w, 2);
		if (size == O_ADDRESS)
			jumps(value);
		else if (size == O_TABLE)		/* a switch */
			for (old = d, at = value; peek(at, &w) && !(w & 1) && w >= fstart.at && w < last && at - value < 2000; at += 2) {
				from = value;
				jumps(w);
				value = from;
				d = old;
			}
		return 0;
	}
	if (k == 2)
		return w >= 0230;			/* RTS */
	if (k == 3 || (w & 07700) >= 05000 && (w & 07700) <= 06700) {
		k = w >> 6 & 077;
		if (w >> 15 && k == 064)
			return 1;
		if (k == 064)
			return 0;			/* MARK */
		if (k == 065)				/* MFPI */
			operand((int)w, 2), add(SP, -2);
		else {
			if (k == 066)
				add(SP, 2);
			size = operand((int)w, w >> 15 ? 1 : 2);
			if (k != 057)
				writes(size);
		}
	}
	return 1;
}

#define CSV(w) ((w) == 004567 || (w) == 004537)

static int linked;		/* the stack has R5 and the overlay of the caller below the return address */

/* The depth at a place. */
static void depthat(struct place *p)
{
	struct block *b;
	char *name = function(p);
	struct depth found;
	u16 word, here = p->at;
	int some = 0, going;

	d.sp = d.r5 = 0;
	d.known = 0;
	linked = 0;
	if (name == 0)
		return;
	fn = fstart;
	last = fend;
	code(&fn, &word);
	d.known = KNOWNSP | KEPT;
	if (strcmp(name, "cret") == 0) {
		d.known = KNOWNR5;
		d.r5 = 2;
		linked = 1;
	} else if (strcmp(name, "csv") == 0 || strncmp(name, "ovhndlr", 7) == 0) {
		d.sp = 2;
		linked = 1;
	} else if (CSV(word)) {
		if (here >= fn.at + 4) {
			linked = 1;
			d.known = KNOWNR5;
			d.r5 = 2;
		}
		return;
	}
	nblocks = 0;
	jumps(fn.at);
	while (b = blocks, 1) {
		while (b < blocks + nblocks && b->done)
			b++;
		if (b == blocks + nblocks)
			break;
		b->done = 1;
		d = b->d;
		fn.at = b->at;
		for (going = 1; going && fn.at < last; ) {
			if (fn.at == here) {
				if (some)
					both(&found, &d);
				else
					found = d;
				some = 1;
			}
			going = instruction();
			/* the next place can have a block of its own */
			for (b = blocks; going && b < blocks + nblocks; b++)
				if (b->at == fn.at) {
					jumps(fn.at);
					going = 0;
				}
		}
	}
	d = found;
	if (!some)
		d.known = 0;
}

static int iscall(struct place *p)	/* JSR PC is before this place */
{
	struct place q;
	u16 word;

	q = *p;
	q.at -= 4;
	if (code(&q, &word) && word >> 6 == 0047)
		return 1;
	q.at += 2;
	return code(&q, &word) && word >> 6 == 0047;
}

/*
 * The words that the caller put on the stack. Behind the call, it removes them: TST (SP)+, CMP (SP)+,(SP)+ or ADD #N,SP. After
 * csv, the stack has a word for the last one.
 */
static int countwords(struct place *caller)
{
	struct place q;
	u16 w, n = 0;
	int k;

	q = *caller;
	if (code(&q, &w)) {
		if (w == 005726)
			n = 1;
		else if (w == 022626)
			n = 2;
		else if (w == 062706) {
			q.at += 2;
			if (code(&q, &n))
				n /= 2;
		}
	}
	k = function(caller) && code(&fstart, &w) && CSV(w);
	if (n)
		return n > 8 ? 8 : n + k;
	if (!k)
		return 0;
	/* without this, there is one if the instruction before the call writes it: MOV X,(SP) or CLR (SP) */
	q = *caller;
	q.at -= 4;
	if (!code(&q, &w) || w >> 6 != 0047)
		q.at += 2;
	for (k = 2; k <= 4; k += 2) {
		q.at -= 2;
		if (code(&q, &w) && ((w & 077777) == 005016 && k == 2 || (w & 070077) == 010016
		    && ((w >> 9 & 7) >= 6 || (w >> 6 & 7) == 7 && (w >> 9 & 7) >= 2) == (k == 4)))
			return 1;
	}
	return 0;
}

void firstcall(struct call *c)
{
	here(&c->place);
	c->sp = reg[SP];
	c->r5 = reg[5];
	c->after = c->args = 0;
	c->words = -1;
	c->missing = 0;
}

/*
 * The code of the library that calls a handler of a signal: the stack has the number of the signal, a code, and the address of the
 * context, with what the program did before (struct sigcontext).
 */
static int interrupted(struct call *c)
{
	u16 at, w[10];
	int k;

	if (!peek((u16)(c->sp + 4), &at))
		return 0;
	for (k = 0; k < 10; k++)
		if (!peek((u16)(at + 2 * k), &w[k]))
			return 0;
	c->sp = w[3];
	c->r5 = w[4];
	c->place.at = w[7];
	c->place.ov = ovbase && w[7] >= ovbase ? w[9] : 0;
	c->after = c->args = c->words = c->missing = 0;
	return 1;
}

/* The part for the network runs in the supervisor mode, and calls a function of the kernel with this place as its return address. */
static int fromnetwork(struct place *p)
{
	char *name = kernel ? function(p) : 0;

	return name && strcmp(name, "Kretu") == 0;
}

int nextcall(struct call *c)
{
	struct place caller;
	u16 at, r5 = c->r5, w, o;
	char *name;
	int way, good = 0;

	name = function(&c->place);
	if (name && strcmp(name, "sigtramp") == 0 && c->place.at != fstart.at)
		return interrupted(c);
	if (fromnetwork(&c->place)) {
		c->missing = 1;
		return 0;
	}
	depthat(&c->place);
	name = function(&c->place);
	c->missing = name && linked && *name != '_';		/* csv and cret run for another function */
	for (way = 0; way < 3 && !good; way++) {
		if (way == 0 ? !(d.known & KNOWNSP) : way == 1 && !(d.known & KNOWNR5))
			continue;
		at = way == 0 ? c->sp + d.sp : way == 1 ? c->r5 + d.r5 : c->r5 + 2;
		if (at & 1 || at < c->sp || !peek(at, &w))
			continue;
		if (way == 2)
			linked = c->missing = 1;
		caller.ov = c->place.ov ? c->place.ov : overlay;
		if (linked && (way || d.sp >= 4) && peek((u16)(at - 4), &o))
			caller.ov = o;
		caller.at = w;
		if (ovbase == 0 || w < ovbase)
			caller.ov = 0;
		good = iscall(&caller) || fromnetwork(&caller);
		if (good) {
			if (linked && !(way == 0 && d.sp == 0))
				peek((u16)(at - 2), &r5);
			else if (!(d.known & KEPT) && way == 0)
				r5 = 0;
		}
	}
	if (!good) {
		/* the code of the assembler at the start of a program has no caller */
		c->missing = name == 0 || *name == '_';
		return 0;
	}
	c->after = at + 2;
	c->args = at + 2;
	c->words = countwords(&caller);
	c->place = caller;
	c->sp = at + 2;
	c->r5 = r5;
	return 1;
}

static void arguments(struct call *c, int first)
{
	struct line l;
	struct type of;
	struct member m;
	i32 at = 0;
	int k = 0, local, shown = 0;
	u16 w;
	char *name = function(&c->place);

	if (!lineat(&c->place, &l))
		l.regs = 0;

	if (name && *name == '_' && nparts && findfunction(name + 1, fnumber, &of)) {
		while (at = nextvariable(at, &of, &m, &local))
			if (!local) {
				printf("%s%s=", shown++ ? ", " : "", m.name);
				m.place -= 2 * l.regs;
				if (m.place >= 0)
					showshort(&m.type, (u16)(c->args + m.place));
				else if (first && c->place.at == fstart.at)
					shownumber(&m.type, reg[m.place / 2 + l.regs]);
				else
					printf("?");	/* it came in a register, which can have something else now */
			}
		return;
	}
	for (k = 0; k < c->words && peek((u16)(c->args + 2 * k), &w); k++)
		printf("%s%s", k ? ", " : "", octal(w));
}

void backtrace_(void)
{
	struct call c, this;
	struct place p;
	int n, more = 1, missing;

	firstcall(&c);
	for (n = 0; more && n < 60; n++) {
		this = c;
		p = c.place;
		more = nextcall(&c);
		missing = c.missing;
		c.missing = 0;
		printf("%c%-2d %s  %s(", n == frame ? '>' : '#', n, octal(p.at), where(&p));
		this.args = c.args;
		this.words = c.words;
		if (more && !missing)
			arguments(&this, n == 0);
		if (n && p.at)
			p.at -= 2;		/* the call, and not what comes behind it */
		printf(")%s\n", linetext(&p));
		if (missing)
			printf(more ? "    a call can be missing here\n" : "    the calls before this one are not known\n");
	}
}
