/* oracle: cc. A global variable that a signal handler changes, and memory that has two addresses, as in a kernel. Needs -vol. */
#include <stdio.h>
#include <signal.h>
int ready, count, *reg, regs[4];
struct device { int status, data; } unit, *units[2];

int on_alarm()
{
	ready = 1;
	unit.status |= 0200;
	return 0;
}

int main()
{
	register struct device *p = &unit;
	int old;

	signal(SIGALRM, on_alarm);
	alarm(1);
	while (ready == 0)
		;
	units[1] = p;
	unit.status &= ~0200;
	alarm(1);
	while ((p->status & 0200) == 0)
		;
	/* these stay one instruction, or keep their order */
	reg = regs;
	old = *reg;
	*reg = 5;
	regs[1] = p->status;
	*reg = old;
	reg[2] |= 6;
	reg[2] &= ~2;
	if (--reg[3] == -1)
		count++;
	count += reg[2] + reg[3];
	printf("%d %d %d %d %d %d\n", ready, regs[0], regs[1], regs[2], regs[3], count);
	return units[1]->data;
}
