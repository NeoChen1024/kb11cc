"""The tests of kb11cc (README.md). The parts that run programs of 2.11BSD need KB11_EXEC and KB11_ROOT.

run.py [--seeds FIRST,COUNT] [PART...]
"""

import os
import random
import re
import resource
import shutil
import signal
import struct
import subprocess
import sys
from concurrent.futures import ThreadPoolExecutor
from fractions import Fraction
from pathlib import Path

import random_c
import random_cpp
import random_s

HERE = Path(__file__).resolve().parent
BUILD = HERE.parent / "build"
OUT = BUILD / "tests"
EXEC, ROOT = os.environ.get("KB11_EXEC"), os.environ.get("KB11_ROOT")
# not -O1: GCC 16.2.1 then forgets the second condition of `b == a && (unsigned char)a == b`
HOST = [os.environ.get("HOSTCC", "cc"), "-w", "-O0", "-fwrapv", "-fsigned-char"]
# each pass, the file that it reads, the file that it writes, and its option
PASSES = [
    ("k1", "", "k1", None),
    ("k2", "k1", "k2", None),
    ("k4", "k2", "k4", None),
    ("k3", "k4", "k3", None),
    ("k3", "k1", "k3", None),
    ("k3", "k1", "k3", "-slim"),
    ("k2", "k1", "whole", "-whole"),
    ("k3", "whole", "k3", None),
    ("k2", "k1", "cut", "-cut"),
    ("k4", "cut", "k4", None),
    ("k3", "k4", "k3", None),
]
LEVELS = ["-O0", "-O1", "-O", "-O -big", "-O -priv", "-O -cut", "-O -vol", "-O -ninl", "-O -lto", "-O -lto -size"]
SOURCES = {
    "kcpp": ["kcpp", "kmac", "tmpmem", "tmstr"],
    "k1": "lex type dfloat expr gen decl show stmt irout xout tmpmem tmstr".split(),
    "k2": "ir read read2 change calls mem irin irout out flow ssa simple opt loop inline piece write tmpmem tmstr".split(),
    "k3": ["k3", "tails", "mem", "asm", "irin"],
    "k4": "ir read read4 mem asm irin out flow fold sel ra emit".split(),
    "kas": ["kas", "tmpmem", "tmstr"],
    "kld": ["kld", "ldfile", "ldout", "ldlto", "tmpmem", "tmstr"],
    "klto": ["klto", "ldfile", "irin", "irout", "xout", "tmpmem", "tmstr"],
    "kb11cc": ["kb11cc"],
    "kdb": "kdb dbfile dblines dbtypes dbproc dbkern dbcalls dbexpr".split(),
}


def run(command, where, **more):
    more.setdefault("stdin", subprocess.DEVNULL if "input" not in more else None)
    if "input" in more:
        del more["stdin"]
    # exit code 124 is a timeout: no test here needs so long
    return subprocess.run(["timeout", "20", *(str(c) for c in command)], cwd=where, capture_output=True, **more)


def guest(command, where, **more):
    return run([EXEC, "--root", ROOT, "--work", ".", *command], where, **more)


def result(r):
    return r.stdout + b"exit %d\n" % r.returncode


def kb11cc(where, *arguments, passes=BUILD):
    r = run([BUILD / "kb11cc", f"-B{passes}/", *arguments], where)
    if passes == BUILD and b"no optimization of the program" in r.stdout:
        r.returncode = 1  # a pass failed, and kld made the usual link
    return r


class Part:
    """A part of the tests: jobs that give an error text or None."""

    parts = {}

    def __init__(self, name, needs_guest=True):
        self.name, self.needs_guest = name, needs_guest

    def __call__(self, function):
        Part.parts[self.name] = (function, self.needs_guest)
        return function


def place(name):
    where = OUT / name
    shutil.rmtree(where, ignore_errors=True)
    where.mkdir(parents=True)
    return where


# ---- The preprocessor ----

TOKEN = re.compile(
    rb"""\s+|[A-Za-z_]\w*|\.?\d(?:[eEpP][+-]|[\w.])*|"(?:\\.|[^"\\\n])*"|'(?:\\.|[^'\\\n])*'"""
    rb"""|<<=|>>=|\.\.\.|->|\+\+|--|<<|>>|[<>=!+\-*/%&|^]=|&&|\|\||\#\#|.""",
    re.S,
)
# The rules of -t: arguments also in strings, and a comment between two names makes one name. The output is that of /lib/cpp -t.
OLD_RULES = """#define C(x,y) x/**/y
#define S(x) "x" 'x'
#define E(x) x/*c*/_z:
C(ab,cd) S(foo bar) E(q)
C(C(1,2),3)
"""
OLD_OUTPUT = b"""abcd "foo bar" 'foo bar' q_z:\n123\n"""
WRONG_LINES = {
    "#error a b": b"x.c:1: #error: a b",
    "\n#if 1\nx": b"x.c:4: #if has no #endif",
    "#endif": b"x.c:1: there is no #if for this line",
    "#if 1/0\n#endif": b"x.c:1: #if: a division by 0",
    "#if (1\n#endif": b"x.c:1: #if: a ) is missing",
    "#if\n#endif": b"x.c:1: #if: wrong expression",
    '#include "nothere.h"': b"x.c:1: no such file: nothere.h",
    "#include": b"x.c:1: #include needs the name of a file",
    "#define f(a) a\nf(1": b"x.c:2: the arguments of a macro have no end: f",
    "#define f(a) a\nf(1,2)": b"x.c:2: wrong number of arguments for the macro: f",
    "#define f(a,a) a": b"x.c:1: wrong parameters of a macro",
    "#define a ## b": b"x.c:1: ## at the start or the end of a macro",
    "#define f(a) #b": b"x.c:1: # must be before a parameter",
    "#define defined 1": b"x.c:1: no #undef or #define for this name",
    "x /* y\nz": b"a comment has no end",
    "#nothing": b"x.c:1: wrong line with #",
    "#if __has_include(x)\n#endif": b"x.c:1: #if: __has_include needs the name of a file",
    "#if __has_include()\n#endif": b"x.c:1: #if: __has_include needs the name of a file",
    "#if __has_include(<a)\n#endif": b"x.c:1: #if: __has_include needs the name of a file",
    '#if __has_include("a" b)\n#endif': b"x.c:1: #if: a ) is missing",
}


def tokens(text):
    """The tokens of the output of a preprocessor, each one with its line."""
    line, out = 1, []
    for row in text.split(b"\n"):
        if m := re.match(rb'# (\d+) "', row):
            line = int(m[1])
            continue
        out += [(line, t) for t in TOKEN.findall(row) if not t.isspace()]
        line += 1
    return out


# More than 24 KiB of macros: M is in a table of libtmpmem (docs/preprocessor.md), and directives come between the arguments of
# the calls in its text
LATER_MACROS = "".join(f"#define PAD_{i:04d} 123456789012345678901234567890\n" for i in range(600)) + """#define F(x, y) (x + y)
#define M F(100,
#define G(a) a
M
#if G(1)
#define Q 5
200)
#endif
M
#ifdef Q
Q)
#endif
"""


@Part("the preprocessor", needs_guest=False)
def preprocessor(options):
    """The examples of the C standard and random macros: the same tokens in the same lines as from the compiler of this computer."""
    where = place("cpp")
    machine = ["-Dpdp11=1", "-Dunix=1", "-DBSD2_11=1"]
    host = [HOST[0], "-E", "-w", "-nostdinc", "-undef", "-std=gnu99", *machine]

    def one(job):
        if job == "old rules":
            (where / "old.s").write_text(OLD_RULES)
            r = run([BUILD / "kcpp", "-t", "-P", "old.s"], where)
            return None if r.stdout.lstrip() == OLD_OUTPUT and r.returncode == 0 else f"{r.stdout} {r.stderr}"
        if isinstance(job, str) and job not in ("standard.c", "later.c"):
            here = place(f"cpp-{sorted(WRONG_LINES).index(job)}")
            (here / "x.c").write_text(job + "\n")
            r = run([BUILD / "kcpp", "x.c"], here)
            return None if r.returncode == 1 and WRONG_LINES[job] in r.stderr else f"{job!r}: {r.returncode}, {r.stderr}"
        count = 1 if isinstance(job, str) else 25
        for k in range(count):
            name = job if isinstance(job, str) else f"r{job}-{k}.c"
            source = (
                LATER_MACROS
                if job == "later.c"
                else (HERE / "cpp" / job).read_text() if isinstance(job, str) else random_cpp.Program(job * 1000 + k).source
            )
            (where / name).write_text(source)
            there, here = run([*host, name], where), run([BUILD / "kcpp", name], where)
            if here.returncode not in (0, 1):
                return f"{name}: exit {here.returncode}, {here.stderr[-300:]}"
            if there.returncode == 0 and (here.returncode or tokens(here.stdout) != tokens(there.stdout)):
                return f"{name}: not as from {HOST[0]}, {here.stderr[-300:]}"

    return one, ["standard.c", "later.c", "old rules", *WRONG_LINES, *range(options.first, options.first + options.count)]


# ---- Constants ----


def d_format(x, bits):
    """The exact number x as the words of an F (24 bits) or D (56 bits): rounded to the nearest one, and up in the middle."""
    if x == 0:
        return 0
    e = x.numerator.bit_length() - x.denominator.bit_length() + 1
    if x < Fraction(2) ** (e - 1):
        e -= 1
    k = (x / Fraction(2) ** e * 2**bits + Fraction(1, 2)).__floor__()
    if k == 2**bits:
        k, e = k // 2, e + 1
    return 0 if e <= -128 else (e + 128) << 55 | (k << (56 - bits) & (1 << 55) - 1)


@Part("constants", needs_guest=False)
def constants(options):
    """Decimal numbers against exact fractions."""

    def one(seed):
        r, numbers = random.Random(seed), ["1.7e38", "0.1", "1e-38", "16777217.0", "9007199254740993.0"]
        for _ in range(1500):
            digits = "".join(r.choice("0123456789") for _ in range(r.randrange(1, 24)))
            k = r.randrange(1, len(digits) + 1)
            numbers.append(f"{digits[:k]}.{digits[k:]}" + (f"e{r.randrange(-37, 38 - k)}" if k < 37 and r.random() < 0.7 else ""))
        text = "".join(f"double d{i} = {n}; float f{i} = {n}f;\n" for i, n in enumerate(numbers))
        items = run([BUILD / "k1"], HERE, input=text.encode()).stdout
        lines, words = run([BUILD / "irtext"], HERE, input=items).stdout.decode().splitlines(), {}
        for line in lines:
            kind, *rest = line.split()
            if kind == "D":
                words[rest[0]] = here = []
            elif kind == "w":
                here += [int(w) & 0xFFFF for w in rest]
        for i, n in enumerate(numbers):
            for name, bits, count in (f"d{i}", 56, 4), (f"f{i}", 24, 2):
                want = d_format(Fraction(n), bits)
                if words.get(name) != [want >> s & 0xFFFF for s in (48, 32, 16, 0)][:count]:
                    return f"{n} as {name[0]}: {words.get(name)}"

    return one, range(4)


# ---- Wrong programs ----

WRONG = """int f(void) { return x; }
unsigned long a = 4294967297;
unsigned long a = 0x100000001;
long a = 040000000001;
int f(void) { int a; int a; }
int a[3] = { 1, 2, 3, 4 };
int f(int a, int b); int g(void) { return f(1); }
int f(int a); int g(void) { return f(1, 2); }
struct s { int a; }; int f(struct s x) { return x.b; }
struct s; int f(struct s *p) { return p->a; }
int f(void) { 3 = 4; }
int f(void) { break; }
int f(void) { goto l; }
int f(void) { switch (1) { case 1: case 1: ; } }
int f(int a) { return a; } int f(int b) { return b; }
int f(void) { return "a" * 2; }
struct s { int a; } x; int f(void) { return x; }
int f(void) { int a[]; return 0; }
double d; int f(void) { return d % 2; }
int f(void) { return 1 +; }
int f(void) { return 1; 
char *s = "abc
int x; char x;
int f(void) { return *5; }
int n; int a[n];
int (f[3])();
void (v[2]);
int f(char (*p)[], char (*q)[]) { return p - q; }
struct s { struct s a; } x = { 1 };
void f(void) { int x = f(); }
int f(void) { return 100000000000; }
int a[3] = { 1, 2, [0] = 3 };
int a[2] = { [2] = 1 };
int a[2] = { [-1] = 1 };
int n; int a[2] = { [n] = 1 };
int a[2] = { .x = 1 };
int a[2] = { [1] 1 };
int a = { .x = 1 };
struct s { int a; } x = { .b = 1 };
struct s { int a; } x = { [0] = 1 };
struct s { int a; } x = { .a.b = 1 };
_Bool b; int f(void) { _Bool *p = &b; return *p * "a"; }
unsigned char c; extern _Bool c;""".split("\n")


@Part("wrong programs", needs_guest=False)
def wrong(options):
    """Each one must give a message and exit code 1."""

    def one(text):
        r = run([BUILD / "k1"], HERE, input=text.encode() + b"\n")
        return None if r.returncode == 1 and r.stderr else f"exit {r.returncode} for: {text}"

    return one, WRONG


# C that the front end takes, but C89 and C99 do not: each program exits with 0 on 2.11BSD.
ACCEPTED = [
    # a member for the first element without its braces: its values end with the element, and later objects keep their own
    "struct s { int a; }; struct s x[1] = { .a = 1 }; int y = 2; int z = 3;\nint main(void) { return !(x[0].a == 1 && y == 2 && z == 3); }",
    # a definition with the type of a typedef does not give that type to the next definition
    "typedef int (*F(a))(); F g { return 0; } double h(long x) { return x; } F k { return 0; }\n"
    "int main(void) { return sizeof k() != sizeof(char *) || g(); }",
]


@Part("accepted programs")
def accepted(options):
    """ACCEPTED, and a name of a file with the code 1 in it (as the mark of k1 for names in libtmpmem) with -g."""

    def one(n):
        if n == len(ACCEPTED):
            r = run([BUILD / "k1", "-g"], HERE, input=b'# 1 "\001name"\nint f(void) { return 0; }\n')
            return None if r.returncode == 0 and b"\001name" in r.stdout else f"k1 -g: exit {r.returncode}, {r.stderr[:300]}"
        where = place(f"accepted{n}")
        (where / "a.c").write_text(ACCEPTED[n] + "\n")
        r = kb11cc(where, "-O", "-o", "a", "a.c")
        if r.returncode:
            return f"{ACCEPTED[n]}: {(r.stdout + r.stderr).decode()[:300]}"
        r = result(guest(["./a"], where))
        return None if r == b"exit 0\n" else f"{ACCEPTED[n]}: {r.decode()}"

    return one, range(len(ACCEPTED) + 1)


@Part("damaged programs", needs_guest=False)
def damaged(options):
    """Changes of single words in the test programs never stop the front end with a signal or an endless loop."""
    texts = [
        re.findall(rb'"(?:\\.|[^"\n])*"|\w+|\s+|.', re.sub(rb"#include.*", b"", f.read_bytes()))
        for f in sorted((HERE / "c").glob("*.c"))
    ]

    def one(seed):
        r = random.Random(seed)
        for _ in range(40):
            words = list(r.choice(texts))
            for _ in range(r.choice([1, 1, 2, 5])):
                i, k = r.randrange(len(words)), r.random()
                words[i : i + (k < 0.7)] = [r.choice(words)] if k > 0.35 else []
            text = b"".join(words)
            try:
                code = subprocess.run([BUILD / "k1"], input=text, capture_output=True, timeout=20).returncode
            except subprocess.TimeoutExpired:
                code = "none"
            if code not in (0, 1):
                (OUT / f"damaged{seed}.c").write_bytes(text)
                return f"exit {code}: {OUT / f'damaged{seed}.c'}"

    return one, range(options.first, options.first + 14)


# Functions with an object x, and how often each one reads and writes a word of it (a byte for `char`).
VOLATILE = [
    ("int", "int a = x; x = a | 1; return a;", 1, 1),
    ("int", "return x++;", 1, 1),
    ("int", "int a = x; x = a - 1; if (a) return 3; return 4;", 1, 1),
    ("int", "x |= 4; return 0;", 1, 1),
    ("int", "return x |= 4;", 1, 1),
    ("int", "if (--x == 0) return 5; return 6;", 1, 1),
    ("int", "if ((x &= 6) != 0) return 5; return 6;", 1, 1),
    ("int", "if ((x += 6) > 0) return 5; return 6;", 1, 1),
    ("int", "x; x; return 0;", 2, 0),
    ("int", "x = 1; x = 1; return 0;", 0, 2),
    ("int", "return x + x;", 2, 0),
    ("int", "return x == 5 || x == 7;", 2, 0),
    ("int", "int a = x, b = y; return a - b;", 1, 0),
    ("int", "x = x; return x & 0200 ? 1 : 2;", 2, 1),
    ("char", "return x++;", 1, 1),
    ("char", "x |= 4; return x == 3;", 2, 1),
    ("unsigned char", "return x > 7 ? x : 0;", 2, 0),
    ("long", "return x++;", 2, 2),
    ("long", "x = 0; return x == 0;", 2, 2),
    ("struct { int a:3, b:4; }", "x.a = 2; return x.b;", 2, 1),
]


@Part("volatile objects", needs_guest=False)
def volatile(options):
    """The number of the accesses in the text of the assembler."""

    def one(level):
        where = place("volatile" + level.replace(" ", ""))
        for own in "volatile ", "":
            if own == "" and "-vol" not in level:
                continue
            for n, (kind, body, *want) in enumerate(VOLATILE):
                (where / "v.c").write_text(f"extern {own}{kind} x; extern {own}int y; int f(void) {{ {body} }}\n")
                r = kb11cc(where, *level.split(), "-S", "v.c")
                if r.returncode:
                    return f"{body}: {(r.stdout + r.stderr).decode()[:300]}"
                reads = writes = 0
                for line in (where / "v.s").read_text().splitlines():
                    op, _, operands = line.split(":")[-1].partition("\t")
                    source, _, target = operands.rpartition(",")
                    reads += source.startswith("_x")
                    if target.startswith("_x"):
                        reads += not re.match("mov|clr", op)
                        writes += not re.match("cmp|tst|bit", op)
                if [reads, writes] != want:
                    return f"{level}: {own}{kind} x; {body} has {reads} reads and {writes} writes, not {want}"

    return one, LEVELS


# ---- Programs ----


@Part("programs")
def programs(options):
    """tests/c: the same output as with the compilers in the first line of each file."""

    def one(file):
        where, oracles = place(file.stem), file.read_text().split("oracle: ")[1].split(".")[0].split(", ")
        shutil.copy(file, where)
        got, own = b"", {"old": ["-trad"], "vol": ["-vol"]}.get(file.stem, [])
        for level in LEVELS:
            r = kb11cc(where, *own, *level.split(), "-o", "new", file.name)
            if r.returncode:
                return f"kb11cc {level}: {(r.stdout + r.stderr).decode()[:500]}"
            r = result(guest(["./new"], where))
            if got and got != r:
                return f"{level} gives another output than {LEVELS[0]}: {where}"
            got = r
        for oracle in oracles:
            if oracle == "cc":
                r, program = guest(["cc", "-o", "old", file.name], where), lambda: guest(["./old"], where)
            else:
                r, program = run(
                    [*HOST, "-std=gnu89" if "cc" in oracles else "-std=gnu99", "-o", "host", file.name], where
                ), lambda: run(["./host"], where)
            if r.returncode:
                return f"{oracle}: {(r.stdout + r.stderr).decode()[:500]}"
            want = result(program())
            if got != want:
                (where / "got").write_bytes(got)
                (where / "want").write_bytes(want)
                return f"another output than with {oracle}: {where}/got and want"

    return one, sorted((HERE / "c").glob("*.c"))


@Part("structures")
def structures(options):
    """The places of the members of random structures, and their sizes: the same as with `cc`."""
    types = "char {};|char {};|char {}[3];|int {};|long {};|double {};|char *{};|float {};".split("|")

    def members(r, name, depth):
        text, words = [], False
        for i in range(r.randint(1, 7)):
            kind, m = r.random(), f"{name}{i}"
            # cc puts a field of a character on the bits of an integer before it, if this has more than 8
            if kind < 0.15 and not words:
                text.append(
                    (f"{r.choice(['unsigned char', 'char'])} {m}:{r.randint(1, 8)};".replace("unsigned char", "u_char"), m, True)
                )
                continue
            words = kind < 0.52
            if kind < 0.45:
                text.append(
                    (f"{r.choice(['unsigned', 'int'])} {m}:{r.choice([1, 2, 3, 4, 4, 5, 7, 8, 8, 9, 12, 15, 16])};", m, True)
                )
            elif kind < 0.52 and i:
                text.append((f"unsigned :{r.choice([0, 0, 1, 3, 8, 11])};", None, True))
            elif kind < 0.6 and depth:
                text.append((f"struct {{ {' '.join(t for t, _, _ in members(r, m + '_', 0))} }} {m};", m, False))
            else:
                text.append((r.choice(types).format(m), m, False))
        return text

    def one(seed):
        r, where, decls, body = random.Random(seed), place(f"structures{seed}"), [], []
        for i in range(60):
            text = members(r, f"m{i}_", 1)
            kind = "union" if r.random() < 0.15 else "struct"
            decls.append(f"{kind} s{i} {{ {' '.join(t for t, _, _ in text)} }} v{i};")
            line = [f'printf("{i} %d:", sizeof(v{i}));']
            for _, m, field in text:
                if m and field:
                    line.append(f"clear(&v{i}); v{i}.{m} = -1; show(&v{i}, sizeof(v{i}));")
                elif m:
                    line.append(f'printf(" %d", (char *)&v{i}.{m} - (char *)&v{i});')
            body.append(f"f{i}() {{ {' '.join(line)} printf(\"\\n\"); }}")
        calls = " ".join(f"f{i}();" for i in range(60))
        (where / "s.c").write_text(
            "typedef unsigned char u_char;\n"
            + "\n".join(decls)
            + "\nclear(p) register char *p; { register i; for (i = 0; i < 80; i++) p[i] = 0; }\n"
            + 'show(p, n) char *p; { register i; for (i = 0; i < n; i++) if (p[i]) printf(" %d.%o", i, p[i] & 0377); }\n'
            + "\n".join(body)
            + f"\nchar pad[80];\nmain() {{ {calls} exit(0); }}\n"
        )
        lines = []
        for r in guest(["cc", "-i", "-o", "old", "s.c"], where), kb11cc(where, "-O", "-trad", "-i", "-o", "new", "s.c"):
            if r.returncode:
                return f"{(r.stdout + r.stderr).decode()[:500]}"
            lines.append(guest([f"./{'new' if lines else 'old'}"], where).stdout.splitlines())
        bad = [f"{d}: {a.decode()} and {b.decode()}" for d, a, b in zip(decls, *lines) if a != b]
        return bad[0] if bad or len(lines[1]) != 60 else None

    return one, range(options.first, options.first + 8)


@Part("random programs")
def random_programs(options):
    """tests/random_c.py: the same output as with the host compiler."""

    def one(seed):
        where = place(f"random{seed}")
        for name, text in ("r", random_c.program(seed, 8)), ("places", random_c.places(seed)):
            (where / f"{name}.c").write_text(text)
            r = run([*HOST, "-o", "host", f"{name}.c"], where)
            if r.returncode:
                return f"host cc: {r.stderr.decode()[:500]}"
            want = result(run(["./host"], where))
            for level in LEVELS:
                r = kb11cc(where, *level.split(), "-i", "-o", "new", f"{name}.c")
                if r.returncode:
                    return f"kb11cc {level}: {(r.stdout + r.stderr).decode()[:500]}"
                if want != result(guest(["./new"], where)):
                    return f"{level} gives another output than the host compiler: {where}/{name}.c"
        shutil.rmtree(where)

    return one, range(options.first, options.first + options.count)


# ---- The assembler ----


def objects(where, name, *more):
    """The results of `as` of 2.11BSD and of kas for the file NAME.s: the object, or the lines with an error."""
    results = []
    for program, run_ in (["as"], guest), ([BUILD / "kas"], run), *more:
        out = where / f"{name}.o"
        out.unlink(missing_ok=True)
        r = run_([*program, "-u", "-o", out.name, f"{name}.s"], where)
        if r.returncode:
            text = (r.stdout + r.stderr).decode("latin1")
            lines = re.findall(r"(?m)^\S (\d{4})$" if program == ["as"] else r"(?m)^\S+:(\d+): ", text)
            results.append({int(n) for n in lines} or text)
        else:
            results.append(out.read_bytes())
    return results


@Part("assembler")
def assembler(options):
    """tests/random_s.py: the same objects as from `as`, byte for byte, and the first error in the same line."""

    def one(seed):
        where = place(f"assembler{seed}")
        for k in range(12):
            wrong = k % 4 == 3
            text = random_s.program(100 * seed + k, 5 + (seed * 12 + k) % 300, 0.02 if wrong else 0.0)
            (where / f"{k}.s").write_text(text)
            old, new = objects(where, str(k))
            # `as` does not count the lines behind an .if that is not true, and the line of a wrong statement
            if isinstance(old, set) and isinstance(new, set) and (".if " in text or min(old) == min(new)):
                continue
            if old != new:
                return f"{where}/{k}.s: another result than from as, {[r if isinstance(r, set) else type(r) for r in (old, new)]}"
        shutil.rmtree(where)

    return one, range(options.first, options.first + options.count)


# ---- The linker ----

# Three files that call each other, with all kinds of objects, and arguments of ld. The output must be the same, byte for byte.
FILES = {
    "a": """extern int two(), three(); extern int shared, table[], value; int common; static int own = 5; char *text = "abc";
int only; int helper(n) { return n + own; } int (*pointers[])() = { two, helper, three };
main() { common = two(3) + three(4); shared++; printf("%d %d %s %d\\n", common, table[1] + value, text, (*pointers[2])(1)); return 0; }""",
    "b": "int shared, value = 7; extern int common; int two(n) { return n * 2 + common + three(n); }\nint table[4] = { 1, 2 };",
    "c": "int common; static int own; extern etext, end; int three(n) { own += n; return own + (&end > &etext); } int unused() { return two(1); }",
}
LINKS = """-X -i crt0 a b c -lc|-i crt0 a b c -lc|-n crt0 a b c -lc|crt0 a b c -lc|-s -i crt0 a b c -lc|-x -i crt0 a b c -lc
-S -i crt0 a b c -lc|-r a b c|-r -d a b|-r -d -x a b c|-q -r -X a c|crt0 a b -lc|-u _printf -e start -i crt0 a b c -lc
-D 9000 -i crt0 a b c -lc|-i crt0 a b c -lnope -lc|-i crt0 a b c b -lc|-M -i crt0 a b c -lc|-i crt0 a b c -lcurses -ltermcap -lm -lc
-X -i crt0 a -Z b -Z c -Y -lc|-X -n crt0 a -Z b c -Y -lc|-i crt0 a -Z b -Z c -Y -lc|crt0 a -Z b -Z c -Y -lc|-O crt0 a b c -lc
-i crt0 a b c|-K a|-i nofile|-i -o|-i -u|-i -D|-i -D 2 crt0 a b c -lc|-Y a|-e nowhere -i crt0 a b c -lc|-u nowhere -i crt0 a b c -lc|-i crt0 a b c -L/usr/lib -lm -lc""".replace(
    "\n", "|"
).split(
    "|"
)


@Part("linker")
def linker(options):
    """The program, the messages and the exit code are those of ld."""

    def one(line):
        where = place(f"ld{LINKS.index(line)}")
        for n, text in FILES.items():
            (where / f"{n}.c").write_text(text)
            r = kb11cc(where, "-O", "-trad", "-c", f"{n}.c")
            if r.returncode:
                return f"{n}.c: {(r.stdout + r.stderr).decode()[:500]}"
        names = {"crt0": "/lib/crt0.o", "a": "a.o", "b": "b.o", "c": "c.o"}
        old = [names.get(w, w) for w in line.split()]
        new = [str(Path(ROOT) / w[1:]) if w.startswith("/lib") else f"-L{ROOT}{w[2:]}" if w.startswith("-L") else w for w in old]
        out = []
        for command in lambda: guest(["ld", *old], where), lambda: run([BUILD / "kld", *new], where):
            (where / "a.out").unlink(missing_ok=True)
            r = command()
            program = where / "a.out"
            text = (r.stdout + r.stderr).replace(str(ROOT).encode(), b"")
            out.append((r.returncode, text, program.read_bytes() if program.exists() else None, os.access(program, os.X_OK)))
        if out[0] != out[1]:
            same = [a == b for a, b in zip(*out)]
            return f"{line}: the exit code, the messages, the program, its mode: {same}; {out[0][:2]} and {out[1][:2]}"

    def twice(_):
        """Two links with -lto give the same program and the same table."""
        where = place("ld-twice")
        for n, text in FILES.items():
            (where / f"{n}.c").write_text(text)
            kb11cc(where, "-g", "-O", "-lto", "-trad", "-c", f"{n}.c")
        out = []
        for _ in range(2):
            r = kb11cc(where, "-g", "-O", "-lto", "-trad", "-o", "x", *(f"{n}.o" for n in FILES))
            if r.returncode:
                return (r.stdout + r.stderr).decode()[:500]
            out.append([(where / n).read_bytes() for n in ("x", "x.kdbg")])
        if out[0] != out[1]:
            return f"the program and its table are the same: {[a == b for a, b in zip(*out)]}"

    def objects_(count):
        """The command links more objects than it had room for before: only exec() of 2.11BSD has a limit."""
        where = place("ld-objects")
        for k in range(count):
            (where / f"o{k}.c").write_text(f"int f{k}(x) {{ return x + {k % 3}; }}\n")
        calls = " + ".join(f"f{k}(1)" for k in range(count))
        (where / "main.c").write_text(f'main() {{ printf("%d\\n", {calls}); return 0; }}\n')
        with ThreadPoolExecutor(8) as pool:
            for r in pool.map(lambda k: kb11cc(where, "-O", "-c", f"o{k}.c"), range(count)):
                if r.returncode:
                    return (r.stdout + r.stderr).decode()[:500]
        r = kb11cc(where, "-O", "-o", "p", "main.c", *(f"o{k}.o" for k in range(count)))
        if r.returncode:
            return (r.stdout + r.stderr).decode()[:500]
        r = result(guest(["./p"], where))
        if r != b"%d\nexit 0\n" % (count + sum(k % 3 for k in range(count))):
            return f"the program gives {r}"

    def member(_):
        """In an overlay, an unused member of a library without a table of contents leaves nothing to the next new symbol. ld
        gives it the overlay of the member: then a later object with data is "multiply defined" there."""
        where = place("ld-member")
        texts = {"base": 'extern int g;\nmain() { printf("%d\\n", g); return 0; }', "unused": "int unused() { return 1; }"}
        for n, text in {**texts, "after": "int pad = 99; int g = 1;"}.items():
            (where / f"{n}.c").write_text(text + "\n")
            r = kb11cc(where, "-O", "-trad", "-c", f"{n}.c")
            if r.returncode:
                return f"{n}.c: {(r.stdout + r.stderr).decode()[:500]}"
        guest(["ar", "rc", "lib.a", "unused.o"], where)
        line = ["-n", "-o", "p", f"{ROOT}/lib/crt0.o", "base.o", "-Z", "lib.a", "-Y", "after.o", f"-L{ROOT}/lib", "-lc"]
        r = run([BUILD / "kld", *line], where)
        if r.returncode:
            return f"kld: exit {r.returncode}, {(r.stdout + r.stderr).decode()[:300]}"
        r = result(guest(["./p"], where))
        return None if r == b"1\nexit 0\n" else f"the program gives {r}"

    def units(overlays):
        """-U and a usual link of the units it makes give the code and the data of -lto. -F changes the assembly of each unit."""
        where = place(f"ld-units{overlays}")
        for n, text in FILES.items():
            (where / f"{n}.c").write_text(text)
            kb11cc(where, "-g", "-O", "-lto", "-trad", "-c", f"{n}.c")
        libraries = [f"-L{ROOT}/lib", f"-L{ROOT}/usr/lib", "-lc"]
        first, *others = (f"{n}.o" for n in FILES)
        objects = ["-Z", first, "-Z", *others, "-Y"] if overlays else [first, *others]
        line = ["-X", "-i", f"{ROOT}/lib/crt0.o", *objects, *libraries]
        command = lambda *w: run([BUILD / "kld", *w], where)  # noqa: E731
        (where / "fix").write_text("s/^_main:/&240;240;240;/\n")
        out = [command("-o", "whole", *line), command("-U", "u", *line)]
        new = out[1].stdout.decode().split()
        out += [command("-o", "parts", *new), command("-F", "fix", "-U", "f", *line)]
        out.append(command("-o", "fixed", *out[3].stdout.decode().split()))
        if any(r.returncode for r in out):
            return b"".join(r.stdout + r.stderr for r in out).decode()[:500]
        if set(new) & set(objects) - {"-Z", "-Y"} or "u0.o" not in new or list(where.glob("*.p")):
            return f"the new arguments: {new}"
        whole, parts, fixed = ((where / n).read_bytes() for n in ("whole", "parts", "fixed"))
        if (where / "whole.kdbg").read_bytes() != (where / "parts.kdbg").read_bytes():
            return "the tables of a debugger are not those of -lto"
        head = struct.unpack("<8H", whole[:16])
        size = (48 + sum(struct.unpack("<16H", whole[16:48])[1:]) if head[0] in (0o430, 0o431) else 16) + head[1] + head[2]
        if whole[2:8] != parts[2:8] or whole[16:size] != parts[16:size]:
            return "the code or the data of the units are not those of -lto"
        if fixed.count(struct.pack("<3H", 0o240, 0o240, 0o240)) != 1 or b"fix" in parts:
            return "the script for the assembly was not used one time"
        broken = command("-F", "nothing", "-U", "b", *line)
        if broken.returncode == 0 or list(where.glob("b[0-9]*")):
            return "a script that is not there gives no error, or some files stay"

    return lambda job: job[0](job[1]), [(one, line) for line in LINKS] + [(twice, 0), (units, False), (units, True), (objects_, 300), (member, 0)]


LIBTMPMEM = [HERE.parent / "src" / f for f in ("tmpmem.c", "tmstr.c")]


def tmpmem_runs(pages, texts, seeds, steps):
    """Arguments of tests/tmpmem.c and its output. `pages` has the size of a page, the frames and the pages; `texts` the size of a
    page, the frames, the most texts, and if the table needs a file."""
    runs = [("unit", b"unit\n")]
    runs += [(f"pages {s} {f} {n} {seed} {steps}", b"no file\n" if n <= f else b"file\n") for s, f, n in pages for seed in seeds]
    runs += [(f"texts {s} {f} {seed} {steps} {most}", b"file\n" if file else b"no file\n") for s, f, most, file in texts for seed in seeds]
    return runs


def tmpmem_output(r, expected):
    """The error of a run of tests/tmpmem.c"""
    return f"{(r.stdout + r.stderr).decode()[:300]}" if r.returncode or r.stdout != expected else None


@Part("libtmpmem", needs_guest=False)
def table(options):
    """src/tmpmem.c and src/tmstr.c are C89 without warnings, and tests/tmpmem.c finds no error in them."""
    where = place("table")
    flags = ["-std=gnu89", "-Wall", "-Wextra", "-Werror", "-g", "-fsanitize=address,undefined"]
    r = run(["cc", *flags, "-o", "tmpmem", HERE / "tmpmem.c", *LIBTMPMEM], where)
    if r.returncode:
        return lambda _: (r.stdout + r.stderr).decode()[:500], [0]
    # 200000 steps: the clock of the last uses ends three times
    pages = [(64, 2, 40), (512, 12, 30), (128, 8, 8), (1, 32, 100), (4096, 3, 20), (512, 1, 10)]
    texts = [(512, 2, 20000, True), (512, 3, 20000, True), (512, 12, 20000, True), (512, 32, 20000, True), (64, 3, 20000, True)]
    texts += [(16, 2, 20000, True), (512, 32, 300, False)]

    def limited():
        resource.setrlimit(resource.RLIMIT_FSIZE, (0, 0))
        signal.signal(signal.SIGXFSZ, signal.SIG_IGN)

    def one(job):
        if job == "c89":
            r = run(["cc", "-std=c89", "-pedantic", "-Wall", "-Wextra", "-Werror", "-c", *LIBTMPMEM], where)
            return (r.stdout + r.stderr).decode()[:500] if r.returncode or r.stderr else None
        if job == "file error":
            # k2 keeps more small functions than its frames have room for, but it cannot write its file: it must not go on
            text = "".join(f"static int f{i}(a) int a; {{ return a * {i + 3} + {i}; }}\n" for i in range(40))
            text += "int main() { int s = 0;\n" + "".join(f"s += f{i}(s);\n" for i in range(40)) + "return s; }\n"
            (where / "small.i").write_bytes(run([BUILD / "k1"], where, input=text.encode()).stdout)
            with open(where / "small.i") as f:
                r = subprocess.run([BUILD / "k2"], stdin=f, capture_output=True, timeout=20, preexec_fn=limited)
            return None if r.returncode and b"cannot use the file" in r.stderr else f"k2: exit {r.returncode}, {r.stderr[:300]}"
        return tmpmem_output(run(["./tmpmem", *job[0].split()], where), job[1])

    return one, ["c89", "file error", *tmpmem_runs(pages, texts, range(1, 4), 200000)]


@Part("libtmpmem on 2.11BSD")
def table_there(options):
    """The `cc` of 2.11BSD and `kb11cc -O -lto` compile libtmpmem and tests/tmpmem.c, and the test runs on 2.11BSD."""
    compilers = {
        "cc": lambda where, *arguments: guest(["cc", "-O", *arguments], where),
        "lto": lambda where, *arguments: kb11cc(where, "-O", "-lto", *arguments),
    }
    pages = [(64, 2, 40), (256, 8, 40), (16, 32, 64), (1024, 3, 12)]
    texts = [(512, 2, 3000, True), (64, 3, 3000, True), (512, 32, 200, False)]
    jobs = []
    for name, compiler in compilers.items():
        where = place(f"table-{name}")
        (where / "src").mkdir()
        (where / "t").mkdir()
        for f in [*LIBTMPMEM, HERE.parent / "src/tmpmem.h"]:
            shutil.copy(f, where / "src")
        shutil.copy(HERE / "tmpmem.c", where / "t/tmtest.c")  # cc puts each object here: two objects would be tmpmem.o
        r = compiler(where, "-o", "tmtest", "t/tmtest.c", "src/tmpmem.c", "src/tmstr.c")
        if r.returncode:
            return lambda _: f"{name}: {(r.stdout + r.stderr).decode()[:500]}", [0]
        jobs += [(where, *run) for run in tmpmem_runs(pages, texts, range(1, 3), 20000)]
        # the clock of the last uses ends, with 16 bits, in the pages and in tmstr_get without a file
        jobs += [(where, "pages 64 2 40 9 70000", b"file\n"), (where, "texts 512 32 9 70000 200", b"no file\n")]

    def one(job):
        where, arguments, expected = job
        return tmpmem_output(guest(["./tmtest", *arguments.split()], where), expected)

    return one, jobs


# ---- Complete programs ----

# Files with equal names, code that nothing uses, a library, two tables of functions, and jumps over other functions. `between` and
# `through` return from an overlay to another one through the base. `own_table` is in the same file as its functions: an address
# there is right only if the linker gives it, because that of the overlay has other code when another file calls it.
WHOLE = {
    "main": """#include <setjmp.h>
extern int first(), second(), third(), fourth(), (*own_table[])(); int (*table[])() = { first, second, third, fourth }; extern int count, big[]; int common; jmp_buf env; static int own() { return 1; } int nobody() { return 5; }
int back(n) { if (n == 0) longjmp(env, 7); return back(n - 1) + n; }
main() { register int i = 3, k; k = setjmp(env); if (k == 0) back(4); for (i = 0; i < 4; i++) count += (*table[i])(i, 2);
for (i = 0; i < 2; i++) count += (*own_table[i])(i, 5);
printf("%d %d %d %d %d\\n", k, own(), count, common, big[3]); return 0; }""",
    "one": """extern int common; static int own(a, b) { return a * 3 + b; } static char *text[] = { "same", "text" };
int first(a, b) { static int calls; common += strlen(text[a & 1]); return own(a, b) + calls++; } int second(a, b) { return first(b, a) - own(a, b); }
int between(a) { extern int third(); return third(a) + 1; } int through(f, a) int (*f)(); { return (*f)(a) + 2; }""",
    "two": """int third(); static int own(n) { return n ? own(n - 1) + 2 : 0; } int count = 5, unused[300] = { 1 };
int fourth(a, b) { return third(a) + between(a) + through(third, b) + own(b); } int fifth_(a, b) { return own(a) + b * 7; }
int sixth_(a, b) { return third(b) - fifth_(a, b); } int (*own_table[])() = { fifth_, sixth_ };""",
    "lib1": """int common, big[9], shared; int third(a) { extern int deep(); double x = a; big[3] = byasm(1, a + 1); common++;
if (a > 1) printf("%.3f\\n", x / 7); return deep(a, a); }""",
    "asm": 'int byasm(a, b) { asm("mov 6(r5),r0"); asm("sub 4(r5),r0"); }',  # it needs the frame
    "plain": "int count, shared; int fifth() { return shared + count; }",  # objects without a value, which "two" and "lib1" have too
    "lib2": "static int own = 9; int back(n) { return n; } int deep(a, b) { return own - a * b; } int nobody2() { return 6; }",
}
# Overlay 1 calls static functions of the base with a pointer, and they call overlay 2. Each one has its address at another place:
# before the function, behind it, and in a table. direct() needs no frame of csv. `long_` makes the file longer than a buffer.
POINTERS = {
    "main": """extern int first(), second(); int (*pointer)(), (*table[])(); static int before(); take() { pointer = before; }
static int before(n) { return second(n) + 1; } static int behind(n) { return second(n) + 2; } static int listed(n) { return second(n) + 4; }
static int direct(n) { return second(n) + 8; }
long_(n) { int k; %s return n; }
later() { pointer = behind; } int (*table[])() = { listed };
main() { take(); printf("%%d ", first(5)); later(); printf("%%d ", first(5)); pointer = table[0]; printf("%%d %%d\\n", first(5), direct(5)); return 0; }"""
    % "".join(f"for (k = {k}; k < n; k++) n ^= k * {k + 3};" for k in range(40)),
    "one": "extern int (*pointer)(); static int own(n) { return n * 3; } int first(n) { int k = (*pointer)(n); return own(k) + 100; }",
    "two": "static int own(n) { return n ^ 0x55; } int second(n) { return own(n) + n; }",
}
WAYS = [
    "-i main one two lib",
    "-n main one two lib",
    "main one two lib",
    "-i main one -Z two -Z lib1 -Y lib",
    "-i main -Z one two -Y lib",
]
WAYS += [
    "-i plain main one two lib",
    "-i main one two lib1 plain lib",
    "-i -Z main -Z one two -Y lib",
    "-i main one two object lib2 asm",
]


@Part("complete programs")
def whole(options):
    """A program from objects with two forms does the same as one from the usual objects. One file is without the second form. Objects
    that have only the second form give the same program, byte for byte."""

    def one(job):
        way, without = job
        where = place(f"whole{WAYS.index(way)}{without or ''}")
        out, programs = [], []
        for option in [], ["-lto"], ["-slim"]:
            for n, text in WHOLE.items():
                (where / f"{n}.c").write_text(text)
                r = kb11cc(where, "-O", "-trad", *(option if n != without else []), "-c", f"{n}.c")
                if r.returncode:
                    return f"{n}.c: {(r.stdout + r.stderr).decode()[:500]}"
                if way == WAYS[0] and n != "main":  # as many Makefiles do
                    r = run([BUILD / "kld", "-X", "-r", f"{n}.o"], where)
                    os.replace(where / "a.out", where / f"{n}.o")
            (where / "lib.a").unlink(missing_ok=True)
            for command in ["ar", "r", "lib.a", "lib1.o", "lib2.o", "asm.o"], ["ranlib", "lib.a"]:
                guest(command, where)
            run([BUILD / "kld", "-r", "-o", "liblib1.a", "lib1.o"], where)
            names = {"lib": "lib.a", "object": "-llib1", **{n: f"{n}.o" for n in WHOLE}}
            r = kb11cc(where, "-L.", "-o", "p", *(names.get(w, w) for w in way.split()))
            if r.returncode or r.stderr:
                return f"{way} {option}: {(r.stdout + r.stderr).decode()[:500]}"
            out.append(result(guest(["./p"], where)))
            programs.append((where / "p").read_bytes())
            text = guest(["nm", "p"], where).stdout
            if option and not without and (b"nobody" in text or b"_unused" in text):
                return f"{way}: the program has code that it does not use"
        if out[0] != out[1] or b"exit 0" not in out[0]:
            return f"{way}, {without}: {out}"
        if programs[1] != programs[2]:
            return f"{way}, {without}: -slim gives another program than -lto"

    def pointers(options):
        where = place("pointers" + "".join(options))
        for n, text in POINTERS.items():
            (where / f"{n}.c").write_text(text)
            r = kb11cc(where, *options, "-trad", "-c", f"{n}.c")
            if r.returncode:
                return f"{n}.c: {(r.stdout + r.stderr).decode()[:500]}"
        kb11cc(where, *options, "-i", "-o", "p", "main.o", "-Z", "one.o", "-Z", "two.o", "-Y")
        out = result(guest(["./p"], where))
        # second(5) is 85, and first() gives 3 * (85 + 1, 2 or 4) + 100
        if b"358 361 367 93\n" not in out or b"exit 0" not in out:
            return f"{options}: {out}"
        kb11cc(where, *options, "-trad", "-S", "main.c")
        frames = [f"_{n}:~~{n}:jsr\tr5,csv" in (where / "main.s").read_text() for n in ("before", "behind", "listed", "direct")]
        if options == ["-O"] and frames != [True, True, True, False]:
            return f"{options}: the frames are {frames}"

    def slim(_):
        """Objects without code: their symbols are right, the table for the debugger is the same, and no link leaves the code out."""
        where = place("slim")
        found = {}
        for option in "-lto", "-slim", "-nlto":
            for n, text in WHOLE.items():
                (where / f"{n}.c").write_text(text)
                kb11cc(where, "-g", "-O", "-trad", option, "-c", f"{n}.c", "-o", f"{n}{option}.o")
            r = kb11cc(where, "-g", "-i", "-o", "p", *(f"{n}{option}.o" for n in ("main", "one", "two", "lib1", "lib2", "asm")))
            if r.returncode:
                return f"{option}: {(r.stdout + r.stderr).decode()[:500]}"
            names = [guest(["nm", "-g", f"{n}{option}.o"], where).stdout.decode() for n in WHOLE]
            names = [re.sub(r"(?m)^\d+ (?=[TDB])", "", text) for text in names]  # a common object has its size there
            # what the code generator needs is not in the output of the front end
            names = [[l for l in text.splitlines() if not re.search(r" U [a-z]", l)] for text in names]
            found[option] = (where / "p").read_bytes(), (where / "p.kdbg").read_bytes(), names
        if found["-lto"][:2] != found["-slim"][:2] or found["-nlto"][2] != found["-slim"][2]:
            return f"the program, its table, the names: {[a == b for a, b in zip(found['-nlto'], found['-slim'])]}"
        objects = [f"{n}-slim.o" for n in ("main", "one", "two", "lib1", "lib2", "asm")]
        guest(["ar", "r", "lib.a", "lib1-slim.o", "lib2-slim.o", "asm-slim.o"], where)
        guest(["ranlib", "lib.a"], where)
        (where / "alone").mkdir()
        shutil.copy(BUILD / "kld", where / "alone")  # without the other passes, -lto is not possible
        crt0, libc = f"{ROOT}/lib/crt0.o", "-lc"
        plain = [f"{n}-nlto.o" for n in ("main", "one", "two")]
        for text, r in (
            ("kldlto", guest(["ld", "-X", "-i", "-o", "q", "/lib/crt0.o", *objects, libc], where)),
            ("main-slim.o: no code", run([where / "alone/kld", "-X", "-i", "-o", "q", crt0, *objects, libc], where)),
            ("lib.a(lib1-slim.o): no code", kb11cc(where, "-i", "-o", "q", *plain, "lib.a")),
            ("one-slim.o: no code", run([BUILD / "kld", "-r", "-o", "q", "main-nlto.o", "one-slim.o"], where)),
        ):
            if r.returncode == 0 or text not in (r.stdout + r.stderr).decode():
                return f"no {text!r}: exit {r.returncode}, {(r.stdout + r.stderr).decode()[:500]}"
        r = run([BUILD / "kld", "-r", "-o", "all.o", *objects], where)
        if (
            r.returncode
            or kb11cc(where, "-i", "-o", "q", "all.o").returncode
            or result(guest(["./q"], where)) != result(guest(["./p"], where))
        ):
            return f"kld -r: {(r.stdout + r.stderr).decode()[:500]}"
        # the second form of this file has more than 64 KiB, and klto reads it: the object of -slim has no code
        text = "#include <stdio.h>\n"
        text += "".join(f"int f{k}(a, b) {{ return {' + '.join(f'(a ^ {j}) * b' for j in range(40))}; }}\n" for k in range(90))
        (where / "large.c").write_text(text + 'int main() { printf("%d %d\\n", f0(1, 2), f89(3, 1)); return 0; }\n')
        r = kb11cc(where, "-O", "-slim", "-c", "large.c")
        if r.returncode or (where / "large.o").read_bytes()[2:4] != b"\0\0":
            return f"large.c: code or an error, {(r.stdout + r.stderr).decode()[:500]}"
        r = kb11cc(where, "-i", "-o", "large", "large.o")
        host = run([*HOST, "-std=gnu89", "-o", "host", "large.c"], where)
        if r.returncode or host.returncode or result(guest(["./large"], where)) != result(run(["./host"], where)):
            return f"large.c: not the output of the host, {(r.stdout + r.stderr).decode()[:500]}"

    def calls(option):
        where = place(f"calls{option}")
        (where / "x.c").write_text("static int two(int a) { return a + 2; } int main(void) { extern int n; return two(n); }\n")
        r = kb11cc(where, "-O", *option.split(), "-S", "x.c")
        if r.returncode or ("jsr\tpc,_two" in (where / "x.s").read_text()) != (option == "-ninl"):
            return f"{option}: {(r.stdout + r.stderr).decode()[:300]}, the call of two() is wrong"

    jobs = [(one, (w, n)) for w in WAYS for n in (None, "main", "one", "two", "lib1", "lib2", "plain")]
    return lambda job: job[0](job[1]), jobs + [(pointers, options) for options in (["-O0"], ["-O"], ["-O", "-lto"])] + [
        (slim, 0),
        (calls, ""),
        (calls, "-ninl"),
    ]


# ---- The lines of the source ----

# Each call of `where` prints its line and its return address. All calls have different code behind them, so that no two become one.
LINES = {
    "main": """extern int two(), more(); int total;
#define W where(__LINE__)
static int small(n) { return n + 3; }
int loop(n)
int n;
{
	int i, k = W;

	for (i = W; i < 100 && W; i += W)
		total += W;
	while (n-- > 0) {
		if (n & 1)
			k ^= W;
		else
			k = small(W) +
			    small(n);
		do
			k += W;
		while (W < 0);
	}
	switch (k & 3) {
	case 0: total ^= W; break;
	case 1:
		k -= W;
	default:
		k |= W;
	}
	return W;
}
main() { loop(3); two(4); more(2);
	total = total * W;
	exit(W & 0);
}""",
    "two": """#define W where(__LINE__)
int common; static int own(n) { common += n;
	if (n > 99) own(n - 1);
	return W + n; }
int two(n) { register int i;
# line 300 "two.y"
	for (i = 0; i < n; i++) {
		common -= own(i);
		common ^= W;
	}
# line 6 "two.c"
	return W * 2;
}""",
    "more": "int more(n) {\n\n\n\tif (n)\n\t\tmore(n - 1);\n\treturn where(__LINE__); }",
}
WHERE = """.globl _where, _printf\n.text
_where: mov (sp),-(sp); mov 4(sp),-(sp); mov $1f,-(sp); jsr pc,_printf; add $6,sp; mov 2(sp),r0; rts pc
.data\n1: <%d %o\\n\\0>\n"""


def parts(table, k):
    """The kinds and the contents of the parts from k on: of PROGRAM.kdbg, or behind the names of an object."""
    word = lambda n: table[n] | table[n + 1] << 8
    while k + 8 <= len(table):
        size = word(k + 4) << 16 | word(k + 6)
        assert table[k : k + 2] == b"kl" and k + 8 + size <= len(table)
        yield table[k + 2 : k + 4], table[k + 8 : k + 8 + size]
        k += 8 + size + (size & 1)


def functions(program):
    """The name and the address of each function of a program without overlays."""
    data = program.read_bytes()
    head = struct.unpack("<8H", data[:16])
    start = 16 + head[1] + head[2]
    for k in range(start, start + head[4], 8):
        high, low, kind, value = struct.unpack("<4H", data[k : k + 8])
        name = data[start + head[4] + (high << 16 | low) :].split(b"\0")[0].decode("latin1")
        if kind & 0o37 == 2 and name[:1] in "_~":
            yield name.lstrip("_~"), value


def linetable(program):
    """The entries (overlay, address, file, line) of PROGRAM.kdbg (docs/debug.md)."""
    code, table = program.read_bytes(), Path(f"{program}.kdbg").read_bytes()
    word = lambda b, k: b[k] | b[k + 1] << 8
    sizes = [word(code, k) for k in range(2, 48, 2)]
    start = 48 if code[0] & 0o20 else 16
    size = sizes[0] + (sum(sizes[8:]) if start == 48 else 0)
    total = sum(word(code, start + k) for k in range(0, size, 2)) & 0xFFFFFFFF
    assert table[:6] == b"kdbg\1\0" and [word(table, k) for k in (6, 8, 10)] == sizes[:3]
    assert word(table, 12) << 16 | word(table, 14) == total, "the sum"
    entries = []
    for kind, table in parts(table, 16):
        if kind != b"in":
            continue
        end = len(table)
        overlay, base = word(table, 0), word(table, 2)
        k = 4
        at = line = 0
        files, new, lines = [], [], []
        while k <= end:
            c = table[k] if k < end else 0
            if c != 3 and lines and lines[-1][1] == 0:
                files = new or files
                entries += [(overlay, base + a, files[n >> 14] if n else None, n & 0x3FFF) for a, n in lines]
                new, lines = [], []
            k += 1
            if c == 1:
                at, line = word(table, k), word(table, k + 2)
                k += 4
            elif c == 2:
                at, line = word(table, k), 0
                k += 2
            elif c == 3:
                last = table.index(0, k)
                new.append(table[k:last].decode())
                k = last + 1
            elif c >= 16:
                at, line = at + (c - 16) // 10 * 2, line + (c - 16) % 10 - 3 & 0xFFFF
            else:
                assert c in (0, 5, 6) and (c == 0 or not lines), f"the code {c}"
            if c in (1, 2) or c >= 16:
                lines.append((at, line))
        k = end
    return sorted(entries, key=lambda e: e[:2])


HEADERS = [
    "sys/param.h sys/user.h sys/inode.h sys/buf.h sys/file.h sys/fs.h sys/mount.h sys/text.h sys/map.h sys/ioctl.h sys/tty.h sys/mbuf.h "
    "sys/callout.h sys/uio.h sys/dk.h sys/vm.h sys/msgbuf.h sys/ptrace.h sys/disklabel.h",
    "sys/param.h sys/socket.h sys/socketvar.h sys/protosw.h sys/domain.h sys/un.h net/if.h net/route.h netinet/in.h netinet/in_systm.h "
    "netinet/ip.h netinet/tcp.h netinet/udp.h netinet/ip_icmp.h netinet/if_ether.h",
    "sys/types.h sys/time.h stdio.h sgtty.h pwd.h grp.h utmp.h a.out.h ar.h fstab.h ttyent.h netdb.h setjmp.h signal.h math.h sys/stat.h "
    "sys/times.h sys/resource.h sys/dir.h sys/timeb.h nlist.h stab.h lastlog.h",
]
SIZES = dict(c=1, C=1, h=2, H=2, i=2, I=2, l=4, L=4, f=4, d=8, v=1)
# Three files with the same names for different things: the program must have those of each file.
SCOPES = {
    "main": """struct a { int x; }; struct bar { char c; }; struct foo { struct bar *p; }; struct foo own; static struct bar mine;
int shared[3]; extern struct far { int z; union { int i; struct { char c; long l; } s; } u; } *there; main() { struct a *q; struct in { long l; } v; v.l = q->x; return mine.c + there->z; }""",
    "two": """struct a { long y; }; struct bar { char c; long more; }; struct foo { struct bar *p; }; struct foo two; static struct bar mine;
int shared[3]; struct a file; f() { struct a { int x; } u; { struct a { char deep[9]; } w; w.deep[1] = 0; } return u.x; }
g(p) struct a *p; { return p->y + mine.more; }""",
    "three": """struct far { int z; union { int i; struct { char c; long l; } s; } u; }; union a { int x; }; union a third; struct far *there;
struct { int none; } plain; struct far *h(n) long n; { return there + n; }""",
}
PLACES = """struct a { int x; char c; }; typedef double real;
f(p, l, c, q, r, i) long l; char c; real r; struct a *q, *i; {
    int n; char b[5]; struct a s; register int k; static int none; float *z[2][3];
    { float n; int inner; W(n); W(inner); }
    { struct { char x[3]; int y; } other; W(other); }
    W(p); W(l); W(c); W(q); W(r); W(i); W(n); W(b); W(s); W(z); k = none; return k; }
main() { f(1, 2L, 'c', 0, 1.0, 0); return 0; }
"""


def typetable(path):
    """The lines of the types of each object, from a program or an object (docs/debug.md)."""
    code = path.read_bytes()
    word = lambda k: code[k] | code[k + 1] << 8
    if path.suffix == ".o":
        k = 16 + 2 * (word(2) + word(4)) + word(8)
        k += word(k) << 16 | word(k + 2)
        found = parts(code, k + (k & 1))
    else:
        found = parts(Path(f"{path}.kdbg").read_bytes(), 16)
    return [contents.decode().split("\n") for kind, contents in found if kind == b"ty"]


def definitions(lines):
    """The structures and the variables of an object: those of each function, and those of the file."""
    scopes, now = {"": []}, None
    for line in lines:
        if line[:1] == "f":
            now = scopes.setdefault(line.split()[0][1:], [])
        elif line == "e":
            now = scopes[""]
        elif line[:1] and line[0] in "suvw":
            tag = line[0] in "su"
            now.append(("tag" if tag else "name", line.split()[-1] if tag else line.split()[0][1:], [line]))
        elif line[:1] and line[0] in "m}":
            now[-1][2].append(line)
    return scopes


@Part("types")
def types(options):
    """The structures have the sizes and the places that the cc of 2.11BSD gives them, and a program has those of all its files."""

    def size(t, tags):
        if t[0] in "*(":
            return 2
        if t[0] == "[":
            n, t = t[1:].split(";", 1)
            return int(n) * size(t, tags)
        return tags[t[1:]] if t[0] in "SU" else SIZES[t]

    def headers(where, files):
        text = "".join(f"#include <{h}>\n" for h in files.split())
        (where / "h.c").write_text(text)
        plain = run([BUILD / "kcpp", "-S", f"{ROOT}/usr/include", "h.c"], where).stdout.decode(errors="replace")
        tags = sorted(set(re.findall(r"\b(struct|union)\s+(\w+)\s*\{", plain)))
        # without the macros: some members have the name of one
        text = re.sub(r"^#.*\n", "", plain, flags=re.M) + "".join(f"{kind} {tag} v_{tag};\n" for kind, tag in tags)
        (where / "t.c").write_text(text + "main() { return 0; }\n")
        r = kb11cc(where, "-g", "-trad", "-O", "-o", "t", "t.c")
        if r.returncode:
            return (r.stdout + r.stderr).decode()[:500]
        (lines,) = typetable(where / "t")
        found = [d for d in definitions(lines)[""] if d[0] == "tag"]
        sizes = {name: int(d[0].split()[0][1:]) for _, name, d in found}
        missing = {tag for _, tag in tags} - set(sizes)
        if missing:
            return f"not in the table: {missing}"
        prints, expected = [], []
        for _, name, lines in found:
            prints.append(f'printf("{name} %d\\n", sizeof v_{name});')
            expected.append(f"{name} {sizes[name]}")
            path = [f"v_{name}"]
            for line in lines[1:]:
                if line == "}":
                    path.pop()
                    continue
                at, member, t = line[1:].split(" ")
                at, *bits = map(int, at.split(":"))
                base, v = ".".join(path), ".".join(path + [member])
                if t[-1] in "{<":
                    prints.append(f'printf("{v} %d\\n", (char *)&{v} - (char *)&{base});')
                    expected.append(f"{v} {at}")
                    if t in "{<":
                        path.append(member)
                        continue
                    return f"an array of a structure without a tag: {line}"
                if bits:
                    prints.append(
                        f'bzero(&{path[0]}, sizeof {path[0]}); {v} = -1; printf("{v} %o\\n", *(int *)((char *)&{base} + {at}));'
                    )
                    expected.append(f"{v} {((1 << bits[1]) - 1) << bits[0]:o}")
                    continue
                prints.append(f'printf("{v} %d %d\\n", (char *)&{v} - (char *)&{base}, sizeof {v});')
                expected.append(f"{v} {at} {size(t, sizes)}")
                if t in ("c", "C", "h", "H", "i", "I"):
                    prints.append(f'{v} = -1; printf("{v} %d\\n", {v} < 0);')
                    expected.append(f"{v} {int(t.islower())}")
        prints = [prints[k : k + 30] for k in range(0, len(prints), 30)]
        text += "".join(f"p{k}() {{ {chr(10).join(p)} }}\n" for k, p in enumerate(prints))
        (where / "u.c").write_text(text + "main() { " + "".join(f"p{k}(); " for k in range(len(prints))) + "return 0; }\n")
        r = guest(["cc", "-i", "-o", "u", "u.c"], where)
        if r.returncode:
            return (r.stdout + r.stderr).decode()[:500]
        out = guest(["./u"], where).stdout.decode().splitlines()
        bad = [(a, b) for a, b in zip(out, expected) if a != b]
        if bad or len(out) != len(expected) or len(out) < 200:
            return f"{len(out)} lines, {len(expected)} expected; cc and the table: {bad[:5]}"

    def scopes(where, way):
        names = list(SCOPES)
        for n, text in SCOPES.items():
            (where / f"{n}.c").write_text(text)
            r = kb11cc(where, *way.split(), "-g", "-trad", "-c", f"{n}.c")
            if r.returncode:
                return (r.stdout + r.stderr).decode()[:500]
        for order in [names, names[::-1]]:
            files = [f"{n}.o" for n in order]
            if "-lto" not in way and order == names:
                files = [files[0], "-Z", *files[1:], "-Y"]
            r = kb11cc(where, *way.split(), "-g", "-i", "-o", "p", *files)
            if r.returncode:
                return (r.stdout + r.stderr).decode()[:500]
            program = [definitions(lines) for lines in typetable(where / "p")]
            objects = [definitions(typetable(where / f"{n}.o")[0]) for n in order]
            if len(program) != len(objects):
                return f"{len(program)} parts"
            first, left = {}, 0
            for part in program:
                for kind, name, lines in part[""]:
                    first.setdefault((kind, name), lines)
            for n, part, whole in zip(order, program, objects):
                if {f: d for f, d in part.items() if f} != {f: d for f, d in whole.items() if f}:
                    return f"{n}: another function"
                own = {d[:2]: d[2] for d in part[""]}
                for kind, name, lines in whole[""]:
                    left += (kind, name) not in own
                    if own.get((kind, name)) or first.get((kind, name)) != lines:
                        if own.get((kind, name)) != lines:
                            return f"{n}: {name} is {own.get((kind, name))}, and not {lines}"
            if left != 4:
                return f"{left} are not there two times"

    def places(where, _):
        text = re.sub(r"W\((\w+)\)", r'printf("\1 %d\\n", (char *)&\1 - (char *)fp())', PLACES)
        (where / "f.s").write_text(".globl _fp\n.text\n_fp: mov r5,r0; rts pc\n")
        (where / "p.c").write_text(text)
        r = kb11cc(where, "-O0", "-g", "-trad", "-i", "-o", "p", "p.c", "f.s")
        if r.returncode:
            return (r.stdout + r.stderr).decode()[:500]
        out = sorted(guest(["./p"], where).stdout.decode().splitlines())
        table = [line.split() for line in typetable(where / "p")[0] if line[:1] and line[0] in "al"]
        table = sorted(f"{name} {int(at[1:]) + 4 * (at[0] == 'a')}" for at, name, *_ in table if name != "k")
        if out != table or len(out) != 13:
            return f"{out}, and the table has {table}"

    def one(job):
        function, k = job
        where = place(f"types-{function.__name__}{k.replace(' ', '') if function is scopes else HEADERS.index(k) if k else ''}")
        return function(where, k)

    return one, [(headers, h) for h in HEADERS] + [(scopes, k) for k in ("-O0", "-O", "-O -lto")] + [(places, "")]


@Part("lines")
def lines(options):
    """-g changes nothing but the table, and each return address of a call has the line of this call."""

    def same(where, file, level):
        out = []
        for option in [], ["-g"]:
            old = [] if file[0] in ("modern.c", "c99.c") else ["-trad"]
            r = kb11cc(where, *level.split(), *option, *old, "-i", "-o", "p", *file)
            if r.returncode:
                return (r.stdout + r.stderr).decode()[:500]
            code = (where / "p").read_bytes()
            sizes = int.from_bytes(code[2:4], "little") + int.from_bytes(code[4:6], "little")
            out.append(
                code[: 48 + sizes + sum(code[k] + code[k + 1] * 256 for k in range(18, 48, 2)) if code[0] & 16 else 16 + sizes]
            )
        # the length of the names is in the head: a unit of -lto has the number of the process
        if out[0][:8] + out[0][10:] != out[1][:8] + out[1][10:]:
            return "-g gives another program"

    def one(job):
        if job[0] == "many":  # with the lines, its second form has more than 64 KiB
            where = place("lines-many")
            calls = " + ".join(f"group_{g:02d}(x)" for g in range(35))
            (where / "many.c").write_text(many_functions(350) + f"main() {{ int x; long s = 0; for (x = 0; x < 3; x++) s += {calls}; return (int)s; }}\n")
            return same(where, ["many.c"], job[1])
        if job[0] in SOURCES:  # large functions
            where = place(f"lines-{job[0]}")
            shutil.copytree(HERE.parent / "src", where, dirs_exist_ok=True)
            return same(where, [f"{n}.c" for n in SOURCES[job[0]]], job[1])
        if isinstance(job[0], Path):
            file, level = job
            where = place(f"lines-{file.stem}{level.replace(' ', '')}")
            shutil.copy(file, where)
            return same(where, [file.name], level)
        way, level = job
        where = place(f"lines{ways.index(way)}{level.replace(' ', '')}")
        for n, text in LINES.items():
            (where / f"{n}.c").write_text(text)
        (where / "w.s").write_text(WHERE)
        if way == "-r":
            for n in LINES:
                kb11cc(where, *level.split(), "-g", "-trad", "-c", f"{n}.c")
            guest(["ar", "r", "libmore.a", "more.o"], where)  # the name has letters of options
            guest(["ranlib", "libmore.a"], where)
            r = run([BUILD / "kld", "-r", "-o", "all.o", "main.o", "-L.", "-lmore", "two.o"], where)
            r = r if r.returncode else kb11cc(where, "-i", "-o", "p", "all.o", "w.s")
            error = r.returncode and (r.stdout + r.stderr).decode()[:500]
        else:
            error = same(where, [f"{w}.c" if w in LINES else w for w in way.split()], level)
        if error:
            return error
        guest(["cc", "-o", "old", *(f"{n}.c" for n in LINES), "w.s"], where)
        old, calls = ([line.split() for line in guest([p], where).stdout.decode().splitlines()] for p in ("./old", "./p"))
        table = linetable(where / "p")
        if not calls or [n for n, _ in calls] != [n for n, _ in old]:
            return f"{len(calls)} calls, and {len(old)} in the program from cc"
        bad, seen = [], set()
        for n, address in calls:
            address = int(address, 8) - 2
            before = [e for e in table if e[1] <= address and (e[0] != 0) == (address >= 8192)]
            seen.add(before[-1][2] if before else None)
            if not before or before[-1][3] != int(n):
                bad.append((n, oct(address), before[-1:]))
        if bad or seen != {"main.c", "two.c", "two.y", "more.c"}:
            return f"{bad[:4]}, {seen}"

    ways = ["main two more w.s", "main -Z two more -Y w.s", "-r"]
    levels = ["-O0", "-O1", "-O", "-O -size", "-O -cut", "-O -lto -ninl"]  # each file must have a function in the program
    jobs = [(w, k) for w in ways for k in levels] + [(ways[0], "-O -priv")]
    jobs += [(p, "-O -lto") for p in SOURCES] + [("many", "-O -lto")]
    return one, jobs + [(f, k) for f in sorted((HERE / "c").glob("*.c")) for k in ("-O0", "-O", "-O -lto")]


# As in the C library: a line for the assembler defines `fltused`, which each object with floating point needs. The usual object
# fp.o needs conv.o, and a part of conv.o is in the optimized program already.
FLOATING = {
    "main": "double half = 0.5; main() { put(digits((int)(half * 1234))); return 0; }",
    "put": "put(n) { char c = 48 + n; write(1, &c, 1); }",
    "fp": 'int pfp(n) { asm(".globl fltused; fltused:"); return conv(n); }',
    "conv": "int last = 7; int conv(n) { return n + last; } int digits(n) { return last = n % 10; }",
}


@Part("the size of programs")
def sizes(options):
    """What the linker leaves out, and what it does if a program is too large."""

    def floating(where, native):
        """A program without printf() does not get the functions that write floating point, but for a usual object they are there."""
        for n, text in FLOATING.items():
            (where / f"{n}.c").write_text(text)
            kb11cc(where, "-O", "-trad", *([] if n == native else ["-lto"]), "-c", f"{n}.c")
        guest(["ar", "r", "lib.a", "fp.o", "conv.o"], where)
        guest(["ranlib", "lib.a"], where)
        r = kb11cc(where, "-i", "-o", "p", "main.o", "put.o", "lib.a")
        there = b"_pfp" in guest(["nm", "p"], where).stdout
        out = guest(["./p"], where).stdout
        if r.returncode or r.stderr or r.stdout or there != (native == "main") or out != b"7":
            return f"{(r.stdout + r.stderr).decode()[:500]!r}, the function is there: {there}, {out}"

    def large(where, _):
        """The program has more than 64 KiB, but not with -size: the linker finds this out."""

        def link(count, *more):
            """Functions that are only in a table: their arguments are on the stack, and -size gives them the usual frame."""
            files = [f"part{k}.c" for k in range(0, count, 100)]
            for k, f in enumerate(files):
                some = range(100 * k, min(100 * k + 100, count))
                text = "".join(
                    f"int f{n}(a, b, c) {{ int x = mix(a), y = mix(b); return mix(x + y) + mix(x - c) + y + {n}; }}\n" for n in some
                )
                (where / f).write_text(text)
            text = (
                "int mix(n) { return (n ^ n >> 3) + (n & 7) * 5; }\nextern int "
                + ", ".join(f"f{n}()" for n in range(count))
                + ";\n"
            )
            text += "int (*table[])() = { " + ",\n".join(f"f{n}" for n in range(count)) + " };\n"
            text += f'main() {{ int s = 0, n; for (n = 0; n < {count}; n++) s += (*table[n])(n, 2, s); printf("%d\\n", s); return 0; }}\n'
            (where / "main.c").write_text(text)
            r = kb11cc(where, "-O", "-lto", "-trad", *more, "-i", "-o", "p", "main.c", *files)
            return r, int(guest(["size", "p"], where).stdout.split()[5])

        fast, small = [[link(n, *o)[1] for n in (400, 700)] for o in ([], ["-size"])]
        count = 400 + int(300 * (2 * 65536 - fast[0] - small[0]) / (fast[1] - fast[0] + small[1] - small[0]))
        fast, small = [a + (b - a) * (count - 400) // 300 for a, b in (fast, small)]
        r, size = link(count)
        out = guest(["./p"], where)
        if r.returncode or r.stderr or out.returncode or fast < 66000 or size > 65535:
            return (
                f"{count} functions, {fast} and {small} bytes; {size}, {(r.stdout + r.stderr).decode()[-300:]!r}, {out.returncode}"
            )

    def broken(where, name):
        """A pass that fails in the link, for example because /tmp is full: a warning, a usual program, and no files stay."""
        (where / "bin").mkdir()
        for p in SOURCES:
            (where / "bin" / p).symlink_to(BUILD / p)
        (where / "bin" / name).unlink()
        script = 'echo x >"$1"0; exit 1' if name == "klto" else f'case "$*" in *-lto*) exit 1;; esac; exec {BUILD}/{name} "$@"'
        (where / "bin" / name).write_text(f"#!/bin/sh\n{script}\n")
        (where / "bin" / name).chmod(0o755)
        (where / "p.c").write_text('main() { printf("%d\\n", 42); return 0; }\n')
        r = kb11cc(where, "-O", "-lto", "-trad", "-i", "-o", "p", "p.c", passes=where / "bin")
        left = sorted(f.name for f in where.iterdir() if f.name.startswith("kl"))
        out = guest(["./p"], where).stdout
        if r.returncode or b"no optimization of the program" not in r.stdout or out != b"42\n" or left:
            return f"{r.returncode}, {(r.stdout + r.stderr).decode()[-300:]!r}, {out}, {left}"

    def one(job):
        f, argument = job
        r = f(place(f"size-{f.__name__}-{argument}"), argument)
        return r and f"{f.__name__}: {r}"

    def once(where, option):
        """Functions with one call: -lto puts them in its place, but not all of them. The output is that of -O0."""
        body = "".join(f"x = x * 3 + (y ^ {k}); y += x >> {k % 5 + 1}; if (x == {k}) y = 0; " for k in range(90))
        text = f"""int seen;
static int inner(a, b) {{ int k, s = b; for (k = 0; k < a; k++) s = s * 3 + (k ^ b) - (s >> 2) + seen; seen += s; return s; }}
static int outer(a) {{ int s = a + 1; while (s < 50) s += inner(3, s) % 7 + 9; return s * 2 - a; }}
static double real(x, y) double x, y; {{ double t = x * y + 1.5; while (t > 9.0) t = t / 2.0 - y * 0.25; return t + x; }}
static int array(n) {{ char text[2000]; int k, s = 0; for (k = 0; k < 2000; k += 99) text[k] = n + k; for (k = 0; k < 2000; k += 99) s += text[k]; return s; }}
int again(n) {{ return n == 0 ? 1 : again(n - 1) * 3 + array(n); }}
static int cases(n) {{ switch (n) {{ case 1: return 5; case 2: return 7; case 9: return 1; }} return n; }}
int fewer(a, b, c) {{ if (b) return a * 5 + b - seen % 3; return c; }}
static int taken(n) {{ return n * n - seen % 5 + 3; }}
int (*pointer)() = taken;
static int late(n) {{ int k, s = n; for (k = 0; k < 9; k++) s = s * 5 + (k ^ n) - (s >> 3) + seen % 4 + (s & 31) * k - (n | s) % 9 + (k << 3 ^ s); return s; }}
static int both(n) {{ int k, s = n; for (k = 0; k < 7; k++) s = s * 7 + (k ^ n) - (s >> 2) + seen % 6 + (s & 63) * k - (n | s) % 5 + (k << 2 ^ s); return s; }}
int large(x, y) {{ {body} return late(x + y); }}
static int never(n) {{ int k; for (k = 0; k < n; k++) seen += k * n; return seen; }}
int even(n) {{ int odd(); return n ? odd(n - 1) : seen % 2; }}
int odd(n) {{ return n ? even(n - 1) : seen % 3 + 5; }}
int back(n) {{ return n; printf("%d", never(n)); }}
int main() {{ int k, s = 0; double d = 0; for (k = 0; k < 9; k++) {{ s += outer(k); d += real(d, 0.5); s ^= cases(k); }} s += early(1) - second(s) + early(s) * second(4);
 printf("%d %d %d %d\\n", s, (int)(d * 100.0), seen, both(s) ^ both(seen)); printf("%d %d %d %d %d %d\\n", even(9), again(40), taken(3), (*pointer)(4), large(3, 4), back(6)); return 0; }}
"""
        # in another file, calls that stay in functions that are not the last ones
        other = """extern int seen;
int early(n) { int k, s = n; for (k = 0; k < 5; k++) s = s * 3 + (k ^ n) - (s >> 2) + (s & 7) * k; return fewer(s, 2) + s; }
static int hidden(n) { int k, s = n; for (k = 0; k < 9; k++) s = s * 9 + (k ^ n) - (s >> 1) + (s & 15) * k - (n | s) % 7; return s; }
int second(n) { int k, s = n; for (k = 0; k < 4; k++) s += hidden(s) - (k ^ n); return s + n; }
"""
        (where / "p.c").write_text(text)
        (where / "q.c").write_text(other)
        results = []
        for level in ["-O0"], ["-O", "-lto", *([option] if option else [])]:
            r = kb11cc(where, *level, "-trad", "-i", "-o", "p", "p.c", "q.c")
            if r.returncode:
                return f"kb11cc {level}: {(r.stdout + r.stderr).decode()[:500]}"
            results.append(result(guest(["./p"], where)))
        if results[0] != results[1]:
            return f"{option}: {results[1][:200]} and not {results[0][:200]}"
        names = {n for n in re.findall(rb"[~_](\w+)\0", (where / "p").read_bytes())}
        here = {
            n for n in "inner outer real array cases early fewer hidden second taken both late never".split() if n.encode() in names
        }
        stay = {"array", "both", "cases", "early", "fewer", "second", "taken"}
        # without the inlining all functions stay
        want = stay | ({"inner", "outer", "real", "hidden", "late", "never"} if option == "-ninl" else set())
        if here != want and here != want - {"never"}:
            return f"{option}: the functions {sorted(here)} are in the program, and not {sorted(want)}"
        if option == "-g":
            # each function has the lines of its own file
            file = {(o, a): f for o, a, f, _ in linetable(where / "p")}
            for name, at in functions(where / "p"):
                if re.search(rf"\b{name}\([a-z, ]*\) ", text + other) and file.get((0, at)) != (
                    "p.c" if re.search(rf"\b{name}\([a-z, ]*\) {{", text) else "q.c"
                ):
                    return f"{name}() is at {at:o}, which is in {file.get((0, at))}"

    def two(where, order):
        """Two functions with one call whose calls stay. The optimizer reads the large one again in pieces, and must not forget the other."""
        long = "(float)(double)(long)(double)(int)(" * 18
        text = "#include <stdio.h>\nvolatile int g = 3; volatile double d = 7.5;\n"
        text += "".join(f"static double h{k}(double x) {{ return {long}x{')' * 18}; }}\n" for k in range(5))
        step = "s = (s + g) ^ (s - g); " * 8
        text += f"static int small(int x) {{ int s = x; {step} return s; }}\n"
        text += f"static int large(int x) {{ int s = x; {step} {''.join(f'd = h{k}(d); ' for k in range(5))} return s + g; }}\n"
        text += f"int main(void) {{ int s = g; {'g += g + g + g; ' * 48} {' '.join(f's += {f}(s);' for f in order.split())}"
        text += ' printf("%d %d %d\\n", s, g, (int)d); return 0; }\n'
        (where / "p.c").write_text(text)
        results = []
        for level in ["-O0"], ["-O", "-lto"]:
            r = kb11cc(where, *level, "-i", "-o", "p", "p.c")
            if r.returncode:
                return f"kb11cc {level}: {(r.stdout + r.stderr).decode()[:500]}"
            results.append(result(guest(["./p"], where)))
        if results[0] != results[1]:
            return f"{results[1]} and not {results[0]}"

    def many(where, _):
        """More names than the tables of klto have room for: a warning and a usual program."""
        files, each = [f"part{k}.c" for k in range(6)], 290
        for k, f in enumerate(files):
            some = range(each * k, each * (k + 1))
            text = "".join(f"int f{n}() {{ return {n}; }}\n" for n in some)
            text += f"int (*t{k}[])() = {{ " + ",\n".join(f"f{n}" for n in some) + " };\n"
            text += f"long s{k}() {{ long s = 0; int n; for (n = 0; n < {each}; n++) s += (*t{k}[n])(); return s; }}\n"
            (where / f).write_text(text)
        calls = [f"s{k}()" for k in range(len(files))]
        (where / "main.c").write_text(
            f'extern long {", ".join(calls)};\nmain() {{ printf("%ld\\n", {" + ".join(calls)}); return 0; }}\n'
        )
        r = kb11cc(where, "-O", "-lto", "-trad", "-i", "-o", "p", "main.c", *files)
        out = guest(["./p"], where)
        if b"it has too many names" not in r.stdout or out.stdout != b"%d\n" % sum(range(each * len(files))):
            return f"{r}, {out}"

    def labels(where, _):
        """A function with 1500 labels: k2 keeps their tables in libtmpmem and does the function in pieces. Before, it copied the
        function, and k3 had no room for it on 2.11BSD."""
        body = "".join(f"\tx = (x * 3 + {i}) & 1023; if (x > {i * 7 % 1000}) y ^= x; else y = (y + {i}) & 4095;\n" for i in range(500))
        (where / "f.c").write_text(
            f'#include <stdio.h>\nint f(x) int x; {{ int y = 0;\n{body}\treturn y; }}\n'
            'int main() { printf("%d %d\\n", f(3), f(500)); return 0; }\n'
        )
        text = run([BUILD / "kcpp", "-S", f"{ROOT}/usr/include", "f.c"], where).stdout
        k1 = run([BUILD / "k1"], where, input=text).stdout
        (where / "f.k1").write_bytes(k1)
        with open(where / "f.k1") as f:  # k2 reads its input again
            k2 = run([BUILD / "k2"], where, stdin=f)
        pieces = re.findall(rb"(?m)^P ", run([BUILD / "irtext"], where, input=k2.stdout).stdout)
        if k2.returncode or len(pieces) < 2:
            return f"k2 does not do the function in pieces: exit {k2.returncode}, {len(pieces)} marks of pieces"
        r = kb11cc(where, "-O", "-o", "p", "f.c")
        host = run([*HOST, "-o", "host", "f.c"], where)
        if r.returncode or host.returncode:
            return (r.stdout + r.stderr + host.stdout + host.stderr).decode()[:500]
        got, want = result(guest(["./p"], where)), result(run(["./host"], where))
        if got != want:
            return f"the program gives {got}, not {want}"

    def strings(where, _):
        """A table of strings, which are in other units than the table: an object with a large number of outside names."""
        texts = [f"text number {n}" for n in range(1450)]
        (where / "main.c").write_text(
            "char *table[] = { " + ",\n".join(f'"{t}"' for t in texts) + " };\n"
            f"main() {{ long s = 0; int n; for (n = 0; n < {len(texts)}; n++) s += strlen(table[n]) * (long)table[n][13];"
            ' printf("%ld\\n", s); return 0; }\n'
        )
        r = kb11cc(where, "-O", "-lto", "-trad", "-i", "-o", "p", "main.c")
        out = guest(["./p"], where)
        if r.stdout or r.stderr or out.stdout != b"%d\n" % sum(len(t) * ord((t + "\0\0")[13]) for t in texts):
            return f"{r}, {out}"

    return one, [
        (floating, None),
        (floating, "main"),
        (large, None),
        (labels, None),
        (many, None),
        (strings, None),
        (two, "small large"),
        (two, "large small"),
        (once, None),
        (once, "-size"),
        (once, "-g"),
        (once, "-ninl"),
        (once, "-cut"),
        (once, "-priv"),
        (broken, "klto"),
        (broken, "k4"),
    ]


# ---- The compiler on 2.11BSD ----


def many_functions(n):
    """C with n small functions, with names that as and kas do not cut, and calls of them in groups of 10"""
    text = "".join(f"int a_small_function_with_nr_{i:03d}(x) int x; {{ return x * {i % 7 + 2} + {i}; }}\n" for i in range(n))
    for g in range(n // 10):
        calls = " + ".join(f"a_small_function_with_nr_{g * 10 + k:03d}(x + {k})" for k in range(10))
        text += f"long group_{g:02d}(x) int x; {{ return (long){calls}; }}\n"
    return text


def generation(options, name, compiler, table=()):
    """compiler(where, ARGUMENTS) compiles the compiler for 2.11BSD, and each pass gives the same output as on this computer. `table` is
    the option for a table of the lines."""
    where = place(name)
    for f in (HERE.parent / "src").iterdir():
        shutil.copy(f, where)
    (where / "bin").mkdir()
    names = sorted({n for names in SOURCES.values() for n in names})
    with ThreadPoolExecutor() as pool:
        for n, r in zip(names, pool.map(lambda n: compiler(where, "-O", "-c", f"{n}.c"), names)):
            if r.returncode or b"error" in r.stdout + r.stderr:
                return lambda _: f"{n}.c: {(r.stdout + r.stderr).decode()[:500]}", [0]
    for program, parts in SOURCES.items():
        r = compiler(where, "-i", "-o", f"bin/{program}", *(f"{n}.o" for n in parts))
        if r.returncode:
            return lambda _: f"{program}: {(r.stdout + r.stderr).decode()[:500]}", [0]
    (where / "r.c").write_text(random_c.program(options.first, 8))
    tests = {f"c_{f.stem}": f for f in (HERE / "c").glob("*.c")}  # src/ has a stmt.c too
    for name, f in tests.items():
        shutil.copy(f, where / f"{name}.c")

    def front(name, text, what, *options):
        """k1 for 2.11BSD gives the output of k1 here, for a file that needs more memory than it had"""
        (where / f"{name}.c").write_text(text)
        (where / f"{name}.i").write_bytes(run([BUILD / "kcpp", "-S", f"{ROOT}/usr/include", f"{name}.c"], where).stdout)
        with open(where / f"{name}.i") as f, open(where / f"{name}.i") as g:
            here, there = run([BUILD / "k1", *options], where, stdin=f), guest(["bin/k1", *options], where, stdin=g)
        if here.returncode or there.returncode or here.stdout != there.stdout:
            return f"k1 for {what}: exit {here.returncode} and {there.returncode}, {there.stderr.decode()[:300]}"
        return None

    def fails(command, text):
        """the command here and there stops with the message"""
        for r in run([BUILD / command[0], *command[1:]], where), guest([f"bin/{command[0]}", *command[1:]], where):
            if r.returncode == 0 or text not in r.stdout + r.stderr:
                return f"{' '.join(command)}: exit {r.returncode}, {(r.stdout + r.stderr).decode()[:300]}"
        return None

    def one(name):
        if name == "limits of kas":
            # a relocation has 12 bits for the number of a symbol of another file: behind 4096 symbols, these come first
            (where / "ext.s").write_text("".join(f"_s{i}: nop\n" for i in range(4096)) + ".globl _extfn\njsr pc,_extfn\n")
            here = run([BUILD / "kas", "-u", "-o", "ext.here", "ext.s"], where)
            there = guest(["bin/kas", "-u", "-o", "ext.there", "ext.s"], where)
            if here.returncode or there.returncode or (where / "ext.here").read_bytes() != (where / "ext.there").read_bytes():
                return f"kas for a late symbol of another file: exit {here.returncode} and {there.returncode}"
            b = (where / "ext.here").read_bytes()
            head = struct.unpack("<8H", b[:16])
            text, data, syms = head[1], head[2], head[4]
            names = b[16 + 2 * text + 2 * data + syms :]
            at = struct.unpack("<HH", b[16 + 2 * text + 2 * data : 20 + 2 * text + 2 * data])
            if struct.unpack("<H", b[14 + 2 * text + data : 16 + 2 * text + data])[0] != 0o11 or not names[at[1] :].startswith(b"_extfn\0"):
                return "the symbol of another file is not the first one, or its relocation has another number"
            # and then a program that calls printf() behind 1400 functions works
            text = "".join(f"int f{i}(a) int a; {{ return a + {i % 7}; }}\n" for i in range(1400))
            (where / "late.c").write_text(text + 'int main() { printf("%d\\n", f0(1) + f1399(2)); return 0; }\n')
            r = kb11cc(where, "-O0", "-i", "-o", "late", "late.c")
            got = result(guest(["./late"], where)) if r.returncode == 0 else r.stdout + r.stderr
            host = run([*HOST, "-std=gnu89", "-w", "-o", "late.host", "late.c"], where)
            if host.returncode or got != result(run(["./late.host"], where)):
                return f"the program with printf() behind 1400 functions gives {got[:300]}"
            # the header has 16 bits for 8 bytes of each symbol
            (where / "many.s").write_text("".join(f"jsr pc,_e{i}\n" for i in range(4100)))
            (where / "syms.s").write_text("".join(f"a{i}: nop\n" for i in range(8192)))
            error = fails(["kas", "-u", "-o", "many.o", "many.s"], b"too many symbols of other files")
            error = error or fails(["kas", "-u", "-o", "syms.o", "syms.s"], b"too many symbols")
            if error:
                return error
            # -g with more than 4096 symbols: their bytes do not fit in an int of the PDP-11
            text = "".join(f"int f{i:04d}(a) int a; {{ return a + {i % 5}; }}\n" for i in range(2100))
            (where / "debug.c").write_text(text + "int main() { return f0000(1) + f2099(2); }\n")
            r = kb11cc(where, "-g", "-O", "-S", "-o", "debug.s", "debug.c")
            here = run([BUILD / "kas", "-u", "-g", "-o", "debug.here", "debug.s"], where)
            there = guest(["bin/kas", "-u", "-g", "-o", "debug.there", "debug.s"], where)
            if r.returncode or here.returncode or there.returncode or (where / "debug.here").read_bytes() != (where / "debug.there").read_bytes():
                return f"kas -g for 2100 functions: exit {r.returncode}, {here.returncode} and {there.returncode}, {there.stderr.decode()[:300]}"
            return None
        if name == "limits of kld":
            # the same limits in the output of the linker
            (where / "d1.s").write_text(".data\n" + "".join(f".globl _a{i}\n_a{i}: 0\n" for i in range(2100)))
            (where / "d2.s").write_text(".data\n" + "".join(f".globl _b{i}\n_b{i}: 0\n" for i in range(2100)) + ".text\n.globl _target\njsr pc,_target\n")
            for k in range(3):
                (where / f"l{k}.s").write_text("".join(f"x{k}_{i}: nop\n" for i in range(2800)))
            for n in "d1", "d2", "l0", "l1", "l2":
                r = run([BUILD / "kas", "-u", "-o", f"{n}.o", f"{n}.s"], where)
                if r.returncode:
                    return f"kas for {n}.s: {(r.stdout + r.stderr).decode()[:300]}"
            error = fails(["kld", "-r", "-o", "d.out", "d1.o", "d2.o"], b"too many symbols before an undefined one")
            return error or fails(["kld", "-r", "-o", "l.out", "l0.o", "l1.o", "l2.o"], b"too many symbols for the output")
        if name == "arrays":
            # the trees of the sizes stay no longer than their declaration
            return front(name, "".join(f"int array_{i:05d}[4] = {{ {i}, 1, 2, 3 }};\n" for i in range(1500)), "1500 arrays")
        if name == "functions":
            # more symbols and names than the memory of kas on 2.11BSD had room for: the later symbols go to a table of
            # libtmpmem, and the names behind the first 64 KiB of the table of names to a second one
            (where / "functions.c").write_text(many_functions(1800))
            r = kb11cc(where, "-O", "-S", "-o", "functions.s", "functions.c")
            here = run([BUILD / "kas", "-u", "-V", "-o", "functions.here", "functions.s"], where)
            there = guest(["bin/kas", "-u", "-V", "-o", "functions.there", "functions.s"], where)
            if r.returncode or here.returncode or there.returncode or (where / "functions.here").read_bytes() != (where / "functions.there").read_bytes():
                return f"kas for 1800 functions: exit {r.returncode}, {here.returncode} and {there.returncode}, {there.stderr.decode()[:300]}"
            return None
        if name == "definitions":
            # finish() takes the type and the arguments of the last definition in the old style again. One function has a
            # declaration before, and one a pointer to itself: their types stay
            text = "int function_name_00005();\n"
            for i in range(1300):
                body = "return a + (function_name_00007 != 0);" if i == 7 else f"return a * {i % 97 + 3} + 1;"
                text += f"int function_name_{i:05d}(a) int a; {{ {body} }}\n"
            text += "int main() { return function_name_00005(2) + function_name_01299(1); }\n"
            return front(name, text, "1300 definitions", "-g")
        if name == "structures":
            # more members than the memory of k1 on 2.11BSD had room for: they go to a table of libtmpmem. -g shows the members
            # of the inner structures of `both` while it shows those of `both`
            text = "".join(f"struct type_{i:05d} {{ int a, b; char c[4]; long d; struct type_{i:05d} *next; }};\n" for i in range(600))
            text += "struct both { struct type_00001 x; struct type_00598 y; int f : 3, g : 5; };\n"
            text += 'struct both v = { { 1, 2, "ab", 3L, 0 }, { 4, 5, "cd", 6L, 0 }, 1, 2 };\n'
            return front(name, text + "int f(p) struct both *p; { return p->x.b + p->y.b + p->f + v.g; }\n", "600 structures", "-g")
        if name == "macros":
            # more macros than the memory of kcpp on 2.11BSD had room for: the later ones go to a table of libtmpmem. BIG and F
            # use so many macros of other pages that their own page leaves its frame before kcpp is at the end of their text
            far = " + ".join(f"MACRO_NAME_{i:05d}" for i in range(700, 1300, 40))
            text = "".join(f"#define MACRO_NAME_{i:05d} ({i} + 0x1234)\n" for i in range(1300))
            text += f"#define BIG {far}\n#define F(x, y) ((x) - (y))\n"
            (where / "macros.c").write_text(text + f"int a = BIG;\nint b = F({far}, MACRO_NAME_00001);\n")
            here = run([BUILD / "kcpp", "-S", f"{ROOT}/usr/include", "macros.c"], where)
            there = guest(["bin/kcpp", "macros.c"], where)
            if here.returncode or there.returncode or here.stdout != there.stdout:
                return f"kcpp for 1300 macros: exit {here.returncode} and {there.returncode}, {there.stderr.decode()[:300]}"
            return None
        if name == "symbols":
            # more symbols than the memory of kld on 2.11BSD had room for: the later ones go to a table of libtmpmem
            files = [f"s{i:02d}" for i in range(64)]
            for i, f in enumerate(files):
                text = "".join(f"int {f}_{k:02d}(x) int x; {{ return x + {k}; }}\n" for k in range(40))
                (where / f"{f}.c").write_text(text + f"int {f}() {{ return {f}_00(1); }}\n")
            (where / "main.c").write_text(f"int main() {{ return ({' + '.join(f'{f}()' for f in files)}) != {len(files)}; }}\n")
            with ThreadPoolExecutor(8) as pool:
                for r in pool.map(lambda f: kb11cc(where, "-O", "-c", f"{f}.c"), ["main", *files]):
                    if r.returncode:
                        return (r.stdout + r.stderr).decode()[:500]
            inputs = ["main.o", *(f"{f}.o" for f in files)]
            here = run([BUILD / "kld", "-X", "-i", "-o", "here", f"{ROOT}/lib/crt0.o", *inputs, f"-L{ROOT}/lib", "-lc"], where)
            there = guest(["bin/kld", "-X", "-i", "-o", "there", "/lib/crt0.o", *inputs, "-lc"], where)
            if here.returncode or there.returncode or (where / "here").read_bytes() != (where / "there").read_bytes():
                return f"kld for 2625 symbols: exit {here.returncode} and {there.returncode}, {there.stdout.decode()[:300]}"
            return None
        if name == "names":
            # more names than the memory of k1 on 2.11BSD had room for: their texts go to a table of libtmpmem
            text = "".join(f"extern int external_name_{i:05d}();\n" for i in range(1800))
            return front(name, text + "int f() { return external_name_00000() + external_name_01799(); }\n", "1800 names")
        if name == "many":
            # more names than the memory of kas on 2.11BSD has room for; as of 2.11BSD stops before
            (where / "many.c").write_text(many_functions(500))
            r = kb11cc(where, "-O0", "-S", "-o", "many.s", "many.c")
            here, there = [f(["-u", "-o", o, "many.s"], where) for f, o in ((lambda a, w: run([BUILD / "kas", *a], w), "here.o"),
                                                                             (lambda a, w: guest(["bin/kas", *a], w), "there.o"))]
            if r.returncode or here.returncode or there.returncode or (where / "here.o").read_bytes() != (where / "there.o").read_bytes():
                return f"kas for 500 functions: exit {r.returncode}, {here.returncode} and {there.returncode}, {there.stderr.decode()[:300]}"
            return None
        here = run([BUILD / "kcpp", "-S", f"{ROOT}/usr/include", f"{name}.c"], where)
        there = guest(["bin/kcpp", f"{name}.c"], where)
        text = here.stdout.replace(f"{ROOT}/usr".encode(), b"/usr")
        if here.returncode or there.returncode or text != there.stdout:
            return f"kcpp for {name}.c: exit {here.returncode} and {there.returncode}, {there.stderr.decode()[:300]}"
        kb11cc(where, "-E", "-o", f"{name}.", f"{name}.c")
        for p, before, after, option in PASSES:
            text, out = where / f"{name}.{before}", f"{name}.{after}"
            option = [option] if option else [*table, *["-trad"] * (name == "c_old")] if p == "k1" else []
            with open(text) as f, open(text) as g:
                here, there = run([BUILD / p, *option], where, stdin=f), guest([f"bin/{p}", *option], where, stdin=g)
            if here.returncode or there.returncode or here.stdout != there.stdout:
                return f"{p} for {name}.c: exit {here.returncode} and {there.returncode}, {there.stderr.decode()[:300]}"
            (where / out).write_bytes(here.stdout)
            if p == "k3":
                shutil.copy(where / out, where / f"{name}.a.s")
                there = objects(where, f"{name}.a", (["bin/kas"], guest))
                if not there[0] == there[1] == there[2] or not isinstance(there[0], bytes):
                    return f"kas for {name}.c: not the same objects from as, kas here, and kas there"
                if table:
                    _, here, there = objects(where, f"{name}.a", ([BUILD / "kas", *table], run), (["bin/kas", *table], guest))[1:]
                    # an object without code has no lines
                    if here != there or (b"klin\0\0" in here) != (option != ["-slim"]):
                        return f"kas {table} for {name}.c: not the same objects here and there"

    return one, [*names, "r", *tests, "many", "functions", "limits of kas", "limits of kld", "names", "arrays", "definitions", "structures", "symbols", "macros"]


@Part("on 2.11BSD")
def native(options):
    """The `cc` of 2.11BSD compiles the compiler."""
    return generation(options, "native", lambda where, *arguments: guest(["cc", *arguments], where))


# ---- The debugger ----

VALUES = """struct in { char c; long l; }; struct s { int a; unsigned b; unsigned low : 3, mid : 7, high : 6; struct in in; struct s *next; char text[6]; };
char c = -5; unsigned char uc = 200; short h = -300; unsigned short uh = 60000; int i = -1234; unsigned u = 50000; long l = -100000; unsigned long ul = 3000000000;
int table[4][3] = { 1, 2, 3, -4, 5, 6, 7, 8, -9, 10, 11, 12 }; int *p = &table[1][1]; double d = 1234.5; float f = -2.25;
struct s one = { 7, 40000, 5, 100, 33, { 'x', 70000 }, 0, "abc" }, all[3], *sp = &one; static long mine[2] = { 5, -6 };
"""
LEAVES = """c uc h uh i u l ul table[1][2] table[2][0] *p p[-2] *(p+3) one.a one.b one.low one.mid one.high one.in.c one.in.l sp->a sp->b sp->mid
    sp->in.l all[2].a mine[1] one.text[1] (int)d (long)f (char)u (unsigned)c (long)u (unsigned)i sizeof(one) sizeof(struct_in) sizeof(p[0])
    1 7 077 0x7f 40000 100000 5L 'a' &table[3][0]-p (int)sp->next""".split()


def expression(r, depth):
    """A random expression without a division by 0 and without a shift by more than the bits of an int."""
    if depth == 0 or r.random() < 0.15:
        return r.choice(LEAVES).replace("struct_in", "struct in")
    kind = r.random()
    if kind < 0.15:
        return f"{r.choice('-~!')}({expression(r, depth - 1)})"
    left = expression(r, depth - 1)
    if kind < 0.3:
        return f"({left}) {r.choice(['/', '%', '<<', '>>'])} {r.choice([1, 2, 3, 7])}"
    return f"({left}) {r.choice('+ - * & | ^ == != < <= > >='.split())} ({expression(r, depth - 1)})"


# Each call writes its line before it, and removes it behind it. So the program knows the lines that `bt` must show. Some of the
# functions have no frame.
CHAIN = """int at[20], n, result; long total; double real = 2.5;
#define CALL(f) (at[n++] = __LINE__, result = (f), n--, result)
last(a, b) char *b; { if (a < -30000) last(a + 1, b); total += a + n; return *b; }
static int few(a) { int k = a * 3; return CALL(last(k, "text")); }
int quiet(a, b, d, c) double d; { int k; for (k = 0; k < c; k++) total += b; return a + b + (d > total); }
int sum(a, b, d, c) double d; { total ^= 1; return a + CALL(few(b)) + (d > c); }
int lone(d, k) double d; { return CALL(sum(k, 1, d * 2.0, k)) + 1; }
int many(a, l, d, b) long l; double d; char *b; { char room[300]; room[a] = l; total += (long)d;
    if (a & 1) a = quiet(a, CALL(few(a + room[a])), real, a);
    return CALL(few(a)); }
int again(k) { register int j; for (j = k; j > 5; j--) total++; switch (k) { case 0: return CALL(many(1, 2L, real + 1, "b")); case 1: total = 0; default: total++; break;
    case 2: CALL(few(k)); total -= 2; break; case 3: total -= 3; break; case 4: total *= 5; break; case 5: total ^= 9; }
    return CALL(again(k - 1)); }
int pointer(f, k) int (*f)(); { if (k < -30000) pointer(f, k + 1); return CALL((*f)(k)); }
main() { int k = CALL(pointer(again, 3));
    return CALL(few(k)) + CALL(lone(1.5, 3)) & 0; }
"""
# The statements with T tell their line, so that the steps must show the same lines.
STEPS = """int at[200], n; extern int strlen();
#define T at[n++] = __LINE__;
int inner(k)
{
	int j;
	for (j = 0; j < k; j++)
		T
	T return j;
}
main()
{
	int i, sum = 0;
	T sum = strlen("one");
	for (i = 0; i < 3; i++) {
		T if (i == 1) {
			T continue;
		}
		T sum += inner(i);
	}
	T sum += inner(1) + inner(2);
	T last();
	return 0;
}
last() { ; }
"""


# Overlays, static functions with one name, and a signal. The expected lines are in PARTS_SAID: an expression for each part of the
# output, in this order.
PARTS = {
    "p": """#include <signal.h>
int total, got; extern int first(), second(), list[]; extern char word[]; int (*table[2])() = { first, second }; struct far { int x; struct far *next; } far = { 7 };
hand(s) { got += s; }
main() { int i; signal(SIGINT, hand);
    for (i = 0; i < 2; i++) total += (*table[i])(i + 1);
    kill(getpid(), SIGINT); kill(getpid(), SIGINT);
    return total > 99 ? list[1] + word[0] : total + got - 2; }""",
    "one": """static int own(few) { return few * 3; } int list[3] = { 4, 5, 5 }; char word[] = "two"; static int mine = 11;
int first(n)
{
    return own(n) + second(n);
}""",
    "two": """static int own(text, k) char *text; { return text[k]; } static long mine = 22;
int second(n)
{
    return own("abc", n) - 'b';
}""",
}
PARTS_SAID = [
    ("what table", r"int \(\*\[2\]\)\(\)"),
    ("what first", r"int \(\)"),
    ("p table", r"\{0\d+ <_first>, 0\d+ <_second>\}"),
    ("p list", r"\{4, 5 <2 times>\}"),
    ("p word", r'"two"'),
    ("what word", r"char \[4\]"),
    ("p far.next->x + nothing", "no such name: nothing"),
    ("p far.y", "no such member: y"),
    ("p total++", r"no operator of `p`: \+\+"),
    ("p first", r"0\d+ <_first>"),
    ("p table[1] == second", "1"),
    ("b own", r"breakpoint 1: _own\S*  overlay \d  \w+\.c:1"),
    ("b two.c:4", r"breakpoint 2: _second\S*  overlay 2  two\.c:4"),
    ("b hand if s == 2", r"breakpoint 3: _hand\S*  p\.c:3 if s == 2"),
    ("run", r"breakpoint 1\n_own\S*  overlay 1  one\.c:1\n"),
    ("bt", r">0 .*_own\S*\(few=1\)  overlay 1  one\.c:1\n#1 .*_first\S*\(n=1\)  overlay 1  one\.c:4\n#2 .*_main\S*\(\)  p\.c:5\n"),
    ("p few", "1"),
    ("f", r"_first\S*  overlay 1  one\.c:4\n.*\nr0 = 0*3 "),
    ("p few", "no such name: few"),
    ("p n", "1"),
    ("frame 1", r"#1 .*_main"),
    ("p list", r"\{4, 5 <2 times>\}"),
    ("c", r"breakpoint 2\n_second\S*  overlay 2  two\.c:4\n"),
    ("bt", r">0 .*_second\S*\(n=1\)  overlay 2  two\.c:4\n#1 .*_first\S*\(n=1\)  overlay 1  one\.c:4\n#2 .*_main\S*\(\)  p\.c:5\n"),
    ("s", r"_own\S*  overlay 2  two\.c:1\n"),
    ("bt", r'>0 .*_own\S*\(text=0\d+ "abc", k=1\)  overlay 2  two\.c:1\n#1 .*_second'),
    ("p mine", "22"),
    ("frame 2", r"#2 .*_first\S*  overlay 1  one\.c:4"),
    ("p mine", "11"),
    ("p n", r"1"),
    ("del 2", r""),
    ("c", r"interrupt\n"),
    ("c", r"breakpoint 3\n_hand\S*  p\.c:3\n"),
    ("bt", r">0 .*_hand\S*\(s=2\)  p\.c:3\n(?:#\d .*\n)*#\d .*_main\S*\(\)  p\.c:6\n"),
    ("c", r"interrupt\n"),
    ("n", r"breakpoint 3\n_hand\S*  p\.c:3\n"),
    ("p got", "2"),
    ("c", r"the program ended with the code 6"),
]


# Breakpoints that stand in the way of each other, and values that are not easy. quiet.c has no table.
TRICKS = {
    "p": """#include <signal.h>
int got, wild[4] = { 0100000, 1, 2, 3 }; struct bits { char low : 3, mid : 4; } bits = { 3, 5 }; unsigned long most = 4294967295; int list[3] = { 7, 8, 9 };
struct in { int x; } inner = { 1 }; struct out { struct in *link; } out = { &inner }; extern int quiet();
hand(s) { got += s; }
leaf(k)
{
    return k * 2;
}
caller(k) { return leaf(k) + 1; }
main(argc, argv) char **argv;
{
    struct in { char *text; } other; struct out *o = &out; int i, sum = 0;
    other.text = "text";
    signal(SIGINT, hand);
    for (i = 0; i < 4; i++)
        sum += leaf(i);
    kill(getpid(), SIGINT);
    sum += quiet(sum, 2);
    sum += caller(1);
    return sum + got + other.text[4];
}""",
    "quiet": "int quiet(a, b) { int k, s = a; for (k = 0; k < b; k++) s += k * a; return s; }",
}
TRICKS_SAID = [
    ("b start", r"breakpoint 1: start"),
    ("run", r"breakpoint 1\nstart\n"),
    ("del 1", ""),
    ("b quiet", r"breakpoint 1: _quiet"),
    ("off 1", ""),
    ("b leaf if nosuch == 1", r"breakpoint 2: _leaf"),
    ("c", r"no such name: nosuch\nthe condition has no value: nosuch == 1\nbreakpoint 2\n_leaf"),
    ("c", r"the condition has no value: nosuch == 1\nbreakpoint 2\n_leaf"),
    ("p k", "1"),
    ("f", r"_main\S*  p\.c:16"),
    ("del 2", ""),
    ("b leaf if k == 99", r"breakpoint 2: _leaf"),
    ("s", r"_main\S*  p\.c:15"),
    ("s", r"_main\S*  p\.c:16"),
    ("s", r"_leaf\S*  p\.c:6"),
    ("p k", "2"),
    ("f", r"_main\S*  p\.c:16\n.*\nr0 = 000004 "),
    ("del 2", ""),
    ("b hand", r"breakpoint 2: _hand"),
    ("l 20", r"    20\t"),
    ("n", r"_main\S*  p\.c:15"),
    ("l", r">   15\t"),
    ("c", r"interrupt\n"),
    ("s", r"breakpoint 2\n_hand"),
    ("f", r"sigtramp\+2"),
    *[x for _ in range(3) for x in (("si", r"sigtramp\+\d+"), ("bt", r">0 .*sigtramp.*\n#1 .*_kill.*\n#2 .*_main.*  p\.c:17\n"))],
    ("si", "_sigreturn"),
    ("bt", r">0 .*_sigreturn.*\n#1 .*sigtramp.*\n#2 .*_kill.*\n#3 .*_main"),
    ("frame 3", r"#3 .*_main"),
    ("p other.text", r'0\d+ "text"'),
    ("p other", r"\{\n  text = 0\d+ \"text\"\n\}"),
    ("p inner", r"\{\n  x = 1\n\}"),
    ("p *o->link", r"\{\n  x = 1\n\}"),
    ("p ((struct in *)&other)->text", r'0\d+ "text"'),
    ("p *(double *)wild", r"<no number for the floating point>"),
    ("p bits.mid", "05"),
    ("p (double)most", "4294967295"),
    ("p/d most", "4294967295"),
    ("p 5u", "05"),
    ("p - -1", "1"),
    ("p sizeof( list )", "06"),
    ("p &list[1] + &list[2]", "the sum of two pointers"),
    ("p (void)5", "no value has this type"),
    ("p '", "' expected at the end"),
    ("frame 40000", "the number is too large"),
    ("x list + 2 2", r"\d+: 000011 000001\n"),
    ("del 2", ""),
    ("b caller", r"breakpoint 2: _caller"),
    ("c", r"breakpoint 2\n_caller"),
    ("off 2", ""),
    *[("ni", r"_caller")] * 2,
    ("bt", r">0 .*_caller\S*\(k=1\)"),
    *[("si", r"_(caller|leaf)")] * 3,
    ("bt", r">0 .*_leaf.*\n#1 .*_caller\S*\(k=1\).*\n#2 .*_main\S*\(argc=1, "),
    ("c", r"the program ended with the code 41"),
]


# Small sessions: the files with the options of each one, the arguments of the link, and the commands.
SESSIONS = {
    # dummy() is one instruction before target(): a breakpoint there is not the end of the step into target()
    "signal": (
        {
            "p": (
                """#include <signal.h>
int flag;
void hand(s) { flag = 1; }
void dummy() { }
void target() { flag += 10; }
main() {
    signal(SIGUSR1, hand);
    target();
    return flag;
}""",
                "-g -O -ninl -priv",
            )
        },
        "-i p.o",
        [
            ("b dummy", r"breakpoint 1: _dummy"),
            ("b p.c:8", r"breakpoint 2: _main"),
            ("run", r"breakpoint 2\n_main\S*  p\.c:8\n"),
            ("p (int)target - (int)dummy", r"\n2\n"),
            ("c 30", r"^the program ended with the code 11\n"),
        ],
    ),
    # a second signal comes in the function of the first one, and then the program goes on without a stop
    "signals": (
        {
            "p": (
                """#include <signal.h>
int x;
void hand(s) { if (s == SIGUSR1) kill(getpid(), SIGUSR2); x++; }
main() {
    signal(SIGUSR1, hand); signal(SIGUSR2, SIG_IGN); kill(getpid(), SIGUSR1); x += 10;
    x += 20;
    signal(SIGINT, hand); kill(getpid(), SIGINT); x += 100;
    return x; }""",
                "-g",
            )
        },
        "-i p.o",
        [
            ("run", r"signal 30\n_kill"),
            ("si", r"signal 31\n_kill\S*\n"),
            ("c 0", r"^interrupt\n_kill\S*\n"),
            ("b hand", r"breakpoint 1: _hand"),
            ("c", r"breakpoint 1\n_hand\S*  p\.c:3\n"),
            ("n", r"_main\S*  p\.c:7\n.*\n"),
            ("c", r"^the program ended with the code 132\n"),
        ],
    ),
    # framed() has arguments in registers and the usual frame, with a word for the first argument
    "words": (
        {
            "p": (
                """#include <setjmp.h>
jmp_buf env; extern int quiet(); int framed(a) { if (setjmp(env)) return 0; return quiet(a, 7); } main() { return framed(5); }""",
                "-g -O -lto",
            ),
            "q": ("int quiet(a, b) { return a + b; }", "-O"),
        },
        "-i p.o q.o",
        [("b quiet", "breakpoint 1"), ("run", "breakpoint 1"), ("bt", r">0 .*_quiet\S*\(000005, 000007\)\n#1 .*_framed")],
    ),
    # the static function and the static object of another file have the same names
    "names": (
        {
            "a": ("extern int foo(), bar(); int (*fp)() = foo; main() { return (*fp)() + bar(); }", "-g -O"),
            "b": ("static long x = 1; int foo() { return 1 + (int)x++; }", "-g -O"),
            "c": ("static int foo() { return 2; } int x = 42; int bar() { x++; return foo(); }", "-g -O"),
        },
        "-i a.o -Z b.o -Z c.o -Y",
        [
            ("b main", "breakpoint 1"),
            ("run", "breakpoint 1"),
            ("p fp", r"0\d+ <_foo>"),
            ("p fp == foo", r"\n1\n"),
            ("what x", r"^int\n"),
            ("p x", r"^42\n"),
            ("b bar", "breakpoint 2"),
            ("c", "breakpoint 2"),
            ("p fp == foo", r"\n0\n"),
        ],
    ),
    "statics": (
        {
            "a": ("static int mine = 11; int fa() { return mine; }", "-O"),
            "b": ("static int mine = 22; int fb() { return mine; }", "-O"),
            "c": ("extern int fa(), fb(); main() { return fa() + fb(); }", "-O"),
        },
        "-i a.o b.o c.o",
        [("b fb", "breakpoint 1"), ("run", "breakpoint 1"), ("p *(int *)&mine", r"\n22\n")],
    ),
    # the places of the variables are those of -O0, and the code of the program is another one
    "places": (
        {"p": ("main(argc) { int i, s = 0; for (i = 0; i < 3; i++) s += argc; return s; }", "-g -lto")},
        "-i p.o",
        [("b main", "breakpoint 1"), ("run", "breakpoint 1"), ("p i", "no such name: i"), ("p argc", r"\n1\n")],
    ),
    # both breakpoints at one place count, and a breakpoint at the end of `f`
    "ends": (
        {"p": ("int two(a) { return a + 2; } main() { int k = two(1); k += two(k); return k; }", "-g")},
        "-i p.o",
        [
            ("b two", "breakpoint 1"),
            ("tb two", "breakpoint 2"),
            ("run", "breakpoint 1"),
            ("b main+26", "breakpoint 2"),
            ("f", r"breakpoint 2\n_main\+26 .*\n.*\nr0 = 000003 "),
            ("b", r"1: _two.*\n2: _main\+26 .*\n"),
        ],
    ),
}
# With -lto, the arguments come in registers. framed() has the usual frame, and quiet() has no table.
REGISTERS = {
    "quiet": """int quiet(a, b) { int k, s = a; for (k = 0; k < b; k++) s += k * a; for (k = 0; k < a; k++) s ^= k * b; return s ? s : quiet(a + 1, b); }""",
    "p": """#include <setjmp.h>
int total = 4; jmp_buf env; extern int quiet();
int take(a, b, c, d) { int k; for (k = 0; k < c; k++) total += a * k; if (d > 30000) return take(b, a, c, d - 1); getpid(); return total + b; }
int framed(a) { if (setjmp(env)) return 0; if (a > 30) return framed(a - 1); return take(a, a > 1 ? total : 7, a & 1 ? 3 : total, a > 2 ? a : 1) + 1; }
main(argc, argv) char **argv; { int k, s = 0; for (k = 0; k < argc; k++) s += framed(k + 2) + quiet(k, s); return s & 0; }
""",
}


def session(where, program, commands, *more):
    """What the debugger says to these commands, without the lines of the source."""
    text = "".join(f"{c}\n" for c in commands).encode()
    (where / "commands").write_bytes(text)
    r = guest(["sh", "-c", f"./kdb {program} {' '.join(more)} <commands 2>&1"], where)
    return r.stdout.decode(errors="replace")


@Part("the debugger")
def debugger(options):
    """kdb on 2.11BSD: the values, the calls and the steps are those that the program tells."""
    compiler = place("kdb")
    for name in SOURCES["kdb"]:
        r = kb11cc(compiler, "-O", "-c", HERE.parent / f"src/{name}.c")
        if r.returncode:
            return lambda _: (r.stdout + r.stderr).decode()[:500], [0]
    r = kb11cc(compiler, "-i", "-o", "kdb", *(f"{n}.o" for n in SOURCES["kdb"]))
    if r.returncode:
        return lambda _: (r.stdout + r.stderr).decode()[:500], [0]

    def build(name, text, *more):
        where = place(f"kdb-{name}")
        shutil.copy(compiler / "kdb", where)
        (where / "p.c").write_text(text)
        r = kb11cc(where, "-g", "-i", *more, "-o", "p", "p.c")
        return where, (r.stdout + r.stderr).decode()[:500] if r.returncode else None

    def values(seed):
        r = random.Random(seed)
        known = [expression(r, k % 4) for k in range(150)]
        prints = "".join(f'printf("%ld\\n", (long)({e}));\n' for e in known)
        where, wrong = build(f"values{seed}", VALUES + "stop() { ; }\nmain() { all[2].a = 99; stop();\n" + prints + "return 0; }\n")
        if wrong:
            return wrong
        expected = guest(["./p"], where).stdout.decode().split()
        out = session(where, "p", ["b stop", "run >/dev/null", *(f"p/d (long)({e})" for e in known)]).splitlines()
        found = out[-len(known) :]
        bad = [(e, a, b) for e, a, b in zip(known, expected, found) if a != b]
        return f"{len(bad)} of {len(known)}: {bad[:4]}" if bad or len(expected) != len(known) else None

    def calls(way):
        where, wrong = build("calls" + way.replace(" ", ""), CHAIN, *way.split())
        if wrong:
            return wrong
        out = session(where, "p", ["b last", "run", *["p n", "p at", "bt", "c"] * 7])
        groups = re.findall(r"^(\d+)\n\{([^}]*)\}\n((?:[>#].*\n)+)", out, re.M)
        if len(groups) != 5 or "a call can be missing" in out or "ended with the code 0" not in out:
            return out[:3000]
        for count, lines, chain in groups:
            # again() calls itself, and its lines are equal
            full = [x for line, n in re.findall(r"(\d+)(?: <(\d+) times>)?", lines) for x in [line] * int(n or 1)][: int(count)]
            found = re.findall(r"p\.c:(\d+)", chain)[1:]
            values = re.match(r'>0  \d+  _last\S*\(a=(\d+), b=0\d+ "text"\)', chain)
            outer = re.search(r"_few\S*\(a=(\d+|\?)\)", chain)
            if not values or not outer or outer[1] != "?" and 3 * int(outer[1]) != int(values[1]):
                return f"the arguments: {chain}"
            if found != full[::-1]:
                return f"the program had the calls in {full[::-1]}, and bt has {found}: {chain}"

    def steps(way):
        where, wrong = build("steps" + way.replace(" ", ""), STEPS, *way.split())
        if wrong:
            return wrong
        told = re.search(r"^(\d+)\n\{(.*)\}$", session(where, "p", ["b last", "run", "p n", "p at"]), re.M)
        full = [x for line, n in re.findall(r"(\d+)(?: <(\d+) times>)?", told[2]) for x in [line] * int(n or 1)][: int(told[1])]
        marked = {str(n) for n, line in enumerate(STEPS.splitlines(), 1) if "T" in line and n != 2}
        out = session(where, "p", ["b main", "b last", "run", *["s"] * 60]).split("\nbreakpoint 2\n")[0]
        found, before = [], "main"
        for function, line in re.findall(r"^_(\w+)\S* +p\.c:(\d+)$", out, re.M):
            # after the end of a function, the step stops in the middle of the line with the call
            if line in marked and (before, function) != ("inner", "main"):
                found.append(line)
            before = function
        if len(full) < 15 or found != full:
            return f"the program had the lines {full}, and the steps {found}"

    def nexts(way):
        """`n` goes over a call of the same function, which comes to the same places before its end."""
        where, wrong = build("nexts" + way.replace(" ", ""), CHAIN, *way.split())
        if wrong:
            return wrong
        out = session(where, "p", ["b again if k == 3", "run", *["n", "r", "p n"] * 12])
        depths = [int(n) for n in re.findall(r"^_again\S* .*\n(?: +\d+\t.*\n)?(\d+)$", out, re.M)]
        others = set(re.findall(r"^_(\w+)", out, re.M)) - {"again", "pointer", "main"}
        if set(depths) != {2} or others or "ended with the code 0" not in out:
            return f"the calls that wait: {depths}: {out[:3000]}"

    def said(where, expected):
        out = session(where, "p", [command for command, _ in expected])
        at = 0
        for command, text in expected:
            # `^`: without any other output before it
            found = re.compile(text[1:]).match(out, at) if text[:1] == "^" else re.compile(text).search(out, at)
            if not found:
                return f"{command!r}: no {text!r} in {out[at:at + 1500]!r}"
            at = found.end()

    def parted(way):
        where = place("kdb-parts" + way.replace(" ", ""))
        shutil.copy(compiler / "kdb", where)
        for name, text in PARTS.items():
            (where / f"{name}.c").write_text(text)
            r = kb11cc(where, "-g", *way.split(), "-c", f"{name}.c")
            if r.returncode:
                return (r.stdout + r.stderr).decode()[:500]
        r = kb11cc(where, "-g", *way.split(), "-i", "-o", "p", "p.o", "-Z", "one.o", "-Z", "two.o", "-Y")
        return (r.stdout + r.stderr).decode()[:500] if r.returncode else said(where, PARTS_SAID)

    def compiled(name, files, way):
        """Only the file p.c has a table."""
        where = place(name + way.replace(" ", ""))
        shutil.copy(compiler / "kdb", where)
        for n, text in files.items():
            (where / f"{n}.c").write_text(text)
            r = kb11cc(where, *["-g"] * (n == "p"), *way.split(), "-c", f"{n}.c")
            if r.returncode:
                return where, (r.stdout + r.stderr).decode()[:500]
        r = kb11cc(where, "-g", *way.split(), "-i", "-o", "p", *(f"{n}.o" for n in files))
        return where, (r.stdout + r.stderr).decode()[:500] if r.returncode else None

    def tricks(way):
        where, wrong = compiled("kdb-tricks", TRICKS, way)
        return wrong or said(where, TRICKS_SAID)

    def small(name):
        files, link, expected = SESSIONS[name]
        where = place(f"kdb-{name}")
        shutil.copy(compiler / "kdb", where)
        for n, (text, options_) in files.items():
            (where / f"{n}.c").write_text(text)
            r = kb11cc(where, *options_.split(), "-c", f"{n}.c")
            if r.returncode:
                return (r.stdout + r.stderr).decode()[:500]
        r = kb11cc(where, *["-g"] * any("-g" in o for _, o in files.values()), "-o", "p", *link.split())
        return (r.stdout + r.stderr).decode()[:500] if r.returncode else said(where, expected)

    def registers(way):
        """At each instruction, `bt` goes back to the start of the program."""
        where, wrong = compiled("kdb-registers", REGISTERS, way)
        if wrong:
            return wrong
        out = session(where, "p", ["b main", "run", "bt", "b framed", "c", "del", *["si", "bt"] * 400])
        found = out.split("\n>0 ")[1:]
        # up to the return of main()
        end = next(
            (k for k, b in enumerate(found) if "_main" not in b and re.search(r"  start\+\d+\(\)", b) and "not known" not in b),
            len(found),
        )
        found = found[:end]
        wrong = [b for b in found if not re.search(r"_main\S*\(argc=1, argv=0\d+\)  p\.c:5\n#\d+ .*  start\+\d+\(\)", b)]
        # in the code of setjmp, a part of the stack is another one
        wrong = [b for b in wrong if "setjmp" not in b.splitlines()[0]]
        if len(found) < 100 or wrong:
            return f"{len(found)} places, {len(wrong)} wrong: {wrong[:3]}"

    jobs = [(values, seed) for seed in range(1, 9)]
    jobs += (
        [(calls, way) for way in ("-O0", "-O", "-O -priv", "-O -lto -ninl")]
        + [(nexts, way) for way in ("-O0", "-O -priv")]
        + [(steps, "-O0"), (parted, "-O0"), (tricks, "-O0")]
        + [(registers, way) for way in ("-O0", "-O -priv", "-O -lto")]
        + [(small, name) for name in SESSIONS]
    )
    return lambda job: (r := job[0](job[1])) and f"{job[0].__name__} {job[1]}: {r}", jobs


@Part("compiled by itself")
def itself(options):
    """The compiler compiles itself. Its passes also have room for the lines."""
    return generation(options, "itself", lambda where, *arguments: kb11cc(where, "-priv", *arguments), ("-g",))


@Part("the command", needs_guest=False)
def command_here(options):
    """kb11cc keeps no memory for a file after it: one command can compile many files in the 64 KiB of 2.11BSD."""
    where = place("command")

    def one(_):
        r = run(["cc", "-std=gnu89", "-g", "-fsanitize=address", "-o", "kb11cc", HERE.parent / "src" / "kb11cc.c"], where)
        if r.returncode:
            return (r.stdout + r.stderr).decode()[:500]
        files = [f"c{i}.c" for i in range(10)]
        for i, f in enumerate(files):
            (where / f).write_text(f"int f{i}(a) int a; {{ return a + {i}; }}\n")
        for options_ in ["-O", "-c"], ["-S"], ["-P"]:
            r = run(["./kb11cc", f"-B{BUILD}/", *options_, *files], where, env=dict(os.environ, ASAN_OPTIONS="detect_leaks=1"))
            if r.returncode or b"leaked" in r.stderr:
                return f"kb11cc {' '.join(options_)}: exit {r.returncode}, {r.stderr.decode()[-300:]}"

    return one, [0]


@Part("the command on 2.11BSD")
def command(options):
    """kb11cc on 2.11BSD: from a file of C to a program that runs."""
    where = OUT / "native"

    def one(_):
        (where / "one.c").write_text(
            'extern int two();\nint main(void) { printf("%d\\n", two(20)); return 3; }\n#include <stdio.h>\n'
        )
        (where / "two.c").write_text("int two(int n) { return n * 2 + BASE; }\n")
        r = guest(["bin/kb11cc", "-Bbin/", "-DBASE=2", "-o", "both", "one.c", "two.c"], where)
        if r.returncode:
            return f"exit {r.returncode}: {(r.stdout + r.stderr).decode()[:500]}"
        r = result(guest(["./both"], where))
        if r != b"42\nexit 3\n":
            return f"the program gives {r}"
        # as `cc`: an object two times is there one time, and the object of a single source stays if there are others
        r = guest(["bin/kb11cc", "-Bbin/", "-o", "again", "one.c", "two.o", "two.o"], where)
        r = result(guest(["./again"], where)) if r.returncode == 0 else r.stdout + r.stderr
        if r != b"42\nexit 3\n" or not (where / "one.o").exists():
            return f"two times the same object: {r}"
        # in the place of `cc`, the linker optimizes the complete program, but not for a debugger
        shutil.copy(where / "bin/kb11cc", where / "bin/cc")
        for line, second in {
            "cc -O": True,
            "cc": True,
            "cc -g -O": True,
            "cc -g": False,
            "cc -O0": False,
            "cc -O -nlto": False,
            "kb11cc -O": False,
            "kb11cc -lto": True,
        }.items():
            name, *options_ = line.split()
            r = guest([f"bin/{name}", "-Bbin/", *options_, "-c", "one.c"], where)
            if r.returncode or (b"klto" in (where / "one.o").read_bytes()) != second:
                return f"{line}: {r}"

    return one, [0]


def main():
    class Options:
        first, count = 1, 60

    names = sys.argv[1:]
    if names[:1] == ["--seeds"]:
        Options.first, Options.count = map(int, names[1].split(","))
        names = names[2:]
    failed = 0
    OUT.mkdir(parents=True, exist_ok=True)
    for name, (function, needs_guest) in Part.parts.items():
        if names and name not in names:
            continue
        if needs_guest and not (EXEC and ROOT):
            print(f"{name}: SKIPPED, KB11_EXEC and KB11_ROOT are not set")
            continue
        one, items = function(Options)
        with ThreadPoolExecutor(int(os.environ.get("THREADS", 0)) or os.cpu_count()) as pool:
            errors = [(i, e) for i, e in zip(items, pool.map(one, items)) if e]
        print(f"{name}: {len(items) - len(errors)} good, {len(errors)} bad", flush=True)
        for i, e in errors[:5]:
            print(f"    {i.name if isinstance(i, Path) else i}: {e}")
        failed += len(errors)
    sys.exit(failed != 0)


if __name__ == "__main__":
    main()
