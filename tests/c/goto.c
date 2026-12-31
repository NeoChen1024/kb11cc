/* oracle: host cc, cc. A value whose definition is behind its use in the text, and the labels of functions that return structures. */
#include <stdio.h>

struct three { int a, b, c; };

long f(a, k) int a, k; { register long v; long r = 0; goto def; use: r += v; if (--k <= 0) return r; def: a += 3; v = a; if (a & 1) goto use; r++; goto use; }
long g(a, k) unsigned a; int k; { register long v; long r = 0; goto def; use: r += v; if (--k <= 0) return r; def: a += 300; v = a; if (a & 1) goto use; r++; goto use; }
int h(a, k) long a; int k; { register int v; int r = 0; goto def; use: r += v; if (--k <= 0) return r; def: a += 7L; v = a; if (a & 1) goto use; r++; goto use; }

static int several(a, b, c) int a, b, c; { int k, t = 0, u = 1, w = 2; for (k = 0; k < a; k++) { if (k == b) return t; if (t > 1000) return u; t += k * b + c; u ^= t; w += u; if (w == 7) return w; } return t + w; }
struct three made(x) int x; { struct three r; r.a = x; r.b = x + 1; r.c = 2; return r; }

int main()
{
	struct three q;

	printf("%ld %ld %d\n", f(-20, 6), g(5, 6), h(100L, 5));
	q = made(9);
	printf("%d %d %d %d\n", q.a, q.b, q.c, several(q.a, 3, 4));
	return 0;
}
