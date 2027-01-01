# Intermediate representation (IR)

`k1` writes IR files. `k2` transforms them. `k4` replaces functions with assembly text, and `k3` translates remaining
items and functions into assembly.

Inter-pass files are binary ("Binary encoding"). `build/irtext <FILE` dumps an IR file in the text form used in this
document: one item per line, starting with the opcode name, with decimal numbers.

## Names and addresses

- A symbol is a C identifier, or `.` followed by a decimal number for a file-local object.
- `klto` prefixes a function name with a byte below `8` when it knows all calls. The low two bits give the number of leading
  argument words that pass in `r0` and `r1`. Bit `4` marks a function that has only one call, behind it in the same file.
  `irtext` prints this suffix as `/1` or `/2`. Remaining arguments start at the base of the stack frame as if the
  register arguments were absent.
- `L` denotes a function-local label number; `v` denotes an SSA/value number.
- An address `A` consists of a base and an optional signed offset, for example `s3+4`:

| Base | Meaning |
|---|---|
| `s` + number | Local variable slot (`l`) |
| `p` + number | Argument area: byte offset from the first stack argument |
| `g` + symbol | Global or static object or function |
| `v` + number | Address held in value `v` |
| `gSYMBOL+N:v` + number | Sum of `SYMBOL`, offset `N`, and value `v` (`k2` output only) |

`k1` defines each value once, with every definition dominating all its uses. Program variables reside in slots (`l`),
which `k2` promotes into SSA values. After `k2` leaves SSA form, values merged from multiple control-flow paths have a
`mv` definition on each incoming edge.

## Types

| Letter | Value representation | Memory representation |
|---|---|---|
| `b`, `u` | | Signed or unsigned 8-bit byte |
| `w` | 16-bit word or pointer | 16-bit word |
| `l` | 32-bit integer | Two words, high word first |
| `f` | | 32-bit PDP-11 single-precision float |
| `d` | 64-bit PDP-11 double-precision float | 64-bit PDP-11 double-precision float |
| `m` | | Structure or aggregate |

## File-level items

| Item | Meaning |
|---|---|
| `x SYMBOL` | Exported symbol (`.globl`) |
| `y SYMBOL` | Cross-unit symbol internal to the program; does not require the `cc` ABI (`klto` only) |
| `C SYMBOL SIZE` | Common object (`.comm`, uninitialized, mergeable across files) |
| `B SYMBOL SIZE` | Zero-initialized object in `.bss` |
| `D SYMBOL` | Initialized object in `.data`; data items follow |
| `b N...`, `w N...` | Byte and 16-bit word initializers |
| `a SYMBOL N` | Address initializer (`SYMBOL + N`) |
| `z N` | `N` zero bytes (`.=.+N`) |
| `F SYMBOL` | Start of a function; items follow up to `E` |
| `T N` | Assembly text of a function emitted by `k4`, ending at a line containing only `=`. `N` is `1` if the function uses floating point. Inside the text, `=N` gives the loop nesting depth and `/#N` marks a source line as in `ln` |
| `f NAME` | After a function (`-g`): source file name referenced by `ln` items (first is index 0) |
| `ty TEXT` | With `-g`: one line of the debug type table ([`debug.md`](debug.md)) |
| `pl N TEXT` | With `-O0 -g`, inside a function: local variable name and type for slot `N` (`k3` only) |

## Function-level items

| Item | Meaning |
|---|---|
| `l N SIZE TYPE` | Local variable slot `N`. In split functions, trailing `a` marks address-taken slots and a trailing register number marks a shared register variable |
| `: L` | Label `L` |
| `cw v N`, `cl v N`, `cd v N N N N` | Word, long, and double constant (`cd` lists the four 16-bit PDP-11 words) |
| `la v A` | Load address `A` into `v` |
| `Lb`, `Lu`, `Lw`, `Ll`, `Lf`, `Ld`, each `v A` | Load from `A` into `v` |
| `Sb`, `Sw`, `Sl`, `Sf`, `Sd`, each `A v` | Store `v` to `A` |
| `mc A A N` | Copy `N` bytes from the second address to the first |
| `mz A N` | Zero `N` bytes at `A` |
| `add sub mul div rem and or xor shl shr`, each `TYPE v v v` | Binary operation (`dst = lhs op rhs`); shift counts have type `w` |
| `hsb v v v` | Half of the 17-bit difference (`sub` then `ror`), used as the first step of pointer subtraction |
| `udv urm usr` | Unsigned divide, remainder, and logical right shift |
| `neg com`, each `TYPE v v` | Unary negate and bitwise complement |
| `mv TYPE v v` | Value copy emitted during SSA destruction (`k2`) |
| `wml l v v v` | Signed 16x16-to-32-bit widening multiply (`k2`) |
| `cv HOW v v` | Type conversion (see table below) |
| `br CONDITION TYPE v v L L` | Branch to the first label if `CONDITION` holds, else to the second |
| `jp L` | Unconditional jump to `L` |
| `sw v L N`, followed by `N` items `k NUMBER L` | Switch on `v` with default label `L` and `N` case entries |
| `ps TYPE v`, `pm A N` | Push scalar or `N`-byte structure argument (last argument pushed first) |
| `cg TYPE v NAME N`, `ci TYPE v v N` | Direct or indirect call with `N` argument bytes. `TYPE` is `v` for `void` and `m` for a structure return pointer |
| `rt TYPE v`, `rm A N` | Return a scalar, `void` (`rt v 0`), or an `N`-byte structure |
| `as TEXT` | Raw assembly line from `asm()` |
| `ln LINE FILE` | With `-g`: source line for subsequent instructions. `FILE` indexes the trailing `f` items (omitted when 0; [`debug.md`](debug.md)). Encoded as a single integer `LINE + 16384 * FILE` |
| `n DEPTH LOOPS` | Statement boundary from `k1` with enclosing statement and loop depths; no temporary value is live here |

A trailing `!` on a load or store marks a `volatile` access.

### Split functions

When `k2` splits a large function ([`design.md`](design.md), "Large functions"), shared `l` slots come first. Each
piece then starts with these items before its own `l` slots and blocks:

| Item | Meaning |
|---|---|
| `P N A` | Piece header with `N` entry points; `A` is `1` if any piece takes an argument address |
| `e PLACE L` | Entry point mapping cross-piece target `PLACE` to local label `L` (first entry is piece start) |
| `jx PLACE` | Jump to `PLACE` in another piece |

### Conditions and conversions

Branch conditions are signed `eq ne lt le gt ge` and unsigned `lo ls hi hs`.

| Conversion | From | To |
|---|---|---|
| `bw`, `cw` | Low byte of `w` | `w` (sign-extended or zero-extended) |
| `wl`, `ul` | `w` (signed or unsigned) | `l` |
| `lw` | `l` | `w` |
| `wd`, `ud`, `ld`, `nd` | Signed `w`, unsigned `w`, signed `l`, unsigned `l` | `d` |
| `dw`, `du`, `dl`, `dn` | `d` | Signed `w`, unsigned `w`, signed `l`, unsigned `l` |
| `df` | `d` | `d` rounded to 32-bit `f` precision |

## Binary encoding

`src/irfile.h` defines the byte codes; `src/irout.c` writes them and `src/irin.c` reads them.

- Every item starts with a 1-byte opcode. Typed opcodes (`0` to `207`) pack the type index (`w l d f b u v m`, `0` to
  `7`) into the low 3 bits. Untyped opcodes start at `208`.
- Operands follow in the same order as the text form, with no explicit item length or terminator.
- Signed 16-bit integers encode as:
  - 1 byte (`n + 16`) for `-16 <= n <= 207`;
  - 2 bytes (`224 + n / 256`, `n & 255`) for `208 <= n <= 4095`;
  - 3 bytes (`240`, high byte, low byte) for all other values.
- A `cl` constant uses two encoded 16-bit integers (high word first). `cd` and `w` store raw little-endian PDP-11
  words.
- A symbol is a NUL-terminated ASCII string.
- An address starts with 1 tag byte: low 2 bits select the base (`0` = `s`, `1` = `p`, `2` = `g`, `3` = `v`); bit `4`
  indicates a trailing offset; bit `8` indicates a trailing index value. For `s`, `p`, and `v`, the high 4 bits hold the
  slot/value number if below `15`, or `15` when the number follows.
- `b` and `w` carry their element count in 1 byte.
- `T` carries the 1-byte floating-point flag followed by raw assembly lines ending at `=\n`.

Every binary item is at most 340 bytes (`X_LONGEST`), allowing `irin.c` to keep each item contiguous in its input
buffer.
