/*
 * The tests of libtmpmem (src/tmpmem.h), for a host and for 2.11BSD.
 *
 * tmpmem unit                                  fixed cases: the last uses at the first file, writes, discard, pools, errors
 * tmpmem pages SIZE FRAMES PAGES SEED STEPS    random pages against a copy in the memory
 * tmpmem texts SIZE FRAMES SEED STEPS MOST     random texts against texts that the test makes again from their seeds
 *
 * The output ends with "file" or "no file" for the last pool; the exit code is 0 if all is right.
 */
#include <sys/types.h>
#include <sys/time.h>
#include <sys/resource.h>
#include <sys/stat.h>
#include <fcntl.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include "../src/tmpmem.h"

static int bad;
static unsigned long seed;

/* The same numbers on each computer: rand() of 2.11BSD has 15 bits */
static unsigned rnd(unsigned n)
{
	seed = (seed * 1103515245UL + 12345UL) & 0xFFFFFFFFUL;
	return (unsigned)(seed >> 16 & 0x7FFF) % n;
}

static void check(int good, char *what)
{
	if (!good) {
		printf("wrong: %s\n", what);
		bad = 1;
	}
}

static unsigned char room[8 * 1024], room2[8 * 1024];

/* Fills page p of the pool with the byte b and the byte that follows it, or tells if it has them */
static void fill(struct tmpmem *tm, unsigned long p, int b)
{
	unsigned char *s = (unsigned char *)tmpmem_get(tm, p, 1);

	if (s == 0) {
		check(0, "a page for a write");
		return;
	}
	memset(s, b, 1U << tm->shift);
	s[(1U << tm->shift) - 1] = (unsigned char)(b + 1);
}

static int has(struct tmpmem *tm, unsigned long p, int b)
{
	unsigned char *s = (unsigned char *)tmpmem_get(tm, p, 0);
	unsigned k, n = 1U << tm->shift;

	if (s == 0)
		return 0;
	for (k = 0; k < n - 1; k++)
		if (s[k] != (unsigned char)b)
			return 0;
	return s[n - 1] == (unsigned char)(b ? b + 1 : 0);
}

static long filesize(int fd)
{
	struct stat st;

	return fstat(fd, &st) < 0 ? -1L : (long)st.st_size;
}

static void arguments(void)
{
	struct tmpmem tm;

	check(tmpmem_init(&tm, room, 0, 2) < 0, "size 0");
	check(tmpmem_init(&tm, room, 3, 2) < 0, "size 3");
	check(tmpmem_init(&tm, room, 100, 2) < 0, "size 100");
	check(tmpmem_init(&tm, room, 32768U, 1) < 0, "size 32768");
	check(tmpmem_get(&tm, 0L, 0) == 0, "a page after a wrong size");
	check(tmpmem_init(&tm, room, 64, 0) < 0, "no frame");
	check(tmpmem_init(&tm, room, 64, TMPMEM_MAX_FRAMES + 1) < 0, "too many frames");
	check(tmpmem_init(&tm, room, 16384, 1) == 0, "size 16384");
	check(tmpmem_init(&tm, room, 1, TMPMEM_MAX_FRAMES) == 0, "size 1");
}

/* The first page in the file: the frame of the least recent use goes. Without the uses before it, page 1 went: the fault of ecalc. */
static void first(void)
{
	struct tmpmem tm;
	unsigned char *a, *b, *c;

	tmpmem_init(&tm, room, 64, 2);
	a = (unsigned char *)tmpmem_get(&tm, 0L, 1);
	*a = 'a';
	b = (unsigned char *)tmpmem_get(&tm, 1L, 1);
	*b = 'b';
	check(tm.fd < 0, "a file for two pages in two frames");
	c = (unsigned char *)tmpmem_get(&tm, 2L, 1);
	*c = 'c';
	check(tm.fd >= 0 && c != b && *b == 'b' && *c == 'c', "2 frames: pages 0 1 2, the last two stay");
	check(tm.spills == 1 && tm.loads == 0, "2 frames: only page 0 goes to the file");
	a = (unsigned char *)tmpmem_get(&tm, 0L, 0);
	check(a && *a == 'a' && tm.loads == 1, "2 frames: page 0 from the file");
	tmpmem_close(&tm);

	tmpmem_init(&tm, room, 64, 2);
	b = (unsigned char *)tmpmem_get(&tm, 1L, 1);
	*b = 'b';
	a = (unsigned char *)tmpmem_get(&tm, 0L, 1);
	*a = 'a';
	c = (unsigned char *)tmpmem_get(&tm, 2L, 1);
	check(c != a && *a == 'a', "2 frames: pages 1 0 2, the last two stay");
	tmpmem_close(&tm);

	tmpmem_init(&tm, room, 64, 3);
	fill(&tm, 0L, 1);
	fill(&tm, 1L, 2);
	fill(&tm, 2L, 3);
	a = (unsigned char *)tmpmem_get(&tm, 0L, 0);
	c = (unsigned char *)tmpmem_get(&tm, 2L, 0);
	b = (unsigned char *)tmpmem_get(&tm, 3L, 1);
	check(b != a && b != c && *a == 1 && *c == 3, "3 frames: pages 0 1 2 0 2 3, page 1 goes");
	check(tm.spills == 1 && has(&tm, 1L, 2), "3 frames: page 1 in the file");
	tmpmem_close(&tm);
}

/*
 * The clock of the last uses ends at 0xFFFF, and the frames get their places in the order again. Here the last call before the end
 * uses the frame of the least recent use: it must become the most recent one, also for the first page in the file.
 */
static void clock(void)
{
	struct tmpmem tm;
	unsigned char *a, *c;

	tmpmem_init(&tm, room, 64, 2);
	fill(&tm, 0L, 1);
	fill(&tm, 1L, 2);
	while (tm.clock != 0xFFFDU)
		tmpmem_get(&tm, (unsigned long)(tm.clock & 1), 0);
	tmpmem_get(&tm, 1L, 0);
	a = (unsigned char *)tmpmem_get(&tm, 0L, 0);
	check(tm.clock == 3, "the clock after its end");
	c = (unsigned char *)tmpmem_get(&tm, 2L, 1);
	check(a != c && *a == 1 && has(&tm, 1L, 2), "the last use at the end of the clock");
	tmpmem_close(&tm);
}

/* Only a page that changed goes to the file, and a page that the file does not have is not read. */
static void writes(void)
{
	struct tmpmem tm;
	unsigned long p, loads;

	tmpmem_init(&tm, room, 64, 2);
	for (p = 0; p < 6; p++)
		fill(&tm, p, (int)p + 1);
	check(tm.spills == 4 && tm.loads == 0, "6 new pages in 2 frames: 4 writes, no read");
	for (p = 0; p < 6; p++)
		check(has(&tm, p, (int)p + 1), "6 pages after their writes");
	check(tm.spills == 6 && tm.loads == 6, "6 reads: only pages 4 and 5 are written");
	fill(&tm, 2L, 9);
	check(has(&tm, 0L, 1) && has(&tm, 1L, 2), "pages 0 and 1");
	check(tm.spills == 7 && tm.loads == 9, "a changed page is written again");
	for (p = 0; p < 6; p++)
		check(has(&tm, p, p == 2 ? 9 : (int)p + 1), "6 pages at the end");
	loads = tm.loads;
	check(has(&tm, 40L, 0) && tm.loads == loads, "a page behind the file is not read");
	tmpmem_close(&tm);
}

static void discard(void)
{
	struct tmpmem tm;
	unsigned long p, spills, loads;

	tmpmem_init(&tm, room, 64, 4);
	for (p = 0; p < 4; p++)
		fill(&tm, p, (int)p + 1);
	tmpmem_discard(&tm, 2L);
	check(has(&tm, 2L, 0) && has(&tm, 3L, 0) && has(&tm, 0L, 1) && has(&tm, 1L, 2), "discard without a file");
	check(tm.fd < 0, "discard without a file makes none");
	tmpmem_close(&tm);

	tmpmem_init(&tm, room, 64, 2);
	for (p = 0; p < 8; p++)
		fill(&tm, p, (int)p + 1);
	spills = tm.spills;
	check(spills == 6 && filesize(tm.fd) == 6 * 64L, "8 pages: 6 in the file");
	tmpmem_discard(&tm, 3L);
	check(tm.spills == spills && filesize(tm.fd) == 3 * 64L, "discard writes nothing, and the file becomes shorter");
	loads = tm.loads;
	for (p = 3; p < 8; p++)
		check(has(&tm, p, 0), "a page after discard has zeros");
	check(tm.loads == loads, "a page after discard is not read");
	for (p = 0; p < 3; p++)
		check(has(&tm, p, (int)p + 1), "a page before discard stays");
	/* a page behind a discarded page that the file had: there must be no old data between them */
	fill(&tm, 5L, 50);
	fill(&tm, 6L, 60);
	fill(&tm, 7L, 70);
	check(has(&tm, 4L, 0) && has(&tm, 3L, 0) && has(&tm, 5L, 50), "the pages between have zeros");
	tmpmem_discard(&tm, 100L);
	check(has(&tm, 6L, 60) && has(&tm, 7L, 70), "discard behind all pages");
	tmpmem_discard(&tm, 0L);
	check(has(&tm, 0L, 0) && has(&tm, 7L, 0) && filesize(tm.fd) == 0, "discard of all pages");
	tmpmem_close(&tm);
}

static void pools(void)
{
	struct tmpmem a, b, c;
	static unsigned char small[4 * 16];
	unsigned long p;

	tmpmem_init(&a, room, 128, 3);
	tmpmem_init(&b, room2, 256, 2);
	tmpmem_init(&c, small, 16, 4);
	for (p = 0; p < 12; p++) {
		fill(&a, p, (int)p + 1);
		fill(&b, p, (int)p + 101);
		fill(&c, p % 4, (int)p + 201);
	}
	check(a.fd >= 0 && b.fd >= 0 && a.fd != b.fd && c.fd < 0, "two files, and a pool without one");
	for (p = 0; p < 12; p++) {
		check(has(&b, 11 - p, 112 - (int)p), "pool b");
		check(has(&a, p, (int)p + 1), "pool a");
	}
	for (p = 0; p < 4; p++)
		check(has(&c, p, (int)p + 209), "pool c");
	tmpmem_close(&a);
	check(tmpmem_get(&a, 0L, 0) == 0, "a page after close");
	check(has(&b, 0L, 101), "pool b after the close of pool a");
	tmpmem_close(&b);
	tmpmem_close(&c);
}

/*
 * A file that is not there, a write, a read and discard that fail: then each call fails. The test puts a file only for reads or
 * writes in the place of that of the pool. It is a usual file, because neokb11-exec also writes into /dev/null if it is only for
 * reads.
 */
static void errors(void)
{
	struct tmpmem tm;
	struct tmstr t;
	int fds[64], n = 0, fd, out, k;
#ifdef RLIMIT_NOFILE
	struct rlimit old, low;

	getrlimit(RLIMIT_NOFILE, &old);
	low = old;
	low.rlim_cur = 32;
	setrlimit(RLIMIT_NOFILE, &low);
#endif
	close(creat("tmpmem.f", 0644));
	fd = open("tmpmem.f", 0);
	while (n < 64 && (fds[n] = dup(fd)) >= 0)
		n++;
	tmpmem_init(&tm, room, 64, 2);
	check(n < 64, "the files of a process have a limit");
	check(tmpmem_get(&tm, 1L, 1) != 0 && tmpmem_get(&tm, 2L, 1) == 0 && tm.err, "no file");
	for (k = 0; k < n; k++)
		close(fds[k]);
#ifdef RLIMIT_NOFILE
	setrlimit(RLIMIT_NOFILE, &old);
#endif
	check(tmpmem_get(&tm, 1L, 0) == 0, "no page after an error");
	tmpmem_close(&tm);

	tmpmem_init(&tm, room, 64, 2);
	fill(&tm, 0L, 1);
	fill(&tm, 1L, 2);
	fill(&tm, 2L, 3);
	dup2(fd, tm.fd);	/* only for reads */
	check(tmpmem_get(&tm, 3L, 0) == 0 && tm.err, "no write");
	check(tmpmem_get(&tm, 2L, 0) == 0, "no page after an error of a write");
	tmpmem_close(&tm);

	tmpmem_init(&tm, room, 64, 2);
	fill(&tm, 0L, 1);
	fill(&tm, 1L, 2);
	fill(&tm, 2L, 3);
	out = open("tmpmem.f", 1);
	dup2(out, tm.fd);	/* only for writes */
	check(tmpmem_get(&tm, 0L, 0) == 0 && tm.err, "no read");
	close(out);
	tmpmem_close(&tm);

	tmpmem_init(&tm, room, 64, 2);
	fill(&tm, 0L, 1);
	fill(&tm, 1L, 2);
	fill(&tm, 2L, 3);
	dup2(fd, tm.fd);	/* ftruncate needs a file for writes */
	tmpmem_discard(&tm, 0L);
	check(tm.err != 0, "no discard");
	tmpmem_close(&tm);

	tmstr_init(&t, room, 64, 2);
	check(tmstr_put(&t, "abc") == 0 && tmstr_put(&t, "de") == 4, "two texts");
	t.mem.err = 1;
	check(tmstr_put(&t, "f") == TMSTR_NONE && tmstr_get(&t, 0) == 0, "no text after an error");
	close(fd);
	unlink("tmpmem.f");
}

/* tmstr_get without a file does not call tmpmem_get, but the first page in the file and the end of the clock must see its use. */
static void quick(void)
{
	struct tmstr t;
	char a[64], b[64], *x;

	memset(a, 'a', 63);
	memset(b, 'b', 63);
	a[63] = b[63] = 0;
	tmstr_init(&t, room, 64, 2);
	check(tmstr_put(&t, a) == 0 && tmstr_put(&t, b) == 64, "two pages of texts");
	x = tmstr_get(&t, 0);
	check(tmstr_put(&t, "c") == 128 && t.mem.fd >= 0 && strcmp(x, a) == 0, "a text without a file, at the first page in the file");
	tmpmem_close(&t.mem);

	tmstr_init(&t, room, 64, 2);
	tmstr_put(&t, a);
	tmstr_put(&t, b);
	while (t.mem.clock != 0xFFFDU)
		tmstr_get(&t, t.mem.clock & 1 ? 0 : 64);
	tmstr_get(&t, 64);
	x = tmstr_get(&t, 0);
	check(t.mem.clock == 3, "tmstr_get at the end of the clock");
	check(tmstr_put(&t, "c") == 128 && strcmp(x, a) == 0, "a text at the end of the clock, at the first page in the file");
	check(strcmp(tmstr_get(&t, 64), b) == 0 && strcmp(tmstr_get(&t, 128), "c") == 0, "the texts at the end");
	tmpmem_close(&t.mem);
}

/* Bytes with zeros in them: as texts, in one page */
static void bytes(void)
{
	struct tmstr t;
	char a[64], b[64], *p;
	int k;

	for (k = 0; k < 64; k++) {
		a[k] = (char)(k % 3 ? k : 0);
		b[k] = (char)(k % 5 ? 0 : 100 - k);
	}
	tmstr_init(&t, room, 64, 2);
	check(tmstr_putn(&t, a, 30) == 0 && tmstr_putn(&t, b, 30) == 30, "two records in one page");
	check(tmstr_putn(&t, a, 30) == 64, "a record that does not fit goes to the next page");
	check(tmstr_putn(&t, b, 64) == 128 && tmstr_putn(&t, a, 0) == 192 && tmstr_putn(&t, a, 1) == 193, "a page, no byte, a byte");
	check(tmstr_putn(&t, a, 65) == TMSTR_NONE && t.mem.err == 0, "more than a page");
	k = (int)tmstr_putn(&t, b, 1);	/* b[0] is not 0 */
	tmstr_back(&t, (unsigned)k);
	check(tmstr_putn(&t, (char *)0, 0) == (unsigned)k && (p = tmstr_get(&t, (unsigned)k)) != 0 && *p == 0, "no byte from no place: an empty text");
	check((p = tmstr_get(&t, 30)) != 0 && memcmp(p, b, 30) == 0, "the second record");
	check((p = tmstr_get(&t, 64)) != 0 && memcmp(p, a, 30) == 0, "the third record");
	check((p = tmstr_get(&t, 128)) != 0 && memcmp(p, b, 64) == 0, "the record of a page");
	check((p = tmstr_get(&t, 0)) != 0 && memcmp(p, a, 30) == 0 && t.mem.fd >= 0, "the first record, from the file");
	tmpmem_close(&t.mem);
}

/* A text as long as a page, and the 64 KiB of a table of texts */
static void limits(void)
{
	struct tmstr t;
	char text[64];
	unsigned n, k, count = 0;

	tmstr_init(&t, room, 64, 2);
	memset(text, 'x', 63);
	text[63] = 0;
	check(tmstr_put(&t, "a") == 0 && tmstr_put(&t, text) == 64 && tmstr_put(&t, "b") == 128, "a text goes to the next page");
	check(tmstr_put(&t, text) == 192, "a text goes to the next page, also behind one that ends the page");
	tmstr_back(&t, 0);
	for (k = 0; (n = tmstr_put(&t, text)) != TMSTR_NONE; k++) {
		text[0] = (char)('a' + k % 26);
		count++;
	}
	check(count == 1023 && t.mem.err == 0 && t.end == 65472U, "1023 texts of 64 bytes");
	for (k = 1; k < count; k++) {
		char *s = tmstr_get(&t, k * 64);

		if (s == 0 || s[0] != (char)('a' + (k - 1) % 26) || strlen(s) != 63) {
			check(0, "a text of a full table");
			break;
		}
	}
	check(tmstr_put(&t, "") == 65472U && tmstr_put(&t, "12345678") == 65473U, "short texts in the last page");
	check(tmstr_put(&t, text) == TMSTR_NONE && t.mem.err == 0, "no page behind the last page");
	tmstr_back(&t, 500 * 64 + 1);
	check(tmstr_put(&t, "yes") == 500 * 64 + 1, "back into the table");
	check(strcmp(tmstr_get(&t, 500 * 64 + 1), "yes") == 0, "the text after back");
	check(tmstr_get(&t, 500 * 64)[0] == 'a' + 499 % 26 && tmstr_get(&t, 499 * 64)[0] == 'a' + 498 % 26, "back keeps the page");
	memset(text, 'y', 63);
	check(tmstr_put(&t, text) == 501 * 64, "after back, the next page");
	{
		char long_[65];

		memset(long_, 'z', 64);
		long_[64] = 0;
		check(tmstr_put(&t, long_) == TMSTR_NONE && t.mem.err == 0, "a text longer than a page");
	}
	tmpmem_close(&t.mem);
}

static int unit(void)
{
	arguments();
	first();
	clock();
	writes();
	discard();
	pools();
	errors();
	quick();
	bytes();
	limits();
	printf("%s\n", bad ? "wrong" : "unit");
	return bad;
}

/* ---- Random pages against a copy ---- */

static unsigned char *copy;
static unsigned size;

static unsigned char *at(unsigned long p)
{
	return copy + (unsigned)p * size;
}

static int pages(int frames, unsigned long npages, unsigned long steps)
{
	struct tmpmem tm;
	unsigned char *buf = (unsigned char *)malloc(frames * size);
	unsigned char *last[TMPMEM_MAX_FRAMES];
	unsigned long lastpage[TMPMEM_MAX_FRAMES], i, p, near = 0;
	int k, n = 0, j;
	unsigned char *s;

	copy = (unsigned char *)calloc((unsigned)npages, size);
	if (copy == 0 || buf == 0 || tmpmem_init(&tm, buf, size, frames) < 0) {
		printf("no memory, or wrong arguments\n");
		return 1;
	}
	for (i = 0; i < steps; i++) {
		if (rnd(100) < 3) {
			p = rnd((unsigned)npages + 1);
			tmpmem_discard(&tm, p);
			if (p < npages)
				memset(at(p), 0, (unsigned)(npages - p) * size);
			for (k = j = 0; k < n; k++)
				if (lastpage[k] < p) {
					lastpage[j] = lastpage[k];
					last[j++] = last[k];
				}
			n = j;
			continue;
		}
		if (rnd(10) < 7)
			near = (near + rnd(5) + npages - 2) % npages;
		p = rnd(10) < 7 ? near : rnd((unsigned)npages);
		k = rnd(2);
		s = (unsigned char *)tmpmem_get(&tm, p, k);
		if (s == 0 || memcmp(s, at(p), size)) {
			printf("step %lu: page %lu is wrong\n", i, p);
			return 1;
		}
		if (k)
			for (j = rnd(4); j >= 0; j--) {
				unsigned b = rnd(size);

				s[b] = at(p)[b] = (unsigned char)rnd(256);
			}
		/* the results of the last calls, one for each frame */
		if (n == frames)
			n--;
		for (k = n; k > 0; k--) {
			last[k] = last[k - 1];
			lastpage[k] = lastpage[k - 1];
		}
		last[0] = s;
		lastpage[0] = p;
		n++;
		for (k = 0; k < n; k++)
			if (memcmp(last[k], at(lastpage[k]), size)) {
				printf("step %lu: the result of %d calls before, page %lu, is wrong\n", i, k, lastpage[k]);
				return 1;
			}
	}
	for (p = 0; p < npages; p++)
		if ((s = (unsigned char *)tmpmem_get(&tm, p, 0)) == 0 || memcmp(s, at(p), size)) {
			printf("at the end: page %lu is wrong\n", p);
			return 1;
		}
	if (npages <= (unsigned long)frames && tm.fd >= 0) {
		printf("a file, but all pages have a frame\n");
		return 1;
	}
	printf("%s\n", tm.fd >= 0 ? "file" : "no file");
	tmpmem_close(&tm);
	free(copy);
	free(buf);
	return 0;
}

/* ---- Random texts ---- */

static unsigned length(unsigned salt)
{
	unsigned long old = seed;
	unsigned n;

	seed = salt;
	n = rnd(50) ? rnd(size < 32 ? size : 32) : rnd(size);
	seed = old;
	return n;
}

static char *make(char *text, unsigned salt)
{
	unsigned k, n = length(salt);

	for (k = 0; k < n; k++)
		text[k] = (char)('a' + (salt + k * 7 + (k >> 3)) % 26);
	text[n] = 0;
	return text;
}

static int texts(int frames, unsigned long steps, unsigned most)
{
	struct tmstr t;
	char *buf = (char *)malloc(frames * size), *text = (char *)malloc(size), *other = (char *)malloc(size);
	unsigned *number = (unsigned *)malloc(most * sizeof(unsigned)), *salt = (unsigned *)malloc(most * sizeof(unsigned));
	unsigned count = 0, n, a, b;
	unsigned long i;
	char *x, *y;

	if (buf == 0 || text == 0 || other == 0 || number == 0 || salt == 0 || tmstr_init(&t, buf, size, frames) < 0) {
		printf("no memory, or wrong arguments\n");
		return 1;
	}
	for (i = 0; i < steps; i++) {
		n = rnd(100);
		if (n < 55 && count < most) {
			salt[count] = (unsigned)(i & 0x7FFF);
			n = tmstr_put(&t, make(text, salt[count]));
			if (n == TMSTR_NONE) {
				if (t.mem.err || count == 0 || t.end + strlen(text) + 1 <= 65535UL - size) {
					printf("step %lu: no room for a text of %u bytes at %u\n", i, (unsigned)strlen(text) + 1, t.end);
					return 1;
				}
				n = rnd(count);
				tmstr_back(&t, number[n]);
				count = n;
				continue;
			}
			number[count++] = n;
		} else if (n >= 97 && count) {
			n = rnd(60) ? rnd(20) : rnd(count);
			n = n < count ? count - 1 - n : 0;
			tmstr_back(&t, number[n]);
			count = n;
		} else if (count > 1) {
			/* a result stays valid during the next call: that of tmstr_get or of tmstr_put */
			a = rnd(count);
			b = rnd(count);
			x = tmstr_get(&t, number[a]);
			if (n < 60 && count < most) {
				salt[count] = (unsigned)(i & 0x7FFF);
				number[count] = tmstr_put(&t, make(other, salt[count]));
				if (number[count] != TMSTR_NONE)
					b = count++;
				if (x == 0 || strcmp(x, make(text, salt[a]))) {
					printf("step %lu: text %u of %u is wrong after a put\n", i, a, count);
					return 1;
				}
				x = tmstr_get(&t, number[a]);
			}
			y = tmstr_get(&t, number[b]);
			if (x == 0 || y == 0 || strcmp(x, make(text, salt[a])) || strcmp(y, make(other, salt[b]))) {
				printf("step %lu: text %u or %u of %u is wrong\n", i, a, b, count);
				return 1;
			}
		}
	}
	printf("%s\n", t.mem.fd >= 0 ? "file" : "no file");
	tmpmem_close(&t.mem);
	free(buf);
	free(text);
	free(other);
	free(number);
	free(salt);
	return 0;
}

int main(int argc, char **argv)
{
	if (argc == 2 && strcmp(argv[1], "unit") == 0)
		return unit();
	if (argc == 7 && strcmp(argv[1], "pages") == 0) {
		size = (unsigned)atoi(argv[2]);
		seed = (unsigned long)atol(argv[5]);
		return pages(atoi(argv[3]), (unsigned long)atol(argv[4]), (unsigned long)atol(argv[6]));
	}
	if (argc == 7 && strcmp(argv[1], "texts") == 0) {
		size = (unsigned)atoi(argv[2]);
		seed = (unsigned long)atol(argv[4]);
		return texts(atoi(argv[3]), (unsigned long)atol(argv[5]), (unsigned)atoi(argv[6]));
	}
	printf("usage: tmpmem unit | pages SIZE FRAMES PAGES SEED STEPS | texts SIZE FRAMES SEED STEPS MOST\n");
	return 2;
}
