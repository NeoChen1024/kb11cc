/* oracle: cc. Operations on doubles with constants, which the optimizer can replace by others: all bits of the results. Then roundings
   to a float with more values than registers, and conditions behind an operation. */
#include <stdio.h>

double values[] = { 0.0, 1.0, -1.0, 3.0, -7.25, 0.1, -0.3333333333333333, 123456.789, 1.0e20, -4.0e-20, 1.0e20, -1.0e20, 6.0e-20, -3.0e-20, 1.0000001 };
#define COUNT (sizeof values / sizeof *values)
double zero = 0.0;

bits(name, x)
char *name;
double x;
{
	union { double d; int w[4]; } u;

	u.d = x;
	printf(" %s %o,%o,%o,%o", name, u.w[0], u.w[1], u.w[2], u.w[3]);
}

constants(x)
double x;
{
	bits("/2", x / 2.0);
	bits("/4", x / 4.0);
	bits("/-8", x / -8.0);
	bits("/1", x / 1.0);
	bits("/-1", x / -1.0);
	bits("/3", x / 3.0);
	bits("/1024", x / 1024.0);
	bits("/big", x / 85070591730234615865843651857942052864.0);
	bits("*2", x * 2.0);
	bits("2*", 2.0 * x);
	bits("*-2", x * -2.0);
	bits("*1", x * 1.0);
	bits("*-1", x * -1.0);
	bits("*0", x * 0.0);
	bits("+0", x + 0.0);
	bits("0+", 0.0 + x);
	bits("-0", x - 0.0);
	bits("0-", 0.0 - x);
	bits("0/", 0.0 / (x + 1000.0));
	bits("*half", x * 0.5);
	bits("neg", -x);
	if (x < 1.0e18 && x > -1.0e18)
		bits("/half", x / 0.5), bits("/small", x / 0.0009765625);
}

/* An operation, and then its sign */
int signs(x, y)
double x, y;
{
	double t;
	int k = 0;

	t = x + y; if (t < 0) k |= 1; else t = t + 1;
	if (t >= 2) k |= 2;
	t = x - y; if (t >= 0) k |= 4;
	t = x * y; if (t <= 0) k |= 010;
	t = y - x; if (t > 0) k |= 020;
	t = x * 0.25; if (t == 0) k |= 040;
	t = -x; if (t < 0) k |= 0100;
	t = -y; if (t > 0) k |= 0200;
	t = k; if (t != 0) k |= 0400;
	t = y; if (t <= 0) k |= 01000;
	while ((t = t - 1.5) > 0 && k < 04000)
		k += 01000;
	return k;
}

/* The operation before the condition belongs to another value */
int others(x, y)
double x, y;
{
	double t = x + y, u = x * y;
	int k = 0;

	if (t < 0) k = 1;
	if (u < 0) k |= 2;
	y = t * 3.0;
	x = u - t;
	if (y > 0) k |= 4;
	return x + y + t > u ? k | 010 : k;
}

/* movf from one register to another one is a store, which leaves the flags: here they are those of left */
double left;

double behind(x, y)
double x, y;
{
	double r = x + 5.0;

	left = y - 10.0;
	return r;
}

double before(x, y)
double x, y;
{
	double r = x - 5.0;

	left = y + 10.0;
	return r;
}

double (*calls[])() = { behind, before };

int called(x, n, kind)
double x;
{
	double v, w;
	int k = 0;

	if (kind) {
		w = (*calls[n])(0.0, 0.0);
		v = x + 1.0;
		left = w;
	} else {
		v = (*calls[n])(0.0, 0.0);
		if (v < 0.0)
			k = 1;
	}
	left = v;
	return k;
}

/* More values than registers, and all are in use up to the end. cc ignores a cast to float, so the roundings are assignments. */
#define ROUND(to, x) (r = (x), to = r)
double rounds(a, b, c, d, n)
double a, b, c, d;
{
	float e = a * b, f = b + c, g = c - d, r;
	double h, i, j, k, l = a * c;
	int m;

	ROUND(h, a / 3.0);
	ROUND(i, b * d);
	ROUND(j, c * 0.1);
	ROUND(k, a + 1.0e-9);
	for (m = 0; m < n; m++) {
		e += h * i;
		f = f * 0.5 + j;
		g -= k * 0.125;
		ROUND(h, h + g * 0.01);
		ROUND(i, i - l * 0.001);
		ROUND(l, l);
		l = l / 2.0 + d;
	}
	bits("e", (double)e); bits("f", (double)f); bits("g", (double)g); bits("h", h); bits("i", i); bits("j", j); bits("k", k); bits("l", l);
	/* cc changes the order of a long sum */
	a += b; a += c; a += d; a += e; a += f; a += g; a += h; a += i; a += j; a += k; a += l;
	return a;
}

/* Small functions, in the place of their calls or not */
double scale(x, y) double x, y; { double t = x * y + 1.5, u = x - y * 0.3; t = t * u + x; u = u * t - y; return t * 0.01 + u * 0.02 + 0.5; }
double times(x) double x; { return x * 2.0 / 4.0; }

main()
{
	int i, j;
	float sum = 0;
	double s = 1;

	/* near the limits of the exponent. cc does not round a constant like 8.0e37 correctly */
	values[10] *= 8.0e17;
	values[11] *= 8.0e17;
	values[12] *= 1.0e-19;
	values[13] *= 1.0e-19;
	for (i = 0; i < COUNT; i++) {
		printf("%d:", i);
		constants(values[i]);
		printf("\n");
	}
	for (i = 1; i < 8; i++)
		for (j = 0; j < 8; j++)
			printf("%o,%o ", signs(values[i], values[j]), others(values[i], values[j]));
	printf("\n");
	printf("%d %d\n", called(1.0, 0, 0), called(1.0, 1, 0));
	for (i = 1; i < 7; i++) {
		bits("sum", rounds(values[i], values[i + 1], values[1], values[3], i));
		printf("\n");
	}
	for (i = 0; i < 20; i++) {
		sum += values[i % 8] * values[3];
		s = times(scale(s, 0.5)) + zero;
	}
	bits("float", (double)sum);
	bits("s", s);
	printf("\n");
	return 0;
}
