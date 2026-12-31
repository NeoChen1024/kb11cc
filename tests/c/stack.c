/* The stack grows when a program goes below its end. A function that leaves early must not read its variables there. oracle: host, cc. */
#include <stdio.h>

static int calls;

static void both(int *a, int *b, int n)
{
	*a = n;
	*b = n + 1;
	calls++;
}

static int early(int n)
{
	int a, b;

	if (n == 0)
		return 0;
	both(&a, &b, n);
	return a + b;
}

static int one(int n)
{
	int a;

	if (n == 0)
		return 0;
	both(&a, &a, n);
	return a;
}

static int more(int n)
{
	int a[5];

	if (n == 0)
		return 0;
	both(a, a + 4, n);
	return a[0] + a[4];
}

static int (*functions[])(int) = { early, one, more };

/* Two functions with different frames, so that the others start at all distances from the end of the stack. */
static int odd(int n, int which);

static int even(int n, int which)
{
	int k = (*functions[which])(n > 1000);

	return n ? odd(n - 1, which) + k + 1 : k;
}

static int odd(int n, int which)
{
	int here, k;

	k = (*functions[which])(n > 1000);
	both(&here, &here, n);
	return n ? even(n - 1, which) + k + (here > n) : k;
}

int main(void)
{
	int k;

	for (k = 0; k < 3; k++)
		printf("%d %d\n", even(700, k), (*functions[k])(k + 3));
	return 0;
}
