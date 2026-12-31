# The linker and the optimization of a complete program

2.11BSD has no dynamic libraries, so the linker sees the complete program. `kb11cc` compiles one file at a time, and it must
expect that each function can have an unknown caller. `kld` is a linker that removes this limit.

The first step ("The order") is built: `kld` has the functions of `ld`. The others are the plan.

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

## The design of the optimization

### Objects with two forms

With the option `-lto`, an object has its usual contents and also the output of `k1`, behind the table of the strings. `ld`,
`ar`, `ranlib` and `nm` do not read this part, so an old Makefile and the old linker still work. `kld` uses it.

The output of `k1` has 1.9 to 2.0 times the bytes of the object as text **[measured]** (`libc`, and `kb11cc` itself). In a
binary form it would have about 0.9 times **[estimate]** (a count of the words). The first version uses the text.

### The steps of a link

1. **Symbols.** `kld` reads the symbols of the objects and the libraries, with the rules of `ld`.
2. **Summary.** For each function with a second form, `kld` reads what it calls, how often, which addresses it takes, its
   arguments and its size. This is small. The bodies stay in the files.
3. **Decisions.** From the start of the program, `kld` marks what the program reaches. It gives each marked function its
   convention, and it selects the functions that go to the place of their calls.
4. **Code.** `k2`, `k4` and `k3` compile the marked functions, one at a time, from the called functions to their callers. So
   the compiler knows which registers a called function changes. A function that is not marked gets no code.
5. **Layout.** `kld` puts the parts together, as `ld`.

The steps are different programs with files between them, as the passes of the compiler. Only the steps 1 to 3 need tables of the
complete program. No program has more than 417 functions **[measured]**, and `ld` has room for 2000 symbols.

### The convention of a private function

A function is private if `kld` knows all its callers: nobody takes its address, and all its callers have the second form.

- The first two words of the arguments are in `r0` and `r1`. The others are on the stack.
- There is no `csv`. `r5` is one more register for variables.
- The caller knows which of `r0`, `r1` and `ac0` to `ac5` the function changes. It keeps values in the others.

All other functions keep the ABI of `cc`. In a program with overlays, only a function that another overlay calls needs `csv`.

`longjmp` of 2.11BSD goes through the frames of `csv`, and `bt` of a debugger too. So a program with private functions needs
another pair of `setjmp` and `longjmp` that keeps the registers. The kernel has its own pair, which already does this.

A debugger does not see a private function in `bt`. The kernel keeps the ABI at first.

### Overlays

A Makefile now says which file is in which overlay. `kld` can divide the functions itself, because it knows the calls and
their number: few calls between overlays, and 8 KiB for each one. The six programs that are too large with `kb11cc`
([`design.md`](design.md), "Known limits") need this or the removal of functions.

## The order

| Step | Contents | End |
|---|---|---|
| 1 | Built: `kld` with all functions of `ld`: the formats 0407, 0410, 0411, 0430 and 0431, `-r`, libraries, overlays. It runs on both computers | Each program and object of 2.11BSD is the same as from `ld`, byte for byte |
| 2 | `-lto`: no code for functions that the program does not reach, and each string one time. `libc` and `libm` with the second form | The programs give the same output. `csh`, `ex` and the other four fit |
| 3 | Private functions, with `r5` as a register | The 19 workloads and the programs of [`design.md`](design.md) are faster than with `-priv` |
| 4 | Functions of other files in the place of their calls | As step 3 |
| 5 | Overlays that `kld` divides itself, also for the kernel | Fewer calls of `ovhndlr` |

`kb11cc` takes the place of `cc` in the system after step 2, because all programs fit then.

These are not worth the work now: equal ends of different functions (0.9 % of the text), and the front end together with the
preprocessor in one program (43 KB and 30 KB of text, and a program has 64 KiB).

## The preprocessor

**[measured]** 2026-12-31: `/lib/cpp` of 2.11BSD, patch level 500, is the one of the Portable C Compiler, with the C of 1999. It
gives the correct result for the example of the standard (6.10.3.5), and it has `#`, `##`, `__VA_ARGS__`, `_Pragma`, `//` and
`-t` for the old rules. It has three gaps:

- `, ##__VA_ARGS__` ends the program with a signal.
- An `#ifdef` between the arguments of a macro removes the lines behind it.
- It has no `__has_include`.

It needs 14 to 22 % of the clocks of `kb11cc`. Compiled with `kb11cc -O -priv`, it is 1.36 times as fast, with the same output.

`kb11cc` gets an own preprocessor, `kcpp`, without these gaps, with the old rules for `-trad`, and with less work for each
line.

## Open question

- If `-lto` is the default.
