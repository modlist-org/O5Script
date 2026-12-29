# O5Script documentation

| Page | Contents |
| :--- | :--- |
| [Overview](overview.md) | What O5Script is for, how a program becomes machine code, memory, tasks, safety |
| [Language guide](language-guide.md) | The whole language, step by step, with examples |
| [Standard library](standard-library.md) | Methods of the built-in types and the `std` modules |
| [Command line](cli.md) | Every command and flag of `o5s` |
| [Packages](packages.md) | Using code of others, and sharing yours |
| [Editors](editors.md) | The language server, and how to start it from Neovim, Helix and others |
| [Embedding](embedding.md) | Scripts in C and .NET programs, and C code in scripts |
| [Chips](chips.md) | Programs for microcontrollers without a system: registers, interrupts, time |
| [WebAssembly](webassembly.md) | Programs and the compiler in a browser or in node |
| [Examples](examples.md) | Complete programs |
| [Small programs](small-programs.md) | Programs of a few KB, what makes them larger, and small games |
| [Limits and errors](limits-and-errors.md) | What fails when, and what the limits are |

The [specification](../SPEC.md) is the short, exact reference.

## Keywords

| Keyword | Meaning | Keyword | Meaning |
| :--- | :--- | :--- | :--- |
| `let` | Variable | `fn` | Function |
| `asm` | Function in assembly | `con` | Constant or module |
| `ret` | Return | `sta` | Global variable |
| `stu` | Struct | `if` | If |
| `enm` | Enum | `lf` | Else if |
| `itf` | Interface | `el` | Else |
| `pub` | Visible to other files | `jmp` | Pattern match |
| `ext` | Comes from outside | `lop` | Loop |
| `mem` | Block that gives its memory back | `out` | Leave a loop |
| `asy` | Start a task | `skp` | Next round of a loop |
| `wat` | Wait for a task | `fin` | Runs when the block is left |
| `tst` | Test | `nul` | Nothing |
| `asr` | Assert | `tru` `fls` | True, false |
| `try` | The value, or leave with the reason | `panic` | End the program with a reason |

These have a meaning in some places, and are names in all others or no words at all:

| | |
| :--- | :--- |
| `slf` | The value that a method was called on, and its type |
| `$name` | A field or method of `slf`; behind `out` and `skp` and in front of `: lop` the label of a loop |
| `op` | Instead of `fn`, in front of what the language uses: `op +`, `op ==`, `op show` |
| `by` | The step of a range |
| `_` | What gets no name |
| `@shh` `@wrp` | No warnings; numbers wrap around. In front of a declaration or a statement |

## Examples on these pages

Every example is run by `tests/docs.o5s`. They leave out this first line, which
your file needs:

```text
con Io = @("std.io");
```

`// => 5` shows what a line prints. `// error: ...` shows part of the message for
a line that does not compile, or fails while running, and `// warning: ...` part of what
`o5s check` says about it.
