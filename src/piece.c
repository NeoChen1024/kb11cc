/*
 * Large functions in pieces. Between two statements no value is alive, and the front end marks some of these places. A piece
 * is the text between two of them. A variable that a piece can read before it writes it is in the memory in all pieces; the
 * others become values, as in a small function.
 */
#include <setjmp.h>
#include "k2.h"

extern jmp_buf start;		/* ir.c */

#define MAXPIECE 60
int smallest = 120, largest = 360;	/* instructions in a piece */
#define MAXPLACE 2000		/* labels in a function */
#define MAXVAR (ARGINFO + ARGWORDS - 1)
static int cuts[MAXPIECE + 2];	/* the line behind each piece, and 0 for the last one */
static int npieces;

static int weight;			/* of an access here */
static int jumps_;			/* the function calls setjmp */

/* An access to a variable with the type t: 0 for one that is not a load or a store, and 1 for its address. */
static void access_(char *a, int t)
{
	struct slotinfo *i;
	int n, arg = *a == 'p', k;

	if (arg && t == 1)
		argalways = 1;
	if (*a != 's' && !arg)
		return;
	for (n = 0, a++; *a >= '0' && *a <= '9'; a++)
		n = n * 10 + *a - '0';
	if (arg) {
		n += atoi(*a == '+' ? a + 1 : a);
		if (n < 0 || n >= 2 * ARGWORDS)
			return;
		/* the words of a larger argument cannot be in registers */
		for (k = t == 'l' || t == 'f' ? 1 : t == 'd' || t == 0 ? 3 : 0; k > 0; k--)
			if (n / 2 + k < ARGWORDS)
				info[ARGINFO + n / 2 + k].fl |= MEMORY;
		i = &info[ARGINFO + n / 2];
		if (n & 1)
			i->fl |= MEMORY;
		a = "";
	} else
		i = &info[n];
	if (t == 1)
		i->fl |= MEMORY | TAKEN | ALWAYS;
	else if (t == 0 || *a || i->map && (int)i->map != t)
		i->fl |= MEMORY;
	i->map = t;		/* for now: the type of the accesses */
	i->uses = i->uses + weight > 30000 ? 30000 : i->uses + weight;
}

/* The first walk: the pieces, the variables, and the line of each label. */
static void divide(u16 *where)
{
	int n = 0, count = 0, best = 0, atbest = 0, depth = 0, k, n_;
	char *op, *a;

	places = weight = 1;
	npieces = jumps_ = 0;
	for (;;) {
		if (!getline_())
			fatal("a function without an end");
		n++;
		op = word();
		switch (op[1] ? 0 : op[0]) {
		case 'E':
			cuts[npieces++] = 0;
			return;
		case 'l':
			k = (int)num();
			if (k >= ARGINFO)
				giveup();
			info[k].size = (u16)num();
			info[k].t = *word();
			continue;
		case ':':
			k = (int)num();
			if (k >= MAXPLACE)
				giveup();
			where[k] = n;
			if (k >= places)
				places = k + 1;
			continue;
		case 'n':
			k = (int)num();
			n_ = (int)num();
			weight = n_ == 0 ? 1 : n_ == 1 ? 8 : 50;
			if (atbest < smallest || count >= smallest && k <= depth) {
				best = n;
				atbest = count;
				depth = k;
			}
			continue;
		}
		count += op[0] == 'k' ? 3 : 1;	/* the label of a case is often in another piece: this needs a block */
		if (count > largest) {
			if (best == 0 || npieces >= MAXPIECE)
				giveup();
			cuts[npieces++] = best;
			count -= atbest;
			best = atbest = 0;
		}
		if (strcmp(op, "cg") == 0) {
			word();
			word();
			a = word();
			jumps_ |= strcmp(a, "setjmp") == 0 || strcmp(a, "_setjmp") == 0 || strcmp(a, "sigsetjmp") == 0;
		} else if (op[0] == 'L' || op[0] == 'S') {
			a = word();
			access_(op[0] == 'L' ? word() : a, op[2] ? 0 : op[1]);
		} else if (strcmp(op, "la") == 0) {
			word();
			access_(word(), 1);
		} else if (op[0] == 'm' || strcmp(op, "pm") == 0 || strcmp(op, "rm") == 0) {
			access_(word(), 0);
			if (op[1] == 'c')
				access_(word(), 0);
		}
	}
}

static int numberof(int n)		/* the piece of a line */
{
	int k;

	for (k = 0; cuts[k] && cuts[k] < n; k++)
		;
	return k + 1;
}

/* The second walk: the labels to which another piece jumps. */
static void findentries(void)
{
	int n = 0, k = 1, l;
	char *op;

	for (;;) {
		getline_();
		if (++n == cuts[k - 1])
			k++;
		op = word();
		if (op[0] == 'E')
			return;
		if (strcmp(op, "br") == 0) {
			for (l = 0; l < 4; l++)
				word();
			l = (int)num();
			if (lab[l] != k)
				lab[l] |= ENTRY;
		} else if (strcmp(op, "sw") == 0 || op[0] == 'k')
			word();
		else if (strcmp(op, "jp"))
			continue;
		l = (int)num();
		if (lab[l] != k)
			lab[l] |= ENTRY;
	}
}

static void write_(void)
{
	findorder();
	writefunction((char *)0);
}

/* The variables with the most accesses of those that go from one piece to another one get registers. */
static void chooseregisters(void)
{
	int n, k;
	struct slotinfo *i;

	if (jumps_ || inmemory)
		return;
	for (n = 1; n <= MAXVAR; n++) {
		i = &info[n];
		if ((i->t != 'w' && i->t != 'b' && i->t != 'u') || i->uses < 6 || i->fl & MEMORY || (n < ARGINFO ? !(i->fl & ENTERS) : argalways))
			continue;
		if (inreg[0] == 0 || i->uses > info[inreg[0]].uses) {
			inreg[1] = inreg[0];
			inreg[0] = n;
		} else if (inreg[1] == 0 || i->uses > info[inreg[1]].uses)
			inreg[1] = n;
	}
	for (k = 0; k < NREG; k++)
		if (inreg[k])
			info[inreg[k]].fl = INREG;
}

int pieces(char *name)
{
	static int k, phase, line_, base, n;	/* longjmp() must not change these */
	static long from, at_;
	u16 *where;

	from = ftell(stdin);
	phase = 0;
	if (setjmp(start)) {
		if (phase == 0) {
			fseek(stdin, from, 0);
			piece = argalways = naming = 0;
			nshared = 1;
			worked_ = 0;
			return 0;
		}
		if (phase++ > 1)
			exit(3);	/* kb11cc runs this pass again, with another option */
		fseek(stdin, at_, 0);
	} else {
		getline_();
		workfree((unsigned)0);
		info = (struct slotinfo *)zeros(MAXVAR + 1, (int)sizeof(struct slotinfo));
		where = (u16 *)zeros(MAXPLACE, 2);
		lab = (u8 *)where;
		argalways = 0;
		divide(where);
		for (n = 1; n < places; n++)	/* each number is in the place of an older one */
			lab[n] = where[n] ? numberof((int)where[n]) : 0;
		lab[0] = 0;
		fseek(stdin, from, 0);
		getline_();
		findentries();
		worked_ = ((char *)&lab[places] - (char *)info + 7) & ~7;
		for (n = 1; n <= MAXVAR; n++) {
			if (n >= ARGINFO)
				info[n].t = info[n].map;
			if (info[n].t == 'm' || info[n].map && info[n].map != info[n].t)
				info[n].fl |= MEMORY;
			info[n].map = 0;
		}
		/* the variables that go from one piece to another one */
		fseek(stdin, from, 0);
		getline_();
		naming = 1;
		for (k = 0; k < NREG; k++)
			inreg[k] = 0;
		vbase = lines = 0;
		for (piece = 1; piece <= npieces; piece++) {
			cut = cuts[piece - 1];
			readfunction(name);
			vbase += nval;
			findorder();
			incoming();
			release();
		}
		naming = 0;
		chooseregisters();
		k = 1;
		for (n = 1; n <= MAXVAR; n++)
			if (info[n].fl & (n < ARGINFO ? MEMORY | ENTERS | INREG : INREG)) {
				if (k >= maxslot)
					giveup();
				sl[k].size = info[n].fl & INREG ? 2 : info[n].size;
				sl[k].t = info[n].fl & INREG ? 'w' : info[n].t;
				sl[k].fl = info[n].fl & ~ENTERS | MEMORY;
				info[n].map = k++;
			}
		nshared = k;
		fseek(stdin, from, 0);
		getline_();
		printf("F %s\n", name);
		for (n = 1; n < nshared; n++) {
			printf(sl[n].fl & ALWAYS ? "l %d %u %c a" : "l %d %u %c", n, sl[n].size, sl[n].t);
			for (k = 0; k < NREG; k++)
				if ((int)info[inreg[k]].map == n)
					printf(" %d", 4 - k);
			putchar('\n');
		}
		vbase = lines = 0;
		phase = 1;
		piece = 1;
	}
	for (; piece <= npieces; piece++) {
		cut = cuts[piece - 1];
		if (phase == 1) {
			at_ = ftell(stdin);
			line_ = lines;
			base = vbase;
			readfunction(name);
			optimize();
		} else {
			/* too large with functions in it, or for the optimizer: as it is */
			lines = line_;
			vbase = base;
			inlining = 2;
			readfunction(name);
			inlining = 1;
			findorder();
			leavessa();
		}
		vbase += nval;
		phase = 1;
		write_();
		release();
	}
	puts("E");
	piece = argalways = 0;
	nshared = 1;
	worked_ = 0;
	return 1;
}
