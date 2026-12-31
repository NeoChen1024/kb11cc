/* The output of k1 and klto, which write several files. */
#include "irfile.h"

FILE *xout;

void putop(int c)
{
	putc(c, xout);
}
