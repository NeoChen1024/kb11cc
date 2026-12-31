/*
 * The D format of the PDP-11, without the floating point of the computer: a sign, 8 bits of exponent + 128, and 55 bits
 * behind a 1 that is not there. The value of the 1 and these bits is from 0.5 up to 1. The results are rounded to the
 * nearest number, and up in the middle, as the FP11 does.
 */
#include "k1.h"

#define N 26			/* words of a large number, the low one first: 10**58 * 2**64 has 257 bits */

static int top(u16 *a)		/* the number of bits */
{
	int i, n;
	u16 w;

	for (i = N - 1; i >= 0; i--)
		if (a[i]) {
			for (n = 16 * i, w = a[i]; w; w >>= 1)
				n++;
			return n;
		}
	return 0;
}

static void shift(u16 *a, int n)	/* to the left; to the right for n < 0 */
{
	int i, w, b;
	u32 v;

	if (n >= 0) {
		w = n >> 4;
		b = n & 15;
		for (i = N - 1; i >= 0; i--) {
			v = i - w >= 0 ? (u32)a[i - w] << 16 : 0;
			if (i - w - 1 >= 0)
				v |= a[i - w - 1];
			a[i] = (u16)(v >> (16 - b));
		}
		return;
	}
	n = -n;
	w = n >> 4;
	b = n & 15;
	for (i = 0; i < N; i++) {
		v = i + w < N ? a[i + w] : 0;
		if (i + w + 1 < N)
			v |= (u32)a[i + w + 1] << 16;
		a[i] = (u16)(v >> b);
	}
}

static int compare(u16 *a, u16 *b)
{
	int i;

	for (i = N - 1; i >= 0; i--)
		if (a[i] != b[i])
			return a[i] > b[i] ? 1 : -1;
	return 0;
}

static void minus(u16 *a, u16 *b)
{
	int i;
	u32 v, borrow = 0;

	for (i = 0; i < N; i++) {
		v = (u32)a[i] - b[i] - borrow;
		a[i] = (u16)v;
		borrow = v >> 16 ? 1 : 0;
	}
}

static void plus(u16 *a, u16 *b)
{
	int i;
	u32 v = 0;

	for (i = 0; i < N; i++) {
		v += (u32)a[i] + b[i];
		a[i] = (u16)v;
		v >>= 16;
	}
}

static void times(u16 *a, u16 k, u16 more)
{
	int i;
	u32 v = more;

	for (i = 0; i < N; i++) {
		v += (u32)a[i] * k;
		a[i] = (u16)v;
		v >>= 16;
	}
}

static void largest(u16 *r)
{
	only("a floating constant is too large", (char *)0);
	r[0] = 077777;
	r[1] = r[2] = r[3] = 0177777;
}

/* The number sign * a * 2**e. `more`: the true number is a little larger than a. */
static void pack(int sign, u16 *a, int e, u16 *r)
{
	int n = top(a), i;

	r[0] = r[1] = r[2] = r[3] = 0;
	if (n == 0)
		return;
	e += n + 128;
	/* 56 bits and one for the rounding */
	shift(a, 57 - n);
	times(a, 1, 1);
	shift(a, -1);
	if (top(a) == 57) {
		shift(a, -1);
		e++;
	}
	if (e <= 0)
		return;
	if (e > 255) {
		largest(r);
		if (sign)
			r[0] |= 0100000;
		return;
	}
	for (i = 0; i < 4; i++)
		r[3 - i] = a[i];
	r[0] = (r[0] & 0177) | e << 7 | (sign ? 0100000 : 0);
}

/* The bits of a number go to a, and the result is the exponent for a whole number. */
static int unpack(u16 *f, u16 *a)
{
	int i, e = f[0] >> 7 & 0377;

	for (i = 0; i < N; i++)
		a[i] = 0;
	if (e == 0)
		return 0;
	for (i = 0; i < 4; i++)
		a[3 - i] = f[i];
	a[3] = (a[3] & 0177) | 0200;
	return e - 128 - 56;
}

/* a / b, with a and b not 0: 64 bits and one more that is set if there is a rest. */
static int divide(u16 *a, u16 *b, u16 *q)
{
	int i, e = 0, n = top(a) - top(b);

	for (i = 0; i < N; i++)
		q[i] = 0;
	if (n > 0)
		shift(b, n);
	else
		shift(a, -n);
	e = n;
	for (i = 0; i < 60; i++) {
		shift(q, 1);
		if (compare(a, b) >= 0) {
			minus(a, b);
			q[0] |= 1;
		}
		shift(a, 1);
	}
	if (top(a))
		q[0] |= 1;
	return e - 59;
}

void d_parse(char *s, u16 *r)
{
	static u16 a[N], b[N], q[N];
	int i, e = 0, x = 0, neg = 0, point = 0, digits = 0;

	for (i = 0; i < N; i++)
		a[i] = b[i] = 0;
	for (; (*s >= '0' && *s <= '9') || *s == '.'; s++) {
		if (*s == '.') {
			point = 1;
			continue;
		}
		if (digits < 40) {
			times(a, 10, *s - '0');
			if (top(a))
				digits++;
			e -= point;
		} else
			e += !point;
	}
	if (*s == 'e' || *s == 'E') {
		s++;
		if (*s == '-')
			neg = 1;
		if (*s == '-' || *s == '+')
			s++;
		for (; *s >= '0' && *s <= '9'; s++)
			if (x < 1000)
				x = x * 10 + *s - '0';
		e += neg ? -x : x;
	}
	if (top(a) == 0 || e + digits < -45) {
		r[0] = r[1] = r[2] = r[3] = 0;
		return;
	}
	if (e + digits > 45) {
		largest(r);
		return;
	}
	if (e >= 0) {
		while (e--)
			times(a, 10, 0);
		pack(0, a, 0, r);
		return;
	}
	b[0] = 1;
	while (e++)
		times(b, 10, 0);
	pack(0, q, divide(a, b, q), r);
}

void d_int(i32 v, int uns, u16 *r)
{
	static u16 a[N];
	int i, sign = !uns && v < 0;
	u32 u = sign ? -(u32)v : (u32)v;

	for (i = 0; i < N; i++)
		a[i] = 0;
	a[0] = (u16)u;
	a[1] = (u16)(u >> 16);
	pack(sign, a, 0, r);
}

/* The whole part. */
i32 d_long(u16 *f)
{
	static u16 a[N];
	int e = unpack(f, a);
	u32 v;

	shift(a, e);
	v = (u32)a[1] << 16 | a[0];
	return (i32)(f[0] & 0100000 ? -v : v);
}

void d_add(u16 *x, u16 *y, u16 *r)
{
	static u16 a[N], b[N];
	int i, e = unpack(x, a), f = unpack(y, b), s = x[0] & 0100000, t = y[0] & 0100000;
	u16 *big = a, *small = b;

	if (top(a) == 0 || top(b) == 0) {
		big = top(a) ? x : y;
		for (i = 0; i < 4; i++)
			r[i] = big[i];
		return;
	}
	if (e - f > 120 || f - e > 120) {
		big = e > f ? x : y;
		for (i = 0; i < 4; i++)
			r[i] = big[i];
		return;
	}
	if (e > f) {
		shift(a, e - f);
		e = f;
	} else
		shift(b, f - e);
	if (s == t)
		plus(a, b);
	else {
		if (compare(a, b) < 0) {
			big = b;
			small = a;
			s = t;
		}
		minus(big, small);
	}
	pack(s, big, e, r);
}

void d_mul(u16 *x, u16 *y, u16 *r)
{
	static u16 a[N], b[N], sum[N];
	int i, e = unpack(x, a) + unpack(y, b);

	for (i = 0; i < N; i++)
		sum[i] = 0;
	if (top(a) && top(b))
		for (i = 3; i >= 0; i--) {
			static u16 part[N];
			int k;

			shift(sum, 16);
			for (k = 0; k < N; k++)
				part[k] = a[k];
			times(part, b[i], 0);
			plus(sum, part);
		}
	pack((x[0] ^ y[0]) & 0100000, sum, e, r);
}

void d_div(u16 *x, u16 *y, u16 *r)
{
	static u16 a[N], b[N], q[N];
	int e = unpack(x, a) - unpack(y, b);

	if (top(b) == 0)
		error("a division by 0", (char *)0);
	if (top(a) == 0 || top(b) == 0) {
		r[0] = r[1] = r[2] = r[3] = 0;
		return;
	}
	e += divide(a, b, q);
	pack((x[0] ^ y[0]) & 0100000, q, e, r);
}

int d_cmp(u16 *x, u16 *y)
{
	int i, s = x[0] & 0100000 ? -1 : 1, t = y[0] & 0100000 ? -1 : 1;

	if ((x[0] >> 7 & 0377) == 0)
		s = 0;
	if ((y[0] >> 7 & 0377) == 0)
		t = 0;
	if (s != t)
		return s < t ? -1 : 1;
	if (s == 0)
		return 0;
	for (i = 0; i < 4; i++)
		if (x[i] != y[i])
			return x[i] > y[i] ? s : -s;
	return 0;
}

void d_round(u16 *f)
{
	static u16 a[N];
	int e = unpack(f, a), s = f[0] & 0100000;

	if (top(a) == 0)
		return;
	/* 24 of the 56 bits stay */
	shift(a, -31);
	times(a, 1, 1);
	shift(a, -1);
	pack(s, a, e + 32, f);
}
