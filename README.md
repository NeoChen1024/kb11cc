# kb11cc

An optimizing C compiler for 2.11BSD on the PDP-11/70. It runs on a modern computer as a cross compiler, and on 2.11BSD
itself.

It is made for [NeoKB11](https://github.com/NeoChen1024/NeoPDP), a PDP-11/70 with an out-of-order core in an FPGA. Its
programs run on every PDP-11 with separate I and D spaces, the EIS and the FP11.

**State:** the front end and a simple code generator work, on both computers. There is no optimization yet.
[`docs/design.md`](docs/design.md) has the plan and what is built.

## Build and test

```sh
make          # the compiler for this computer, in build/
make check    # the tests
```

`build/kb11cc -Bbuild/ -o prog prog.c` compiles a program. It has the options of `cc`: `-c`, `-S`, `-E`, `-o`, `-D`, `-U`, `-I`, `-p`,
and those of `ld`. `-B` gives the directory of the passes.

`make` needs only a C compiler. For more than `-S`, and for the tests that run
programs of 2.11BSD, two things from NeoPDP are necessary. Without them, these tests print SKIPPED:

| Variable | Contents |
|---|---|
| `KB11_EXEC` | The program `neokb11-exec`, which runs programs of 2.11BSD |
| `KB11_ROOT` | A directory with the files of 2.11BSD (`make exec-pdp11` in NeoPDP makes `build/211bsd-root`) |

## Licence

MIT. The compiler has no code of another compiler.
