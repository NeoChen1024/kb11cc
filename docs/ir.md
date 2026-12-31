# The files between the passes

`k1` writes such a file. `k2` changes it. `k4` replaces functions by their text for the assembler, and `k3` reads the rest.

The files are binary ("The bytes"). `build/irtext <FILE` prints one as text, and this document uses the text. Each line has one
item, and its first word is the name of the item. Numbers are decimal.

## Names and addresses

- A symbol is a name of C, or `.` and a number for an object that only this file has.
- `klto` puts the byte 1 or 2 before the name of a function that has so many words of its arguments in `r0` and `r1`. `irtext`
  prints it as `/1` or `/2` behind the name. The other arguments are on the stack, as if the first ones did not exist.
- `L` in the tables is the number of a label in a function, `v` the number of a value.
- An address `A` is one word: a base and an optional distance, for example `s3+4`.

| Base | Meaning |
|---|---|
| `s` and a number | A variable of the function (`l`) |
| `p` and a number | The arguments: byte n after the first one |
| `g` and a symbol | An object or a function |
| `v` and a number | The address is a value |
| `gSYMBOL+N:v` and a number | The sum of the symbol, the distance and the value. Only `k2` writes it |

The front end defines each value once, and each use comes after it on every way through the function. Variables of the
program are in slots. The optimizer moves them into values.

Behind `k2`, a value that comes from more than one way through the function has a definition with `mv` on each way.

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
| `y SYMBOL` | Another unit of the program sees the symbol, but it does not need the ABI of `cc`. Only `klto` writes it |
| `C SYMBOL SIZE` | An object without a value at the start, which other files can have too |
| `B SYMBOL SIZE` | An object of zeros |
| `D SYMBOL` | An object with the contents of the next lines |
| `b N...`, `w N...` | Bytes, words |
| `a SYMBOL N` | An address: the symbol plus N |
| `z N` | N bytes of zeros |
| `F SYMBOL` | A function up to `E` |
| `T N` | The text of a function for the assembler, from `k4`, up to a line with only `=`. N is 1 if the function needs the floating point. A line `=N` in it gives the number of loops around the next lines, and a line `/#N` is as `ln` |
| `f NAME` | Behind a function, with `-g`: a file of its lines. The first one has the number 0 |
| `ty TEXT` | With `-g`: a line of the table of the types ([`debug.md`](debug.md)) |
| `pl N TEXT` | With `-O0` and `-g`, in a function: the name and the type of the variable in slot N. Only for `k3` |

## Items of a function

| Item | Meaning |
|---|---|
| `l N SIZE TYPE` | Slot N. Only in a function in pieces: `a` behind it if the program uses the address, or the number of its register |
| `: L` | A label |
| `cw v N`, `cl v N`, `cd v N N N N` | A constant; for `cd`, the four words of the number |
| `la v A` | The value is the address |
| `Lb`, `Lu`, `Lw`, `Ll`, `Lf`, `Ld`, each `v A` | Load |
| `Sb`, `Sw`, `Sl`, `Sf`, `Sd`, each `A v` | Store |
| `mc A A N` | Copy N bytes to the first address |
| `mz A N` | Clear N bytes |
| `add sub mul div rem and or xor shl shr`, each `TYPE v v v` | The result is the first value. The count of a shift is a `w` |
| `hsb v v v` | Half of the difference, with its carry: the first step of a distance of pointers |
| `udv urm usr` | The same without sign |
| `neg com`, each `TYPE v v` | |
| `mv TYPE v v` | The first value becomes the same as the second one (`k2`) |
| `wml l v v v` | The product of two `w` with sign as an `l` (`k2`) |
| `cv HOW v v` | A conversion (below) |
| `br CONDITION TYPE v v L L` | To the first label if the condition is true, or to the second one |
| `jp L` | |
| `sw v L N`, then N times `k NUMBER L` | A switch, with the label for all other numbers |
| `ps TYPE v`, `pm A N` | Push an argument; the last argument comes first |
| `cg TYPE v NAME N`, `ci TYPE v v N` | Call a function, or the function at an address, with N bytes of arguments. TYPE is `v` without a result, and `m` gives the address of a structure |
| `rt TYPE v`, `rm A N` | Return a value, nothing (`rt v 0`), or a structure |
| `as TEXT` | A line for the assembler, from `asm()` |
| `ln LINE FILE` | With `-g`: the next instructions are of this line. FILE is the number of an `f` behind the function, and is not there if it is 0 ([`debug.md`](debug.md)). It is one number in the file: LINE + 16384 × FILE |
| `n DEPTH LOOPS` | From the front end, between two statements: the number of statements and of loops around this place. No value is in use here |

An access with `!` after its name is `volatile`.

### A function in pieces

`k2` divides a function that is too large (["Large functions"](design.md)). The `l` lines of the variables that more than one
piece uses come first. Then each piece has these lines, before its own `l` lines and its blocks:

| Item | Meaning |
|---|---|
| `P N A` | A piece with N entries. A is 1 if the program uses the address of an argument |
| `e PLACE L` | An entry: a jump to this place goes to the label. The first entry is the start of the piece |
| `jx PLACE` | A jump to a place in another piece |

The conditions are `eq ne lt le gt ge`, and without sign `lo ls hi hs`.

| Conversion | From | To |
|---|---|---|
| `bw`, `cw` | The low byte of a `w` | `w`, with sign or without |
| `wl`, `ul` | `w`, with sign or without | `l` |
| `lw` | `l` | `w` |
| `wd`, `ud`, `ld`, `nd` | `w`, `w` without sign, `l`, `l` without sign | `d` |
| `dw`, `du`, `dl`, `dn` | `d` | The same types |
| `df` | `d` | `d` with the bits of an `f` |

## The bytes

`src/irfile.h` has the codes. `src/irout.c` writes the files, and `src/irin.c` reads them.

- An item starts with one byte, its code. An instruction with a type has the number of the type (`w l d f b u v m`, from 0 on) in
  the low 3 bits of this byte. All other codes are 208 and larger.
- The operands follow in the order of the text. There is no length and no mark at the end of an item.
- A number `n` from -16 to 207 is the byte `n` + 16. A number up to 4095 has two bytes: 224 + `n` / 256, and the low byte. All
  others have the byte 240, the high byte and the low byte.
- A long constant is two such numbers, the high word first. The words of `cd`, and those of `w`, are words of the PDP-11.
- A symbol is its characters and a byte 0.
- An address starts with a byte. Its low 2 bits are the base: 0 `s`, 1 `p`, 2 `g`, 3 `v`. 4 is added if a distance follows, and
  8 if the number of a value follows. The high 4 bits are the number of the base if it is below 15, or 15 if it follows.
- `b` and `w` have the number of their bytes or words in one byte.
- `T` has the byte N, and then lines of text up to the line `=`.

An item has a maximum of 340 bytes, so that a reader always has it as a whole in its buffer.
