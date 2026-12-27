# Examples

[Index](README.md) · Previous: [Embedding](embedding.md) · Next: [Small programs](small-programs.md)

Complete programs. Save one as `name.o5s` and run it with `o5s name.o5s`. Longer ones are
in [examples](../examples/README.md), such as a [small game](../examples/dig.o5s) with a window,
sprites and sound. More are in [bench](../bench), and the compiler in
[compiler](../compiler) is the largest one.

[Most frequent words](#most-frequent-words) ·
[Words in many files](#words-in-many-files) · [A web server](#a-web-server) ·
[A tool with flags](#a-tool-with-flags) · [Mandelbrot](#mandelbrot) ·
[A calculator](#a-calculator) · [A search tree](#a-search-tree) ·
[Game of Life](#game-of-life) · [Text for a HUD](#text-for-a-hud)

## Most frequent words

```o5s
con Io = @("std.io");

let text = "the cat and the dog and the bird";
let list = text.words().tally().pairs();
// Equal counts keep the order in which the words came.
list.sort_on(fun((_, n)) => -n);
lop |(word, n)| list.take(3) { Io.out("{n:3} {word}"); }
```

```text
  3 the
  2 and
  1 cat
```

For a real file, replace the first `let` with

```text
let path = Io.args().get(0) ?? panic("name a file");
let text = Io.read(path)!;
```

## Words in many files

`Tsk.map` spreads the files over all processors. Each task reads and counts for
itself, and only its map comes back.

```o5s
con Io = @("std.io");
con Fs = @("std.fs");
con Tsk = @("std.tsk");

fun count(path: str): {str: int} {
    let text = Fs.read(path)!;
    ret text.lower().words().map(fun(w) => w.trim_of(".,!?")).tally();
}

// Some files to read, in a directory that is gone at the end.
let dir = Fs.temp_dir()!;
fin Fs.remove_all(dir)!;
lop |i| 200 { Fs.write("{dir}/{i}.txt", "Day {i}. The sun, the sea, and the wind!\n".times(50))!; }

let total: {str: int};
lop |one| Tsk.map(Fs.glob("{dir}/*.txt"), count) {
    lop |word, n| one { total.add(word, n); }
}
let list = total.pairs();
list.sort_by(fun(a, b) => a.1 > b.1 || a.1 == b.1 && a.0 < b.0);
lop |(word, n)| list.take(4) { Io.out("{n:6} {word}"); }
```

```text
 30000 the
 10000 and
 10000 day
 10000 sea
```

## A web server

It keeps a list of scores. Every visitor has a task of its own, and all of them
work on the list through a `Tsk.cell`. The lower half asks the server, so that the
program shows something and ends.

```o5s
con Io = @("std.io");
con Tsk = @("std.tsk");
con Web = @("std.web");

stu Score { name: str, points: int }
sta scores = Tsk.cell([Score { "Ada", 70 }]);

fun answer(r: Web.Request): Web.Reply {
    if r.path() != "/scores" { ret Web.fail(404); }
    // The best three.
    if r.method == "GET" { ret Web.json(scores.get().take(3)); }
    let form = r.form();
    let name = form.get("name") ?? ret Web.fail(400);
    let points = (form.get("points") ?? "").int() ?? ret Web.fail(400);
    scores.with(fun(list) {
        list.push(Score { name, points });
        list.sort_on(fun(s) => -s.points);
    });
    ret Web.text("thanks", 201);
}

let server = Web.listen("localhost", 0)!;
let running = asy server.run(answer);

// Twenty visitors at once, and one with a mistake.
let at = "http://localhost:{server.port}/scores";
let posts = [];
lop |i| 20 { posts.push(asy Web.post(at, "name=user{i}&points={i * 4}")); }
Io.out((wat posts).count(fun(r) => r!.status == 201));
Io.out(Web.post(at, "name=Bob")!.status);
Io.out(Web.get(at)!.body);
running.stop();
```

```text
20
400
[{"name":"user19","points":76},{"name":"user18","points":72},{"name":"Ada","points":70}]
```

For a real one, `Web.serve("localhost", 8080, answer);` takes the place of
everything from `let server` on, and `curl` can ask it:

```sh
curl -d "name=Cy&points=99" localhost:8080/scores
curl localhost:8080/scores
```

## A tool with flags

The fields of `Flags` are the flags, with what they are when nobody sets them.

```o5s
con Io = @("std.io");
con Arg = @("std.arg");
con Tim = @("std.tim");

stu Flags { year: int = 2026, month: int = 12, sunday: bool }
let f = Arg.read(Flags {}, "Shows a month.", { "sunday": "weeks begin on Sunday" });
if f.month < 1 || f.month > 12 { panic("there is no month {f.month}"); }

let first = Tim.date(f.year, f.month, 1);
Io.out(first.text("%B %Y"));
let days = ["Mo", "Tu", "We", "Th", "Fr", "Sa", "Su"];
let skip = first.weekday() - 1;
if f.sunday { days.rotate(6); skip = (skip + 1) % 7; }
let cells = days;
lop skip { cells.push("  "); }
lop |d| 1..=Tim.days_in(f.year, f.month) { cells.push("{d:2}"); }
lop |week| cells.chunks(7) { Io.out(week.join(" ")); }
```

```text
December 2026
Mo Tu We Th Fr Sa Su
    1  2  3  4  5  6
 7  8  9 10 11 12 13
14 15 16 17 18 19 20
21 22 23 24 25 26 27
28 29 30 31
```

`o5s cal.o5s -m 2 --sunday` shows another month, and `o5s cal.o5s --help` this:

```text
Shows a month.

Usage: cal.o5s [flags]

Flags:
  -y, --year <number>   (usually 2026)
  -m, --month <number>  (usually 12)
  -s, --sunday          weeks begin on Sunday
  -h, --help            show this
```

## Mandelbrot

```o5s
con Io = @("std.io");

con Width = 48;
con Height = 13;
con Most = 60;

fun escape(cx: num, cy: num): int {
    let x = 0.0;
    let y = 0.0;
    lop |i| Most {
        if x * x + y * y > 4 { ret i; }
        let next = x * x - y * y + cx;
        y = 2 * x * y + cy;
        x = next;
    }
    ret Most;
}

lop |row| Height {
    let line: []u8;
    lop |col| Width {
        let n = escape(col / (Width - 1) * 3 - 2.1, row / (Height - 1) * 2.4 - 1.2);
        line.push(jmp n { 0..4 => '.', 4..8 => '-', 8..Most => '+', _ => '#' });
    }
    Io.out(str(line));
}
```

```text
................................................
.......................-------+++-----..........
...................---------++###+------........
...............--------++#+#########++++--......
........-----+-------++################++--.....
...----------++#####++#################+----....
..###################################++-----....
...----------++#####++#################+----....
........-----+-------++################++--.....
...............--------++#+#########++++--......
...................---------++###+------........
.......................-------+++-----..........
................................................
```

## A calculator

A parser that returns `nul` when the text is not a formula. `?? ret nul` hands a
failure on to the caller.

```o5s
con Io = @("std.io");

stu Parser {
    text: str,
    at: int,

    // The next byte, without spaces, or 0 at the end.
    peek(): int {
        lop slf.at < slf.text.len && slf.text[slf.at] == ' ' { slf.at += 1; }
        ret slf.at < slf.text.len ? slf.text[slf.at] : 0;
    }
    eat(c: int): bool {
        if slf.peek() != c { ret fls; }
        slf.at += 1;
        ret tru;
    }
    sum(): ?num {
        let v = slf.product() ?? ret nul;
        lop {
            if slf.eat('+') { v += slf.product() ?? ret nul; }
            lf slf.eat('-') { v -= slf.product() ?? ret nul; }
            el { ret v; }
        }
    }
    product(): ?num {
        let v = slf.value() ?? ret nul;
        lop {
            if slf.eat('*') { v *= slf.value() ?? ret nul; }
            lf slf.eat('/') { v /= slf.value() ?? ret nul; }
            el { ret v; }
        }
    }
    value(): ?num {
        if slf.eat('-') { ret -(slf.value() ?? ret nul); }
        if slf.eat('(') {
            let v = slf.sum() ?? ret nul;
            ret slf.eat(')') ? v : nul;
        }
        slf.peek();
        let from = slf.at;
        lop slf.at < slf.text.len && (slf.text[slf.at] == '.' || slf.text[slf.at] >= '0' && slf.text[slf.at] <= '9') { slf.at += 1; }
        ret slf.text[from..slf.at].num();
    }
}
fun calc(text: str): ?num {
    let p = Parser { text };
    let v = p.sum() ?? ret nul;
    ret p.peek() == 0 ? v : nul;
}

lop |s| ["1 + 2 * 3", "(1 + 2) * -3 / 4", "2 * (3", "7 7"] {
    Io.out("{s} = {calc(s)}");
}
```

```text
1 + 2 * 3 = 7
(1 + 2) * -3 / 4 = -2.25
2 * (3 = nul
7 7 = nul
```

## A search tree

```o5s
con Io = @("std.io");

stu Node { key: str, val: int, l: ?Node, r: ?Node }
stu Tree {
    root: ?Node,
    size: int,

    set(key: str, val: int) {
        let at = slf.root ?? { slf.root = Node { key, val }; slf.size = 1; ret; };
        lop {
            if key == at.key { at.val = val; ret; }
            let next = key < at.key ? at.l : at.r;
            if |n| next { at = n; skp; }
            let made = Node { key, val };
            if key < at.key { at.l = made; } el { at.r = made; }
            slf.size += 1;
            ret;
        }
    }
    // Calls `f` for each entry, in the order of the keys.
    each(f) { walk(slf.root, f); }
}
fun walk(n: ?Node, f) {
    if |x| n {
        walk(x.l, f);
        f(x.key, x.val);
        walk(x.r, f);
    }
}

let t = Tree { };
lop |w, i| "mercury venus earth mars venus".split(" ") { t.set(w, i); }
t.each(fun(key, val) { Io.out("{key:<8}{val}"); });
Io.out("{t.size} entries");
```

```text
earth   2
mars    3
mercury 0
venus   4
4 entries
```

## Game of Life

Two boards take turns, so no generation needs new memory.

```o5s
con Io = @("std.io");
con W = 8;
con H = 6;

fun next(old: []bool, new: []bool) {
    lop |i| W * H {
        let near = 0;
        lop |dy| -1..=1 {
            lop |dx| -1..=1 {
                let x = (i + dx).mod(W);
                let y = (i ~/ W + dy).mod(H);
                if (dx != 0 || dy != 0) && old[y * W + x] { near += 1; }
            }
        }
        new[i] = near == 3 || near == 2 && old[i];
    }
}

// A glider, which moves one step down and right every 4 generations.
let start = ".#......" + "..#....." + "###....." + "........".times(3);
let board = start.bytes().map(fun(c) => c == '#');
let spare = board[..];
lop 8 { next(board, spare); (board, spare) = (spare, board); }
lop |row| board.chunks(W) { Io.out(row.map(fun(on) => on ? "#" : ".").join("")); }
```

```text
........
........
...#....
....#...
..###...
........
```

## Text for a HUD

A script for a [host](embedding.md) that sets `Hits`, `Misses` and `Bpm` and asks
for `Status` once per frame:

```text
ext Hits: int;
ext Misses: int;
ext Bpm: num;
sta shown = 0.0;

fun accuracy(): num => Hits + Misses == 0 ? 100 : Hits / (Hits + Misses) * 100;

pub fun Grade(): str => jmp accuracy() {
    100 => "SS",
    95..100 => "S",
    90..95 => "A",
    _ => "B",
};
pub fun Status(): str {
    // A quarter of the way to the new value in each frame.
    shown += (Bpm - shown) * 0.25;
    ret "{accuracy():.2}%  {Grade()}  {shown:.0} bpm";
}
```
