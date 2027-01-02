/*
 * The command. On another computer, kcpp and kld read the headers and the libraries of 2.11BSD in the directory KB11_ROOT
 * (README.md).
 */
#include <stdio.h>
#include <sys/types.h>
#include <stdlib.h>
#include <string.h>
#include <signal.h>
#ifdef pdp11
#ifndef PASSES			/* the Makefile has the place */
#define PASSES "/usr/local/lib/kb11cc/"
#endif
#define CRT0 "/lib/crt0.o"
#define MCRT0 "/lib/mcrt0.o"
#define GCRT0 "/usr/lib/gcrt0.o"
#define LIBC "-lc"
#define LIBCP "-lc_p"
#else
#include <unistd.h>
#include <sys/wait.h>
#define PASSES ""
#define CRT0 "/lib/crt0.o"
#define MCRT0 "/lib/mcrt0.o"
#define GCRT0 "/usr/lib/gcrt0.o"
#define LIBC "-lc"
#define LIBCP "-lc_p"
#endif

#define TEMPS 4
#define OWN 40			/* arguments of a pass that do not come from the command */
static char **arg;		/* of the command to run */
static int nargs, maxargs;
static char **defs, **files, **objects;
static char temp[TEMPS][30];		/* the files between the passes */
static char *passes = PASSES;
static int failed, verbose;
static int optimize = -1;	/* 1: only k2; 2: all; -1: no option */
static int ownabi;		/* no frames of csv */
static int profile;
static int slim;		/* -slim: they have only this, and no code */
static int second = -1;		/* -lto: the objects also have the output of the front end, for kld. -1: the default */
static int old;			/* the C of before C89 */
static int iscc;		/* it has the name `cc`, in the place of the compiler of 2.11BSD */
static int debugging;		/* -g: a table of the lines of the source */
static int written;		/* each access to the memory stays, as if all of it was volatile */
static int simpler;		/* the optimizer: 1: large functions without variables in registers, 2: none in pieces */
static int cutting;		/* for tests: all functions in pieces */
static int tight;		/* less text is more important than less time */
static int noinline;	/* -ninl */
static int big;			/* the optimizer takes functions that are too large for a PDP-11 */

static void clean(void)
{
	int i;

	for (i = 0; i < TEMPS; i++)
		if (temp[i][0])
			unlink(temp[i]);
}

static void stop(int s)
{
	(void)s;
	clean();
	_exit(1);
}

static void fatal(char *text, char *what)
{
	fprintf(stderr, "kb11cc: %s%s\n", text, what);
	clean();
	exit(1);
}

static char *join(char *a, char *b)
{
	char *s = malloc((unsigned)(strlen(a) + strlen(b) + 1));

	if (s == 0)
		fatal("no memory", "");
	strcpy(s, a);
	strcat(s, b);
	return s;
}

/* The path of a pass. Each one is made only once, because one command can compile many files in 64 KiB. */
static char *passpath(char *name)
{
	static char *names[8], *paths[8];
	int k;

	for (k = 0; k < 8 && names[k]; k++)
		if (strcmp(names[k], name) == 0)
			return paths[k];
	if (k == 8)
		fatal("too many passes", "");
	names[k] = name;
	return paths[k] = join(passes, name);
}

static void add(char *s)
{
	if (nargs >= maxargs)
		fatal("too many arguments", "");
	arg[nargs++] = s;
}

/* Runs the command with its standard input and output. The result is 0 if it is right. */
static int run(char *in, char *output)
{
	int i, status, pid;

	arg[nargs] = 0;
	if (verbose) {
		for (i = 0; i < nargs; i++)
			fprintf(stderr, "%s ", arg[i]);
		fprintf(stderr, "%s%s %s%s\n", in ? "<" : "", in ? in : "", output ? ">" : "", output ? output : "");
	}
	fflush(stdout);
	pid = fork();
	if (pid == 0) {
		if (in && freopen(in, "r", stdin) == 0) {
			perror(in);
			_exit(1);
		}
		if (output && freopen(output, "w", stdout) == 0) {
			perror(output);
			_exit(1);
		}
		execvp(arg[0], arg);
		perror(arg[0]);
		_exit(1);
	}
	if (pid < 0)
		fatal("no process", "");
	while ((i = wait(&status)) != pid && i != -1)
		;
	if (status & 0177)
		fprintf(stderr, "kb11cc: %s ended with signal %d\n", arg[0], status & 0177);
	return status >> 8 ? status >> 8 & 0377 : status != 0;
}

static void preprocess(void)
{
	int i;

	static char *include;

	nargs = 0;
	add(passpath("kcpp"));
#ifndef pdp11
	if (getenv("KB11_ROOT")) {
		if (include == 0)
			include = join(getenv("KB11_ROOT"), "/usr/include");
		add("-S");
		add(include);
	}
#endif
	add("-D__KB11CC__=1");
	for (i = 0; defs[i]; i++)
		add(defs[i]);
}

static char *suffix(char *file, char *end)	/* x/y.c -> y.o */
{
	char *s = strrchr(file, '/');

	s = join(s ? s + 1 : file, end);
	strcpy(s + strlen(s) - strlen(end) - 2, end);
	return s;
}

static int kind(char *s)	/* the letter behind the point */
{
	int n = strlen(s);

	return n > 2 && s[n - 2] == '.' ? s[n - 1] : 0;
}

static int lean;		/* this object will be without code */

/* Runs one pass. */
static int pass(char *name, char *in, char *out)
{
	nargs = 0;
	add(passpath(name));
	if (big && (strcmp(name, "k2") == 0 || strcmp(name, "k4") == 0))
		add("-big");
	if (tight && (strcmp(name, "k2") == 0 || strcmp(name, "k4") == 0))
		add("-size");
	if (noinline && strcmp(name, "k2") == 0)
		add("-ninl");
	if (cutting && strcmp(name, "k2") == 0)
		add("-cut");
	if (simpler && strcmp(name, "k2") == 0)
		add(simpler == 1 ? "-mem" : "-whole");
	if (old && strcmp(name, "k1") == 0)
		add("-trad");
	if (written && strcmp(name, "k1") == 0)
		add("-vol");
	if (debugging && strcmp(name, "k1") == 0)
		add(optimize || second ? "-g" : "-g0");		/* -lto does not keep the places of the variables */
	if (profile && (strcmp(name, "k3") == 0 || strcmp(name, "k4") == 0))
		add("-p");
	if (ownabi && strcmp(name, "k4") == 0)
		add("-priv");
	if (lean && strcmp(name, "k3") == 0)
		add("-slim");
	return run(in, out);
}

/* The output of the front end behind an object (docs/linker.md). The result is 0 if it is right. */
static int append(char *object, char *ir)
{
	FILE *f = fopen(object, "a"), *g = fopen(ir, "r");
	long n;
	int c;

	if (f == 0 || g == 0)
		return 1;
	fseek(g, 0L, 2);
	n = ftell(g);
	rewind(g);
	fseek(f, 0L, 2);
	if (ftell(f) & 1)
		putc(0, f);
	fprintf(f, "klto");
	putc((int)(n >> 16) & 0377, f);		/* as a long of the PDP-11: the high word first */
	putc((int)(n >> 24) & 0377, f);
	putc((int)n & 0377, f);
	putc((int)(n >> 8) & 0377, f);
	while ((c = getc(g)) != EOF)
		putc(c, f);
	fclose(g);
	c = fflush(f) != 0 || ferror(f);
	fclose(f);
	return c;
}

/* The object of a file from its assembly. */
static int assemble(char *file, char *s, int last, char *output)
{
	char *o, *made = 0;
	int r;

	nargs = 0;
	add(passpath("kas"));
	add("-u");
	add("-V");		/* as cc: only the linker knows the address of a function in an overlay */
	if (debugging && kind(file) == 'c')
		add("-g");
	add("-o");
	o = last == 'c' && output ? output : (made = suffix(file, ".o"));
	add(o);
	add(s);
	r = run((char *)0, (char *)0);
	if (r == 0 && second && !profile && kind(file) == 'c' && append(o, temp[1])) {
		fprintf(stderr, "kb11cc: %s is not complete\n", o);
		r = 1;
	}
	if (made)		/* free(0) of 2.11BSD is not safe */
		free(made);
	return r != 0;
}

/* Up to the step with the letter `last`. The result is 0 if it is right. */
static int compile(char *file, int last, char *output)
{
	char *s = file, *o, *made = 0;
	int i, r = 1;

	if (kind(file) == 'c') {
		preprocess();
		add(file);
		o = last == 'E' ? output : last == 'P' ? (made = suffix(file, ".i")) : temp[0];
		if (run((char *)0, o))
			goto end;
		if (last == 'E' || last == 'P') {
			r = 0;
			goto end;
		}
		s = last != 'S' ? temp[3] : output ? output : (made = suffix(file, ".s"));
		if (pass("k1", temp[0], temp[1]))
			goto end;
		o = temp[1];
		simpler = optimize == 1 ? 2 : 0;
		lean = slim && last != 'S' && !profile;
		if (lean) {
			r = pass("k3", o, s) || assemble(file, s, last, output);
			goto end;
		}
		do {
			i = optimize ? pass("k2", o, temp[0]) : 0;
			if (i == 0 && optimize > 1)
				i = pass("k4", temp[0], temp[2]);
		} while (i == 3 && ++simpler <= 2);	/* 3: a piece of a function is too large */
		if (i || pass("k3", optimize == 0 ? o : optimize == 1 ? temp[0] : temp[2], s))
			goto end;
	}
	r = last == 'S' || last == 'E' || last == 'P' ? 0 : assemble(file, s, last, output);
end:
	if (made)
		free(made);
	return r;
}
/*
 * The options in the environment come before those of the command. So `KB11CC=-lto make` gives them to a program with many
 * Makefiles.
 */
static char **options(int *argc, char **argv)
{
	char *s = getenv("KB11CC"), **new;
	int i, n = 1;

	if (s == 0)
		return argv;
	s = join(s, "");
	new = (char **)calloc((unsigned)*argc + strlen(s) + 1, sizeof(char *));
	if (new == 0)
		fatal("no memory", "");
	new[0] = argv[0];
	while (*s) {
		while (*s == ' ')
			*s++ = 0;
		if (*s)
			new[n++] = s;
		while (*s && *s != ' ')
			s++;
	}
	for (i = 1; i < *argc; i++)
		new[n++] = argv[i];
	*argc = n;
	return new;
}

static int nfiles, ndefs, nobjects, sources;	/* files: also the options of the linker, in their order */
static int linked;		/* the objects of the link */
static int last;		/* the letter of the option for the last pass, or 0: a program */
static char *output;

static void arguments(int argc, char **argv)
{
	int i;
	char *s;

	for (i = 1; i < argc; i++) {
		s = argv[i];
		if (*s != '-') {
			files[nfiles++] = s;
			if (kind(s) == 'c' || kind(s) == 's')
				sources++;
			continue;
		}
		switch (s[1]) {
		case 'c': case 'S': case 'E':
			if (strcmp(s, "-cut") == 0) {
				cutting = 1;
				break;
			}
			last = s[1];
			break;
		case 'o':
			if (++i >= argc)
				fatal("-o needs a name", "");
			output = argv[i];
			if (kind(output) == 'c')
				fatal("-o would destroy ", output);
			break;
		case 't':
			if (strcmp(s, "-trad") == 0)
				old = 1;
			else
				files[nfiles++] = s;
			break;
		case 'M': case 'P':		/* as cc: -P writes x.i without the lines with # */
			last = s[1] == 'M' ? 'E' : 'P';
			/* and for kcpp */
		case 'C': case 'D': case 'I': case 'U':
			if (s[2] == 0 && s[1] != 'C' && s[1] != 'M' && s[1] != 'P') {
				/* its text is the next argument */
				if (++i >= argc)
					fatal("a text is missing behind ", s);
				s = join(s, argv[i]);
			}
			defs[ndefs++] = s;
			break;
		case 'B':
			passes = s + 2;
			break;
		case 'v':
			if (strcmp(s, "-vol") == 0)
				written = 1;
			else
				verbose = 1;
			break;
		case 'p':
			if (strcmp(s, "-priv") == 0)
				ownabi = 1;
			else
				profile = strcmp(s, "-pg") == 0 ? 2 : 1;
			break;
		case 'b':
#ifdef pdp11
			fatal("-big is not for this computer", "");
#endif
			big = 1;
			break;
		case 'O':
			optimize = s[2] ? s[2] - '0' : 2;
			break;
		case 'g':
			debugging = 1;
			break;
		case 'd': case 'w':
			break;
		case 's':
			if (strcmp(s, "-size") == 0)
				tight = 1;
			else if (strcmp(s, "-slim") == 0)
				slim = second = 1;
			else
				files[nfiles++] = s;
			break;
		case 'l':
			if (strcmp(s, "-lto") == 0)
				second = 1;
			else
				files[nfiles++] = s;
			break;
		case 'n':
			if (strcmp(s, "-nlto") == 0) {
				second = slim = 0;
				break;
			}
			if (strcmp(s, "-ninl") == 0) {
				noinline = 1;
				break;
			}
			/* or -n of ld */
		default:
			files[nfiles++] = s;	/* for ld, in its order */
		}
	}
	if (nfiles == 0)
		fatal("no file", "");
	if (last && last != 'E' && last != 'P' && output && sources > 1)
		fatal("-o with more than one file", "");
}

/* The objects to a program. */
static void link_(void)
{
	int i;
	char *s;

	nargs = 0;
	if (tight)
		setenv("KLDSIZE", "1", 1);	/* see ldlto.c. -s is an option of ld */
	if (noinline)
		setenv("KLDNINL", "1", 1);
	add(passpath("kld"));
	add("-X");
	s = profile == 2 ? GCRT0 : profile ? MCRT0 : CRT0;
#ifndef pdp11
	if (getenv("KB11_ROOT") == 0)
		fatal("KB11_ROOT is not set: there are no libraries", "");
	s = join(getenv("KB11_ROOT"), s);
#endif
	add(s);
	if (output) {
		add("-o");
		add(output);
	}
	for (i = 0; i < nobjects; i++)
		add(objects[i]);
	add(profile ? LIBCP : LIBC);
	if (run((char *)0, (char *)0))
		failed = 1;
	else if (sources == 1 && linked == 1)	/* as cc: a program of one file */
		for (i = 0; i < nobjects; i++)
			if (*objects[i] != '-' && kind(objects[i]) == 'o')
				unlink(objects[i]);
}

int main(int argc, char **argv)
{
	int i, k;
	char *s, *base;

	s = strrchr(argv[0], '/');
	iscc = old = strcmp(s ? s + 1 : argv[0], "cc") == 0;
	argv = options(&argc, argv);
	/* each argument of the command is at most one of a pass; only exec() of 2.11BSD has a limit for them */
	maxargs = argc + OWN;
	arg = (char **)calloc((unsigned)maxargs + 1, sizeof(char *));
	defs = (char **)calloc((unsigned)argc + 1, sizeof(char *));
	files = (char **)calloc((unsigned)argc + 1, sizeof(char *));
	objects = (char **)calloc((unsigned)argc + 1, sizeof(char *));
	if (arg == 0 || defs == 0 || files == 0 || objects == 0)
		fatal("no memory", "");
	arguments(argc, argv);
	/*
	 * The Makefiles of the system do not know -lto. They leave -O away where the optimizer of cc had no room, and the code of such
	 * a file must not be larger than that from cc.
	 */
	if (second < 0)
		second = iscc && (optimize > 1 || optimize < 0 && !debugging);
	if (optimize < 0)
		optimize = 0;
	base = "/tmp/";
#ifndef pdp11
	base = "";
#endif
	for (i = 0; i < TEMPS; i++)
		sprintf(temp[i], "%skc%d.%c", base, getpid(), "i12s"[i]);
	signal(SIGINT, stop);
	signal(SIGTERM, stop);
	for (i = 0; i < nfiles; i++) {
		s = files[i];
		if (*s != '-' && (kind(s) == 'c' || kind(s) == 's')) {
			if (sources > 1 && last != 'E') {
				printf("%s:\n", s);
				fflush(stdout);
			}
			if (compile(s, last, output))
				failed = 1;
			s = suffix(s, ".o");
		}
		if (*s != '-' && kind(s) == 'o') {
			/* as cc: an object is there only one time */
			for (k = 0; k < nobjects && strcmp(objects[k], s); k++)
				;
			if (k < nobjects)
				continue;
			linked++;
		}
		objects[nobjects++] = s;
	}
	if (last == 0 && !failed)
		link_();
	clean();
	return failed;
}
