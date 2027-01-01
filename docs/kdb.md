# kdb

`kdb` is a source-level debugger for user programs on 2.11BSD. It can also show the running kernel. It uses `ptrace(2)`, the symbol
table of the program, and the line and type tables that `kb11cc -g` writes into `PROGRAM.kdbg` ([debug.md](debug.md)).

```
kdb [-s DIRECTORY]... PROGRAM [CORE]
kdb [-s DIRECTORY]... -k [KERNEL]
```

`-s` adds a directory in which `kdb` looks for the source files. With `CORE`, `kdb` shows the state of a program that ended with a
core dump (`PROGRAM.core` on 2.11BSD). `-k` is for the kernel ("The running kernel").

```
$ kb11cc -g -O0 -o sum sum.c
$ kdb sum
kdb> b add if n == 4
breakpoint 1: _add+4  sum.c:5 if n == 4
kdb> run
breakpoint 1
_add+4  sum.c:5
     5	{
kdb> bt
>0  000120  _add+4(n=4, to=0177554)  sum.c:5
#1  000450  _main+212()  sum.c:15
#2  000104  start+104()
kdb> p *to
8
kdb> p counts
{5, 3, 4}
kdb> f
_main+212  sum.c:15
    15			add(counts[i], &sum);
r0 = 000014 (12)
```

## Commands

The start of a name is sufficient if no other command starts with it. An empty line repeats `step`, `next`, `stepi`, `nexti`,
`list`, and `x`. A line that starts with `#` is a comment.

| Command | Short | Meaning |
|---|---|---|
| `run [ARGUMENT...]` | | Starts the program through `/bin/sh`, so `<`, `>`, and wildcards work. Without arguments, it uses those of the last `run` |
| `continue [SIGNAL]` | `c` | Runs to the next stop. The signal that stopped the program goes to it. `c 0` drops it, and another number replaces it |
| `step [N]` | `s` | Runs until the source line changes. It enters functions that have lines, and runs over the others |
| `next [N]` | `n` | The same, but runs over all calls |
| `stepi [N]`, `nexti [N]` | `si`, `ni` | One instruction. `nexti` runs over calls |
| `finish` | `f` | Runs to the end of the function and shows `r0` |
| `break [WHERE [if CONDITION]]` | `b` | Sets a breakpoint, or shows all of them |
| `tbreak WHERE [if CONDITION]` | `tb` | A breakpoint that stops one time |
| `delete [N]`, `off N`, `on N` | | Removes breakpoint `N` (or all), disables it, or enables it |
| `bt [PID]` | | Shows the calls with their arguments. `PID` is for `kdb -k` |
| `ps` | | `kdb -k`: shows the processes |
| `frame [N]` | | Takes the names in expressions from call `N` of `bt` |
| `print [/F] [EXPRESSION]` | `p` | Shows a value, or all arguments and variables. `/o`, `/d`, `/x`, and `/c` select the format |
| `what EXPRESSION` | | Shows the type, and for a structure its members with their offsets |
| `list [WHERE]` | `l` | Shows the source |
| `x ADDRESS [N]` | | Shows `N` words in octal (default: 8) |
| `regs` | `r` | Shows the registers |
| `source DIRECTORY` | | The same as `-s` |
| `kill` | | Ends the program |
| `help`, `quit` | `?`, `q` | |

If a condition has no value, for example because of a wrong name, `kdb` says so and stops there.

`WHERE` is `FUNCTION`, `FUNCTION+OCTAL`, `FILE:LINE`, `LINE`, or `*ADDRESS`. A breakpoint at a function with a frame is behind the
call of `csv`, so that the arguments and variables are in place.

In code without lines, `step` and `next` do one instruction. If a signal stopped the program, the next `step` or `next` first runs
the handler of the signal. Breakpoints in the handler work.

An interrupt from the terminal stops the program and not `kdb`. It also ends a long step.

## Expressions

Expressions use C syntax and types. `kdb` only reads: assignments, `++`, `--`, `&&`, `||`, `?:`, and calls are not available.

* Names are looked up in the arguments and variables of the function, then in the symbols of the program, then in the registers
  (`r0` to `r5`, `sp`, `pc`, `ps`).
* Casts, `sizeof`, `->`, `.`, `[]`, unary `*`, `&`, `-`, `~`, and `!`, and the arithmetic, shift, comparison, and bit operators work
  on integers with the C conversions. Floating-point values can only be shown or cast. A function in an overlay has the address
  of its thunk, as in the program.
* `.` and `->` also find a member inside a nested structure or union, because the macros that hide such paths are not in the table.
* Signed values are decimal. Unsigned values and addresses are octal. Pointers also show the string or the symbol there.
* An array shows up to 64 elements, a string up to 200 characters, and structures nest up to 6 levels.

## The running kernel

`kdb -k` reads the kernel through `/dev/kmem` and `/dev/mem`. `KERNEL` is the file that runs (default: `/unix`), and its table
`KERNEL.kdbg` comes from a build with `kb11cc -g`. `kdb` compares the text `version` of both.

* `p`, `what`, `x`, and `list` work as for a program. For example, `p proc[3]` shows an entry of the table of the processes.
* `ps` shows the processes, and where each one waits. `>` is before `kdb` itself.
* `bt PID` shows the calls in the kernel of a process that waits. `frame`, `p`, `regs`, and the user structure `u` are then those of
  this process.
* `kdb` does not read the registers of devices, because this can change them.
* The kernel continues while `kdb` reads, so the values of one structure can be from different moments.

`root` and the group `kmem` can read these two devices.

## Optimized programs

* `kb11cc` writes the places of local variables only with `-O0` and without `-lto`.
* With `-O`, a function can be in the place of its call, and with `-lto` each function with only one call. Then `bt` does not
  show it, and a breakpoint at its name does not stop there. `-ninl` prevents this.
* Arguments are read from the stack. With the optimizer, a changed argument can be in a register, and the stack keeps the old value.
* With `-lto`, arguments can arrive in `r0` and `r1`. They are known only at the first instruction of the function. After it,
  `bt` shows `?`.
* A function without a table shows its arguments as octal words. The caller's code gives their number, which can be one too large.

## How it works

| File | Contents |
|---|---|
| `src/kdb.h`, `kdb.c` | The commands |
| `src/dbfile.c` | The symbols and the text of the program, overlays, and overlay thunks |
| `src/dblines.c` | The line table and the source |
| `src/dbtypes.c` | The type table |
| `src/dbproc.c` | The process or its core: `ptrace`, breakpoints, and steps |
| `src/dbkern.c` | The running kernel and its processes |
| `src/dbcalls.c` | The calls |
| `src/dbexpr.c` | Expressions and the text of values |

* **Tables:** `kdb` reads names, lines, and types from the files for each command. Only the values of the symbols, one byte of a
  hash for each name, and the list of the parts are in the memory.
* **Calls:** functions of `kb11cc -priv` and `-lto` can have no frame. `kdb` walks the instructions from the start of the function to
  the program counter and follows the stack pointer, so it finds the return address without a frame or an unwind table. For a
  signal handler, it continues at the context that `sigtramp` has.
* **Overlays:** `u_ovdata.uo_curov` in the user structure gives the current overlay. `kdb` maps the overlay of a breakpoint before it
  writes there, and takes the function behind a thunk as the target of a call.
* **Steps:** `next` and `finish` set a temporary breakpoint at the return address and check the stack pointer, so that recursion does
  not stop them early.

## Limits

* `ptrace` of 2.11BSD needs a program text that no other process runs at that time.
* Child processes of the program run without `kdb`. A breakpoint in the text that they share ends them.
* `kdb` has no disassembler and does not write to the program.
* `kdb -k` does not show the part of the kernel for the network (`/netnix`), which runs in the supervisor mode.
