# Standard library

[Index](README.md) · Previous: [Language guide](language-guide.md) · Next: [Command line](cli.md)

**Always there:** [text](#text) · [lists and arrays](#lists-and-arrays) ·
[maps](#maps) · [numbers](#numbers) · [optionals](#optionals) ·
[every value](#every-value) · [conversions](#conversions)

Everything else is a module that you give a name:

```o5s
con Mat = @("std.mat");
Io.out(Mat.sqrt(2)); // => 1.4142135623730951
```

| | |
| :--- | :--- |
| Console, files, system | [`std.io`](#stdio) [`std.fs`](#stdfs) [`std.pth`](#stdpth) [`std.os`](#stdos) [`std.sys`](#stdsys) [`std.tim`](#stdtim) |
| Command lines | [`std.arg`](#stdarg) [`std.ter`](#stdter) [`std.tui`](#stdtui) [`std.log`](#stdlog) |
| Games, pictures and sound | [`std.win`](#stdwin) [`std.draw`](#stddraw) [`std.snd`](#stdsnd) |
| Tasks | [`std.tsk`](#stdtsk) |
| Network | [`std.net`](#stdnet) [`std.web`](#stdweb) [`std.url`](#stdurl) |
| Data formats | [`std.jsn`](#stdjsn) [`std.tom`](#stdtom) [`std.xml`](#stdxml) [`std.csv`](#stdcsv) [`std.ini`](#stdini) [`std.enc`](#stdenc) [`std.bin`](#stdbin) [`std.zip`](#stdzip) |
| Databases | [`std.sql`](#stdsql) |
| Text | [`std.txt`](#stdtxt) [`std.chr`](#stdchr) [`std.rex`](#stdrex) [`std.ver`](#stdver) |
| Collections | [`std.col`](#stdcol) |
| Numbers | [`std.mat`](#stdmat) [`std.big`](#stdbig) [`std.vec`](#stdvec) [`std.bit`](#stdbit) [`std.rng`](#stdrng) [`std.nos`](#stdnos) [`std.hsh`](#stdhsh) |
| Chips without a system | [`std.mcu`](chips.md#stdmcu) |
| Debugging | [`std.dbg`](#stddbg) |

`con Std = @("std");` has all of them as `Std.Io`, `Std.Mat` and so on.

Some things are the same everywhere:

- What can fail for a reason outside of the program gives a
  [`!T`](#what-can-fail): the value, or the reason in words, which also names the
  file or the host. `!()` is the same without a value. Where there is only one
  reason, as when a text is no number or a key is not there, it is a `?T`. What is
  a mistake in the program, such as a wrong index, stops it.
- What is read piece by piece (`f.line()`, `c.read()`, `rows.next()`) gives `nul` at
  the end. A field `bad` tells whether that was a failure; it is `""` if not.
- Times are an `f64` of seconds. A limit `seconds: ?f64 = nul` means: as long as it
  takes, unless you say otherwise.
- Paths use `/`, on Windows too.
- Only what a program uses gets into it.

## Text

| | |
| :--- | :--- |
| `s.len` | Length in bytes |
| `s[i]`, `s[a..b]` | One byte as a `u8`, a part |
| `s.starts(t)` `s.ends(t)` `s.has(t)` | `bool` |
| `s.find(t, from = 0)` `s.rfind(t)` | `?siz`, where the first or last `t` is |
| `s.count(t)` | How often it is there |
| `s.split(by)` | `[]str`. `"a,,b"` has three parts |
| `s.split_once(by)` `s.rsplit_once(by)` | `?(str, str)`, what is before and after the first or last one |
| `s.words()` `s.lines()` | `[]str`, without spaces and line ends |
| `s.replace(old, new)` | Every `old` |
| `s.trim()` `s.trim_start()` `s.trim_end()` | Without white space |
| `s.trim_of(set)` | Without the bytes in `set` at both ends |
| `s.strip_start(t)` `s.strip_end(t)` | Without `t`, if it is there |
| `s.pad_start(n, by = " ")` `s.pad_end(n, by = " ")` | Filled up to `n` characters |
| `s.times(n)` | `n` copies, one after the other |
| `s.upper()` `s.lower()` `s.capital()` | ASCII letters only |
| `s.alike(t)` | Equal but for small and large letters |
| `s.cmp(t)` | Less than 0 when it comes before `t`, 0 when it is the same |
| `s.int(base = 10)` `s.flo()` `s.num()` | A whole number, and one with a fraction: a `?T` of the type that is wanted there, or else `?i32` and `?f64`. `nul` if the whole text is not a number, or one too large |
| `s.i64(base = 10)` `s.u8()` `s.siz()` `s.f32()` ... | The same for exactly this type; there is one for each |
| `s.chars()` `s.char_count()` | The Unicode characters as `[]i32`, and how many |
| `s.bytes()` | `[]u8`, a copy that can change |

```o5s
if |(key, value)| "name = Ada".split_once("=") {
    Io.out("{key.trim()}: {value.trim()}"); // => name: Ada
}
Io.out("12x".int() ?? -1); // => -1
Io.out("ff".int(16)!); // => 255
Io.out("7".pad_start(3, "0")); // => 007
```

## Lists and arrays

| Lists only | |
| :--- | :--- |
| `l.push(x)`, `l.pop()` | At the end. `pop` of an empty list stops the program |
| `l.append(other)` | All elements of another list. A `[]u8` also takes a `str` |
| `l.insert(i, x)`, `l.remove(i)` | In the middle. `remove` returns the element |
| `l.swap_remove(i)` | Quicker, but the last element takes its place |
| `l.remove_by(f)` | Takes out all for which `f(x)` is true, and says how many |
| `l.cut(n)`, `l.clear()` | Drops everything from index `n` on, or all |
| `l.resize(n, x)` | Makes it `n` long, new places get `x` |

| Changes it in place | |
| :--- | :--- |
| `l.sort()`, `l.sort_on(f)`, `l.sort_by(before)` | Smallest first; by `f(x)`; or as `before(a, b)` says. Equal elements keep their order |
| `l.reverse()`, `l.rotate(n)` | `rotate` moves the first `n` to the end |
| `l.swap(i, j)` | |
| `l.fill(x)`, `l.fill(x, a, b)` | All of them, or those of `l[a..b]`, become `x` |
| `l.copy(other)`, `l.copy(other, i, a, b)` | Puts all of `other`, or `other[a..b]`, over what starts at index `i`, or at 0. It has to fit, and `other` may be `l` |

For numbers these two are many times as fast as a loop, so they are the way to clear
or move a picture:

```o5s
con W = 320;
sta frame: [W * 200]u32;
frame.fill(0x336699);
lop |y| 10..30 { frame.fill(0xFFFFFF, y * W + 5, y * W + 25); }
// One line up.
frame.copy(frame, from: W);
Io.out("{frame[9 * W + 5]:x}"); // => ffffff
```

| Gives something new | |
| :--- | :--- |
| `l[a..b]`, `l[a..]`, `l[..b]` | A part |
| `l.take(n)`, `l.drop(n)` | The first `n`, and all but those; a short list gives what it has |
| `l.map(f)`, `l.keep(f)` | `f(x)` for each `x`; those for which `f(x)` is true |
| `l.map_some(f)` | What `f` gives, without every `nul` |
| `l.flat()`, `l.flat_map(f)` | The elements of all lists in it, or of those that `f` gives |
| `l.zip(other)`, `l.zip(other, f)` | Pairs of what is at the same place, or `f(a, b)` |
| `l.part(f)` | Two lists: those for which `f(x)` is true, and the others |
| `l.chunks(n)`, `l.windows(n)` | Pieces of `n`; every `n` that are side by side |
| `l.group_by(f)`, `l.tally()` | A map from `f(x)` to a list of those `x`; how often each is there |
| `l.to_map()` | From pairs of keys and values |
| `l.uniq()`, `l.sorted()`, `l.reversed()` | |

| Looks at it | |
| :--- | :--- |
| `l.len`, `l[i]`, `l.first()`, `l.last()` | |
| `l.get(i)` | `nul` when there is none |
| `l.has(x)`, `l.find(x)`, `l.rfind(x)` | `bool`, and the first or last index as `?siz` |
| `l.find_by(f)`, `l.first_by(f)` | Index and element of the first for which `f(x)` is true |
| `l.any(f)`, `l.all(f)`, `l.count(f)` | |
| `l.fold(start, f)` | `f(f(start, a), b)` and so on |
| `l.sum()`, `l.product()`, `l.min()`, `l.max()` | |
| `l.sum_by(f)`, `l.min_by(f)`, `l.max_by(f)` | The last two give the element, not `f(x)` |
| `l.search(x)`, `l.place(x)` | In a sorted list: its index, or where it belongs |
| `l.same(other)` | Equal elements in the same order, all the way down |
| `l.join(by)` | One text |
| `l.wait()` | What a list of tasks gives; `wat l` is the same |

| Step by step | |
| :--- | :--- |
| `l.lazy()` | The elements one at a time, for what follows |
| `.map(f)`, `.keep(f)`, `.take(n)`, `.skip(n)` | Steps. Nothing runs yet |
| `.sum()`, `.count()`, `.fold(start, f)`, `.each(f)` | Go through all of them |
| `.any(f)`, `.all(f)`, `.first()` | Stop as soon as they know |
| `.list()` | They as a list |

No step makes a list, so this needs no memory, however many elements there are, and is as
quick as a loop:

```o5s
let sizes = [3, 8, 1, 9, 4];
let big = sizes.lazy().map(fn(n) => n * n).keep(fn(n) => n > 10);
Io.out(big.sum()); // => 161
Io.out(big.take(2).list()); // => [64, 81]
```

```o5s
let names = ["Grace", "Ada", "Alan"];
names.sort();
Io.out(names); // => [Ada, Alan, Grace]
names.sort_on(fn(n) => -n.len);
Io.out(names.join(" ")); // => Grace Alan Ada
Io.out(names.zip(names.map(fn(n) => n.len)).to_map()); // => {Grace: 5, Alan: 4, Ada: 3}
let (short, long) = names.part(fn(n) => n.len < 4);
Io.out("{short} {long}"); // => [Ada] [Grace, Alan]
Io.out([1, 2, 3, 4, 5].chunks(2)); // => [[1, 2], [3, 4], [5]]
```

## Maps

| | |
| :--- | :--- |
| `m.len` | |
| `m[k]` | The value; stops the program without one |
| `m[k] = v` | |
| `m.get(k)`, `m.pop(k)` | `?V`; `pop` also takes the entry out |
| `m.get_or_set(k, x)` | What is there, after putting `x` there if nothing was |
| `m.has(k)`, `m.del(k)` | `bool`, whether the key was there |
| `m.add(k, n)` | Adds to a number, which starts at 0 |
| `m.keys()`, `m.vals()`, `m.pairs()` | Lists; the last one of `(key, value)` |
| `m.map(f)`, `m.keep(f)` | A new map with `f(v)`; with the entries for which `f(k, v)` is true |
| `m.any(f)`, `m.all(f)` | Of `f(k, v)` |
| `m.find(x)`, `m.flip()` | The first key with this value; keys and values changed places |
| `m.merge(other)` | All of its entries too; those win |
| `m.sorted()` | In the order of the keys |
| `m.same(other)`, `m.clear()` | |

```o5s
let seen: {str: i64};
lop |w| "to be or not to be".words() { seen.add(w, 1); }
let list = seen.pairs();
list.sort_on(fn((word, n)) => -n);
lop |(word, n)| list.take(2) { Io.out("{word} {n}"); }
```

```text
to 2
be 2
```

## Numbers

| | |
| :--- | :--- |
| `x.abs()` `x.sign()` | How far it is from 0; -1, 0 or 1 |
| `x.min(y)` `x.max(y)` `x.clamp(lo, hi)` | |
| `x.mod(n)` | The remainder that is never negative: `(-1).mod(7)` is 6 |
| `x.pow(n)` `x.in(base)` | Of whole numbers: `255.in(16)` is `ff` |
| `c.char()` | The character with the number `c` as text: `'a'.char()` is `a` |
| `x.is_nan()` `x.is_finite()` `x.near(y, off = 1e-9)` | Of an `f64` or `f32` |
| `T.min` `T.max` `T.bits` | The ends of a number type such as `u8`, and how many bits it has |
| `T.wrap(n)` | The lowest bits of a whole number: `u8.wrap(257)` is 1 |
| `T.fit(n)` | `?T`; `nul` for a whole number that `T` has no room for |

A small number such as a `u8` has the methods of `int`, those of all whole numbers.

## Optionals

| | |
| :--- | :--- |
| `x.map(f)` | `f` of the value, or `nul` |
| `x.keep(f)` | The value if `f` of it is true, or else `nul` |
| `x.has(y)` | Whether it is there and equal to `y` |

## Every value

| | |
| :--- | :--- |
| `x.same(y)` | Whether both hold the same, all the way down: for lists, arrays, maps, enums with fields, and all that `==` compares but structs. Structs in them need an [`op ==`](language-guide.md#operators) |
| `T.all()` | The variants of a plain enum |
| `T.from(text)` | `?T` for numbers of all types, `bool`, `str`, plain enums and optionals |

## Conversions

| | |
| :--- | :--- |
| `i64(x)`, `u8(x)` ... | An `f64` without its fraction, a `bool` as 0 or 1, the number of an enum, any other number. Fails for what does not fit |
| `f64(n)`, `f32(n)` | |
| `"{x}"` | Any value as text |
| `bytes.str()` | The text in a `[]u8` |
| `Color(5)` | The variant of a plain enum with this number |
| `panic x` | Ends the program with `x` as the reason |
| `!"text"` | A `!T` without a value, with the text as the reason |

## What can fail

A `!T` has a value or the reason why there is none, see
[the guide](language-guide.md#things-that-can-fail).

| | |
| :--- | :--- |
| `r.ok()` | Whether there is a value |
| `r.why()` | Why there is none, or `""` |
| `r.opt()` | The value or `nul` |

## std.io

The console, and the shortest way to files.

| | |
| :--- | :--- |
| `out(x)`, `put(x)` | Print any value, with and without a new line |
| `err(x)`, `err_put(x)` | The same to the error output |
| `flush()` | Sends what was printed at once. Otherwise it goes out in larger pieces: at the end of a line if someone looks, before the program waits, and when it ends or fails |
| `line()`, `all()` | `?str`, the next line of input, `nul` at its end; everything that is left |
| `ask(question)` | Shows it and reads the answer |
| `read(path)` | `!str`, a whole file |
| `write(path, text)`, `append(path, text)` | `!()` |
| `remove(path)` | `!()` |
| `args()`, `env(name)` | `[]str`, the arguments of the program; `?str` |
| `run(command)` | Runs a shell command and gives its exit code |
| `exit(code)` | Ends the program |
| `clock()` | Seconds since some point, for measuring |
| `mem()` | Bytes of memory in use |

Scripts inside of a host may only print.

## std.fs

Files and directories.

| | |
| :--- | :--- |
| `read` `write` `append` | As in `std.io` |
| `lines(path)` | `![]str` |
| `replace(path, text)` | `!()`. Writes a file so that nobody ever finds half of it |
| `info(path)`, `link_info(path)` | `!Info` with `kind`, `size`, `time` and `mode` |
| `exists` `is_file` `is_dir` | `bool` |
| `size(path)` | `!i64` |
| `list(path)`, `walk(path)` | `![]str`, the names in a directory; `[]str`, the paths of all files below it. Sorted |
| `glob("src/**/*.c")` | The paths that fit a pattern. Names that start with a dot only fit one that says so |
| `make_dir(path)` | `!()`. With those around it |
| `remove(path)`, `remove_all(path)` | `!()` |
| `copy(from, to)`, `copy_all(from, to)`, `rename(from, to)` | `!()`. `copy_all` takes a whole directory; links in it stay links |
| `link(to, path)`, `link_to(path)` | `!()`, makes `path` a link; `!str`, where one leads |
| `chmod(path, "755")`, `cd(path)` | `!()` |
| `full(path)`, `cwd()` | `!str`; `str` |
| `temp()`, `temp_dir(name)` | Where files belong that nobody needs for long; `!str`, a new directory there |

For files that are read or written piece by piece there are `open(path)` to read,
`create(path)` for a new one, `extend(path)` to add to its end and `edit(path)` to
change what is there. Each gives a `!File`:

| | |
| :--- | :--- |
| `f.read(n)`, `f.line()` | `?str`; `nul` at the end, or when `f.bad` says why |
| `f.write(text)`, `f.flush()` | `!()` |
| `f.seek(at)`, `f.at()` | `!()`, below 0 it counts from the end; `i64` |
| `f.close()` | `!()`. Fails when something that was written did not arrive |

```o5s
con Fs = @("std.fs");
let dir = Fs.temp_dir()!;
fin Fs.remove_all(dir)!;
let f = Fs.create("{dir}/log.txt")!;
lop |i| 3 { f.write("line {i}\n")!; }
f.close()!;
Io.out(Fs.lines("{dir}/log.txt")!); // => [line 0, line 1, line 2]
Io.out(Fs.list(dir)!); // => [log.txt]
Fs.read("/none.txt") ?? |why| Io.out(why); // => `/none.txt`: No such file or directory
```

## std.pth

Paths as text; nothing here looks at files.

| | |
| :--- | :--- |
| `join(a, b)` | |
| `dir(p)` `name(p)` `stem(p)` `ext(p)` | Of `a/b.txt`: `a`, `b.txt`, `b`, `.txt` |
| `with_ext(p, ".md")` | |
| `parts(p)`, `clean(p)` | The names in it; without `.`, `..` and double slashes |
| `rel(from, p)` | How to get from one to the other |
| `is_abs(p)` | |
| `fits(p, pattern)` | `*` within a name, `**` for directories, `?`, `[a-z]`, `{a,b}` |

## std.os

The machine, this process and others. It has `args`, `env`, `exit` and
`run` of `std.io` too.

| | |
| :--- | :--- |
| `name()`, `cpu()`, `cores()`, `machine()` | `linux`, `x86-64`, 32 and the name in the network |
| `pid()`, `self()` | The number and the file of this program |
| `home()`, `user()` | |
| `set_env(name, value)`, `envs()` | |
| `sh(command)` | Runs a shell command; gives `code`, `out` and `ok()` |
| `quote(word)` | Text as one word of a shell command, whatever is in it |
| `start(args)` | Starts a program beside this one, without a shell: `!Process` with `wait()`, `running()`, `stop()` and `kill()` |

```o5s
con Os = @("std.os");
let r = Os.sh("echo hello");
Io.put("{r.code} {r.out}"); // => 0 hello
// What comes from elsewhere goes in as one word:
//     Os.sh("git commit -m {Os.quote(message)}")
```

## std.sys

System calls of Linux. Only programs that `o5s build --bare` makes for it have this, see
[Command line](cli.md#build).

| | |
| :--- | :--- |
| `call(n, a, b, c, d, e, f)` | Asks the system for number `n`, and gives what comes back, below 0 the number of a failure. What is left out is 0 |
| `at(x)` | Where the bytes of a text begin, or what a list or an array of numbers has in it |

Whole numbers go to the system as they are. Of a `str`, and of a list or an array of
numbers, it gets the address, which is good for this one call. It can write into lists
and arrays, and nobody looks whether they are long enough: `resize` a list before.

`at` gives that address as an `i64`, for a part of something, as in `Sys.at(text) + 14`, and
for what the system wants to find in memory. It is good until the list grows or a `mem`
around it ends. A text that stands in the program, and an array in a `sta` that never gets
another one, stay where they are.

```o5s
con Sys = @("std.sys");
if @bare && @os == "linux" {
    // `clock_gettime`: seconds and nanoseconds since 1970.
    let now: [2]i64;
    asr Sys.call(228, 0, now) == 0;
    Io.out(now[0]);
}
```

## std.tim

A moment is the seconds since 1970 in UTC as an `f64`. A `Date` is what a calendar
and a clock show for it somewhere.

| | |
| :--- | :--- |
| `now()`, `nanos()`, `clock()` | Seconds; an `i64` of nanoseconds; for measuring |
| `sleep(seconds)` | Holds up only the task that calls it |
| `watch()` | `w.time()` since then, `w.lap()` since the last lap |
| `utc(t)` `local(t)` `at_zone(t, zone)` `today()` `date(y, m, d)` | `Date` |
| `parse(text)` | `?Date` from `2026-12-25T09:30:00+09:00` and the like |
| `span(seconds)` | For people: `2.5s`, `4m 10s` |
| `is_leap(year)`, `days_in(year, month)` | |
| `minute` `hour` `day` `Months` `Days` | |

| Of a `Date` | |
| :--- | :--- |
| `year` `month` `day` `hour` `minute` `second` `nano` `zone` | |
| `d.time()` | The moment |
| `d.weekday()` `d.yearday()` `d.week()` | 1 is Monday |
| `d.add_days(n)` `d.add_months(n)` | |
| `d.text("%Y-%m-%d %H:%M")` | With the signs of `strftime` |

```o5s
con Tim = @("std.tim");
let d = Tim.date(2026, 1, 31);
Io.out(d.add_months(1).text("%A, %e %B %Y")); // => Saturday, 28 February 2026
Io.out((Tim.date(2026, 12, 25).time() - d.time()) / Tim.day); // => 328
```

## std.arg

The arguments of a program as a struct. Its fields are the flags, and `rest` gets
what is no flag.

```o5s
con Arg = @("std.arg");
stu Flags { output: str = "a.out", level: i64 = 3, quiet: bool, rest: []str }
let f = Flags {};
Arg.parse(f, ["-o", "x", "--level=5", "--quiet", "a.txt", "b.txt"])!;
Io.out(f); // => Flags { output: x, level: 5, quiet: tru, rest: [a.txt, b.txt] }
Io.out(Arg.parse(f, ["--level", "much"]).why()); // => `much` is no whole number for `--level`
```

`Arg.read(Flags {}, "Packs files.", { "output": "where to write" })` does it all
for a real program: it reads its arguments, explains a mistake and ends, and shows
a text for `--help`.

## std.ter

The terminal.

| | |
| :--- | :--- |
| `bold(s)` `dim` `italic` `under` `invert` | Text with a style |
| `red(s)` `green` `yellow` `blue` `magenta` `cyan` `white` `gray` `black` | |
| `rgb(r, g, b, s)`, `back(r, g, b, s)` | Any colour, for the text or behind it |
| `plain(s)` | Without all that |
| `is_tty()`, `has_colors()`, `colors(yes)` | Colours are off without a terminal and with `NO_COLOR` |
| `is_tty_in()`, `is_tty_err()` | The same as `is_tty()` for the input and the error output |
| `size()` | `cols` and `rows` |
| `Clear` `ClearLine` `Hide` `Show` `Enter` `Leave` `move(x, y)` `up(n)` | To be printed with `Io.put` |
| `bar(part)`, `progress(done, all, what)` | |
| `at_end(text)` | What the terminal gets when the program ends, also after a failure or ctrl-c, such as `Ter.Show + Ter.Leave`. `nul` sends it now |
| `raw(yes)`, `key(seconds)` | Single keys as `?str`: `a`, `한`, `enter`, `up`, `f1`, `ctrl_c`, `alt_x`; `unknown` for those without a name |
| `Mouse`, `NoMouse`, `mouse()` | To be printed: clicks and the wheel come as the keys `click`, `right_click`, `wheel_up` and `wheel_down`, or no more; where that was |
| `yes(question, usual)` | Asks until the answer is yes or no |

## std.tui

Programs that fill the terminal. Each round of the loop draws the whole picture,
and only what differs from the last one is written. So there is nothing to keep
up to date but the data of the program.

```text
con Io = @("std.io");
con Tui = @("std.tui");

let files = ["a.txt", "b.txt", "한글.txt"];
let at = 0;
let s = Tui.open()!;
fin s.close();
lop |key| s {
    jmp key {
        "up" => { at = (at - 1).max(0); }
        "down" => { at = (at + 1).min(files.len - 1); }
        "q" => { out; }
        _ => {}
    }
    let parts = s.area().rows([0, 1]);
    parts[0].box("Files").list(files, at);
    parts[1].put(1, 0, "q ends", Tui.Gray);
}
```

| | |
| :--- | :--- |
| `open(every = nul, mouse = fls)` | `!Screen`; fails without a terminal. `every` is the time between two rounds in seconds; without it only keys start one |
| `lop \|key\| s { }` | The key as `Ter.key` names it, `""` in the first round and when it is time for the next, `resize` when the window has another size. Ends with ctrl-c |
| `s.close()` | Gives the terminal back. The end of the program does so too, also when it fails or is stopped |
| `s.pause(f)` | Gives it back while `f` runs, for an editor or a shell |
| `s.w`, `s.h`, `s.every` | `every` can change while it runs |
| `s.area()` | All of the screen as an `Area` |

An `Area` is a rectangle. Places in it count from 0, and nothing gets out of it.

| Of an `Area` | |
| :--- | :--- |
| `a.rows(sizes)`, `a.cols(sizes)` | Areas below each other and side by side. Sizes from 1 on are lines or columns, those below are a share of all, and those with 0 get what is left: `[1, 0.3, 0]` |
| `a.part(x, y, w, h)`, `a.middle(w, h)` | |
| `a.box(title, look)` | A frame; gives the area inside |
| `a.fill(look)` | Clears it, for something on top of others |
| `a.put(x, y, text, look)` | One line; gives the column behind it |
| `a.text(text, look, from = 0)` | As many lines as it takes, from line `from` on; gives their number |
| `a.list(items, at = -1, mark)` | One on each line, with number `at` marked and in sight; gives the number of the first one shown |
| `a.table(names, sizes, rows, at = -1, mark)` | The same with columns |
| `a.meter(part, colors)` | A bar from 0 to 1 |
| `a.graph(values, most = 1, colors)` | The last values, two in each column; one line high or many |
| `a.input(i, look)` | A line that is being typed: `let i = Tui.Input {};`, `i.key(key)`, `i.text` |
| `a.cursor(x, y)`, `a.mouse()` | Shows the cursor there; `?(siz, siz)`, where the last click was |

A look is a number: `Tui.Bold | Tui.Red | Tui.on(Tui.Blue)`. There are `Black` `Red`
`Green` `Yellow` `Blue` `Magenta` `Cyan` `White` `Gray`, any other colour as
`rgb(0xFF8800)`, `on(color)` for the one behind the text, and `Bold` `Dim` `Italic`
`Under` `Invert`. `blend(colors, part)` is a colour between others, which are plain
numbers like those of `Tui.Heat`. Texts may also have the colours of `std.ter` in
them. Without `has_colors()` only the styles are left.

`screen(w, h)` is a screen without a terminal, for tests: `s.row(y)` is the text of
a line, `s.look(x, y)` the look at a place, and `s.frame()` what would be written.

```o5s
con Tui = @("std.tui");
let s = Tui.screen(24, 4);
let parts = s.area().cols([12, 0]);
parts[0].box("파일").list(["a.txt", "한글.txt"], 1);
parts[1].box().text("Words go to the next line.");
lop |y| s.h { Io.out(s.row(y)); }
```

```text
╭─ 파일 ───╮╭──────────╮
│a.txt     ││Words go  │
│한글.txt  ││to the    │
╰──────────╯╰──────────╯
```

What takes long belongs into a task that sends it through a channel. The loop asks
in each round with `chan.within(0)`, which does not wait. A program that runs for
hours puts the body of its loop into `mem { }`.
[monitor.o5s](../examples/monitor.o5s) does both, and
[snake.o5s](../examples/snake.o5s) is a game.

## std.win

A window with a picture of dots, keys and the mouse, for games and small programs that
draw. It needs no library: on Linux, and on macOS with XQuartz, it speaks to the X
server, or to XWayland; on Windows it is a window like any other, and in a browser
[a canvas](webassembly.md#a-window-in-a-page). Chips have none.

```text
con Win = @("std.win");
let win = Win.open(320, 200, "Stars", 3);
let x = 160.0;
lop win.frame() {
    if win.hit("escape") { out; }
    if win.key("left") { x = (x - 90 * win.dt).max(0); }
    win.pixels.fill(0x101820);
    win.pixels[100 * win.width + i64(x)] = 0xFFFFFF;
}
```

| | |
| :--- | :--- |
| `open(w, h, title, scale = 1)` | A window for `w` times `h` dots, each `scale` dots of the screen wide and high. Without a screen the program ends with a message and the code 1 |
| `try_open(w, h, title, scale = 1)` | The same as a `!Window`, with the reason if there is none |
| `term(w, h, title)` | The same in the terminal, see below. With 0 it is as wide or as high as the terminal |
| `win.frame()` | Shows the picture, waits for the next frame, and takes what was pressed meanwhile. `fls` once the window is closed |
| `win.pixels`, `win.width`, `win.height` | `[]u32`, row by row from the top left: `0xRRGGBB`. The upper 8 bits mean nothing. It is always the same list, and keeps what was painted |
| `win.key(name)` | Whether a key is down. Of several with a space between them, as in `win.key("left a")`, one is enough |
| `win.hit(name)` | Whether it went down since the last frame. A key that is held does that once |
| `win.mouse_x`, `win.mouse_y`, `win.wheel` | Where the mouse is, always inside of the picture; how far the wheel was turned since the last frame, up is more than 0 |
| `win.dt`, `win.time`, `win.fps` | The seconds since the last frame, at most 0.05; those since `open`; how many frames the last second had |
| `win.close()` | |

There are 60 frames in a second. One that takes too long does not make those behind it
faster or slower, apart from making up for less than one frame.

A program has one window at a time, which belongs to the main program and not to its
tasks. Memory that each frame uses can go back at once with `mem`:
`lop win.frame() { mem { ... } }`.

**Keys** go by their place on a US keyboard, whatever the letters on it are: `a` to `z`,
`0` to `9`, `-` `=` `[` `]` `;` `'` `` ` `` `\` `,` `.` `/`, `space`, `enter`, `tab`,
`backspace`, `escape`, `left`, `right`, `up`, `down`, `home`, `end`, `page_up`,
`page_down`, `insert`, `delete`, `f1` to `f12`, `caps_lock`, and `lshift`, `rshift`,
`lctrl`, `rctrl`, `lalt`, `ralt`. The buttons of the mouse are `mouse1` (left), `mouse2`
(right) and `mouse3` (the one in the middle). Any other name is never down, and the compiler
warns about one that stands in the program.

A name that stands there becomes a number while compiling, also in a `con`, a list as in
`lop |k| ["left a", "right d"] { win.key(k) }`, a field or what a function takes. Only when the
program does something else with one of these texts, such as showing it, or gets a name from
somewhere else, such as a file, are they looked up in a list of all names.

On Windows everything stands still while somebody moves the window. A program that was started by a
double click loses its console once the window is open. In a browser everything stands
still while another tab is shown.

**In a terminal** each letter shows two dots, one above the other, in 24-bit colors, and
only what has changed is sent. What does not fit is not shown: 80 columns and 24 rows have
room for 80 x 48 dots. ctrl-c closes it, and the terminal is as before at the end, also
after a failure. Most terminals tell only that a key was pressed, not when it goes up.
There `key` is true for 0.12 seconds after each press, and a held key counts as pressed
again each time the terminal repeats it. Those with the keyboard protocol of kitty tell
both, and there keys work as in a window. Letters go by what is on the keyboard.

```text
let win = Win.try_open(80, 48, "Snake", 8) ?? Win.term(80, 48, "Snake");
```

## std.draw

Paints into a list of `u32`, row by row from the top left. A pixel and a color are the
same number, `0xRRGGBB`. `Draw.on(x)` is a pen for anything with `pixels`, `width` and
`height`, such as a window; `Draw.sheet(width, height)` is one with a black picture of its
own in memory. A pen has these three as well, so it is a picture too.

```o5s
con Draw = @("std.draw");
let d = Draw.sheet(12, 5);
d.box(1, 1, 4, 3, 0xFFFFFF);
d.line(6, 4, 10, 0, 0xFF0000);
lop |y| d.height {
    Io.out(d.pixels[y * 12..y * 12 + 12].map(fn(p) => jmp p { 0 => ".", 0xFF0000 => "/", _ => "#" }).join(""));
}
// => ........../.
// => .####..../..
// => .####.../...
// => .####../....
// => ....../.....
```

For pixel games: whole numbers, nothing is smoothed.

| | |
| :--- | :--- |
| `d.clear(color)` | The whole picture; black without a color |
| `d.dot(x, y, color)` | |
| `d.box(x, y, w, h, color)`, `d.frame(x, y, w, h, color)` | Filled, and only the outline |
| `d.line(x0, y0, x1, y1, color)` | With both ends |
| `d.sprite(s, x, y, scale, flip, over)` | A sprite, `scale` times as large; `flip` changes left and right, `over` top and bottom. The last three can be left out |
| `d.copy(from, x, y, sx, sy, w, h, leave)` | A part of another picture, from `sx`, `sy` on, or all of it; without the pixels of the color `leave`. For tiles, and to move a part within one picture; but where the two places overlap, only with nothing left out and `alpha` at 1 |
| `d.text(x, y, text, color, size)` | Letters of 5 times 7 dots, `size` pixels for each dot, 1 if left out. ASCII only |
| `Draw.text_width(text, size)` | How wide that is. The next line is best 9 dots further down |

Smooth: `f64`, and pixels at an edge get a part of the color. The middle of the first
pixel is at 0.5, 0.5.

| | |
| :--- | :--- |
| `d.disc(x, y, r, color)`, `d.ring(x, y, r, w, color)` | A circle, filled or as a line of width `w` |
| `d.glow(x, y, r, color)` | A light that fades towards its edge |
| `d.stroke(x0, y0, x1, y1, w, color)` | A line of width `w` with round ends |
| `d.poly([x0, y0, x1, y1, ...], color)` | The area between points |
| `d.write(x, y, text, color, size)` | The letters of `text`, at the same places, drawn as lines |

What lies outside of the picture is left out, and no number is a mistake: sizes of 0 and
below, `nan` and huge ones paint nothing or what is visible of it.

Two fields hold for everything but `clear`: `d.alpha`, from 0 to 1, is how much of a color
covers what is there, and with `d.add = tru` it is added like light.

```o5s
con Draw = @("std.draw");
let d = Draw.sheet(3, 1);
d.clear(0x202020);
d.alpha = 0.5;
d.dot(0, 0, 0xFF0000);
d.add = tru;
d.dot(1, 0, 0xFF0000);
Io.out(d.pixels.map(fn(p) => "{p:06x}")); // => [901010, a02020, 202020]
```

`Draw.sprite(rows, signs, colors)` makes a picture from text. Each of the `signs` stands
for the color at the same place in the list; what is anything else, such as a dot, is
left out when the sprite is drawn. Blanks and empty lines do not count. In a sheet those
pixels have the color `Draw.Clear`, which `copy` can leave out too.

```o5s
con Draw = @("std.draw");
con Ship = Draw.sprite("
    ..#..
    .#o#.
    #####
", "#o", [0x4FD1C5, 0xFFFFFF]);
let d = Draw.sheet(320, 200);
d.sprite(Ship, 20, 30);
d.sprite(Ship, 40, 30, 3);
Io.out("{Ship.width} {Ship.height} {d.pixels[31 * 320 + 22]:x}"); // => 5 3 ffffff
```

[examples/sprite.o5s](../examples/sprite.o5s) turns a PNG or a PPM into such text.

`Draw.view(d)` paints with the pen `d`, but at places that are moved, turned and scaled:
`v.move(x, y)`, `v.turn(radians)` and `v.zoom(k)` hold for what follows, from `v.push()`
until `v.pop()`. It has `disc`, `ring`, `glow`, `stroke`, `poly`, a smooth `box`, and
`write`, whose letters stay upright.

```o5s
con Draw = @("std.draw");
let d = Draw.sheet(100, 100);
let v = Draw.view(d);
v.push();
v.move(50, 50);
v.turn(0.5);
v.box(-20, -5, 40, 10, 0xFFCC00);
v.pop();
Io.out("{d.pixels[50 * 100 + 50]:x} {d.pixels[50 * 100 + 72]:x}"); // => ffcc00 0
```

## std.snd

Tones, tunes and sounds of your own, for games and small programs.

```o5s
con Snd = @("std.snd");
Snd.tone(660, 220, 0.2);
let music = Snd.play("c4 e g - c5:2", tempo: 240, wave: "square", loop: tru);
Snd.wait(0.5);
Io.out(Snd.playing(music)); // => tru
Snd.stop(music);
```

| | |
| :--- | :--- |
| `tone(from, to, seconds, volume = 0.3, wave = "sine")` | Slides from one pitch to the other, in Hz, and fades until it ends |
| `play(tune, tempo = 120, volume = 0.3, wave = "sine", loop = fls)` | Plays notes, `tempo` beats per minute |
| `samples(list, volume = 0.3, speed = 1, loop = fls)` | Plays a `[]f64` from -1 to 1, `Snd.rate` (44100) of them per second. With a `speed` of 2 it takes half as long and is an octave higher |
| `stop(sound = 0)` `playing(sound = 0)` | Ends one sound, or all; whether one is going on, or any |
| `volume(x)` | How loud everything is, from 0 to 1, also what plays already |
| `update()` | Keeps the sound going |
| `wait(seconds = nul)` | Does that for so long, or until everything has been heard |
| `mix(n)` | The next `n` samples as a `[]f32` instead of as sound, for a file or a test |

The first three give a number for the sound, which `stop` and `playing` take. Up to 32
sounds go at once; while there are so many, a new one is left out and its number is 0.

- **Waves:** `"sine"`, `"square"`, `"triangle"`, `"saw"` and `"noise"`. Noise has a pitch
  too: 200 Hz rumble, 8000 hiss. Any other name is a sine.
- **Notes** have spaces between them. `c4` is the letter and the octave, and `a4` has 440 Hz.
  Without an octave a note stays in that of the one before; the first is 4. `#` behind
  the letter is a half step up, `b` one down: `f#4`, `bb3`. `:2` or `:0.5` at the end is
  how many beats it lasts, or else one. `-` is a rest, and so is anything that is no
  note. New lines and `|` only help to read it.
- Tunes that start together stay together: one for the melody, one for the bass, and one
  with `wave: "noise"` for the drums.
- A tone with `Mat.inf` seconds does not fade or slide, and lasts until `stop`.

`win.frame()` of a window calls `update` by itself. Other programs call it in their loop, at
least four times a second, or use `Snd.wait(0.1)` where they would `Tim.sleep(0.1)`. The
more often it is called, the sooner a new sound is heard: after about 50 ms with 40
times a second or more. At the end of a program everything is silent, so one that only plays
something ends with `Snd.wait()`.

Sound never makes a program fail or wait. It goes to PulseAudio or PipeWire on Linux and to
`waveOut` on Windows, without a library. In a browser a program with a window is heard from
the first key or click on, which is a rule of browsers. Where there is nothing of this,
there is silence, and tunes still take their time.

```o5s
con Snd = @("std.snd");
con Mat = @("std.mat");
// A bell: three sines, each of which fades in its own time.
let bell: []f64;
lop |i| Snd.rate {
    let t = f64(i) / Snd.rate;
    let x = 0.0;
    lop |hz| [440, 1108, 2217] { x += Mat.sin(t * hz * Mat.tau) * Mat.exp(-t * hz / 100) / 3; }
    bell.push(x);
}
Snd.samples(bell);
let next = Snd.mix(441);
Io.out("{next.len} {next[200] != 0}"); // => 441 tru
```

## std.log

`debug(x)`, `info(x)`, `warn(x)` and `error(x)` write lines with the time to the
error output, or to a file after `to(path)`, until `to(nul)`. `level(.Warn)` leaves
out what matters less.

## std.tsk

Tasks are part of the language, see [Tasks](language-guide.md#tasks). This module
has what `asy` gives, and what tasks need to work together.

| `Task[T]`, from `asy` | |
| :--- | :--- |
| `t.wait()` | The same as `wat t` |
| `t.within(seconds)` | `?T`; `nul` when it takes longer, and it goes on |
| `t.ok()`, `t.why()` | Waits, and tells whether it went well, or why not |
| `t.over()` | Whether it is at its end, without waiting |
| `t.stop()` | Ends it, and what it has started, the next time it waits for something |

| `Chan[T]`, values from task to task | |
| :--- | :--- |
| `let c: Tsk.Chan[T];` | Takes a value only when someone is there for it |
| `Tsk.chan[T](n)` | With room for `n` values |
| `c.send(x)`, `c.offer(x)` | Waits for room; or gives `fls` when there is none |
| `lop \|x\| c { }`, `c.next()` | `?T`, `nul` when it is closed and empty |
| `c.within(seconds)` | |
| `c.close()`, `c.closed()`, `c.len()` | |

| What many tasks change | |
| :--- | :--- |
| `Tsk.Count {}` | A number: `add(n)`, `set(n)`, `get()` |
| `Tsk.cell(x)` | Any value: `get()`, `set(x)`, `update(f)` puts `f(x)` in its place, `with(f)` lets `f` change it |

| | |
| :--- | :--- |
| `map(list, f)` | `list.map(f)`, spread over all processors; in one thread with `--bare` and on chips |
| `any(list, seconds)` | `?siz`, which task of a list is over, or which channel has something |
| `first(tasks)` | What the first one gives; stops the others |
| `share(x)` | A large value that all tasks read without a copy, and that never changes again |
| `yield()`, `threads()` | Lets others go first; how many can compute at once |

```o5s
con Tsk = @("std.tsk");
fn is_prime(n: i64): bool {
    lop |d| 2..n { if d * d > n { ret tru; } if n % d == 0 { ret fls; } }
    ret n > 1;
}
let list = [];
lop |i| 1000 { list.push(i); }
Io.out(Tsk.map(list, is_prime).count(fn(p) => p)); // => 168

let words: Tsk.Chan[str];
asy { lop |w| "one two three".words() { words.send(w); } words.close(); };
lop |w| words { Io.put("{w}."); }
Io.out("done"); // => one.two.three.done
```

## std.net

Connections to other machines (TCP), and packets (UDP). Waiting for one holds up
only the task that does it.

| | |
| :--- | :--- |
| `dial(host, port, seconds = 30)` | `!Conn` |
| `listen(host, port)` | `!Server`; with the host `localhost` only this machine can call, with `""` everyone. Port 0 is any free one, see `s.port` |
| `s.accept()`, `s.close()` | `!Conn` |
| `c.read()`, `c.line()`, `c.take(n)`, `c.all()` | What has arrived; a line; `n` bytes; everything up to the end. `nul` at the end, or when `c.bad` says why |
| `c.write(text)` | `!()`. Several tasks may write: each text arrives in one piece |
| `c.limit(seconds)` | How long reading and writing may wait |
| `c.done()`, `c.close()` | Nothing more to write; the end |
| `c.peer()` | The address of the other side |
| `lookup(host)` | `![]str`, its addresses |
| `ready(conns, seconds)`, `called(server, seconds)` | Which have something, for programs without tasks |
| `packets(host, port)` | `!Box` with `send(host, port, text)` and `read()` |

```o5s
con Net = @("std.net");
let server = Net.listen("localhost", 0)!;
let echo = asy {
    let c = server.accept()!;
    c.write("you said: {c.line()!}\n")!;
    c.close();
};
let c = Net.dial("localhost", server.port)!;
c.write("hello\n")!;
Io.out(c.line()!); // => you said: hello
```

Encrypted (TLS), where nobody in between can read or change anything:

| | |
| :--- | :--- |
| `tls(host, port, seconds = 30, trust = "")` | `!Conn`. A `dial` where the other side has proven to be `host` |
| `c.encrypt(host, seconds = 30, trust = "")` | `!()`. The same for a connection that began in the open |
| `cert(file, key = "")` | `!Cert`: who a server is, from files in the PEM format. Without `key` both are in the first one |
| `c.encrypt_as(cert, seconds = 30)` | `!()`. For the side that was called |
| `can_encrypt()` | Whether there is OpenSSL |

The proof is a certificate that the system trusts, or, when `trust` names a file,
one that those in the file vouch for. Without it there is no connection, and
nothing that switches this off; for a server of your own, give its certificate as
`trust`. The library is OpenSSL, 1.1.1 or newer, which nearly every Linux has. A
program looks for it when it encrypts for the first time, so all others do without.
On Windows this part is not there yet.

A server calls `encrypt_as` in the task of the visitor, so that one who takes his
time holds up nobody:

```o5s
con Net = @("std.net");
fn visit(c: Net.Conn, me: Net.Cert) {
    c.encrypt_as(me, 10) ?? ret;
    c.write("you said: {c.line() ?? ""}\n") ?? {};
    c.close();
}
let me = Net.cert("site.pem", "site.key");
Io.out(me.why().has("site.pem") || !Net.can_encrypt()); // => tru
```

## std.web

| Asking | |
| :--- | :--- |
| `get(url, headers = {}, seconds = 30)` | `!Reply` with `status`, `headers`, `body`, `cookies` and `ok()` |
| `post(url, body, type, headers = {}, seconds = 30)` | `!Reply` |
| `send(Request { ... })` | `!Reply`. Any `method`, with `most` bytes, `jumps` to other addresses, and `trust` as in [`std.net`](#stdnet) |

A 404 is a reply too; a failure means that none came. `https://` needs OpenSSL. Where
that is missing, as on Windows, the program `curl` does the work, and also where
the environment names a proxy for it (`https_proxy` or `all_proxy`, with `no_proxy`
for what goes past it). `http://` never takes a proxy. Pages come packed with gzip
where the server can do that, and `body` is what was in them; whoever asks with an
`accept-encoding` of their own gets the answer as it is.

| Answering | |
| :--- | :--- |
| `serve(host, port, f)` | Calls `f(request)` for each request, for ever; `!()`, since the port may be taken |
| `listen(host, port)` | `!Server` with `port`, `run(f)` and `close()` |
| `serve(host, port, f, cert, key)` `listen(host, port, cert, key)` | The same for `https://`, with the files of a [certificate](#stdnet) |
| `r.path()` `r.query()` `r.form()` `r.cookies()` | Of a request, next to `method`, `url`, `headers`, `body` and `peer` |
| `text(s)` `page(html)` `json(x)` `typed(type, body)` | Replies; the last argument can be a `status` |
| `file(dir, path)` | A file of a directory; nothing outside of it can be reached |
| `fail(404)`, `go(url)` | |
| `reply.with(name, value)`, `reply.cookie(name, value)` | |

Every visitor has a task of its own, so a slow one holds up nobody. What they
share goes into a `Tsk.cell` or a `Tsk.Count`. When `f` fails, that visitor gets a
500 and the server goes on.

```o5s
con Web = @("std.web");
con Tsk = @("std.tsk");
let hits = Tsk.Count {};
let server = Web.listen("localhost", 0)!;
let running = asy server.run(fn(r) => jmp r.path() {
    "/" => Web.page("<h1>Hello</h1>"),
    "/hits" => Web.json({ "hits": hits.add(1) }),
    _ => Web.fail(404),
});
let at = "http://localhost:{server.port}";
Io.out(Web.get("{at}/")!.body); // => <h1>Hello</h1>
Io.out(Web.get("{at}/hits")!.body); // => {"hits":1}
Io.out(Web.get("{at}/none")!.status); // => 404
running.stop();
```

For `https://` on your own machine, make a certificate and name it as `trust`:

```sh
openssl req -x509 -newkey ec -pkeyopt ec_paramgen_curve:P-256 -nodes -days 365 \
    -subj /CN=localhost -addext subjectAltName=DNS:localhost -keyout site.key -out site.pem
```

A server reads its certificate at the start, so start it again after a new one.

| Web sockets | |
| :--- | :--- |
| `upgrade(request, f, origins = [])` | The reply that makes the connection a `Socket` and calls `f` with it |
| `socket(url, headers = {}, seconds = 30, trust = "")` | `!Socket`, for `ws://` and `wss://` |
| `s.send(text)`, `s.send(bytes, tru)` | `!()`. Other tasks may send too |
| `s.next()`, `lop \|m\| s { }` | The next message, `nul` at the end. `s.binary` tells whether it was bytes. Only one task can receive |
| `s.close(code = 1000, reason = "")` | From any task; `s.code` and `s.reason` tell how it ended |
| `s.most`, `s.quiet` | The largest message; after how many quiet seconds it asks whether the other side is still there |

```o5s
con Web = @("std.web");
let server = Web.listen("localhost", 0)!;
let running = asy server.run(fn(r) => Web.upgrade(r, fn(s) {
    lop { mem { s.send("you said: {s.next() ?? out}") ?? out; } }
}));
let s = Web.socket("ws://localhost:{server.port}/")!;
s.send("hello")!;
Io.out(s.next()!); // => you said: hello
s.close();
running.stop();
```

A socket may live for days, so what it receives needs `mem` around it, as above.
Browsers let any page call any server. `upgrade` therefore refuses pages from
elsewhere; `origins` names those that may, like `"https://example.com"`, and
`["*"]` is all. To send to everyone, keep the sockets in a `Tsk.cell`. A web socket
never takes a proxy.

## std.url

`parse(text)` gives a `?Url` with `scheme`, `user`, `host`, `port`, `path`,
`query` and `hash`; `"{url}"` puts it together again. `query` is a map: of a name
that comes twice it has the last value. `join(base, link)` says where a link leads.
`query(map)` and `read_query(text)` are for `a=1&b=2` alone.

## std.jsn

| | |
| :--- | :--- |
| `text(x)`, `pretty(x)` | Any value as JSON, in one line or in many |
| `read(text)` | `!T`, straight into structs, lists, maps, enums and optionals. The reason says what is wrong, and where |
| `parse(text)` | `!Json`, whatever is in it |
| `j.get(name)` `j.at(i)` `j.path("users.0.name")` | `?Json` |
| `j.str()` `j.int()` `j.num()` `j.bool()` `j.list()` `j.map()` | The value, or `nul` when it is something else |

```o5s
con Jsn = @("std.jsn");
stu User { name: str, age: i64 = 18, tags: []str }
let u: User = Jsn.read(`{"name": "Ada", "tags": ["a", "b"]}`)!;
Io.out(u); // => User { name: Ada, age: 18, tags: [a, b] }
Io.out(Jsn.text(u)); // => {"name":"Ada","age":18,"tags":["a","b"]}
Io.out(Jsn.parse(`{"list": [1, {"x": 2.5}]}`)!.path("list.1.x")!.num()!); // => 2.5
let none: !User = Jsn.read(`{"name": 5}`);
Io.out(none.why()); // => `name`: expected a text, but found 5
```

A type can say itself how it is written and read, with `put_json` and `get_json`.

## std.tom

TOML 1.0, the format of many configuration files. It works like `std.jsn`.

| | |
| :--- | :--- |
| `read(text)` | `!T`, straight into structs, lists, maps, enums and optionals |
| `parse(text)` | `!Toml`, whatever is in it |
| `text(x)` | A struct, a map or a `Toml` as TOML. A field that is `nul` is left out |
| `t.get(name)` `t.at(i)` `t.path("servers.0.name")` | `?Toml` |
| `t.str()` `t.int()` `t.num()` `t.bool()` `t.when()` `t.list()` `t.map()` | The value, or `nul` when it is something else |

```o5s
con Tom = @("std.tom");
stu Server { host: str = "localhost", port: i64 = 80 }
stu Config { title: str, servers: []Server }
let c: Config = Tom.read(`
title = "Home"
[[servers]]
port = 8080
[[servers]]
host = "example.org"
`)!;
Io.out(c.servers[1]); // => Server { host: example.org, port: 80 }
Io.out(Tom.parse("day = 2026-12-25")!.get("day")!.when()!.date.year); // => 2026
Io.out(Tom.parse("title = \"Home\"\ntitle = 5").why()); // => line 2, column 1: `title` is there already
Io.out(Tom.read[Config]("title = 5").why()); // => `title`: expected a text, but found 5
```

A date can go into a `Tim.Date`; without a zone it is UTC there. A `Tom.When` also
remembers in its `kind` what was written: `Full` with a zone, `Local` without,
only the `Day` or only the `Time`. Comments are lost when a file is read and written
again. A type can say itself how it is written and read, with `to_toml` and
`get_toml`.

## std.xml

Feeds, SVG, configuration files and other XML as a small tree. A `Tag` has a
`name`, a map `attrs` and a list `kids`, each of them a `.Tag(t)` or a `.Text(s)`.

| | |
| :--- | :--- |
| `parse(text)` | `!Tag`, the outermost element |
| `text(tag)`, `pretty(tag)` | As XML: exactly as it is, or with a line for each element |
| `t.child("channel/title")` | `?Tag`, the first one there; `*` is any name |
| `t.all("channel/item")` | `[]Tag`, every one there |
| `t.deep("path")` | `[]Tag`, those with this name at any depth |
| `t.attr(name)` | `?str` |
| `t.text()` | All text in it, also from the elements in it |
| `is_name(s)` | Whether an element can be called so. Writing one that cannot stops the program |

```o5s
con Xml = @("std.xml");
let feed = Xml.parse(`<rss><channel>
  <item id="1"><title>Bread &amp; butter</title></item>
  <item id="2"><title>Tea</title></item>
</channel></rss>`)!;
lop |item| feed.all("channel/item") {
    Io.out("{item.attr("id")!}: {item.child("title")!.text()}");
}
let svg = Xml.Tag { "svg", { "width": "9" } };
svg.kids.push(.Tag(Xml.Tag { "text", {}, [.Text("a < b")] }));
Io.out(svg);
Io.out(Xml.parse("<a>\n<b></a>").why());
```

```text
1: Bread & butter
2: Tea
<svg width="9"><text>a &lt; b</text></svg>
line 2, column 4: `</a>` does not close `<b>` from line 2, column 1
```

Only UTF-8 can be read. Names keep the part before their colon, as in
`media:thumbnail`. Comments and instructions like `<?php ?>` are left out, and CDATA
is plain text. A DOCTYPE is skipped: nothing is loaded or expanded, and an entity
from there is a mistake where it is used.

## std.csv

`parse(text, by = ',')` gives rows of cells and `text(rows)` writes them.
`records(text)` has each row as a map with the names from the first one,
`read(text)` as a struct (`![]T`), and `write(structs)` goes the other way.

## std.ini

`parse(text)` gives the sections by their names, each a map; `text(sections)`
writes them. `fill(struct, section)` puts the values into fields; it is a `!()`, for
one that does not fit.

## std.sql

SQLite databases, through the library that the system has. Windows from 10 on and
macOS bring it along, and so does nearly every Linux; without it `open` fails and
says so.

```o5s
con Sql = @("std.sql");
stu User { id: i64, name: str, age: ?i64 }

let db = Sql.memory()!; // or Sql.open("app.db")
db.run("CREATE TABLE users (id INTEGER PRIMARY KEY, name TEXT UNIQUE, age INTEGER)")!;
db.run("INSERT INTO users (name, age) VALUES (?, ?)", ("Ada", 36))!;
db.run("INSERT INTO users (name) VALUES (?)", "Alan")!;
Io.out(Sql.last_id()); // => 2

let users: []User = db.all("SELECT * FROM users ORDER BY name")!;
Io.out(users[0]); // => User { id: 1, name: Ada, age: 36 }
let old: str = db.one("SELECT name FROM users WHERE age > ?", 30)!;
Io.out(old); // => Ada

let r = db.atomic(fn() {
    try db.run("DELETE FROM users");
    try db.run("INSERT INTO user VALUES (1)");
});
Io.out(r.why()); // => no such table: user
let rows: Sql.Rows[(i64, str)] = db.each("SELECT id, name FROM users");
lop |(id, name)| rows { Io.put("{id} {name}; "); }
Io.out("all still there"); // => 1 Ada; 2 Alan; all still there
db.close()!;
```

| | |
| :--- | :--- |
| `open(path, read_only = fls, seconds = 5)` | `!Db`. Makes the file if there is none, unless it is `read_only`. Statements wait so many seconds when others have locked it |
| `memory()` | `!Db` without a file, gone when it is closed |
| `db.run(sql, values)` | `!()`. For what changes something; without values also several statements with `;` between |
| `db.all(sql, values)` | `![]T`, all rows of a query |
| `db.one(sql, values)` | `!T`, the first row; fails when there is none, too |
| `db.each(sql, values)` | `Rows[T]`, one row after the other, for `lop` |
| `db.atomic(f)` | `!T` like `f`. Runs it as one transaction: all of it counts, or nothing |
| `db.close()` | `!()`. A second time does nothing |
| `last_id()`, `changes()` | The number of the row that the last `INSERT` of this task added; how many rows its last `run` changed |
| `trust(text)` | SQL that the program has put together |

**Values** go behind the SQL, one alone, several as a tuple, and each `?` takes the
next one. A struct gives its fields in their order to `?`, or by their names to
`:name`. They are never part of the SQL, where a name with a quote in it could turn
into a command. That is why the SQL has to be a constant: a text that was put
together while the program runs stops it.

```o5s
con Sql = @("std.sql");
let db = Sql.memory()!;
let name = "x' OR 'x' = 'x";
let n: i64 = db.one("SELECT ? = 'x'", name)!;
Io.out(n); // => 0
db.run("SELECT '{name}' = 'x'")!; // error: this SQL was put together while the program runs
```

Where a table or a column only gets its name while running, `Sql.trust("SELECT *
FROM {table}")` allows it; nothing from outside may be in there. A list needs no
such thing: `WHERE id IN (SELECT value FROM json_each(?))` takes `Jsn.text(ids)`.

**Rows** become the type that is wanted. A struct gets the columns with the names of
its fields and needs one for each; other columns are left out. A tuple takes all
columns in their order, a map such as `{str: Sql.Value}` takes them by name, and any
other type takes the only one.

| SQLite | O5Script |
| :--- | :--- |
| `INTEGER` | `i64`; `u8` and so on if it fits; `f64` up to 2^53; `bool` for 0 and 1. A `u64` comes back as it was, but the largest ones count as below 0 in the database |
| `REAL` | `f64`; `i64` when it is whole |
| `TEXT` | `str`; a plain enum by the text of its variant |
| `BLOB` | `[]u8` |
| `NULL` | `nul` of any `?T` |
| All of them | `Sql.Value`: `Null`, `Int(v)`, `Num(v)`, `Str(v)`, `Bytes(v)` |

What does not fit is a failure, and the reason names the column, the row and what
was there. After a loop over `Rows`, `rows.bad` is `""` if it came to the end. Whoever
leaves such a loop early calls `rows.close()`, or other programs cannot change the
database. For very many rows, `lop { mem { let r = rows.next() ?? out; ... } }` keeps
the memory small.

**Transactions.** The function for `atomic` gives a `!T`: when it fails, everything
is as before, and so it is when the task ends in there. One
`atomic` inside of another goes back alone. Many `run`s in one are also much faster
than each by itself, which waits for the disk every time.

**Tasks** can all use one `Db`. They take turns with each statement and with each
transaction, and whoever waits, also for another program, leaves its thread to the
others. With a database of its own for each task, several can read at once, and after
`db.run("PRAGMA journal_mode = WAL")` also while one writes. What a task has opened
is closed at its end.

A statement that was used stays ready for the next time, and rules between tables
(`REFERENCES`) are checked, which SQLite only does when asked to.

## std.enc

| | |
| :--- | :--- |
| `hex` `base64` `base64_url` `percent` | Bytes as text |
| `unhex` `unbase64` `unpercent` | Back again, or `nul` |
| `html(s)` | Text that a browser shows as it is |
| `quote(s)` | Text as a program would write it |

## std.bin

Numbers and texts as bytes, for files and other programs. `writer()` has `u8`,
`u16`, `u32`, `i64`, `f32`, `f64`, `int(x, n)`, `var` for small numbers in few
bytes, `raw`, `text`, `align` and `done()`; `reader(s)` has the same to read, `i8`, `i16` and
`i32` for numbers with a sign, and `ok`, which is `fls` once something was missing. With `big = tru` the highest byte
comes first.

## std.zip

Compression, and archives of files.

| | |
| :--- | :--- |
| `gzip(s)`, `gunzip(s)` | `str`; `!str`. For files and the web. What is in several that were put together comes out as one |
| `zlib(s)`, `unzlib(s)` | What PNG, PDF and git have inside |
| `deflate(s)`, `inflate(s)` | The same without a checksum |
| `pack(from, to)` | `!()`; a directory as a `.zip`, `.tar`, `.tar.gz` or `.tgz` |
| `unpack(from, to)` | `!()`; an archive into a directory, whichever kind it is |
| `open(path)`, `parse(bytes)` | `!Archive`, to look into it |

| `Archive` | |
| :--- | :--- |
| `a.list` | Every `Entry`, with `name`, `kind`, `size`, `time`, `mode` and `link` |
| `a.get(name)`, `a.read(name)`, `e.read()` | `?Entry`; `!str`, the contents |
| `a.add(name, text)` | One more file, and an empty directory if the name ends with `/`; `time` and `mode` can follow |
| `a.add_all(path, name = "")` | `!()`; a file or directory from the disk, below `name` |
| `a.save(path)`, `a.unpack(dir)` | `!()` |
| `a.zip()`, `a.tar()` | `!str`, the bytes of the file |

```o5s
con Zip = @("std.zip");
let page = "<li>one</li>".times(1000);
let small = Zip.gzip(page);
Io.out("{page.len} {small.len < 100} {Zip.gunzip(small)! == page}"); // => 12000 tru tru

let a = Zip.Archive {};
a.add("readme.txt", "Hello!");
a.add("site/index.html", page);
let b = Zip.parse(a.zip()!)!;
Io.out(b.list); // => [readme.txt, site/index.html]
Io.out("{b.get("site/index.html")!.size} {b.read("readme.txt")!}"); // => 12000 Hello!
Io.out(Zip.gunzip("what?").why()); // => this is no gzip data
```

Archives and packed data from strangers are safe to open:

- What is damaged or cut off fails, and the reason says so.
- Nothing gets larger than 1,000,000,000 bytes, unless the last argument `most` of
  `gunzip`, `open`, `unpack` and the others says so.
- `unpack` writes nothing at all when a name or a link would lead out of the
  directory, and never writes through a link that is there already.

An archive is in memory as a whole. Encrypted files, sparse files in a tar and
other methods than deflate are listed, but cannot be read; `unpack` leaves out
devices. Unpacked files have the time at which they were written.

## std.txt

| | |
| :--- | :--- |
| `width(s)` | Columns in a terminal, where `한` takes two |
| `left(s, n)` `right(s, n)` `center(s, n)` `short(s, n)` | Filled up, or cut with `…` |
| `wrap(s, n)` `indent(s, by)` `dedent(s)` | |
| `table(rows)` | Columns below each other |
| `snake` `kebab` `camel` `pascal` `title` | Styles of names: `foo_bar`, `foo-bar`, `fooBar` ... |
| `count(2, "file")` `commas(n)` `size(bytes)` | `2 files`, `1,234,567`, `1.5 KB` |
| `distance(a, b)` `nearest(word, list)` | How different they are; what was probably meant |
| `diff(a, b)` | Lines with `- `, `+ ` or two spaces in front |
| `fill("Hi [name]!", map)` | |

```o5s
con Txt = @("std.txt");
Io.out(Txt.table([["name", "size"], ["main.c", "120"], ["한글.txt", "7"]]));
Io.out(Txt.nearest("hepl", ["help", "run", "test"])!);
```

```text
name      size
main.c     120
한글.txt     7
help
```

## std.chr

Characters as numbers. `is_digit` `is_letter` `is_upper` `is_lower` `is_word`
`is_space` `is_hex` `is_sign` `is_control` only know ASCII; `upper` and `lower`
also know Latin, Greek and Cyrillic letters. `text(c)` and `join(chars)` make text,
`at(s, i)` reads the character at a byte, `size(c)` and `width(c)` are its bytes and
columns. `valid(s)` says whether a text is UTF-8, `broken(s)` where it is not, and
`place(s, i)` names the line and column of a byte.

## std.rex

Patterns for text (regular expressions). A search takes time that only grows with
the length of the text, whatever the pattern is; that is why `\1` and `(?=x)` are
missing.

| | |
| :--- | :--- |
| `new(pattern)`, `parse(pattern)` | For one in the program; for one from outside, which may be wrong: `?Regex` |
| `r.has(s)`, `r.fits(s)` | Somewhere in the text; all of it |
| `r.find(s, from = 0)`, `r.match(s)` | `?Match`, for the same two |
| `r.all(s)`, `r.count(s)`, `r.split(s)` | |
| `r.replace(s, "$2 $1")`, `r.replace_by(s, f)` | |
| `m.text()` `m.start()` `m.end()` `m.before()` `m.after()` | |
| `m.group(i)`, `m.name(n)`, `m.groups()` | `?str` |

```o5s
con Rex = @("std.rex");
let date = Rex.new(`(\d+)-(\d+)-(?<day>\d+)`);
let m = date.find("due 2026-12-25!")!;
Io.out("{m} {m.group(1)!} {m.name("day")!}"); // => 2026-12-25 2026 25
Io.out(date.replace("2026-12-25", "$3.$2.$1")); // => 25.12.2026
```

## std.ver

Version numbers. `parse("1.4.0-beta.2")` gives a `?Version`; they compare with `<`
and `==`. `fits(version, "^1.2 || >=3")` says whether a rule allows it. A version
like `2.0.0-rc.1` only fits a rule that names such a one, as `>=2.0.0-beta` does.

## std.col

| | |
| :--- | :--- |
| `Set[T]` | Each value once: `add` `del` `has` `or` `and` `minus` `within` `list` |
| `Queue[T]` | In at one end and out at the other: `push` `pop` `first` `last` `push_first` `pop_last` |
| `Heap[T]` | Always gives the first by an order of yours: `push` `pop` `first` |
| `Tree[K, V]` | A map in the order of its keys: `t[k]` `t[k] = v` `get` `del` `first` `last` `up_to` `from` `between` `each` |
| `Lru[K, V]` | Remembers the last `most` entries that were used: `set` `get` |
| `Bits` | A set of whole numbers from 0 on, one bit for each |
| `Grid[T]` | A board: `Grid.new(w, h, x)`, `g[x, y]`, `g[x, y] = v`, `row(y)` |

```o5s
con Col = @("std.col");
let next = Col.Heap[(i64, str)] { fn(a, b) => a.0 < b.0 };
next.push((3, "sleep"));
next.push((1, "wake up"));
Io.out(next.pop()!.1); // => wake up
let t: Col.Tree[i64, str];
lop |n| [10, 30, 20] { t[n] = "at {n}"; }
Io.out("{t.keys()} {t.up_to(25)!}"); // => [10, 20, 30] 20
Io.out(Col.Set.of([1, 2, 3]).and(Col.Set.of([2, 3, 4]))); // => {2, 3}
```

## std.mat

| | |
| :--- | :--- |
| `pi` `tau` `e` `inf` `nan` `eps` `int_max` `int_min` `num_max` | Constants |
| `sin` `cos` `tan` `asin` `acos` `atan` `atan2(y, x)` `sinh` `cosh` `tanh` | In radians |
| `fast_sin` `fast_cos` `fast_atan2(y, x)` | For games: 3 to 5 times as fast, with little code, and at most 0.00001 beside the right value, `fast_atan2` 0.00002. An `f32` over 100 is less exact |
| `rad(degrees)` `deg(radians)` `turn(a, b)` | The last one is the shortest way between two angles |
| `sqrt` `cbrt` `hypot(x, y)` `pow(a, b)` `exp` `log` `log2` `log10` | |
| `floor` `ceil` `trunc` `round` `round_to(x, n)` `fract` | `f64` to `f64`; `round` moves halves away from zero |
| `abs(x)` `min(a, b)` `max(a, b)` `clamp(x, lo, hi)` `sign(x)` | Of any number, and of its type; `sign` gives an `i32` |
| `lerp(a, b, t)` `unlerp(a, b, x)` `remap(x, a, b, c, d)` `smooth(a, b, x)` | |
| `gcd` `lcm` `isqrt` `is_prime` `pow_mod(a, n, m)` `mul_mod(a, b, m)` | Of `i64` |
| `mean` `median` `dev` `quantile(list, p)` | Of a list |

As soon as one of the numbers is an `f32`, what comes out is one too, and all of it is
worked out in that size.

```o5s
con Mat = @("std.mat");
Io.out(Mat.round(-2.5)); // => -3
Io.out(Mat.remap(5, 0, 10, 100, 200)); // => 150
Io.out("{Mat.max(3, 7)} {Mat.gcd(12, 18)} {Mat.median([3, 1, 2])}"); // => 7 6 2
let small: f32 = 2;
Io.out("{Mat.sqrt(small)} {Mat.sqrt(2)}"); // => 1.4142135 1.4142135623730951
```

## std.big

Whole numbers of any size: `of(n)`, `parse(text)` and `factorial(n)`. They work
with `+ - * / %` and comparisons, where `/` gives the whole part, and `pow`, `pow_mod`,
`div_rem`, `mod`, `sqrt`, `gcd`, `abs`, `int()`, `num()` and `digits()`.

```o5s
con Big = @("std.big");
Io.out(Big.of(2).pow(100) + 1); // => 1267650600228229401496703205377
```

## std.vec

`V2 { x, y }` and `V3 { x, y, z }` with `+ - * /`, `dot`, `cross`, `len()`, `dist`,
`unit()`, `lerp`, `turn`, `reflect`, `scale`, `min`, `max` and `near`. `polar(angle,
len)` makes a `V2` from an angle.

```o5s
con Vec = @("std.vec");
let p = Vec.V2 { 1, 2 } + Vec.V2 { 3, 0 } * 0.5;
Io.out("{p} {p.len():.3}"); // => (2.5, 2) 3.202
```

## std.bit

The bits of whole numbers: `ones` `lead` `trail` `len` count them; `has` `set`
`clear` `flip` are for a single one; `shr` `rotl` `rotr` `swap` `reverse` move them;
`is_pow2` and `next_pow2`. They work on as many bits as the type has, and give that
type: `Bit.rotl(x, 3)` turns the 32 bits of a `u32` and the 64 of an `i64`. `rotl32`
and `rotr32` take the low half of an `i64`; `less`, `div`, `rem` and `text` take one as
a number from 0 to 2^64 - 1.

```o5s
con Bit = @("std.bit");
let x = 0x1234_5678u32;
Io.out("{Bit.rotl(x, 8):x} {Bit.swap(x):x} {Bit.lead(1u8)} {Bit.lead(1i64)}"); // => 34567812 78563412 7 63
```

## std.rng

Random numbers. The same seed gives the same numbers on every machine. They are
not made for secrets, except for the last two.

| | |
| :--- | :--- |
| `seed(n)`, `seed_any()` | Starts a sequence; 0 is the one a program begins with; one that nobody can repeat |
| `next()`, `range(lo, hi)` | `f64`, from 0 or `lo` up to but not 1 or `hi` |
| `between(lo, hi)` | A whole number of the type of these two, both ends included |
| `chance(p)`, `normal(mean = 0, dev = 1)` | |
| `pick(list)`, `sample(list, n)`, `weighted(weights)` | One element; `n` different ones; an index |
| `shuffle(list)` | In place |
| `gen(seed)` | A sequence of its own with the same methods |
| `secret(n)`, `uuid()` | Bytes that nobody can guess; a name that is unique |

```o5s
con Rng = @("std.rng");
Rng.seed(7);
let rolls = [];
lop 5 { rolls.push(Rng.between(1, 6)); }
Io.out(rolls); // => [6, 3, 2, 1, 5]
```

## std.nos

Smooth noise from -1 to 1 for things that should move without jumping: `per(x)`
along a line and `per2(x, y)` on a plane. The same input always gives the same
value, and the pattern repeats after 1024.

## std.hsh

`fnv` `fnv64` `crc32` `adler32` give an `i64`; `md5` `sha1` `sha256` `sha512` and
`hmac256(key, s)` give hexadecimal text. `equal(a, b)` compares secrets without
telling by its time where they differ.

```o5s
con Hsh = @("std.hsh");
Io.out(Hsh.fnv("hello") % 360); // => 243
Io.out(Hsh.sha256("abc")[..16]); // => ba7816bf8f01cfea
```

## std.dbg

| | |
| :--- | :--- |
| `see(x)` | Shows a value on the error output and returns it, so it fits anywhere: `f(Dbg.see(x))` |
| `out(x)` | Shows a value on the error output |
