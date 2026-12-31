# kb11cc

An optimizing C compiler for 2.11BSD on the PDP-11/70. It runs on a modern computer as a cross compiler, and on 2.11BSD
itself.

It is made for [NeoKB11](https://github.com/NeoChen1024/NeoPDP), a PDP-11/70 with an out-of-order core in an FPGA. Its
programs run on every PDP-11 with separate I and D spaces, the EIS and the FP11.

**State:** the compiler works on both computers and optimizes. On 2.11BSD it compiles itself, the kernel and all programs of
the system. [`docs/design.md`](docs/design.md) has the plan, what is built, the measurements and the known limits.
[`docs/linker.md`](docs/linker.md) describes the linker `kld` and the optimization of complete programs,
[`docs/preprocessor.md`](docs/preprocessor.md) the preprocessor `kcpp`, and [`docs/assembler.md`](docs/assembler.md) the assembler
`kas`.

## Build and test

```sh
make          # the compiler for this computer, in build/
make check    # the tests
```

On 2.11BSD, in a directory with the files of `src/`:

```sh
make            # with cc
sh three.sh     # the compiler compiles itself two times, and the results must be the same
make install    # to /usr/local
```

`build/kb11cc -Bbuild/ -o prog prog.c` compiles a program. It has the options of `cc`: `-c`, `-S`, `-E`, `-P`, `-M`, `-o`, `-D`,
`-U`, `-I`, `-C`, `-p`, `-pg`, and those of `ld`. `-B` gives the directory of the passes.
These are its own:

| Option | Meaning |
|---|---|
| `-O0`, `-O1`, `-O` | No optimizer, the optimizer with the simple code generator, or everything. Without an option it is `-O0` |
| `-trad` | The C of before C89, as the `cc` of 2.11BSD takes it (below) |
| `-priv` | The functions have no frame of `csv`. The program is faster, but it cannot have overlays, and kb11cc must compile each function that calls `setjmp` |
| `-lto` | The objects also have the output of the front end, and the linker optimizes the complete program: it removes functions without a use, and functions with known callers get their arguments in registers. It is an option of the compiler: the linker finds the objects that have it ([`docs/linker.md`](docs/linker.md)) |
| `-g` | The linker writes tables of the lines of the source and of its types for a debugger, `PROGRAM.kdbg`. The program is the same as without it ([`docs/debug.md`](docs/debug.md)) |
| `-size` | Less text is more important than less time |
| `-vol` | All of the memory is `volatile`, apart from the variables in the frame. The kernel needs it: its drivers read device registers, and its page registers change what an address means |
| `-big` | Larger tables, for functions that are too large for the optimizer on a PDP-11. Only on another computer |

The environment variable `KB11CC` can have options, too. For example, `KB11CC=-lto make` gives them to a program with many
Makefiles. If the name of the command is `cc`, it has `-trad`.

With `-trad`:

- `p->m` and `x.m` take a member `m` of another structure, if it is at the same place in all structures that have it. The
  left side of `->` can be an integer.
- An `unsigned char` becomes an `unsigned` in an expression, not an `int`.
- `inline` is a name. `unsigned` can stand before the name of an integer type.
- These give a warning, not an error: a constant that is too large, a `switch` with a pointer, and a variable that is an array
  without a size.

`asm("text")` is a statement: its text goes to the assembler.

`make` needs only a C compiler. These variables give the places of two things from NeoPDP:

| Variable | Contents |
|---|---|
| `KB11_ROOT` | A directory with the files of 2.11BSD (`make exec-pdp11` in NeoPDP makes `build/211bsd-root`). The compiler needs it for the headers and the libraries |
| `KB11_EXEC` | The program `neokb11-exec`, which runs programs of 2.11BSD. Only the tests need it. Without it, they print SKIPPED for these parts |

## Licence

MIT. The compiler has no code of another compiler.
