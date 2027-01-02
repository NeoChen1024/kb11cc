/* The preprocessor (docs/linker.md, "The preprocessor"): what kcpp.c and kmac.c share. */
#include <stdio.h>
#include "port.h"
#ifdef pdp11
#define memmove(to, from, n) bcopy(from, to, n)		/* that one is also right for texts that overlap */
#endif

/*
 * Text with these bytes is only in the memory, never in a file. A body of a macro has the first group, and text that is read
 * again the second one.
 */
#define PAR 1			/* and 1 + the number of an argument: the argument, with its macros replaced */
#define RAW 2			/* the same: the argument as it is, next to ## */
#define STR 3			/* the same: the argument as a string */
#define COMMA 4			/* a comma that goes away if the variable arguments are empty */
#define OPT 5			/* up to ENDOPT: only if there are variable arguments */
#define ENDOPT 6
#define EDGE 7			/* the characters on both sides are different tokens */
#define PAINT 8			/* the next name is not a macro here */

struct macro {
	struct macro *next;	/* with the same hash */
	u8 flags;
	u8 npar;
	u8 hash;		/* a part of it, for a fast comparison */
	char name[1];		/* and behind it the body; with LATER, the number of both in a table of libtmpmem (kmac.c) */
};
#define FUNCTION 1
#define VARIADIC 2		/* the last argument has all others */
#define BUSY 4			/* the text that is read comes from it */
#define PLAIN 8			/* no name is in the body */
#define BUILTIN 16		/* npar tells which one */
#define NEVER 32		/* #undef */
#define LATER 64		/* see name */
enum { B_FILE, B_LINE, B_DATE, B_TIME, B_COUNTER, B_PRAGMA, B_KEEP };

/* Where the characters come from: a file, or a text in the memory. */
struct source {
	struct source *up;
	u8 *p;			/* the next character, if this is not the innermost one */
	struct macro *macro;	/* the text comes from it */
	u8 *mark;		/* text: the work area before it */
	int isfile, stop;	/* stop: an argument. The reader does not go on behind its end */
	/* a file: */
	u8 *buf, *end, *safe;	/* complete lines up to `safe`, where a 0 is in the place of `held` */
	unsigned size;
	u8 held;
	char eof;
	int fd, line, ifs;
	char *name, *path;	/* path: without the change of a #line */
	int system;		/* the number of the directory in the search */
};
extern struct source *src, *file;	/* the innermost one, and the innermost file */
extern u8 *ip;			/* the next character */

/* The classes of characters */
#define C_NAME 1		/* the first character of a name */
#define C_DIGIT 2
#define C_QUOTE 3
#define C_SLASH 4
#define C_LINE 5
#define C_BACK 6
#define C_POINT 7
#define C_ZERO 8		/* the end of the buffer or of a text */
#define C_MARK 9		/* EDGE and PAINT */
extern u8 class_[256];
extern u8 inname[256];		/* it can be in a name */

extern int old, comments, inif;
extern int outline;		/* the line that the reader of the output counts */

/* kcpp.c */
void fatal(char *s, char *t);
void complain(char *s, char *t);
void warn(char *s, char *t);
u8 *refill(u8 *keep);		/* more lines of the file behind `keep`. The result is its new place, or 0 at the end of the file */
void directive(void);
int endfile(void);		/* 0: that was the last one */
void put(u8 *s, int n);		/* to the output */
void newplace(int n);		/* the next line of the output is n lines after the last one */
extern int last_;		/* the last character in the output */

/* kmac.c */
extern u8 *work, *top;		/* the work area, a stack */
void room(int n);
void append(int c);
void scan(void);
void expandline(u8 *s);		/* the text s with its macros replaced, at top */
struct macro *lookup(u8 *s, int n);
void define(u8 *s, int quiet);
void undefine(u8 *s, int n);
void builtin(char *name, int which);
void listall(void);
void comment(int c);		/* behind the start of a comment, with the second character c: goes to its end */
u8 *literal(u8 *s);		/* the end of a string or a character constant that starts at s, or 0 */
u8 *blanks(u8 *s);
u8 *nameend(u8 *s);
