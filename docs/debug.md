# Debug tables (`-g`)

With `-g`, `kb11cc` generates source-line and C-type tables for a debugger without altering the text or data of the
program at any optimization level.

`kld` writes these tables into a separate file, `PROGRAM.kdbg`. Most 2.11BSD Makefiles install binaries with `strip` or
`install -s`, which discard everything after the symbol string table. A separate file keeps installed binaries at their
normal size while preserving full debug data in the build directory.

## Line mapping semantics

- Each instruction carries the starting line of its statement. Loop step expressions and duplicated bottom tests carry
  the line of the loop header. Function epilogues carry the line of the closing `}`.
- Inlined calls carry the line of the call site.
- If the optimizer hoists or moves an instruction before another, it inherits the target instruction's line.
- When tail merging (`tails.c`) shares a common block suffix, the shared instructions keep the line of the first block.
- A few instructions immediately after a label may keep the preceding line.
- Assembly code, overlay thunks, and source lines above 16383 have no line entry.
- A single function supports up to four source files (for example, `yacc` `#line` directives inside `yyparse`).
- `k2` tracks up to 255 line transitions per function or piece; any remaining instructions keep the 255th line.

File names come directly from command-line arguments and `#include` paths, so they may be relative to the compiler's
working directory.

## Pipeline

| Pass | Role |
|---|---|
| `k1 -g` | Emits `ln` before each statement, `f` after each function, and `ty` lines for types ([`ir.md`](ir.md)). Under `-O0` without `-lto`, receives `-g0` and also emits `pl` records for local variable slots |
| `k2`, `k4` | Store per-function line numbers in a side table indexed from each instruction, keeping pass memory limits and generated code unchanged |
| `k3` | Formats `/#LINE`, `/#"FILE"`, `/#rWORDS`, and `/#TYPE` assembly comments (ignored by `/bin/as`), and resolves `-O0` local variable frame offsets |
| `kas -g` | Parses those comments into the object's `klin` and `klty` trailing sections |
| `klto` | Preserves `ln` and `f` items across LTO units. Omits `ty` items; `kld` reads `klty` from the original object files, and `kld -U` copies it into the first unit |
| `kld` | Collects `klin` and `klty` into `PROGRAM.kdbg`, deduplicating identical header structures. With `-r`, appends them after the symbol table of the relocatable output (omitted for `-r` with overlays) |

## File format

Words are little-endian PDP-11 16-bit values; 32-bit longs store the high word first. `PROGRAM.kdbg` begins with a
16-byte header:

| Bytes | Meaning |
|---|---|
| 0 to 3 | Magic `kdbg` |
| 4 to 5 | Format version (`1`) |
| 6 to 11 | `text`, `data`, and `bss` sizes from the executable header |
| 12 to 15 | 32-bit sum of all 16-bit words across the base text and all overlays, used by debuggers to detect mismatched files |

Parts follow immediately. Relocatable objects store the same parts after their symbol string table. Each part starts at
an even file offset with an 8-byte header; debuggers must skip unrecognized part types:

| Bytes | Meaning |
|---|---|
| 0 to 3 | Part type: `klin` (lines) or `klty` (types) |
| 4 to 7 | Payload length in bytes (32-bit long) |

### Line table (`klin`)

Each object with line data contributes one `klin` part:

| Bytes | Meaning |
|---|---|
| 0 to 1 | Overlay number (`0` for base text and unlinked objects) |
| 2 to 3 | Base text address of the object (`0` in unlinked objects from `kas`) |
| 4 onward | Encoded line-program bytes |

The line program maintains two state variables initialized to `0`: an address offset relative to the object's text base,
and a packed line value.

| Byte code | Meaning |
|---|---|
| `0` | No operation (padding) |
| `1` | Followed by two 16-bit words: new address offset and new packed line value |
| `2` | End of function; followed by one 16-bit word giving its end address offset. Resets line to `0` |
| `5`, `6` | `1` or `2` words of the arguments of the next function come in `r0` and `r1` (`-lto`). The parameter offsets in `klty` then start that many words before the first stack argument. Comes before the first line of the function |
| `3` | NUL-terminated source file name for the function that just ended. If none follow `2`, the function reuses the previous function's file list |
| `16` to `255` | Adds `(code - 16) / 10` words to the address offset and `(code - 16) % 10 - 3` to the line |

Codes `1` and `16` to `255` apply the resulting line to instructions starting at the new address. The low 14 bits hold
the line number, and the top 2 bits select the file index (`0` for the first `3` entry after the function).

### Type table (`klty`)

Each object contributes one `klty` part in link order. The payload is newline-delimited ASCII text with decimal numbers:

| Line | Meaning |
|---|---|
| `fNAME TYPE` | Function with return `TYPE`. Subsequent lines up to the next `f` or `e` belong to this function |
| `aPLACE NAME TYPE` | Function parameter at byte offset `PLACE` from the first parameter (`4(r5)`) |
| `lPLACE NAME TYPE` | Local variable at signed byte offset `PLACE` relative to `r5` (`-O0` without `-lto` only) |
| `sSIZE HASH NAME`, `uSIZE HASH NAME` | `struct` or `union` definition of `SIZE` bytes; member lines follow. `HASH` hashes the member text |
| `mPLACE NAME TYPE` | Member at byte offset `PLACE`. Bit fields use `PLACE:LOW:BITS` (word offset, lowest bit, bit width) |
| `e` | End of function records; file-level declarations follow |
| `vNAME TYPE` | External variable |
| `wNAME TYPE` | File-scope `static` variable |
| Empty line | Padding to keep the part length even |

`NAME` is the C identifier without the linker's leading `_`. Type strings are prefix-encoded (outermost modifier first):

| Syntax | Type |
|---|---|
| `c` `h` `i` `l` | Signed `char`, `short`, `int`, `long` (`C` `H` `I` `L` for unsigned) |
| `f` `d` `v` | `float`, `double`, `void` |
| `*T` | Pointer to `T` |
| `[N;T` | Array of `N` elements (`0` if unsized) |
| `(T` | Function returning `T` |
| `SNAME`, `UNAME` | Named `struct` or `union` |
| `{`, `<` | Anonymous `struct` or `union`; its member lines follow up to a line containing `}` |

An object's table includes a structure or union if the file accesses one of its members or references it from any
recorded type (including through a pointer). Incomplete forward declarations appear only by tag name.

#### Tag lookup and deduplication

Different objects or functions can define distinct structures under the same tag (for example, dozens of 2.11BSD
system-call handlers define their own `struct a`). Debuggers resolve a tag in this order:

1. The enclosing function, if the type lookup starts inside a function.
2. The object defining the function or variable that started the lookup (kept fixed while following members and
   pointers).
3. The first definition with that tag in `PROGRAM.kdbg`.

`kld` omits a file-scope structure or external variable only when it matches the first definition with the same name in
the file, preserving the lookup order above. If two blocks inside the same function define different structures with
the same tag, both appear in the table and a debugger cannot distinguish them.

#### Omissions and `-lto` notes

The type table intentionally omits:

- **`typedef` and `enum` names:** replaced with their underlying types by `k1`.
- **Preprocessor macros:** for example, kernel field aliases such as `p_addr` (`p_un.p_alive.P_addr`).
- **Function-local `static` variables:** they have no symbol-table name in the linked binary.
- **Optimized local variables (`-O`):** variables can move across registers and stack slots.

Under `-lto`, `klto` may rename `static` functions or variables to `NAME.N` and pass leading arguments in registers;
the type table reflects the original pre-LTO names and stack signatures.
