/* oracle: host cc, cc. Statements. */
#include <stdio.h>
int sw(n) { switch (n) { case 1: case 2: return 12; case 3: n = 30; break; case 'a': { int k = n; n = k + 1; } default: n++; case 100: n += 5; } return n; }
int nest(a, b) { int r = 0; switch (a) { case 0: switch (b) { case 0: r = 1; break; default: r = 2; } break; case 1: while (b--) { if (b == 3) continue; if (b == 1) break; r += b; } break; } return r; }
int inside(n) { int r = 0; switch (n & 3) { case 0: do { r += 1; case 3: r += 10; case 2: r += 100; case 1: r += 1000; } while ((n -= 4) > 0); } return r; }
int jumps(n) { int i = 0; again: if (i >= n) goto out; i += 3; if (i % 2) goto again; i++; goto again; out: return i; }
int main() {
    int i, j, k; char *p; register int r; static int calls; int i2;
    for (i = 0; i < 5; i++) printf("%d ", sw(i)); printf("%d %d %d\n", sw('a'), sw(100), sw(-7));
    for (i = 0; i < 3; i++) for (j = 0; j < 6; j++) printf("%d ", nest(i, j)); printf("\n");
    for (i = 1; i < 12; i++) printf("%d ", inside(i)); printf("%d %d\n", jumps(10), jumps(0));
    for (i = 0, j = 10; i < j; i++, j--) ; printf("%d %d\n", i, j); for (;;) { if (++calls > 5) break; } printf("%d\n", calls);
    for (p = "text", k = 0; *p; k = (k * 7 + *p++) % 1000) ; printf("%d\n", k); r = 5; do r--; while (r); printf("%d\n", r);
    { int i = 99; { int i = 98; k = i; } k += i; } printf("%d %d\n", i, k); if (i) if (0) k = 1; else k = 2; printf("%d\n", k);
    i = 5; i2 = i++ * 2; printf("%d %d ", i, i2); i2 = --i - 1; printf("%d %d\n", i, i2); i = j = k = 7; printf("%d %d %d\n", i, j, k);
    printf("%d %d %d %d\n", !i, !!i, i > 3 == 1, (i > 3) + (j < 3)); printf("%d\n", i ? j ? 1 : 2 : 3); return 0;
}
