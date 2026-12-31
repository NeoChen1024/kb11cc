/* oracle: host cc. Values at the limits of a byte, where the optimizer knows some of their bits. The cc of 2.11BSD has no `char` as the
   result of `++c`. */
#include <stdio.h>

int tops[] = { 0x8000, 0x1234, 200, 127 }, numbers[] = { 0, 1, 2 };

unsigned twice(x, p) unsigned x; int *p; { unsigned a = x >> 4, b = x >> 4; *p = a & 0xff; return b; }
int low(k) int k; { int x; if (k) x = 256; else x = 3; if ((unsigned char)x == 0) return 1; return 2; }
int sign(k) int k; { int x; if (k) x = 200; else x = 3; if ((char)x < 0) return 1; return 2; }

int around(limit) int limit; { char c = 0; int k = 0, s = 0; do { if (++k > 500) break; if (c & 0x100) s++; } while (++c < limit); return s; }
int around200() { char c = 0; int k = 0, s = 0; do { if (++k > 500) break; if (c & 0x100) s++; } while (++c < 200); return s; }
int down(n) int n; { int i, s = 0; for (i = 0; i < 256; i++) s += n; return s + (i & 0x100); }

int main()
{
	int q, k;

	for (k = 0; k < 4; k++) {
		printf("%u", twice((unsigned)tops[k], &q));
		printf(" %d\n", q);
	}
	printf("%d %d %d %d\n", low(numbers[0]), low(numbers[1]), sign(numbers[0]), sign(numbers[1]));
	printf("%d %d %d %d\n", around(tops[2]), around(tops[3]), around200(), down(numbers[2]));
	return 0;
}
