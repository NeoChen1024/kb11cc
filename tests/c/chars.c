/* oracle: host cc, cc. Loops with characters: copies with a test, comparisons, and a pointer behind its loop. */
#include <stdio.h>

char from[] = "some text", to[40], line[] = { 'a', -3, 127, -128, 'z', 0 };
unsigned char bytes[] = { 200, 100, 255, 3, 0 }, other[8];

char *copy(d, s) char *d, *s; { while (*d++ = *s++) ; return d - 1; }
int both(d, s) char *d, *s; { char c; int n = 0; while (c = *d++ = *s++) n += c; return n; }
int large(d, s) unsigned char *d, *s; { int n = 0; while (*d++ = *s++) n++; return n; }
int upto(d, s) char *d, *s; { char *p = d; while ((*p++ = *s++) > 0) ; return p - d; }
int length(s) char *s; { char *p = s; while (*p++) ; return p - s - 1; }
char *find(s, t) char *s, *t; { char c = t[1]; do if (*s == c) return s; while (*s++); return 0; }
int below(s, c) char *s; char c; { int n = 0; for (; *s; s++) if (*s < c) n++; return n; }
int same_(s, t) unsigned char *s, *t; { unsigned char c = t[0]; int n = 0; while (*s) if (c == *s++) n++; return n; }
int last(s) char *s; { while (*s++) ; return s[-2]; }

int steps(p)
	char *p;
{
	int n = 0;

	for (;;)
		switch (*p++) {
		case 's': n += *p; break;
		case 'o': n += p[1]; p++; break;
		case 0: return n + p[-2];
		default: n++;
		}
}

int main()
{
	char *end = copy(to, from);

	printf("%d %s %d\n", (int)(end - to), to, *end);
	printf("%d %d %d\n", both(to, line), to[1], to[3]);
	printf("%d %d %d\n", large(other, bytes), other[0], other[2]);
	printf("%d %d %d\n", upto(to, line), length(from), length(""));
	printf("%s %d\n", find(from, "xt"), find(from, "xq") == 0);
	printf("%d %d %d\n", below(line, 'b'), below(line, -2), below(line, 127));
	printf("%d %d %d\n", same_(bytes, bytes + 2), last(from), steps(from));
	return 0;
}
