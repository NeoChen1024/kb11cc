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
/* a character in the word of the fields before it */
struct head { unsigned length:4, version:4; unsigned char kind; int size; unsigned more:3; char name[3]; } head = {5, 4, 200, 1234, 7, {'a', 'b', 'c'}}, heads[2] = {{1, 2, 3, 4, 5, {6, 7, 8}}, {9}};
int fields(struct head *p) { p->kind = 77; p->length = 9; p->kind++; p->version += 5; p->name[0] = p->length; p->more = p->kind; return p->length + p->version * 100 + p->kind + p->name[0] + p->more; }
/* The same long with two names: the carry must not change the high half before it is added */
struct two { int w; long l; } pair = { 1, 0x3ffffL }, *again = &pair;
long sums[2] = { 0x1ffffL, 0x28001L };
void twice_(long *p, long *q) { *p += *q; p[1] -= q[0]; again->l += pair.l; }

/* A loop must not use a place before or behind it if it does not use it on the way: here the address is odd */
void maybe(int *p, int n, int k) { int i; for (i = 0; i < n; i++) if (k) *p += i; }
void (*maybe_)(int *, int, int) = maybe;

int main() {
    static char *words[] = {"-ab", "--", "c", "-d"}; int k;
    int i; for (i = 0; i < 260; i += 37) printf("%lu ", both(i, 0x123456L * i)); printf("\n");
    for (k = 0; k < 6; k++) printf("%d ", option(words, k < 2 ? 0 : k - 2)); printf("\n");
    printf("%d %d\n", lastone(17, 1), lastone(2, 5));
    printf("%d %d %d %d %d %s\n", head.length, head.version, head.kind, head.size, head.more, head.name[2] == 'c' ? "c" : "?");
    printf("%d %d %d %d %d %d\n", heads[0].version, heads[0].kind, heads[0].more, heads[0].name[2], heads[1].length, fields(&heads[0]));
    { static int list[] = {4, 9, 16, 25}; place2 = list; k = take(3); k = k * 100 + take(5); k += take(1); printf("%d %d %d\n", k, sum, (int)(place2 - list)); }
    twice_(sums, sums); printf("%ld %ld %ld\n", sums[0], sums[1], pair.l);
    maybe_((int *)1, 5, 0); maybe_(&pair.w, 5, 1); maybe_((int *)1, 0, 1); printf("%d\n", pair.w);
    return 0;
}
