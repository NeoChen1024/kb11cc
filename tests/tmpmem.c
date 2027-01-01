/* The table of texts of src/tmpmem.c against one in the memory. Usage: tmpmem PAGES SEED */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "../src/port.h"
#include "../src/tmpmem.h"

#define MOST 20000
static char *copy[MOST];
static u16 number[MOST];
static int count;

void tmfail(char *text)
{
	printf("%s\n", text);
	exit(2);
}

int main(int argc, char **argv)
{
	int pages = atoi(argv[1]), i, k, n, other;
	char *room = malloc(pages * TMPAGE), text[TMPAGE], *a, *b;
	struct pool p;

	srand(atoi(argv[2]));
	tmstart(&p, room, pages);
	for (i = 0; i < 60000; i++) {
		k = rand() % 100;
		if (k < 55 && p.end < 64000 && count < MOST) {
			n = rand() % 50 ? rand() % 32 : rand() % (TMPAGE - 1);
			for (k = 0; k < n; k++)
				text[k] = 'a' + rand() % 26;
			text[n] = 0;
			copy[count] = strdup(text);
			number[count++] = tmput(&p, text);
		} else if (k >= 97 && count) {
			n = rand() % 60 ? rand() % 20 : rand() % count;
			n = n < count ? count - 1 - n : 0;
			tmback(&p, number[n]);
			while (count > n)
				free(copy[--count]);
		} else if (count > 1) {
			n = rand() % count;
			other = rand() % count;
			a = tmget(&p, number[n]);
			b = tmget(&p, number[other]);
			if (strcmp(a, copy[n]) || strcmp(b, copy[other])) {
				printf("step %d: text %d or %d of %d is wrong\n", i, n, other, count);
				return 1;
			}
		}
	}
	printf("%s\n", p.file < 0 ? "no file" : "a file");
	free(room);
	return argc != 3;
}
