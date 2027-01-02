# The preprocessor (`kcpp`)

`kcpp` is the C99 preprocessor of `kb11cc`. It matches the command-line options and output format of 2.11BSD `/lib/cpp`
and can replace it directly.

## Options

`kcpp [OPTION...] [FILE [OUTPUT]]` reads standard input and writes standard output when files are omitted or given as
`-`.

| Option | Meaning |
|---|---|
| `-D NAME`, `-D NAME=TEXT`, `-U NAME` | Define or undefine a macro in command-line order |
| `-I DIRECTORY`, `-S DIRECTORY` | Add a header search directory. `-S` directories follow `-I` directories; on 2.11BSD, `/usr/include` is searched last |
| `-i FILE` | Include `FILE` before the main input |
| `-P` | Omit `# line "file"` line markers |
| `-C` | Preserve comments |
| `-A` | Assembler mode: ignore lines starting with `#` followed by an unknown directive |
| `-E` | Exit with status 1 if any warning occurs |
| `-M` | Emit `make` header dependencies |
| `-dM` | Print all macro definitions at the end of preprocessing |
| `-t` | Enable pre-C89 traditional mode (see below) |

Predefined macros set to `1`: `pdp11`, `unix`, `BSD2_11`, `__pdp11__`, and `__BSD2_11__`.

## Language support

`kcpp` implements C99 preprocessing plus:

- Variadic extensions: `, ##__VA_ARGS__`, `__VA_OPT__`, and named variadic parameters (`#define f(args...)`).
- `__has_include`, `#elifdef`, `#elifndef`, `#warning`, and `__COUNTER__`.
- `#` directives inside macro argument lists.
- Trailing tokens after `#else` and `#endif`, and duplicate `#else` branches, for 2.11BSD compatibility.

`#if` expressions evaluate in 32 bits. Trigraphs are not implemented.

No space is inserted between a numeric token and a `.` from separate macros, because PDP-11 assembly relies on `42.`
for decimal constants.

With `-t`, `kcpp` uses pre-C89 rules: macro parameters expand inside strings and character constants, comments between
identifiers paste tokens, and `#`/`##` have no special meaning. `kb11cc -trad` does not pass `-t`, because 2.11BSD
`cc` does not use those rules.

## Differences from `/lib/cpp`

2.11BSD `/lib/cpp` (patch level 500, from PCC) has four bugs **[measured]** (2026-12-31) that `kcpp` fixes:

- `, ##__VA_ARGS__` terminates with a signal.
- An `#ifdef` inside a macro argument list drops subsequent lines.
- `#line` sets the line number one line too late.
- In `sys/uipc_mbuf.c`, the string literal `"m_more"` inside a macro turns into `"more"`.

When a macro invocation spans multiple lines, tokens following its closing `)` remain on the line of that `)`.

## Design

- **Zero-copy input scanning:** the scanner searches directly in the file buffer for identifiers, comments, and strings,
  writing macro-free spans straight to the output buffer.
- **Layered macro sources:** each macro expansion pushes a text source onto the input stack. Recursive references to an
  active macro are painted so they stay unexpanded even after rescanning.
- **Macro table:** the first 24 KiB of macros stay in memory. The name and the body of a later macro are one text in a
  table of libtmpmem ([`tmpmem.md`](tmpmem.md)), and memory keeps 8 bytes for it. A nested expansion can take the frame of
  such a body. So `kcpp` copies the body of an object-like macro to the work area before it reads it, and it finds the body
  of a function-like macro again after it expands an argument.
- **Size of the table:** 2484 C files of 2.11BSD `/usr/src` and the kernel preprocess without an error. 19 of them have more
  than 24 KiB of macros **[estimate]** (2027-01-02; sizes of the 2.11BSD records, counted by a host `kcpp`). The largest,
  `rwhod.c`, defines 1137 macros in 32736 bytes. On 2.11BSD, `kcpp` reads 2325 generated macros like
  `#define MACRO_NAME_00000 (0 + 0x1234)`. Before the table, it stopped at 1112 **[measured]** (2027-01-02).
- **Token separation:** edge markers between distinct macro expansions emit a space only when adjacent tokens would
  otherwise merge.

**[measured]** 2026-12-31, instructions executed on 2.11BSD:

| File | `/lib/cpp` | `kcpp` (`cc -O`) | `kcpp` (`kb11cc -O -lto`) |
|---|---|---|---|
| `kb11cc` `src/sel.c` | 11.12 million | 2.71 million | 2.30 million |
| `kb11cc` `src/ra.c` | 8.64 million | 2.22 million | 1.88 million |
| Kernel `sys/init_main.c` | 2.28 million | 0.81 million | 0.67 million |

## Verification

`make check` compares preprocessed tokens and line numbers against the host C compiler across C99 standard examples
(6.10.3.5) and random macro tests. It also verifies identical output between host and 2.11BSD builds.
`make system-pdp11` in NeoPDP builds all 2.11BSD programs with `kcpp` replacing `/lib/cpp`.
