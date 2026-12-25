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
| Console, files, system | [`std.io`](#stdio) [`std.fs`](#stdfs) [`std.pth`](#stdpth) [`std.os`](#stdos) [`std.tim`](#stdtim) |
| Command lines | [`std.arg`](#stdarg) [`std.ter`](#stdter) [`std.log`](#stdlog) |
| Tasks | [`std.tsk`](#stdtsk) |
| Network | [`std.net`](#stdnet) [`std.web`](#stdweb) [`std.url`](#stdurl) |
| Data formats | [`std.jsn`](#stdjsn) [`std.csv`](#stdcsv) [`std.ini`](#stdini) [`std.enc`](#stdenc) [`std.bin`](#stdbin) |
| Text | [`std.txt`](#stdtxt) [`std.chr`](#stdchr) [`std.rex`](#stdrex) [`std.ver`](#stdver) |
| Collections | [`std.col`](#stdcol) |
| Numbers | [`std.mat`](#stdmat) [`std.big`](#stdbig) [`std.vec`](#stdvec) [`std.bit`](#stdbit) [`std.rng`](#stdrng) [`std.nos`](#stdnos) [`std.hsh`](#stdhsh) |
| Debugging | [`std.dbg`](#stddbg) |

`con Std = @("std");` has all of them as `Std.Io`, `Std.Mat` and so on.

Some things are the same everywhere:

- What can fail for a reason outside of the program gives `nul` or `fls`, and the
  `why()` of that module tells the reason in words. What is a mistake in the
  program, such as a wrong index, stops it.
- Times are a `num` of seconds. A limit `seconds: ?num = nul` means: as long as it
  takes, unless you say otherwise.
- Paths use `/`, on Windows too.
- Only what a program uses gets into it.

## Text

| | |
| :--- | :--- |
| `s.len` | Length in bytes |
| `s[i]`, `s[a..b]` | One byte as an `int`, a part |
| `s.starts(t)` `s.ends(t)` `s.has(t)` | `bool` |
| `s.find(t, from = 0)` `s.rfind(t)` | `?int`, where the first or last `t` is |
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
| `s.int(base = 10)` `s.num()` | `?int` and `?num`; `nul` if the whole text is not a number |
| `s.chars()` `s.char_count()` | The Unicode characters as `[]int`, and how many |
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
| `l.swap(i, j)`, `l.fill(x)` | |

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
| `l.has(x)`, `l.find(x)`, `l.rfind(x)` | `bool`, and the first or last index as `?int` |
| `l.find_by(f)`, `l.first_by(f)` | Index and element of the first for which `f(x)` is true |
| `l.any(f)`, `l.all(f)`, `l.count(f)` | |
| `l.fold(start, f)` | `f(f(start, a), b)` and so on |
| `l.sum()`, `l.product()`, `l.min()`, `l.max()` | |
| `l.sum_by(f)`, `l.min_by(f)`, `l.max_by(f)` | The last two give the element, not `f(x)` |
| `l.search(x)`, `l.place(x)` | In a sorted list: its index, or where it belongs |
| `l.same(other)` | Equal elements in the same order, all the way down |
| `l.join(by)` | One text |
| `l.wait()` | What a list of tasks gives; `wat l` is the same |

```o5s
let names = ["Grace", "Ada", "Alan"];
names.sort();
Io.out(names); // => [Ada, Alan, Grace]
names.sort_on(fun(n) => -n.len);
Io.out(names.join(" ")); // => Grace Alan Ada
Io.out(names.zip(names.map(fun(n) => n.len)).to_map()); // => {Grace: 5, Alan: 4, Ada: 3}
let (short, long) = names.part(fun(n) => n.len < 4);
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
let seen: {str: int};
lop |w| "to be or not to be".words() { seen.add(w, 1); }
let list = seen.pairs();
list.sort_on(fun((word, n)) => -n);
lop |(word, n)| list.take(2) { Io.out("{word} {n}"); }
```

```text
to 2
be 2
```

## Numbers

| | |
| :--- | :--- |
| `x.abs()` `x.sign()` | |
| `x.min(y)` `x.max(y)` `x.clamp(lo, hi)` | |
| `x.mod(n)` | The remainder that is never negative: `(-1).mod(7)` is 6 |
| `x.pow(n)` `x.in(base)` | Of an `int`: `255.in(16)` is `ff` |
| `x.is_nan()` `x.is_finite()` `x.near(y, off = 1e-9)` | Of a `num` |

## Optionals

| | |
| :--- | :--- |
| `x.map(f)` | `f` of the value, or `nul` |
| `x.keep(f)` | The value if `f` of it is true, or else `nul` |
| `x.has(y)` | Whether it is there and equal to `y` |

## Every value

| | |
| :--- | :--- |
| `x.same(y)` | Whether they are equal all the way down, also for lists, maps and structs |
| `T.all()` | The variants of a plain enum |
| `T.from(text)` | `?T` for `int`, `num`, `bool`, `str`, plain enums and optionals |

## Conversions

| | |
| :--- | :--- |
| `int(x)` | A `num` without its fraction, a `bool` as 0 or 1, the number of an enum |
| `num(n)` | |
| `str(x)` | Any value as text, a `[]u8` as the text in it |
| `Color(5)` | The variant of a plain enum with this number |
| `panic(x)` | Ends the program with `x` as the reason |

## std.io

The console, and the shortest way to files.

| | |
| :--- | :--- |
| `out(x)`, `put(x)` | Print any value, with and without a new line |
| `err(x)`, `err_put(x)` | The same to the error output |
| `line()`, `all()` | `?str`, the next line of input, `nul` at its end; everything that is left |
| `ask(question)` | Shows it and reads the answer |
| `read(path)` | `?str`, a whole file |
| `write(path, text)`, `append(path, text)` | `bool`, whether it worked |
| `remove(path)` | `bool` |
| `why()` | Why the last thing that failed did |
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
| `lines(path)` | `?[]str` |
| `replace(path, text)` | Writes a file so that nobody ever finds half of it |
| `info(path)`, `link_info(path)` | `?Info` with `kind`, `size`, `time` and `mode` |
| `exists` `is_file` `is_dir` | `bool` |
| `size(path)` | `?int` |
| `list(path)`, `walk(path)` | The names in a directory; the paths of all files below it. Sorted |
| `glob("src/**/*.c")` | The paths that fit a pattern |
| `make_dir(path)` | With those around it |
| `remove(path)`, `remove_all(path)` | |
| `copy(from, to)`, `copy_all(from, to)`, `rename(from, to)` | |
| `link(to, path)`, `chmod(path, "755")` | |
| `full(path)`, `cwd()`, `cd(path)` | |
| `temp()`, `temp_dir(name)` | Where files belong that nobody needs for long; a new directory there |

For files that are read or written piece by piece there are `open(path)` to read,
`create(path)` for a new one, `extend(path)` to add to its end and `edit(path)` to
change what is there. Each gives a `?File`:

| | |
| :--- | :--- |
| `f.read(n)`, `f.line()` | `?str`; `nul` at the end |
| `f.write(text)`, `f.flush()` | |
| `f.seek(at)`, `f.at()` | Below 0 it counts from the end |
| `f.close()` | `fls` when something that was written did not arrive |

```o5s
con Fs = @("std.fs");
let dir = Fs.temp_dir()!;
fin Fs.remove_all(dir);
let f = Fs.create("{dir}/log.txt") ?? panic(Fs.why());
lop |i| 3 { f.write("line {i}\n"); }
f.close();
Io.out(Fs.lines("{dir}/log.txt")!); // => [line 0, line 1, line 2]
Io.out(Fs.list(dir)!); // => [log.txt]
if Fs.read("{dir}/none") == nul { Io.out(Fs.why()); } // => No such file or directory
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

The machine, this process and others. It has `args`, `env`, `exit`, `run` and
`why` of `std.io` too.

| | |
| :--- | :--- |
| `name()`, `cpu()`, `cores()`, `machine()` | `linux`, `x86-64`, 32 and the name in the network |
| `pid()`, `self()` | The number and the file of this program |
| `home()`, `user()` | |
| `set_env(name, value)`, `envs()` | |
| `sh(command)` | Runs a shell command; gives `code`, `out` and `ok()` |
| `quote(word)` | Text as one word of a shell command, whatever is in it |
| `start(args)` | Starts a program beside this one, without a shell: `?Process` with `wait()`, `running()`, `stop()` and `kill()` |

```o5s
con Os = @("std.os");
let r = Os.sh("echo {Os.quote("it's $HOME")}");
Io.put("{r.code} {r.out}"); // => 0 it's $HOME
```

## std.tim

A moment is the seconds since 1970 in UTC as a `num`. A `Date` is what a calendar
and a clock show for it somewhere.

| | |
| :--- | :--- |
| `now()`, `nanos()`, `clock()` | Seconds; an `int` of nanoseconds; for measuring |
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
stu Flags { output: str = "a.out", level: int = 3, quiet: bool, rest: []str }
let f = Flags {};
asr Arg.parse(f, ["-o", "x", "--level=5", "--quiet", "a.txt", "b.txt"]) == "";
Io.out(f); // => Flags { output: x, level: 5, quiet: tru, rest: [a.txt, b.txt] }
Io.out(Arg.parse(f, ["--level", "much"])); // => `much` is no whole number for `--level`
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
| `size()` | `cols` and `rows` |
| `Clear` `ClearLine` `Hide` `Show` `Enter` `Leave` `move(x, y)` `up(n)` | To be printed with `Io.put` |
| `bar(part)`, `progress(done, all, what)` | |
| `raw(yes)`, `key(seconds)` | Single keys as `?str`: `a`, `enter`, `up`, `ctrl_c` |
| `yes(question, usual)` | Asks until the answer is yes or no |

## std.log

`debug(x)`, `info(x)`, `warn(x)` and `error(x)` write lines with the time to the
error output, or to a file after `to(path)`. `level(.Warn)` leaves out what
matters less.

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
| `map(list, f)` | `list.map(f)`, spread over all processors |
| `any(list, seconds)` | `?int`, which task of a list is over, or which channel has something |
| `first(tasks)` | What the first one gives; stops the others |
| `share(x)` | A large value that all tasks read without a copy, and that never changes again |
| `yield()`, `threads()` | Lets others go first; how many can compute at once |

```o5s
con Tsk = @("std.tsk");
fun is_prime(n: int): bool {
    lop |d| 2..n { if d * d > n { ret tru; } if n % d == 0 { ret fls; } }
    ret n > 1;
}
let list = [];
lop |i| 1000 { list.push(i); }
Io.out(Tsk.map(list, is_prime).count(fun(p) => p)); // => 168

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
| `dial(host, port, seconds = 30)` | `?Conn` |
| `listen(host, port)` | `?Server`; with the host `localhost` only this machine can call, with `""` everyone. Port 0 is any free one, see `s.port` |
| `s.accept()`, `s.close()` | `?Conn` |
| `c.read()`, `c.line()`, `c.take(n)`, `c.all()` | What has arrived; a line; `n` bytes; everything up to the end. `nul` at the end |
| `c.write(text)` | `bool` |
| `c.limit(seconds)` | How long reading and writing may wait |
| `c.done()`, `c.close()` | Nothing more to write; the end |
| `c.peer()` | The address of the other side |
| `lookup(host)` | Its addresses |
| `ready(conns, seconds)`, `called(server, seconds)` | Which have something, for programs without tasks |
| `packets(host, port)` | `?Box` with `send(host, port, text)` and `read()` |

```o5s
con Net = @("std.net");
let server = Net.listen("localhost", 0) ?? panic(Net.why());
let echo = asy {
    let c = server.accept()!;
    c.write("you said: {c.line()!}\n");
    c.close();
};
let c = Net.dial("localhost", server.port)!;
c.write("hello\n");
Io.out(c.line()!); // => you said: hello
```

## std.web

| Asking | |
| :--- | :--- |
| `get(url, headers = {}, seconds = 30)` | `?Reply` with `status`, `headers`, `body`, `cookies` and `ok()` |
| `post(url, body, type, headers = {}, seconds = 30)` | |
| `send(Request { ... })` | Any `method`, with `most` bytes and `jumps` to other addresses |

A 404 is a reply too; `nul` means that none came. For `https://` the program
`curl` does the work, which every current system has.

| Answering | |
| :--- | :--- |
| `serve(host, port, f)` | Calls `f(request)` for each request, for ever |
| `listen(host, port)` | `?Server` with `port`, `run(f)` and `close()` |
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
let server = Web.listen("localhost", 0) ?? panic(Web.why());
let running = asy server.run(fun(r) => jmp r.path() {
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

## std.url

`parse(text)` gives a `?Url` with `scheme`, `user`, `host`, `port`, `path`,
`query` and `hash`; `"{url}"` puts it together again. `join(base, link)` says
where a link leads. `query(map)` and `read_query(text)` are for `a=1&b=2` alone.

## std.jsn

| | |
| :--- | :--- |
| `text(x)`, `pretty(x)` | Any value as JSON, in one line or in many |
| `read(text)` | `?T`, straight into structs, lists, maps, enums and optionals |
| `parse(text)` | `?Json`, whatever is in it |
| `why()` | What was wrong, and where |
| `j.get(name)` `j.at(i)` `j.path("users.0.name")` | `?Json` |
| `j.str()` `j.int()` `j.num()` `j.bool()` `j.list()` `j.map()` | The value, or `nul` when it is something else |

```o5s
con Jsn = @("std.jsn");
stu User { name: str, age: int = 18, tags: []str }
let u: ?User = Jsn.read(`{"name": "Ada", "tags": ["a", "b"]}`);
Io.out(u!); // => User { name: Ada, age: 18, tags: [a, b] }
Io.out(Jsn.text(u!)); // => {"name":"Ada","age":18,"tags":["a","b"]}
Io.out(Jsn.parse(`{"list": [1, {"x": 2.5}]}`)!.path("list.1.x")!.num()!); // => 2.5
let bad: ?User = Jsn.read(`{"name": 5}`);
Io.out("{bad} {Jsn.why()}"); // => nul `name`: expected a text, but found 5
```

A type can say itself how it is written and read, with `put_json` and `get_json`.

## std.csv

`parse(text, by = ',')` gives rows of cells and `text(rows)` writes them.
`records(text)` has each row as a map with the names from the first one,
`read(text)` as a struct, and `write(structs)` goes the other way.

## std.ini

`parse(text)` gives the sections by their names, each a map; `text(sections)`
writes them. `fill(struct, section)` puts the values into fields.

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
bytes, `raw`, `text`, `align` and `done()`; `reader(s)` has the same to read, and
`ok`, which is `fls` once something was missing. With `big = tru` the highest byte
comes first.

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
columns, and `valid(s)` says whether a text is UTF-8.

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
and `==`. `fits(version, "^1.2 || >=3")` says whether a rule allows it.

## std.col

| | |
| :--- | :--- |
| `Set[T]` | Each value once: `add` `del` `has` `or` `and` `minus` `within` `list` |
| `Queue[T]` | In at one end and out at the other: `push` `pop` `first` `last` `push_first` `pop_last` |
| `Heap[T]` | Always gives the first by an order of yours: `push` `pop` `first` |
| `Tree[K, V]` | A map in the order of its keys: `set` `get` `del` `first` `last` `up_to` `from` `between` `each` |
| `Lru[K, V]` | Remembers the last `most` entries that were used: `set` `get` |
| `Bits` | A set of whole numbers from 0 on, one bit for each |
| `Grid[T]` | A board: `Grid.new(w, h, x)`, `at(x, y)`, `set(x, y, v)`, `row(y)` |

```o5s
con Col = @("std.col");
let next = Col.Heap[(int, str)] { fun(a, b) => a.0 < b.0 };
next.push((3, "sleep"));
next.push((1, "wake up"));
Io.out(next.pop()!.1); // => wake up
let t: Col.Tree[int, str];
lop |n| [10, 30, 20] { t.set(n, "at {n}"); }
Io.out("{t.keys()} {t.up_to(25)!}"); // => [10, 20, 30] 20
Io.out(Col.Set.of([1, 2, 3]).and(Col.Set.of([2, 3, 4]))); // => {2, 3}
```

## std.mat

| | |
| :--- | :--- |
| `pi` `tau` `e` `inf` `nan` `eps` `int_max` `int_min` `num_max` | Constants |
| `sin` `cos` `tan` `asin` `acos` `atan` `atan2(y, x)` `sinh` `cosh` `tanh` | In radians |
| `rad(degrees)` `deg(radians)` `turn(a, b)` | The last one is the shortest way between two angles |
| `sqrt` `cbrt` `hypot(x, y)` `pow(a, b)` `exp` `log` `log2` `log10` | |
| `floor` `ceil` `trunc` `round` `round_to(x, n)` `fract` | `num` to `num`; `round` moves halves away from zero |
| `abs(x)` `min(a, b)` `max(a, b)` `clamp(x, lo, hi)` `sign(x)` | `int` or `num` |
| `lerp(a, b, t)` `unlerp(a, b, x)` `remap(x, a, b, c, d)` `smooth(a, b, x)` | |
| `gcd` `lcm` `isqrt` `is_prime` `pow_mod(a, n, m)` `mul_mod(a, b, m)` | Of `int` |
| `mean` `median` `dev` `quantile(list, p)` | Of a list |

```o5s
con Mat = @("std.mat");
Io.out(Mat.round(-2.5)); // => -3
Io.out(Mat.remap(5, 0, 10, 100, 200)); // => 150
Io.out("{Mat.max(3, 7)} {Mat.gcd(12, 18)} {Mat.median([3, 1, 2])}"); // => 7 6 2
```

## std.big

Whole numbers of any size: `of(n)`, `parse(text)` and `factorial(n)`. They work
with `+ - * %` and comparisons, `div` for the whole part, and `pow`, `pow_mod`,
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

The 64 bits of an `int`: `ones` `lead` `trail` `len` count them; `has` `set`
`clear` `flip` are for a single one; `shr` `rotl` `rotr` `rotl32` `rotr32` `swap`
`reverse` move them; `is_pow2` and `next_pow2`. `less`, `div`, `rem` and `text` take
an `int` as a number from 0 to 2^64 - 1.

## std.rng

Random numbers. The same seed gives the same numbers on every machine. They are
not made for secrets, except for the last two.

| | |
| :--- | :--- |
| `seed(n)`, `seed_any()` | Starts a sequence; 0 is the one a program begins with; one that nobody can repeat |
| `next()`, `range(lo, hi)` | `num`, from 0 or `lo` up to but not 1 or `hi` |
| `between(lo, hi)` | `int`, both ends included |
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

`fnv` `fnv64` `crc32` `adler32` give an `int`; `md5` `sha1` `sha256` `sha512` and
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
