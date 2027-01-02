/* oracle: host cc. _Bool, and values with a place ({ [5] = 1, .name = 2 }). */
#include <stdio.h>
typedef struct point { short x, y; char c; long l; } point; enum { RED, GREEN, BLUE };
typedef struct all { char name[6]; point p[3]; double d; unsigned short f1:3, f2:5, f3:4; } all;
struct flags { _Bool on; unsigned char byte; _Bool bit:1, other:1; } f, *p = &f; _Bool table[4] = { 256, 0, 0.5, -1 }; static const _Bool fixed = 1000; short calls;
#define ALL { .p[1].y = 5, 'z', 77L, .name = "abc", .d = 1.5, .f2 = 9, 3, .f1 = 2, .p[0] = { .l = 8 }, .p = { [2] = { 1, 2 }, [2].c = 'q' } }
point a = { .y = 2, .l = 70000L, .x = 1 }, b = { 1, .c = 'c', 9L }; all in = ALL; short t[] = { [3] = 3, 4, [1] = 1, [7] = 7, [3] = 33 };
short m[3][4] = { [1] = { 1, [3] = 3 }, [0][2] = 2, 9, [2][1] = 21 }; char s[] = { [2] = 'x', 'y', [0] = 'a', 'b', [4] = 0 };
union u { char c; long l; struct { short a, b; } s; } u[3] = { [1].l = 5L, { .s = { 1, 2 } }, [0] = { .s.b = 3, .c = 4 } };
char *names[] = { [BLUE] = "blue", [RED] = "red", [GREEN] = "green" }; short *at[4] = { [2] = &t[1], [1] = t };
point deep[2][2] = { [1][0].y = 4, 'd', [0] = { [1].x = 1, 2, { 3 } }, [1][1] = { .l = -1 } };
static void show(point *k) { printf("(%d %d %d %ld) ", k->x, k->y, k->c, k->l); } static short two(short x) { return x * 2; }
static void showall(all *k) { short i; for (i = 0; i < 3; i++) show(&k->p[i]); printf("%s %g %d %d %d\n", k->name, k->d, k->f1, k->f2, k->f3); }
static struct flags *next(void) { calls++; return &f; } static _Bool yes(int n) { return n; } static _Bool small(double d) { return d; } static short take(_Bool b) { return b; } static int old(b) _Bool b; { return b; }
static void places(short n)
{
	point c = { .y = n, .l = n * 1000L, .x = two(n) }, d[3] = { [2] = { 1, 2 }, [0].c = 'k', [1] = c, [1].x = 99 }; all e = ALL; short k[] = { [0] = 1, [4] = 5, 6 }, i, j; static short st[] = { [2] = 2, [0] = 7 };
	show(&a); show(&b); printf("\n"); showall(&in); showall(&e); printf("%d:", (int)(sizeof t / sizeof t[0])); for (i = 0; i < 8; i++) printf(" %d", t[i]); printf("\n");
	for (i = 0; i < 3; i++) for (j = 0; j < 4; j++) printf("%d ", m[i][j]); printf("\n%d %s %s %s %s\n", (int)sizeof s, s, names[0], names[1], names[2]);
	printf("%ld %d %d %d %d %d\n", u[1].l, u[2].s.a, u[2].s.b, u[0].c, *at[2], at[1] == t); show(&c); for (i = 0; i < 3; i++) show(&d[i]); for (i = 0; i < 4; i++) show(&deep[i >> 1][i & 1]);
	printf("\n%d %d %d %d, %d %d %d\n", (int)(sizeof k / sizeof k[0]), k[0], k[4], k[5], (int)(sizeof st / sizeof st[0]), st[0], st[2]);
}
/* the last value for a field counts */
struct twice { unsigned a:3, b:3; } twice = { .a = 1, .a = 2, .b = 5, .b = 6 };
static void again(void)
{
	struct twice x = { .a = 1, .a = 2, .b = 5 };

	printf("%d %d %d %d\n", twice.a, twice.b, x.a, x.b);
}

int main(void)
{
	_Bool b = 256, c; long l = 0x10000L; char *s = 0; short i; volatile _Bool v = 2; places(6); again();
	printf("%d %d %d %d\n", b, (int)sizeof(_Bool), (int)sizeof table, fixed); for (i = 0; i < 4; i++) printf("%d ", table[i]);
	c = l; printf("%d ", c); c = s; printf("%d ", c); c = "x"; printf("%d ", c); c = 0.25; printf("%d ", c); c = 0.0; printf("%d\n", c);
	printf("%d %d %d %d %d %d, %d %d %d\n", yes(512), yes(0), small(0.001), take(4096), take(0), old(1), (_Bool)2 + (_Bool)3, (_Bool)l, !(_Bool)4);
	b = 0; i = b++; printf("%d%d ", i, b); i = b++; printf("%d%d ", i, b); i = b--; printf("%d%d ", i, b); i = b--; printf("%d%d ", i, b); i = ++b; printf("%d%d ", i, b); i = --b; printf("%d%d\n", i, b);
	b = 0; b |= 256; printf("%d ", b); b &= 2; printf("%d ", b); b += 5; printf("%d ", b); b *= 0; printf("%d ", b); b ^= 4; printf("%d ", b); b = 1; b <<= 9; printf("%d ", b); b -= 1; printf("%d\n", b);
	p->bit = 2; p->other = 0; printf("%d%d ", f.bit, f.other); next()->other |= 64; next()->bit ^= 1; printf("%d%d %d ", f.bit, f.other, calls);
	next()->on |= 512; table[calls++ & 3] += 3; printf("%d %d %d ", f.on, table[3], calls); i = next()->on--; printf("%d %d %d\n", i, f.on, calls);
	v ^= 1; printf("%d ", v); v |= 8; printf("%d ", v); b = i == 3; printf("%d ", b); b = i && l; printf("%d ", b); b = b ? 7 : 0; printf("%d\n", b); return 0;
}
