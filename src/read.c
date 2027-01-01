/* From the items of a function to instructions, for the optimizer (read2.c) and the code generator (read4.c). */
#include <setjmp.h>
#include "ir.h"
#include "read.h"

extern jmp_buf start;		/* ir.c */
#define NAME 80

int items, argalways;

static void readaddr(register struct ins *i)
{
	register int c = *ip++, n;
	char *s;

	i->mk = "spgv"[c & 3];
	if ((c & 3) == X_G) {
		s = name_();
		i->ms = sym(s, (int)strlen(s));
	} else {
		n = c < 0360 ? c >> 4 : num();
		if ((c & 3) == X_P)
			i->mo = n;
		else
			i->mb = n;
	}
	if (c & X_OFFSET)
		i->mo += num();
	if (c & X_INDEX) {
		i->mk = 'v';
		i->mb = num();
	}
}

/* Block 1 gets the switch for `count` entries. The result is the place of the first one in pool[]. */
int dispatch(int count, int first)
{
	register int n = newins(SW, 0);

	in[n].mo = poolget(2 * count + 1);
	in[n].x = first;
	pool[in[n].mo] = count;
	addlast(1, n);
	return in[n].mo + 1;
}

void jumpto(int b, int to)
{
	register int n = newins(JP, 0);

	in[n].x = to;
	addlast(b, n);
}

/* The instruction with this code. The result is its number. */
int readins(register int c)
{
	register int t;
	int n = newins(NOP, 0), k, j;
	register struct ins *i = &in[n];
	char *s;

	if (c < X_PLAIN) {
		i->t = t = XTYPES[c & 7];
		c >>= 3;
		switch (c) {
		case X_LOADV: case X_STOREV:
			i->fl = VOLATILE;
			/* fall through */
		case X_LOAD: case X_STORE:
			i->op = c == X_LOAD || c == X_LOADV ? LOAD : STORE;
			if (i->op == LOAD)
				i->d = num();
			readaddr(i);
			if (i->op == STORE)
				i->a = num();
			return n;
		case X_NEG: case X_COM: case X_MV:
			i->op = c == X_MV ? MV : c - X_ADD + ADD;
			i->d = num();
			i->a = num();
			return n;
		case X_PUSH: case X_RET:
			i->op = c == X_PUSH ? PUSH : RET;
			i->a = num();
			return n;
		case X_CALL: case X_CALLI:
			i->op = c == X_CALL ? CALL : CALLI;
			i->d = num();
			if (c == X_CALL) {
				s = name_();
				i->ms = sym(s, (int)strlen(s));
			} else
				i->a = num();
			i->x = num();
			return n;
		case X_BR:
			i->op = BR;
			i->k = *ip++;
			i->a = num();
			i->b = num();
			i->x = labelblock(num());
			i->mo = labelblock(num());
			return n;
		}
		i->op = c == X_WMUL ? WMUL : c - X_ADD + ADD;
		if (c == X_SUB && t == 'u') {
			/* libraries for -lto from before X_HSB */
			i->op = HSB;
			i->t = 'w';
		}
		i->d = num();
		i->a = num();
		i->b = num();
		return n;
	}
	switch (c) {
	case X_HSB:
		i->op = HSB;
		i->t = 'w';
		i->d = num();
		i->a = num();
		i->b = num();
		return n;
	case X_CW: case X_CL:
		i->op = c == X_CW ? CW : CL;
		i->d = num();
		if (c == X_CL)
			i->x = num();
		i->mo = num();
		return n;
	case X_CD:
		i->op = CD;
		i->d = num();
		i->x = j = newdcon();
		for (k = 0; k < 4; k++, ip += 2)
			dcon[j][k] = ip[0] | ip[1] << 8;
		return n;
	case X_LA:
		i->op = LA;
		i->d = num();
		readaddr(i);
		return n;
	case X_COPY:		/* the second address is a value of its own */
		i->op = COPY;
		readaddr(i);
		i->a = k = newins(LA, 'w');	/* see readfunction() */
		readaddr(&in[k]);
		i->x = num();
		return n;
	case X_CLEAR: case X_PUSHM: case X_RETM:
		i->op = c == X_CLEAR ? CLEAR : c == X_PUSHM ? PUSHM : RETM;
		readaddr(i);
		i->x = num();
		return n;
	case X_CV:
		i->op = CV;
		i->k = *ip++;
		i->d = num();
		i->a = num();
		return n;
	case X_ASM:		/* a call of a function without arguments, whose name is '"' and the text */
		i->op = CALL;
		i->t = 'v';
		s = name_();
		i->ms = sym(s, (int)strlen(s));
		return n;
	case X_JP:
		i->op = JP;
		i->x = labelblock(num());
		return n;
	case X_JX:
		i->op = JX;
		i->x = num();
		return n;
	case X_SW:
		i->op = SW;
		i->a = num();
		i->x = labelblock(num());
		k = num();
		i->mo = t = poolget(2 * k + 1);
		pool[t++] = k;
		for (; k; k--) {
			next();
			items++;
			pool[t++] = num();
			pool[t] = labelblock(num());
			t++;
		}
		return n;
	}
	fatal("an unknown item");
	return 0;
}

/* A length of 0 is the complete variable: its slot can come later than the item. */
void lengths(void)
{
	register int n;

	for (n = 1; n < nin; n++)
		if (in[n].op == CLEAR && in[n].x == 0)
			in[n].x = sl[in[n].mb].size;
}

/* ---- The file ---- */

static void copyitem(int c)
{
	register u8 *from = ip - 1;

	skip(c);
	while (from < ip)
		putop(*from++);
}

void copyfunction(void)
{
	register int c;

	do {
		c = next();
		if (c == X_EOF)
			fatal("a function without an end");
		copyitem(c);
	} while (c != X_END);
}

i32 itemat, back;
int hidden;

void filter(void)
{
	static char name[NAME];	/* static: longjmp() must not change these */
	static int tried, again;
	static char seen[NAME];		/* the last symbol that other files see: this item comes before the function */
	int c;
	i32 late;
	char *s;

	for (;;) {
		itemat = place();
		c = next();
		if (c == X_FILE && hidden) {	/* of a function that is not in the output */
			skip(c);
			continue;
		}
		if (c != X_FILE && ((late = refused()) != 0 || back)) {
			/* the functions whose calls stay are in the output behind the one with the calls and its files */
			if (back == 0)
				back = itemat;
			goback(late ? late - 1 : back);
			if (late == 0)
				back = 0;
			itemat = place();
			c = next();
		}
		if (c == X_EOF)
			break;
		if (c != X_FUNC) {
			s = (char *)ip;
			copyitem(c);
			if (c == X_SEES)
				strncpy(seen, s, NAME - 1);
			continue;
		}
		strncpy(name, name_(), NAME - 1);
		isglobal = strcmp(name, seen) == 0;
		piece = argalways = tried = hidden = 0;
		nshared = 1;
		again = setjmp(start);
		if (again) {
			if (piece)
				exit(3);	/* kb11cc runs the optimizer again, with another option */
			source = 0;
			goback(itemat);
			toolarge(name, again == 1 && !tried++);
		} else {
			readfunction(name);
			function(name);
		}
		release();
	}
	flushout();
}
