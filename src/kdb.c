/* kdb: the commands (docs/kdb.md) */
#include <setjmp.h>
#include <signal.h>
#include "kdb.h"

char *sources[20];
static int nsources;
static jmp_buf again;
static int keys;		/* a person types the commands */

void fail(char *text, char *name)
{
	fflush(stdout);
	printf("%s%s\n", text, name);
	longjmp(again, 1);
}

char *octal(u16 n)
{
	static char text[4][8];
	static int k;

	k = k + 1 & 3;
	sprintf(text[k], "%06o", n);
	return text[k];
}

int stopped;
static int running;		/* the breakpoints must be out of the code before the next command */

static void interrupt(int s)
{
	(void)s;
	signal(SIGINT, interrupt);
	if (running) {
		stopped = 1;
		return;
	}
	printf("\n");
	longjmp(again, 1);
}

int truth(char *text)
{
	jmp_buf outer;
	int yes = 1;

	memcpy((char *)outer, (char *)again, sizeof outer);
	if (setjmp(again) == 0)
		yes = condition(text);
	else
		printf("the condition has no value: %s\n", text);
	memcpy((char *)again, (char *)outer, sizeof outer);
	return yes;
}

static int number(char *s, int usual)
{
	if (*s == 0)
		return usual;
	if (*s < '0' || *s > '9')
		fail("a number expected: ", s);
	if (strlen(s) > 5 || atol(s) > 32767L)
		fail("the number is too large: ", s);
	return atoi(s);
}

/* ---- The commands ---- */

static void c_run(char *s)
{
	static char *old;

	if (*s) {
		if (old)
			free(old);
		old = strcpy(malloc((unsigned)strlen(s) + 1), s);
	}
	start(old ? old : "");
	go(0);
}

static void c_kill(char *s)
{
	(void)s;
	killit();
}

static void c_continue(char *s)
{
	go(number(s, -1));
}

static void c_step(char *s)
{
	step(1, 0, number(s, 1));
}

static void c_next(char *s)
{
	step(1, 1, number(s, 1));
}

static void c_stepi(char *s)
{
	step(0, 0, number(s, 1));
}

static void c_nexti(char *s)
{
	step(0, 1, number(s, 1));
}

static void c_finish(char *s)
{
	(void)s;
	finish();
}

static void c_break(char *s)
{
	if (*s)
		addbreak(s, 0);
	else
		showbreaks();
}

static void c_tbreak(char *s)
{
	addbreak(s, 1);
}

static void c_delete(char *s)
{
	delbreak(number(s, 0));
}

static void c_off(char *s)
{
	onbreak(number(s, 0), 0);
}

static void c_on(char *s)
{
	onbreak(number(s, 0), 1);
}

static void c_bt(char *s)
{
	if (*s && !kernel)
		fail("bt PID is for kdb -k", "");
	if (*s) {
		process(number(s, 0));
		setframe(0);
	}
	backtrace_();
}

static void c_ps(char *s)
{
	(void)s;
	if (!kernel)
		fail("ps is for kdb -k", "");
	processes();
}

static void c_frame(char *s)
{
	struct place p;
	struct call c;
	int n = number(s, frame), k;

	if (!alive)
		nobody();
	setframe(n);
	firstcall(&c);
	for (k = 0; k < n; k++)
		nextcall(&c);
	incall(&c, &p);
	printf("#%d %s%s\n", n, wherecall(&c), linetext(&p));
}

static void c_print(char *s)
{
	int form = 0;

	if (*s == '/') {
		form = s[1];
		if (form != 'o' && form != 'd' && form != 'x' && form != 'c')
			fail("/o, /d, /x or /c expected", "");
		for (s += 2; *s == ' '; s++)
			;
	}
	if (*s)
		print(s, form);
	else
		printall();
}

static void c_what(char *s)
{
	printtype(s);
}

static void c_list(char *s)
{
	static struct line l;
	static int next, then, at;	/* the next line, as long as the program and the frame are the same */
	struct place p;
	struct call c;
	char *dot = strrchr(s, ':');
	int mark = 0, k;

	if (*s == 0 && next && then == moment && at == frame) {
		showsource(l.file, next, next + 9, 0);
		next += 10;
		return;
	}
	if (dot) {
		*dot = 0;
		strncpy(l.file, s, sizeof l.file - 1);
		next = number(dot + 1, 1);
	} else if (*s >= '0' && *s <= '9') {
		if (*l.file == 0)
			nearline(&l);
		next = atoi(s);
	} else {
		if (*s) {
			if (!findcode(s, &p))
				fail("no function with the name ", s);
		} else {
			firstcall(&c);
			for (k = 0; k < frame && nextcall(&c); k++)
				;
			incall(&c, &p);
		}
		if (!lineat(&p, &l))
			fail("no lines are known here", "");
		next = l.line;
		if (*s == 0)
			mark = l.line;
	}
	then = moment;
	at = frame;
	next = next > 5 ? next - 5 : 1;
	showsource(l.file, next, next + 9, mark);
	next += 10;
}

static void c_x(char *s)
{
	static u16 at;
	char *dot = strrchr(s, ' ');
	u16 word;
	int k, n = 8;

	/* the last number is the count, if it is not a part of the expression */
	if (dot && dot[1] >= '0' && dot[1] <= '9' && dot > s && !strchr("+-*/%&|^<>=!~( ", dot[-1])) {
		n = atoi(dot + 1);
		*dot = 0;
	}
	if (*s)
		at = addressof(s) & ~1;
	for (k = 0; k < n; k++, at += 2) {
		if (k % 8 == 0)
			printf("%s%s:", k ? "\n" : "", octal(at));
		if (!peek(at, &word)) {
			printf(" no memory");
			break;
		}
		printf(" %s", octal(word));
	}
	printf("\n");
}

static void c_regs(char *s)
{
	int k;

	(void)s;
	if (!alive)
		nobody();
	for (k = 0; k < 6; k++)
		printf("r%d %s  ", k, octal(reg[k]));
	printf("sp %s\n", octal(reg[SP]));
	printf("ps %s", octal(ps));
	if (ovbase)
		printf("  overlay %d", overlay);
	printf("\n");
	showplace(0);
}

static void directory(char *s)
{
	if (nsources == 19)
		fail("too many directories", "");
	sources[nsources++] = s;
}

static void c_source(char *s)
{
	directory(strcpy(malloc((unsigned)strlen(s) + 1), s));
}

static void c_quit(char *s)
{
	(void)s;
	killit();
	exit(0);
}

static void c_help(char *s);

static struct command {
	char *name, *small;
	void (*does)();
	char *text;
} commands[] = {
	"run", "", c_run, "[ARGUMENT...]  start the program; < and > are possible",
	"continue", "c", c_continue, "[SIGNAL]  run to the next stop; 0: without the signal that stopped it",
	"step", "s", c_step, "[N]  run to another line, also in a function with lines",
	"next", "n", c_next, "[N]  the same, but each call runs to its end",
	"stepi", "si", c_stepi, "[N]  do an instruction",
	"nexti", "ni", c_nexti, "[N]  the same, but each call runs to its end",
	"finish", "f", c_finish, "run to the end of the function",
	"break", "b", c_break, "[WHERE [if CONDITION]]  stop there, or show the breakpoints",
	"tbreak", "tb", c_tbreak, "WHERE [if CONDITION]  stop there one time",
	"delete", "", c_delete, "[N]  remove breakpoint N, or all",
	"off", "", c_off, "N  do not stop at breakpoint N",
	"on", "", c_on, "N  stop there again",
	"bt", "", c_bt, "[PID]  show the calls that wait. kdb -k: first select this process",
	"frame", "", c_frame, "[N]  take the names from call N of `bt`",
	"print", "p", c_print, "[/o|/d|/x|/c] [EXPRESSION]  show a value, or the arguments and the variables",
	"what", "", c_what, "EXPRESSION  show the type of a value",
	"list", "l", c_list, "[WHERE]  show the source, and then the next lines",
	"x", "", c_x, "ADDRESS [N]  show N words of the memory",
	"regs", "r", c_regs, "show the registers",
	"source", "", c_source, "DIRECTORY  look for the source also there",
	"ps", "", c_ps, "kdb -k: show the processes",
	"kill", "", c_kill, "end the program",
	"help", "?", c_help, "show the commands",
	"quit", "q", c_quit, "end kdb",
	0
};

static void c_help(char *s)
{
	struct command *c;

	(void)s;
	for (c = commands; c->name; c++)
		printf("%-9s%-3s %s\n", c->name, c->small, c->text);
	printf("WHERE: FUNCTION, FUNCTION+OCTAL, FILE:LINE, LINE or *ADDRESS\n");
}

/* The start of a name is sufficient if no other command has the same start. */
static struct command *find(char *name)
{
	struct command *c, *found = 0;
	int n = strlen(name);

	for (c = commands; c->name; c++)
		if (strcmp(c->small, name) == 0 || strcmp(c->name, name) == 0)
			return c;
	for (c = commands; c->name; c++)
		if (strncmp(c->name, name, n) == 0) {
			if (found)
				fail("more than one command begins so: ", name);
			found = c;
		}
	if (found == 0)
		fail("no such command: ", name);
	return found;
}

static void commandline(char *line)
{
	char *s = line;
	static char before[WORDS];
	char name[20];
	struct command *c;
	int k;

	while (*s == ' ' || *s == '\t')
		s++;
	k = strlen(s);
	while (k && (s[k - 1] == '\n' || s[k - 1] == ' ' || s[k - 1] == '\t'))
		s[--k] = 0;
	if (*s == '#')
		return;
	if (*s == 0) {			/* a step or a list again */
		if (!*before)
			return;
		s = strcpy(line, before);
	}
	*before = 0;
	for (k = 0; k < 19 && *s && *s != ' ' && *s != '/'; k++)
		name[k] = *s++;
	name[k] = 0;
	while (*s == ' ')
		s++;
	c = find(name);
	forget();
	settle();
	if (c->does == c_step || c->does == c_next || c->does == c_stepi || c->does == c_nexti)
		sprintf(before, "%s %.20s", c->name, s);
	else if (c->does == c_list || c->does == c_x)
		strcpy(before, c->name);
	if (c->does == c_step || c->does == c_next || c->does == c_stepi || c->does == c_nexti || c->does == c_continue
	    || c->does == c_finish || c->does == c_run)
		setframe(0), running = 1;
	(*c->does)(s);
}

int main(int argc, char **argv)
{
	static char line[WORDS];
	int k = 1;

	while (argc - k >= 2 && strcmp(argv[k], "-s") == 0) {
		if (nsources < 19)
			directory(argv[k + 1]);
		k += 2;
	}
	kernel = argc > k && strcmp(argv[k], "-k") == 0;
	k += kernel;
	if (argc - k < !kernel || argc - k > 2 - kernel) {
		fprintf(stderr, "usage: kdb [-s DIRECTORY]... PROGRAM [CORE]\n       kdb [-s DIRECTORY]... -k [KERNEL]\n");
		return 2;
	}
	keys = isatty(0);
	setlinebuf(stdout);
	openprogram(argc > k ? argv[k] : "/unix");
	opentable();
	if (kernel)
		openkernel();
	if (setjmp(again) == 0 && k + 1 < argc) {
		opencore(argv[k + 1]);
		showplace(0);
	}
	signal(SIGINT, interrupt);
	for (;;) {
		setjmp(again);
		running = stopped = 0;
		if (keys) {
			printf("kdb> ");
			fflush(stdout);
		}
		if (fgets(line, sizeof line, stdin) == 0)
			break;
		commandline(line);
	}
	killit();
	return 0;
}
