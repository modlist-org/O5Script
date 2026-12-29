# Command line

[Index](README.md) · Previous: [Standard library](standard-library.md) · Next: [Packages](packages.md)

`o5s` is one executable with the compiler, the standard library and the runtime in
it. `o5s help <command>` shows what is on this page.

## A program in a directory

```sh
o5s new game      # or o5s init, for the directory you are in
cd game
o5s run           # o5s r
o5s test          # o5s t
o5s build         # o5s b, makes bin/game
```

`run`, `build` and `bench` without a file take the `main.o5s` of this directory,
or of the closest one above that has one. There is nothing to configure.
`o5s c` is short for `o5s check`.

## Commands

Where a command takes `[files]`, a directory stands for every `.o5s` file below
it, and nothing at all for the current directory. What is hidden is left out, and
so are `node_modules`, `bin` and `obj`; links to directories are not followed.
Behind `--` everything is a file, also a name that starts with `-`. Only for `run`
it belongs to the program.

### run

```text
o5s run [file] [args]        or just: o5s <file> [args]
o5s run -- [args]
```

Compiles the program to machine code in memory and runs it. What follows the file
belongs to the program, which gets it from `Io.args()` or as a struct from
[`std.arg`](standard-library.md#stdarg). With `-` as the file the program comes
from the standard input; `o5s check -` does the same.

| Flag | |
| :--- | :--- |
| `-w`, `--watch` | Runs it again whenever one of its files changes, also those from `@str` and `ext`. Ctrl-c ends both |
| `-t`, `--time` | Shows how long checking, compiling and running took, each one where it was on the way |
| `-p`, `--profile` | Shows which functions and lines took the time |
| `--save <file>` | With `--profile`: writes the functions that take the time, for [`o5s build --hot`](#fast-and-small) |
| `--stacks <file>` | The same as a file with one line for each chain of calls, as programs for flame graphs read it |
| `--native` | Goes through the C compiler: slower to start, faster to run |

Programs that bring C files with `ext "file.c";`, C ABI functions with
`ext "lib" fn` or assembly functions with `asm fn` always take the way of
`--native`.

As many tasks compute at the same time as there are processors. The variable
`O5S_THREADS` sets another number, for every program with tasks.

`--profile` looks every millisecond where the program is, in all of its tasks. The
table comes when the program ends, also after a failure or ctrl-c:

```text
profile: 819ms of computing, 822ms in all
  self           total
  100%  819ms    100%  819ms  turn  busy.o5s:2
    0%           100%  819ms  main
    0%            81%  663ms  most  busy.o5s:3
    0%            19%  156ms  less  busy.o5s:4
```

`self` is the time in the function itself, `total` also that in everything it calls.
Waiting does not count. This works on Linux with x86-64, and without `--native`.

### build

```text
o5s build [file]
```

Makes an executable with the C compiler `cc` (on Windows `gcc`), or the one in `--cc` or the
variable `CC`. It lies beside the file. Without a file it is called like the
directory of the program and goes to `bin/` there. The place of a file that
belongs to the program is refused.

| Flag | |
| :--- | :--- |
| `-o`, `--output <path>` | Where to put it. For WebAssembly a name with `.html` makes [a page that runs the program](webassembly.md#a-window-in-a-page) |
| `--emit c` | Stops at the C code |
| `--lib` | Makes a shared library, see [Embedding](embedding.md#a-library-in-o5script). With `--chip` it makes C code for a [firmware that is there already](chips.md#in-a-firmware-that-is-there-already) |
| `--bare` | A program with no C library, much smaller: for Linux and Windows on x86-64, and for WebAssembly |
| `--pack` | With `--bare`: a smaller file that unpacks itself when it starts, see [below](#programs-that-unpack-themselves) |
| `--squeeze` | `--pack` that takes 5 seconds and longer, and tries what makes the [smallest file](#the-smallest-file) |
| `--terse` | With `--bare` or `--chip`: a failure says only that there was one, see [below](#without-the-words-of-failures) |
| `--chip <name>` | For a chip without a system, such as `pico`, see [Chips](chips.md). `[chip]` in `o5s.ini` does the same, and `--chip none` undoes that |
| `--cc <command>` | The C compiler, with flags if you like |
| `--hot <file>` | Fast where that file says, small elsewhere, see [below](#fast-and-small) |
| `--small` | As small as possible, even where that makes it slower |
| `--sizes` | Shows what the program is made of, and why, see [below](#what-a-program-is-made-of) |
| `--max-size <size>` | Fails when the program is larger, as in `16K`. `max-size` in `o5s.ini` does the same, and `--max-size none` undoes that |
| `--debug` | No optimization, an integer overflow is a failure as with `o5s run`, and there are symbols for a debugger, which finds the C code in `<path>.debug.c` |

Without `--debug`, `+`, `-` and `*` of whole numbers wrap around in their type instead of failing, as
they do everywhere behind [`@wrp`](language-guide.md#warnings-and--words). All other checks stay. With
`--checked` they fail in a fast program too, which then is larger: the compiler itself is built
so.

`--bare` links nothing but the program and its runtime, and that runtime makes
Linux system calls directly: no `libc`, no dynamic loader, no `-lm`. The smallest
programs take less than a kilobyte. Tools like `nm` and `objdump` find nothing in them
without `--debug`. Files, the terminal, a window, sound, time and chance work as in other
programs, with the same messages; only what a program uses gets into it. There is no network, no shell,
no other programs, no SQLite and no tasks, and no function of a C library: a program that
calls one of these is refused, with the place of the call. `Tsk.map` does its work in one
thread. `@bare` is `tru` in such a program, so it can go another way there:

```o5s
if @bare { Io.out("small"); } el { Io.out("with everything"); } // => with everything
```

On Linux [`std.sys`](standard-library.md#stdsys) has the system calls themselves. A C file of the
program, as in `ext "file.c";`, can make them with `o5_call(n, a, b, c, d)` or
`o5_call6(n, a, b, c, d, e, f)`, which give what comes back. When a signal ends the program, a
core dump has the stack and its variables, but not the heap: Linux would look at every page of the
64 GB it may grow to, for a quarter of a minute.

For Windows such a program takes everything from `kernel32.dll`, which is always there,
and has 2 KB at least. Text goes to the console and comes from there in Unicode,
whatever language Windows is set to. Files that are open for longer (`Fs.open`,
`Fs.create`, `Fs.extend`), `Fs.link_to` and `Tim.local` are refused there; a window,
sound and `ext "user32" fn` and the like are not. For a page or another host of WebAssembly see
[there](webassembly.md#without-a-c-library).

```sh
o5s build game.o5s --bare --cc x86_64-w64-mingw32-gcc -o game.exe
```

`zig cc` can build for other systems:

```sh
o5s build game.o5s --cc "zig cc -target x86_64-windows-gnu" -o game.exe
```

With `-target wasm32-wasi` it makes [WebAssembly](webassembly.md), and a page with
`-o game.html`.

#### Programs that unpack themselves

`o5s build --bare --pack` makes the file smaller, to about half of it with 50 KB and to
two thirds or three quarters with 3 to 5 KB. If it would get larger, as with a "Hello,
world!", the plain program stays there, and the command says so. The packed program does
the same as the plain one and is as fast once it runs. Nothing has to be installed for it,
and it writes no file. No memory is ever open for writing and execution at once, if Linux is
5.8 or newer. What it costs:

- The start takes longer, by some 5 ms and about 1.7 ms for each KB of the plain program: 8 ms
  with 2 KB, some 70 ms with 40 KB. A program that starts a thousand times in a loop is better
  off without this.
- While it unpacks it needs 16 to 32 MB more memory, which it gives back.
- Copies that run at the same time do not share the memory of their code, and that memory
  cannot be dropped and read again from the file.
- The file has no header for the stack, which saves 16 bytes. Linux before 5.8 takes that for
  an old program, and lets it execute whatever it can read, also the stack and the heap.
- `perf`, `gdb`, `objdump` and similar tools do not even see the part that unpacks: the two
  headers of the file lie in each other, and what Linux does not read there is code. `file` calls it
  damaged, and what runs programs without being Linux, as `qemu-x86_64` and gVisor do, may refuse
  it. `--debug` is refused for that reason.
- The code is written first and may be executed afterwards. Where the system forbids that
  too, as `MemoryDenyWriteExecute` of systemd does, the program crashes at its start.
- Virus scanners distrust packed programs, whatever is in them.
- `--sizes` shows the parts of the plain program, and of each what is left of it here.
  `--max-size` is about the packed one.
- `/proc/self/exe` is the packed file.

A packed file is trusted like any other program: there is no checksum in it. If it is
damaged or cut off it crashes in nearly every case, before or right after the jump into the
program, but that is no protection against somebody who changes it on purpose.

Packing takes about a second: `--pack` looks for the settings that fit the program. The same
program gives the same file each time. That file is there once it is complete: a build that is
stopped leaves nothing, or what was there before.

##### The smallest file

`--squeeze` is `--pack` for the last build before a program goes out. It asks the C compiler for the
program again with some 30 flags that make it leave something out or say the same in another way,
one by one and then together, and keeps those with which the packed file is smaller. Then it
looks ten times as long for the settings of the packer. All processors work on that, or as many as
`O5S_THREADS` says, and the file is the same with any number of them. With 32 of them a program of
2 KB takes 6 seconds and one of 40 KB takes 16; with a single one the first takes 20. It gives
another 1 to 5%. The program does the same, but parts of it can be slower, as nobody measures
that here.

#### Fast and small

Without a flag the C compiler gets `-O2`, also with `--bare`, but there without what
gains next to nothing. `--small` means `-Os`, as does `--bare` with `zig cc`, where that is
about as fast. A level in `--cc`, as in `--cc "gcc -O3"`, wins over all of these.

With `--bare --small` and gcc the instructions also stay in the order in which they were made,
which `--pack` makes 2% less of, and values that a loop keeps over calls may wait on the
stack, which can cost such a loop some time.
What makes objects and lets lists grow is a call in loops too, a `jmp` over many values has no
table, and gcc leaves out what mostly makes copies of code: 4% less once more, and up to a tenth
slower. With `--hot` the functions of its list do without all of that.
And on Linux such a program brings a stack of its own, always 8 MB: functions that get back to
themselves then see by one comparison whether they are too deep, where others let the system
tell. `ulimit -s` changes nothing for them.
What makes texts, lists and maps, and what ends a `mem` block, is written differently then: there
is one way for each thing instead of a fast one for the usual case. What costs the most is `find`
and `has` in texts of many KB, which can take almost twice as long.
Programs do the same with all of this. Of the eleven in `bench/` six take at most 7% more time
than with `--bare` alone, and the others 20 to 60%: those that do little else than call themselves,
make objects, put texts together or go through lists.

For WebAssembly `-O2` is worth a try when a program has loops that run very often: two of
seven measured programs were 13 and 15 percent faster with
`--bare --cc "zig cc -target wasm32-wasi -O2"`, the others 3 at most, and all files were 12 to
39 percent larger. With MinGW `-O2` is what `--bare` does anyway, and up to a quarter
faster than `--small` for about 1 KB.

Most of a program hardly ever runs, and only the rest has to be fast:

```sh
o5s run --profile --save hot.txt game.o5s
o5s build --bare --hot hot.txt game.o5s
```

The file has one line for each function that takes at least half a percent of the
time: the name of its file and its own, or `globals` for what stands outside of functions.
What comes after a `#` is a note.

```text
game.o5s update    # 61.0%
std.core list.map  # 12.4%
```

The functions in it are made fast, all others small. Names that are no longer in the program
do nothing, so an old file is never a mistake; only new functions are small until the
next profile. `--profile` cannot look into programs with `asm fn` or C files. For these,
write the list by hand. The C files themselves stay as fast as they are. With `--small`
the runtime is small as well, and only the functions in the list are fast.

#### Without the words of failures

A program that fails says where and why, and for that it has the names of its files, all of the
messages and what writes numbers in it. With `--bare --terse` it says `runtime error`, whatever has
gone wrong, and ends with 1 as before. That takes 0.5 to 0.8 KB less in a small program, and 6 to 11
percent in larger ones.

```text
$ o5s build game.o5s --bare --terse
$ ./game
runtime error
```

Nothing else is different: every index, every division and every `!` is still checked, and what was
printed before still comes out. Of `panic "no level {n}"` in the program itself the text stays, as in
`runtime error: no level 7`; those in the standard library, and the text behind an `asr`, are
messages about a check, and go. To find out where a program fails, build it once more without
the flag.

#### What is not in the file

So that they are small, programs for Linux have no table of their sections, which
`objdump`, `readelf -S` and `patchelf` want (`--debug` and `--lib` keep it), and the
addresses of the C library are not made read-only after the start (`-z norelro`). A C
compiler, assembler or linker that does not take one of these flags does without it.

#### What a program is made of

`--sizes` tells for a program on Linux or a chip where its bytes go, and which place in
the source asked for each part first:

```text
$ o5s build hud.o5s --bare --sizes
sizes: hud, 3,536 bytes

      2,365  67%  runtime
      1,338          strings: fmt_one                    because of `"{far.len} stars, the first at {sky[0].…` at hud.o5s:7
        451          failures: place, oob_in, ...        needed by the runtime itself
        293          lists: grow, list_none              because of `sky.push(Star { Rng.range(0.0, 80.0), R…` at hud.o5s:5
        ...
        556  16%  the program
        556          outside of functions
        ...

  checks that are left
          1          index                   hud.o5s:7
          1          in the standard library
```

What stands behind `because of` is the shortest way from your code to the largest thing
in that row. Other places may need it too. All rows together are the size of the file; of a chip
only what goes into its flash counts. The C compiler runs a second time, for a file
with names in it, so this takes twice as long. The program is the same as without
`--sizes`. With `zig cc` some constants have no name. Programs for Windows, macOS and
WebAssembly are refused.

At the end stands what the program still checks while it runs, and in which lines. An index
that cannot go wrong is not among them: what the compiler knows of the numbers in a
program is enough for many, as in `lop |i| 16..2144 by 16 { m[i] = 0; }`, and the C compiler finds
some more. Where that cannot be told, with `--terse` and on chips, these are all that the C compiler
got. A check that surprises can show a mistake, or that a `& 1023` or a `min` is missing.

With `--pack` the first column is what each part takes in the packed file, and the last one before the
names what it takes in memory:

```text
$ o5s build hud.o5s --bare --pack --sizes
sizes: hud, 2,522 bytes, 3,536 before it was packed

      1,503  60%    2,365  runtime
        876         1,338     strings: fmt_one                    because of `"{far.len} stars, the first at {sky[0].…` at hud.o5s:7
        271           451     failures: place, oob_in, ...        needed by the runtime itself
        ...
        517  20%      273  the file itself
        510             0     what unpacks it
        ...
```

Code that looks like other code gets much smaller than a table of numbers that have
nothing to do with each other, so the smaller of two plain programs is not always the
smaller one when it is packed.

`--max-size` is for a program that has to stay small, here or in CI. The file is made
in any case, but the exit code is 1 when it is larger, and the largest parts are shown. `K` is 1,024
bytes. `o5s.ini` can say it for all programs in its directory; builds with `--debug`
do not care:

```ini
[build]
max-size = 16K
```

### chips

Lists the names that `o5s build --chip` knows, with the processor, the flash and the
RAM of each.

### test

```text
o5s test [files]
```

Runs the `tst` blocks of the files. The exit code is 1 when one fails. On a
terminal several files get one line each, and only failed tests are named; one
file by itself, or a pipe, shows every test. A test that ends the program, as with
`Io.exit`, counts as failed, and nothing after it runs.

| Flag | |
| :--- | :--- |
| `-f`, `--filter <text>` | Only tests with this in their name |
| `-c`, `--cover` | Shows how much of each file ran, and which lines did not. Not with `--native` |
| `-w`, `--watch` | Again after every change, and when there is a new file |
| `--native` | Goes through the C compiler, and shows the same |
| `--bare` | The same for programs without a C library, as with `o5s build --bare`. Each test is a program that starts anew. Those that need something which is not there are left out and named |
| `--small` | With `--bare`: as small as `o5s build --bare --small` makes them, where much of the runtime is written differently |

### check

```text
o5s check [files]
```

Finds mistakes without running anything, and shows [warnings](limits-and-errors.md#warnings),
which do not change the exit code. `o5s build` shows them too, `o5s run` does not.

| Flag | |
| :--- | :--- |
| `-w`, `--watch` | Again after every change |
| `--json` | One JSON object per message, for editors: `kind`, `file`, `line`, `column`, `offset` and `message`; `related` is another place that has to do with it, with the same fields |

### doc

```text
o5s doc [names]
o5s doc --md <file>
```

Shows what modules offer, taken from their source: the heads of everything that is
`pub`, and the comments above them.

| | |
| :--- | :--- |
| `o5s doc` | All modules in a line each, those of the program here first |
| `o5s doc std.fs` | A module of the standard library |
| `o5s doc shapes.o5s` | A file of yours; `-` is the standard input |
| `o5s doc std.fs.read`, `o5s doc str.split` | One function, type, field or value |
| `o5s doc split` | Everything with that name, in the library and in the program here |
| `o5s doc jmp`, `o5s doc @wrp` | What a keyword does, with an example |

What is longer than the screen goes through the program in the variable `PAGER`, or
through `less`. `--md` writes Markdown for one file or module instead:
`o5s doc --md shapes.o5s > shapes.md`.

It reads comments like this:

```o5s
// Areas of simple shapes. The first comment of a file is about all of it.

// ---- Flat ones ----

// The area of a rectangle. A comment belongs to what is right below it, and also
// to single lines that follow without a gap.
pub fn area(w: f64, h: f64): f64 => w * h;

pub stu Box {
    w: f64, // or behind a field
    h: f64,
}
```

A line like the third one starts a section. What is further to the right than the
rest of a comment is code, `- ` begins the entry of a list, and `code` can stand
between backquotes.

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

### lsp

`o5s lsp` is for editors: a language server that talks over the standard input and
output. [Editors](editors.md) tells what it can do and how to start it.

### bench

```text
o5s bench [files]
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

### add, remove, fetch, update

| | |
| :--- | :--- |
| `o5s add <url>[@version]` | Brings in a package from a git repository, or a directory as it is |
| `o5s remove <name>` | Takes it out |
| `o5s fetch` | Gets the packages that `o5s.lock` names |
| `o5s update [name]` | Takes the newest versions that do not break anything |

[Packages](packages.md) tells the rest.

### new, init, doctor, completions

| | |
| :--- | :--- |
| `o5s new <name>` | A directory with a first program and a test. The name can be a path |
| `o5s init` | The same in this directory. A `.gitignore` that is there gets a line for `bin/` |
| `--game` | For both: a small game with a window, a sprite, sound and a test. See [Small programs](small-programs.md) |
| `o5s doctor` | What works on this machine |
| `o5s completions <shell>` | Completions for bash, zsh or fish: commands, their flags and files |

## Flags for all commands

| | |
| :--- | :--- |
| `-h`, `--help` | Help, also for one command |
| `-V`, `--version` | |
| `--color <when>` | `auto`, `always` or `never`. `auto` looks for a terminal, and at `NO_COLOR` and `CLICOLOR_FORCE`, of which the first one wins |

## Messages

On a terminal a mistake is shown in its place, together with the declaration that
it does not fit:

```text
  error expected `f64`, but this is `str`
     ╭─ shapes.o5s:3:13
   1 │ con Io = @("std.io");
   2 │ fn area(w: f64, h: f64): f64 => w * h;
     │         ┯
     │         ╰─ `w` of `area` has the type `f64`
   3 │ Io.out(area("two", 3));
     │             ━━┯━━
     │               ╰─ `s.num()` reads a number from text
     ╵
```

A program that fails while running shows the same for every call on the way there,
from the inside out. Of a line that is too long there is the part around the mark,
and `�` stands for what a terminal cannot show.

Pipes and files get one line for each mistake that every editor can read, with the
source below it. The other place follows as a `note`:

```text
shapes.o5s:3:13: error: expected `f64`, but this is `str`; `s.num()` reads a number from text
    Io.out(area("two", 3));
                ^
shapes.o5s:2:9: note: `w` of `area` has the type `f64`
    fn area(w: f64, h: f64): f64 => w * h;
            ^
```

`NO_COLOR` and `--color never` take the colours away and leave the form;
`--color always` gives a pipe what a terminal gets.

## Exit codes

| Code | |
| :--- | :--- |
| 0 | Everything went well |
| 1 | A mistake in the source, a failed test, a program or a task that failed, a program larger than `--max-size`, or something to do for `fmt --check` |
| 2 | `o5s` could not do what the command line says: a file is missing, the C compiler fails, or no test fits `--filter` |
| 130 | Someone stopped it with ctrl-c |
| other | What the program gave to `Io.exit(code)`, or 128 and the number of the signal that ended it |
