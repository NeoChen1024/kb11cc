# The design

## Goals

1. **Programs that calculate, and new programs.** The compiler is a second compiler next to the `cc` of 2.11BSD.
2. **The complete system.** Then it compiles all programs and the kernel of 2.11BSD.
3. **A modern compiler that compiles itself on a PDP-11**, with 64 KiB for the instructions and 64 KiB for the data of each
   program.

The speed on the core of NeoKB11 comes before the size of the code and before the time of a compilation.

**[measured]** 2026-12-31, on the RTL model of that core, clocks of the user mode. GCC 16 `-O2` gives CoreMark 4.1 times the
speed of `cc -O`. For nine programs of 2.11BSD (`compress`, `grep`, `wc`, `tr`, `expand`, `od`, `diffh`, `deroff`, `col`), it
gives 0.92 to 1.62 times, and 1.11 times as the geometric mean. The back end of GCC for the PDP-11 is not good: the main loop
of `wc`, written by hand, has 1.31 times the speed of `cc -O`, and that of GCC 0.94 times. So the goals 1 and 2 need
different optimizations, and each one needs a measurement on real programs.

## Decisions

1. **The source is C89 that the `cc` of 2.11BSD can compile.** So the compiler runs on 2.11BSD from the first stage on. Both
   builds must give the same output for each file, and a pass that needs too much memory is found at once. This `cc` has no
   initializers for automatic arrays and structures, no suffix for floating constants, and 32 characters for a name.
2. **Three passes with files between them:** the front end (`k1`), the optimizer (`k2`), and the code generator (`k3`). Each
   one works on one function at a time. The files are text ([`ir.md`](ir.md)), so a test can read and write them.
3. **`cpp`, `as` and `ld` are those of the system.**
4. **The ABI is that of `cc`** ("The ABI"), so that objects, libraries, overlays and debuggers work together.
5. **An option gives the ABI up inside of a program** ("The private ABI").
6. **The language is C89,** with definitions in the old style, and from C99: comments with `//`, declarations between
   statements and in `for`, and `inline`. `long double` is `double`.
7. **No constant depends on the computer.** The compiler calculates all numbers with 16 and 32 bits, and floating constants
   with its own functions.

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

## The private ABI

This part is a proposal. It comes with the optimizer.

With an option, a program that is not a library can use faster calls between its own functions: arguments in registers, no
frame, and only the registers that a function needs. The rules keep it safe:

- Each function that another file can see has two names. The normal name keeps the ABI: a short part gets the arguments from
  the stack and goes to the function. A second name has the private calls. A pointer to a function always has the normal name.
- So a library can call such a function, for example `qsort`, and files without the option can call it too.
- A private call to a function that was compiled without the option has no second name. That is an error of `ld`, and not a
  wrong program. Functions that a header of the system declares always have normal calls.
- A function that calls `setjmp` keeps its variables in the memory, because `longjmp` does not find the registers of
  functions without a frame.
- A function in an overlay keeps the frame, because the calls between overlays need it.

A `static` function whose address is not used can have private calls also without the option.

## Parts

| File | Contents |
|---|---|
| `src/kb11cc.c` | The command. On another computer it runs `as` and `ld` with `KB11_EXEC` |
| `src/k1.h`, `lex.c`, `type.c`, `expr.c`, `decl.c`, `stmt.c`, `gen.c` | The front end. It makes a tree for each statement, and writes its lines at once |
| `src/dfloat.c` | Numbers in the D format for the front end |
| `src/k3.c` | The simple code generator. Each value has a place in the frame. It stays as the reference for the optimizer |
| `tests/run.py` | All tests. `tests/c/` has the programs, `random_c.py` makes random ones |

## Stages

Stage 1 is complete.

| Stage | Contents | End |
|---|---|---|
| 1 | A correct compiler without optimization | Random programs give the results of other compilers. CoreMark, Dhrystone, Whetstone and `mnist` run. The build on 2.11BSD gives the same output |
| 2 | The optimizer | CoreMark is not slower than with GCC 16 `-O2` (234 iterations in a second at 100 MHz). The nine programs above are faster |
| 3 | The programs of 2.11BSD | They give the same output as those of `cc`, and all of them fit into the memory |
| 4 | The compiler compiles itself, and the kernel | Three generations are the same. The new kernel builds the complete system |

After stage 2, measurements decide how much work stage 3 gets.

**Not planned at first:** optimization of more than one file at a time, because `inline` functions of one file can be
sufficient; and an order of the instructions for two units, because the core finds it itself.

## Optimizations

Proposed for stage 2, in this order. A measurement on the core decides about each one.

1. Variables in registers, with a graph of their conflicts. A variable stays in the memory around a rare call.
2. Addressing modes: `(r)+`, `-(r)`, `x(r)`, `@x(r)` and operations on the memory.
3. Common expressions, constants, copies, and code without a use.
4. Small functions of the same file go into their callers.
5. Loops: constant expressions move out, and products of the counter become sums. Global variables and members of structures
   stay in registers.
6. Arithmetic with `long`: a carry instead of a second operation, and 16 bits where they are sufficient.

`csv` and `cret` have 14 % of the clocks of the user mode, but the same frame without a call gives only 0 % to 3 %
**[measured]** (2026-12-31, five programs). The core does other instructions at the same time.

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
- **The C of 2.11BSD:** which programs use what C89 does not permit, for example a member of another structure. This decides
  what stage 3 needs.
- **The largest function** of the system: it gives the memory that each pass needs.
- **The room in each program with overlays, and in each overlay of the kernel:** this decides if the code can be larger than
  that of `cc`.
