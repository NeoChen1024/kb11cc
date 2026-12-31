# The design

## Goals

1. **Programs that calculate, and new programs.** The compiler is a second compiler next to the `cc` of 2.11BSD.
2. **The complete system.** Then it compiles all programs and the kernel of 2.11BSD.
3. **A modern compiler that compiles itself on a PDP-11**, with 64 KiB for the instructions and 64 KiB for the data of each
   program.

The speed on the core of NeoKB11 comes before the size of the code and before the time of a compilation. On 2.11BSD, the
passes need 1.4 to 1.9 times the instructions of `cc -O` for three files of the compiler **[measured]** (2026-12-31, passes that
`kb11cc -O -private` compiled).

**[measured]** 2026-12-31, on the RTL model of that core, clocks of the user mode. GCC 16 `-O2` gives CoreMark 3.9 times the
speed of `cc -O`. For nine programs of 2.11BSD (`compress`, `grep`, `wc`, `tr`, `expand`, `od`, `diffh`, `deroff`, `col`), it
gives 0.92 to 1.62 times, and 1.11 times as the geometric mean. The back end of GCC for the PDP-11 is not good: the main loop
of `wc`, written by hand, has 1.31 times the speed of `cc -O`, and that of GCC 0.94 times. So the goals 1 and 2 need
different optimizations, and each one needs a measurement on real programs.

## Decisions

1. **The source is C89 that the `cc` of 2.11BSD can compile.** So the compiler runs on 2.11BSD from the first stage on. Both
   builds must give the same output for each file, and a pass that needs too much memory is found at once. This `cc` has no
   initializers for automatic arrays and structures, no suffix for floating constants, and 32 characters for a name.
2. **Passes with files between them:** the front end (`k1`), the optimizer (`k2`), the code generator (`k4`), and a simple
   code generator (`k3`). Each one works on one function at a time. The files are text ([`ir.md`](ir.md)), so a test can read
   and write them.
3. **`cpp`, `as` and `ld` are those of the system.**
4. **The ABI is that of `cc`** ("The ABI"), so that objects, libraries, overlays and debuggers work together.
5. **The option `-private` gives a part of the ABI up** ("Functions without a frame").
6. **The language is C89,** with definitions in the old style, and from C99: comments with `//`, declarations between
   statements and in `for`, and `inline`. `long double` is `double`.
7. **No constant depends on the computer.** The compiler calculates all numbers with 16 and 32 bits, and floating constants
   with its own functions.
8. **A function that is too large for the tables of a pass stays as it is.** `k3` takes functions of all sizes, with simple
   code. The limits are the same on both computers, so the output is the same too. `-big` makes the tables larger, but not on
   a PDP-11.

## The ABI

Read from the output of the `cc` of 2.11BSD, patch level 500, and from its `csv.s`, `setjmp.s` and `ld.c`.

| Part | Rule |
|---|---|
| Arguments | On the stack, the first one at the lowest address. The caller removes them. A `char` has a word, a `float` is a `double`, a structure is on the stack |
| Results | `r0`; `long` in `r0` (high) and `r1`; floating point in `ac0` as a `double`; a structure in a static area of the function, with its address in `r0` |
| Registers | A function keeps `r2` to `r5` and `sp`. It can change `r0`, `r1` and all of `ac0` to `ac5` |
| Frame | `jsr r5,csv` at the start, `jmp cret` at the end. `r5` points to the old `r5`; below it are the number of the overlay, `r4`, `r3`, `r2`, and then the variables |
| Modes of the FP11 | `double` and `int`. Code that needs `long` sets it and sets `int` again |
| `long` | The high word has the lower address |
| Structures | Alignment 2, except for characters. The size is even |
| Bit fields | From the least significant bit on, in words, always unsigned. A field does not cross a word |

Two parts of the system need this frame:

- `longjmp` goes through the frames with `r5` and gets `r2` to `r4` from them.
- A call of a function in another overlay goes to its address + 4, behind the `jsr r5,csv`.

## Functions without a frame

`csv` and `cret` have 14 % of the clocks of the user mode with `cc` **[measured]** (2026-12-31, five programs). With
`-private`, a function has no frame of `csv`. It keeps only the registers of `r2` to `r4` that it uses, and its variables have
a distance from `sp`. It does not change `r5`, so the chain of the frames has no hole. The arguments and the results are those
of the ABI.

- `longjmp` finds the frame of the function that called `setjmp`, but not the `r2` to `r4` of that function. A function that
  calls `setjmp` has a frame, and it keeps its variables in the memory. So `kb11cc` must compile each function that calls
  `setjmp`.
- A program with overlays cannot use the option: the call from another overlay needs the `jsr r5,csv`.
- A debugger that goes through the frames does not see these functions.

A `static` function that does not use `r2` to `r4` has no frame without the option too. Neither `longjmp` nor another overlay
can see a difference.

This is a proposal: calls between the functions of one program with arguments in registers. Each function that another file can
see would then have two names. The normal name keeps the ABI, so that a library can call it, for example `qsort`. A private
call to a function without the second name would be an error of `ld`, and not a wrong program.

## Parts

| File | Contents |
|---|---|
| `src/kb11cc.c` | The command. On another computer it runs `as` and `ld` with `KB11_EXEC` |
| `src/k1.h`, `lex.c`, `type.c`, `expr.c`, `decl.c`, `stmt.c`, `gen.c` | The front end. It makes a tree for each statement, and writes its lines at once |
| `src/dfloat.c` | Numbers in the D format for the front end |
| `src/ir.h`, `ir.c`, `read.c`, `flow.c`, `text.c` | For `k2` and `k4`: the tables of a function, the reader, the flow graph with dominators and loops. `read.c` puts small functions in the place of their calls |
| `src/k2.h`, `ssa.c`, `simple.c`, `opt.c`, `loop.c`, `inline.c`, `write.c` | The optimizer. Each value has one definition (SSA) between `ssa.c` and `write.c` |
| `src/k4.h`, `fold.c`, `sel.c`, `ra.c`, `emit.c` | The code generator: operands in the memory, the instructions, the registers, and the text |
| `src/k3.c` | The simple code generator. Each value has a place in the frame. It is the reference for the others |
| `tests/run.py` | All tests. `tests/c/` has the programs, `random_c.py` makes random ones |

The tests compare the output of random programs with that of the host compiler for each level. The compiler also compiles
itself: the passes from `cc` on 2.11BSD, those from `kb11cc`, and those of the other computer must give the same output.

## Stages

The stages 1 and 2 are complete.

| Stage | Contents | End |
|---|---|---|
| 1 | A correct compiler without optimization | Random programs give the results of other compilers. CoreMark, Dhrystone, Whetstone and `mnist` run. The build on 2.11BSD gives the same output |
| 2 | The optimizer | CoreMark is not slower than with GCC 16 `-O2`. The nine programs above are faster than with `cc` |
| 3 | The programs of 2.11BSD | They give the same output as those of `cc`, and all of them fit into the memory |
| 4 | The compiler compiles itself on a PDP-11, and the kernel | Three generations are the same. The new kernel builds the complete system |

**[measured]** 2026-12-31, on the RTL model of the core, clocks of the user mode, against `cc -O`. The libraries are those of
2.11BSD for all compilers.

| Program | GCC 16 `-O2` | `-O` | `-O -private` |
|---|---|---|---|
| CoreMark | 3.89 | 3.92 | 4.11 |
| `mnist` | 1.86 | 1.48 | 1.65 |
| `col` | 1.62 | 1.34 | 1.50 |
| `diffh` | 1.26 | 1.12 | 1.17 |
| `deroff` | 1.21 | 1.06 | 1.11 |
| `sort` | 1.08 | 1.02 | 1.06 |
| `grep` | 1.07 | 1.07 | 1.10 |
| `tr` | 1.06 | 1.17 | 1.17 |
| `expand` | 1.03 | 1.13 | 1.14 |
| `compress` | 1.02 | 1.14 | 1.14 |
| `wc` | 0.94 | 1.07 | 1.09 |
| `od` | 0.92 | 1.11 | 1.16 |
| `diff` | | 1.06 | 1.09 |
| The first pass of `cc` | | 1.08 | 1.17 |

These numbers are with `-big`. The geometric mean is 1.24, and 1.30 with `-private`. The measurements decide how much work stage
3 gets.

**Not planned at first:** optimization of more than one file at a time, because functions of one file can be sufficient; and
an order of the instructions for two units, because the core finds it itself.

## Optimizations

What the optimizer and the code generator do:

1. Variables and arguments in registers, with a graph of their conflicts. A value without a register is an operand in the
   memory.
2. Addressing modes: `(r)+`, `x(r)`, `@x(r)`, and operations on the memory.
3. Common expressions, constants, bits that are known, branches that are known, loads whose value is known, and code without a
   use.
4. Small functions of the same file go into their callers. The caller has a budget for those that are larger than their call.
5. Loops: constant expressions move out, products of the counter become sums, and a pointer does the last test.
6. Arithmetic with `long`: 16 bits where they are sufficient, and `mul` for a product of two words.

What is not there: global variables and members of structures stay in the memory in a loop. The compiler does not use the rule
of C89 that pointers to different types have different targets, because the C of 2.11BSD has no such rule.

## Rules for the code of this core

From [`core.md`](https://github.com/NeoChen1024/NeoPDP/blob/master/docs/pdp11/core.md) of NeoPDP. `kb11-mca` there gives the
clocks of a loop.

- An instruction with two operands in the memory needs two places in the window. One operand in a register is better.
- A load of a word directly behind a store of one of its bytes waits until the store is in the cache.
- `C` has its own renaming, so `ADC` and `SBC` behind an addition cost little.
- A change of the mode of the FP11 costs time. The code keeps one mode as long as possible.
- `rts pc` must belong to a `jsr pc`, or the prediction of the return is wrong.

## To find out

- **`unsigned char` in an expression:** C89 makes it an `int`. The `cc` of 2.11BSD makes it an `unsigned`, so `c << 8` as a
  `long` and a comparison with a negative number differ. The compiler follows C89. The old programs can need an option.
- **The C of 2.11BSD:** the front end takes 888 of the 984 files in `bin`, `ucb` and `usr.bin` **[measured]** (2026-12-31).
  Most of the others use a member of another structure, or need a header that their build makes. Stage 3 needs a decision: an
  option for the old C, or changes in these files.
- **Large functions:** with the tables for a PDP-11, 90 of the 4682 functions in these files are too large for `k2` or `k4`
  **[measured]** (2026-12-31).
- **The room in each program with overlays, and in each overlay of the kernel:** this decides if the code can be larger than
  that of `cc`.
