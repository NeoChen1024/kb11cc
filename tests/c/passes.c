/* oracle: host. Programs that a pass of the optimizer did wrong before. */
#include <stdio.h>
typedef unsigned char U8;
typedef unsigned long U32;
/* x + 1 went behind the operation that uses x and x + 1 */
U32 both(int a, U32 s) { U8 x = a; x ^= (U32)x + 1; return s ^ (U32)x ^ 5; }
int main() {
    int i; for (i = 0; i < 260; i += 37) printf("%lu ", both(i, 0x123456L * i)); printf("\n");
    return 0;
}
