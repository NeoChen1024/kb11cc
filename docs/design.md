# Design

`kb11cc` is a self-hosting optimizing C toolchain for 2.11BSD on the PDP-11/70. It compiles itself, the 2.11BSD kernel,
and the entire 2.11BSD userland. It runs both on a modern host and natively on 2.11BSD, within 64 KiB of text and
64 KiB of data per pass.

Execution speed on the [NeoKB11](https://github.com/NeoChen1024/NeoPDP) out-of-order core takes priority over code size
and compile time. On 2.11BSD, the passes execute 1.4 to 1.9 times as many instructions as `cc -O` on three compiler
source files **[measured]** (2026-12-31, compiled with `kb11cc -O -priv`).

## Design decisions

1. **C89 source compilable by 2.11BSD `cc`.** The toolchain builds natively on 2.11BSD from the start. Host and native
   builds must produce byte-for-byte identical output, which immediately catches memory-limit regressions. 2.11BSD `cc`
   lacks initializers for automatic arrays and structures, floating-constant suffixes, and identifiers longer than 32
   characters.
2. **Multi-pass pipeline with binary IR files.** The compiler splits into a front end (`k1`), an SSA optimizer (`k2`),
   an optimizing code generator (`k4`), and a simple code generator (`k3`). Each pass processes one function at a time.
   Inter-pass files use a compact binary format that `build/irtext` prints as text ([`ir.md`](ir.md)).
3. **Self-contained toolchain.** The project includes its own preprocessor (`kcpp`, [`preprocessor.md`](preprocessor.md)),
   assembler (`kas`, [`assembler.md`](assembler.md)), and linker (`kld`, [`linker.md`](linker.md)). Given identical
   input, `kas` matches `/bin/as` and `kld` matches `/bin/ld` byte for byte, apart from the errors of those programs that
   [`assembler.md`](assembler.md) and [`linker.md`](linker.md) list.
4. **Compatibility with the `cc` ABI.** Standard compilation follows the 2.11BSD `cc` ABI ("The ABI") so object files,
   libraries, overlays, and debuggers interoperate.
5. **Opt-in frame omission (`-priv`).** `-priv` relaxes the `csv`/`cret` frame convention ("Frameless functions").
   Whole-program optimization (`-lto`) applies frame omission and register arguments per function automatically
   ([`linker.md`](linker.md)).
6. **C89 plus targeted C99 and legacy support.** The language is C89 with K&R definitions plus C99 `//` comments,
   mixed declarations, declarations in `for`, `inline`, `restrict`, `_Bool`, and designated initializers. `long double`
   is `double`, and `long long` is the 32-bit `long`, with a warning. `-trad` enables the pre-C89 extensions required by
   2.11BSD sources.
7. **Host-independent constant folding.** Constant evaluation uses explicit 16-bit and 32-bit integer arithmetic and
   software PDP-11 D-float routines (`dfloat.c`).
8. **Identical table limits on host and target.** Both builds use the same table sizes by default so their outputs
   match. `k2` splits oversized functions into pieces ("Large functions"); if a function still does not fit, `k3` emits
   simple code for it. `-big` enlarges the tables on the host only.
9. **Short option names.** Compiler-specific flags use three or four letters to match 2.11BSD conventions.

## The ABI

Derived from the output of 2.11BSD `cc` (patch level 500) and from `csv.s`, `setjmp.s`, and `ld.c`.

| Part | Rule |
|---|---|
| Arguments | Passed on the stack, first argument at the lowest address. Caller cleans up. `char` promotes to a word, `float` promotes to `double`, and structures pass by value on the stack |
| Results | `r0`; `long` in `r0` (high) and `r1` (low); floating point in `ac0` as `double`; structures in a static buffer of the function with its address returned in `r0` |
| Registers | Callee saves `r2` to `r5` and `sp`. Callee may clobber `r0`, `r1`, and `ac0` to `ac5` |
| Frame | `jsr r5,csv` at entry, `jmp cret` at exit. `r5` points to the saved `r5`; below it lie the overlay number, `r4`, `r3`, `r2`, and local variables |
| FP11 modes | Default is `double` and `int`. Code using 32-bit integer conversions switches to `long` and restores `int` |
| `long` layout | High word at the lower address |
| Structures | 2-byte alignment except for `char`; total size is always even |
| `_Bool` | One byte with the value 0 or 1, unsigned. Passed and returned as a word, like `char` |
| Bit fields | Packed from the least significant bit, always unsigned. A field does not cross a word boundary, and a `char` bit field does not cross a byte boundary. A `char` after bit fields may occupy the second byte of their word |

Two system mechanisms rely on the `csv` frame:

- `longjmp` walks the `r5` frame chain to restore `r2` to `r4`.
- Cross-overlay calls enter a function at `address + 4`, skipping `jsr r5,csv`.

## Frameless functions

`csv` and `cret` account for 14 % of user-mode clocks under `cc` **[measured]** (2026-12-31, five programs). With
`-priv`, a function omits the `csv` frame, saves only the registers among `r2` to `r4` that it modifies, and addresses
locals relative to `sp`. Because it leaves `r5` unchanged, the frame chain remains intact. Arguments and return values
still follow the standard ABI.

- A function that calls `setjmp` keeps a `csv` frame and leaves its variables in memory so `longjmp` restores `r2` to
  `r4`. Under `-priv`, `kb11cc` must compile every function that calls `setjmp`.
- Programs with overlays cannot use `-priv`, because cross-overlay thunks skip the first 4 bytes (`jsr r5,csv`).
- Debuggers that walk only the `r5` chain do not see frameless functions.

Even without `-priv`, a `static` function that does not modify `r2` to `r4` omits the `csv` frame, if the file only calls it
directly. `longjmp` cannot observe the difference. A function whose address the file takes keeps the frame: a pointer can
call it from an overlay, and if it then calls another overlay, only `cret` maps the overlay of the caller again. `k4` reads
its input one more time to find these addresses, if the file has such a function.
Whole-program register arguments and safe frameless calls for overlay programs are handled by `-lto`
([`linker.md`](linker.md)).

## Kernel support

The 2.11BSD kernel predates `volatile` and relies on `cc` performing every memory access as written. With `-vol`,
`kb11cc` treats all non-frame memory accesses as `volatile`:

- Polling loops wait on device registers or interrupt-updated variables.
- Writing MMU page registers changes the physical target of virtual addresses.
- Reading a device register can trigger hardware side effects.

Read-modify-write instructions (`bis $100,(r4)`) remain allowed on volatile objects, and volatile accesses preserve
program order.

Kernel Makefiles post-process assembly output with `sed` and `ed`. Direct calls therefore always use `jsr pc,_name`,
and `.comm` sizes use octal without a trailing decimal point.

Every function also defines a `~~name` label, matching `cc`. For functions in overlays, `~~name` marks the actual
overlay entry point for debuggers.

## Large functions

The tables in `k2` and `k4` hold about 500 instructions per function. In 2.11BSD programs, 5 % of functions exceed this
limit, accounting for one third of all instructions **[measured]** (2026-12-31, 246 of 4682 functions).

- `k1` marks statement boundaries (`n`). `k2` cuts oversized functions at marks with the fewest enclosing statements
  and loops, producing pieces of 120 to 360 instructions.
- `k2` and `k4` optimize and generate code for one piece at a time inside a single assembly function and shared frame.
- Variables live across pieces reside in the frame. The two most frequent non-address-taken variables occupy `r4` and
  `r3` unless the function calls `setjmp`.
- Cross-piece jumps target piece entry stubs that synchronize the shared register variables.
- The tables of the labels take 3 bytes of the work area of `k2` for each label. If the work area has no room for them, or
  with `-mem`, a function with more than 512 labels keeps a mark of 4 bytes for each label in a table of libtmpmem
  ([`tmpmem.md`](tmpmem.md)), with 2 pages of 512 bytes in the work area.
- A function in pieces can have 10000 labels, 126 pieces, and 32000 items, because an `int` of the PDP-11 counts them.
  On 2.11BSD, `kb11cc -O` compiles a function of 1100 `if`-`else` statements with 3300 labels **[measured]** (2027-01-02).
- If a pass still runs out of space on a piece, `kb11cc` retries `k2` without shared register variables (`-mem`), and
  finally without splitting (`-whole`, falling back to `k3`).

## Code size

Overlay programs have tight 8 KiB segments, so code size must stay close to `cc`. `k3` (`tails.c`) performs tail
merging on `k4` output: when two blocks end with identical instructions before jumping to the same target, one jumps to
the other. Inside loops, tail merging requires more shared bytes to pay for the added jump.

Loop-bottom test duplication (`for`, `while`) triggers only when the test expression is small.

## Optimizations

`k2` and `k4` apply the following transformations:

1. Graph-coloring register allocation for variables and arguments. Uncolored values remain in memory and serve directly
   as PDP-11 memory operands. An uncolored `double` goes to `ac4` or `ac5` if one is free wherever the value is live and no
   call is in between. Only `movf` can write these two registers, but the other instructions can use them as their source.
2. Addressing-mode folding: `(r)+`, `x(r)`, `@x(r)`, and in-place memory read-modify-write operations.
3. Common subexpression elimination, constant folding, known-bit analysis, jump threading, redundant load elimination,
   and dead-code elimination.
4. Intra-file inlining of small functions within a per-caller budget (not with `-ninl`). `k2` keeps these functions for their
   calls in a table of libtmpmem ([`tmpmem.md`](tmpmem.md)): at most 2500 bytes of their items and 256 functions in a file.
   The memory holds 14 bytes for each function, so a file with many small functions fits.
5. Loop optimizations: loop-invariant code motion, strength reduction of induction-variable products, and pointer
   end-test conversion. A global, array element, or structure member that a loop reads and writes stays in a register during
   the loop, with a load before it and a store on each exit. Conditions: every iteration stores there, the loop has no call,
   no other access can be the same place, nothing is `volatile`, and the loop has at most three exits.
6. Narrowing of 32-bit `long` arithmetic to 16 bits where safe, and `mul` for signed 16x16-to-32-bit products.
7. Byte idioms: `while (*p++ = *q++)` lowers to `movb (r1)+,(r0)+` plus a branch, and byte memory comparisons use
   `cmpb`.
8. Simplification of `double` operations with a constant, only where every bit of the result stays the same: a division
   by a power of 2 becomes a multiplication, `x * 2.0` becomes `x + x`, and `x * -1.0` becomes `-x`. D-float has no
   infinity, NaN, or negative zero, so `x + 0.0` and `x * 0.0` need no operation. The order of additions does not change.

The optimizer does not simplify `p + 1 - 1` when `p` is a loop variable and `- 1` lies after the loop. For example,
`while (*p++) ; return p - 1;` avoids a second live register inside the loop.

Strict type-based aliasing from C89 is not assumed, because legacy 2.11BSD code violates it. So a store through a pointer
can change every global, and a loop with such a store keeps the globals in memory.

2.11BSD `cc -O` builds the first stage. With it, the text of `k2` is 57472 of 65536 bytes and that of `k4` is 55616 bytes
**[measured]** (2027-01-02).
`klto` and `kld` have the least room for data: their data and bss have 52062 and 51922 of 65536 bytes **[measured]**
(2027-01-02).

`cc` keeps a variable in a register only if the source says `register`, and it calculates the address of `in[n]` at each use.
So the sources of these passes name the register variables. They use a pointer for an instruction or a block that they access
more than once.

## Target core rules

Derived from [`core.md`](https://github.com/NeoChen1024/NeoPDP/blob/master/docs/pdp11/core.md) in NeoPDP (measured with
`kb11-mca`):

- An instruction with two memory operands occupies two entries in the issue window; keeping one operand in a register
  is faster.
- A word load immediately after a byte store to the same word stalls until the store drains into the cache.
- The carry flag `C` is renamed separately, so `adc` and `sbc` after an addition have low cost.
- Switching FP11 integer/long mode (`setl`/`seti`) stalls the FPU; code stays in one mode as long as possible.
- Every `rts pc` must pair with a `jsr pc` to keep the return-address predictor synchronized.
- Code alignment affects execution speed: the same `grep` loop ran at 1.47 and 1.32 instructions per clock across two
  different links **[measured]** (2026-12-31, `neokb11-exec --detail`). Evaluate small changes by instruction count and
  multi-program means, not a single program's cycle count.

Instruction scheduling for dual issue is not planned, because the out-of-order core schedules instructions dynamically.

## Pointer subtraction

The byte distance between two pointers into a large array (for example, 40 KiB) can exceed 32767 bytes, while the
element difference still fits in 16 bits. For elements larger than 1 byte, `p - q` starts with `sub` followed by `ror`
(`hsb` in IR). That sequence captures the carry as the 17th bit before shifting or dividing. 2.11BSD `cc` does the
same.

## Benchmarks

**[measured]** 2027-01-01, user-mode clocks on the NeoKB11 RTL core model, speedup relative to 2.11BSD `cc -O` (same
2.11BSD libraries, default PDP-11 table limits):

| Program | GCC 16 `-O2` | `-O` | `-O -priv` | `-O -lto` |
|---|---|---|---|---|
| CoreMark | 3.89 | 4.02 | 4.22 | 4.09 |
| `mnist` | 1.86 | 1.46 | 1.51 | 1.51 |
| `col` | 1.62 | 1.31 | 1.40 | 1.48 |
| `diffh` | 1.26 | 1.20 | 1.19 | 1.22 |
| `deroff` | 1.21 | 1.11 | 1.11 | 1.18 |
| `sort` | 1.08 | 1.01 | 1.09 | 1.09 |
| `grep` | 1.07 | 0.98 | 1.12 | 1.06 |
| `tr` | 1.06 | 1.17 | 1.17 | 1.17 |
| `expand` | 1.03 | 0.93 | 0.98 | 0.93 |
| `compress` | 1.02 | 1.14 | 1.17 | 1.15 |
| `wc` | 0.94 | 1.09 | 1.09 | 1.09 |
| `od` | 0.92 | 1.11 | 1.18 | 1.20 |
| `diff` | | 1.05 | 1.09 | 1.13 |
| First pass of `cc` | | 1.02 | 1.23 | 1.21 |

The geometric mean across these 14 programs is 1.22 with `-O`, 1.28 with `-O -priv`, and 1.28 with `-O -lto` (see
[`linker.md`](linker.md)). `expand` is slower than with `cc -O` for all three sets of options, and `grep` with `-O` alone. The
two empty fields are programs for which GCC gives no correct result.

Across nine 2.11BSD utilities (`compress`, `grep`, `wc`, `tr`, `expand`, `od`, `diffh`, `deroff`, `col`), GCC 16 `-O2`
ranges from 0.92 to 1.62 times `cc -O`. Its geometric mean on those nine programs is 1.11, despite reaching 3.89 on
CoreMark. For example, the hand-written main loop of `wc` reaches 1.31 times `cc -O`, whereas GCC scores 0.94. Compute
benchmarks and 2.11BSD utilities therefore benefit from different optimizations.

**[measured]** 2027-01-01, sum across 519 programs of `/usr/src` with their libraries, relative to `cc -O`: `kb11cc -O` produces
0.994 times the text and 1.03 times the data, and `kb11cc -O -lto` 0.913 times the text and 0.989 times the data.

## Source layout

| Path | Contents |
|---|---|
| `src/port.h` | Fixed-width target integer types shared across host and PDP-11 builds |
| `src/kb11cc.c` | Compiler driver |
| `src/kcpp.h`, `kcpp.c`, `kmac.c` | Preprocessor (`#` directives and macro expansion) |
| `src/k1.h`, `lex.c`, `type.c`, `expr.c`, `decl.c`, `stmt.c`, `gen.c`, `show.c` | Front end (`k1`): parses one statement at a time, emits IR, and writes `-g` type records (`show.c`). The texts of the names of a file after the first 8 KiB, and the members of all structures, are in libtmpmem ([`tmpmem.md`](tmpmem.md)) |
| `src/dfloat.c` | Software PDP-11 D-float arithmetic for constant folding |
| `src/irfile.h`, `irin.h`, `irout.c`, `irin.c`, `irtext.c` | Binary IR definitions, encoder, decoder, and text dumper (`irtext`) |
| `src/out.c`, `xout.c` | Output backends: a small raw buffer for `k2`/`k4` (avoiding `stdio`), and `FILE *` output for `k1`/`klto` |
| `src/ir.h`, `read.h`, `ir.c`, `read.c`, `flow.c`, `mem.c`, `asm.c` | Shared `k2`/`k4` IR tables, flow graph (dominators and loops), arena allocator, and assembly naming helpers |
| `src/k2.h`, `read2.c`, `change.c`, `calls.c`, `piece.c`, `ssa.c`, `simple.c`, `opt.c`, `loop.c`, `inline.c`, `write.c` | Optimizer (`k2`): inlining (`calls.c`), function splitting (`piece.c`), SSA construction/destruction, simplification, GVN/CSE, loop optimizations, and jump threading (`inline.c`) |
| `src/k4.h`, `read4.c`, `fold.c`, `sel.c`, `ra.c`, `emit.c` | Code generator (`k4`): operand folding, instruction selection, graph-coloring register allocation, peepholes, and emission |
| `src/k3.c`, `tails.c` | Simple reference code generator (`k3`), global data emitter, and tail merger (`tails.c`) for `k4` output |
| `src/kas.c` | PDP-11 assembler (`kas`), including `-g` line and type table generation ([`debug.md`](debug.md)) |
| `src/kld.h`, `kld.c`, `ldfile.c`, `ldout.c` | Linker (`kld`): pass-1 symbol resolution and layout, object/archive I/O, pass-2 relocation, and `.kdbg` output |
| `src/klto.c`, `src/ldlto.c` | Whole-program optimization: `klto` builds reachable units and calling conventions; `ldlto.c` drives unit compilation from `kld` |
| `src/tmpmem.h`, `src/tmpmem.c`, `src/tmstr.c` | libtmpmem: pages in a file in `/tmp`, and a table of texts on them, also for other programs ([`tmpmem.md`](tmpmem.md)) |
| `src/kdb.h`, `src/kdb.c`, `src/db*.c` | Debugger for programs on 2.11BSD ([`kdb.md`](kdb.md)) |
| `src/three.sh`, `src/Makefile` | Native 2.11BSD build and 3-stage self-hosting verification |
| `tests/run.py`, `tests/c/`, `tests/cpp/`, `tests/random_*.py` | Host and 2.11BSD test suite, plus random generators for C, macros, and assembly |

## Verification

`make check` (`tests/run.py`) runs unit tests and compares random C programs against the host compiler across all
optimization levels. It also verifies `kcpp` against the host preprocessor, `kas` against `/bin/as`, and `kld` against
`/bin/ld`. Additional checks verify struct and bit-field layouts against 2.11BSD `cc`, `-g` debug tables, and
bit-identical text with `-g`. Three-generation self-hosting (`src/three.sh`) confirms that passes built by `cc`, by
`kb11cc` on 2.11BSD, and on the host produce identical output.

Full-system verification runs in NeoPDP (`make system-pdp11` and `make native-pdp11`). It builds all 2.11BSD programs
and the kernel with `kb11cc` and compares their outputs against `cc`-built binaries. It then rebuilds the system using
the newly compiled shell, `make`, compiler, assembler, and linker.

## Known limits

- In a static object, a designator cannot go back to a place that got a value before the first designator of the same
  braces: `{ 1, 2, [0] = 3 }` is an error. All other orders work, and a later value replaces an earlier one.

Several 2.11BSD programs sit right at the PDP-11 memory boundary, where small code-size differences matter:

- `csh`, `ex`, `jove`, `uucico`, `warp`, and the first pass of `f77` have overlays with no spare room. Under plain
  `kb11cc -O`, `ld` reports overlay overflow; under `-lto` ([`linker.md`](linker.md)), all of them fit.
- The second pass of 2.11BSD `cc` shares one 64 KiB address space for text and data (non-separate I/D). Built with
  `kb11cc`, its text crosses an 8 KiB page boundary by a few bytes, leaving less room for expression trees on one large
  2.11BSD source file.
