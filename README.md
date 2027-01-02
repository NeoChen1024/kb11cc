# kb11cc

An optimizing C compiler and self-hosting toolchain for 2.11BSD on the PDP-11/70. It runs both as a cross-compiler on a
modern host and natively on 2.11BSD, with every pass fitting inside 64 KiB of text and 64 KiB of data.

It was built for [NeoKB11](https://github.com/NeoChen1024/NeoPDP), a PDP-11/70 with an out-of-order FPGA core, and its
output runs on any PDP-11 with separate I/D space, EIS, and FP11 floating point.

## What's in the toolchain

* **`kcpp`** ([docs/preprocessor.md](docs/preprocessor.md)): a C99 preprocessor that replaces `/lib/cpp` (about 3x to 4x
  fewer instructions on 2.11BSD).
* **`kb11cc`** (`k1`–`k4`, [docs/design.md](docs/design.md), [docs/ir.md](docs/ir.md)): a C89 compiler (with selected
  C99 additions and `-trad` for pre-ANSI 2.11BSD code) featuring an SSA optimizer, graph-coloring register allocator,
  and a simple reference code generator (`k3`).
* **`kas`** ([docs/assembler.md](docs/assembler.md)): a PDP-11 assembler that produces byte-for-byte identical objects
  to 2.11BSD `/bin/as`.
* **`kld` and `klto`** ([docs/linker.md](docs/linker.md)): a linker that matches 2.11BSD `/bin/ld` byte for byte, plus
  whole-program link-time optimization (`-lto`) with dead-code elimination and private register-argument calling
  conventions.
* **Debug tables** (`-g`, [docs/debug.md](docs/debug.md)): writes source-line and C-type tables to a sidecar
  `PROGRAM.kdbg` file without altering the program's text or data (so `strip` and `install -s` leave them intact).
* **`kdb`** ([docs/kdb.md](docs/kdb.md)): a source-level debugger for 2.11BSD with breakpoints, steps, backtraces without
  frame pointers, C expressions, overlays, and core files. `kdb -k` shows the running kernel and its processes.
* **`libtmpmem`** ([docs/tmpmem.md](docs/tmpmem.md)): memory beyond 64 KiB of data, in pages that go to an unlinked file in
  `/tmp`, plus a table of strings. `kld` and `klto` keep their symbol names in it, and `make install` installs it for other
  programs.

## Highlights

* **Self-hosting and full system builds:** compiles itself through three identical generations on 2.11BSD, along with
  the 2.11BSD kernel and the entire `/usr/src` userland.
* **Speed:** 1.22x geometric mean speedup over 2.11BSD `cc -O` across 14 programs on the NeoKB11 RTL core model (1.28x
  with `-priv`, 1.28x with `-lto`; CoreMark reaches 4.02x over `cc -O` with `-O`, ahead of GCC 16 `-O2` at 3.89x).
* **Overlays:** with `-lto`, all 2.11BSD overlay programs (`csh`, `ex`, `jove`, `uucico`, `warp`, and `f77`) fit within
  the 8 KiB overlay limits.

## Build and test

### On a host computer

Building requires only a C compiler. Running the tests that execute 2.11BSD binaries also uses `KB11_ROOT` and
`KB11_EXEC` from [NeoPDP](https://github.com/NeoChen1024/NeoPDP).

```sh
make          # builds the toolchain into build/
make check    # runs the test suite
```

| Environment variable | Purpose |
|---|---|
| `KB11_ROOT` | Root directory of a 2.11BSD tree (created by `make exec-pdp11` in NeoPDP as `build/211bsd-root`). Required for headers and libraries when cross-compiling |
| `KB11_EXEC` | Path to `neokb11-exec` to run 2.11BSD binaries on the host. Required only by `make check`; tests that need it print `SKIPPED` when unset |

### Natively on 2.11BSD

From a directory containing the files in `src/`:

```sh
make            # builds with system cc
sh three.sh     # 3-stage self-hosting check (generations 2 and 3 must match)
make install    # installs into /usr/local, with libtmpmem.a and tmpmem.h
make system     # optional: takes the places of cc, cpp, as, and ld; libtmpmem goes to /usr/lib and /usr/include
```

`DEST` selects another directory than `/usr/local`. It must be the same for `make` and `make install`.

## Usage

```sh
build/kb11cc -Bbuild/ -o prog prog.c
```

`kb11cc` accepts standard `cc` and `ld` options (`-c`, `-S`, `-E`, `-P`, `-M`, `-o`, `-D`, `-U`, `-I`, `-C`, `-p`,
`-pg`, plus linker flags). `-B` sets the directory containing the passes.

### Compiler-specific options

| Option | Meaning |
|---|---|
| `-O0`, `-O1`, `-O` | Optimization level: none (`-O0`, default), SSA optimizer with simple code generator (`-O1`), or full optimization (`-O`) |
| `-trad` | Pre-C89 compatibility mode for legacy 2.11BSD code (see below). Enabled automatically when invoked as `cc` |
| `-priv` | Omit `csv`/`cret` frames where possible. Faster, but incompatible with overlays, and every function calling `setjmp` must be compiled by `kb11cc` |
| `-lto` | Embed front-end IR in each `.o` file so `kld` runs whole-program optimization: removes unreachable code and passes arguments in registers for internal functions ([docs/linker.md](docs/linker.md)). Enabled automatically when invoked as `cc`, except with `-O0`, `-O1`, or `-g` without `-O` |
| `-slim` | As `-lto`, but the `.o` file has no PDP-11 code: about 40 % fewer instructions to build a program, and only `kld` can link the object ([`docs/linker.md`](docs/linker.md)) |
| `-nlto` | No whole-program optimization, when invoked as `cc` |
| `-g` | Emit source-line and C-type debug tables into `PROGRAM.kdbg` without changing generated text or data ([docs/debug.md](docs/debug.md)) |
| `-size` | Favor smaller code size over speed |
| `-ninl` | No inlining: each call in the source stays a call |
| `-vol` | Treat all non-frame memory accesses as `volatile` (for the 2.11BSD kernel, device registers, and MMU page changes) |
| `-big` | Use larger internal tables for oversized functions (host only) |

Options in the `KB11CC` environment variable are prepended to the command line (for example, `KB11CC=-lto make` passes
`-lto` across nested Makefiles).

### Traditional mode (`-trad`)

* `p->m` and `x.m` resolve a member `m` from another `struct` if every `struct` defining `m` places it at the same
  offset; the left operand of `->` may be an integer.
* `unsigned char` promotes to `unsigned` rather than `int`.
* `inline` is an ordinary identifier, and `unsigned` may precede an integer typedef.
* Oversized constants, pointer `switch` expressions, and unsized array variables produce warnings instead of errors.

Inline assembly uses `asm("text");`, passing `text` directly to the assembler.

## Documentation

| Document | Contents |
|---|---|
| [docs/design.md](docs/design.md) | Architecture, ABI, optimizations, source layout, benchmarks, and known limits |
| [docs/ir.md](docs/ir.md) | Binary and text IR format passed between compiler phases |
| [docs/preprocessor.md](docs/preprocessor.md) | `kcpp` options, C99 support, `/lib/cpp` differences, and measurements |
| [docs/assembler.md](docs/assembler.md) | `kas` passes, branch relaxation, and `/bin/as` differences |
| [docs/linker.md](docs/linker.md) | `kld`, `-lto` whole-program optimization, calling conventions, and measurements |
| [docs/debug.md](docs/debug.md) | `-g` pipeline and binary/text layout of `PROGRAM.kdbg` (`klin` and `klty`) |
| [docs/kdb.md](docs/kdb.md) | Commands, expressions, and limits of `kdb` |
| [docs/tmpmem.md](docs/tmpmem.md) | `libtmpmem`: pages in `/tmp`, the table of strings, and their tests |

## License

MIT; see [LICENSE](LICENSE). Written from scratch with no code copied from other compilers.
