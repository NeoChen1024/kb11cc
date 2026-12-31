/* oracle: host cc, cc. Arguments, results, pointers to functions. */
#include <stdio.h>
struct small { char a, b, c; }; struct big { long l; int i[5]; char c; }; struct pair { double d; int i; };
struct small ms(a, b) { struct small s; s.a = a; s.b = b; s.c = a + b; return s; }
struct big mb(b, k) struct big b; int k; { int i; b.l += k; for (i = 0; i < 5; i++) b.i[i] *= k; b.c++; return b; }
struct pair mp(p, f, c, l) struct pair p; float f; char c; long l; { p.d = p.d * f + l; p.i -= c; return p; }
double old(f, g, c) float f; double g; char c; { f += 1; return f * g - c; }
float ret(d) double d; { return d / 3; }
long fact(n) int n; { return n < 2 ? 1L : n * fact(n - 1); }
char narrow(n) int n; { return n; }
unsigned char unarrow(n) int n; { return n; }
int add(a, b) { return a + b; } int sub(a, b) { return a - b; }
int (*choose(k))() int k; { return k ? add : sub; }
int apply(f, a, b) int (*f)(); { return (*f)(a, b) + f(b, a); }
char *skip(s, n) char *s; { while (n--) s++; return s; }
void nothing() { } static int depth(n) { char buf[20]; buf[n % 20] = n; return n ? depth(n - 1) + buf[n % 20] : 0; }
int seen; int note(k) { seen = seen * 3 + k; return k; }
struct big gb; struct pair gp;
main(argc, argv) char **argv; {
    struct small s; struct big b; int i; int (*table[2])();
    s = ms(3, 4); printf("%d %d %d %d\n", s.a, s.b, s.c, ms(5, 6).c);
    gb.l = 100000L; for (i = 0; i < 5; i++) gb.i[i] = i + 1; gb.c = 'x'; b = mb(mb(gb, 2), 3);
    printf("%ld %ld %d %d %c %c\n", b.l, gb.l, b.i[0], b.i[4], b.c, gb.c);
    gp.d = 2.5; gp.i = 7; gp = mp(gp, 1.5, 3, 70000L); printf("%g %d %g\n", gp.d, gp.i, mp(gp, 0.5, 1, 1L).d);
    printf("%g %.4f %ld %ld %d %d\n", old(1.5, 2.0, 3), ret(10.0), fact(5), fact(10), narrow(100), unarrow(200));
    table[0] = add; table[1] = sub; printf("%d %d %d %d\n", (*table[1])(9, 4), table[0](9, 4), (*choose(0))(1, 2), choose(1)(1, 2));
    printf("%d %s %d\n", apply(sub, 10, 3), skip("abcdef", 2), depth(30)); nothing();
    i = note(1) && note(0) || note(2) ? note(3) : note(4); printf("%d %d\n", i, seen); i = (note(5), note(6)); printf("%d %d\n", i, seen);
    printf("%d %d\n", argc, argv[0][0] != 0); (*nothing)(); return 0;
}
