/* The function as items again, and the start of the optimizer. */
#include "k2.h"
#include "read.h"

char *pass = "k2";
static int numbers;
static int most;		/* instructions that the code generator can have */

static int value(int v)		/* its new number */
{
	if (v == 0)
		return 0;
	if (rep[v] == 0)
		rep[v] = ++numbers;
	return rep[v];
}

static void address(register struct ins *i)
{
	register char *s = i->ms ? syms[i->ms] : (char *)0;

	if (i->mk == 'v' && i->ms)
		putaddress('g', s, 0, i->mo, value((int)i->mb));
	else if (i->mk == 'p')
		putaddress('p', s, i->mo, 0, 0);
	else
		putaddress(i->mk, s, i->mk == 'v' ? value((int)i->mb) : (int)i->mb, i->mo, 0);
}

static void newline(register int n)
{
	static u16 last;

	if (n == 0)
		last = 0;
	else if (linelist[n] && linelist[n] != last) {
		putop(X_LINE);
		putnum((int)(last = linelist[n]));
	}
}

static void instruction(register int n)
{
	register struct ins *i = &in[n];
	register int k;
	int j;

	switch (i->op) {
	case NOP: case PHI:
		return;
	case UNDEF:
		putop(i->t == 'w' ? X_CW : i->t == 'l' ? X_CL : X_CD);
		putnum(value(n));
		if (i->t == 'd')
			for (k = 0; k < 8; k++)
				putop(0);
		else {
			putnum(0);
			if (i->t == 'l')
				putnum(0);
		}
		return;
	case CW:
		putop(X_CW);
		putnums(value(n), i->mo);
		return;
	case CL:
		putop(X_CL);
		putnums(value(n), i->x);
		putnum(i->mo);
		return;
	case CD:
		putop(X_CD);
		putnum(value(n));
		for (k = 0; k < 4; k++) {
			putop(dcon[i->x][k] & 0377);
			putop(dcon[i->x][k] >> 8 & 0377);
		}
		return;
	case LA:
		putop(X_LA);
		putnum(value(n));
		address(i);
		return;
	case LOAD:
		putop(TY(i->fl & VOLATILE ? X_LOADV : X_LOAD, i->t));
		putnum(value(n));
		address(i);
		return;
	case STORE:
		putop(TY(i->fl & VOLATILE ? X_STOREV : X_STORE, i->t));
		address(i);
		putnum(value((int)i->a));
		return;
	case COPY:
		putop(X_COPY);
		address(i);
		putaddress('v', (char *)0, value((int)i->a), 0, 0);
		putnum(i->x);
		return;
	case CLEAR: case PUSHM: case RETM:
		putop(i->op == CLEAR ? X_CLEAR : i->op == PUSHM ? X_PUSHM : X_RETM);
		address(i);
		putnum(i->x);
		return;
	case NEG: case COM: case MV:
		putop(TY(i->op == MV ? X_MV : i->op - ADD + X_ADD, i->t));
		k = value(i->op == MV ? (int)i->d : n);
		putnums(k, value((int)i->a));
		return;
	case CV:
		putop(X_CV);
		putop(i->k);
		k = value(n);
		putnums(k, value((int)i->a));
		return;
	case PUSH: case RET:
		putop(TY(i->op == PUSH ? X_PUSH : X_RET, i->t));
		putnum(value((int)i->a));
		return;
	case CALL: case CALLI:
		if (i->op == CALL && syms[i->ms][0] == '"') {
			putop(X_ASM);
			putname(syms[i->ms]);
			return;
		}
		putop(TY(i->op == CALL ? X_CALL : X_CALLI, i->t));
		putnum(i->t == 'v' ? 0 : value(n));
		if (i->op == CALL)
			putname(syms[i->ms]);
		else
			putnum(value((int)i->a));
		putnum(i->x);
		return;
	case BR:
		putop(TY(X_BR, i->t));
		putop(i->k);
		k = value((int)i->a);
		putnums(k, value((int)i->b));
		putnums(i->x, i->mo);
		return;
	case JP: case JX:
		putop(i->op == JP ? X_JP : X_JX);
		putnum(i->x);
		return;
	case SW:
		putop(X_SW);
		putnums(value((int)i->a), i->x);
		putnum(j = pool[i->mo]);
		for (k = 1; k <= j; k++) {
			putop(X_CASE);
			putnums(pool[i->mo + 2 * k - 1], pool[i->mo + 2 * k]);
		}
		return;
	}
	if (i->op == HSB)
		putop(X_HSB);
	else
		putop(TY(i->op == WMUL ? X_WMUL : i->op - ADD + X_ADD, i->t));
	k = value(n);
	putnums(k, value((int)i->a));
	putnum(value((int)i->b));
}

void writefunction(char *name)
{
	register int n, k = 0;
	int b;
	register struct ins *i;

	if (piece) {
		/* block 1 is not a real one if it is still the switch */
		i = &in[bl[1].last];
		k = i->op == SW && i->a == 0 ? i->mo : 0;
		putop(X_PIECE);
		putnums(k ? pool[k] + 1 : 1, argalways);
		putop(X_ENTRY);
		putnums(places + piece, k ? i->x : 1);
		for (n = k ? pool[k] : 0; n > 0; n--) {
			putop(X_ENTRY);
			putnums(pool[k + 2 * n - 1], pool[k + 2 * n]);
		}
	} else {
		putop(X_FUNC);
		putname(name);
	}
	newline(0);
	if (linelist)
		newline(1);
	for (n = 1; n < nsl; n++)
		sl[n].fl &= ~NAMED;
	for (n = 1; n < nin; n++) {
		rep[n] = 0;
		i = &in[n];
		if (i->op != NOP && i->mk == 's')
			sl[i->mb].fl |= NAMED;
	}
	for (n = nshared; n < nsl; n++)
		if (sl[n].fl & NAMED) {
			putop(X_SLOT);
			putnums(n, (int)sl[n].size);
			putop(xcodes[sl[n].t - 'b']);
		}
	numbers = 0;
	for (b = k ? (int)bl[1].next : 1; b; b = bl[b].next)
		if (bl[b].order) {
			if (b != 1 || piece) {
				putop(X_LABEL);
				putnum(b);
			}
			for (n = bl[b].first; n; n = i->next) {
				i = &in[n];
				if (i->line && i->op != NOP && i->op != PHI)
					newline((int)i->line);
				instruction(n);
			}
		}
	if (!piece)
		putop(X_END);
}

void optimize(void)
{
	static int top;		/* the part of rep[] that the last function used; all of it if it was too large */
	register int n, k;

	if (rep == 0)
		rep = (u16 *)table(maxin, 2);
	memset((char *)rep, 0, top * 2);
	top = maxin;
	threads();
	findorder();
	dominators();
	promoteall();
	improve();
	if (ranges())
		improve();
	if (loops()) {
		improve();
		lasttests();
		improve();
	}
	sink();
	leavessa();
	findorder();
	for (n = 1, k = 0; n < nin; n++)
		k += in[n].op != NOP && in[n].op != PHI;
	if (k > (piece ? 480 * big : most))
		giveup();
	top = nin;
}

void function(char *name)
{
	if (waits(name))
		return;
	optimize();
	writefunction(name);
}

int main(int argc, char **argv)
{
	worksize = 24100;
	options(argc, argv);
	most = whole ? 32767 : 480 * big;
	if (cutting) {
		/* a test: all functions in small pieces */
		smallest = 8;
		largest = 60;
		most = 0;
	}
	inlining = 1;
	filter();
	return 0;
}
