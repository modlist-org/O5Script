# O5Script documentation

| Page | Contents |
| :--- | :--- |
| [Overview](overview.md) | What O5Script is for, how a program becomes machine code, memory, tasks, safety |
| [Language guide](language-guide.md) | The whole language, step by step, with examples |
| [Standard library](standard-library.md) | Methods of the built-in types and the `std` modules |
| [Command line](cli.md) | Every command and flag of `o5s` |
| [Embedding](embedding.md) | Scripts in C and .NET programs, and C code in scripts |
| [Examples](examples.md) | Complete programs |
| [Limits and errors](limits-and-errors.md) | What fails when, and what the limits are |

The [specification](../SPEC.md) is the short, exact reference.

## Keywords

| Keyword | Meaning | Keyword | Meaning |
| :--- | :--- | :--- | :--- |
| `let` | Variable | `fun` | Function |
| `con` | Constant or module | `ret` | Return |
| `sta` | Global variable | `stu` | Struct |
| `if` | If | `enm` | Enum |
| `lf` | Else if | `pub` | Visible to other files |
| `el` | Else | `ext` | Comes from outside |
| `lop` | Loop | `mem` | Block that gives its memory back |
| `out` | Leave a loop | `asy` | Start a task |
| `skp` | Next round of a loop | `wat` | Wait for a task |
| `jmp` | Pattern match | `tst` | Test |
| `fin` | Runs when the block is left | `asr` | Assert |
| `tru` `fls` | True, false | `nul` | Nothing |

## Examples on these pages

Every example is run by `tests/docs.o5s`. They leave out this first line, which
your file needs:

```text
con Io = @("std.io");
```

`// => 5` shows what a line prints. `// error: ...` shows part of the message for
a line that does not compile, or fails while running.
