# The linker and whole-program optimization

2.11BSD has no dynamic libraries, so the linker sees the entire program. Separate compilation forces `kb11cc` to assume
every global function can have unknown callers. `kld` and `klto` remove this restriction.

## Opportunity measurements

**[measured]** 2026-12-31, static analysis of `/usr/src` programs compiled with `kb11cc -O` and linked with `ld` (503
non-overlay programs, 7.55 MB total text):

| Category | Measured share |
|---|---|
| Unreachable functions | 8.1 % of text (median 5 to 10 % for both small and large programs) |
| Unreachable data | 1.0 % of data |
| Duplicate string literals | 4.3 % of data |
| Shared tails across different functions | 0.9 % of text |
| Functions with `csv` frames | 39,005 total; 74 % have all callers known, and 34 % have a single call site |
| Call-site stack cleanup instructions | 2.7 % of text |

Most unreachable functions come from static libraries, because `ld` pulls in whole archive members. For example, 88
programs link the `ndbm` write routines even though they only read `/etc/passwd`.

**[measured]** 2026-12-31, NeoKB11 RTL core model, loop calling a small two-argument function:

| Calling convention | Clocks per call |
|---|---|
| Standard `cc` ABI (stack arguments, `csv` and `cret`) | 19 |
| `-priv` (stack arguments, no frame) | 8 |
| Arguments in `r0` and `r1`, no frame | 5 |
| Inlined at the call site | 3 |

`-priv` applies only to user object files, not to libraries or overlay programs. With `kld -lto`, the linker selects
the calling convention per function across the whole program.

## The linker (`kld`)

`kld` supports the options and output formats (`0407`, `0410`, `0411`, `0430`, `0431`, `-r`, archives, and overlays) of
2.11BSD `/bin/ld`. Given identical input objects, `kld` writes byte-for-byte identical outputs and diagnostics. The errors of
`/bin/ld` are not copied:

- In an overlay, an unused member of a library without a table of contents leaves its overlay in the place of its symbols.
  `/bin/ld` gives that overlay to the next new symbol, so a later object with data can get `multiply defined`. `kld` links it.

`kld` reads each object twice. Pass 1 resolves symbols and computes segment sizes. Pass 2 writes relocated text, data,
and symbols directly to their final file offsets. The first 2048 symbols are in memory, and the later ones are in a table of
libtmpmem ("Tables outside of memory"). The 64 KiB of names limit the number of symbols. The largest 2.11BSD program has 996
symbols **[measured]**. The output has at most 8191 symbols, and a relocation names an undefined symbol only among the first
4096 of them; `kld` stops with an error behind these limits.

Objects are assembled with `as -V`, like those of `cc`. A reference to a global function then always names its symbol, also
inside the file that defines the function. For a function in an overlay, `kld` resolves an address to the thunk in the base
segment, so a table of function pointers works whichever overlay is mapped.

### Tables outside of memory

The names of all symbols are a large part of the tables of `kld` and `klto`. They are texts of libtmpmem
([`tmpmem.md`](tmpmem.md)) in pages of 512 bytes. `kld` has 12 pages in memory, and `klto` has 10. Each symbol has 8 more bits
of the hash of its name, so `kld` reads only names that are almost certainly equal for a comparison.

The symbols behind the first 2048 are in a table of libtmpmem, 42 in a page of 512 bytes. This table has 6 frames, which `kld`
allocates with the first symbol in it. If a table needs more pages than its frames, the other pages go to an unlinked file in
`/tmp`. Small programs never create the file. If the file has an error, `kld` stops with `cannot use the file for a large
table`.

**[measured]** 2027-01-02, `kld` compiled with `kb11cc -O -priv`: the data and the bss have 51890 bytes, and the table of the
later symbols allocates 3322 bytes. 72 objects with 41 global functions each, from `kb11cc -O`, and `-lc` give 2953 global
functions. `kld` links them in 18.72 million instructions. With 73 objects, the names have more than 64 KiB.

**[measured]** 2027-01-02, instructions executed in `neokb11-exec` (`kld` compiled with `kb11cc -O -priv`, objects from the
2.11BSD `cc -O`, linked with `-X -i` and `-lc`). The outputs of `/bin/ld` and `kld` are the same:

| Program | `/bin/ld` | `kld` |
|---|---|---|
| Small `printf` program | 2.03 million | 1.36 million |
| `k2` (17 objects) | 7.95 million | 5.13 million |
| 31 generated objects with 1831 global names, with the file | 1106.65 million | 14.72 million |

When cross-linking on a host, `kld` searches libraries under `KB11_ROOT`.

## Whole-program optimization (`-lto`)

### Dual-form objects

With `-lto`, each `.o` file contains its normal PDP-11 object code followed by the front-end IR (`k1` output) appended
after the string table. Standard tools (`ld`, `ar`, `ranlib`, `nm`) ignore trailing data, so existing Makefiles continue
to work. `kld` reads the IR section, and `kld -r` preserves it.

The embedded `k1` IR ([`ir.md`](ir.md)) is 0.77 to 0.78 times the size of the object file **[measured]** (`libc` and
`kb11cc`).

### Objects without code (`-slim`)

With `-lto`, the code of each file is generated two times: for the `.o` file, and again in the link. With `-slim`, the `.o`
file has no code. It has the front-end IR and a symbol table, so `ar`, `ranlib`, and `nm` work. `-slim` includes `-lto`.

**[measured]** 2027-01-01, million instructions on 2.11BSD to compile and link one file with `-O`, and the size of its
`.o` file:

| Program | `-lto` | `-slim` | `.o` with `-lto` | `.o` with `-slim` |
|---|---|---|---|---|
| `cat` | 34.9 | 22.2 | 10085 bytes | 5521 bytes |
| `ls` | 93.7 | 57.8 | 28885 bytes | 14567 bytes |
| `sort` | 134.0 | 79.6 | 34940 bytes | 18750 bytes |
| `more` | 200.5 | 117.8 | 64909 bytes | 32551 bytes |

The linked program is the same as with `-lto`, byte for byte.

`-slim` is not the default, because such an object cannot be part of a normal link:

- The object refers to the undefined symbol `kldlto`. `/bin/ld` reports this symbol and its output is not executable.
- If `kld` cannot run the whole-program optimization, it stops with an error that names the object.
- `kld -r` combines these objects only if all its inputs have embedded IR.

In the symbol table, the value of each defined symbol is 0. The table has the external symbols of the C source, but not the
functions that only the code generator needs, such as `csv`. The IR of a file can have more than 64 KiB, also with the lines
of `-g`: `klto` keeps the place of each function and object in it with 32 bits, in a table of libtmpmem
([`tmpmem.md`](tmpmem.md)).

### Link pipeline

If any input `.o` file on the command line carries embedded IR, `kld` activates whole-program optimization. Embedded IR
inside library members alone does not trigger it, so programs compiled without `-lto` run a normal link.

1. `klto` reads the embedded IR sections and the symbol tables of plain objects. Starting from the program entry point
   and plain-object references, it marks all reachable functions and data, pulling archive members using `ld` rules.
2. `klto` packs reachable functions and objects into compilation units sized for the 64 KiB passes, ordering callees
   before callers. Each overlay gets its own units.
3. `kld` runs `k2`, `k4`, `k3`, and `kas` on each unit.
4. `kld` links the resulting unit objects together with any plain objects.

Colliding `static` names across files receive a numeric suffix (`NAME.N`) in the units. If a program exceeds `klto`'s
table limits (1700 named definitions, 1600 unnamed objects, 180 input objects), `kld` prints a warning and falls back to a
normal link. The largest 2.11BSD program is `tcsh` with 1324 named definitions **[measured]** (2027-01-01).

Because 2.11BSD overlays are limited to 8 KiB, overlay programs compile units with `-size`. If a non-overlay program
overflows its memory limit, `kld` automatically retries the link with `-size`.

If any pass fails (for example, if `/tmp` fills up), `kld` prints a warning and falls back to a normal link. Each
temporary file is removed as soon as the next pass finishes; linking `k4` peaks at 254 KB in `/tmp` **[measured]**
(2026-12-31).

`printf` links floating-point formatting only when the program references `fltused`. `klto` supplies that reference if
the reachable program uses floating point and calls `printf`.

### Units for another link

Some programs need more than one link, or a change of their assembly. Two options of `kld` are for them:

- `-U NAME` makes the units as objects `NAME0.o`, `NAME1.o`, and so on. `kld` does not link. It prints the arguments for
  the next link, with the units in the place of the old objects.
  The types for a debugger go behind the first unit, because the next link does not see the old objects.
- `-F SCRIPT` sends the assembly of each unit through this script of `sed` first.

The link of these arguments gives the same code and data as one link with `-lto`. An error of a pass is then an error of
`kld`, because the first form of the objects cannot take the place of the units.

### Private calling conventions

A function qualifies for private register arguments when `klto` sees every call site. Nothing may take its address, all
callers must have embedded IR, no other overlay may call it, and it must contain no inline assembly.

- The first two word arguments pass in `r0` and `r1`; remaining arguments stay on the stack. All call sites must pass
  the same argument byte count, and the function must access those arguments only as words or bytes.
- The function omits the `csv` frame and saves only the registers among `r2` to `r4` that it uses.

A function that receives all arguments on the stack still omits the `csv` frame when `klto` sees all callers, except
for:

- Functions referenced by plain objects (without embedded IR).
- Overlay functions called from the base segment or another overlay (entered through `ovhndlr`, which relies on `csv`).
- Base-segment functions called from an overlay that can themselves call another overlay (`cret` restores the caller's
  overlay).
- Functions that call `setjmp` or contain inline assembly.

`longjmp` unwinds cleanly across frameless functions. Debuggers that walk only the `r5` chain miss them, whereas
NeoPDP's `kdb` calculates stack depth from machine code.

**[measured]** 2027-01-01, NeoKB11 RTL core model, 14 programs from [`design.md`](design.md) with identical libraries
(speedup relative to `cc -O`):

| Metric | `-O` | `-O -priv` | `-O -lto` |
|---|---|---|---|
| Speed (geometric mean of 14 programs) | 1.22 | 1.28 | 1.28 |
| Total text of the four `kb11cc` passes (bytes) | 174144 | 177920 | 168576 |

With `-lto`, all 2.11BSD programs fit within memory and overlay limits.

### Functions with one call

`klto` marks each function that has exactly one call, if the caller is behind it in the same unit, all calls are known and
nothing takes its address. `k2` keeps such a function out of its output and puts it in the place of the call. If this is not
possible, `k2` goes back in the file and compiles the function as usual. The reasons:

- The function has a `switch`, inline assembly, `setjmp`, or a variable of more than 32 bytes. In a recursive caller, each
  call would need room for this variable.
- The function has more than 500 bytes of IR, or the caller has no room for it.
- The call has fewer arguments than the function uses.
- The program has `-ninl`.

With `-g`, the code of such a function has the line of the call.

**[measured]** 2027-01-01, RTL model: Whetstone with `libfm` needs 519431 instructions and 1.10 million clocks for one loop, and
810672 instructions and 1.83 million clocks without this step. Its array function gets the address of a global, so after the
inlining the array can stay in registers. The 14 programs of [`design.md`](design.md) have 0.08 % more instructions.

## Not built and rejected ideas

### Deferred or unbuilt

- **Using `r5` as a general-purpose register** in frameless functions.
- **Interprocedural register-usage tracking** so callers preserve values across private calls. All register save and
  restore instructions account for 4 % to 9 % of instructions in the `kb11cc` passes **[measured]**, bounding the
  possible gain below that range.
- **Whole-program string deduplication.**
- **Automatic overlay partitioning in `kld`.** Currently Makefiles assign files to overlays. **[measured]** 2026-12-31,
  re-partitioning overlays offers little speedup:
  - `csh` (the heaviest overlay user in the NeoPDP workloads) switches overlays 43,307 times in 57.2 million instructions;
    `ex` switches 2,153 times in 61.4 million instructions.
  - In the 2.11BSD kernel, `ovhndlr`, `cret`, `csv`, and overlay thunks combined take 4.7 % of all clocks (mean across
    19 workloads), an upper bound that includes non-overlay calls.

### Evaluated and rejected

- **Cross-function tail merging:** accounts for only 0.9 % of text.
- **Combining `kcpp` and `k1` into one binary:** `k1` (~43 KB text) and `kcpp` (~30 KB text) exceed 64 KiB together.
- **Cross-unit inlining:** copying small functions from other units into `k2` changed instruction counts of the four
  `kb11cc` passes by -3 % to +1 % while increasing text by 4 % **[measured]** (2026-12-31). Raising `k2`'s inlining
  limits increased instructions by up to 42 % on two passes because larger functions spilled registers and split into
  pieces.
- **Code aligned to the fetch block:** the core fetches 8 bytes that start at a multiple of 8, so the place of each jump target
  counts. Alignment of the innermost loops gives 0.5 % fewer clocks with a standard error of 0.6 %. Together with padding
  behind unconditional jumps, it gives 0.9 % with a standard error of 0.4 %, for 1.0 % more text. This is not worth the
  changes in `k4`, `kas` and `kld` (design decision, 2027-01-01) **[measured]** (2027-01-01, RTL model, 14 programs,
  Dhrystone and Whetstone with `-O -lto`, each at four start addresses, without alignment of the library).

## The default

When `kb11cc` is installed as `cc`, `-lto` is the default (a design decision of 2027-01-01), so the Makefiles of 2.11BSD build
optimized programs without a change. This includes files without `-O`: some Makefiles omit it where the old optimizer had no
room, and the code of `-O0` would be too large for the overlays of `phantasia`. `-nlto`, `-O0`, `-O1`, and `-g` without `-O`
disable it. Under its own name, `kb11cc` needs the option.

The cost is build time: code generation runs once for the object and once more in the link. **[measured]** 2027-01-01,
instructions to compile and link `sort.c` on 2.11BSD: 37.7 million with the original `cc -O`, 67.3 million with
`kb11cc -O`, and 133.6 million with `kb11cc -O -lto`.

## The kernel

The code of `splN()` in the 2.11BSD kernel is instructions, which a `sed` script puts in the place of the calls. Without
`-lto`, the makefiles send the output of `cc -S` through this script. With `-lto`, the script runs on the assembly of each unit
(`-F`, "Units for another link"). A kernel with a network has two halves, `unix` and `netnix`:

- The names that the other half uses must stay (`-u`). So must the `attach` and `probe` functions that `autoconfig` looks
  up, and the variables that `ps` and similar programs read.
- `netbind` needs the addresses of the final layout, so the units must exist before its first link (`-U`).

[2.11BSD for NeoKB11](https://github.com/NeoChen1024/2.11BSD) does these steps in `usr/src/sys/conf/lto.sh`.

**[measured]** 2027-01-01, 19 NeoPDP workloads on the NeoKB11 RTL core model, 48 samples each: 0.8 % fewer clocks in total
(geometric mean), and 4 % fewer for the workload that starts the most processes. The text of `unix` is 1.5 KB smaller.

