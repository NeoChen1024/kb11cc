# kb11cc

An optimizing C compiler for 2.11BSD on the PDP-11/70. It runs on a modern computer as a cross compiler, and on 2.11BSD
itself.

It is made for [NeoKB11](https://github.com/NeoChen1024/NeoPDP), a PDP-11/70 with an out-of-order core in an FPGA. Its
programs run on every PDP-11 with separate I and D spaces, the EIS and the FP11.

**State:** the project starts. [`docs/design.md`](docs/design.md) has the plan and what is built.

## Build and test

```sh
make          # the compiler for this computer, in build/
make check    # the tests
```

`make` needs only a C compiler. The tests that run programs of 2.11BSD need two things from NeoPDP, and print SKIPPED
without them:

| Variable | Contents |
|---|---|
| `KB11_EXEC` | The program `neokb11-exec`, which runs programs of 2.11BSD |
| `KB11_ROOT` | A directory with the files of 2.11BSD (`make exec-pdp11` in NeoPDP makes `build/211bsd-root`) |

## Licence

MIT. The compiler has no code of another compiler.
