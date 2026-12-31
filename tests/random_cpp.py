"""Random macros for the preprocessor. Some of the programs are wrong: the caller asks another preprocessor for this."""

import random

# No point and no `2.5`: kcpp writes no blank between a number and a point (docs/preprocessor.md), and GCC 16.2.1 writes none
# between a name and a number with a point, so its output has another token then.
OPERATORS = "+ - * & < > = / ! | % ; [ ]".split()
NUMBERS = ["1", "0x1f", "7L", "a1", "b_", "xy", "q"]
STRINGS = ['"s t"', '"a\\"b"', "'c'", "'\\n'", '"m1"']
CONDITIONS = [
    "defined m1 && 1",
    "(1+2*3)>>1 == 3",
    "-1 > 0u",
    "!defined(zz) || 1/0",
    "0 ? 1/0 : 2",
    "'a' == 97",
    "5%3-2",
    "~0 == -1",
    "1<<4 & 0x10",
    "3 > 2 > 1",
]


class Program:
    def __init__(self, seed):
        self.r = r = random.Random(seed)
        self.names = [f"m{i}" for i in range(r.randint(2, 6))]
        # None, or the number of the parameters and if there are variable ones
        self.kinds = {n: None if r.random() < 0.35 else (r.choice([0, 1, 1, 2, 2, 3]), r.random() < 0.25) for n in self.names}
        lines = [self.define(n) for n in self.names]
        for _ in range(r.randint(1, 5)):
            t = self.text(3)
            if r.random() < 0.25:
                t = t.replace(",", ",\n" if r.random() < 0.7 else ",\n#ifdef m1\n a\n#else\n b\n#endif\n", 1)
            lines.append(t)
            if r.random() < 0.15:
                n = r.choice(self.names)
                lines += [f"#undef {n}", self.define(n)]
            if r.random() < 0.2:
                lines.append(f"#if {r.choice(CONDITIONS)}\nyes\n#else\nno\n#endif")
        self.source = "\n".join(lines) + "\n"

    def call(self, deep, parameters):
        r, name = self.r, self.r.choice(self.names)
        kind = self.kinds[name]
        if kind is None or r.random() < 0.12:
            return name
        arguments = []
        for _ in range(kind[0] + (r.randint(0, 2) if kind[1] else 0)):
            if r.random() < 0.8:
                arguments.append(self.text(deep - 1, parameters, False, r.randint(0, 3)).replace(",", " "))
            else:
                arguments.append("(" + self.text(deep - 1, parameters, False, 2).replace("(", "").replace(")", "") + ")")
        return name + r.choice(["", "", " ", "  "]) + "(" + ",".join(arguments) + ")"

    def text(self, deep, parameters=(), body=False, count=None):
        r, out, parameters = self.r, [], list(parameters)
        for _ in range(count or r.randint(0, 4)):
            k = r.random()
            if k < 0.25 and parameters:
                out.append(r.choice(parameters))
            elif k < 0.55 and deep > 0:
                out.append(self.call(deep, parameters))
            elif k < 0.65:
                out.append(r.choice(NUMBERS))
            elif k < 0.72:
                out.append(r.choice(STRINGS))
            elif k < 0.80 and body and parameters:
                out.append("#" + r.choice(parameters))
            elif k < 0.88 and body and parameters:
                out.append(r.choice([*parameters, "z", "m1", "1"]) + r.choice(["##", " ## "]) + r.choice([*parameters, "y", "2"]))
            else:
                out.append(r.choice(OPERATORS))
        return ("" if r.random() < 0.07 else " ").join(out)

    def define(self, name):
        r, kind = self.r, self.kinds[name]
        if kind is None:
            return f"#define {name} {self.text(2)}"
        parameters = [f"p{i}" for i in range(kind[0])]
        text = self.text(2, parameters + ["__VA_ARGS__"] * kind[1], True)
        if kind[1] and r.random() < 0.4:
            text += r.choice([" f(x, ##__VA_ARGS__)", " f(x __VA_OPT__(,) __VA_ARGS__)", " g(__VA_OPT__(a __VA_ARGS__ b))"])
        return f"#define {name}({', '.join(parameters + ['...'] * kind[1])}) {text}"
