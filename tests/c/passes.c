/* oracle: host. Programs that a pass of the optimizer did wrong before. */
#include <stdio.h>
typedef unsigned char U8;
typedef unsigned long U32;
/* x + 1 went behind the operation that uses x and x + 1 */
U32 both(int a, U32 s) { U8 x = a; x ^= (U32)x + 1; return s ^ (U32)x ^ 5; }
/* ++p went behind the store of its result, to the load that uses p + 1 */
static char *place = "";
int option(char **v, int i) {
    if (!*place) { if (*(place = v[i]) != '-') return -1; if (place[1] && *++place == '-') { place = ""; return -2; } }
    return *place++;
}
/* the last value of i, which has no value before the loop, became i itself */
int seen; int next(int i) { seen += i; return i > 3 ? i - 3 : -1; } int good(int i, int c) { seen += c; return i + c; }
int lastone(int i, int c) {
    int l, kind = good(3, c); if (kind == 0) return -1;
    while (i >= 0 && good(0, c) + 3 == kind) i = next(l = i);
    if (next(l) == -1) l += 100; return l;
}
/* the load used the new pointer, but this one was only in the memory */
int *place2; int sum;
long along; int take(int op) { int v = 1; switch (op) { case 3: along = *place2; place2++; v = 5; break; case 5: along = -*place2; place2 += 2; break; } sum += v; return along; }
int main() {
    static char *words[] = {"-ab", "--", "c", "-d"}; int k;
    int i; for (i = 0; i < 260; i += 37) printf("%lu ", both(i, 0x123456L * i)); printf("\n");
    for (k = 0; k < 6; k++) printf("%d ", option(words, k < 2 ? 0 : k - 2)); printf("\n");
    printf("%d %d\n", lastone(17, 1), lastone(2, 5));
    { static int list[] = {4, 9, 16, 25}; place2 = list; k = take(3); k = k * 100 + take(5); k += take(1); printf("%d %d %d\n", k, sum, (int)(place2 - list)); }
    return 0;
}
