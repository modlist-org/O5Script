# Limits and errors

[Index](README.md) · Previous: [Small programs](small-programs.md)

## What a message looks like

```text
hud.o5s:4:8: error: there is no `cuont`; did you mean `count`?
    Io.out(cuont);
           ^
```

File, line and column come first, so editors can jump there. The compiler goes on
after a mistake and shows all of them. [Warnings](#warnings) do not stop a program.
`o5s check --json` gives the same for tools.

A form of another language, or one that O5Script does not have any more, is a mistake that names
what to write instead: ``expected `;` but found `twice`; `fun` is `fn` here``.

A failure while running looks the same, and `o5s run` adds the calls that led
there. With `--native`, and in programs made by `o5s build`, there is only the
first line.

## Common mistakes

A condition is a `bool`:

```o5s
let hits = 3;
if hits { Io.out("some"); } // error: compare it, as in `x != 0`
```

`/` of two whole numbers drops the fraction. One of them has to have one to keep it:

```o5s
let won = 3;
let all = 4;
let part: f64 = won / all;
Io.out(part); // => 0
Io.out(f64(won) / all); // => 0.75
```

A list of small numbers keeps the lowest bits of a larger one, which is a warning:

```o5s
let bytes: []u8;
let size = 300;
bytes.push(size); // warning: an `i32` may not fit in a `u8`
bytes.push(u8.wrap(size)); // that is meant
Io.out(bytes); // => [44, 44]
bytes.push(u8(size)); // error: 300 does not fit in a u8
```

A number with a fraction does not become a whole one by itself:

```o5s
let half: i64 = 7 / 2.0; // error: `i64(x)` drops the fraction
```

Text and numbers do not add up. Use braces:

```o5s
let n = 3;
Io.out("n = " + n); // error: `+` joins two texts, but one side is `i32`
```

A number stays in its type, so what is large has to begin as an `i64`:

```o5s
let bits = 1 << 40; // error: an `i32` has 32 bits, and this moves all of them out
```

`==` between structs needs to know what is meant, the same contents or the same object:

```o5s
stu Spot { x: i32, y: i32 }
let a = Spot { 1, 2 };
Io.out(a.x + a.y);
if a == (Spot { 1, 2 }) { } // error: an `op ==` in it compares the contents, and `===` tells whether both are the same object
```

A value that may be `nul` has to be looked at first:

```o5s
let m = { "a": 1 };
let n = m.get("a") + 1; // error: may be `nul`
```

Declared functions do not see the `let`s of the main program:

```o5s
let speed = 5;
fn faster(): i64 => speed * 2; // error: declare it with `sta`
Io.out(faster());
```

A function without a name has copies of what it uses:

```o5s
let n = 0;
let count = fn() { n += 1; }; // error: this function has a copy of `n`
count();
```

`lop n` counts, and an endless loop has no head:

```o5s
lop 1 { out; } // error: this runs once; an endless loop is `lop { }`
```

An empty map does not say what will be in it when it is read first:

```o5s
let count = {};
let a = count.get("a") ?? 0; // error: what this map holds is not known here
```

Else-if is one word:

```o5s
let x = 5;
if x > 9 { } el if x > 4 { } // error: else-if is one word: `lf`
```

What a task changes in a copy would be lost. Give the result back, send it through
a channel, or keep it in a `Tsk.cell`:

```o5s
let names: []str;
wat asy { names.push("Ada"); }; // error: a task has its own copy of `names`, so this change would be lost
```

A loop over a channel goes on until someone closes it:

```o5s
con Tsk = @("std.tsk");
let jobs: Tsk.Chan[i64];
asy {
    lop |i| 3 { jobs.send(i); }
    jobs.close(); // without this: all tasks wait for each other, and none can go on
};
lop |n| jobs { Io.put("{n} "); }
Io.out("done"); // => 0 1 2 done
```

`asy` in a script of a host is refused with `a script in a host has no tasks`.

## Warnings

`o5s check` and `o5s build` show them, `o5s run` does not. The exit code stays 0.
[`@shh`](language-guide.md#warnings-and--words) in front of something says that it is meant.

| Message | |
| :--- | :--- |
| `` `x` is never used `` | A variable, parameter, function, type or global. Not for what is `pub`, nor for parameters that something else asks for: those of an `op`, of an `ext fn`, and of a method that an `itf` has too. `_` in place of the name says it as well |
| `` `x` is never read `` | A field that is only written. Showing the struct, comparing it with `op ==`, taking it apart and turning it into JSON reads all of them. Not for a `pub stu` |
| ``an `i32` may not fit in a `u8` `` | A number that goes into an [element](language-guide.md#arrays) of a list or an array and may lose bits there. `u8.wrap(x)` means that, `u8(x)` checks it, and `x & 255` shows that it fits |
| `` `+` overflows here `` | A result that is known while compiling and has no room in its type. `o5s run` stops there, a program from `o5s build` wraps around. Behind [`@wrp`](language-guide.md#warnings-and--words) that is meant |
| `nobody will know when this fails` | A [`!T`](language-guide.md#things-that-can-fail) that nobody looks at |
| `a value for the text begins here` | `"{" + x + "}"` is one text with a value in it. As a character the brace is `\{` |
| ``there is no key `ecsape` `` | A name for [`win.key`](standard-library.md#stdwin) that no key has |
| ``nothing calls `main` `` | A program does what stands at the top of its file, so it ends with `main();` |
| ``a host cannot call `f` `` | A `pub fn` of a script with types that [cannot cross the border](embedding.md#what-can-cross-the-border) |

## Failures while running

| Message | |
| :--- | :--- |
| `index 5 is out of range for length 3` | Also for slices and texts |
| `integer overflow` | Not in a program from `o5s build` without `--debug`: there `+ - *` wrap around, as they do behind `@wrp` everywhere |
| `integer division by zero` | `f64`s give `Infinity` or `NaN` |
| `a number this large does not fit in an i64` | From `i64(x)`; `infinity` and `nan` are named |
| `no key "a" in the map` | `m.get(k)` gives `nul` instead |
| `unwrapped a nul value` | From `x!` |
| `assertion failed: x == 3 (2 == 3 is false)` | From `asr` |
| `pop from an empty list` | |
| `stack overflow (too much recursion)` | With `--native` and `o5s build` it names no place, and a function that calls itself forever may become a loop that never ends |
| `out of memory` | |
| `the program ran for too long` | Only in a host, see [Embedding](embedding.md#what-a-script-may-do) |

With tasks there are a few more:

| Message | |
| :--- | :--- |
| `all tasks wait for each other, and none can go on` | A channel that nobody closes or sends to, or two tasks that wait for each other |
| `the program is at its end, but its tasks wait for each other` | The same, when the main program has nothing left to do |
| `the channel is closed, so nobody will ever get this` | From `send` in the main program |
| `the task was stopped: the channel it sends to is closed` | From `wat` on a task that did the same. If nobody waits for it, it ends without a word |
| `the task was stopped` | From `wat` on a task after `t.stop()` |
| `another task has waited for this one already` | Only one gets the result |
| `the task that made this counter has ended` | Also for a cell. Make it in the task that lives longest |
| ``this cell is used inside of its own `with` `` | Also inside of `update` |
| `a value that all tasks share cannot be changed` | One from `Tsk.share`. It names no place |

A failure ends the program, or only the task it happens in. There `t.ok()` tells
about it, and `wat t` fails with the same message; see [When it ends, and when it
fails](language-guide.md#when-it-ends-and-when-it-fails). For a task that nobody
waits for, the message ends with `in a task that nobody waits for`.

Nothing else catches a failure. What can be expected to go wrong, such as a missing
file or text that is not a number, comes back as `nul`.

A stack overflow in a program that went through the C compiler, and a change of a
shared value, are found by the processor and not by a check. That has limits:

- With more than 16,384 tasks at once, the stacks of the later ones are only
  guarded by Linux 6.13 and newer. Elsewhere, one that overflows may destroy the
  memory of another task.
- C code of your own must not hold a lock while it calls itself without end. The
  lock would stay locked.

## Limits

| | |
| :--- | :--- |
| Memory | As much as the machine has, at most 64 GB; 256 MB for a script in a host |
| Depth of calls | What fits on the stack of the system: usually 8 MB, enough for 50,000 small calls inside of each other. The same for each task, and with `--bare --small` on Linux always 8 MB |
| Number of tasks | What fits in memory, see below |
| Fields of a struct | 60 |
| Outer variables one function without a name can use | 60 |
| Nesting of expressions and blocks | 200 levels |
| Width and decimals in a format | 1000 and 100 |
| Parameters of a function between script and host | 32 |
| Encrypted connections, web servers with `https://` | Linux and macOS with OpenSSL 1.1.1 or newer; only tested on Linux |
| Certificates of one program | 256 |
| `o5s run`, `test`, `repl`, and scripts in a host | x86-64 with SSE4.2 (any processor since 2009), Linux or Windows |

What tasks cost:

- A small one that waits takes some 9 KB, and the system another 5 KB to keep track
  of it: 1.4 GB for 100,000 of them, 6.6 GB for 500,000. The 8 MB for its stack are
  only addresses until it uses them.
- With very many tasks, each can have less memory for itself: some 120 MB with
  100,000 of them.
- A value from a channel takes a few bytes, 16 for a number, until the `mem { }`
  around it or the task ends. A task that receives for ever needs `mem`:
  `lop { mem { work(jobs.next() ?? out); } }`.

## What there is not

- Exceptions, classes with inheritance, macros, and memory that tasks share.
- A garbage collector. Long programs use [`mem`](language-guide.md#memory).
- Machine code of its own for ARM and for macOS: there, `o5s build` and `--native`
  need a C compiler. The runtime compiles for both, but it is only tested on
  x86-64 with Linux and, less, with Windows.
