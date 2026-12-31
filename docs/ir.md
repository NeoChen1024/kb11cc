# The files between the passes

`k1` writes such a file, `k2` changes it, and `k3` reads it. Each line has one item, and its first word is the name of the
item. Numbers are decimal.

## Names and addresses

- A symbol is a name of C, or `.` and a number for an object that only this file has.
- `L` in the tables is the number of a label in a function, `v` the number of a value.
- An address `A` is one word: a base and an optional distance, for example `s3+4`.

| Base | Meaning |
|---|---|
| `s` and a number | A variable of the function (`l`) |
| `p` and a number | The arguments: byte n after the first one |
| `g` and a symbol | An object or a function |
| `v` and a number | The address is a value |

The front end defines each value once, and each use comes after it on every way through the function. Variables of the
program are in slots. The optimizer moves them into values.

## Types

| Letter | In a value | In the memory |
|---|---|---|
| `b`, `u` | | A byte, with sign and without |
| `w` | 16 bits, also a pointer | A word |
| `l` | 32 bits | Two words, the high one first |
| `f` | | A short floating point number |
| `d` | A long floating point number | The same |
| `m` | | A structure |

## Items of a file

| Item | Meaning |
|---|---|
| `x SYMBOL` | Other files see the symbol |
| `C SYMBOL SIZE` | An object without a value at the start, which other files can have too |
| `B SYMBOL SIZE` | An object of zeros |
| `D SYMBOL` | An object with the contents of the next lines |
| `b N...`, `w N...` | Bytes, words |
| `a SYMBOL N` | An address: the symbol plus N |
| `z N` | N bytes of zeros |
| `F SYMBOL` | A function up to `E` |

## Items of a function

| Item | Meaning |
|---|---|
| `l N SIZE TYPE` | Slot N |
| `: L` | A label |
| `cw v N`, `cl v N`, `cd v N N N N` | A constant; for `cd`, the four words of the number |
| `la v A` | The value is the address |
| `Lb`, `Lu`, `Lw`, `Ll`, `Lf`, `Ld`, each `v A` | Load |
| `Sb`, `Sw`, `Sl`, `Sf`, `Sd`, each `A v` | Store |
| `mc A A N` | Copy N bytes to the first address |
| `mz A N` | Clear N bytes |
| `add sub mul div rem and or xor shl shr`, each `TYPE v v v` | The result is the first value. The count of a shift is a `w` |
| `udv urm usr` | The same without sign |
| `neg com`, each `TYPE v v` | |
| `cv HOW v v` | A conversion (below) |
| `br CONDITION TYPE v v L L` | To the first label if the condition is true, or to the second one |
| `jp L` | |
| `sw v L N`, then N times `k NUMBER L` | A switch, with the label for all other numbers |
| `ps TYPE v`, `pm A N` | Push an argument; the last argument comes first |
| `cg TYPE v NAME N`, `ci TYPE v v N` | Call a function, or the function at an address, with N bytes of arguments. TYPE is `v` without a result, and `m` gives the address of a structure |
| `rt TYPE v`, `rm A N` | Return a value, nothing (`rt v 0`), or a structure |

An access with `!` after its name is `volatile`.

The conditions are `eq ne lt le gt ge`, and without sign `lo ls hi hs`.

| Conversion | From | To |
|---|---|---|
| `bw`, `cw` | The low byte of a `w` | `w`, with sign or without |
| `wl`, `ul` | `w`, with sign or without | `l` |
| `lw` | `l` | `w` |
| `wd`, `ud`, `ld`, `nd` | `w`, `w` without sign, `l`, `l` without sign | `d` |
| `dw`, `du`, `dl`, `dn` | `d` | The same types |
| `df` | `d` | `d` with the bits of an `f` |
