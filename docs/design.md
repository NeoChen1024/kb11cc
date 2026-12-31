# The design

## Goals

1. **Programs that calculate, and new programs.** The compiler is a second compiler next to the `cc` of 2.11BSD.
2. **The complete system.** Then it compiles all programs and the kernel of 2.11BSD.
3. **A modern compiler that compiles itself on a PDP-11**, with 64 KiB for the instructions and 64 KiB for the data of each
   program.

The speed on the core of NeoKB11 comes before the size of the code and before the time of a compilation. On 2.11BSD, the
passes need 1.4 to 1.9 times the instructions of `cc -O` for three files of the compiler **[measured]** (2026-12-31, passes that
`kb11cc -O -priv` compiled).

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
   code generator (`k3`). Each one works on one function at a time. The files are binary, and a tool
   prints them as text ([`ir.md`](ir.md)).
3. **The tools around the compiler are own ones:** the preprocessor `kcpp` ([`preprocessor.md`](preprocessor.md)), the
   assembler `kas` ([`assembler.md`](assembler.md)) and the linker `kld` ([`linker.md`](linker.md)). With the same input,
   `kas` writes the same object as `as`, and `kld` the same program as `ld`.
4. **The ABI is that of `cc`** ("The ABI"), so that objects, libraries, overlays and debuggers work together.
5. **The option `-priv` gives a part of the ABI up** ("Functions without a frame").
6. **The language is C89,** with definitions in the old style, and from C99: comments with `//`, declarations between
   statements and in `for`, `inline` and `restrict`. `long double` is `double`. `-trad` is the C of before C89 that the
   programs of 2.11BSD need. The few files that need more get a change.
7. **No constant depends on the computer.** The compiler calculates all numbers with 16 and 32 bits, and floating constants
   with its own functions.
8. **The limits of the tables are the same on both computers,** so the output is the same too. `k2` divides a function that is
   too large ("Large functions"). If that is not possible, `k3` takes the function as it is, with simple code. `-big` makes
   the tables larger, but not on a PDP-11.
9. **The names of the options have three or four letters,** as is usual on this system.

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
| Bit fields | From the least significant bit on, in words, always unsigned. A field does not cross a word, and one of the type `char` does not cross a byte. A `char` behind the fields can have the second byte of their word |

Two parts of the system need this frame:

- `longjmp` goes through the frames with `r5` and gets `r2` to `r4` from them.
- A call of a function in another overlay goes to its address + 4, behind the `jsr r5,csv`.

## Functions without a frame

`csv` and `cret` have 14 % of the clocks of the user mode with `cc` **[measured]** (2026-12-31, five programs). With
`-priv`, a function has no frame of `csv`. It keeps only the registers of `r2` to `r4` that it uses, and its variables have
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

## The kernel

The kernel of 2.11BSD has no `volatile`, but `cc` does each access to the memory as it is written. With `-vol`, `kb11cc` does
this too, apart from the variables in the frame. Three things need it:

- A loop can wait for a device register, or for a variable that an interrupt changes.
- A write to a page register changes the memory behind an address, so a load before it and a load after it are different.
- A device register can have an effect when the program reads it.

An instruction can still do the load, the operation and the store of a volatile object at once (`bis $100,(r4)`). Volatile
accesses keep their order.

The Makefiles of the kernel change the text of the compiler with `sed` and `ed`. So a call is `jsr pc,_name`, and the size in
`.comm` is an octal number without a point.

Each function has a second label, `~~name`, as with `cc`. A function in an overlay has its address only in this label, and
debuggers use it.

## Large functions

The tables of `k2` and `k4` have room for about 500 instructions of a function. 5 % of the functions in the programs of 2.11BSD
are larger, but these have a third of all instructions **[measured]** (2026-12-31, 246 of 4682 functions).

- `k1` marks the places between two statements. `k2` divides the function at the marks with the fewest statements around them.
  A piece has 120 to 360 instructions.
- `k2` and `k4` work on one piece at a time, as on a function. All pieces are in one function of the assembler, with one frame.
- A variable that more than one piece uses is in the frame. The two variables with the most uses are in `r4` and `r3`, if the
  program does not use their addresses and the function does not call `setjmp`.
- A jump into another piece goes to one of its entries. There, the registers for the variables have their values.
- If a pass has no room for a piece, `kb11cc` runs `k2` again without the registers for the variables, and then without
  pieces.

## The size of the code

The programs with overlays have little room, so the code must not be much larger than that of `cc`. `k3` puts equal ends of
blocks together: if two places have the same lines before a jump to the same place, one of them jumps to the other one. In a
loop, this needs more equal bytes, because it costs a jump.

A loop gets a second copy of its test before the loop only if the test is small.

## Parts

| File | Contents |
|---|---|
| `src/kb11cc.c` | The command |
| `src/kcpp.h`, `kcpp.c`, `kmac.c` | The preprocessor: the files with the lines that start with `#`, and the text with the macros |
| `src/k1.h`, `lex.c`, `type.c`, `expr.c`, `decl.c`, `stmt.c`, `gen.c` | The front end. It makes a tree for each statement, and writes its lines at once |
| `src/dfloat.c` | Numbers in the D format for the front end |
| `src/irfile.h`, `irin.h`, `irout.c`, `irin.c`, `irtext.c` | The files between the passes: the writer, the reader, and the tool that prints them |
| `src/out.c`, `xout.c` | The output: a small buffer for `k2` and `k4`, which have no room for stdio, and the files of `k1` and `klto` |
| `src/ir.h`, `read.h`, `ir.c`, `read.c`, `flow.c`, `mem.c` | For `k2` and `k4`: the tables of a function, its instructions from the items, the flow graph with dominators and loops. `read2.c` and `read4.c` have the rest of the reader for each one |
| `src/k2.h`, `read2.c`, `change.c`, `calls.c`, `piece.c`, `ssa.c`, `simple.c`, `opt.c`, `loop.c`, `inline.c`, `write.c` | The optimizer. `calls.c` puts small functions in the place of their calls, `piece.c` divides large ones. Each value has one definition (SSA) between `ssa.c` and `write.c` |
| `src/k4.h`, `read4.c`, `fold.c`, `sel.c`, `ra.c`, `emit.c` | The code generator: operands in the memory, the instructions, the registers, and the text |
| `src/k3.c`, `tails.c` | The simple code generator. Each value has a place in the frame. It is the reference for the others. `tails.c` puts equal ends of blocks from `k4` together |
| `src/kas.c` | The assembler. It also makes the table of the lines for `-g` ([`debug.md`](debug.md)) |
| `src/kld.h`, `kld.c`, `ldfile.c`, `ldout.c` | The linker: the options with the first pass and the addresses, the files that it reads, and the second pass with the output |
| `klto.c`, `ldlto.c` | The optimization of a program: `klto` selects the functions and writes the units, and `ldlto.c` of `kld` compiles them |
| `tests/run.py` | All tests. `tests/c/` has the programs, `random_c.py` makes random ones, `random_cpp.py` random macros, and `random_s.py` random files for the assembler |

The tests compare the output of random programs with that of the host compiler for each level. The compiler also compiles
itself: the passes from `cc` on 2.11BSD, those from `kb11cc`, and those of the other computer must give the same output.

The test with the complete system is in NeoPDP (`make system-pdp11`). It builds all programs of 2.11BSD with `cc` and with
`kb11cc`, and compares what they do. Then the shell, `make`, the compiler, the assembler and the linker from `kb11cc` build
the system again with `cc`, and each file must be the same as before.

## Stages

The four stages are complete, apart from the "Known limits".

| Stage | Contents | End |
|---|---|---|
| 1 | A correct compiler without optimization | Random programs give the results of other compilers. CoreMark, Dhrystone, Whetstone and `mnist` run. The build on 2.11BSD gives the same output |
| 2 | The optimizer | CoreMark is not slower than with GCC 16 `-O2`. The nine programs above are faster than with `cc` |
| 3 | The programs of 2.11BSD | They give the same output as those of `cc`, and all of them fit into the memory |
| 4 | The compiler compiles itself on a PDP-11, and the kernel | Three generations are the same. The new kernel builds the complete system |

**[measured]** 2026-12-31, on the RTL model of the core, clocks of the user mode, against `cc -O`. The libraries are those of
2.11BSD for all compilers. The compiler has the tables of a PDP-11.

| Program | GCC 16 `-O2` | `-O` | `-O -priv` |
|---|---|---|---|
| CoreMark | 3.89 | 4.10 | 4.14 |
| `mnist` | 1.86 | 1.45 | 1.53 |
| `col` | 1.62 | 1.28 | 1.39 |
| `diffh` | 1.26 | 1.14 | 1.17 |
| `deroff` | 1.21 | 1.12 | 1.12 |
| `sort` | 1.08 | 1.02 | 1.05 |
| `grep` | 1.07 | 1.05 | 1.06 |
| `tr` | 1.06 | 1.17 | 1.17 |
| `expand` | 1.03 | 0.93 | 1.06 |
| `compress` | 1.02 | 1.14 | 1.18 |
| `wc` | 0.94 | 1.08 | 1.10 |
| `od` | 0.92 | 1.11 | 1.17 |
| `diff` | | 1.08 | 1.11 |
| The first pass of `cc` | | 1.02 | 1.22 |

The geometric mean is 1.22, and 1.28 with `-priv`. `expand` is slower than with `cc -O`, but not with `-priv`.

**[measured]** 2026-12-31, the sum of all programs of `/usr/src`: `kb11cc -O` gives 1.006 times the text of `cc -O`, and 1.03
times the data.

**Not planned:** an order of the instructions for two units, because the core finds it itself.

The work after this is the optimization of complete programs ([`linker.md`](linker.md)).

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
7. Characters: `while (*p++ = *q++)` is `movb (r1)+,(r0)+` and a jump, and a comparison with a character in the memory is `cmpb`.

`p + 1 - 1` is not `p` if `p` is the variable of a loop and the subtraction is behind the loop, as in
`while (*p++) ; return p - 1;`. Else the loop needs two registers for the two values.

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
- The place of the code changes its speed: the same loop of `grep` had 1.47 and 1.32 instructions for each clock in two links
  **[measured]** (2026-12-31, `neokb11-exec --detail`). So the clocks of one program are no evidence for a small change.
  Look at the instructions, and at the mean of some programs.

## To find out

- **The room in each overlay of the kernel:** this decides if the code can be larger than that of `cc`.

## Distances of pointers

The distance of two pointers can be more than 32767 bytes, for example in an array of 40 KB. The number of objects between them
still has 16 bits. So the first step of `p - q` is `sub` and `ror`, which uses the carry as the 17th bit. The `cc` of 2.11BSD does
the same.

## Known limits

These programs use the memory of a PDP-11 nearly completely, and a small difference between two compilers is sufficient:

- `csh`, `ex`, `jove`, `uucico`, `warp` and the first pass of `f77` have overlays with no free room. With `kb11cc -O`, `ld` says
  that they are too large. With `-lto` ([`linker.md`](linker.md)), they fit.
- The second pass of `cc` has its instructions and its data in the same 64 KiB. With `kb11cc`, its text is some bytes longer
  than five pages of 8 KiB. It then has less room for the expressions of a function, and one program of 2.11BSD is too large
  for it.

In a program with overlays from `kb11cc -O` without `-lto`, a `static` function of the base has no frame of `csv`. If an overlay
calls it through a pointer, and it calls another overlay, the return goes to the wrong overlay. `-lto`
has no such limit.
