/* kdb: the process, its registers, and where it stops */
#include <fcntl.h>
#include <signal.h>
#include <sys/param.h>
#include <sys/user.h>
#include <sys/wait.h>
#include <sys/ptrace.h>
#include <machine/reg.h>
#undef PC
#undef R0
#undef R1
#undef R2
#undef R3
#undef R4
#undef R5
#undef R6
#undef R7
#include "kdb.h"

int pid, alive, overlay, signal_;
int moment;
u16 reg[8], ps;
static struct file core;
static u16 stackstart;
static i32 coredata, corestack;
static u16 corebase, coreend;	/* the addresses of its data */

/* In the user structure, from the place of R0 on: /usr/include/machine/reg.h */
static int places[] = { 0, -3, -11, -10, -9, -7, -4, 1, 2 };
#define OVERLAY ((u16)&((struct user *)0)->u_ovdata.uo_curov)
#define AR0 ((u16)&((struct user *)0)->u_ar0)
#define INUSER(at) ((u16)(at) - 0140000)	/* the address of the structure in the kernel */

extern int errno;

static u16 ask(int request, u16 at, u16 data)
{
	u16 word;

	errno = 0;
	word = ptrace(request, pid, (int *)at, (int)data);
	return word;
}

static u16 userword(u16 at)
{
	if (pid)
		return ask(PT_READ_U, at, (u16)0);
	seek_(&core, (i32)at);
	return getword(&core);
}

static void readregs(void)
{
	u16 r0 = INUSER(userword(AR0));
	int k;

	for (k = 0; k < 8; k++)
		reg[k] = userword((u16)(r0 + 2 * places[k]));
	ps = userword((u16)(r0 + 2 * places[8]));
	overlay = ovbase ? userword(OVERLAY) : 0;
	alive = 1;
	moment++;
}

static void pokereg(int n, u16 word)
{
	ask(PT_WRITE_U, (u16)(INUSER(userword(AR0)) + 2 * places[n]), word);
	reg[n] = word;
}

void opencore(char *name)
{
	u16 size;

	core.fd = -1;
	if (!opened(&core, name)) {
		perror(name);
		exit(1);
	}
	signal_ = 0;
	readregs();
	/* the user structure, the data and the stack */
	coredata = ctob((i32)USIZE);
	size = ctob(userword((u16)&((struct user *)0)->u_dsize));
	corestack = coredata + size;
	stackstart = -ctob(userword((u16)&((struct user *)0)->u_ssize));
	corebase = onespace ? 0 : database;	/* the code is then a part of the data */
	coreend = corebase + size;
}

int peek(u16 at, u16 *word)
{
	at &= ~1;
	if (kernel)
		return kernelword(at, word);
	if (pid) {
		*word = ask(PT_READ_D, at, (u16)0);
		return errno == 0;
	}
	if (!alive || at < corebase)
		return filedata(at, word);
	if (at >= stackstart)
		seek_(&core, corestack + (at - stackstart));
	else if (at < coreend)
		seek_(&core, coredata + (at - corebase));
	else
		return 0;
	*word = getword(&core);
	return 1;
}

void nobody(void)
{
	fail(kernel ? "no process is selected: give `bt PID`" : "there is no process: give `run`", "");
}

void here(struct place *p)
{
	if (!alive)
		nobody();
	p->at = reg[PC];
	p->ov = ovbase && p->at >= ovbase ? overlay : 0;
}

/* ---- Breakpoints ---- */

#define MOST 20
#define ALL (MOST + 3)		/* the last ones are for the steps */
#define BPT 3
static struct stop {
	struct place p;
	u16 word;		/* of the code there */
	u8 used, on, once;
	u8 in;			/* the process has BPT there now, and not `word` */
	u16 sp;			/* only with SP from here on, or 0 */
	char *condition;
} stops[ALL];
static int atend;		/* the last stop was also the end of a step */
static int fresh;		/* the program did nothing yet: a breakpoint at its first instruction counts */

/* A word of the code of the process. The overlay must be there. 0: it cannot change. */
static int setcode(struct place *p, u16 word)
{
	int other = p->ov && p->ov != overlay, good;

	if (other)
		ask(PT_WRITE_U, OVERLAY, (u16)p->ov);
	ask(PT_WRITE_I, p->at, word);
	good = errno == 0;
	if (other)
		ask(PT_WRITE_U, OVERLAY, (u16)overlay);
	return good;
}

static void takeout(void)
{
	struct stop *s;

	for (s = stops; s < stops + ALL; s++)
		if (s->in) {
			setcode(&s->p, s->word);
			s->in = 0;
		}
}

static int same(struct place *a, struct place *b)
{
	return a->at == b->at && a->ov == b->ov;
}

static void insert(void)
{
	struct stop *s;

	for (s = stops; s < stops + ALL; s++) {
		if (!s->used || !s->on || !code(&s->p, &s->word))
			continue;
		if (!setcode(&s->p, BPT)) {
			takeout();
			fail("the code cannot change: another process runs this program, or its file has the sticky bit", "");
		}
		s->in = 1;
	}
}

static int stopat(struct place *p)
{
	struct stop *s;

	for (s = stops; s < stops + ALL; s++)
		if (s->used && s->on && same(&s->p, p))
			return 1;
	return 0;
}

static void drop(struct stop *s)
{
	if (s->condition)
		free(s->condition);
	s->condition = 0;
	s->used = 0;
}

void settle(void)		/* before each command: an error can have left these */
{
	stops[MOST].used = stops[MOST + 1].used = stops[MOST + 2].used = 0;
}

/* A temporary stop, for example behind a call: SP is there as it was, so that a deeper call of the same function does not count. */
static void mark(int k, struct place *p, u16 sp)
{
	struct stop *s = &stops[MOST + k];

	s->p = *p;
	s->sp = sp;
	s->once = 0;
	s->on = s->used = 1;
}

static void ended(void)
{
	struct stop *s;

	pid = alive = 0;
	for (s = stops; s < stops + ALL; s++)
		s->in = 0;
	settle();
}

void addbreak(char *text, int once)
{
	struct stop *s;
	char name[80], *rest, *dot;
	struct line l;
	struct place p;
	u16 word;
	int k, n;

	for (k = 0; text[k] && text[k] != ' ' && k < 79; k++)
		name[k] = text[k];
	name[k] = 0;
	for (rest = text + k; *rest == ' '; rest++)
		;
	if (strncmp(rest, "if ", 3) == 0)
		rest += 3;
	else if (*rest)
		fail("`if CONDITION` expected: ", rest);
	p.ov = 0;
	dot = strrchr(name, ':');
	if (*name == '*') {
		p.at = addressof(name + 1);
		if (ovbase && p.at >= ovbase)
			p.ov = overlay;
	} else if (dot || *name >= '0' && *name <= '9') {
		n = atoi(dot ? dot + 1 : name);
		if (dot)
			*dot = 0;
		else {
			nearline(&l);
			strcpy(name, l.file);
		}
		if (!findline(name, n, &p))
			fail("no code of this line in ", name);
	} else {
		dot = strchr(name, '+');
		if (dot)
			*dot++ = 0;
		if (!findcode(name, &p))
			fail("no function with the name ", name);
		if (dot) {
			for (n = 0; *dot >= '0' && *dot <= '7'; dot++)
				n = n * 8 + *dot - '0';
			if (*dot)
				fail("an octal number after + expected: ", dot);
			p.at += n;
		} else
			afterframe(&p);
	}
	if (p.at & 1 || !code(&p, &word))
		fail("no instruction at ", octal(p.at));
	for (s = stops; s < stops + MOST && s->used; s++)
		;
	if (s == stops + MOST)
		fail("too many breakpoints", "");
	s->p = p;
	s->sp = 0;
	s->once = once;
	s->on = s->used = 1;
	s->condition = *rest ? strcpy(malloc((unsigned)strlen(rest) + 1), rest) : 0;
	printf("breakpoint %d: %s%s%s%s\n", (int)(s - stops) + 1, where(&p), linetext(&p), *rest ? " if " : "", rest);
}

void showbreaks(void)
{
	struct stop *s;

	for (s = stops; s < stops + MOST; s++)
		if (s->used) {
			printf("%d: %s%s", (int)(s - stops) + 1, where(&s->p), linetext(&s->p));
			if (s->condition)
				printf(" if %s", s->condition);
			printf("%s\n", s->on ? "" : " (off)");
		}
}

static struct stop *numbered(int n)
{
	static char text[8];

	if (n < 1 || n > MOST || !stops[n - 1].used) {
		sprintf(text, "%d", n);
		fail("no breakpoint ", text);
	}
	return &stops[n - 1];
}

void delbreak(int n)
{
	struct stop *s;

	if (n == 0) {
		for (s = stops; s < stops + MOST; s++)
			drop(s);
		return;
	}
	drop(numbered(n));
}

void onbreak(int n, int on)
{
	numbered(n)->on = on;
}

/* ---- The process ---- */

static char *signals[] = {
	"", "hangup", "interrupt", "quit", "illegal instruction", "trap", "IOT", "EMT", "floating point", "kill", "bus error",
	"segmentation violation", "wrong system call", "broken pipe", "alarm clock", "terminated"
};

static char *signalname(int n)
{
	static char text[20];

	if (n < sizeof signals / sizeof *signals)
		return signals[n];
	sprintf(text, "signal %d", n);
	return text;
}

/* Waits for the next stop. 0: the process ended. */
static int waits(void)
{
	int status, n;
	void (*old)() = signal(SIGINT, SIG_IGN);

	do
		n = wait(&status);
	while (n != pid && n != -1);
	signal(SIGINT, old);
	if (n == -1 || (status & 0377) != 0177) {
		ended();
		if (n != -1 && status & 0177)
			printf("the program ended: %s\n", signalname(status & 0177));
		else if (n != -1)
			printf("the program ended with the code %d\n", status >> 8 & 0377);
		return 0;
	}
	signal_ = status >> 8 & 0377;
	readregs();
	return 1;
}

static void needs(void)			/* a process that can run */
{
	if (kernel)
		fail("kdb -k only reads", "");
	if (!pid)
		nobody();
}

/*
 * Behind a SIGTRAP: a breakpoint at this place, or 0 if it has none. `counts`: one of them is a reason to stop, and it is that one.
 * Two can have one place, for example one of the user at the end of a step.
 */
static struct stop *reached(int *counts)
{
	struct stop *s, *found = 0;
	struct place p;

	*counts = 0;
	reg[PC] -= 2;
	here(&p);
	if (!stopat(&p)) {
		reg[PC] += 2;		/* BPT in the program itself */
		return 0;
	}
	pokereg(PC, reg[PC]);
	for (s = stops; s < stops + ALL; s++)
		if (s->used && s->on && same(&s->p, &p)) {
			if (found == 0)
				found = s;
			if (reg[SP] < s->sp || s->condition && !truth(s->condition))
				continue;
			if (!*counts)
				found = s;
			*counts = 1;
			if (s >= stops + MOST)
				atend = 1;
			if (s->once)
				drop(s);
		}
	return found;
}

#define SIGRETURN 0104547		/* sys sigreturn */

/* An instruction without a signal. sigreturn changes PS, and then no trap comes: this needs a stop where the program goes on. */
static int plainstep(void)
{
	struct call c;
	struct place p;
	u16 word, old;

	fresh = 0;
	here(&p);
	if (!code(&p, &word) || word != SIGRETURN || (firstcall(&c), !nextcall(&c)) || !nextcall(&c) || !code(&c.place, &old)
	    || !setcode(&c.place, BPT)) {
		ask(PT_STEP, (u16)1, (u16)0);
		return waits() && signal_ == SIGTRAP;
	}
	ask(PT_CONTINUE, (u16)1, (u16)0);
	if (!waits())
		return 0;
	setcode(&c.place, old);
	if (signal_ != SIGTRAP)
		return 0;
	pokereg(PC, (u16)(reg[PC] - 2));
	return 1;
}

/*
 * An instruction. 0: another stop, or the end. If a signal waits, its function comes first, and the kernel does not step it. So the
 * program goes on to a temporary stop at this instruction, and the step is behind it. A step with the signal would trap too, but
 * such a trap does not tell if it is the end of the step or a breakpoint, and it can come much later.
 */
static int one(void)
{
	struct stop *s;
	struct place p;
	int counts, n = signal_ == SIGTRAP ? 0 : signal_;
	u16 sp = reg[SP];

	needs();
	if (n == 0)
		return plainstep();
	here(&p);
	mark(2, &p, sp);
	do {
		insert();
		fresh = 0;
		ask(PT_CONTINUE, (u16)1, (u16)n);
		if (!waits())
			return 0;
		takeout();
		if (signal_ != SIGTRAP)
			break;
		if ((u16)(reg[PC] - 2) == p.at && reg[SP] == sp && (p.ov == 0 || p.ov == overlay)) {
			stops[MOST + 2].used = 0;
			pokereg(PC, p.at);
			return plainstep();
		}
		s = reached(&counts);
		if (counts && s < stops + MOST)
			printf("breakpoint %d\n", (int)(s - stops) + 1);
		n = 0;
	} while (s && !counts && !stopped && plainstep());
	stops[MOST + 2].used = 0;
	return 0;
}

/* Runs to a breakpoint or to another stop. 0: the process ended. The result is its number, or -1 for another stop. */
static int run(void)
{
	struct stop *s;
	struct place p;
	int n, counts;

	needs();
	here(&p);
	if (!fresh && stopat(&p) && !one())
		return pid ? -1 : 0;
	for (;;) {
		insert();
		fresh = 0;
		n = signal_ == SIGTRAP ? 0 : signal_;
		ask(PT_CONTINUE, (u16)1, (u16)n);
		if (!waits())
			return 0;
		takeout();
		if (signal_ != SIGTRAP)
			return -1;
		s = reached(&counts);
		if (s == 0)
			return -1;
		if (counts)
			return (int)(s - stops) + 1;
		if (stopped || !one())
			return pid ? -1 : 0;
	}
}

static int runto(void)			/* 1: at one of these, 0: another stop, or the end */
{
	int n;

	atend = 0;
	n = run();
	settle();
	if (n > 0 && n <= MOST)
		printf("breakpoint %d\n", n);
	return n > MOST;
}

void killit(void)
{
	void (*old)() = signal(SIGINT, SIG_IGN);
	int n;

	if (pid) {
		ask(PT_KILL, (u16)1, (u16)0);
		while ((n = wait((int *)0)) != pid && n != -1)
			;
		ended();
	}
	signal(SIGINT, old);
}

/* The shell starts the program, so that it can have patterns and other files for its input and output. */
void start(char *arguments)
{
	char *line;
	int k;

	if (kernel)
		needs();
	killit();
	line = malloc((unsigned)(strlen(program) + strlen(arguments) + 12));
	sprintf(line, "exec %s%s %s", strchr(program, '/') ? "" : "./", program, arguments);
	fflush(stdout);
	pid = fork();
	if (pid == 0) {
		signal(SIGINT, SIG_DFL);
		ptrace(PT_TRACE_ME, 0, (int *)0, 0);
		execl("/bin/sh", "sh", "-c", line, (char *)0);
		_exit(127);
	}
	free(line);
	if (pid < 0) {
		pid = 0;
		fail("no process", "");
	}
	/* the first stop is that of the shell, which can need its signals */
	for (k = 0; k < 2; ) {
		if (!waits())
			fail("the program did not start", "");
		if (signal_ == SIGTRAP && ++k == 2)
			break;
		ask(PT_CONTINUE, (u16)1, (u16)(signal_ == SIGTRAP ? 0 : signal_));
	}
	fresh = 1;
}

/* ---- Steps ---- */

void showplace(int number)
{
	struct place p;
	struct line l;

	if (number > 0 && number <= MOST)
		printf("breakpoint %d\n", number);
	if (!alive)
		return;
	if (pid && signal_ != SIGTRAP)
		printf("%s\n", signalname(signal_));
	here(&p);
	printf("%s%s\n", where(&p), linetext(&p));
	if (lineat(&p, &l))
		showsource(l.file, l.line, l.line, 0);
}

void go(int n)
{
	needs();
	if (n >= NSIG)
		fail("no such signal", "");
	if (n >= 0)
		signal_ = n;
	showplace(run());
}

/* The next instruction. A call runs to its end, or stops in its function if `in` and its lines are known. 0: another stop. */
static int next(int in)
{
	struct place p, back, to;
	struct line l;
	u16 word, sp;
	int k;

	char *name;

	here(&p);
	name = function(&p);
	/* _sigreturn does not return to sigtramp */
	if (!code(&p, &word) || word >> 6 != 0047 /* JSR PC */ || name && strcmp(name, "sigtramp") == 0)
		return one();
	back = p;
	k = word >> 3 & 7;
	back.at += k >= 6 || (word & 7) == 7 && k >= 2 ? 4 : 2;
	sp = reg[SP];
	if (!one())
		return 0;
	if (in) {
		here(&to);
		if (thunk(to.at, &p))
			to = p;
		if (lineat(&to, &l)) {
			here(&p);
			if (!afterframe(&to) && to.at == p.at)
				return 1;
			mark(1, &to, (u16)0);
		}
	}
	mark(0, &back, sp);
	return runto();
}

void step(int lines, int over, int count)
{
	struct place p, first;
	struct line l, now;
	char *name;
	int k;

	needs();
	while (count-- > 0) {
		here(&p);
		first = p;
		name = function(&p);
		if (name)
			first = fstart;
		if (!lines || !lineat(&p, &l)) {
			if (!(lines || over ? next(!over) : one()) || stopped)
				break;
			continue;
		}
		for (;;) {
			if (!next(!over) || stopped) {
				showplace(0);
				return;
			}
			here(&p);
			k = p.at >= l.from && p.at < l.to;
			if (k && p.ov == first.ov)
				continue;
			name = function(&p);
			if (lineat(&p, &now) && (now.line != l.line || name && (fstart.at != first.at || fstart.ov != first.ov)))
				break;
		}
	}
	showplace(0);
}

void finish(void)
{
	struct call c, caller;
	u16 word;

	needs();
	firstcall(&c);
	caller = c;
	if (!nextcall(&caller) || !code(&caller.place, &word))
		fail("the return address of this function is not known", "");
	mark(0, &caller.place, (u16)(caller.sp));
	runto();
	showplace(0);
	if (atend)
		printf("r0 = %s (%d)\n", octal(reg[0]), (i16)reg[0]);
}
