# O5Script

A small typed language with short keywords. It starts like a script, runs
as machine code, and its compiler is written in itself.

```o5s
con Io = @("std.io");

stu Song {
    title: str,
    bpm: f64,
    plays: i64 = 0,

    fn pace(): str => jmp $bpm {
        0..100 => "slow",
        100..160 => "steady",
        _ => "fast",
    },
}

let songs = [
    Song { "Glass", 92.5, 3 },
    Song { "Rush", 187, 12 },
    Song { title: "Tide", bpm: 128 },
];
songs.sort_by(fn(a, b) => a.plays > b.plays);
lop |s, i| songs {
    Io.out("{i + 1}. {s.title:<6} {s.bpm:6.1} bpm, {s.pace()}");
}

let least = 3;
let known = songs.keep(fn(s) => s.plays >= least);
Io.out("{known.len} of {songs.len} were played {least} times or more");
```

```text
1. Rush    187.0 bpm, fast
2. Glass    92.5 bpm, slow
3. Tide    128.0 bpm, steady
2 of 3 were played 3 times or more
```

Any call can run beside the others, on all processors:

```o5s
fn fib(n: i64): i64 => n < 2 ? n : fib(n - 1) + fib(n - 2);

let large = asy fib(27);
let small = wat [10, 11, 12].map(fn(n) => asy fib(n));
Io.out("{small} {wat large}"); // => [55, 89, 144] 196418
```

- **Types without the typing.** Every value has a type, but you write them only
  where they help. `?str` may be `nul`, `str` never is, and the compiler makes
  you look.
- **Two ways to run.** `o5s run` turns the program into machine code in about a
  millisecond, without a C compiler. `o5s build` makes a small executable through
  C.
- **No surprises in numbers.** A number is an `i32` until you say `i64`, none loses digits
  on its way to a smaller type unless you ask for it, and overflow is an error while you work
  on a program. What `o5s build` makes lets it wrap around. `7 / 2` is `3`, `7 / 2.0` is `3.5`.
- **One spelling for each thing.** `fn` begins every function and `op` every operator, `$x` is a
  member of the value itself, `==` compares contents and `===` asks for the same object. What
  the compiler finds odd it says, and `@shh` in front tells it that you mean it.
- **No garbage collector.** Memory is taken by moving a pointer. A `mem { }`
  block gives back everything it used, except what is still needed.
- **Tasks that share nothing.** `asy f(x)` runs beside the rest, on all
  processors, and `wat` takes the result. There can be hundreds of thousands, and
  no data races.
- **A large standard library.** Files, a web server with https and web sockets,
  JSON, SQLite, screens in the terminal, regular expressions, big numbers and more,
  in 40 modules. Only what a program uses gets into it.
- **Everything in one file.** `o5s` also formats, tests, measures, shows where the
  time goes, brings in packages and helps editors while you type.
- **Fits into other programs.** A C library and a .NET package compile scripts at
  run time, with limits on time and memory.

**Documentation:** [Overview](docs/overview.md) ·
[Language guide](docs/language-guide.md) ·
[Standard library](docs/standard-library.md) · [Command line](docs/cli.md) ·
[Packages](docs/packages.md) · [Editors](docs/editors.md) ·
[Embedding](docs/embedding.md) · [Chips](docs/chips.md) ·
[Small programs](docs/small-programs.md) · [Examples](docs/examples.md) ·
[Programs to try](examples/README.md) ·
[Limits and errors](docs/limits-and-errors.md) · [Specification](SPEC.md)

## Get started

You need a C compiler (`cc`, or `gcc` on Windows) once, to build the compiler from its own output:

```sh
./bootstrap.sh          # makes bin/o5s
bin/o5s doctor          # shows what works on this machine
ln -s "$PWD/bin/o5s" ~/.local/bin/o5s    # so that `o5s` works everywhere

o5s new hello           # a first program
cd hello
o5s run
```

`o5s run` and `o5s test` need an x86-64 processor with Linux or Windows. On other
machines `o5s build`, and `o5s run --native`, go through a C compiler.

## The command line

```text
o5s new game                 start a program; `o5s init` does it in this directory
o5s run                      run the program here, or one file: o5s game.o5s
o5s run -w                   run it again after every change
o5s build                    make bin/game, an executable
o5s test                     run the `tst` blocks of every file here
o5s check                    find mistakes without running anything
o5s fmt                      put files in good order
o5s bench a.o5s b.o5s        compare how long programs take
o5s run -p                   show which functions and lines take the time
o5s doc fs.read              show what a module or a function does
o5s add <url>                bring in a package from a git repository
o5s repl                     try things out, line by line
```

A mistake is shown where it is, all of them at once:

```text
hud.o5s:4:8: error: there is no `cuont`; did you mean `count`?
    Io.out(cuont);
           ^
```

[Command line](docs/cli.md) has all commands and flags.

## Speed

Against LuaJIT 2.1 with its JIT on, the best of three runs of whole processes, on
a Ryzen 9 9950X with GCC 16. Above 1x, O5Script is faster.

| Program | `o5s build` | `o5s run` | LuaJIT | build | run |
| :--- | ---: | ---: | ---: | ---: | ---: |
| calls | 82 ms | 119 ms | 711 ms | 8.7x | 6.0x |
| sieve | 114 ms | 151 ms | 687 ms | 6.0x | 4.6x |
| mandelbrot | 121 ms | 138 ms | 348 ms | 2.9x | 2.5x |
| nbody | 157 ms | 204 ms | 349 ms | 2.2x | 1.7x |
| spectral | 67 ms | 71 ms | 70 ms | 1.0x | 1.0x |
| fannkuch | 90 ms | 115 ms | 196 ms | 2.2x | 1.7x |
| matmul | 133 ms | 137 ms | 146 ms | 1.1x | 1.1x |
| trees | 19 ms | 37 ms | 457 ms | 24.5x | 12.5x |
| strings | 56 ms | 101 ms | 331 ms | 5.9x | 3.3x |
| maps | 144 ms | 181 ms | 217 ms | 1.5x | 1.2x |
| structs | 96 ms | 113 ms | 103 ms | 1.1x | 0.9x |
| **geometric mean** | | | | **3.0x** | **2.3x** |

`spectral`, `matmul` and `structs` are simple loops over numbers. LuaJIT makes
the same machine code for those, so there is no lead to be had without changing
the order of additions, and with it the result. `trees` gains so much because it
frees memory with `mem` instead of collecting garbage.

Repeat it with `bin/o5s run bench/run.o5s`; the sources are in [bench](bench).

## Small programs

`o5s build --bare` makes programs for Linux without a C library, and only what a program uses gets into
it. The standard library has a window, drawing and sound for small games. `o5s new --game` starts one, and
[Small programs](docs/small-programs.md) shows what each feature costs.
[spaceship](examples/spaceship.o5s), a whole game with rocks, shots and sound, is a file of
1,675 bytes with `--bare --small --squeeze`.

<!-- sizes -->
Bytes on Linux with x86-64 and gcc 16.2.1, 2026-12-29.

| Program | `o5s build` | `--bare` | `--bare --small` | `--bare --small --pack` |
| :--- | ---: | ---: | ---: | ---: |
| prints "Hello, world!" | 7,232 | 242 | 242 | 242 |
| `o5s new --game`: a window, a sprite, keys, sound | 21,160 | 11,216 | 8,864 | 5,440 |
| [snake](examples/snake.o5s) in the terminal | 37,976 | 28,784 | 19,784 | 10,078 |
| [dig](examples/dig.o5s): a window or the terminal, sound, caves from a number | 43,720 | 31,584 | 20,952 | 11,615 |
| [spaceship](examples/spaceship.o5s): a window, lines, sound, only for Linux | 9,612 | 3,300 | 2,932 | 1,701 |
<!-- end -->

## The compiler compiles itself

`compiler/*.o5s` is some 25,000 lines of O5Script. `bootstrap/o5.c` is what it
made of itself. `bootstrap.sh` builds that file, uses it to compile the sources,
and uses the result to compile them again. Both have to write the same C, byte
for byte.

| Directory | |
| :--- | :--- |
| `compiler/` | The compiler, the command line, and the runtime in C |
| `bootstrap/` | The compiler as C, to start from |
| `std/` | The standard library |
| `include/` | `o5script.h`, the C interface for embedding |
| `src/O5Script/` | The .NET package |
| `examples/` | Programs to run and change: a chat, a ray tracer, a maze, a game of 1.7 KB |
| `tests/`, `bench/` | Tests and benchmarks |
| `editors/` | Files for VS Code, Zed, Vim and Neovim, see [its page](editors/README.md) |

```sh
bin/o5s run tests/run.o5s bin/o5s        # the language, and programs that must fail
bin/o5s run tests/docs.o5s bin/o5s       # every example in the documentation
bin/o5s run tests/fuzz.o5s bin/o5s 100   # random programs, three ways, same output
dotnet test tests/O5Script.Tests         # the .NET package
```

## License

MIT, see [LICENCE.md](LICENCE.md).
