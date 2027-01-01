"""Random C programs for a test of the compiler.

Each step of an expression has a cast to a type with a size, so a computer with an `int` of 16 bits and one with 32 bits give
the same results. The programs have no undefined behaviour with -fwrapv, and no result depends on the order in which a
compiler does two parts of an expression. Numbers of the type double stay whole and below 2**50, so each format of floating
point gives the same ones.
"""

import random

BITS = {"U8": 8, "S8": 8, "U16": 16, "S16": 16, "U32": 32, "S32": 32}
NUMBERS = [0, 1, 2, 3, 7, 10, 100, 127, 128, 255, 256, 1000, 32767]
COMPARE = "< <= > >= == !=".split()
HEAD = """#ifdef pdp11
typedef unsigned U16; typedef int S16; typedef unsigned long U32; typedef long S32;
#else
typedef unsigned short U16; typedef short S16; typedef unsigned U32; typedef int S32;
#endif
typedef unsigned char U8; typedef signed char S8;
extern int printf(const char *, ...);
struct st { S8 c; U16 w; S32 l; unsigned f3:3, f7:7, f9:9; U8 b[3]; double d; struct { S16 h; U32 u; } in; };
S32 in[] = {0, 1, -1, 5, 127, 128, -128, 255, 256, 0x1234, 32767, 32768L, -32768L, 65535L, 65536L, 0x12345678L, -0x12345678L,
    0x7fffffffL};
#define N (sizeof in / sizeof in[0])
U8 g8[16]; U16 g16[16]; U32 g32[16]; struct st gs[4], *gp = &gs[1];
U8 r8[40], *p8 = r8 + 5; U16 r16[40], *p16 = r16 + 5; U32 r32[40], *p32 = r32 + 5;
"""
# Pointers into the arrays r8, r16 and r32: of the complete file, `static`, and local. walk() keeps them inside.
POINTERS = {"p8": 8, "p16": 16, "p32": 32, "k8": 8, "k16": 16, "l8": 8, "l16": 16, "l32": 32}
# A `=` of the first type can have the value of any expression.
PLACES = [
    "g8[(i + 3) & 15]",
    "g16[(i + 5) & 15]",
    "g32[(i + 7) & 15]",
    "gs[i & 3].c",
    "gs[i & 3].w",
    "gs[i & 3].l",
    "gp->in.h",
    "gp->in.u",
    "gp[i & 1].b[i % 3]",
    "gs[i & 3].in.u",
]
FIELDS = ["gs[i & 3].f3", "gp->f7", "gp[1].f9"]


class Function:
    def __init__(self, r, number, types):
        self.r, self.number, self.names, self.loops = r, number, list("abcxyzs"), 0
        self.types = types  # the types of the arguments of each function so far
        self.small = []  # the names and the types of functions without an effect that an expression can call

    def expression(self, depth):
        r = self.r
        t = r.choice(list(BITS))
        if depth <= 0 or r.random() < 0.15:
            return f"({t}){r.choice(self.names) if r.random() < 0.75 else r.choice(NUMBERS)}"

        def part(kind=t):
            return f"({kind})({self.expression(depth - 1)})"

        a, k = part(), r.random()
        # A shift to the left of a negative number is not defined.
        shift = "<<" if t[0] == "U" and r.random() < 0.5 else ">>"
        if k < 0.46:
            return f"({t})({a} {r.choice('+-*&|^+-')} {part()})"
        if k < 0.56:
            return f"({t})({a} {shift} {r.randrange(BITS[t])})"
        if k < 0.64:
            return f"({t})({a} {shift} ({part('U16')} & {BITS[t] - 1}))"
        if k < 0.71:
            u = "U" + t[1:]
            return f"({u})(({u}){a} {r.choice('/%')} ({u})({part(u)} | 1))"
        if k < 0.75:
            return f"({t})({a} {r.choice('/%')} ({t}){r.choice([3, 5, 7, 10, 13, 100])})"
        if k < 0.79:
            return f"({t}){r.choice('-~!')}{a}"
        if k < 0.83:
            return f"({t})(S32)((double){part('S16')} {r.choice('+-*')} (double){part('S16')})"
        if k < 0.88 and self.small:
            name, types = r.choice(self.small)
            return f"({t})(S32){name}({', '.join(f'({u}){part()}' if u in BITS else f'({u}){part("S16")}' for u in types)})"
        compare = self.condition(depth - 1)
        return f"({t})({compare} ? {part()} : {part()})" if k < 0.93 else f"({t})({compare})"

    def condition(self, depth):
        r, t = self.r, self.r.choice(list(BITS))
        k = r.random()
        if depth > 0 and k < 0.3:
            return f"({self.condition(depth - 1)} {r.choice(['&&', '||'])} {self.condition(depth - 1)})"
        if k < 0.36:
            return f"!{self.condition(depth - 1)}"
        if k < 0.42:
            return f"((double)(S16)({self.expression(depth - 1)}) {r.choice(COMPARE)} (double)(S16)({self.expression(depth - 1)}))"
        if k < 0.5:
            return f"({r.choice(self.names)})"
        return f"(({t})({self.expression(depth - 1)}) {r.choice(COMPARE)} ({t})({self.expression(depth - 1)}))"

    def statement(self, depth):
        r, k = self.r, self.r.random()
        places = ["x", "y", "z", "s", *(PLACES if "i" in self.names else [])]
        if depth > 0:
            if k < 0.12:
                other = f" else {{ {self.statements(depth - 1, 2)} }}" if r.random() < 0.5 else ""
                return f"if ({self.condition(2)}) {{ {self.statements(depth - 1, 2)} }}{other}"
            if k < 0.20 and self.loops < 2:
                return self.loop(depth)
            if k < 0.27:
                return self.switch(depth)
        if k < 0.33:
            return (
                f"{r.choice(places)}{r.choice(['++', '--'])};"
                if r.random() < 0.5
                else f"{r.choice(['++', '--'])}{r.choice(places)};"
            )
        if k < 0.38:
            # the variable of the step is not in the rest of the statement
            step = r.choice(["x++", "--x", "x--", "++x"])
            old, self.names = self.names, [n for n in self.names if n != "x"]
            text = f"{r.choice(['y', 'z', 's'])} = (S32)({step}) + (S32){self.expression(1)};"
            self.names = old
            return text
        if k < 0.42 and self.number:
            f = r.randrange(self.number)
            call = f"f{f}" if r.random() < 0.7 else f"((U32 (*)({', '.join(self.types[f])}))table[{f}])"
            return f"if (calls++ < 40) s ^= {call}({self.expression(1)}, {self.expression(1)}, {self.expression(1)});"
        if k < 0.46 and "i" in self.names:
            return f"{r.choice(FIELDS)} {r.choice(['=', '+=', '^=', '|='])} {self.expression(1)};"
        if k < 0.49 and "i" in self.names:
            return r.choice(
                [
                    "gs[i & 3] = gs[(i + 1) & 3];",
                    "gs[2] = change(gs[i & 3], (S16)y);",
                    "*gp = gs[3];",
                    "s += change(gs[i & 3], (S16)x).l;",
                    "gs[i & 3].d = (double)y; z ^= (S32)gs[i & 3].d;",
                ]
            )
        if k < 0.52:
            return f"k0 += {self.expression(1)}; y ^= k0;"
        if k < 0.55:
            return f"{r.choice(['x', 'g8[2]', 'g16[3]', 's'])} {r.choice(['<<=', '>>='])} {r.randrange(8)};"
        if k < 0.58:
            return f"{r.choice(['g16[4]', 's', 'g8[1]'])} {r.choice(['/=', '%='])} {r.choice([3, 7, 10, 200])};"
        if k < 0.61:
            return f"{{ U16 *q = g16; S32 t = 0; while (q < g16 + {r.randrange(1, 17)}) t += *q++; z += t; }}"
        if k < 0.64:
            return f'{{ static char m[] = "{r.choice(["abc", "a longer text", "x"])}"; char *q = m; while (*q) s = s * 3 + *q++; }}'
        if k < 0.67:
            return f"{{ S16 v[4] = {{ {r.randrange(99)}, (S16)({self.expression(1)}) }}; z += (S32)v[0] + v[1] - v[{r.randrange(4)}]; }}"
        if k < 0.77:
            return self.walk()
        if k < 0.79:
            return self.last()
        if k < 0.84:
            return self.edge()
        return f"{r.choice(places)} {r.choice(['=', '+=', '^=', '-=', '&=', '|=', '*='])} {self.expression(3)};"

    def walk(self):
        """A pointer moves by up to two elements, near an access through it."""
        r = self.r
        q = r.choice(list(POINTERS))
        bits = POINTERS[q]
        n, v = r.choice(NUMBERS[:8]), r.choice(["x", "y", "z", "s"])
        text = r.choice(
            [
                f"s += *{q}++;",
                f"s ^= *--{q};",
                f"*{q}++ = (U{bits})({self.expression(1)});",
                f"if (*{q} && *++{q} == {n}) s++;",
                f"if (*{q} != {n} || *--{q} > 3) {v} = {n};",
                f"{v} = *{q}; {q}++;",
                f"z = -(S32)*{q}; {q} += 2;",
                f"*{q} += {n}; {q}--;",
                f"{q}++; {v} ^= {q}[-1]; {q}[1] = {q}[0];",
                f"*{q} = ++{q}[1]; {q} += {r.choice([1, -1])};",
                f"{v} = {q}[1]; {q}++; s += *{q};",
                f"{q}[2] = (S32)({q} - r{bits}); {q} -= 2;",
                f"while (*{q}) {{ s++; {q}++; if ({q} >= r{bits} + 30) break; }}",
            ]
        )
        return text + f" if ({q} >= r{bits} + 30) {q} = r{bits} + 4; if ({q} < r{bits} + 4) {q} += {r.randrange(9, 20)};"

    def last(self):
        """A variable without a value before a loop that runs one time or more."""
        r = self.r
        t = r.choice(["U16", "S16", "S32"])
        test = r.choice(["calls < 1000", f"({self.expression(1)} | 1)", "p8 != 0"])
        return (
            f"{{ {t} l; S16 n = (U16)({self.expression(1)}) & 15; while (n >= 0 && {test}) {{ l = n; n -= {r.randrange(1, 9)}; "
            f"{r.choice(['', 's += n;', 'if (n == 3) continue;', 'x ^= l;'])} }} {r.choice('xyzs')} += l; }}"
        )

    def edge(self):
        """Values at the limits of a byte: the same expression two times, constants on some ways to a test, and counters."""
        r = self.r
        t, u, v, w = r.choice(["U16", "S16"]), r.choice(["U8", "S8"]), r.choice("xyzs"), r.choice("xyzs")
        n, m = r.choice([0, 1, 100, 126, 127, 128, 129, 200, 254, 255, 256, 257, 300]), r.choice([1, 0x7F, 0x80, 0xFF, 0x100, 0xFF00, 0xFFF])
        e, k = f"({t})({self.expression(1)}) >> {r.randrange(1, 12)}", r.randrange(6)
        if k == 0:
            return f"{{ {t} d = {e}, e = {e}; {v} ^= d & {m}; {w} += e; }}"
        if k == 1:
            other = r.choice([f"else d = {r.choice([0, 3, 128, 255, 256])};", "", f"else if ({self.condition(0)}) d = {n + 1};"])
            return (
                f"{{ S16 d = {r.choice(['7', self.expression(1)])}; if ({self.condition(1)}) d = {n}; {other} "
                f"if (({u})d {r.choice(COMPARE)} {r.choice([0, 1, 44, 100, 127, 200])}) {v} += {r.randrange(1, 9)}; else {w}--; }}"
            )
        test = r.choice([f"{n}", f"(S16)({e})"])
        body = f"if (++n > 400) break; if (d & {m}) {v}++; {r.choice(['', f'{w} += d;', f'{w} ^= d << 3;'])}"
        if k == 2:
            return f"{{ {u} d = {r.choice([0, 1, 126, 127])}; U16 n = 0; do {{ {body} }} while (++d < {test}); {v} += d; }}"
        if k == 3:
            return f"{{ {u} d; U16 n = 0; for (d = {r.choice([0, 1, 126])}; d < {test}; d++) {{ {body} }} {w} ^= d; }}"
        if k == 4:
            return f"{{ {t} d, n = 0; for (d = 0; d < {test}; d++) {{ {body} }} {w} ^= d & {m}; {v} += d; }}"
        return (
            f"{{ S16 n = {r.randrange(1, 5)}; {r.choice(['S32', 'U32', 'S16'])} d; goto two; one: {v} += d; {w} ^= d >> 3; if (--n <= 0) goto three; "
            f"two: d = {self.expression(1)}; goto one; three: ; }}"
        ) if not self.labels() else f"{v} ^= {n};"

    def labels(self):
        """The labels of edge() can be there only one time in a function."""
        old, self.used = getattr(self, "used", False), True
        return old

    def statements(self, depth, most):
        return " ".join(self.statement(depth) for _ in range(self.r.randrange(1, most + 1)))

    def loop(self, depth):
        r = self.r
        self.loops += 1
        v, n, k = "ij"[self.loops - 1], r.randrange(1, 12), r.randrange(3)
        old, self.names = self.names, self.names + [v] + (
            [
                "g8[i & 15]",
                "g16[i & 15]",
                "g32[i & 15]",
                "gs[i & 3].l",
                "gp->w",
                "gp->f7",
                "gs[i & 3].f3",
                "gs[i & 3].c",
                "gp->in.u",
            ]
            if v == "i"
            else []
        )
        body = self.statements(depth - 1, 3)
        if r.random() < 0.3:
            body += f" if ({self.condition(1)}) {r.choice(['break', 'continue'])};"
        self.names, self.loops = old, self.loops - 1
        if k == 0:
            return f"for ({v} = 0; {v} < {n}; {v}++) {{ {body} }}"
        if k == 1:
            return f"{v} = {n}; while ({v}-- > 0) {{ {body} }}"
        return f"{v} = 0; do {{ {body} }} while (++{v} < {n});"

    def switch(self, depth):
        r = self.r
        dense = r.random() < 0.6
        numbers = r.sample(range(8), r.randrange(1, 7)) if dense else r.sample([-5, 0, 3, 100, 300, 5000, -32768], 4)
        text = f"switch ({'(S16)(' + self.expression(1) + ') & 7' if dense else '(S16)(' + self.expression(1) + ')'}) {{ "
        for n in numbers:
            text += f"case {n}: {self.statements(0, 2)} {'break;' if r.random() < 0.7 else ''} "
        if r.random() < 0.6:
            text += f"default: {self.statements(0, 1)} "
        return text + "}"

    def text(self):
        types = [self.r.choice(list(BITS)) for _ in "abc"]
        old = self.r.random() < 0.2
        if old:  # a definition in the old style; its arguments have the types after the conversions
            types = [self.r.choice(["U16", "S16", "S32", "U32"]) for _ in "abc"]
            head = f"U32 f{self.number}(a, b, c) {' '.join(f'{t} {v};' for t, v in zip(types, 'abc'))}"
        else:
            head = f"U32 f{self.number}({', '.join(f'{t} {v}' for t, v in zip(types, 'abc'))})"
        self.types.append(types)
        lines = [
            head,
            "{",
            "    U16 i = 0, j = 0; U32 s = 0; U8 x = a; S16 y = b; S32 z = c; static U32 k0; ",
            "    U8 *l8 = r8 + 7; U16 *l16 = r16 + 6; U32 *l32 = r32 + 9; static U8 *k8 = r8 + 8; static U16 *k16 = r16 + 9;",
        ]
        lines += [f"    {self.statement(2)}" for _ in range(self.r.randrange(3, 9))]
        lines += ["    return s ^ (U32)x ^ (U32)y * 3 ^ (U32)z ^ i ^ j;", "}", ""]
        proto = f"U32 f{self.number}({', '.join(types)});\n"
        return proto, "\n".join(lines)


def small_functions(r):
    """Functions that a compiler can put in the place of their calls. Later ones call the ones before them."""
    text, made = "", []
    for n in range(r.randrange(2, 6)):
        kind = r.choice([*BITS, *BITS, "double"])
        types = [r.choice([*BITS, *BITS, "float", "double"]) for _ in range(r.randrange(0, 4))]
        f = Function(r, 0, [])
        f.small = made[-2:]
        whole = [v for v, t in zip("abc", types) if t in BITS] or ["7"]
        f.names = whole
        body = f"{kind} v = ({kind}){'(S16)' if kind == 'double' else ''}({f.expression(2)}); "
        if r.random() < 0.5:
            body += f"if ({f.condition(1)}) return ({kind}){'(S16)' if kind == 'double' else ''}({f.expression(1)}); "
        if whole != ["7"] and r.random() < 0.4:
            t = types["abc".index(whole[0])]
            body += f"{whole[0]} = ({t})({f.expression(1)}); v {r.choice(['+=', '-='])} ({kind}){'(S16)' if kind == 'double' else ''}{whole[0]}; "
        for v, t in zip("abc", types):
            if t not in BITS:
                body += (
                    f"if ({v} {r.choice(COMPARE)} (double){r.randrange(-300, 300)}) v {r.choice(['+=', '-='])} ({kind})(S32){v}; "
                )
        names = "abc"[: len(types)]
        text += f"static {kind} s{n}({', '.join(f'{t} {v}' for t, v in zip(types, names)) or 'void'}) {{ {body}return v; }}\n"
        made.append((f"s{n}", types))
    return text, made


CALLED = """double kept;
double up(double a, double b) { double r = a + 5.0; kept = b - 70000.0; return r; }
double down(double a, double b) { double r = a - 5.0; kept = b + 70000.0; return r; }
double deep(double a, double b)
{
    double c = a + 1.0, d = b + 2.0, e = a + b, f = a - b, g = b - 3.0, h = a - 4.0, t; S16 n;
    for (n = 0; n < 3; n++) { t = c; c = d; d = e; e = f; f = g; g = h; h = t; }
    kept = (c + e) - (d + f); return a + (g - h);
}
double (*turn[])(double, double) = { up, down, deep };
"""


def doubles(r, number):
    """A function with doubles: constants that the optimizer knows, conditions behind an operation, and calls between them. At most
    7 statements change a value, so each result has less than 53 bits."""
    left = [7]

    def value():
        return r.choice("abxyz")

    def compare():
        return f"{r.choice(COMPARE)} {r.choice(['0.0', '0.0', '0.0', value(), '3.0'])}"

    def statement(depth):
        v, k = value(), r.random()
        if depth and k < 0.35:
            other = f" else {{ {statement(depth - 1)} }}" if r.random() < 0.5 else ""
            return f"if ({v} {compare()}) {{ h += {r.randrange(1, 99)}; {statement(depth - 1)} }}{other}"
        if k < 0.45 or left[0] == 0:
            return r.choice([f"h = h * 3 + ({v} {compare()});", f"kept = {v};"])
        left[0] -= 1
        if k < 0.6:
            return f"{v} = turn[{r.choice(['n', '!n'])}]({value()}, {value()}); if ({v} {compare()}) h ^= {r.randrange(1, 99)};"
        if k < 0.7:
            return f"if (({v} = {value()} {r.choice('+-')} {value()}) {compare()}) h += {r.randrange(1, 99)};"
        if k < 0.8:
            return f"{v} = {r.choice(['-', '0.0 - ', '0.0 + '])}{value()};"
        constant = r.choice(
            [
                "/ 2.0",
                "/ -4.0",
                "/ 8.0",
                "/ 1.0",
                "/ -1.0",
                "* 2.0",
                "* -2.0",
                "* 0.5",
                "* 3.0",
                "* 1.0",
                "* -1.0",
                "* 0.0",
                "+ 0.0",
                "- 1.0",
            ]
        )
        return f"{v} = {value()} {constant};"

    body = "\n    ".join(statement(2) for _ in range(r.randrange(4, 12)))
    return f"""U32 d{number}(double a, double b, S16 n)
{{
    double x = a, y = b + 1.0, z = a - b; U32 h = 0;
    {body}
    return ((((h * 31 + (S32)a) * 31 + (S32)b) * 31 + (S32)x) * 31 + (S32)y) * 31 + (S32)z + (S32)kept;
}}
"""


def crowd(r, number):
    """A function with more doubles than registers, and copies of them, in a loop with calls or without. Each result has less than
    53 bits."""
    names = "pqrstuvwx"[: r.randrange(5, 10)]
    calls = r.random() < 0.5

    def statement():
        v, w, x, k = *(r.choice(names) for _ in range(3)), r.random()
        if k < 0.15:
            return f"{v} = {w};"
        if k < 0.4:
            return f"swap = {v}; {v} = {w}; {w} = {x}; {x} = swap;"
        if k < 0.75:
            return f"{v} = {w} {r.choice('+-')} {x};"
        if k < 0.85:
            return f"if ({v} {r.choice(COMPARE)} {r.choice([w, '0.0'])}) {x} = {v};"
        if calls:
            return f"{v} = turn[{r.choice(['n', '!n', '2', '2'])}]({w}, {x});"
        return f"{v} = -{w};"

    start = ", ".join(f"{v} = {r.choice('ab')} {r.choice('+-')} {k}.0" for k, v in enumerate(names))
    first, last = (" ".join(statement() for _ in range(r.randrange(2, 5))) for _ in range(2))
    total = " ".join(f"h = h * 31 + (S32){v};" for v in names)
    return f"""U32 w{number}(double a, double b, S16 n)
{{
    double {start}, swap; S16 i; U32 h = 0;
    for (i = 0; i < 4; i++) {{ {first} if (i == n) {{ {last} }} }}
    {total} return h;
}}
"""


CARRIED = """S16 cw, ct[8]; S32 cl; U8 cb; double cd, ce[5]; struct { S16 a; S32 b; double c; } cr, co, *cq = &cr; S16 *cp = &cw; double *cz = &ce[2];
S16 same(S16 v) { cd += 1.0; ct[1]++; cr.a ^= v; cl += v; ce[1] -= 1.0; return v; }
S16 (*cf)(S16) = same;
"""


def carried(r, number):
    """A function with loops that read and write places of the memory: with other names for them, more than one way out, no turn at
    all, and calls. The doubles are whole numbers below 2**40."""
    doubles_ = [f"ce[{k}]" for k in range(5)] + ["cd", "cq->c", "cr.c"]
    words = ["cw", "ct[1]", "ct[2]", "cr.a", "cq->a", "cl", "cr.b", "cq->b"]
    names = r.sample(words, 3), r.sample(doubles_, r.choice([2, 4, 6]))
    often = r.random() < 0.5  # only what does not prevent a variable

    label = [0]

    def value():
        return r.choice(["i", "ct[i & 7]", "k", str(r.randrange(-9, 99)), *names[0]])

    def statement(depth):
        k = r.random()
        w, d = r.choice(names[0]), r.choice(names[1])
        if k < 0.3:
            return f"{w} {r.choice(['+=', '-=', '^=', '='])} {value()};"
        if k < 0.6:
            e, f = r.choice(names[1]), r.choice(names[1])
            return f"{d} = {e} {r.choice('+-')} {f} {r.choice('+-')} {r.choice(['3.0', '(double)(S16)i', '(double)(S16)k'])};"
        if k < 0.65:
            return f"{d} += {r.choice(['1.0', '(double)(S16)i', r.choice(names[1])])};"
        if k < 0.7:
            return f"if ({r.choice(['i == k', 'i & 1', f'{w} > 20', f'{d} < 0.0'])}) {statement(0)}"
        if k < 0.75:
            return f"if ({r.choice([f'{w} > {r.randrange(200)}', 'i == k', f'{d} > 90.0'])}) break;"
        if k < 0.78:
            return f"if ({r.choice(['i == k', f'{w} & 1'])}) continue;"
        if k < 0.8 and depth:
            # the last case and the default leave the loop, or only one of them
            cases = " ".join(f"case {c}: {statement(0)} break;" for c in range(r.randrange(3, 8)))
            last = r.choice([f"case 8: goto out{label[0]};", f"case 8: {statement(0)}", ""])
            return f"switch ({value()} & 15) {{ {cases} {last} default: {r.choice([f'goto out{label[0]};', statement(0)])} }}"
        if k < 0.83 and depth:
            return f"for (j = 0; j < (k & 3); j++) {{ {statement(0)} {statement(0)} }}"
        if often:
            return f"{w} += {value()};"
        return r.choice(
            [
                "*cp = i;",
                "cw = same(cw);",
                "cw = cf(cw);",
                "co = cr; cb += co.b;",
                "ct[i & 7] = i;",
                "*cz += 1.0;",
                "ce[i & 3] += 1.0;",
                "cb += i;",
                "*cq = cr;",
                "cl += *cp;",
            ]
        )

    body, text = [], ""
    for _ in range(r.randrange(1, 4)):
        v = r.choice(["i", "i", "i", "cw"])
        head = (
            r.choice([f"for ({v} = 0; {v} < n; {v}++)", f"for ({v} = n; {v} > 0; {v}--)"])
            if v == "i"
            else "for (i = 0, cw = 0; cw < n && i < 20; cw++, i++)"
        )
        text += f"    {head} {{ {' '.join(statement(1) for _ in range(r.randrange(1, 6)))} }}\n"
        text += f"    out{label[0]}: h = h * 31 + i;\n"
        label[0] += 1
        # no number becomes too large
        text += "".join(f"    if ({d} > 1e5 || {d} < -1e5) {d} = 1.0;\n" for d in names[1])
    total = " ".join(f"h = h * 31 + (S32){w};" for w in [*words, *doubles_, "cb", "ct[0]", "ct[5]"])
    return f"U32 c{number}(S16 n, S16 k)\n{{\n    S16 i, j; U32 h = 0;\n{text}    {total}\n    return h;\n}}\n"


def program(seed, functions):
    """It prints one line for each function, with a hash of its results."""
    r = random.Random(seed)
    types, made = [], []
    small, names = small_functions(r)
    for n in range(functions):
        f = Function(r, n, types)
        f.small = names
        made.append(f.text())
    text = HEAD + small + "int calls;\nstruct st change(struct st v, S16 k) { v.w += k; v.l -= v.w; v.b[1] ^= k; return v; }\n"
    text += "".join(p for p, _ in made) + "extern U32 (*table[])();\n" + "".join(t for _, t in made)
    text += f"U32 (*table[])() = {{ {', '.join(f'(U32 (*)())f{n}' for n in range(functions))} }};\n"
    text += "int main()\n{\n    U16 i, j; U32 h;\n"
    for n in range(functions):
        text += "    for (h = 0, i = 0; i < N; i++) for (j = 0; j < N; j += 3) {\n        calls = 0;\n"
        text += f"        h = h * 31 + f{n}(in[i], in[j], in[(i + j) % N]);\n    }}\n"
        text += f'    printf("f{n} %lx\\n", (unsigned long)h);\n'
    text += "    for (h = 0, i = 0; i < 16; i++) h = h * 31 + g8[i] + g16[i] * 7L + g32[i];\n"
    text += "    for (i = 0; i < 40; i++) h = h * 31 + r8[i] + r16[i] * 7L + r32[i];\n    h += (p8 - r8) + (p16 - r16) * 41L + (p32 - r32);\n"
    text += "    for (i = 0; i < 4; i++) h = h * 31 + gs[i].c + gs[i].w + gs[i].l + gs[i].f3 + gs[i].f7 + gs[i].f9 + gs[i].b[1] + gs[i].in.u;\n"
    return text + '    printf("g %lx\\n", (unsigned long)h);\n    return 0;\n}\n'


def places(seed):
    """A second program: functions with doubles, and loops with places of the memory."""
    r = random.Random(f"places {seed}")
    text = HEAD + CALLED + "".join(doubles(r, n) for n in range(3)) + "".join(crowd(r, n) for n in range(4)) + CARRIED + "".join(carried(r, n) for n in range(4))
    text += "int main()\n{\n    U16 i, j; U32 h;\n"
    for n in range(3):
        text += "    for (h = 0, i = 0; i < N; i++) for (j = 0; j < N; j += 3)\n"
        text += f"        h = h * 31 + d{n}((double)(S16)in[i], (double)(S16)in[j], (S16)(i & 1));\n"
        text += f'    printf("d{n} %lx\\n", (unsigned long)h);\n'
    for n in range(4):
        text += "    for (h = 0, i = 0; i < N; i++) for (j = 0; j < N; j += 5)\n"
        text += f"        h = h * 31 + w{n}((double)(S16)in[i], (double)(S16)in[j], (S16)(i & 1));\n"
        text += f'    printf("w{n} %lx\\n", (unsigned long)h);\n'
    for n in range(4):
        text += "    cw = cl = cb = cr.a = cr.b = 0; cd = cr.c = 0.0; for (i = 0; i < 8; i++) ct[i] = i * 7 - 9;\n    for (i = 0; i < 5; i++) ce[i] = i;\n"
        text += f"    for (h = 0, i = 0; i < 24; i++) h = h * 31 + c{n}((S16)(i % 9), (S16)(i % 7));\n"
        text += f'    printf("c{n} %lx\\n", (unsigned long)h);\n'
    return text + "    return 0;\n}\n"


if __name__ == "__main__":
    import sys

    print(program(int(sys.argv[1]), int(sys.argv[2])))
