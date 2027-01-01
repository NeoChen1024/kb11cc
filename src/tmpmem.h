/*
 * A table of texts that can be larger than the memory of a PDP-11: some of its pages are in the memory, and the others in a file
 * of /tmp. If all pages fit in the memory, there is no file.
 */
#define TMPAGE 512		/* a text is in one page, so it is not longer than this */
#define TMMOST 32		/* pages in the memory */

struct pool {
	char *room;
	int pages;
	int file;		/* or -1 */
	u16 end;		/* behind the last text */
	int last;		/* where the last page is. The file does not have it */
	u16 page[TMMOST];	/* which one is there */
	u8 order[TMMOST];	/* the places, and the one of the last use is the first one */
};
void tmstart(struct pool *p, char *room, int pages);	/* room for 3 to TMMOST pages */
u16 tmput(struct pool *p, char *s);	/* keeps a text, and gives its number */
char *tmget(struct pool *p, u16 n);	/* the text, until the second call of tmget or tmput after this one */
void tmback(struct pool *p, u16 n);	/* forgets this text and all that came after it */
void tmfail(char *text);		/* the program has this function, and it does not return */
