/* The reader of the files between the passes. Each item is in the buffer as a whole. */
#include <unistd.h>
#include <string.h>
#include "irin.h"

void fatal(char *s);

#define SIZE 1364
static u8 buffer[SIZE + 2];
u8 *ip = buffer;
static u8 *last = buffer;	/* the end of what is in the buffer */
static i32 at;			/* its place in the file */
static int ended;
int source;

static void fill(void)
{
	register int n = last - ip;

	if (ended)
		return;
	memcpy((char *)buffer, (char *)ip, n);
	ip = buffer;
	last = buffer + n;
	while (last < buffer + SIZE && (n = read(0, (char *)last, buffer + SIZE - last)) > 0) {
		last += n;
		at += n;
	}
	if (last < buffer + SIZE) {
		ended = 1;
		last[0] = X_EOF;
		last[1] = '\n';
	}
}

int next(void)
{
	if (last - ip < X_LONGEST && !source)
		fill();
	return *ip++;
}

int num(void)
{
	register int c = *ip++;

	if (c < 224)
		return c - 16;
	if (c < 240)
		return (c - 224) << 8 | *ip++;
	c = *ip++;
	return (i16)(c << 8 | *ip++);
}

char *name_(void)
{
	register char *s = (char *)ip;

	while (*ip++)
		;
	return s;
}

i32 place(void)
{
	return at - (last - ip);
}

void goback(i32 to_)
{
	if (to_ <= at && at - to_ <= last - buffer) {
		ip = last - (int)(at - to_);
		return;
	}
	if (lseek(0, (long)to_, 0) < 0)
		fatal("the input must be a file");
	ip = last = buffer;
	at = to_;
	ended = 0;
}

void newinput(void)
{
	ip = last = buffer;
	at = 0;
	ended = 0;
}

int nextlabel(u16 *line)
{
	register u8 *start;
	register int c, l;

	while ((c = next()) == X_BETWEEN || c == X_LINE)
		if (c == X_LINE)
			*line = num();
		else
			skip(c);
	start = ip - 1;
	l = c == X_LABEL ? num() : 0;
	ip = start;
	return l;
}

char *textline(void)
{
	register char *s;

	next();
	for (s = (char *)--ip; *ip != '\n'; ip++)
		;
	*ip++ = 0;
	if (*(u8 *)s == X_EOF)
		fatal("a function without an end");
	return s;
}

/* The parts of each item: n a number, a an address, s a name, c a byte, d the words of a D number, b and w a number of bytes and words. */
static char *parts[] = {"na", "an", "na", "an", "nnn", "nnn", "nnn", "nnn", "nnn", "nnn", "nnn", "nnn", "nnn", "nnn", "nnn", "nnn", "nnn",
	"nn", "nn", "nn", "nnn", "n", "nsn", "nnn", "cnnnn", "n",
	"nn", "nnn", "nd", "na", "aan", "an", "cnn", "an", "nnn", "an", "n", "n", "t",
	"n", "nn", "nnc", "nn", "nn", "nn", "",
	"s", "c", "s", "sn", "sn", "s", "b", "w", "sn", "n", "s", "nnn", "n", "f", "f", "nf"};
void (*onname)(), (*onasm)();

void skip(register int c)
{
	register char *q, *s;
	int k;

	for (q = parts[c < X_PLAIN ? c >> 3 : c - X_PLAIN + X_RET + 1]; *q; q++)
		switch (*q) {
		case 'n':
			num();
			break;
		case 'a':
			k = *ip++;
			if ((k & 3) == X_G) {
				s = name_();
				if (onname)
					(*onname)(s, c);
			} else if (k >= 0360)
				num();
			if (k & X_OFFSET)
				num();
			if (k & X_INDEX)
				num();
			break;
		case 's':
			s = name_();
			if (onname)
				(*onname)(s, c);
			break;
		case 'f':
			name_();
			break;
		case 't':
			s = name_();
			if (onasm)
				(*onasm)(s);
			break;
		case 'c':
			ip++;
			break;
		case 'd':
			ip += 8;
			break;
		case 'b':
			k = *ip++;
			ip += k;
			break;
		case 'w':
			k = *ip++;
			ip += 2 * k;
		}
}
