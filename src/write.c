/* The function as lines again, and the start of the optimizer. */
#include "k2.h"

char *pass = "k2";
static int numbers;

static int value(int v)		/* its new number */
{
	if (v == 0)
		return 0;
	if (rep[v] == 0)
		rep[v] = ++numbers;
	return rep[v];
}

static void address(struct ins *i)
{
	switch (i->mk) {
	case 'v':
		if (i->ms)
			printf(" g%s", syms[i->ms]);
		else
			printf(" v%d", value((int)i->mb));
		break;
	case 'g':
		printf(" g%s", syms[i->ms]);
		break;
	case 'p':
		printf(" p%d", i->mo);
		return;
	default:
		printf(" s%d", i->mb);
	}
	if (i->mo)
		printf(i->mo < 0 ? "%d" : "+%d", i->mo);
	if (i->mk == 'v' && i->ms)
		printf(":v%d", value((int)i->mb));
}

static char *names[] = {
	"", "", "cw", "cl", "cd", "la", "L", "S", "mc", "mz", "add", "sub", "mul", "div", "rem", "and", "or", "xor", "shl", "shr", "udv",
	"urm", "usr", "neg", "com", "cv", "mv", "wml", "", "ps", "pm", "cg", "ci", "br", "jp", "sw", "rt", "rm"
};
static char *conds[] = {"eq", "ne", "lt", "le", "gt", "ge", "lo", "ls", "hi", "hs"};
static char *convs[] = {"bw", "cw", "wl", "ul", "lw", "wd", "ud", "ld", "nd", "dw", "du", "dl", "dn", "df"};

static void line(int n)
{
	struct ins *i = &in[n];
	int k;

	if (i->op == NOP || i->op == PHI)
		return;
	if (i->op == UNDEF) {
		printf(i->t == 'w' ? "cw %d 0\n" : i->t == 'l' ? "cl %d 0\n" : "cd %d 0 0 0 0\n", value(n));
		return;
	}
	printf("%s", names[i->op]);
	switch (i->op) {
	case CW:
		printf(" %d %d", value(n), i->mo);
		break;
	case CL:
		printf(" %d %ld", value(n), (long)(i32)((u32)(u16)i->x << 16 | (u16)i->mo));
		break;
	case CD:
		printf(" %d", value(n));
		for (k = 0; k < 4; k++)
			printf(" %d", dcon[i->x][k]);
		break;
	case LA:
		printf(" %d", value(n));
		address(i);
		break;
	case LOAD:
		printf("%c%s %d", i->t, i->fl & VOLATILE ? "!" : "", value(n));
		address(i);
		break;
	case STORE:
		printf("%c%s", i->t, i->fl & VOLATILE ? "!" : "");
		address(i);
		printf(" %d", value((int)i->a));
		break;
	case COPY:
		address(i);
		printf(" v%d %d", value((int)i->a), i->x);
		break;
	case CLEAR: case PUSHM: case RETM:
		address(i);
		printf(" %d", i->x);
		break;
	case NEG: case COM:
		printf(" %c %d %d", i->t, value(n), value((int)i->a));
		break;
	case MV:
		printf(" %c %d %d", i->t, value((int)i->d), value((int)i->a));
		break;
	case CV:
		printf(" %s %d %d", convs[i->k], value(n), value((int)i->a));
		break;
	case PUSH: case RET:
		printf(" %c %d", i->t, value((int)i->a));
		break;
	case CALL:
		printf(" %c %d %s %d", i->t, i->t == 'v' ? 0 : value(n), syms[i->ms], i->x);
		break;
	case CALLI:
		printf(" %c %d %d %d", i->t, i->t == 'v' ? 0 : value(n), value((int)i->a), i->x);
		break;
	case BR:
		printf(" %s %c %d %d %d %d", conds[i->k], i->t, value((int)i->a), value((int)i->b), i->x, i->mo);
		break;
	case JP:
		printf(" %d", i->x);
		break;
	case SW:
		printf(" %d %d %d", value((int)i->a), i->x, pool[i->mo]);
		for (k = 1; k <= pool[i->mo]; k++)
			printf("\nk %d %d", pool[i->mo + 2 * k - 1], pool[i->mo + 2 * k]);
		break;
	default:
		printf(" %c %d %d %d", i->t, value(n), value((int)i->a), value((int)i->b));
	}
	putchar('\n');
}

static void writefunction(char *name)
{
	int b, n;

	printf("F %s\n", name);
	for (n = 1; n < nsl; n++)
		sl[n].fl = 0;
	for (n = 1; n < nin; n++) {
		rep[n] = 0;
		if (in[n].op != NOP && in[n].mk == 's')
			sl[in[n].mb].fl = 1;
	}
	for (n = 1; n < nsl; n++)
		if (sl[n].fl)
			printf("l %d %u %c\n", n, sl[n].size, sl[n].t);
	numbers = 0;
	for (b = 1; b; b = bl[b].next)
		if (bl[b].order) {
			if (b != 1)
				printf(": %d\n", b);
			for (n = bl[b].first; n; n = in[n].next)
				line(n);
		}
	puts("E");
}

/* Instructions of the front end that give no value have none; all others get the number of their place. */
static void link_(void)
{
	int n;

	if (rep == 0)
		rep = (u16 *)table(maxin, 2);
	for (n = 1; n < nin; n++)
		if (isvalue(n) && in[n].d) {
			if ((int)in[n].d >= maxin)
				giveup();
			rep[in[n].d] = n;
		}
	for (n = 1; n < nin; n++) {
		if (in[n].a && in[n].op != COPY)
			in[n].a = rep[in[n].a];
		if (in[n].b)
			in[n].b = rep[in[n].b];
		if (in[n].mk == 'v')
			in[n].mb = rep[in[n].mb];
	}
}

void function(char *name)
{
	link_();
	threads();
	findorder();
	dominators();
	promoteall();
	improve();
	loops();
	improve();
	lasttests();
	improve();
	sink();
	leavessa();
	findorder();
	writefunction(name);
}

int main(int argc, char **argv)
{
	options(argc, argv);
	filter();
	return 0;
}
