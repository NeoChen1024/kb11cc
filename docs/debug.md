# The tables for a debugger

With `-g`, `kb11cc` gives a program a table of the lines of its source, and one of its types, for a debugger. The text and the data of
the program are the same as without `-g`, for each level of the optimization.

`kld` writes the tables into a file of its own, `PROGRAM.kdbg`. `strip` and `install -s` remove all that is behind the text and the data
of a program, and most Makefiles of 2.11BSD use one of them. So the installed program has its usual size, and the tables stay
where the program was built.

## What a line means

- An instruction has the line at which its statement starts. The step and the second test of a loop have the line of the loop. The
  end of a function has the line of its last `}`.
- A small function in the place of its call has the line of this call.
- If the optimizer moves an instruction in front of another one, it gets the line of that one.
- If two places of a function end with the same code, only one of them stays (`tails.c`). The other place jumps to it, so this code
  has the line of the first one.
- A few instructions behind a label can have the line of the instructions before it.
- An instruction can have no line: the code in assembly, the thunks of overlays, and a line above 16383.
- A function can have the lines of a maximum of four files. `yacc` writes the lines of the grammar into `yyparse`.
- The optimizer has room for 255 changes of the line in a function, or in a piece of a large one. The rest has the last of these lines.

The names of the files are those of the command and of `#include`, so a path can start at the directory of the compiler.

## The way through the passes

| Pass | What it does |
|---|---|
| `k1 -g` | Writes `ln` before each statement, `f` behind a function, and the types as `ty` ([`ir.md`](ir.md)). For `-O0`, it gets `-g0` and writes `pl` for each variable of a function |
| `k2`, `k4` | Keep the lines of a function in a list, and with each instruction its place in this list. So the limits of the passes and their output do not change |
| `k3` | Writes the comments `/#LINE`, `/#"FILE"` and `/#TYPE`. `as` skips them. It knows the places of the variables with `-O0` |
| `kas -g` | Makes the tables of an object from these comments |
| `klto` | Copies `ln` and `f` with a function, so `-lto` keeps the lines. It leaves out the types: `kld` takes them from the first form of the objects |
| `kld` | Collects the tables. With `-r`, they stay behind the names of the new object. With `-r` and overlays there is no table. It gives a structure of the headers to a program only one time |

## The files

All words are those of the PDP-11: the low byte comes first. A long has its high word first. `PROGRAM.kdbg` starts with 16 bytes:

| Bytes | Meaning |
|---|---|
| 0 to 3 | `kdbg` |
| 4, 5 | The version of the format, 1 |
| 6 to 11 | The sizes of the text, the data and the bss, as in the head of the program |
| 12 to 15 | The sum of all words of the text and of the overlays, as a long. A debugger uses it to see if the file belongs to the program |

Then the parts come. An object has the same parts behind the names of its symbols. A part starts with 8 bytes, at an even distance from
the start of the file. A debugger must skip a part with another name.

| Bytes | Meaning |
|---|---|
| 0 to 3 | `klin` for lines, `klty` for types |
| 4 to 7 | The number of the bytes that follow, as a long |

### The lines

There is one part for each object with lines. It has these bytes:

| Bytes | Meaning |
|---|---|
| 0, 1 | The number of the overlay, or 0. In an object it is 0 |
| 2, 3 | The address of the text of the object. In an object from `kas` it is 0 |
| From 4 on | The lines |

The lines are bytes with a code. They change two numbers, which are 0 at the start: an address relative to the text of the object,
and a line.

| Code | Meaning |
|---|---|
| 0 | Nothing |
| 1 | The new address and the new line follow, each as a word |
| 2 | The end of a function. Its address follows as a word. The line becomes 0 |
| 3 | The name of a file of the function that has just ended, up to a byte 0. If there is none, the files are those of the function before |
| 16 to 255 | (code - 16) / 10 words are added to the address, and (code - 16) % 10 - 3 to the line |

After each of the codes 1 and 16 to 255, the instructions from the address on have the line. A line has 14 bits. The two bits above
it are the number of the file: 0 for the first name behind the function.

### The types

There is one part for each object, in the order of the objects. It is text. Each line starts with a letter, and all numbers are decimal:

| Line | Meaning |
|---|---|
| `fNAME TYPE` | A function with the type of its result. The lines up to the next `f` or `e` belong to it |
| `aPLACE NAME TYPE` | An argument, with its distance from the first one in bytes. The first one is at 4(r5) |
| `lPLACE NAME TYPE` | A variable of the function, with its distance from r5. Only with `-O0` |
| `sSIZE HASH NAME`, `uSIZE HASH NAME` | A structure, or a union. Its members follow. HASH is a number from the text of the members |
| `mPLACE NAME TYPE` | A member. A bit field has `PLACE:LOW:BITS`: the place of its word, its lowest bit and the number of its bits |
| `e` | The end of the functions. What follows is of the complete file |
| `vNAME TYPE` | A variable that other objects can see |
| `wNAME TYPE` | A static variable outside of a function |
| Empty | Nothing. It makes the size of the part even |

`NAME` is that of the source, without the `_` of the linker. A type has these characters, the outer type first:

| Characters | Type |
|---|---|
| `c` `h` `i` `l` | `char`, `short`, `int`, `long`. The unsigned ones are `C` `H` `I` `L` |
| `f` `d` `v` | `float`, `double`, `void` |
| `*T` | A pointer to T |
| `[N;T` | An array of N elements. N is 0 if the size is not known |
| `(T` | A function with the result T |
| `SNAME`, `UNAME` | The structure or the union with this name |
| `{`, `<` | A structure or a union without a name. Its members are in the next lines, up to a line `}` |

A table has a structure if the file uses one of its members, or if a type of the table needs it, also through a pointer. If the
contents of a structure are not known in the file, only its name is there.

More than one structure can have the same name. For example, most functions for system calls of the kernel have a `struct a` of their
own. A debugger must look for a name in this order:

1. The function, if the type is from there.
2. The object of the function or the variable with which the search started. This is the same object for all members and pointers.
3. The first one with this name in the file.

`kld` leaves out a structure or a variable of a file only if it is the same as the first one with its name. So this order always finds
the right one. If a function has two blocks with different structures of the same name, both are in the table, and a debugger cannot
know which one is meant.

These things are not in the table:

- **The names of `typedef` and `enum`:** the compiler puts their types in their place.
- **The names of macros:** for example, `p_addr` of the kernel is `p_un.p_alive.P_addr`.
- **Static variables in a function:** they have no name in the program.
- **Variables of a function with the optimizer:** they can be in more than one place.

With `-lto`, a static function or variable can have a number behind its name in the program (`NAME.N`), and the first arguments of a
function can be in registers. The table does not know this.
