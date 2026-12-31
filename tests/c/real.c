/* oracle: cc. Floating point, with the format of the PDP-11. */
#include <stdio.h>
double d[] = { 0.1, 1e10, 1e22, 2.9e-39, 3.14159265358979323846, 1e-10, 123456789.123456789, .5, 5., 1e0, 4503599627370497.5, 0.3e1 };
float f[] = { 0.1, 16777217.0, 1e-5, 3.3333333333, -2.5 }; union { double d; unsigned w[4]; float f; } u;
dump(x) double x; { u.d = x; printf("%o %o %o %o\n", u.w[0], u.w[1], u.w[2], u.w[3]); }
int main() {
    int i; double x, y; float g; long l; unsigned v; char c; unsigned long ul;
    for (i = 0; i < 12; i++) dump(d[i]); for (i = 0; i < 5; i++) dump((double)f[i]);
    dump(1.0 / 3.0); dump(0.1 + 0.2); dump(1.1 * 1.1); dump(2.0 - 1e-15); dump(-7.0); dump(100.0); dump((double)100000L); dump(1e20 / 3e-10);
    x = 2.5; y = -1.25; g = x; printf("%g %g %g %g %g %g\n", x + y, x - y, x * y, x / y, -x, g); g += 0.1; dump((double)g); g *= 3; dump((double)g); x += g; dump(x); x -= 1; x *= 2; x /= 7; dump(x); g += 1; g -= 1; dump((double)g);
    printf("%d %d %d %d %d %d\n", x < y, x > y, x <= x, x == y, x != y, !x); if (x) printf("yes\n"); if (!y) printf("no\n"); x = 0; if (!x) printf("zero\n"); printf("%d\n", x || y);
    i = -12345; x = i; dump(x); v = 50000; x = v; dump(x); l = -123456789; x = l; dump(x); x = 1e9; l = x; printf("%ld\n", l); x = -1e9; l = x; printf("%ld\n", l); x = 40000.9; v = x; printf("%u\n", v); x = -300.7; i = x; printf("%d\n", i); x = 65.5; c = x; printf("%c\n", c);
    i = 7; i *= 1.5; printf("%d\n", i); i += 2.7; printf("%d\n", i); l = 10; l /= 0.3; printf("%ld\n", l); c = 10; c *= 2.55; printf("%d\n", c); x = i > 5 ? 1 : 2.5; dump(x); x = (i, 3); dump(x); g = 16777217.0; dump((double)g); g = l; dump((double)g); dump(x > 2 ? 0.7 : 1); return 0;
}
