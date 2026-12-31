/* A tool for tests: a file between the passes as text (docs/ir.md). Usage: irtext <FILE */
#include <stdlib.h>
#include <string.h>
#include "irin.h"

static char *names[] = {
	"L", "S", "L", "S", "add", "sub", "mul", "div", "rem", "and", "or", "xor", "shl", "shr", "udv", "urm", "usr", "neg", "com",
	"mv", "wml", "ps", "cg", "ci", "br", "rt",
	"cw", "cl", "cd", "la", "mc", "mz", "cv", "pm", "sw", "rm", "jp", "jx", "as",
	":", "k", "l", "n", "P", "e", "E", "F", "T", "x", "C", "B", "D", "b", "w", "a", "z", "y", "hsb", "ln", "f", "ty", "pl"
};
static char *conds[] = {"eq", "ne", "lt", "le", "gt", "ge", "lo", "ls", "hi", "hs"};
static char *convs[] = {"bw", "cw", "wl", "ul", "lw", "wd", "ud", "ld", "nd", "dw", "du", "dl", "dn", "df"};

void fatal(char *s)
{
	fprintf(stderr, "irtext: %s\n", s);
	exit(1);
}

static char *named(void)		/* /1 or /2 behind it: so many words of the arguments are in registers */
{
	static char t[2][90];
	static int k;
	char *s = name_();

	k = !k;
	sprintf(t[k], INREGS(s) ? "%s/%d" : "%s", PLAINNAME(s), INREGS(s));
	return t[k];
}

static void numbers(int n)
{
	while (n--)
		printf(" %d", num());
}

static void address(void)
{
	int c = *ip++, off;

	printf(" %c", "spgv"[c & 3]);
	if ((c & 3) == X_G)
		printf("%s", named());
	else
		printf("%d", c < 0360 ? c >> 4 : num());
	if (c & X_OFFSET) {
		off = num();
		printf(off < 0 ? "%d" : "+%d", off);
	}
	if (c & X_INDEX)
		printf(":v%d", num());
}

int main(void)
{
	int c, k, n, t;
	u32 v;
	char *s;

	while ((c = next()) != X_EOF) {
		t = c < X_PLAIN ? XTYPES[c & 7] : 0;
		k = c < X_PLAIN ? c >> 3 : c;
		printf("%s", names[c < X_PLAIN ? k : c - X_PLAIN + X_RET + 1]);
		if (t && k > X_STOREV && k != X_BR)
			printf(" %c", t);
		switch (k) {
		case X_LOAD: case X_LOADV:
			printf(k == X_LOADV ? "%c! %d" : "%c %d", t, num());
			address();
			break;
		case X_STORE: case X_STOREV:
			printf(k == X_STOREV ? "%c!" : "%c", t);
			address();
			numbers(1);
			break;
		case X_PUSH: case X_RET: case X_LABEL: case X_JP: case X_JX: case X_SKIP:
			if (k == X_SKIP)
				printf(" %u", (u16)num());
			else
				numbers(1);
			break;
		case X_NEG: case X_COM: case X_MV: case X_CW: case X_CASE: case X_BETWEEN: case X_PIECE: case X_ENTRY:
			numbers(2);
			break;
		default:
			numbers(3);
			break;
		case X_CALL:
			numbers(1);
			printf(" %s", named());
			numbers(1);
			break;
		case X_BR:
			printf(" %s %c", conds[*ip++], t);
			numbers(4);
			break;
		case X_CL:
			numbers(1);
			v = (u32)(u16)num() << 16;
			printf(" %d", (i32)(v | (u16)num()));
			break;
		case X_CD:
			numbers(1);
			for (n = 0; n < 4; n++, ip += 2)
				printf(" %d", (i16)(ip[0] | ip[1] << 8));
			break;
		case X_LA:
			numbers(1);
			address();
			break;
		case X_COPY:
			address();
			address();
			printf(" %u", (u16)num());
			break;
		case X_CLEAR: case X_PUSHM: case X_RETM:
			address();
			printf(" %u", (u16)num());
			break;
		case X_CV:
			printf(" %s", convs[*ip++]);
			numbers(2);
			break;
		case X_ASM:
			printf(" %s", name_() + 1);
			break;
		case X_SLOT:
			numbers(1);
			printf(" %u", (u16)num());
			n = *ip++;
			printf(" %c", XTYPES[n & 7]);
			if (n & X_ALWAYS)
				printf(" a");
			if (n >> 4)
				printf(" %d", n >> 4);
			break;
		case X_END:
			break;
		case X_TEXT:
			printf(" %d\n", *ip++);
			while (s = textline(), puts(s), strcmp(s, "="))
				;
			continue;
		case X_LINE:
			n = (u16)num();
			printf(" %d", n & (1 << LINEBITS) - 1);
			if (n >> LINEBITS)
				printf(" %d", n >> LINEBITS);
			break;
		case X_PLACE:
			numbers(1);
			/* and as the others */
		case X_FILE: case X_TYPE:
			printf(" %s", name_());
			break;
		case X_FUNC: case X_SEES: case X_DATA: case X_OWN:
			printf(" %s", named());
			break;
		case X_COMMON: case X_ZERO:
			printf(" %s", named());
			printf(" %u", (u16)num());
			break;
		case X_ADDRESS:
			printf(" %s", named());
			numbers(1);
			break;
		case X_BYTES:
			for (k = *ip++, n = 0; n < k; n++)
				printf(n && n % 16 == 0 ? "\nb %d" : " %d", *ip++);
			break;
		case X_WORDS:
			for (k = *ip++, n = 0; n < k; n++, ip += 2)
				printf(n && n % 16 == 0 ? "\nw %d" : " %d", (i16)(ip[0] | ip[1] << 8));
		}
		putchar('\n');
	}
	return 0;
}
