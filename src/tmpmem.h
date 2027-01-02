/*
 * libtmpmem: memory that can be larger than the data space of a PDP-11.
 *
 * tmpmem.o has pages of 2^k bytes. The program gives a buffer for some of them (the frames). While each page number is below the
 * number of frames, page n is in frame n and there is no file. A larger page number creates an unlinked file in /tmp. Then the
 * page that was used least recently gives its frame to the new page, and it goes to the file only if it was written. A page that
 * was never written has zeros.
 *
 * tmstr.o is a table of texts on these pages, with 16-bit numbers. It is the table of names of kld and klto.
 *
 * Both are C89 without stdio and malloc, for 2.11BSD and for a host. An error of the file does not end the program: the call
 * gives 0 or TMSTR_NONE, and `err` of the pool stays set.
 */
#ifndef TMPMEM_H
#define TMPMEM_H

#define TMPMEM_MAX_FRAMES 32
#define TMPMEM_MAX_PAGE 16384		/* so that read() and write() give an int of 16 bits */
#define TMPMEM_EMPTY (~0UL)		/* the page of a frame without one */
#define TMPMEM_CLOCKS 0xFFFFU		/* the clock ends here, also if an unsigned has more than 16 bits */

struct tmpmem {
	unsigned char *frames;
	int shift;			/* a page has 1 << shift bytes */
	int nframes;
	int fd;				/* the file, or -1 */
	int err;			/* not 0 after an error: then each call gives 0 */
	unsigned clock;			/* counts the calls of tmpmem_get */
	int last;			/* the frame of the last call */
	unsigned long top;		/* the file has no data for this page and for those behind it */
	unsigned long page[TMPMEM_MAX_FRAMES];	/* in each frame, or TMPMEM_EMPTY */
	unsigned used[TMPMEM_MAX_FRAMES];	/* the clock at the last use of each frame */
	unsigned char dirty[TMPMEM_MAX_FRAMES];	/* the file does not have the contents of this frame */
	unsigned long spills, loads;	/* pages written to the file, and read from it */
};

/*
 * buf has nframes * size bytes. size is a power of 2, at most TMPMEM_MAX_PAGE, and nframes is 1 to TMPMEM_MAX_FRAMES. Otherwise the
 * result is -1, and the pool has an error.
 */
int tmpmem_init(struct tmpmem *tm, void *buf, unsigned size, int nframes);

/*
 * The page, or 0 after an error. changes != 0 tells that the program writes into it. The results of the last nframes calls stay valid
 * together: a page leaves its frame only if the calls after it need nframes other pages. page * size must fit in an off_t.
 */
void *tmpmem_get(struct tmpmem *tm, unsigned long page, int changes);

/* Forgets page `first` and all pages behind it, without writes to the file. They have zeros again. */
void tmpmem_discard(struct tmpmem *tm, unsigned long first);

/* Closes the file. Then only tmpmem_init can use the pool again. */
void tmpmem_close(struct tmpmem *tm);

/*
 * A table of texts. Each text is in one page, so it is not longer than the page with its 0 byte. The number of a text is its place,
 * and all texts together have less than 64 KiB. tmstr_putn keeps bytes that can have a 0, at most a page of them.
 */
struct tmstr {
	struct tmpmem mem;
	unsigned end;			/* the number of the next text */
};
#define TMSTR_NONE 0xFFFFU		/* no text has this number */

int tmstr_init(struct tmstr *t, void *buf, unsigned size, int nframes);	/* as tmpmem_init */
unsigned tmstr_put(struct tmstr *t, const char *s);	/* the number of a copy of s; TMSTR_NONE if there is no room, or an error */
unsigned tmstr_putn(struct tmstr *t, const void *s, unsigned n);	/* as tmstr_put, for n bytes; n = 0 takes 1 byte, a 0 */
char *tmstr_get(struct tmstr *t, unsigned n);		/* the text, valid as a result of tmpmem_get; 0 after an error */
void tmstr_back(struct tmstr *t, unsigned n);		/* forgets this text and all after it */

#endif
