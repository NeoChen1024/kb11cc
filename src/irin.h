/* The reader of the files between the passes. */
#include "irfile.h"

/* The input is the file 0. */
extern u8 *ip;			/* the rest of the item */
extern int source;		/* ip is not in the buffer of the file */
int next(void);			/* the code of the next item */
int num(void);
char *name_(void);		/* it stays up to the next item */
void skip(int c);		/* the rest of an item with this code */
extern void (*onname)();	/* (char *name, int c): skip() calls it for each name of a function or an object, if it is not 0 */
extern void (*onasm)();		/* (char *text): for each line for the assembler */
int nextlabel(u16 *line);	/* the label in the next item, or 0. It can go over an X_LINE, whose number is then in `line` */
char *textline(void);		/* a line of X_TEXT */
i32 place(void);		/* of the next item in the file */
void goback(i32 at);
void newinput(void);		/* another file is the file 0 now */
