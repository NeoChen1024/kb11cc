"""Random programs for the assembler. `as` of 2.11BSD gives the expected object. Usage: random_s.py SEED STATEMENTS"""

import random

DOUBLE = "mov cmp bit bic bis movb cmpb bitb bicb bisb add sub".split()
SINGLE = """clr com inc dec neg adc sbc tst ror rol asr asl clrb comb incb decb negb adcb sbcb tstb rorb rolb asrb aslb jmp swab mfpi mtpi
sxt mtps mfpd mtpd mfps stst csm tstset wrtlck ldfps stfps clrf tstf absf negf""".split()
BRANCH = "br bne beq bge blt bgt ble bpl bmi bhi blos bvc bvs bcc bcs bhis bec blo bes".split()
JUMP = "jbr jne jeq jge jlt jgt jle jpl jmi jhi jlos jvc jvs jcc jcs jhis jec jlo jes".split()
PLAIN = "nop clc clv clz cln ccc sec sev sez sen scc halt wait rti bpt iot reset rtt mfpt cfcc setf seti setd setl".split()
FLOP = "movif movof mulf modf addf subf cmpf divf movie".split()
REGISTERS = ["r0", "r1", "r2", "r3", "r4", "r5", "sp", "pc"]


class Program:
    def __init__(self, seed, errors=0.0):
        self.r, self.errors, self.lines, self.names = random.Random(seed), errors, [], []
        self.segment, self.own, self.constants = "text", {"text": [], "data": [], "bss": []}, []
        self.outside = [f"_ext{n}" for n in range(4)]
        self.count = 0

    def number(self):
        r = self.r
        n = r.choice([r.randrange(8), r.randrange(256), r.randrange(65536), 0o177777, 0o100000])
        return r.choice([f"{n:o}", f"{n}.", f"[-{n & 0x7FFF:o}]", f"0{n:o}", "'a", "'\\n", '"ab', f"{r.choice([8, 9, 18, 99])}"])

    def constant(self, depth=1, byte=False):
        """An absolute expression. `as` cannot have the distance of two labels in a .byte if only one of them is before it."""
        r = self.r
        if depth == 0 or r.random() < 0.6:
            return r.choice(self.constants) if self.constants and r.random() < 0.3 else self.number()
        a, b = self.constant(depth - 1, byte), self.constant(depth - 1, byte)
        k = r.random()
        if k < 0.15:
            return f"[{a}]"
        if k < 0.3:
            return f"{a}{r.choice([chr(92) + '/', '%'])}[{r.randrange(2, 99)}.]"
        if k < 0.4 and self.own[self.segment] and not byte:
            two = r.choices(self.own[self.segment], k=2)
            return f"[{two[0]}-{two[1]}]"
        if k < 0.5:
            return f"{a}{chr(92)}{r.choice('<>')}{r.randrange(16):o}"
        return f"{a}{r.choice(['+', '-', '*', '&', '|', '^', '!', chr(92) + '%', ' '])}{b}"

    def address(self):
        r = self.r
        places = [n for names in self.own.values() for n in names] + self.outside + ["."]
        text = r.choice(places)
        if r.random() < 0.4:
            text += r.choice("+-") + r.choice(["2", "4.", "[10+2]", "1"])
        elif r.random() < 0.1:
            text = "2+" + text
        return text

    def value(self):
        return self.address() if self.r.random() < 0.6 else self.constant()

    def register(self):
        return self.r.choice(REGISTERS if self.r.random() < 0.95 else ["r0+3", "[r1+1]"])

    def operand(self):
        r, g = self.r, self.r.choice(REGISTERS)
        if r.random() < self.errors:
            return r.choice(["(r9)", "**r0", "(r0", "$", "", "_text(8)", "r0+9"])
        k = r.randrange(12)
        star = "*" if r.random() < 0.3 else ""
        if k < 3:
            return star + g
        if k == 3:
            return f"{star}({g})+"
        if k == 4:
            return f"{star}-({g})"
        if k == 5:
            return f"{star}({g})"
        if k == 6:
            return f"{star}{self.constant()}({g})"
        if k == 7:
            return f"{star}{self.address()}({g})"
        if k < 10:
            return f"${self.value()}"
        return star + self.value()

    def label(self):
        r = self.r
        if r.random() < 0.4:
            return f"{r.randrange(10)}:"
        self.count += 1
        name = r.choice(["_v", "L", "a.", "~x", "Name_that_is_long_"]) + str(self.count)
        if name[0] != "~":
            self.own[self.segment].append(name)
        return name + ":"

    def target(self, near):
        """A place in this segment. `near`: only one that a branch reaches."""
        r = self.r
        if near or r.random() < 0.4:
            return f".{r.choice('+-')}{2 * r.randrange(1, 60):o}"
        if r.random() < 0.5 and self.own[self.segment]:
            return r.choice(self.own[self.segment])
        return f"{r.randrange(10)}f"

    def instruction(self):
        r, k = self.r, self.r.random()
        if k < 0.35:
            return f"{r.choice(DOUBLE)}\t{self.operand()},{self.operand()}"
        if k < 0.5:
            return f"{r.choice(SINGLE)}\t{self.operand()}"
        if k < 0.57:
            return f"{r.choice(BRANCH)}\t{self.target(True)}"
        if k < 0.75:
            return f"{r.choice(JUMP)}\t{self.target(False)}"
        if k < 0.8:
            return r.choice(PLAIN)
        if k < 0.84:
            return f"{r.choice(FLOP)}\t{self.operand()},r{r.randrange(4)}"
        if k < 0.86:
            return f"{r.choice(['movfi', 'movfo', 'movei'])}\tfr{r.randrange(4)},{self.operand()}"
        if k < 0.88:
            return f"movf\t{r.choice([f'r{r.randrange(4)},{self.operand()}', f'{self.operand()},r{r.randrange(4)}'])}"
        if k < 0.92:
            return f"{r.choice(['mul', 'div', 'ash', 'ashc'])}\t{self.operand()},{r.choice(REGISTERS)}"
        if k < 0.95:
            return f"{r.choice(['jsr', 'xor'])}\t{self.register()},{self.operand()}"
        if k < 0.97:
            return f"sob\t{r.choice(REGISTERS)},.-{2 * r.randrange(30):o}"
        return r.choice(["rts\tpc", "rts r5", f"sys\t{r.randrange(256):o}", f"spl {r.randrange(8)}", f"mark\t{r.randrange(64):o}"])

    def data(self):
        r, k = self.r, self.r.random()
        if k < 0.35:
            return r.choice(["", "\t"]) + "; ".join(self.value() for _ in range(r.randrange(1, 4)))
        if k < 0.6:
            return ".byte " + ",".join(self.constant(byte=True) for _ in range(r.randrange(1, 5))) + "\n.even"
        if k < 0.8:
            text = "".join(
                r.choice(["a", "Z", " ", "\\n", "\\0", "\\\\", "\\>", "/", "%", ";", "\\q"]) for _ in range(r.randrange(12))
            )
            return f"<{text}>\n.even"
        return f".=.+{r.choice([2, 4, 10, 100, 1000])}"

    def statement(self):
        r, k = self.r, self.r.random()
        text = ""
        if r.random() < 0.2:
            text = self.label() + r.choice(["", "\t", "\n"])
        if r.random() < self.errors:
            return text + r.choice(
                [
                    "mov r0",
                    "br 100",
                    "undefined+1",
                    "mov r0,r1,r2",
                    "4:=3",
                    "}",
                    "Lbad: Lbad:",
                    ".if 0",
                    "bne _ext0",
                    ".byte 1;clr r0",
                ]
            )
        if k < 0.03:
            self.segment = r.choice(["text", "text", "data", "bss"])
            return f"{text}\n.{self.segment}"
        if k < 0.06:
            name = f"c{len(self.constants)}"
            line = f"{name} = {self.constant()}"
            self.constants.append(name)
            return text + "\n" + line
        if k < 0.08:
            names = [n for s in self.own.values() for n in s] + self.outside
            return f"{text}\n.globl\t{', '.join(r.sample(names, min(len(names), r.randrange(1, 4))))}"
        if k < 0.10 and self.segment != "bss":
            return (
                f"{text}\n.if {r.choice(['0', '1', '[1-1]'])}\n{r.choice(['mov r0,r1', '.if 1; clr r2', '<text>; .even'])}\n"
                + ".endif"
            )
        if k < 0.12:
            return f"{text}\n.comm\t_com{r.randrange(3)},{r.randrange(1, 99)}."
        if self.segment == "bss":
            return f"{text}\t.=.+{2 * r.randrange(40)}."
        if self.segment == "text" and r.random() < 0.9:
            text += r.choice(["", "\t"]) + self.instruction()
        else:
            text += self.data()
        return text + (r.choice(["\t/ a comment; mov", " / <", "/"]) if r.random() < 0.1 and "\n" not in text else "")

    def text(self, statements):
        for _ in range(statements):
            self.lines += self.statement().split("\n")
        # the nested .if of a statement, and the labels that a jump needs
        self.lines += [".text"] + [f"{d}:" for d in range(10)]
        text, open_ = [], 0
        for line in self.lines:
            open_ += line.count(".if") - line.count(".endif")
            if line == ".endif":
                while open_ > 0:
                    text.append(".endif")
                    open_ -= 1
            text.append(line)
        return "\n".join(text) + "\n"


def program(seed, statements, errors=0.0):
    return Program(seed, errors).text(statements)


if __name__ == "__main__":
    import sys

    print(program(int(sys.argv[1]), int(sys.argv[2]), float(sys.argv[3]) if len(sys.argv) > 3 else 0.0), end="")
