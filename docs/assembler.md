# The assembler (`kas`)

`kas` replaces 2.11BSD `/bin/as` for `kb11cc` and `kld -lto`. It supports the options of `as`: `-u` (or `-`), `-V`,
`-o`, and `--` for standard input. With `-g`, `kas` builds the source-line (`klin`) and C-type (`klty`) debug tables
from compiler comments ([`debug.md`](debug.md)). The 2.11BSD manual `/usr/doc/2.10/assembler` defines the assembly
language.

Given identical input, `kas` produces byte-for-byte identical object files to `/bin/as`. `tests/run.py` verifies exact
equality across random programs (`tests/random_s.py`) and compiler outputs for `kb11cc`'s own sources.

## Passes

`kas` tokenizes the input into 16-bit tokens, spilling to a temporary file if they exceed available memory, and runs
three passes:

| Pass | Action |
|---|---|
| -1 | Tokenizes input and assigns initial label addresses assuming every forward branch is long |
| 0 | Resolves which `jbr` and conditional branches (`jne`, `jeq`, ...) fit in a short branch and computes final label addresses |
| 1 | Emits text, data, relocations, symbols, and (with `-g`) debug tables |

A branch is short when its target lies within -254 to +256 bytes in pass 0. For forward branches, the estimated target
offset shrinks by the cumulative displacement of preceding labels. This relaxation rule matches `/bin/as` exactly so
object outputs stay identical.

Each symbol takes 8 bytes of memory. The first 8 KiB of names are in memory too, with the names of the instructions and
registers. The largest files of `kb11cc` need less. The names of later symbols go to a table of libtmpmem
([`tmpmem.md`](tmpmem.md)): 4 pages of 512 bytes are in memory, and the others in a file in `/tmp`. So `kas` assembles the
code of `k3` for the 500 small functions of the check `many` in `tests/run.py`, where `/bin/as` stops **[measured]**
(2027-01-02).

## Differences from `/bin/as`

- Diagnostics include the file name, line number, and description (`prog.s:12: a branch is too long`), whereas `as`
  prints a single error letter and line number.
- `kas` counts all source lines, including lines inside false `.if` blocks and lines containing errors, which `as` skips.
- `kas` accepts two constructs that `as` rejects: label differences in `.byte` when only one label precedes the
  directive, and numeric register operands `2` to `7` in `jsr`.
- Division yielding a quotient above 32767 (for example, `100000\/1`) evaluates to `0` in `as` and to the exact quotient
  in `kas`.
