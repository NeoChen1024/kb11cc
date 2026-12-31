# The lines of the source

With `-g`, `kb11cc` gives a program a table of the lines of its source, for a debugger. The text and the data of the program are the
same as without `-g`, for each level of the optimization.

`kld` writes the table into a file of its own, `PROGRAM.kdbg`. `strip` and `install -s` remove all that is behind the text and the data
of a program, and most Makefiles of 2.11BSD use one of them. So the installed program has its usual size, and the table stays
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
| `k1 -g` | Writes `ln` before each statement, and `f` behind a function ([`ir.md`](ir.md)) |
| `k2`, `k4` | Keep the lines of a function in a list, and with each instruction its place in this list. So the limits of the passes and their output do not change |
| `k3` | Writes the comments `/#LINE` and `/#"FILE"`. `as` skips them |
| `kas -g` | Makes the table of an object from these comments |
| `klto` | Copies `ln` and `f` with a function, so `-lto` keeps the lines |
| `kld` | Collects the tables. With `-r`, they stay behind the names of the new object. With `-r` and overlays there is no table |

## The files

All words are those of the PDP-11: the low byte comes first. A long has its high word first. `PROGRAM.kdbg` starts with 16 bytes:

| Bytes | Meaning |
|---|---|
| 0 to 3 | `kdbg` |
| 4, 5 | The version of the format, 1 |
| 6 to 11 | The sizes of the text, the data and the bss, as in the head of the program |
| 12 to 15 | The sum of all words of the text and of the overlays, as a long. A debugger uses it to see if the file belongs to the program |

Then there is one part for each object with lines. An object has the same part behind the names of its symbols:

| Bytes | Meaning |
|---|---|
| 0 to 3 | `klin` |
| 4 to 7 | The number of the bytes that follow, as a long |
| 8, 9 | The number of the overlay, or 0. In an object it is 0 |
| 10, 11 | The address of the text of the object. In an object from `kas` it is 0 |
| From 12 on | The lines |

A part starts at an even distance from the start of the file. A debugger must skip a part with another name.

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
