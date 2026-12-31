/* oracle: cc. Distances of pointers with 17 bits, and declarators in parentheses. */
#include <stdio.h>

struct six { int a[3]; };
struct four { long l; };
char *(names[]) = { "a", "bc", "def" };
char (three[3]), *(*(pairs[2]));
int (*(calls[2]))();
unsigned far = 39000;
long table[8], *middle = &table[4];

d1(p, q) char *p, *q; { return p - q; }
d2(p, q) int *p, *q; { return p - q; }
d3(p, q) char (*p)[3], (*q)[3]; { return p - q; }
d4(p, q) long *p, *q; { return p - q; }
d6(p, q) struct six *p, *q; { return p - q; }
d8(p, q) double *p, *q; { return p - q; }
d20(p, q) short (*p)[10], (*q)[10]; { return p - q; }
more(p, q) long *p, *q; { return p - q > 100; }
last(p, n) register long *p; { register long *q; for (q = p; q - p < n; q++) ; return q - p; }

all(p, q)
	char *p, *q;
{
	printf("%d %d %d %d %d", d1(p, q), d2(p, q), d3(p, q), d4(p, q), d6(p, q));
	printf(" %d %d %d\n", d8(p, q), d20(p, q), more(p, q));
}

main()
{
	all((char *)far, (char *)120);
	all((char *)120, (char *)far);
	all((char *)240, (char *)120);
	all((char *)120, (char *)240);
	all((char *)far, (char *)far);
	all((char *)65520, (char *)0);
	all((char *)0, (char *)65520);
	printf("%d %d %d %d\n", middle - table, table - middle, &table[7] - middle, last(table, 6));
	printf("%d %d %d %d %d\n", sizeof names, sizeof three, sizeof pairs, sizeof calls, sizeof(struct four));
	return 0;
}
