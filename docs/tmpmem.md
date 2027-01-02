# libtmpmem

libtmpmem gives a 2.11BSD program more memory than its 64 KiB of data. The program gives a buffer for some pages. The other
pages go to a file in `/tmp`. `k1` and `kas` keep the names of the later symbols of a large file in libtmpmem, and `k1` the
members of the structures ([`design.md`](design.md), [`assembler.md`](assembler.md)). `kld` and `klto` keep the names of the
symbols, `kld` the later symbols, and `klto` the places of the functions in the IR ([`linker.md`](linker.md)). `k2` keeps the
small functions of a file for their calls and the labels of a large function ([`design.md`](design.md)). `kcpp` keeps the later
macros of a file ([`preprocessor.md`](preprocessor.md)). Other programs can use it too, because `make install` installs
`libtmpmem.a` and `tmpmem.h`.

The library is C89 without `stdio` and `malloc`. The 2.11BSD `cc`, `kb11cc`, and a host compiler compile it. It has two objects:

| Object | Contents |
|---|---|
| `tmpmem.o` | Pages in a buffer of the program and in a file |
| `tmstr.o` | A table of texts on these pages |

A program that uses only the pages does not get the code of `tmstr.o`.

## Terms

| Term | Meaning |
|---|---|
| Pool | One `struct tmpmem`: its pages, its frames, and its file |
| Page | 2^k bytes of the memory of a pool. The pages have the numbers 0, 1, 2, and so on |
| Frame | The place of one page in the buffer of the program |
| File | The unlinked file in `/tmp` with the pages that are not in a frame |
| Text | A string in a `struct tmstr`, with a number of 16 bits |

## Pages (`tmpmem.o`)

`tmpmem_init(tm, buf, size, nframes)` starts a pool. `buf` has `nframes * size` bytes. `size` is a power of 2, from 1 to
16384 bytes (`TMPMEM_MAX_PAGE`), so `read` and `write` give an `int` of 16 bits. `nframes` is 1 to 32
(`TMPMEM_MAX_FRAMES`). For other values, the result is -1 and the pool has an error.

`tmpmem_get(tm, page, changes)` gives the address of a page. If `changes` is not 0, the program writes into the page.

- A page that the program did not write has zeros.
- If all page numbers are below `nframes`, page n is in frame n. Then there is no file.
- The first larger page number creates the file `/tmp/tmPID.N`. The library opens it with `O_EXCL`, unlinks it, and sets
  close-on-exec. Each pool of a process has its own file.
- With the file, a new page takes a frame without a page. If all frames have a page, it takes the least recently used frame.
- The library writes a page to the file only if the program changed it. It reads a page only if the file has data for it.

The results of the last `nframes` calls of `tmpmem_get` stay valid together. With 2 frames, the program can use two pages at the
same time. This rule is also true for the call that creates the file.

`tmpmem_discard(tm, first)` forgets page `first` and all pages after it. The library writes none of them to the file, and they
have zeros again. If the file has data for these pages, `ftruncate` makes the file shorter.

`tmpmem_close(tm)` closes the file. After it, only `tmpmem_init` can start the pool again.

### Order of use

Each frame keeps the value of a clock of 16 bits at its last use. Each call of `tmpmem_get` adds 1 to the clock. At 0xFFFF
(`TMPMEM_CLOCKS`), each frame gets its place in the order of use, from 1 to `nframes`. The order does not change, so the
least recently used frame is always exact.

### Errors

An error of the file does not stop the program. `tmpmem_get` gives 0, and `err` of the pool stays set. After an error, each call
of `tmpmem_get` gives 0. `spills` and `loads` count the pages that the library wrote to the file and read from it.

## Texts (`tmstr.o`)

`tmstr_init(t, buf, size, nframes)` starts a table, with the same arguments as `tmpmem_init`. `tmstr_put(t, s)` keeps a copy of
`s` and gives its number, which is the place of the text in the table. Each text has these limits:

- A text and its 0 byte are in one page, so a text is shorter than a page.
- The last byte of each text is below 65535, so all texts of a table have less than 64 KiB.
- `tmstr_put` gives `TMSTR_NONE` (0xFFFF) if there is no room, or after an error of the file.

`tmstr_putn(t, p, n)` keeps n bytes that can have zeros, for example a `struct`. It has the same limits, with n bytes for the
text and its 0 byte. If n is 0, it takes 1 byte with a 0, so the text is empty. Then p can be 0.

`tmstr_get(t, n)` gives text n, or 0 after an error. Each call of `tmstr_put` and `tmstr_get` uses one page, so the rule of
`tmpmem_get` applies. With 2 frames, the result of `tmstr_get` stays valid during the next call.

`tmstr_back(t, n)` forgets text n and all texts after it. A page with an earlier text stays, and `tmpmem_discard` forgets the
other pages.

If there is no file, `tmstr_get` does not call `tmpmem_get`, because the texts are in the buffer in the order of their numbers.
It records the use of the frame, as `tmpmem_get` does. `kld` calls `tmstr_get` more often than the other functions, and most
programs need no file.

## Memory

**[measured]** 2027-01-02, with the 2.11BSD `cc -O`: `struct tmpmem` has 250 bytes, and `struct tmstr` has 252 bytes. The text
of `tmpmem.o` is 1850 bytes, and the text of `tmstr.o` is 634 bytes.

`kld` has 12 frames of 512 bytes, and `klto` has 10. A name has at most 33 bytes with its 0 byte. For the symbols behind the
first 2048, `kld` has 6 frames of 512 bytes. For the places of the functions and objects, 4 bytes for each one, `klto` has 2
frames of 512 bytes. Small pages give more frames in the same buffer, so more pages that the linker uses often stay in memory.

`k1` and `kas` have 4 frames of 512 bytes, only for a file with more than 8 KiB of names. After 64 KiB of names, `kas` has a
second table with 4 frames. For the symbols behind the first 2048, `kas` has 8 frames of 512 bytes. For the members of the
structures, 10 bytes for each one, `k1` has 8 frames of 512 bytes. `kcpp` has 8 frames of 512 bytes, only for a file with more
than 24 KiB of macros. For the marks of the labels of a large function, `k2` has 2 frames of 512 bytes in its work area. For its
small functions, `k2` has 2 frames of 512 bytes. It keeps two records for each small function: its numbers with its name, and
its items. Each record fits in a page. Before `k2` reads the items of a function in the place of a call, it copies them. Thus
the pages do not have to stay in memory while `k2` reads other functions in that one.

## Build and use

On 2.11BSD, `make` in the directory of `src/` builds `libtmpmem.a`, and `kcpp`, `k1`, `k2`, `kas`, `kld`, and `klto` link it.
`make install` installs `libtmpmem.a` in `${DEST}/lib` and `tmpmem.h` in `${DEST}/include`. `make system` installs them in
`/usr/lib` and `/usr/include`.

```sh
cc -O -I/usr/local/include -o prog prog.c -ltmpmem
```

`/bin/ld` and `kld` search `/lib`, `/usr/lib`, and `/usr/local/lib` for `-ltmpmem`. On a host, compile `src/tmpmem.c` and
`src/tmstr.c` with the program.

## Tests

`tests/tmpmem.c` has three modes:

| Mode | Test |
|---|---|
| `unit` | Fixed cases: arguments, the first page in the file, the end of the clock, writes and reads, discard, more than one pool, errors of the file, and the limits of the texts |
| `pages` | Random calls against a copy of the pages in memory. After each call, the results of the last `nframes` calls must be correct |
| `texts` | Random texts against texts that the test makes again from their seeds |

`make check` runs it in two parts of `tests/run.py`. The part `libtmpmem` runs on the host with AddressSanitizer and
UndefinedBehaviorSanitizer, and compiles the library as C89 with `-pedantic -Wall -Wextra -Werror`. The part
`libtmpmem on 2.11BSD` compiles it with the 2.11BSD `cc` and with `kb11cc -O -lto`, and runs it in `neokb11-exec`. There the
clock has 16 bits and gets to its end.

## Limits

- A page number multiplied by the size of a page must fit in an `off_t`, which has 32 bits on 2.11BSD.
- `TMPMEM_EMPTY` (`~0UL`) is not a page number.
- The file is always in `/tmp`.
- After `fork`, the parent and the child have the same offset in the file. So only one of them can use the pool.
