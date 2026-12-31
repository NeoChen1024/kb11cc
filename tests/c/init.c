/* oracle: host cc. Values at the start of objects. */
#include <stdio.h>
struct in { char c; short s; };
struct out { struct in a[2]; char name[6]; struct in *p; struct { unsigned x:3, :2, y:7; unsigned z:9; } b; double d; };
union u { short s; char c[4]; };
struct in one = { 'a', -5 };
struct out all[] = { { { { 1, 2 }, { 3, 4 } }, "hello", &one, { 5, 99, 300 }, 2.5 }, { { 5, 6, 7, 8 }, { 'x', 'y' }, 0, { 1 } } };
union u un = { 0x4142 };
char text[] = "a\tb\"\\\101\x42" "tail", exact[3] = "abc", *words[] = { "one", "two", "three", 0 };
short matrix[3][2] = { { 1, 2 }, { 3 }, { 5, 6 } }, flat[2][3] = { 1, 2, 3, 4 };
short *middle = &matrix[1][1], *past = matrix[2] + 2; char *in_text = text + 3, *in_string = &"abcdef"[2];
int (*show)(const char *, ...) = printf;
static float half = 1 / 2.0, minus = -0.75; long big = 100000L * 3, neg = -1; unsigned char uc = 300 & 255; double fold = (1.5 + 2) * 4 - 1 / 8.0;
enum color { RED, GREEN = 5, BLUE } hue = BLUE; short sizes[] = { RED, GREEN, BLUE, sizeof(char), sizeof text, 'z' - 'a' };
static int counter() { static int n = 10; static char *names[] = { "p", "q" }; return n++ + names[n & 1][0]; }
int main() {
    int i, k = 3; struct in a = { 'q', 7 }, b = a; struct out o = { { { 9, 8 } }, "local", &a }; short v[5] = { 1, 2 }; char s[] = "auto", t[8] = "pad";
    short grid[2][2] = { { 1 }, { k, k * 2 } }; union u w = { 77 }; double e = k / 2.0; char *p = "chars"; int only = { 4 };
    for (i = 0; i < 2; i++)
        printf("%d %d %d %d [%s] %d %d %d %d %g\n", all[i].a[0].c, all[i].a[0].s, all[i].a[1].c, all[i].a[1].s, all[i].name, all[i].p == &one,
            all[i].b.x, all[i].b.y, all[i].b.z, all[i].d);
    printf("%d %d %d %d %s %d\n", one.c, one.s, un.c[0], un.c[1], text, (int)sizeof text);
    for (i = 0; words[i]; i++) printf("%s ", words[i]);
    for (i = 0; i < 6; i++) printf("%d %d ", matrix[i / 2][i % 2], flat[i / 3][i % 3]);
    printf("%d %d %d %c %s\n", *middle, past[-1], (int)(past - middle), *in_text, in_string);
    show("%g %g %ld %ld %d %g %d %.3s\n", half, minus, big, neg, uc, fold, hue, exact);
    for (i = 0; i < 6; i++) printf("%d ", sizes[i]);
    printf("%d %d %d\n", counter(), 0, 0); printf("%d\n", counter());
    printf("%c%d %c%d %d %d %d %d %s %d\n", a.c, a.s, b.c, b.s, o.a[0].c, o.a[0].s, o.a[1].c, o.a[1].s, o.name, o.p->s);
    for (i = 0; i < 5; i++) printf("%d ", v[i]);
    for (i = 0; i < 8; i++) printf("%d ", t[i]);
    printf("%s %d %d %d %d %d %g %s %d\n", s, grid[0][0], grid[0][1], grid[1][0], grid[1][1], w.s, e, p, only);
    return 0;
}
