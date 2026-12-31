/* oracle: host cc. What the C of 1989 and later has and the system compiler does not. */
#include <stdio.h>
#include <stdarg.h>
#include <string.h>
typedef struct node { struct node *next; short v; } node; typedef short (*fn)(short); typedef short row[3]; typedef const char *str;
struct ahead; struct holds { struct ahead *p; }; struct ahead { short x; }; struct same { short x; }; static short twice(short); static inline short thrice(short x) { return x * 3; }
static int both(const char *restrict a, char **restrict b) { return *a + **b; }
extern const short later; const short later = 12; volatile short port = 3; static const char *const names[2] = { "n0", "n1" };
short sum(int n, ...) { va_list ap; short s = 0; va_start(ap, n); while (n--) s += va_arg(ap, int); va_end(ap); return s; }
double mixed(const char *f, ...) { va_list ap; double d = 0; va_start(ap, f); for (; *f; f++) if (*f == 'd') d += va_arg(ap, double); else if (*f == 'l') d += va_arg(ap, long); else d += *va_arg(ap, char *); va_end(ap); return d; }
short take(row r, short m[][3], fn f, short g(short), unsigned char c, float x) { return r[1] + m[1][2] + f(2) + g(3) + c + (short)x; }
short twice(short x) { return x * 2; } void unused(void) { } static node *push(node *l, node *n, short v) { n->next = l; n->v = v; return n; }
int same(void) { struct same { char c[7]; } s; { struct same; struct w { struct same *p; }; struct same { char d[3]; }; return sizeof(struct same) < sizeof s; } }
volatile struct { unsigned a:3, b:5; } reg_; static int wide(long n) { switch (n) { case 0x10005L: return 1; case 5: return 2; case -1: return 3; case 0x7fffffffL: return 4; default: return 0; } }
static long ldivs(long *v, int n, long d) { long s = 0; int i; for (i = 0; i < n; i++) if (d != 0) s += v[i] + 100000L / d; else s += v[i]; return s; }
int main(void) { { char x = 3, y = 4, *z = &y; printf("%d\n", both(&x, &z)); }
    row r = { 1, 2, 3 }; short m[2][3] = { { 1, 2, 3 }, { 4, 5, 6 } }; node a[4], *l = NULL, *p; struct holds h; struct ahead x; str s = "const"; signed char sc = -1; double d = 1.5f; struct { short a; union { char c; short s; } u; } an;
    printf("%d %g %d\n", sum(3, 10, 20, 30), mixed("dlc", 1.25, 100000L, "A"), take(r, m, twice, &thrice, 300 & 255, 7.9f));
    for (short i = 0; i < 4; i++) l = push(l, &a[i], i * i); for (p = l; p != NULL; p = p->next) printf("%d ", p->v); // a comment
    h.p = &x; h.p->x = 5; (*h.p).x += later; printf("%d %d %s %s %d %g %d\n", x.x, port + port, names[1], s, sc, d, same()); short late = 4; an.u.s = 0x101; an.a = late; printf("%d %d %d\n", an.a, an.u.c, late);
    printf("%d %d\n", (int)(sizeof(row) / sizeof(short)), (int)sizeof(char[7])); { void *v = &x; struct ahead *q = v; printf("%d %d\n", q->x, v == &x); } printf("%d %d %d %d %d %d\n", wide(0x10005L), wide(5L), wide(-1L), wide(65535L), wide(0x7fffffffL), wide(0x20005L)); reg_.a = 5; reg_.b = 9; reg_.b; port; reg_.a += 2; printf("%d %d\n", reg_.a, reg_.b);
    { long v[3] = { 1, 2, 70000L }; printf("%ld %ld\n", ldivs(v, 3, 0L), ldivs(v, 3, 7L)); } goto end; end: unused(); return strlen("abc") == 3 ? 0 : 1;
}
