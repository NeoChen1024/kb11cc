/* Pages of memory with most of them in a file (tmpmem.h) */
#ifndef _POSIX_C_SOURCE
#define _POSIX_C_SOURCE 200112L		/* ftruncate, also with -std=c89 on a host */
#endif
#include <sys/types.h>
#include <errno.h>
#include <fcntl.h>
#include <string.h>
#include <unistd.h>
#include "tmpmem.h"

static unsigned files;			/* that this process made: each pool has its own one */

int tmpmem_init(struct tmpmem *tm, void *buf, unsigned size, int nframes)
{
	int k;

	tm->frames = (unsigned char *)buf;
	tm->fd = -1;
	tm->clock = 0;
	tm->last = 0;
	tm->top = 0;
	tm->spills = tm->loads = 0;
	for (tm->shift = 0; (1U << tm->shift) < size && (1U << tm->shift) < (unsigned)TMPMEM_MAX_PAGE; tm->shift++)
		;
	tm->err = (1U << tm->shift) != size || nframes < 1 || nframes > TMPMEM_MAX_FRAMES;
	if (tm->err)
		nframes = 0;
	tm->nframes = nframes;
	for (k = 0; k < nframes; k++) {
		tm->page[k] = TMPMEM_EMPTY;
		tm->used[k] = 0;
		tm->dirty[k] = 0;
	}
	return tm->err ? -1 : 0;
}

/* The clock is at its end. Each frame gets its place in the order of the last uses, so the order stays. */
static void renumber(struct tmpmem *tm)
{
	unsigned place[TMPMEM_MAX_FRAMES];
	int k, j;

	for (k = 0; k < tm->nframes; k++)
		for (place[k] = 1, j = 0; j < tm->nframes; j++)
			if (tm->used[j] < tm->used[k])
				place[k]++;
	for (k = 0; k < tm->nframes; k++)
		tm->used[k] = place[k];
	tm->clock = tm->nframes + 1;	/* behind all places, for the call that is not at its end */
}

/* A frame without a page, or else the one that was used least recently */
static int victim(struct tmpmem *tm)
{
	int k, old = 0;

	for (k = 0; k < tm->nframes; k++) {
		if (tm->page[k] == TMPMEM_EMPTY)
			return k;
		if (tm->used[k] < tm->used[old])
			old = k;
	}
	return old;
}

static char *decimal(char *p, unsigned n)
{
	char digits[12];
	int k = 0;

	do
		digits[k++] = (char)('0' + n % 10);
	while ((n /= 10) != 0);
	while (k)
		*p++ = digits[--k];
	return p;
}

/* /tmp/tmPID.N. Nobody else needs its name, and a program that this one starts must not keep it in /tmp. */
static int makefile(struct tmpmem *tm)
{
	char name[40], *p;
	int tries;

	for (tries = 0; tries < 20; tries++) {
		memcpy(name, "/tmp/tm", 7);
		p = decimal(name + 7, (unsigned)getpid());
		*p++ = '.';
		*decimal(p, files++) = 0;
		tm->fd = open(name, O_RDWR | O_CREAT | O_EXCL, 0600);
		if (tm->fd >= 0) {
			unlink(name);
			fcntl(tm->fd, F_SETFD, 1);
			return 0;
		}
	}
	return tm->err = -1;
}

/* A page of the file goes into a frame, or from it. A read behind the end of the file gives zeros. */
/* All bytes of a page, also after a signal or a part of them. A read stops at the end of the file. The result is their number. */
static int whole(int fd, unsigned char *p, unsigned size, int writes)
{
	unsigned done = 0;
	int n;

	while (done < size) {
		n = writes ? (int)write(fd, (char *)p + done, size - done) : (int)read(fd, (char *)p + done, size - done);
		if (n < 0 && errno == EINTR)
			continue;
		if (n < 0 || (n == 0 && writes))
			return -1;
		if (n == 0)
			break;
		done += (unsigned)n;
	}
	return (int)done;
}

static int move(struct tmpmem *tm, int frame, int writes)
{
	unsigned char *p = tm->frames + ((unsigned)frame << tm->shift);
	unsigned size = 1U << tm->shift;
	int n;

	if (lseek(tm->fd, (off_t)tm->page[frame] << tm->shift, 0) < 0)
		return tm->err = -1;
	if (writes) {
		if (whole(tm->fd, p, size, 1) != (int)size)
			return tm->err = -1;
		tm->spills++;
		tm->dirty[frame] = 0;
		if (tm->top <= tm->page[frame])
			tm->top = tm->page[frame] + 1;
		return 0;
	}
	n = whole(tm->fd, p, size, 0);
	if (n < 0)
		return tm->err = -1;
	memset(p + n, 0, size - n);
	tm->loads++;
	return 0;
}

void *tmpmem_get(struct tmpmem *tm, unsigned long page, int changes)
{
	register int k;

	if (tm->err)
		return (void *)0;
	k = tm->fd < 0 && page < (unsigned long)tm->nframes ? (int)page : tm->last;	/* without a file, page n is in frame n */
	if (tm->page[k] == page)
		goto found;
	if (tm->fd >= 0 || page >= (unsigned long)tm->nframes) {
		for (k = 0; k < tm->nframes; k++)
			if (tm->page[k] == page)
				goto found;
		if (tm->fd < 0 && makefile(tm) < 0)
			return (void *)0;
		k = victim(tm);
		if (tm->dirty[k] && move(tm, k, 1) < 0)
			return (void *)0;
	}
	tm->page[k] = page;
	tm->dirty[k] = 0;
	if (page < tm->top) {
		if (move(tm, k, 0) < 0)
			return (void *)0;
	} else
		memset(tm->frames + ((unsigned)k << tm->shift), 0, 1U << tm->shift);
found:
	if (++tm->clock == TMPMEM_CLOCKS)
		renumber(tm);
	tm->used[k] = tm->clock;
	tm->last = k;
	if (changes)
		tm->dirty[k] = 1;
	return (void *)(tm->frames + ((unsigned)k << tm->shift));
}

void tmpmem_discard(struct tmpmem *tm, unsigned long first)
{
	int k;

	for (k = 0; k < tm->nframes; k++)
		if (tm->page[k] >= first) {
			tm->page[k] = TMPMEM_EMPTY;
			tm->dirty[k] = 0;
		}
	if (tm->top > first) {
		if (ftruncate(tm->fd, (off_t)first << tm->shift) < 0)
			tm->err = -1;
		tm->top = first;
	}
}

void tmpmem_close(struct tmpmem *tm)
{
	if (tm->fd >= 0)
		close(tm->fd);
	tm->fd = -1;
	tm->err = -1;
}
