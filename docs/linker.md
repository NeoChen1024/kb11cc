# The linker and the optimization of a complete program

2.11BSD has no dynamic libraries, so the linker sees the complete program. `kb11cc` compiles one file at a time, and it must
expect that each function can have an unknown caller. `kld` is a linker that removes this limit.

The steps 1 to 3 of "The order" are built. The others are the plan.

## What it can give

**[measured]** 2026-12-31, the programs of `/usr/src` from `kb11cc -O`, linked with `ld`. A program decoded the instructions
and followed the references from the start of each program (503 programs without overlays, 7.55 MB of text):

| Part | Amount |
|---|---|
| Functions that the program cannot reach | 8.1 % of the text. The median is 5 to 10 %, for small and for large programs |
| Data that the program cannot reach | 1.0 % of the data |
| Strings that are there two times or more | 4.3 % of the data |
| Functions with equal ends, in different functions | 0.9 % of the text |
| Functions with a frame of `csv` | 39005. For 74 % of them, all callers are known. 34 % have only one call |
| Instructions that remove the arguments after a call | 2.7 % of the text |

Most unreachable functions come from a library, because `ld` takes a complete file. For example, 88 programs have the
functions of `ndbm` that write, although they only read `/etc/passwd`.

**[measured]** 2026-12-31, on the RTL of the core: a loop that calls a small function with two arguments.

| Convention | Clocks for each call |
|---|---|
| The ABI of `cc`: arguments on the stack, `csv` and `cret` | 19 |
| `-priv`: arguments on the stack, no frame | 8 |
| Arguments in `r0` and `r1`, no frame | 5 |
| The function in the place of its call | 3 |

`-priv` works for the files of one program, but not for the libraries, and not for programs with overlays. With `kld`, it
is not a decision of the user for a complete program. `kld` decides for each function.

## The linker as it is

`kld` has the options of `ld` of 2.11BSD, and with the same objects it writes the same program, byte for byte, with the same
messages. It reads each object two times. The first pass gives the sizes, so the second one writes each part of the program
directly to its place in the file. `ld` uses temporary files for this, and a table of symbols on the disk. `kld` keeps the
table in the memory: 1900 symbols with 17000 characters of names. The largest program of 2.11BSD has 996 symbols **[measured]**.

**[measured]** 2026-12-31, instructions on 2.11BSD, `kld` from `kb11cc -O -priv`:

| Program | `ld` | `kld` |
|---|---|---|
| One line with `printf` | 2.03 million | 1.22 million |
| `k2`, 12 objects | 7.66 million | 4.73 million |
| The kernel | 19.06 million | 10.78 million |

On another computer, `kld` finds the libraries in `KB11_ROOT`.

## The optimization of a program

### Objects with two forms

With the option `-lto`, an object has its usual contents and also the output of `k1`, behind the table of the strings. `ld`,
`ar`, `ranlib` and `nm` do not read this part, so an old Makefile and the old linker still work. `kld` uses it, and `kld -r`
keeps it.

The output of `k1` ([`ir.md`](ir.md)) has 0.77 to 0.78 times the bytes of the object **[measured]** (`libc`, and `kb11cc` itself).

### The steps of a link

If one of the objects in the command has the second form, `kld` optimizes the program. An object of a library is not sufficient,
so a program without `-lto` has a usual link.

1. `klto` reads the second forms, and the symbols of the objects that have only the usual one. It finds what the program reaches
   from its start and from these objects. A library gives its files with the rules of `ld`.
2. `klto` writes the reached functions and objects into units, a called function before its callers. A unit is as large as a file
   that the passes can compile. An overlay has its own units.
3. `k2`, `k4`, `k3` and `kas` compile each unit.
4. `kld` links the units in the place of the objects, together with the usual objects.

A static name that two files have gets a number in the units. If the program is too large for the tables of `klto` (1450 names,
180 files), `kld` makes the usual link.

An overlay has only 8 KiB. So in a program with overlays, all units have less text and not the highest speed, as with `-size`. If
another program is too large, `kld` links it a second time in this way.

If a pass fails, for example because `/tmp` is full, `kld` gives a warning and makes the usual link. Each temporary file goes
away as soon as it is not necessary: the link of `k4` needs 254 KB for them at most **[measured]** (2026-12-31).

`printf` writes floating point only if the program needs the symbol `fltused`. `klto` gives a program these functions if it has
floating point and reaches `printf`.

### The convention of a private function

A function is private if `klto` knows all its calls: nothing takes its address, all callers have the second form, no other
overlay calls it, and it has no lines for the assembler.

- The first two words of the arguments are in `r0` and `r1`. The others are on the stack. This needs calls that all give the same
  number of words, and a function that uses its arguments only as words and bytes.
- The function has no frame of `csv`. It keeps the registers of `r2` to `r4` that it uses.

A function that takes its arguments from the stack also has no frame if `klto` knows all of the program that can use it. These
functions keep the frame of `csv`:

- A function that an object without the second form uses.
- A function of an overlay that another overlay or the base calls. The calls go through `ovhndlr`, which makes this frame.
- A function of the base that an overlay calls, if the function can call another overlay. `cret` maps an overlay again only if it
  returns to one, so the function of the base must do this for its caller.
- A function that calls `setjmp`, or that has a line for the assembler.

`longjmp` works over functions without a frame. A debugger that follows only the chain of `r5` does not see such a function. That
of NeoPDP calculates the depth of the stack from the code. The kernel keeps the ABI at first.

**[measured]** 2026-12-31, on the RTL model of the core, for the programs of [`design.md`](design.md) with the same libraries.
The speed is against `cc -O`:

| | `-O` | `-O -priv` | `-O -lto` |
|---|---|---|---|
| Speed, geometric mean of 14 programs | 1.22 | 1.28 | 1.29 |
| Text of the four passes of `kb11cc`, bytes | 176832 | 180544 | 171136 |

### Not built

- `r5` as one more register for variables.
- A caller that knows which registers a private function changes, and keeps values in the others. All instructions that save and
  restore registers are 4 % to 9 % of those of the passes of `kb11cc` **[measured]**, so the gain is less than this.
- Each string one time in the program.

### Overlays

A Makefile now says which file is in which overlay. `kld` can divide the functions itself, because it knows the calls and
their number: few calls between overlays, and 8 KiB for each one.

**[measured]** 2026-12-31: this can give little speed.

- `csh`, the program with overlays that the workloads of NeoPDP use most, changes its overlay 43307 times in 57.2 million
  instructions of its workload. `ex` does this 2153 times in 61.4 million.
- In the kernel, `ovhndlr`, `cret`, `csv` and the thunks together have 4.7 % of all clocks, as the mean of the 19 workloads. This
  part is the upper limit, because `csv` and `cret` also do the work of functions that change no overlay.

## The order

| Step | Contents | End |
|---|---|---|
| 1 | Built: `kld` with all functions of `ld`: the formats 0407, 0410, 0411, 0430 and 0431, `-r`, libraries, overlays. It runs on both computers | Each program and object of 2.11BSD is the same as from `ld`, byte for byte |
| 2 | Built: `-lto`, no code for functions that the program does not reach. `libc` and `libm` with the second form | The programs give the same output. `csh`, `ex` and the other programs with overlays fit |
| 3 | Built: private functions | The programs of [`design.md`](design.md) are faster than with `-priv` |
| 4 | Overlays that `kld` divides itself, also for the kernel | Fewer calls of `ovhndlr` |

`kb11cc` takes the place of `cc` in the system next, because all programs fit now.

These are not worth the work:

- **Equal ends of different functions.** They are 0.9 % of the text.
- **The front end together with the preprocessor in one program.** They have 43 KB and 30 KB of text, and a program has 64 KiB.
- **Functions of other units in the place of their calls.** Copies of the small functions of other units, for `k2`, change the
  instructions of the four passes of `kb11cc` by -3 % to +1 %, and the text is 4 % larger **[measured]** (2026-12-31). With
  higher limits for `k2`, two of them have up to 42 % more instructions: a large function has too few registers and is divided
  into pieces.
- **A function with only one call in the place of this call.** 15 % to 38 % of the functions of 11 programs have only one
  call. But these calls need at most 0.2 % of the clocks of the passes, without those of functions that are too large for it
  **[measured]**.

## Open question

- If `-lto` is the default.
