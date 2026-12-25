# Command line

[Index](README.md) · Previous: [Standard library](standard-library.md) · Next: [Embedding](embedding.md)

`o5s` is one executable with the compiler, the standard library and the runtime in
it. `o5s help <command>` shows what is on this page.

## Commands

Where a command takes `[files]`, a directory stands for every `.o5s` file below
it, and nothing at all for the current directory. What is hidden is left out, and
so are `node_modules`, `bin` and `obj`.

### run

```text
o5s run <file> [args]        or just: o5s <file> [args]
```

Compiles the program to machine code in memory and runs it. What follows the file
belongs to the program, which gets it from `Io.args()` or as a struct from
[`std.arg`](standard-library.md#stdarg). With `-` as the file the program comes
from the standard input; `o5s check -` does the same.

| Flag | |
| :--- | :--- |
| `-w`, `--watch` | Runs it again whenever one of its source files changes |
| `-t`, `--time` | Shows how long checking, compiling and running took, each one where it was on the way |
| `--native` | Goes through the C compiler: slower to start, faster to run |

Programs that bring C files with `ext "file.c";` always take the way of
`--native`.

As many tasks compute at the same time as there are processors. The variable
`O5S_THREADS` sets another number, for every program with tasks.

### build

```text
o5s build <file>
```

Makes an executable with the C compiler `cc`, or the one in `--cc` or the
variable `CC`.

| Flag | |
| :--- | :--- |
| `-o`, `--output <path>` | Where to put it |
| `--emit c` | Stops at the C code |
| `--lib` | Makes a shared library, see [Embedding](embedding.md#a-library-in-o5script) |
| `--cc <command>` | The C compiler, with flags if you like |
| `--debug` | No optimization, with symbols for a debugger |

`zig cc` can build for other systems:

```sh
o5s build game.o5s --cc "zig cc -target x86_64-windows-gnu" -o game.exe
```

### test

```text
o5s test [files]
```

Runs the `tst` blocks of the files. The exit code is 1 when one fails. On a
terminal several files get one line each, and only failed tests are named; one
file by itself, or a pipe, shows every test.

| Flag | |
| :--- | :--- |
| `-f`, `--filter <text>` | Only tests with this in their name |
| `-w`, `--watch` | Again after every change |
| `--native` | Goes through the C compiler, and shows the same |

### check

```text
o5s check [files]
```

Finds mistakes without running anything.

| Flag | |
| :--- | :--- |
| `-w`, `--watch` | Again after every change |
| `--json` | One JSON object per message, for editors: `kind`, `file`, `line`, `column`, `offset` and `message`; `related` is another place that has to do with it, with the same fields |

### fmt

```text
o5s fmt [files]
o5s fmt - < in.o5s > out.o5s
```

Brings indentation and the spaces between words into one form, and several empty
lines in a row down to one. Where lines end is up to you. It names the files that
it changes. One with a mistake in it stays as it is. `-` reads the standard input
and writes the result to the standard output.

| Flag | |
| :--- | :--- |
| `--check` | Changes nothing, only names the files that would change. The exit code is 1 if there are any |

### bench

```text
o5s bench <files>
```

Runs one program or several, each both ways, and shows the time of whole
processes: the mean and how far it varies, and below that the fastest and the
slowest round with how the others lie between them. `-n`, `--rounds <count>` sets
how often each one runs; it is 10 unless you say so.

### repl

`o5s repl` runs what you type, line by line, and shows the value. Declarations
stay. Input goes on over several lines while a bracket is open.

| | |
| :--- | :--- |
| `:type x` | The type of an expression, without running it |
| `:vars` | Everything declared so far |
| `:time` | Shows what each line takes |
| `:reset` | Forgets everything |
| `:quit` | Leaves, as does ctrl-d |

Tab completes names, and the arrow keys go through earlier lines. They are kept
in `~/.o5s_history`.

### new, doctor, completions

| | |
| :--- | :--- |
| `o5s new <name>` | A directory with a first program and a test |
| `o5s doctor` | What works on this machine |
| `o5s completions <shell>` | Completions for bash, zsh or fish: commands, their flags and files |

## Flags for all commands

| | |
| :--- | :--- |
| `-h`, `--help` | Help, also for one command |
| `-V`, `--version` | |
| `--color <when>` | `auto`, `always` or `never`. `auto` looks for a terminal and at `NO_COLOR` |

## Messages

On a terminal a mistake is shown in its place, together with the declaration that
it does not fit:

```text
  error expected `num`, but this is `str`
     ╭─ shapes.o5s:3:13
   1 │ con Io = @("std.io");
   2 │ fun area(w: num, h: num): num => w * h;
     │          ┯
     │          ╰─ `w` of `area` has the type `num`
   3 │ Io.out(area("two", 3));
     │             ━━┯━━
     │               ╰─ `s.num()` reads a number from text
     ╵
```

A program that fails while running shows the same for every call on the way there,
from the inside out.

Pipes and files get one line for each mistake that every editor can read, with the
source below it. The other place follows as a `note`:

```text
shapes.o5s:3:13: error: expected `num`, but this is `str`; `s.num()` reads a number from text
    Io.out(area("two", 3));
                ^
shapes.o5s:2:10: note: `w` of `area` has the type `num`
    fun area(w: num, h: num): num => w * h;
             ^
```

`NO_COLOR` and `--color never` take the colours away and leave the form;
`--color always` gives a pipe what a terminal gets.

## Exit codes

| Code | |
| :--- | :--- |
| 0 | Everything went well |
| 1 | A mistake in the source, a failed test, a program or a task that failed, or something to do for `fmt --check` |
| 2 | `o5s` could not do what the command line says |
| other | What the program gave to `Io.exit(code)` |
