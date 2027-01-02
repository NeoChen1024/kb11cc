/*
 * Large functions in pieces. Between two statements no value is alive, and the front end marks some of these places. A piece
 * is the text between two of them. A variable that a piece can read before it writes it is in the memory in all pieces; the
 * others become values, as in a small function.
 */
#include <setjmp.h>
#include "k2.h"
#include "tmpmem.h"

extern jmp_buf start;		/* ir.c */

#define MAXPIECE 126		/* its number and ENTRY are in a byte */
#define MAXITEM 32000		/* the numbers of the items in a function are ints, which have 16 bits on the PDP-11 */
int smallest = 120, largest = 360;	/* instructions in a piece */
#define MAXPLACE 10000		/* labels in a function: where[] has 2 bytes of the work area for each one while divide() works */
/*
 * The tables of the labels are in the work area if it has room for them. Else, and with -mem, each label has a mark in a table of
 * libtmpmem, which takes less of the work area if there are more than DENSE labels. The work area has no room for the tables of
 * more than MOSTDENSE labels.
 */
#define DENSE 512
#define MOSTDENSE 2000
#define MAXVAR (ARGINFO + ARGWORDS - 1)
static int cuts[MAXPIECE + 2];	/* the item behind each piece, and 0 for the last one */
static int npieces;

static int weight;			/* of an access here */
static int jumps_;			/* the function calls setjmp */

/* The address in the item, for an access with the type t: 0 for one that is not a load or a store, and 1 for the address itself. */
static void access_(register int t)
{
	register struct slotinfo *i;
	int c = *ip++;
	register int n = 0;
	int off, arg = (c & 3) == X_P, k;

	if ((c & 3) == X_G)
		name_();
	else
		n = c < 0360 ? c >> 4 : num();
	off = c & X_OFFSET ? num() : 0;
	if (c & X_INDEX)
		num();
	if (arg && t == 1)
		argalways = 1;
	if ((c & 3) != X_S && !arg)
		return;
	if (arg) {
		n += off;
		off = 0;
		if (n < 0 || n >= 2 * ARGWORDS)
			return;
		/* the words of a larger argument cannot be in registers */
		for (k = t == 'l' || t == 'f' ? 1 : t == 'd' || t == 0 ? 3 : 0; k > 0; k--)
			if (n / 2 + k < ARGWORDS)
				info[ARGINFO + n / 2 + k].fl |= MEMORY;
		i = &info[ARGINFO + n / 2];
		if (n & 1)
			i->fl |= MEMORY;
	} else
		i = &info[n];
	if (t == 1)
		i->fl |= MEMORY | TAKEN | ALWAYS;
	else if (t == 0 || off || i->map && (int)i->map != t)
		i->fl |= MEMORY;
	i->map = t;		/* for now: the type of the accesses */
	i->uses = i->uses + weight > 30000 ? 30000 : i->uses + weight;
}

/* The first walk: the pieces, the variables, and the item of each label. where[] has zeros up to the largest label. */
static void divide(u16 *where)
{
	int n = 0, count = 0, best = 0, atbest = 0, depth = 0, k, n_, c, t, zeroed = 0;
	char *s;

	places = weight = 1;
	npieces = jumps_ = 0;
	for (;;) {
		c = next();
		if (++n > MAXITEM)
			giveup();
		switch (c) {
		case X_EOF:
			fatal("a function without an end");
		case X_END:
			cuts[npieces++] = 0;
			return;
		case X_SLOT:
			k = num();
			if (k >= ARGINFO)
				giveup();
			info[k].size = num();
			info[k].t = XTYPES[*ip++ & 7];
			continue;
		case X_LABEL:
			k = num();
			if (k >= MAXPLACE)
				giveup();
			while (zeroed <= k)
				where[zeroed++] = 0;
			where[k] = n;
			if (k >= places)
				places = k + 1;
			continue;
		case X_LINE:
			skip(c);
			continue;
		case X_BETWEEN:
			k = num();
			n_ = num();
			weight = n_ == 0 ? 1 : n_ == 1 ? 8 : 50;
			if (atbest < smallest || count >= smallest && k <= depth) {
				best = n;
				atbest = count;
				depth = k;
			}
			continue;
		}
		count += c == X_CASE ? 3 : 1;	/* the label of a case is often in another piece: this needs a block */
		if (count > largest) {
			if (best == 0 || npieces >= MAXPIECE)
				giveup();
			cuts[npieces++] = best;
			count -= atbest;
			best = atbest = 0;
		}
		t = c < X_PLAIN ? XTYPES[c & 7] : 0;
		switch (c < X_PLAIN ? c >> 3 : c) {
		case X_CALL:
			num();
			s = name_();
			jumps_ |= strcmp(s, "setjmp") == 0 || strcmp(s, "_setjmp") == 0 || strcmp(s, "sigsetjmp") == 0;
			num();
			break;
		case X_LOAD:
			num();
			access_(t);
			break;
		case X_STORE:
			access_(t);
			num();
			break;
		case X_LOADV: case X_LA:
			num();
			access_(c == X_LA);
			break;
		case X_COPY:
			access_(0);
			/* and as the others */
		case X_STOREV: case X_CLEAR: case X_PUSHM: case X_RETM:
			access_(0);
			num();
			break;
		default:
			skip(c);
		}
	}
}

static int numberof(int n)		/* the piece of an item */
{
	int k;

	for (k = 0; cuts[k] && cuts[k] < n; k++)
		;
	return k + 1;
}

static void entering(int l, int k)	/* label l is in another piece than k */
{
	if (marks == 0) {
		if (lab[l] != k)
			lab[l] |= ENTRY;
	} else if (markof(l, 0)->lab != k)
		markof(l, 1)->lab |= ENTRY;
}

/* The second walk: the labels to which another piece jumps. */
static void findentries(void)
{
	register int k = 1, l, c;
	int n = 0;

	for (;;) {
		c = next();
		if (++n == cuts[k - 1])
			k++;
		if (c == X_END)
			return;
		if (c < X_PLAIN && c >> 3 == X_BR) {
			ip++;
			num();
			num();
			entering(num(), k);
		} else if (c == X_SW || c == X_CASE)
			num();
		else if (c != X_JP) {
			skip(c);
			continue;
		}
		l = num();
		entering(l, k);
		if (c == X_SW)
			num();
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
	register int n, k;
	register struct slotinfo *i;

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

static void startagain(i32 at)		/* behind the name of the function */
{
	goback(at);
	skip(next());
}

int pieces(char *name)
{
	static int k, phase, item_, base, n, paged;	/* longjmp() must not change these */
	static i32 from, at_;
	u16 *where;
	char *room, *end;
	struct mark *m;

	from = place();
	paged = inmemory;
again:
	phase = 0;
	if (setjmp(start)) {
		if (phase == 0) {
			goback(from);
			piece = argalways = naming = 0;
			nshared = 1;
			worked_ = 0;
			if (marks)
				tmpmem_close(marks);
			else if (places > DENSE && !paged) {
				paged = 1;	/* the work area had no room for the tables of the labels */
				goto again;
			}
			marks = 0;
			return 0;
		}
		if (phase++ > 1)
			exit(3);	/* kb11cc runs this pass again, with another option */
		goback(at_);
	} else {
		skip(next());
		workfree((unsigned)0);
		info = (struct slotinfo *)zeros(MAXVAR + 1, (int)sizeof(struct slotinfo));
		/* lab[] or `marks` stay behind info[], and where[] behind them only while divide() works */
		room = work_((int)sizeof(struct tmpmem) + MARKFRAMES * MARKPAGE, 1);
		where = (u16 *)work_(MAXPLACE, 2);
		marks = 0;
		lab = 0;
		argalways = 0;
		divide(where);
		if (places <= DENSE || places <= MOSTDENSE && !paged) {
			lab = (u8 *)room;
			for (n = 1; n < places; n++)	/* each number is in a place below that of where[n] */
				lab[n] = where[n] ? numberof((int)where[n]) : 0;
			lab[0] = 0;
			end = (char *)&lab[places];
		} else {
			startmarks(room);
			for (n = 0; n < places; n++) {
				m = markof(n, 1);
				m->lab = n && where[n] ? numberof((int)where[n]) : 0;
				m->reading = 0;
				m->block = 0;
			}
			reading = 0;
			end = room + sizeof(struct tmpmem) + MARKFRAMES * MARKPAGE;
		}
		rootlabels = marks ? 0 : places;
		startagain(from);
		findentries();
		worked_ = (end - (char *)info + 7) & ~7;
		for (n = 1; n <= MAXVAR; n++) {
			if (n >= ARGINFO)
				info[n].t = info[n].map;
			if (info[n].t == 'm' || info[n].map && info[n].map != info[n].t)
				info[n].fl |= MEMORY;
			info[n].map = 0;
		}
		/* the variables that go from one piece to another one */
		startagain(from);
		naming = 1;
		for (k = 0; k < NREG; k++)
			inreg[k] = 0;
		vbase = items = 0;
		for (piece = 1; piece <= npieces; piece++) {
			cut = cuts[piece - 1];
			nextreading();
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
		startagain(from);
		putop(X_FUNC);
		putname(name);
		for (n = 1; n < nshared; n++) {
			putop(X_SLOT);
			putnums(n, (int)sl[n].size);
			base = xcodes[sl[n].t - 'b'] | (sl[n].fl & ALWAYS ? X_ALWAYS : 0);
			for (k = 0; k < NREG; k++)
				if ((int)info[inreg[k]].map == n)
					base |= (4 - k) * X_INREG;
			putop(base);
		}
		vbase = items = 0;
		phase = 1;
		piece = 1;
	}
	for (; piece <= npieces; piece++) {
		cut = cuts[piece - 1];
		if (phase == 1) {
			at_ = place();
			item_ = items;
			base = vbase;
			nextreading();
			readfunction(name);
			optimize();
		} else {
			/* too large with functions in it, or for the optimizer: as it is */
			items = item_;
			vbase = base;
			inlining = 2;
			nextreading();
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
	putop(X_END);
	piece = argalways = 0;
	nshared = 1;
	worked_ = 0;
	if (marks)
		tmpmem_close(marks);
	marks = 0;
	return 1;
}
