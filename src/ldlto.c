/*
 * The optimization of a complete program (docs/linker.md). If an object of the command has a second form, klto writes what the
 * program needs as units, and the passes of the compiler make an object from each one. These take the place of the objects.
 */
#include <signal.h>
#include <unistd.h>
#include <fcntl.h>
#include <sys/types.h>
#include <sys/wait.h>
#include "kld.h"

#ifdef pdp11
#ifndef PASSES			/* the Makefile has the place */
#define PASSES "/usr/local/lib/kb11cc/"
#endif
#define TEMP "/tmp/"
#else
#define PASSES ""
#define TEMP ""			/* as of 2.11BSD sees the current directory, but not /tmp */
#endif

static char prefix[30];
static int units;
static char *passes;
static int tight;		/* less text is more important than less time */
static int printing;
static char *script;		/* -F: the assembly of each unit goes through this script of sed */
static char *only;		/* -U: the start of the names of the units, if they stay and there is no link */

static char *join(char *a, char *b)
{
	char *s = malloc((unsigned)(strlen(a) + strlen(b) + 1));

	if (s == 0)
		error(FATAL, "no memory");
	strcpy(s, a);
	return strcat(s, b);
}

static char *temporary(int n, char *end)
{
	static char s[4][40];
	static int k;

	k = k + 1 & 3;
	if (n < 0)
		sprintf(s[k], "%s%s", prefix, end);
	else
		sprintf(s[k], "%s%d%s", prefix, n, end);
	return s[k];
}

void ltoclean(void)
{
	int n;

	if (prefix[0] == 0)
		return;
	unlink(temporary(-1, "p"));
	/* klto can end after some files, and then their number is not known */
	for (n = 0; unlink(temporary(n, "")) == 0 || n < units; n++) {
		unlink(temporary(n, "a"));
		unlink(temporary(n, "b"));
		unlink(temporary(n, ".s"));
		unlink(temporary(n, ".o"));
	}
}

/* The new command is the same one. This variable of the environment tells it what to do. */
#define SMALLER "KLDSIZE"
static char **command;

void smaller(void)
{
	if (prefix[0] == 0 || tight)
		return;
	ltoclean();
	fflush(stdout);
	setenv(SMALLER, "1", 1);
	execvp(command[0], command);
}

static void stop(int s)
{
	(void)s;
	ltoclean();
	_exit(4);
}

static int run(char **args, char *input, char *output)
{
	int status, pid;

	fflush(stdout);
	pid = vfork();
	if (pid == 0) {
		if (input) {
			close(0);
			if (open(input, 0) != 0)
				_exit(127);
		}
		if (output) {
			close(1);
			if (open(output, 1 | O_CREAT | O_TRUNC, 0666) != 1)
				_exit(127);
		}
		execvp(args[0], args);
		_exit(127);
	}
	if (pid < 0 || wait(&status) != pid || status & 0377)
		return 127;
	return status >> 8 & 0377;
}

static int pass(char *name, char *option, char *input, char *output)
{
	char *args[5], *path = join(passes, name);
	int k = 1;

	args[0] = path;
	if (option)
		args[k++] = option;
	if (tight && strcmp(name, "k3"))
		args[k++] = "-size";
	if (getenv("KLDNINL") && strcmp(name, "k2") == 0)
		args[k++] = "-ninl";
	args[k] = 0;
	k = run(args, input, output);
	free(path);
	return k;
}

/*
 * An object from the unit n. The result is 0 if it is right. A file goes away as soon as it is not necessary: the assembly of
 * a large program needs more than the 1 MiB that /tmp can have.
 */
static int compile(int n)
{
	static char *simpler[] = {(char *)0, "-mem", "-whole"};
	char *args[12];
	int k, j;

	for (j = 0; j < 3; j++) {	/* 3: a piece of a function is too large */
		k = pass("k2", simpler[j], temporary(n, ""), temporary(n, "a"));
		if (k == 0)
			k = pass("k4", "-lto", temporary(n, "a"), temporary(n, "b"));
		unlink(temporary(n, "a"));
		if (k != 3)
			break;
	}
	unlink(temporary(n, ""));
	if (k || pass("k3", printing ? "-lto" : (char *)0, temporary(n, "b"), temporary(n, ".s")))
		return 1;
	unlink(temporary(n, "b"));
	if (script) {
		args[0] = "sed";
		args[1] = "-f";
		args[2] = script;
		args[3] = 0;
		k = run(args, temporary(n, ".s"), temporary(n, "a"));
		unlink(temporary(n, ".s"));
		if (k || rename(temporary(n, "a"), temporary(n, ".s")) < 0)
			return 1;
	}
	k = 0;
	args[k++] = join(passes, "kas");
	args[k++] = "-u";
	args[k++] = "-V";		/* only the linker knows the address of a function in an overlay */
	args[k++] = "-g";		/* only the output of k1 -g has lines */
	args[k++] = "-o";
	args[k++] = temporary(n, ".o");
	args[k++] = temporary(n, ".s");
	args[k] = 0;
	k = run(args, (char *)0, (char *)0);
	unlink(temporary(n, ".s"));
	return k;
}

/* The usual link, with the first form of the objects. For example, /tmp is full. */
static char **usual(char **argv)
{
	if (script || only) {
		ltoclean();
		error(FATAL, "a pass of the optimization of the program failed");
	}
	error(WARN, "no optimization of the program: a pass failed");
	ltoclean();
	prefix[0] = 0;
	return argv;
}

/* Whether the file is an object with a second form. */
static int hasform(char *name)
{
	i32 len;
	int k = openfile(name, 2);

	if (k < 0)
		return 0;
	k = k == 0 && header((i32)0) && irplace((i32)0, membersize, &len);
	closefile();
	return k;
}

static u8 overlays[MAXUNIT];		/* of the units; 255: the unit is an argument already */

/* The new objects for an overlay, behind the first n arguments. */
static int put(char **args, int n, int ov)
{
	int k;

	for (k = 0; k < units; k++)
		if ((int)overlays[k] == ov) {
			args[n++] = join(temporary(k, ".o"), "");
			overlays[k] = 255;
		}
	return n;
}

/* The name of an object in the symbols. A unit of -lto has one without the number of this process: two links give the same program. */
char *objectname(char *name)
{
	static char unit[16];
	char *s = strrchr(name, '/');
	int k = strlen(prefix);

	if (k && strncmp(name, prefix, k) == 0) {
		sprintf(unit, "lto.%.10s", name + k);
		return unit;
	}
	return s ? s + 1 : name;
}

/*
 * For a program that needs more than one link, or changes of its assembly, as the kernel: -F SCRIPT, and -U NAME, which makes the
 * units NAME0.o, NAME1.o and so on, and prints the arguments with these units. The next links are then usual ones.
 */
static int own(int argc, char **argv)
{
	int i, n = 1;

	for (i = 1; i < argc; i++)
		if (strcmp(argv[i], "-F") == 0 && i + 1 < argc)
			script = argv[++i];
		else if (strcmp(argv[i], "-U") == 0 && i + 1 < argc)
			only = argv[++i];
		else
			argv[n++] = argv[i];
	argv[n] = 0;
	return n;
}

/* The next link does not see the old objects. So their types go behind the first unit. */
static void keeptypes(char **argv, char *forms)
{
	struct in *s = &in[TEXT];
	i32 here, len, n;
	FILE *f = fopen(temporary(0, ".o"), "a");
	int i;

	if (f == 0)
		error(FATAL, "no file for the types");
	fseek(f, 0L, 2);
	if (ftell(f) & 1)
		putc(0, f);
	for (i = 1; argv[i]; i++) {
		if (!forms[i] || openfile(argv[i], 2))
			continue;
		header((i32)0);
		for (here = firstpart((i32)0, membersize, &len); here; here = nextpart((i32)0, membersize, here + len, &len)) {
			if (partkind != TYPES)
				continue;
			inseek(s, here - 8);
			for (n = len + 8 + (len & 1); n > 0; n--) {
				if (s->left == 0)
					infill(s);
				s->left--;
				putc(*s->p++, f);
			}
		}
		closefile();
	}
	if (fclose(f) == EOF)
		error(FATAL, "no space for the types");
}

static void show(char **args)
{
	while (*++args)
		printf("%s%s", *args, args[1] ? " " : "\n");
	if (fflush(stdout) == EOF)
		error(FATAL, "no space for the arguments");
	exit(0);
}

/* The arguments for the usual link. They are the same if there is nothing to do. */
char **lto(int argc, char **argv)
{
	char **args, *s, *forms;
	int i, n = 2, some = 0, ov = 0, last = 0, k, f;

	argc = own(argc, argv);
	forms = calloc((unsigned)argc, 1);
	if (forms == 0)
		error(FATAL, "no memory");
	for (i = 1; i < argc; i++) {
		s = argv[i];
		if (*s != '-') {
			some |= forms[i] = hasform(s);
			continue;
		}
		if (s[1] == 'l')
			forms[i] = hasform(s);
		while (*++s && *s != 'l' && *s != 'L')
			if (*s == 'r')
				return argv;
			else if (*s == 'Z')
				tight = 1;	/* an overlay has only 8 KiB, and the base has little room too */
			else if (HASTEXT(*s))
				i++;
	}
	if (!some) {
		if (only)
			show(argv);
		return argv;
	}
	command = argv;
	if (getenv(SMALLER)) {
		tight = 1;
		unsetenv(SMALLER);
	}
	/* the other passes are where kld is, if the command gave its place */
	s = strrchr(argv[0], '/');
	passes = PASSES;
	if (s && strcmp(s, "/kld") == 0) {
		passes = join(argv[0], "");
		passes[s - argv[0] + 1] = 0;
	}
	if (only)
		sprintf(prefix, "%.20s", only);
	else
		sprintf(prefix, "%skl%d.", TEMP, getpid());
	signal(SIGINT, stop);
	signal(SIGTERM, stop);
	args = (char **)calloc((unsigned)argc + MAXUNIT + 2, sizeof(char *));
	if (args == 0)
		error(FATAL, "no memory");
	args[0] = join(passes, "klto");
	args[1] = prefix;
	for (i = 1; i < argc; i++)
		args[i + 1] = argv[i];
	filename = 0;
	k = run(args, (char *)0, (char *)0);
	if (k == 2) {
		error(script || only ? FATAL : WARN, "no optimization of the program: it has too many names");
		prefix[0] = 0;
		return argv;
	}
	f = open(temporary(-1, "p"), 0);
	if (k || f < 0) {
		if (f >= 0)
			close(f);
		return usual(argv);
	}
	units = read(f, (char *)overlays, sizeof overlays);
	close(f);
	for (k = 0; k < units; k++) {
		printing |= overlays[k] & PRINTING;
		overlays[k] &= ~PRINTING;
	}
	for (k = 0; k < units; k++)
		if (compile(k))
			return usual(argv);
	/* the new objects are in the place of the first one, in each overlay */
	args[0] = argv[0];
	n = 1;
	for (i = 1; i < argc; i++) {
		s = argv[i];
		k = strlen(s);
		if (forms[i])
			n = put(args, n, ov);
		else if (ov == 0 && (*s == '-' ? s[1] == 'l' || s[1] != 'L' && strchr(s, 'Z') : k > 2 && strcmp(s + k - 2, ".a") == 0))
			/* the functions of libraries, if all objects are in overlays. ld searches a library only one time */
			n = put(args, n, 0);
		if (forms[i])
			continue;
		args[n++] = s;
		if (*s != '-')
			continue;
		while (*++s && *s != 'l' && *s != 'L')
			if (*s == 'Z')
				ov = ++last;
			else if (*s == 'Y')
				ov = 0;
			else if (HASTEXT(*s))
				args[n++] = argv[++i];
	}
	args[n] = 0;
	if (only) {
		keeptypes(argv, forms);
		unlink(temporary(-1, "p"));
		show(args);
	}
	return args;
}
