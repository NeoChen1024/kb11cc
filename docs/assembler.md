# The assembler

`kas` takes the place of `as` of 2.11BSD. `kb11cc` and `kld -lto` use it. It has the options of `as`: `-u` (or `-`), `-V`, `-o`,
and `--` for the standard input. With `-g`, it makes a table of the lines of the source from comments ([`debug.md`](debug.md)). The manual of 2.11BSD, `/usr/doc/2.10/assembler`, describes the language.

With the same input, `kas` writes the same object as `as`, byte for byte. The tests compare both for random programs, and for
the output of the compiler for its own files (`tests/random_s.py`, "assembler" and "on 2.11BSD" in `tests/run.py`).

## Passes

The input becomes tokens of 16 bits. If they do not fit in the memory, they go to a temporary file. Three passes read them:

| Pass | What it does |
|---|---|
| -1 | Makes the tokens. It gives each label a first place, as if each jump forward was long |
| 0 | Finds out which `jbr` and `jne`, `jeq` ... are long, and gives each label its final place |
| 1 | Writes the text, the data, their relocation and the symbols |

A jump is short if its target is not more than 254 bytes back or 256 bytes ahead in pass 0. For a jump forward, the estimate of
the target becomes smaller by the distance that the last label moved. This rule is that of `as`, because another rule gives
other objects.

## Differences

- A message has the name of the file, the line and a text: `prog.s:12: a branch is too long`. `as` has one letter and the line.
- `as` does not count some lines: those behind an `.if` that is not true, and the line of a wrong statement. `kas` does.
- `as` refuses these, and `kas` takes them: the distance of two labels in a `.byte` if only one of them is before it, and a
  number from 2 to 7 as the register of `jsr`.
- A division with a result of more than 32767, for example `100000\/1`, gives 0 with `as`, and the right number with `kas`.
