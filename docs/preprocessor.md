# The preprocessor

`kcpp` is the preprocessor of `kb11cc`. It has the options and the output of `/lib/cpp` of 2.11BSD, so it can also take the place
of this program. It has the rules of the C of 1999.

## Options

`kcpp [OPTION...] [FILE [OUTPUT]]` reads the standard input and writes the standard output if there is no file, or if the name is
`-`.

| Option | Meaning |
|---|---|
| `-D NAME`, `-D NAME=TEXT`, `-U NAME` | Define a macro, or remove one, in the order of the command |
| `-I DIRECTORY`, `-S DIRECTORY` | Search headers in this directory. The directories of `-S` come after those of `-I`, and `/usr/include` is the last one, but only on 2.11BSD |
| `-i FILE` | Read this file first |
| `-P` | No lines with the name of the file and the number of the line |
| `-C` | Keep the comments |
| `-A` | In a file for the assembler: a line with `#` and an unknown word is no error |
| `-E` | A warning makes the exit code 1 |
| `-M` | The headers that the file needs, for `make` |
| `-dM` | All macros at the end |
| `-t` | The old rules (below) |

`pdp11`, `unix`, `BSD2_11`, `__pdp11__` and `__BSD2_11__` are 1.

## The language

It has the rules of C99, and:

- `, ##__VA_ARGS__` and `__VA_OPT__` for variable arguments, and names for them (`#define f(args...)`).
- `__has_include`, `#elifdef`, `#elifndef`, `#warning` and `__COUNTER__`.
- Lines with `#` between the arguments of a macro.
- Text behind `#else` and `#endif`, and a second `#else`, because programs of 2.11BSD have them.

The numbers of an `#if` have 32 bits. There are no trigraphs.

There is no blank between a number and a point that come from different macros. The assembler needs this for `42.`.

With `-t`, the rules are those of before C89: a macro replaces its parameters also in strings and character constants, a comment
between two names in a macro makes one name of them, and `#` and `##` in a macro have no meaning. `kb11cc -trad` does not use
`-t`, because the `cc` of 2.11BSD does not use it.

## Differences to `/lib/cpp`

`/lib/cpp` of 2.11BSD, patch level 500, is the preprocessor of the Portable C Compiler. It has these errors **[measured]**
(2026-12-31), and `kcpp` does not have them:

- `, ##__VA_ARGS__` ends the program with a signal.
- An `#ifdef` between the arguments of a macro removes the lines behind it.
- The number of a `#line` is that of the line after the next one.
- In `sys/uipc_mbuf.c`, the string `"m_more"` in a macro becomes `"more"`.

If a call of a macro has more than one line, the text behind it is in the line of its `)`.

## Design

- **The text stays in the buffer of the file.** The reader looks for names, comments and strings there. Text without a macro
  goes to the output at once, not one character at a time.
- **A macro is a new source of text** on top of the file. A name in it that is the macro itself gets a mark, so that it stays as
  it is, also later.
- **All macros are in the memory.** This is sufficient for all files of `/usr/src` that `/lib/cpp` can read **[measured]**
  (2026-12-31). The largest one has 1133 macros with 26 KB of text.
- **Tokens of different macros do not become one token.** A mark between them becomes a blank, but only if it is necessary.

**[measured]** 2026-12-31, instructions on 2.11BSD:

| File | `/lib/cpp` | `kcpp` from `cc -O` | `kcpp` from `kb11cc -O -lto` |
|---|---|---|---|
| `sel.c` of `kb11cc` | 11.12 million | 2.71 million | 2.30 million |
| `ra.c` of `kb11cc` | 8.64 million | 2.22 million | 1.88 million |
| `sys/init_main.c` of the kernel | 2.28 million | 0.81 million | 0.67 million |

## Test

`make check` compares the tokens and their lines with those of the C compiler of the host, for the examples of the standard
(6.10.3.5) and for random macros. The version on 2.11BSD must give the same output as that of the host.
`make system-pdp11` of NeoPDP builds all programs of 2.11BSD with `kcpp` in the place of `/lib/cpp`.

## Known issues

- **`__has_include` argument handling.** `primary()` in `src/kcpp.c` reads the argument after macro expansion, so three edge
  cases fail:
  - If a macro supplies the header name (for example `#define H <stdio.h>`), `__has_include` does not strip internal `EDGE`
    and `PAINT` markers. Unlike `#include`, the file search then fails.
  - If a path inside `<...>` contains a defined macro name (such as `unix` or `pdp11`), `expandline()` expands it before
    `__has_include` reads the path.
  - If the argument does not start with `"` or `<`, `__has_include` reports no error and searches from its second character.
