# Small programs

[Index](README.md) · Previous: [Examples](examples.md) · Next: [Limits and errors](limits-and-errors.md)

How to build programs of a few KB, what makes them larger, and how to write small games.

[Building](#building) · [What things cost](#what-things-cost) · [Rules](#rules) · [Games](#games) ·
[A whole game in 1.7 KB](#a-whole-game-in-17-kb)

## Building

```sh
o5s build --bare                      # no C library: Linux and Windows on x86-64, WebAssembly
o5s build --bare --small              # as small as possible, and slower where it calculates
o5s build --bare --small --pack       # unpacks itself when it starts
o5s build --bare --small --terse --pack  # and fails without saying why
o5s build --bare --small --terse --squeeze  # the same, tried in many ways
```

| Flag | |
| :--- | :--- |
| `--bare` | A static file with nothing in it but the program and the parts of the runtime that it uses. [What such a program can do](cli.md#build) |
| `--small` | `-Os` instead of `-O2`, and with `--bare` [some more](cli.md#fast-and-small) |
| `--hot <file>` | Fast where the time goes, small elsewhere. [`o5s run --profile --save` writes the file](cli.md#fast-and-small) |
| `--terse` | A failure only says `runtime error`: 0.5 to 0.8 KB less, and [every check stays](cli.md#without-the-words-of-failures) |
| `--pack` | Half to three quarters of the size, for a start that takes some milliseconds longer. [What else it costs](cli.md#programs-that-unpack-themselves) |
| `--squeeze` | `--pack`, and [some 30 flags of the C compiler tried](cli.md#the-smallest-file) for 5 seconds and longer: another 1 to 5% |
| `--sizes` | [Which parts there are](cli.md#what-a-program-is-made-of), and which line of the program asked for each |
| `--max-size 16K` | Fails when the program is larger. As `max-size` below `[build]` in `o5s.ini` it holds for each build |

A program can stay fast and get small: save a profile once, keep the file beside the program, and
build with `--bare --hot hot.txt --pack`.

`--pack` and `--sizes` are only for Linux.

Where there is no `--bare`, the same flags without it still help. Such a program needs the C
library of the system, and is some 7 to 10 KB larger.

## What things cost

Whole programs with one feature each. Those that need a number the compiler cannot foresee have
a function for it, and most print something so that nothing can be left out. What a row has more
than ``prints an `i64` `` is about what the feature costs. Several of them together cost less than
their sum, as they share parts.

<!-- sizes -->
Bytes on Linux with x86-64 and gcc 16.2.1, 2026-12-29.

| Feature | `--bare` | `--bare --small` |
| :--- | ---: | ---: |
| empty | 191 | 191 |
| prints "Hello, world!" | 242 | 242 |
| fails with `panic` | 632 | 608 |
| prints an `i64` | 872 | 424 |
| prints a `bool` | 496 | 384 |
| prints a list | 2,352 | 1,496 |
| prints a struct | 1,376 | 1,016 |
| template with an `i64` | 896 | 456 |
| template with `{n:06}` | 1,488 | 600 |
| template with a `str` | 792 | 432 |
| template with an `f64` | 2,672 | 1,640 |
| template with `{x:.0}` | 1,320 | 952 |
| template with `{x:.1}` | 1,368 | 984 |
| `f64` to `i64` | 928 | 488 |
| `f64` to `f32` | 568 | 456 |
| `i64` to `u8` | 1,552 | 744 |
| array with a checked index | 1,424 | 824 |
| list of `i64` | 1,640 | 992 |
| list of structs | 1,720 | 1,048 |
| `keep` with a function | 1,920 | 1,232 |
| `sort` | 3,096 | 1,976 |
| map of `i64` | 2,432 | 1,344 |
| map of `str` | 2,520 | 1,576 |
| joins text in a loop | 976 | 904 |
| bytes of a text | 1,408 | 888 |
| closure | 880 | 432 |
| `jmp` over an enum | 800 | 456 |
| `mem` | 3,064 | 2,008 |
| reads a line | 1,232 | 856 |
| `Io.env` | 1,352 | 920 |
| `Io.clock` | 1,496 | 944 |
| `Rng.between` | 968 | 592 |
| `Rng.next` | 656 | 544 |
| `Mat.sqrt` | 552 | 440 |
| `Mat.sin` | 1,960 | 1,768 |
| `Mat.sin` and `Mat.cos` | 2,024 | 1,816 |
| `Mat.atan2` | 1,224 | 1,016 |
| `Mat.exp` | 944 | 816 |
| `Mat.pow` | 2,776 | 2,360 |
| rest of an `f64` | 1,064 | 776 |
| `std.jsn`, reads and prints | 18,168 | 11,344 |
| a window, with keys | 4,568 | 3,608 |
| the same in a terminal | 10,592 | 5,576 |
| plays a tone | 2,272 | 1,544 |
| plays a tune | 3,040 | 2,212 |
| `std.draw`, a box | 3,128 | 1,896 |
| `std.draw`, a disc | 3,816 | 2,472 |
| `std.draw`, text | 3,528 | 2,552 |
| `std.draw`, a sprite | 3,784 | 2,616 |
<!-- end -->

The programs are in [tests/sizes.txt](../tests/sizes.txt).
`bin/o5s run tests/sizes.o5s bin/o5s --write` measures them again and writes this table.

## Rules

- **Print whole numbers, or `{x:.1}`.** `{x}` of an `f64` finds the shortest text that gives
  exactly this number again, and carries tables for that. `{x:.1}` and `{i64(x)}` do without.
- **Lists of structs instead of maps.** A list is needed anyway, and searching ten elements takes no
  time. A map brings hashing and a table that grows.
- **One number for a color,** `0x4FD1C5`, instead of three or four.
- **Arrays of numbers in a `sta`.** `sta level: [4096]u8;` costs nothing with `--bare`, however
  long it is, if the program never puts another array in its place: it lies beside the program
  instead of on the heap, and so do those with numbers to begin with. When there are no other
  objects either, no lists, no closures and no text that is made while it runs, the heap goes as
  well, and that is another 100 to 200 bytes. A struct with nothing but numbers in a `sta` is the
  same, and so `std.rng` needs no heap.
- **Write a text where you make it.** `Io.out("{n} points")`, `panic "no {n}"` and `Io.err` put
  each part where it goes, and there never is an object. `let s = "{n} points";` makes one. When
  every template of the program is only written, what makes texts is not there at all.
- **`Sys.at(Io.env("DISPLAY") ?? "")`** gives the place where the system has put that text already.
  With `Io.env("DISPLAY")` for anything else it is copied first. `Io.args().len` makes no list.
- **`m[i] = u8.wrap(x)` costs nothing.** An element keeps the lowest bits by itself; the word only
  says that this is meant, and without it there is a warning. `u8(x)` is a check.
- **Arrays of structs instead of numbers with an offset.** With `--bare --small` the elements of
  `sta all: [134]Thing;` lie side by side as well, and `all[i].x` is as short as `m[i * 8 + 1]`. An
  element still is an object like any other: `let t = all[3];` can be kept, passed on and compared.
  This holds for all arrays of a type together, and only while nobody could tell. So the program
  must not put another object in a place (`all[i] = t`, `swap`, `sort`, `fill`), begin with one
  that has a name already (`[2]Thing{t, t}`), cut a part out (`all[1..]`), or copy the array or an
  element with `|all|`. Give an element new values in its fields instead of replacing it. In a
  program with `mem`, such an array also has to be made outside of loops.
- **Make objects once.** What stands outside of loops, in the main program or in a function with a
  single call there, lies beside the program: `let ship = Thing { x: 5 };` needs no heap and no code,
  as far as the values are known.
- **Steps that stand in the program.** `lop |i| 16..2144 by 16` knows its last `i`, so neither
  the steps are counted nor `m[i + 15]` checked. `by n` has to look at `n` first.
- **Compare with the length itself.** `lop |i| text.len`, `lop i < list.len`, `if i + 2 < s.len`, the
  same with a `let n = s.len`, and `lop |x, i| list { list[i] = x + 1; }`: what stands there is
  not checked again for `s[i]`, `s[i + 2]` or `s[i - 1]` when `i` starts at 1. A text can be
  passed around in between. After a call a list may be shorter, and a field another one, so they
  are checked.
- **Say how often.** After `lop 40 { x += 7; }` it is known how large `x` can be, so `m[x]` needs no
  check. With `lop n` it does, unless something says how large `n` is.
- **Names of keys only for asking.** `win.key("left a")` is a number or two in the program, and
  lists of such names are lists of numbers. A single one that the program also shows, or that it
  reads from somewhere, brings all names and the search for them: some 300 bytes. What a program never asks a window
  for is not in it either: `win.hit`, the buttons of the mouse, its place and its wheel cost 20 to
  100 bytes each.
- **`Sys.call` instead of an `asm fn` for a system call.** Of a number that stands in the program
  the compiler knows how many arguments the system looks at, and leaves out the rest. An
  `asm fn` that takes an `i64` is enough for texts and arrays too: `f(Sys.at(text))`.
- **Fields may stay that only some programs need.** With `--bare` one that nobody reads takes no
  room, and what is worked out only for it is not there: `win.fps` and the mouse of a window cost
  something once a program asks for them.
- **Few arguments for functions that are called in many places.** Each call has to put all of
  them in place. What stays the same for many calls belongs into a field.
- **Make things while starting instead of storing them:** a level from a number, noise, a
  gradient, a sound. `Rng.gen(7)` gives the same numbers on each machine.
- **Recursion that ends for sure costs nothing.** When a function calls itself with
  `deep - 1`, and the compiler sees that `deep` only goes from 5 to 0, nobody looks at how deep
  the calls are. All others do that for some 100 bytes, and 10 more for each such function.
- **Failures are cheap.** Checked indexes and messages with a line together cost about
  1 KB, once, and most of that are the messages: with `--terse` the checks stay and the words go. A
  check that is never needed takes some 10 bytes then, so there is no reason to write a
  mask only to get rid of it. For an overflow `o5s build` checks nothing, so `@wrp` makes nothing smaller.
- **Look before you change something.** `--sizes` names the line that brought the largest part in.
  It is often a single one. It also lists the checks that are left with their lines, and together
  with `--pack` it says what each part takes in the packed file.

## Games

```sh
o5s new stars --game
cd stars
o5s run -w
```

This makes a game of 66 lines with a window, a sprite, keys, sound, points and a test.
[examples/dig.o5s](../examples/dig.o5s) is a complete one: caves from a number, stones that fall,
bats, in a window or in the terminal. With `--bare --small --squeeze` the first is a file of 5,336
bytes and the second one of 11,196. For how far this goes, see
[below](#a-whole-game-in-17-kb).

**Where they run.** A window opens on Linux, on Windows, in browsers, and on macOS with XQuartz.
The terminal works everywhere but in browsers. The same program makes all of them:

```sh
o5s build main.o5s --bare                                                 # this system
o5s build main.o5s --bare --cc x86_64-w64-mingw32-gcc -o game.exe         # Windows
o5s build main.o5s --bare --cc "zig cc -target wasm32-wasi" -o game.html  # a page, to open or to upload
```

Bytes with `--bare`, 2026-12-29. The compiler for WebAssembly gets `-Os`, the others `-O2`.

| Program | Linux, gcc | Windows, MinGW | Windows, zig | `.wasm` | page |
| :--- | ---: | ---: | ---: | ---: | ---: |
| `o5s new --game` | 11,216 | 13,312 | 12,800 | 8,393 | 15,853 |
| [dig](../examples/dig.o5s) | 31,584 | 35,328 | 31,232 | 20,407 | 23,509 |

**The loop.** [`std.win`](standard-library.md#stdwin) opens a window with a picture of dots. `win.frame()`
shows it and waits for the next 1/60 of a second:

```text
let win = Win.try_open(160, 100, "Game", 5) ?? Win.term(160, 100, "Game");
let d = Draw.on(win);
lop win.frame() {
    if win.hit("escape") { out; }
    // Moves with `win.key(...)` and `win.dt`, then draws all of it again.
}
```

- `win.key` is for what goes on while a key is down, `win.hit` for what happens once. Both take
  several names: `win.key("left a")`.
- Multiply speeds with `win.dt`. A game that goes from field to field adds up `win.dt`, and makes
  a step whenever a tenth of a second or so is full.
- In most terminals a key counts as down for 0.12 seconds after each press. Games in steps play
  well there, those that need two keys at once do not.
- Leave `Win.term` out if nobody needs it: it costs more than the window itself.

**Rules apart from the picture.** A struct with a method `step(...)` that knows nothing of the
window can be tested with `tst`, and `o5s test` never opens one, because it does not run what
stands outside of functions.

**Drawing.** [`std.draw`](standard-library.md#stddraw) paints into the window, or into a picture in memory.
For tiles, put them side by side in one text and copy parts of it. Blanks between them do not count:

```o5s
con Draw = @("std.draw");
// A wall, a stone, a gem.
con Tiles = Draw.sprite("
    ###- .oo. .gg.
    ###- oooo gggg
    ---- oooo .gg.
    #-## .oo. ..g.
", "#-og", [0x76849A, 0x465166, 0xA3ADB8, 0x38D9C0]);
let d = Draw.sheet(64, 48);
fn tile(d: Draw.Pen, k: i64, x: i64, y: i64) { d.copy(Tiles, x, y, k * 4, 0, 4, 4, Draw.Clear); }
tile(d, 2, 10, 10);
Io.out("{d.pixels[10 * 64 + 11]:x}"); // => 38d9c0
```

[examples/sprite.o5s](../examples/sprite.o5s) turns a picture into such a text.

**Sound.** [`std.snd`](standard-library.md#stdsnd) has tones that slide, tunes as text and lists of numbers.
`win.frame()` keeps it going, and without a sound server there is silence.

```text
Snd.tone(880, 1320, 0.12, 0.2, "triangle");          // picks something up
Snd.tone(140, 50, 0.1, 0.2);                         // something heavy lands
Snd.tone(3000, 200, 0.5, 0.4, "noise");              // something bursts
Snd.play("c5 e g c6:3", 600, 0.25, "square");        // done
```

A program gets only those waves that it names, and only what it calls of `std.snd`.
With `--small --pack` the first tone of a game takes about 650 bytes, each further one 25 to 40, a
second wave some 130 and tunes 450. That holds for names, tunes and numbers that stand in the
program, also in a variable or behind a `?:`. One wave whose name only shows while it runs brings
all five, and a tune that is made while it runs is copied, which takes 100 bytes more.

**Files.** `@str("level.txt")` puts a file into the program as text and `@gz("level.txt")` puts it there
packed, which `Zip.gunzip` of [`std.zip`](standard-library.md#stdzip) turns back. What unpacks it takes
about 11 KB, so with `--bare` that is worth it for more than some 25 KB of text. For less, and with
`--pack`, which packs everything anyway, `@str` makes the smaller program.

## A whole game in 1.7 KB

[examples/spaceship.o5s](../examples/spaceship.o5s) has a ship that turns and drifts, rocks that
break in two, twice, shots, three lives, points, and sound. More rocks come all the time, and each
time they are faster.

```sh
o5s build spaceship.o5s --bare --small --squeeze
```

| Flags | Bytes |
| :--- | ---: |
| `--bare` | 3,300 |
| `--bare --small` | 2,932 |
| `--bare --small --pack` | 1,701 |
| `--bare --small --squeeze` | 1,675 |

`--sizes` with `--pack` tells where they are: 1,209 the program, 183 its constants, 304 what
unpacks it and the head of the file, and 5 the runtime. So there is nothing left to leave out but
the game. What makes that possible, from the most to the least:

- **No module.** `std.win`, `std.draw` and `std.snd` make a game that runs everywhere, for some 3.5 KB
  more. This one speaks to the X server and to the sound server by itself: it opens two sockets, sends
  what stands ready in a text and in an array, and then one list of small boxes for each picture. So it is
  only for Linux on x86-64, takes for granted that `DISPLAY`, `XAUTHORITY` and `XDG_RUNTIME_DIR` are
  set, and crashes without a word where they are not.
- **One array for everything.** `sta m: [0x20000]i32;` has what flies, the keys, the sound and the
  picture, with a `con` for each place. No heap, no list, no text that is made while it runs. A
  field in a struct would be as short here, but the servers read and write the same array.
- **One way for each thing.** The ship, the shots, the rocks and the lives are the same function
  `shape`: eight corners, and four bits of a number say how far each is out. The digits are three
  bits for each corner. All of them end in `line`, and the sound of a shot and of a rock is one
  function with two numbers.
- **Numbers that go around.** The screen is 2^32 wide, so what flies out on one side comes in on the
  other without a line for it. That is what `@wrp` is for: `o5s test` and `o5s run` do the same then as
  the small file. Nothing gets smaller by it, for `o5s build` never looks for an overflow.
- **No check is left.** Each index comes from a loop with ends that stand there, or has an `&` that
  the game needs anyway, as in `m[Last] + 16 & 1023`. `--sizes` says so: *Nothing is checked while it
  runs*. So `--terse` changes nothing either.
- **`i32` everywhere** but for addresses, since instructions with 64 bits are one byte longer.
- **What looks alike packs well.** The same order of `x` and `y` in each line, the same form of loop, and
  long rows of zeros in `Text` cost next to nothing. In which order the places in `m` are has made
  the last 8 bytes: that one was found by trying, and so was the order of the functions.

`tst` blocks fit in as well. They ask what `sine` and `line` give, and stand in no file that `o5s
build` makes. The rest of the program stands outside of functions, so `o5s test` opens no window.

Few programs have to be this small. The usual way is `o5s new --game`, and then `--sizes` from time to
time.
