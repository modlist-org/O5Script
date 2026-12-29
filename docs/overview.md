# Overview

[Index](README.md) · Next: [Language guide](language-guide.md)

## What it is for

- **Small tools and programs**, where a scripting language is handy but slow, and
  a systems language is fast but long.
- **Scripts inside another program**: HUD text, formulas, game rules. The host
  compiles them while it runs and calls them for some 15 ns each. See
  [Embedding](embedding.md).

- **Small boards**: the same language on a microcontroller with nothing below it, from
  1 KB on. See [Chips](chips.md).

It is made for programs that fit in one head. The [standard
library](standard-library.md) has files, the network, data formats and more.
[Packages](packages.md) are git repositories, and C code can be brought in where
something is missing.

## What it looks like

```o5s
fn primes(limit: siz): []siz {
    let composite: []bool;
    composite.resize(limit + 1, fls);
    let found: []siz;
    lop |n| 2..=limit {
        if composite[n] { skp; }
        found.push(n);
        lop |m| n * n..=limit by n { composite[m] = tru; }
    }
    ret found;
}
Io.out(primes(30)); // => [2, 3, 5, 7, 11, 13, 17, 19, 23, 29]
```

The ideas come from many places: optionals and `!` for functions that never
return as in Zig, enums with fields and exhaustive matching as in Rust, generic
functions that are compiled per type as in both, and `"{x}"` as in most languages
of the last ten years.

## From source to machine code

```text
source ─ lexer ─ parser ─ checker ─┬─ optimizer ─ x86-64 code in memory   run, test, repl
                                   └─ C ─ C compiler ─ executable         build, --native
```

- The **checker** finds every type. Generic functions are made once for each
  combination of types that is used. All later steps work on a tree without
  anything left to decide.
- The **machine code generator** needs no other program. It puts small functions
  in place of their calls, keeps variables in registers and takes structs apart
  into their fields. Small programs are ready in about a millisecond.
- The **C generator** leaves optimizing to GCC or Clang with `-O2`, which makes
  much smaller programs than `-O3` and none that are slower. The result is a
  normal executable that depends on nothing but the C library. A small one has some
  10 KB, one with a web server 85 KB.

Both have to do the same, down to the text of a failure. `tests/fuzz.o5s` makes
random programs and compares them. `tests/ranges.o5s` does that with numbers, indexes and
loops right at their limits, for the checks that C is not given. Where `o5s build` lets numbers
wrap around, both compare it with `@wrp` in front of everything.

## What costs nothing

These are only ways to write it. What they become is what one would write by hand:

- Generic functions, and closures that are given to a parameter without a type.
- `?i64`, `?Point` and the like: a yes or no beside the value, and no object. The same
  for `!T`, unless a list, a struct or a `sta` has one.
- A struct around a single value, tuples, ranges, `lop |x, i|`.
- `xs.lazy().map(f).keep(g).sum()`, which goes through `xs` once. Without `lazy()` each
  step makes a list.
- What no program uses: a function, a module or a check that cannot fail is not there.

What does cost something: a value of an [`itf`](language-guide.md#interfaces) type finds
its methods while running, and a `fn(i64): i64` that is kept somewhere is called through
a pointer.

## Memory

New objects are placed one after the other in one big block, so making one takes
a few instructions. Nothing scans or counts them. The memory goes back to the
system when the program ends, or at the end of a `mem { }` block, except for what
is still needed outside of it. For that the compiler notes which outer variables
the block changes, and the runtime keeps a list of outer objects that were
written to. [Memory](language-guide.md#memory) shows how to use it.

A program that runs for hours and makes objects all the time needs `mem` blocks,
or its memory keeps growing. That is the price for having no collector. A task
gives back all it had at its end, so a server with a task for each visitor needs
none.

## Tasks

`asy f(x)` starts a task. Each has a stack, a heap and globals of its own. What it
is started with, what it gives and what goes through a channel are copies, so
there are no locks and no data races. The compiler refuses a change that would be
lost in such a copy.

There is a thread for each processor, and tasks move between them. One that waits
for time, for the network or for another task leaves its thread to the others.
When all threads are busy for long, more are added, so that no task has to wait
for ever.

[Tasks](language-guide.md#tasks) shows how to use them, and
[Limits](limits-and-errors.md#limits) what they cost.

## Safety

A program cannot read or write memory that is not its own: indexes, division, `nul`
and the depth of calls are all checked, and so is integer overflow until `o5s build` makes
the program that others get. There a number wraps around, but as an index it still is
checked. A failed check ends the program with the place and the calls that led there:

```text
demo.o5s:3:28: runtime error: index 5 is out of range for length 3
    at get   demo.o5s:3:28
    at main  demo.o5s:6:8
```

C code brought in with `ext "file.c";` is as unsafe as any other C.

## The compiler

It is written in O5Script, in `compiler/`:

| File | |
| :--- | :--- |
| `lex.o5s`, `parse.o5s`, `ast.o5s` | Text to a syntax tree |
| `check.o5s`, `hir.o5s`, `try.c` | Names, types, generics; the typed tree |
| `reach.o5s` | What tasks can get to, and which changes would be lost |
| `opt.o5s`, `jit.o5s`, `exec.o5s`, `jit.c` | The way to machine code in memory |
| `cgen.o5s` | The way to C |
| `rt.c` | The runtime: heap, regions, maps, numbers as text |
| `tsk.c` | Tasks, channels, counters and cells; only in programs that use them |
| `sys.c` | Files, processes, time, terminal and network; the same |
| `sql.c` | What `std.sql` needs of SQLite; the same |
| `main.o5s`, `repl.o5s`, `diag.o5s`, `ui.o5s`, `cli.c` | The command line |
| `fmt.o5s` | `o5s fmt` |
| `host.o5s`, `host.c`, `embed.o5s` | The library for other programs |

`bootstrap.sh` starts from `bootstrap/o5.c`, the compiler in C as it wrote it
itself, and checks that the new compiler reproduces itself exactly.

## Speed

The table is in the [README](../README.md#speed). What helps in your own code:

- Leave out the type of a parameter that takes a function, as `map` does. The
  function is then built in instead of called through a pointer.
- Structs with only numbers in them that nobody changes are passed as values and
  need no memory.
- Put the body of long loops in `mem { }`: memory that is reused is still in the
  processor's cache.
- Spread long work over the processors with `Tsk.map(list, f)`.
- `o5s run -t` shows how long compiling and running took, `o5s bench` compares
  programs.
