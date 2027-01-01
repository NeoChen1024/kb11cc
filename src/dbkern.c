/* kdb -k: the kernel that runs. kdb only reads its memory, and the kernel goes on in this time. */
#include <unistd.h>
#include "kdb.h"

/* The data space of the kernel: its data, the user structure with the stack of a process, and the registers of the devices. */
#define USER 0140000
#define DEVICES 0160000
#define CLICK 64		/* a page of the memory management has a multiple of this size */

/* h/proc.h. The table of the types does not have them, because they are macros. */
static char *states[] = { "-", "sleep", "wait", "run", "idle", "zombie", "stop" };
#define SLEEP 1
#define ZOMBIE 5
#define LOADED 1

int kernel;
static int data = -1, memory = -1;	/* /dev/kmem and /dev/mem */
static i32 user;		/* the place of the user structure that bt PID selected. 0: kdb has its own one */
static struct type proc;
static i32 have = -1;		/* the click in the buffer */
static int from;

void forget(void)		/* what the kernel can have changed */
{
	have = -1;
}

static int look(int fd, i32 at, u16 *word)
{
	static u16 buffer[CLICK / 2];
	i32 click = at & ~(i32)(CLICK - 1);

	if (click != have || fd != from) {
		have = -1;
		lseek(fd, (off_t)click, 0);
		if (read(fd, (char *)buffer, CLICK) != CLICK)
			return 0;
		have = click;
		from = fd;
	}
	*word = buffer[(int)(at - click) >> 1];
	return 1;
}

int kernelword(u16 at, u16 *word)
{
	if (at >= DEVICES)
		return 0;		/* a look at the register of a device can change it */
	if (user && at >= USER)
		return look(memory, user + (at - USER), word);
	return look(data, (i32)at, word);
}

void openkernel(void)
{
	struct symbol s;
	u16 k, now, then;

	data = open("/dev/kmem", 0);
	memory = open("/dev/mem", 0);
	if (data < 0 || memory < 0) {
		perror(data < 0 ? "/dev/kmem" : "/dev/mem");
		exit(1);
	}
	kernel = 1;
	if (!findsymbol("version", 1, &s))
		s.value = 0;
	for (k = 0; k < 80; k++) {
		if (!kernelword(s.value + k, &now) || !filedata(s.value + k, &then)
		    || (now ^ then) >> (s.value + k & 1) * 8 & 0377) {
			fprintf(stderr, "%s is not the kernel that runs\n", program);
			exit(1);
		}
		if ((now >> (s.value + k & 1) * 8 & 0377) == 0)
			break;
	}
}

/* ---- The processes ---- */

static u16 procs, size;
static int count;

static void findprocs(void)
{
	struct type none;

	none.part = -1;
	none.func = 0;
	if (!findtag("proc", &none, &proc))
		fail("the types of the kernel are necessary: kb11cc -g", "");
	size = sizeoftype(&proc);
	procs = addressof("&proc[0]");
	count = addressof("nproc");
}

/* The place of its user structure in the memory. 0: it is not there. */
static i32 userof(u16 p)
{
	if (!((int)memberof(&proc, p, "p_flag") & LOADED) || (int)memberof(&proc, p, "p_stat") == ZOMBIE)
		return 0;
	return (memberof(&proc, p, "P_addr") & 0177777L) * CLICK;
}

void processes(void)
{
	struct type userstruct;
	struct member command;
	u16 p, w, current;
	i32 place;
	int k, n, state;
	char *s;

	findprocs();
	if (!findtag("user", &proc, &userstruct) || !findmember(&userstruct, "u_comm", &command, 0))
		fail("the types of the kernel are necessary: kb11cc -g", "");
	place = user;
	user = 0;
	current = addressof("u.u_procp");
	user = place;
	printf("     PID  PPID   UID  PRI  STATE   ADDRESS  COMMAND         WAITS FOR\n");
	for (k = 0, p = procs; k < count; k++, p += size) {
		state = memberof(&proc, p, "p_stat");
		if (state == 0)
			continue;
		printf("%c %5d %5d %5u ", p == current ? '>' : ' ', (int)memberof(&proc, p, "p_pid"),
		    (int)memberof(&proc, p, "p_ppid"), (u16)memberof(&proc, p, "p_uid"));
		printf("%4d  %-6s  %s", state == ZOMBIE ? 0 : (int)memberof(&proc, p, "P_pri"),
		    state > 0 && state < 7 ? states[state] : "?", octal(p));
		place = userof(p);
		s = state == ZOMBIE ? "" : "   (swapped out)";
		n = 0;
		if (place)
			for (s = "", printf("   "); n < 14 && look(memory, place + command.place + n, &w); n++) {
				w = w >> (command.place + n & 1) * 8 & 0377;
				if (w == 0)
					break;
				putchar((int)(w < ' ' || w > 0176 ? '?' : w));
			}
		printf("%s", s);
		s = state == SLEEP ? dataname((u16)memberof(&proc, p, "P_wchan")) : 0;
		if (s)
			printf("%*s  %s", place ? 14 - n : 1, "", s);
		printf("\n");
	}
}

/* Takes the registers that swtch() of the kernel put into the user structure of a process that waits. */
void process(int id)
{
	struct type userstruct;
	struct member save;
	u16 p, w[8];
	i32 place;
	int k;

	findprocs();
	for (k = 0, p = procs; k < count; k++, p += size)
		if ((int)memberof(&proc, p, "p_stat") && (int)memberof(&proc, p, "p_pid") == id)
			break;
	if (k == count)
		fail("no such process", "");
	place = userof(p);
	if (!place)
		fail("the process is not in the memory", "");
	if (!findtag("user", &proc, &userstruct) || !findmember(&userstruct, "u_rsave", &save, 0))
		fail("the types of the kernel are necessary: kb11cc -g", "");
	for (k = 0; k < 8; k++)
		if (!look(memory, place + save.place + 2 * k, &w[k]))
			fail("no memory", "");
	user = place;
	/* r2 to r5, sp, the stack of the network, the overlay and the pc */
	reg[0] = reg[1] = 0;
	for (k = 0; k < 5; k++)
		reg[k + 2] = w[k];
	reg[PC] = w[7];
	overlay = w[6];
	ps = 0;
	alive = 1;
	moment++;
}
