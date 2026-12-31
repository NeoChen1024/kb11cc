/* The C of before C89, with -trad. oracle: cc. */
#include <stdio.h>

struct pair { char low, high; };
struct word { int all; };
struct list { struct list *next; int kind; union { long big; char *text; } u; };
struct { int integ; };
typedef short UNIT;
unsigned UNIT samples[2] = { 0177777, 1 };
union { struct list; struct pair; } *both;
int inline = 3;
char *names[] = { "a", "b" };

address(inline)
	int inline;
{
	return inline + 1;
}

high(n)
	int n;
{
	n.high = 1;
	return n.low + n;
}

char *choose(c, p)
	int c;
	char *p;
{
	return c ? p : 0177000;
}

struct list one;
int i_;
int end[];		/* of ld */
struct list none[] = 0;
double big = 1e50;

lines()
{
	asm(".globl _label");
	asm("_label:");
	return high(1);
}

/* a pointer in a switch, and an array without a size */
kindof(p)
	char *p;
{
	register char *s = p, *t[];

	switch (p) {
	case 0:
		return 1;
	case 1:
		return 2;
	}
	return s != p;
}

/* the first block is in a loop */
char *place = "  \t.";
skip()
{
	do
		i_++;
	while (*place == ' ' && *place++);
}

main()
{
	int i = 0401, *p = &i;
	unsigned char c = 0200, d = 1;
	char s = -1;
	long l;
	int b;
	struct list *q = &one;

	printf("%d %d %d\n", i.low, i.high, p->high);
	p->low = 7;
	printf("%d %d\n", i, high(5));
	b = &one;
	b->kind = 9;
	b->u.big = 70000;
	printf("%d %D %d\n", q->kind, q->u.big, sizeof(*both) >= sizeof(struct pair));
	both = &i;
	printf("%d\n", both->low);
	(&i)->integ++;
	printf("%d %d %d\n", i, inline, address(inline));
	printf("%o %d\n", choose(0, "x"), *choose(1, "x"));
	/* an unsigned char is unsigned in an expression */
	l = c << 8;
	printf("%D\n", l);
	printf("%d %d %d\n", d > -1, s < d, (d - 2) / 2);
	d *= 3;
	c >>= 1;
	printf("%d %d %u\n", c, d, samples[0]);
	printf("%d %d %.10e %d\n", sizeof(none), none[0].kind, big, 0x7fffffffffffffffL == -1);
	printf("%d %d\n", lines(), (char *)end > (char *)&i_);
	printf("%d %d %d\n", kindof(0), kindof(1), kindof(2));
	skip();
	/* a line of assembly can be an expression: this is a nop */
	asm("E = 240");
	asm("E");
	printf("%d %o\n", i_, *place);
	/* a cast on the left side */
	(char *)i_ = "abc" + 1;
	printf("%c\n", *(char *)i_);
	exit(0);
}
