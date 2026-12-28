# Language guide

[Index](README.md) · Previous: [Overview](overview.md) · Next: [Standard library](standard-library.md)

[Variables](#variables) · [Numbers](#numbers) · [Text](#text) ·
[Conditions](#conditions) · [Loops](#loops) · [Pattern matching](#pattern-matching) ·
[Functions](#functions) · [Functions as values](#functions-as-values) ·
[Lists](#lists) · [Arrays](#arrays) · [Maps](#maps) · [Tuples](#tuples) ·
[Structs](#structs) · [Enums](#enums) · [Interfaces](#interfaces) · [Types for any type](#types-for-any-type) ·
[Values that may be missing](#values-that-may-be-missing) ·
[Things that can fail](#things-that-can-fail) ·
[Cleaning up](#cleaning-up) · [References and copies](#references-and-copies) ·
[Memory](#memory) · [Tasks](#tasks) · [Modules](#modules) · [Tests](#tests)

The examples leave out `con Io = @("std.io");`, which the file needs at its top.

## Variables

```o5s
let level = 5;
level += 1;
con Name = "Ada";
let best: num;
Io.out("{Name} {level} {best}"); // => Ada 6 0
```

- `let` declares a variable, `con` something that never changes. Both live until
  the end of the block.
- The type comes from the first value. Write it down as in `best: num` when there
  is no value; the variable then starts as `0`, `fls`, `""`, `nul` or an empty
  list or map.
- A variable keeps its type:

```o5s
let level = 5;
level = "high"; // error: expected `int`, but this is `str`
```

A whole number is the one exception: a variable that starts as a plain integer
becomes a `num` when a fraction is stored in it later.

```o5s
let sum = 0;
lop |x| [0.5, 0.25] { sum += x; }
Io.out(sum); // => 0.75
```

A second `let` with the same name hides the first one, also in the same block:

```o5s
let input = " 42 ";
let input = input.trim().int()!;
Io.out(input + 1); // => 43
```

`sta` declares a global. Functions see globals, but not the `let`s of the main
program. A `sta` inside of a function keeps its value between calls:

```o5s
sta score = 0;
fun add(n: int) { score += n; }
fun next_id(): int { sta id = 0; id += 1; ret id; }
add(5);
add(2);
next_id();
Io.out("{score} {next_id()}"); // => 7 2
```

## Numbers

| Type | |
| :--- | :--- |
| `int` | Whole numbers with 64 bits |
| `num` | Floating point with 64 bits |
| `bool` | `tru` or `fls` |

```o5s
Io.out(7 / 2); // => 3.5
Io.out(7 ~/ 2); // => 3
Io.out(-7 % 3); // => -1
Io.out(0xFF + 0b11 + 1_000); // => 1258
Io.out(6 & 3 | 8); // => 10
Io.out(1 << 10); // => 1024
```

- `/` always gives a `num`. `~/` divides whole numbers and drops the rest.
- An `int` turns into a `num` where one is needed. The other way round is written
  down: `int(x)` drops the fraction.
- Overflow, division by zero and `int(1e300)` stop the program. `+%`, `-%` and
  `*%` wrap around instead, for hashes and the like.

```o5s
let big = 9223372036854775807;
Io.out(big +% 1); // => -9223372036854775808
Io.out(big + 1); // error: integer overflow
```

`'a'` is an `int` too: the number of a character. `c.char()` is the text of it.

### Numbers with a size

`int` and `num` are right almost everywhere; the compiler finds out by itself where
fewer bits would do. For files, networks, hardware and large tables there are
numbers that say how large they are:

| Type | |
| :--- | :--- |
| `u8` `u16` `u32` `u64` | From 0 up to 255, 65535, 4294967295, 18446744073709551615 |
| `i8` `i16` `i32` `i64` | With a sign: -128 to 127 and so on. `i64` is another name for `int` |
| `f32` `f64` | Floating point. `f64` is another name for `num` |

```o5s
let red: u8 = 200;
let mask = 0xFFu8; // the type can stand behind the number
let half = 0.5f32;
Io.out("{red + 100} {red & mask} {half * 3}"); // => 300 200 1.5
Io.out("{u8.max} {i16.min} {u64.max}"); // => 255 -32768 18446744073709551615
```

One can calculate with them as with any `int`: `red + 100` is an `int` and does not
overflow. Only what is stored has to fit, and that is checked:

```o5s
let red: u8 = 200;
red += 100; // error: 300 does not fit in a u8
```

Only an element of a list or an array takes the lowest bits of what it gets, without
a word: `bytes[i] = x` needs no `u8.wrap(x)`, see [Arrays](#arrays).

To cut off what does not fit, say so. `+%`, `-%` and `*%` wrap around in the type
that both sides have, and `wrap` keeps the lowest bits of any number:

```o5s
let red: u8 = 200;
Io.out("{red +% 100} {u8.wrap(1000)} {i8.wrap(200)}"); // => 44 232 -56
fun hash(text: str): u32 {
    let h = 2166136261u32;
    lop |b| text.bytes() { h = (h ^ b) *% 16777619; }
    ret h;
}
Io.out("{hash("hello"):08x}"); // => 4f9f2cab
```

`u8(x)`, `i32(x)` and so on convert any number and fail if it does not fit, as `int(x)`
does. A `u64` can be larger than any `int`, so the two do not mix by accident:
`u64(n)` turns an `int` into one.

## Text

A `str` is UTF-8 text that never changes. Braces insert any value:

```o5s
let name = "Ada";
let hp = 7;
Io.out("{name} has {hp * 10}%"); // => Ada has 70%
Io.out("{3.14159:.2}|{hp:3}|{hp:<3}|{hp:03}|{255:x}"); // => 3.14|  7|7  |007|ff
Io.out("a \{brace\} and a \"quote\""); // => a {brace} and a "quote"
```

| Format | Meaning |
| :--- | :--- |
| `{x:8}` | At least 8 characters wide, to the right |
| `{x:<8}` | The same, to the left |
| `{x:08}` | Filled with zeros |
| `{x:.2}` | Two decimals |
| `{x:8.2}` | Both |
| `{x:x}` | Hexadecimal |
| `{x:b}` | Binary, as in `{x:08b}` |

Escapes are `\n`, `\t`, `\r`, `\0`, `\\`, `\"`, `\{`, `\}`, `\x41` and `\u{1F600}`.
`{{` and `}}` also stand for single braces. A text may go over several lines.

Between backticks everything stays as it is, which is good for paths, patterns
and other languages:

```o5s
Io.out(`C:\new\{x} "as it is"`); // => C:\new\{x} "as it is"
```

Lengths, indexes and slices count bytes. A single one is a number, and `char()`
makes text of it again. `chars()` gives the characters:

```o5s
let s = "hello";
Io.out("{s.len} {s[1..3]} {s[2..]} {s[0] == 'h'}"); // => 5 el llo tru
Io.out("{s[0]} {s[0].char()}"); // => 104 h
Io.out("{"é".len} {"é".chars().len}"); // => 2 1
Io.out("a,b,c".split(",").join(" + ")); // => a + b + c
```

`+` joins two texts. To build a long one, collect the pieces in a list and
`join` them, or `append` them to a `[]u8` and turn that into text with
`str(bytes)`.

## Conditions

```o5s
let hp = 20;
if hp < 25 { Io.out("low"); } // => low
lf hp < 50 { Io.out("half"); }
el { Io.out("fine"); }

let color = if hp < 25 { "red" } el { "green" };
Io.out(color); // => red
Io.out(hp > 0 ? "alive" : "dead"); // => alive
```

Else-if is `lf`. The last expression of a block without `;` is its value, so `if`
can stand wherever a value is wanted. A condition is a `bool`; numbers and texts
are not true or false by themselves.

`&&`, `||` and `!` are and, or and not. Comparisons do not chain: write
`0 < x && x < 9`.

## Loops

There is one loop word, `lop`:

```o5s
lop 2 { Io.put("hi "); }
lop |i| 3 { Io.put("{i} "); }
lop |i| 1..=3 { Io.put("{i} "); }
lop |i| 10..0 by -5 { Io.put("{i} "); }
lop |x| ["a", "b"] { Io.put("{x} "); }
lop |x, i| ["a", "b"] { Io.put("{x}{i} "); }
let ages = { "Ada": 36 };
lop |k, v| ages { Io.put("{k}={v} "); }
let n = 100;
lop n > 1 { n ~/= 10; }
Io.out(n); // => hi hi 0 1 2 1 2 3 10 5 a b a0 b1 Ada=36 1
```

| Form | Runs |
| :--- | :--- |
| `lop { }` | Until something leaves it |
| `lop n { }` | `n` times |
| `lop cond { }` | While the condition is true |
| `lop \|i\| n { }` | `i` from 0 to `n - 1` |
| `lop \|i\| a..b { }`, `a..=b` | Without and with the end |
| `lop \|i\| a..b by k { }` | In steps of `k` |
| `lop \|x\| list { }`, `\|x, i\|` | Over a list, an array or the bytes of a text |
| `lop \|k\| map { }`, `\|k, v\|` | Over a map, in the order the keys came in |
| `lop \|x\| optional { }` | As long as there is a value |

`out` leaves a loop, `skp` goes on with the next round. A label names the loop
that is meant:

```o5s
$rows: lop |y| 5 {
    lop |x| 5 {
        if x == 3 { skp $rows; }
        if y == 2 { out $rows; }
        Io.put("{y}{x} ");
    }
}
Io.out(""); // => 00 01 02 10 11 12 
```

`if |x| value { }` runs once when there is a value, `lop |x| value { }` again and
again: it works the value out before each round and ends at `nul`. That empties a
queue and follows a chain:

```o5s
con Col = @("std.col");
let todo: Col.Queue[int];
todo.push(3);
lop |n| todo.pop() { Io.put("{n} "); if n > 0 { todo.push(n - 1); } }
Io.out(""); // => 3 2 1 0 

let boss = { "Ada": "Grace", "Grace": "Alan" };
let who = "Ada";
lop |next| boss.get(who) { who = next; }
Io.out(who); // => Alan
```

Something in the loop has to change the value, or it never ends.

A struct with a method `next` that gives an optional can be looped over too, until
that is `nul`:

```o5s
stu Countdown {
    n: int,
    next(): ?int { slf.n -= 1; ret slf.n < 0 ? nul : slf.n; }
}
lop |x| (Countdown { 3 }) { Io.put("{x} "); }
Io.out("go"); // => 2 1 0 go
```

And `lop |name, x| s` goes through the fields of a struct. Each round is compiled
for itself, so every `x` has the type of its field. The standard library reads
JSON and command lines that way.

```o5s
stu Player { name: str, hp: int }
let p = Player { "Ada", 7 };
lop |name, x| p { Io.put("{name}: {x}; "); }
Io.out(p.hp); // => name: Ada; hp: 7; 7
```

## Pattern matching

`jmp` picks the first arm that fits:

```o5s
fun grade(acc: num): str => jmp acc {
    100 => "PP",
    95..100 => "S",
    90..95 => "A",
    _ => "B",
};
Io.out(grade(100) + grade(97.5) + grade(12)); // => PPSB

let key = "up";
jmp key {
    "up" | "w" => Io.out("forward"), // => forward
    "down" | "s" => Io.out("back"),
    _ => {}
}
```

- `a..b` is a range without its end, `a..=b` with it. `|` joins patterns.
- The arms have to cover every value, and none may be out of reach. `_` takes the
  rest.
- After an arm with a block the comma may be left out.

A name takes the rest too, and stands for the value from there on. With `if` an arm
gets a condition:

```o5s
fun size(n: int): str => jmp n {
    0 => "nothing",
    n if n < 0 => "{-n} too few",
    1..10 => "some",
    n => "{n}, which is a lot",
};
Io.out([0, -2, 5, 70].map(size).join("; ")); // => nothing; 2 too few; some; 70, which is a lot
```

`jmp` also looks inside of tuples, structs, lists and what may be missing, as deep
as needed:

```o5s
fun fizz(n: int): str => jmp (n % 3, n % 5) {
    (0, 0) => "FizzBuzz",
    (0, _) => "Fizz",
    (_, 0) => "Buzz",
    _ => str(n),
};
Io.out([9..=15].map(fizz).join(" ")); // => Fizz Buzz 11 Fizz 13 14 FizzBuzz

fun run(args: []str): str => jmp args {
    [] => "help",
    ["add", name] => "add {name}",
    ["add", name, ..more] => "add {name} and {more.len} more",
    [first, ..] => "what is {first}?",
};
Io.out(run(["add", "a", "b", "c"])); // => add a and 2 more

fun add(a: ?int, b: ?int): int => jmp (a, b) {
    (|a|, |b|) => a + b,
    (|x|, nul) | (nul, |x|) => x,
    (nul, nul) => 0,
};
Io.out("{add(1, 2)} {add(nul, 2)}"); // => 3 2
```

| Pattern | Fits |
| :--- | :--- |
| `5` `"up"` `'a'..='z'` `Limit` | This value or range. A constant needs a capital letter, for `limit` would be a new name |
| `x` `_` | Everything |
| `.Circle(r)` | A variant of an [enum](#enums), and what it carries |
| `(x, 0)` | A tuple, or a struct by the order of its fields |
| `[x, y]` `[x, ..]` `[x, ..rest, y]` | A list of this length, or at least that long |
| `nul` `\|x\|` | No value, and any value; see [below](#values-that-may-be-missing) |
| `p \| q` `p if c` | Either; and only if `c` is true |

Where one pattern is enough, it can stand in an `if`:

```o5s
if |(name, value)| "speed=5".split_once("=") { Io.out("{name}: {value}"); } // => speed: 5
```

## Functions

```o5s
fun area(w: num, h: num): num { ret w * h; }
fun square(x: int): int => x * x;
fun hello(name: str) { Io.out("hello {name}"); }
hello("you"); // => hello you
Io.out(area(2, 1.5) + square(3)); // => 12
```

The result type may be left out where the compiler can tell it. A function that
calls itself needs it.

Parameters without a type take anything that fits what the function does. The
compiler makes one version for each combination of types, so this costs nothing
while running:

```o5s
fun largest(list) {
    let best = list[0];
    lop |x| list { if x > best { best = x; } }
    ret best;
}
Io.out(largest([3, 9, 4])); // => 9
Io.out(largest(["pear", "fig"])); // => pear
```

Where it matters that two types are the same, or which one comes back, give the
type a name: `fun first[T](list: []T): ?T`.

A parameter with a value of its own can be left out. In a call, arguments can have
the name of their parameter:

```o5s
fun box(text: str, width: int = 10, fill: str = "."): str => text.pad_end(width, fill);
Io.out(box("a")); // => a.........
Io.out(box("a", 4)); // => a...
Io.out(box("a", fill: "-")); // => a---------
```

The value is worked out anew in each call, so `list: []int = []` is a new list
every time.

A parameter is a variable of the function. `con` before the name keeps it from
changing.

## Functions as values

`fun(x) => ...` is a function without a name. It can use the variables around it:

```o5s
let least = 3;
let xs = [1, 5, 2, 7];
Io.out(xs.keep(fun(x) => x >= least)); // => [5, 7]
Io.out(xs.map(fun(x) => x * 0.5)); // => [0.5, 2.5, 1, 3.5]
Io.out(xs.fold(0, fun(sum, x) => sum + x)); // => 15
```

It copies those variables when it is made. Later changes do not reach it, and it
cannot assign to them. Lists, maps and structs are references, so the copy means
the same object:

```o5s
let step = 1;
let add = fun(x: int) => x + step;
step = 100;
Io.out(add(1)); // => 2

let seen: []int;
let note = fun(x: int) { seen.push(x); };
note(4);
note(5);
Io.out(seen); // => [4, 5]
```

The type of a function is written `fun(int): int`. A value of that type can hold
any function with these parameters and this result:

```o5s
fun adder(k: int): fun(int): int => fun(x) => x + k;
fun twice(x: int): int => x * 2;
stu Button { label: str, press: fun() }

let steps: []fun(int): int = [adder(1), twice, fun(x) => x * x];
let x = 3;
lop |f| steps { x = f(x); }
Io.out(x); // => 64

let b = Button { "ok", fun() { Io.out("pressed"); } };
b.press(); // => pressed
```

A parameter without a type takes functions too, and then the call costs no more
than that of a named function. That is how `map` and `sort_by` do it.

## Lists

`[]int` is a list that grows. All elements have one type.

```o5s
let xs = [3, 1, 2];
xs.push(9);
xs.sort();
Io.out("{xs} {xs.len} {xs[0]} {xs.last()}"); // => [1, 2, 3, 9] 4 1 9
Io.out("{xs[1..3]} {xs.sum()} {xs.has(2)} {xs.find(9)}"); // => [2, 3] 15 tru 3
xs[0] += 10;
Io.out(xs.pop()); // => 9
let words: []str;
Io.out(words.len); // => 0
```

- A slice such as `xs[1..3]` is a new list.
- `let xs = [];` is fine as well: the first `push` decides the type.
- An index out of range stops the program and names the place.
- `==` does not work on lists. `a.same(b)` compares the elements.
- `[a..b]` is the list of what `lop |i| a..b` counts, also with `..=` and `by`:

```o5s
Io.out("{[0..5]} {[1..=3]} {[10..0 by -5]}"); // => [0, 1, 2, 3, 4] [1, 2, 3] [10, 5]
let board = [0..2].map(fun(y) => [0..3].map(fun(x) => x * y));
Io.out(board); // => [[0, 0, 0], [0, 1, 2]]
```

- `..` puts all elements of a list into a new one:

```o5s
let some = [2, 3];
Io.out([1, ..some, 4, ..some]); // => [1, 2, 3, 4, 2, 3]
```

[Standard library](standard-library.md#lists-and-arrays) has all methods.

## Arrays

`[3]int` has a fixed length, a constant. Its elements lie side by side, also in
several dimensions:

```o5s
con Size = 3;
let a: [Size]int;
a[1] = 5;
let grid = [2][3]num{ 1, 2, 3, 4, 5, 6 };
grid[1][2] *= 10;
Io.out("{a} {a.len} {grid[1][2]}"); // => [0, 5, 0] 3 60
let ones = [4]int{ 1 };
Io.out(ones.sum()); // => 4
```

One value in the braces fills the whole array. Arrays have the methods of lists,
except for those that change the length. An index that is known to be wrong is
found while compiling.

Elements take only the space of their type: one byte for `[]u8` and `[]bool`, two
for `[]i16`, four for `[]f32`. Writing keeps the lowest bits, so that a buffer can be
filled without a word about it; reading a small one gives an `int`.

```o5s
let bytes: []u8 = [1, 2, 3];
bytes[0] = 0x1234;
Io.out("{bytes} {bytes[0] * 1000}"); // => [52, 2, 3] 52000
```

## Maps

```o5s
let ages = { "Ada": 36, "Alan": 41 };
ages["Grace"] = 85;
ages["Ada"] += 1;
Io.out("{ages["Ada"]} {ages.len} {ages.has("Bob")}"); // => 37 3 fls
Io.out(ages.get("Bob") ?? 0); // => 0
ages.del("Alan");
Io.out(ages); // => {Ada: 37, Grace: 85}

let count: {str: int};
lop |w| "a b a".split(" ") { count[w] = (count.get(w) ?? 0) + 1; }
Io.out(count); // => {a: 2, b: 1}
```

Keys are `str`, `int`, `bool` or a plain enum. `m[k]` stops the program when the
key is missing; `m.get(k)` gives `nul` instead. A map keeps the order in which its
keys came in.

## Tuples

Parentheses put a few values together that do not need a name. This is how a
function gives back more than one:

```o5s
fun min_max(list: []int): (int, int) => (list.min(), list.max());

let r = min_max([3, 9, 4]);
Io.out("{r} {r.0} {r.1}"); // => (3, 9) 3 9
let (low, high) = min_max([3, 9, 4]);
Io.out(high - low); // => 6
let a = 1;
let b = 2;
(a, b) = (b, a);
Io.out("{a} {b}"); // => 2 1
Io.out((1, "x") == (1, "x")); // => tru
```

`==` and `<` look at the values. The first part that differs decides, so a tuple
sorts by several things at once:

```o5s
let words = ["pear", "fig", "kiwi"];
words.sort_on(fun(w) => (w.len, w));
Io.out(words); // => [fig, kiwi, pear]
```

The parts can get names wherever a variable begins: in `let` and `con`, in loops,
in `if |...|` and in parameters. `_` leaves one out.

```o5s
let ages = { "Ada": 36, "Alan": 41 };
lop |(name, age), i| ages.pairs() { Io.put("{i}: {name} {age}; "); }
if |(host, _)| "localhost:80".split_once(":") { Io.put(host); }
Io.out(ages.pairs().map(fun((name, _)) => name)); // => 0: Ada 36; 1: Alan 41; localhost[Ada, Alan]
```

With more than two or three parts, or when it is not clear which is which, a struct
is better.

## Structs

```o5s
stu Vec {
    x: num,
    y: num = 1,

    len2(): num => slf.x * slf.x + slf.y * slf.y,
    add(o: Vec): Vec => Vec { slf.x + o.x, slf.y + o.y },
    grow(k: num): slf { slf.x *= k; slf.y *= k; ret slf; }
    unit(): slf => Vec { x: 1, y: 0 },
}
fun Vec.dot(o: Vec): num => slf.x * o.x + slf.y * o.y;

let v = Vec { x: 3 };
Io.out("{v} {v.len2()}"); // => Vec { x: 3, y: 1 } 10
Io.out(v.add(Vec { 1, 1 }).grow(2)); // => Vec { x: 8, y: 4 }
Io.out(Vec.unit().dot(v)); // => 3
```

- Type names start with a capital letter.
- Fields come by name or in order, those in order first. One that is left out gets
  its default, or the empty value of its type.
- Methods stand in the struct or outside as `fun Vec.dot(...)`. `slf` is the value
  before the dot. A method that never mentions `slf` is called on the type:
  `Vec.unit()`.
- `==` asks whether two variables mean the same object, and `a.same(b)` whether
  everything in them is equal.
- `..` makes a new one that differs only in the fields that are given:

```o5s
stu Style { color: str, size: int = 12, bold: bool }
let plain = Style { "black" };
let title = Style { ..plain, size: 20, bold: tru };
Io.out("{title.color} {title.size} {plain.size}"); // => black 20 12
```

Some methods have a meaning for the language: `add` `sub` `mul` `div` `rem` `neg`
for the operators, `cmp` for `<` and sorting, `same` for `==`, `at` and `set` for
`[ ]`, `show` for text, `next` for loops and `wait` for `wat`.

```o5s
stu Money {
    cents: int,
    add(o: Money): Money => Money { slf.cents + o.cents },
    mul(k: int): Money => Money { slf.cents * k },
    cmp(o: Money): int => slf.cents - o.cents,
    same(o: Money): bool => slf.cents == o.cents,
    show(): str => "${slf.cents ~/ 100}.{slf.cents % 100:02}",
}
let price = Money { 250 };
Io.out(price * 2 + Money { 5 }); // => $5.05
Io.out([price * 3, price].min()); // => $2.50
Io.out(price + price == price * 2); // => tru
```

```o5s
stu Board {
    cells: []str = [0..9].map(fun(_) => "."),
    at(x: int, y: int): str => slf.cells[y * 3 + x],
    set(x: int, y: int, to: str) { slf.cells[y * 3 + x] = to; }
}
let b = Board { };
b[1, 1] = "x";
b[2, 1] += "!";
Io.out("{b[1, 1]} {b[2, 1]}"); // => x .!
```

Methods can be added to built-in types the same way:

```o5s
fun str.shout(): str => slf.upper() + "!";
fun list.second() => slf[1];
Io.out("hey".shout() + ["a", "b"].second()); // => HEY!b
```

Inside of `if`, `lop` and `jmp` heads, a struct needs parentheses, because `{`
starts the block there: `if v == (Vec { 1, 2 }) { }`.

## Enums

```o5s
enm Color { Red, Green = 5, Blue }
let c = Color.Blue;
Io.out("{c} {int(c)} {Color(5)}"); // => Blue 6 Green
Io.out(c == .Blue); // => tru
```

Where the type is known, `.Blue` is enough. `<` and sorting go by the numbers, as in
`c > .Red`. An enum can also stand for text:
`enm Op { Add = "+", Sub = "-" }` shows `Op.Add` as `+`.

Variants may carry fields, and `jmp` takes them out:

```o5s
enm Shape { Dot, Circle(r: num), Rect(w: num, h: num) }
fun Shape.area(): num => jmp slf {
    .Dot => 0,
    .Circle(r) => 3.14 * r * r,
    .Rect(w, h) => w * h,
};
let shapes: []Shape = [.Circle(1), .Rect(2, 3), .Dot];
Io.out(shapes.map(fun(s) => s.area())); // => [3.14, 6, 0]
Io.out(shapes[1]); // => Rect(2, 3)
```

A `jmp` that forgets a variant does not compile, so a new variant shows every
place that has to know about it.

In a variant there can be more [patterns](#pattern-matching):

```o5s
enm Ex { Num(v: num), Neg(of: Ex), Mul(a: Ex, b: Ex) }
fun Ex.simple(): Ex => jmp slf {
    .Neg(.Neg(x)) => x.simple(),
    .Mul(.Num(0), _) | .Mul(_, .Num(0)) => .Num(0),
    .Mul(.Num(a), .Num(b)) => .Num(a * b),
    _ => slf,
};
Io.out(Ex.Neg(.Neg(.Mul(.Num(2), .Num(3)))).simple()); // => Num(6)
if |.Num(v)| Ex.Num(2).simple() { Io.out("just {v}"); } // => just 2
```

## Interfaces

An `itf` says which methods a type must have. A value of it can be of any type that
has them, so different ones fit in one list:

```o5s
itf Shape {
    area(): num,
    name(): str,
    about(): str => "{slf.name()} of {slf.area()}",
}
stu Circle { r: num, area(): num => 3 * slf.r * slf.r, name(): str => "circle" }
stu Square { a: num, area(): num => slf.a * slf.a, name(): str => "square" }

let shapes: []Shape = [Circle { 1 }, Square { 2 }];
lop |s| shapes { Io.out(s.about()); } // => circle of 3
Io.out(shapes.sum_by(fun(s) => s.area())); // => square of 4
                                           // => 7
```

- A type says nowhere that it is a `Shape`. It becomes one where a `Shape` is wanted.
  If a method is missing, the compiler names it there.
- A method with a body, such as `about`, is there for all of them. More can be added
  outside: `fun Shape.twice(): num => slf.area() * 2;`.
- It stays the same object: what a method changes, everyone sees.
- The way back does not exist. When all types are known, an [enum](#enums) is the
  better choice: `jmp` can tell its variants apart, and it is faster. When only one type
  is used at a time, a [parameter without a type](#functions) costs nothing at all.

## Types for any type

A struct or enum can leave a type open. Every combination that is used becomes a
type of its own:

```o5s
stu Stack[T] {
    items: []T,
    push(x: T) { slf.items.push(x); }
    pop(): ?T => slf.items.len == 0 ? nul : slf.items.pop(),
}
enm Tree[T] { Leaf(v: T), Fork(a: Tree[T], b: Tree[T]) }
fun Tree.all(): []T => jmp slf {
    .Leaf(v) => [v],
    .Fork(a, b) => { let to = a.all(); to.append(b.all()); to }
};

let s: Stack[str];
s.push("a");
Io.out("{s.pop()} {s.pop()}"); // => a nul
let t: Tree[str] = .Fork(.Leaf("x"), .Fork(.Leaf("y"), .Leaf("z")));
Io.out(t.all()); // => [x, y, z]
```

[`std.col`](standard-library.md#stdcol) has sets, queues, heaps and sorted maps
made like this.

## Values that may be missing

`?int` is an `int` or `nul`. Every other type is never `nul`.

```o5s
fun half(n: int): ?int => n % 2 == 0 ? n ~/ 2 : nul;

Io.out(half(8) ?? 0); // => 4
if |h| half(6) { Io.out("half is {h}"); } // => half is 3
Io.out(half(3) == nul); // => tru
Io.out(half(4)! + 1); // => 3
```

| | |
| :--- | :--- |
| `x ?? other` | `x`, or `other` if it is `nul` |
| `if \|v\| x { }` | Runs with `v` as the value, if there is one |
| `jmp x { nul => ..., v => ... }` | One arm without, others with the value |
| `x?.name`, `x?.f(1)` | A field, or a call, of the value; `nul` without one |
| `x!` | The value; stops the program if there is none |
| `x == nul` | Asks |
| `try x` | The value; without one the function ends here and gives `nul` too |

The right side of `??` may leave the function or go on with the loop:

```o5s
fun sum(text: str): ?int {
    let total = 0;
    lop |part| text.split("+") { total += part.trim().int() ?? ret nul; }
    ret total;
}
Io.out("{sum("1 + 2 + 3")} {sum("1 + x")}"); // => 6 nul

let whole = 0;
lop |s| ["1", "x", "2"] { whole += s.int() ?? skp; }
Io.out(whole); // => 3
```

Behind `?.` nothing happens when there is no value, however long it goes on:

```o5s
stu Pet { name: str }
stu Person { name: str, pet: ?Pet }
let people = { "Ada": Person { "Ada", Pet { "Rex" } }, "Bob": Person { "Bob" } };
Io.out(people.get("Ada")?.pet?.name.upper()); // => REX
Io.out(people.get("Bob")?.pet?.name ?? "no pet"); // => no pet
people.get("Eve")?.pet = Pet { "Tom" }; // there is no Eve
```

## Things that can fail

`!int` is an `int`, or the reason why there is none. `bad` makes one of those:

```o5s
fun port(text: str): !int {
    let n = text.int() ?? ret bad("`{text}` is no number");
    ret n < 65536 ? n : bad("{n} is too large");
}

Io.out(port("80") ?? 0); // => 80
if |n| port("x") { Io.out(n); } el |why| { Io.out(why); } // => `x` is no number
Io.out(port("99999").why()); // => 99999 is too large
```

`try` in front of such a call is its value. When it has failed, the function ends
there and fails for the same reason:

```o5s
fun port(text: str): !int => text.int() ?? bad("`{text}` is no number");
fun range(text: str): !(int, int) {
    let (from, to) = text.split_once("-") ?? ret bad("there is no `-`");
    let a = try port(from);
    let b = try port(to);
    ret a <= b ? (a, b) : bad("{a} comes after {b}");
}
Io.out("{range("80-90")} {range("80")} {range("80-x")}"); // => Ok((80, 90)) Bad(there is no `-`) Bad(`x` is no number)
```

`?? |why|` has the reason for what is done instead, for example to say more about it:

```o5s
fun port(text: str): !int => text.int() ?? bad("`{text}` is no number");
fun line(n: int, text: str): !int => port(text) ?? |why| ret bad("line {n}: {why}");
Io.out(line(3, "x").why()); // => line 3: `x` is no number

let p = port("http") ?? |why| { Io.out("{why}, so it is 80"); 80 }; // => `http` is no number, so it is 80
port("-") ?? |why| Io.out(why); // => `-` is no number
```

- `!()` is for what has no value: `fun save(): !()`. It went well when the end is
  reached.
- The compiler warns when nobody looks at what such a call gives. `save() ?? {};`
  says that it does not matter.
- `??`, `!`, `if |x|` and `jmp` work as with `?T`. The variants for `jmp` are
  `.Ok(v)` and `.Bad(why)`.
- `r.ok()` asks, `r.why()` is the reason, and `r.opt()` a `?T`.

There are no exceptions. `panic("why")` is for mistakes in the program itself and
ends it. Only a [task](#tasks) can fail without the rest of the program.

## Cleaning up

`fin` runs something when the block around it is left, whichever way that
happens. Write it right after what it undoes:

```o5s
fun work(n: int): str {
    Io.put("open ");
    fin Io.put("close ");
    if n == 0 { ret "nothing"; }
    Io.put("work ");
    ret "done";
}
Io.out(work(1)); // => open work close done
Io.out(work(0)); // => open close nothing
```

Several run in reverse order. It also takes a block, `fin { ... }`. After a
failure it does not run: that ends the program, and the system takes everything
back.

## References and copies

Numbers, `bool`, plain enums and `str` are values. Lists, maps, arrays, structs
and enums with fields are references: two variables can mean the same object, and
a function can change what it is given. `|x|` makes a copy, with everything in it:

```o5s
let a = [1, 2];
let same = a;
let copy = |a|;
same.push(3);
Io.out("{a} {copy}"); // => [1, 2, 3] [1, 2]
```

## Memory

Memory comes from one heap and is given back when the program ends. Most programs
need nothing else. For those that run long, `mem { }` gives back whatever its
block used:

```o5s
let longest = "";
lop |i| 100000 {
    mem {
        let line = "line {i} ".times(3);
        if line.len > longest.len { longest = line; }
    }
}
Io.out("{longest}"); // => line 10000 line 10000 line 10000 
Io.out(Io.mem() < 10000); // => tru
```

What the block stores in variables or objects from outside survives, and so does
its value: `let n = mem { ... };`. There is no way to keep something that is gone,
so a `mem` block can change how much memory a program needs, but never what it
does. Good places are the body of a long loop and one frame, one request or one
file.

## Tasks

`asy` in front of a call starts a task and goes on at once; `wat` waits for its
end and is what the function gave:

```o5s
fun fib(n: int): int => n < 2 ? n : fib(n - 1) + fib(n - 2);

let a = asy fib(20);
let b = asy { ret fib(21) + 1; };
Io.out(wat a + wat b); // => 17712
```

Tasks run at the same time, on all processors. They are cheap: a program can have
hundreds of thousands. Any function can be a task and any function can wait, there
is no second kind of function for that. Whoever waits for time, for the network
or for another task takes nothing away from the others:

```o5s
con Tim = @("std.tim");
fun load(name: str): str { Tim.sleep(0.05); ret "<{name}>"; }

let from = Tim.clock();
let pages = wat ["a", "b", "c"].map(fun(n) => asy load(n));
Io.out(pages); // => [<a>, <b>, <c>]
Io.out(Tim.clock() - from < 0.14); // => tru
```

`wat` also takes a list of tasks, as here. To do the same work for a long list,
`Tsk.map(list, f)` spreads it over the processors.

### Nothing is shared

A task gets copies of its arguments and of the variables its block uses, and what
it gives is copied back. So two tasks never change the same thing, and there are
no data races and no locks to forget. Where a change would be lost, the compiler says
so:

```o5s
sta hits = 0;
fun visit() { hits += 1; } // error: a task has its own copy of `hits`
wat asy visit();
```

What several tasks work on goes into something that is made for it, all in
[`std.tsk`](standard-library.md#stdtsk):

```o5s
con Tsk = @("std.tsk");
let hits = Tsk.Count {};
let names = Tsk.cell(["Ada"]);
wat [1, 2, 3].map(fun(i) => asy {
    hits.add(i);
    names.with(fun(list) { list.push("user {i}"); });
});
Io.out("{hits.get()} {names.get().len}"); // => 6 4
```

`asy sta` declares a global that each task has for itself.

### Channels

Values go from task to task through a channel. A loop over it ends when it is
closed and empty:

```o5s
con Tsk = @("std.tsk");
let jobs: Tsk.Chan[int];
let results: Tsk.Chan[(int, int)];
lop 4 {
    asy { lop |n| jobs { results.send((n, n * n)); } };
}
asy { lop |n| 1..=5 { jobs.send(n); } jobs.close(); };
let sum = 0;
lop 5 { let (_, square) = results.next()!; sum += square; }
Io.out(sum); // => 55
```

A plain `Chan` hands a value over when both sides are there. `Tsk.chan[int](100)`
has room for 100, so that the sender can go on.

### When it ends, and when it fails

A task that is at its end closes its channels and waits for the tasks it has
started, and the program does the same. So nothing goes on behind your back.

A failure ends the task, and those it has started. `wat` passes it on to whoever
waits; `t.ok()` looks at it instead:

```o5s
fun risky(n: int): int { if n > 2 { panic("{n} is too much"); } ret n; }

let t = asy risky(5);
if t.ok() { Io.out(wat t); } el { Io.out("failed: {t.why()}"); } // => failed: 5 is too much
```

- `t.within(2.5)` waits that many seconds at most, and `t.stop()` ends a task.
- A task that nobody waits for, `asy save(x);` as a statement, tells about its
  failure on the error stream, and the program has the exit code 1 at its end.
  When the task has a name, but nobody looked at it, the one that started it
  fails.
- When all wait for each other, the program says so instead of standing still.

## Modules

Every file is a module. `pub` makes a name visible outside:

```text
// shop.o5s
pub con Max = 3;
pub stu Item { name: str, price: num }
pub fun cheap(i: Item): bool => i.price < 10;

// main.o5s
con Shop = @("shop.o5s");
con Item = Shop.Item;
let tea = Item { "tea", 4.5 };
Shop.cheap(tea);
```

- Paths are relative to the file. `@("std.mat")` is part of the
  [standard library](standard-library.md).
- An imported file only declares things. Statements belong to the main file.
- `@str("logo.txt")` is the contents of a file, taken in while compiling.
  `@gz("index.html")` is the same as gzip data, which is much smaller for texts. A
  browser takes it as it is, with the header `Content-Encoding: gzip`, and `gunzip` of
  [`std.zip`](standard-library.md#stdzip) gives the text back.
- `@os`, `@cpu` and `@chip` are texts that say what the program is made for. An `if`
  or `jmp` that asks for one only looks at the branch that fits, so the others may
  use what is not there. `@chip` is empty but for [chips](chips.md). `@bare` is a `bool`
  of the same kind: whether the program does without a C library, as with
  [`--bare`](cli.md#build) and on chips.
- `@type(x)` is the name of the type of a value, or of a type, and works in the same
  way: a function for any type can do something else for some of them, and nothing of
  the question is left in the program.
- `o5s fmt` brings spaces and indentation of a file into one form.

## C libraries and assembly

`ext "lib" fun name(params): type;` takes a function from a C library. The
library is linked as `-l<lib>`, as in `ext "m" fun cos(x: num): num;`. With
`"c"` it is the C library, which is linked anyway. The C compiler makes the
program (`o5s run` takes its native path), not the JIT.

```text
ext "c" fun strlen(s: str): int;
ext "m" fun cos(x: num): num;
Io.out(strlen("hello")); // 5
Io.out(cos(0.0));        // 1
```

Arguments and results are passed as the C ABI of the machine says. `int` is a
64-bit C integer, `num` a `double`, `bool` a 64-bit 0 or 1, and `str` a
NUL-terminated `char *`; a `str` that a C function gives back is copied into
an O5Script text. Of a list or an array of numbers the function gets the address
of the first one and may write there, so its length has to go along as another
argument. Other types are refused.

`asm fun name(params): type => "...";` defines a function whose body is
assembly, called like any other function and following the C calling
convention. The text is assembled by the C compiler in Intel syntax:

```text
asm fun sys_write(fd: int, buf: str, n: int): int => "mov rax, 1\nsyscall\nret";

let s = "hello\n";
let n = sys_write(1, s, s.len); // writes 6 bytes to fd 1
```

With `o5s build --bare` a program links no C library at all: for WebAssembly these
are [functions of the page](webassembly.md#in-a-page-of-your-own), for Windows those of its own
libraries such as `"user32"`. On Linux it speaks to the system only through system calls, as
[`Sys.call`](standard-library.md#stdsys) does too. For a
[chip](chips.md) the text is in the language of its assembler.

## Tests

```o5s
fun double(x: int): int => x * 2;

tst "double" {
    asr double(4) == 8;
    asr double(-1) < 0, "negative numbers stay negative";
}
```

`o5s test` runs the `tst` blocks, `o5s run` skips them. `asr` also works in normal
code. When it fails it shows both sides. Tests run one after the other, and a
failed one does not hold up the next.

```o5s
let hp = 120;
asr hp <= 100; // error: assertion failed: hp <= 100 (120 <= 100 is false)
```
