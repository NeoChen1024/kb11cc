/* oracle: cc. An int of 16 bits, and what the types of an operation are. */
#include <stdio.h>
struct bits { unsigned a:1, b:5, c:10; unsigned d:12, e:6; int f; char g, h; }; struct odd { char x[3]; }; struct bits z;
int main() {
    int i = 30000, j; unsigned u = 60000; long l = -70000; char c = -3; unsigned char uc = 0375; unsigned long ul = 4000000000; int *p, *q, a[10]; char *s;
    printf("%d %d %d %d %d %d %d\n", sizeof(struct bits), sizeof(struct odd), sizeof(int), sizeof(long), sizeof(double), sizeof(char *), sizeof a);
    printf("%d %u %d %u\n", i + i, u + u, i * 7, u * 3); printf("%d %d %d %d\n", -7 / 2, -7 % 2, 7 / -2, 7 % -2); printf("%ld %ld %ld %ld\n", l / 7, l % 7, l * 3, l >> 3);
    printf("%u %u %u\n", u / 7, u % 7, u >> 3); printf("%d %d %d\n", c, uc, c < i); printf("%d %d\n", i < u, -1 < 1); printf("%d %d %d\n", l < 0, l < u, (long)i * i > 5);
    printf("%lu %lu %lu %lu\n", ul / 10, ul % 10, ul >> 4, ul * 2); printf("%d %d %d\n", ul > 5, (int)l, (int)ul); printf("%ld %ld\n", (long)u, (long)i);
    j = 3; printf("%d %d %d\n", 1 << j, -100 >> j, 077777 >> j); l = 1; l <<= 20; printf("%ld %ld\n", l, l >> j); c = 100; c += 100; printf("%d\n", c); c = 5; c <<= 5; printf("%d\n", c); uc = 250; uc += 10; printf("%d\n", uc);
    p = a + 2; q = &a[7]; printf("%d %d %d %d\n", q - p, q > p, (char *)q - (char *)p, *&p == a + 2); a[3] = 5; p++; printf("%d %d\n", *p, *p++ + 1); s = (char *)a; s[7] = 1; printf("%d\n", a[3]);
    z.a = 3; z.b = 33; z.c = 1023; z.d = 4097; z.e = 70; z.f = -2; z.g = 200; printf("%d %d %d %d %d %d %d\n", z.a, z.b, z.c, z.d, z.e, z.f, z.g); z.c -= 3; z.b += 2; printf("%d %d %d\n", z.c, z.b, z.d);
    i = -32767 - 1; printf("%d %d %d\n", i, -i, i - 1); printf("%d %d\n", i / 3, i % 10); printf("%d %d\n", 'ab', '\377'); printf("%d %ld %d\n", 0100000, 32768, 0xffff); i = 5; i ^= 3; i |= 16; i &= ~1; printf("%d\n", i);
    l = 100000; i = l; printf("%d\n", i); l = i; printf("%ld\n", l); l = u; printf("%ld\n", l); l = 5; l += i; l -= 3L; l *= -2; l /= 3; l %= 1000; printf("%ld\n", l); l = -5; l |= 0x10000; l &= ~4L; l ^= 1; printf("%ld %ld %ld\n", l, ~l, -l);
    printf("%d %d %d\n", (i = 3) + i * 0, i == 3 && u, l || 0); return 0;
}
