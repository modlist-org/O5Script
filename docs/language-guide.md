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
[Memory](#memory) · [Tasks](#tasks) · [Modules](#modules) · [Tests](#tests) ·
[Warnings and `@` words](#warnings-and--words)

The examples leave out `con Io = @("std.io");`, which the file needs at its top.

## Variables

```o5s
let level = 5;
level += 1;
con Name = "Ada";
let best: f64;
Io.out("{Name} {level} {best}"); // => Ada 6 0
```

- `let` declares a variable, `con` something that never changes. Both live until
  the end of the block.
- The type comes from the first value. Write it down as in `best: f64` when there
  is no value; the variable then starts as `0`, `fls`, `""`, `nul` or an empty
  list or map.
- A variable keeps its type:

```o5s
let level = 5;
level = "high"; // error: expected `i32`, but this is `str`
```

What happens to it later changes nothing about that. `let sum = 0` is an `i32`, so a sum of
fractions starts as `0.0`, and one that can get large as `0i64`:

```o5s
let sum = 0.0;
lop |x| [0.5, 0.25] { sum += x; }
let bytes: i64 = 0; // the same as `= 0i64`
lop 3 { bytes += 2_000_000_000; }
Io.out("{sum} {bytes}"); // => 0.75 6000000000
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
fn add(n: i32) { score += n; }
fn next_id(): i32 { sta id = 0; id += 1; ret id; }
add(5);
add(2);
next_id();
Io.out("{score} {next_id()}"); // => 7 2
```

## Numbers

| Type | |
| :--- | :--- |
| `i8` `i16` `i32` `i64` | Whole numbers with so many bits: -128 to 127, up to 32767, 2147483647, 9223372036854775807 |
| `u8` `u16` `u32` `u64` | The same without a sign: 0 to 255, 65535, 4294967295, 18446744073709551615 |
| `siz` | Lengths and indexes, see [below](#lengths-and-indexes) |
| `f32` `f64` | Floating point, with 32 and 64 bits |

A number in a program is an `i32`, one with a fraction an `f64`. Another type is written
down, in front of it or behind it. Where a type is known, the number takes that one:

```o5s
let red: u8 = 200;
let mask = 0xFFu8;
let large = 3_000_000_000i64;
let half = 0.5f32;
Io.out("{red & mask} {large} {half * 3}"); // => 200 3000000000 1.5
Io.out("{u8.max} {i16.min} {u64.max}"); // => 255 -32768 18446744073709551615
let x = 3_000_000_000; // error: this does not fit in an `i32`; an `i64` has room for it: `3_000_000_000i64`
```

An `i32` is right for most things that are counted. Take an `i64` for times, amounts of
money, sizes of files and what is multiplied often, and the small ones for files, networks,
hardware and large tables.

```o5s
Io.out(7 / 2); // => 3
Io.out(7 / 2.0); // => 3.5
Io.out(-7 % 3); // => -1
Io.out(0xFF + 0b11 + 1_000); // => 1258
Io.out(6 & 3 | 8); // => 10
Io.out(1 << 10); // => 1024
```

- `/` of two whole numbers gives a whole number, rounded towards zero. For a fraction
  one of them has to be an `f64`: `f64(a) / b` or `a / 2.0`. What the result is for
  changes nothing: `let x: f64 = 7 / 2` is `3`.
- Division by zero and `i64(1e300)` stop the program. So does an overflow with `o5s run`,
  `o5s test` and `o5s build --debug`. A program from `o5s build` does not look for one: there the
  result wraps around in its type, and `200u8 + 100u8` is `44`.
- Behind [`@wrp`](#warnings-and--words), which stands in front of a statement or a function, `+`, `-`
  and `*` wrap around everywhere, for hashes and the like.

```o5s
let big = 2147483647;
@wrp
Io.out(big + 1); // => -2147483648
Io.out(big + 1); // error: integer overflow
```

`'a'` is a number too, the one of a character. `c.char()` is the text of it.

### What a result is

- Two numbers of one type give that type: `u8 + u8` is a `u8`, `i32 * i32` an `i32`.
- A number in the program takes the type of the other side: `red + 50` is a `u8`.
- Two types give the smallest one of at least 32 bits that has room for both: `u8` and `i16`
  an `i32`, `u32` and `i32` an `i64`. Nothing has room for a `u64` and a number with a sign,
  so one of them has to be converted.
- A shift has the type of its left side: `1 << 40` moves all bits out of an `i32`, which is an
  error, and `1i64 << 40` does not.
- `x += y` and the like convert back to the type of `x`.

```o5s
let red: u8 = 200;
let more: i16 = 1000;
Io.out("{red + 50} {red + more} {i32(red) * 2}"); // => 250 1200 400
red += 50;
red += 50; // error: integer overflow
```

An overflow that can be seen without running the program is a warning. It compiles, and
`o5s run` stops when it gets there:

```o5s
fn wrong(days: i64): i64 => days * (86_400 * 1_000_000_000); // warning: `*` overflows here: 86400000000000 does not fit in an `i32`
fn nanos(days: i64): i64 => days * (86_400i64 * 1_000_000_000);
Io.out(nanos(2)); // => 172800000000000
```

### From one type to another

A number becomes a larger one by itself: `u8` to `i32`, `i32` to `siz` and `i64`, and every
whole number to `f64` and `f32`. It never becomes a smaller one by itself. The name of the
type converts it, and stops the program when it does not fit:

```o5s
let big = 5_000i64;
let small: i32 = big; // error: expected `i32`, but this is `i64`, which can be too large for that; `i32(x)` checks it
```

```o5s
let big = 5_000i64;
let small = i32(big);
let part: f32 = 0.1;
Io.out("{small} {i64(2.9)} {f32(1.0 / 3)} {part}"); // => 5000 2 0.33333334 0.1
u8(big); // error: 5000 does not fit in a u8
```

`i64(x)` of an `f64` drops the fraction. `u64(n)` of a number below 0 stops the program, as
does `i64(n)` of a `u64` that is too large.

To cut off what does not fit, say so. Behind `@wrp` sums and products wrap around in the type
of the result, and `wrap` keeps the lowest bits of any number:

```o5s
let red: u8 = 200;
@wrp
let sum = red + 100;
Io.out("{sum} {u8.wrap(1000)} {i8.wrap(200)}"); // => 44 232 -56
@wrp
fn hash(text: str): u32 {
    let h = 2166136261u32;
    lop |b| text.bytes() { h = (h ^ b) * 16777619; }
    ret h;
}
Io.out("{hash("hello"):08x}"); // => 4f9f2cab
```

### Lengths and indexes

`x.len` is a `siz`, and so is what an index takes. It has a sign, and as many bits as an
address: 64, or 32 on small chips and in WebAssembly. What fits where is the same on all of
them: an `i32` becomes a `siz` by itself, and a `siz` an `i64`. The other ways are written
down:

```o5s
let xs = [4, 5, 6];
let at = 2i64; // from a file, say
Io.out("{xs[siz(at)]} {xs.len - 1} {i32(xs.len) * 2}"); // => 6 2 6
let none: []i32;
Io.out(none.len - 1); // => -1
xs[at]; // error: expected `siz`, but this is `i64`, which can be too large for that; `siz(x)` checks it
```

Where a program for a small machine works with large numbers, `i64(n) * n` has room for the
square of a length and `n * n` may not.

## Text

A `str` is UTF-8 text that never changes. Braces insert any value:

```o5s
let name = "Ada";
let hp = 7;
Io.out("{name} has {hp * 10}%"); // => Ada has 70%
Io.out("{3.14159:.2}|{hp:3}|{hp:<3}|{hp:03}|{255:x}"); // => 3.14|  7|7  |007|ff
Io.out("a \{brace} and a \"quote\""); // => a {brace} and a "quote"
Io.out("\{{name}}"); // => {Ada}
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

Escapes are `\n`, `\t`, `\r`, `\0`, `\\`, `\"`, `\{`, `\x41` and `\u{1F600}`. A `}` needs none.
A text may go over several lines.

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
`bytes.str()`.

`int()` reads a whole number from a text, `flo()` and `num()` one with a fraction. The type
is the one that is wanted there, and otherwise `i32` and `f64`. Every type of number also
has a method with its name. All of them give `nul` for what is no number, or has no room:

```o5s
let level: ?u8 = "7".int();
Io.out("{level} {"300".u8()} {"5000000000".int()} {"5000000000".i64()} {"1.5".num()}"); // => 7 nul nul 5000000000 1.5
```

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
lop n > 1 { n /= 10; }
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
let todo: Col.Queue[i64];
todo.push(3);
lop |n| todo.pop() { Io.put("{n} "); if n > 0 { todo.push(n - 1); } }
Io.out(""); // => 3 2 1 0 

let boss = { "Ada": "Grace", "Grace": "Alan" };
let who = "Ada";
lop |next| boss.get(who) { who = next; }
Io.out(who); // => Alan
```

Something in the loop has to change the value, or it never ends.

A struct with an `op next` that gives an optional can be looped over too, until
that is `nul`:

```o5s
stu Countdown {
    n: i64,
    op next(): ?i64 { $n -= 1; ret $n < 0 ? nul : $n; }
}
lop |x| (Countdown { 3 }) { Io.put("{x} "); }
Io.out("go"); // => 2 1 0 go
```

And `lop |name, x| s` goes through the fields of a struct. Each round is compiled
for itself, so every `x` has the type of its field. The standard library reads
JSON and command lines that way.

```o5s
stu Player { name: str, hp: i64 }
let p = Player { "Ada", 7 };
lop |name, x| p { Io.put("{name}: {x}; "); }
Io.out(p.hp); // => name: Ada; hp: 7; 7
```

## Pattern matching

`jmp` picks the first arm that fits:

```o5s
fn grade(acc: f64): str => jmp acc {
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
fn size(n: i64): str => jmp n {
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
fn fizz(n: i64): str => jmp (n % 3, n % 5) {
    (0, 0) => "FizzBuzz",
    (0, _) => "Fizz",
    (_, 0) => "Buzz",
    _ => "{n}",
};
Io.out([9..=15].map(fizz).join(" ")); // => Fizz Buzz 11 Fizz 13 14 FizzBuzz

fn run(args: []str): str => jmp args {
    [] => "help",
    ["add", name] => "add {name}",
    ["add", name, ..more] => "add {name} and {more.len} more",
    [first, ..] => "what is {first}?",
};
Io.out(run(["add", "a", "b", "c"])); // => add a and 2 more

fn add(a: ?i64, b: ?i64): i64 => jmp (a, b) {
    (nul, nul) => 0,
    (x, nul) | (nul, x) => x,
    (a, b) => a + b,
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
| `nul` | No value. A name in an arm behind it has one; see [below](#values-that-may-be-missing) |
| `p \| q` `p if c` | Either; and only if `c` is true |

Where one pattern is enough, it can stand in an `if`:

```o5s
if |(name, value)| "speed=5".split_once("=") { Io.out("{name}: {value}"); } // => speed: 5
```

## Functions

```o5s
fn area(w: f64, h: f64): f64 { ret w * h; }
fn square(x: i64): i64 => x * x;
fn hello(name: str) { Io.out("hello {name}"); }
hello("you"); // => hello you
Io.out(area(2, 1.5) + square(3)); // => 12
```

The result type may be left out where the compiler can tell it. A function that
calls itself needs it.

Parameters without a type take anything that fits what the function does. The
compiler makes one version for each combination of types, so this costs nothing
while running:

```o5s
fn largest(list) {
    let best = list[0];
    lop |x| list { if x > best { best = x; } }
    ret best;
}
Io.out(largest([3, 9, 4])); // => 9
Io.out(largest(["pear", "fig"])); // => pear
```

Three types say that a parameter takes any number, and give an error where it is used with
something else: `int` for whole numbers, `flo` for those with a fraction, and `num` for all
of them. The parameter has the type of what it gets; only a whole number for a `flo` becomes
an `f64`:

```o5s
fn double(x: num) => x * 2;
fn half(x: flo) => x / 2;
fn digits(n: int): siz => "{n}".len;
Io.out("{double(1.5)} {double(200i16)} {half(3)} {digits(1_000i64)}"); // => 3 400 1.5 4
double("a"); // error: `x` takes any number, but this is `str`
```

They are for parameters, and for [methods of numbers](#structs). A
field, a variable or a list has to say how large its numbers are, as `i32` does.

Where it matters that two types are the same, or which one comes back, give the
type a name: `fn first[T](list: []T): ?T`.

A parameter with a value of its own can be left out. In a call, arguments can have
the name of their parameter:

```o5s
fn box(text: str, width: siz = 10, fill: str = "."): str => text.pad_end(width, fill);
Io.out(box("a")); // => a.........
Io.out(box("a", 4)); // => a...
Io.out(box("a", fill: "-")); // => a---------
```

The value is worked out anew in each call, so `list: []i64 = []` is a new list
every time.

A parameter is a variable of the function. `con` before the name keeps it from
changing.

## Functions as values

`fn(x) => ...` is a function without a name. It can use the variables around it:

```o5s
let least = 3;
let xs = [1, 5, 2, 7];
Io.out(xs.keep(fn(x) => x >= least)); // => [5, 7]
Io.out(xs.map(fn(x) => x * 0.5)); // => [0.5, 2.5, 1, 3.5]
Io.out(xs.fold(0, fn(sum, x) => sum + x)); // => 15
```

It copies those variables when it is made. Later changes do not reach it, and it
cannot assign to them. Lists, maps and structs are references, so the copy means
the same object:

```o5s
let step = 1;
let add = fn(x: i64) => x + step;
step = 100;
Io.out(add(1)); // => 2

let seen: []i64;
let note = fn(x: i64) { seen.push(x); };
note(4);
note(5);
Io.out(seen); // => [4, 5]
```

The type of a function is written `fn(i64): i64`. A value of that type can hold
any function with these parameters and this result:

```o5s
fn adder(k: i64): fn(i64): i64 => fn(x) => x + k;
fn twice(x: i64): i64 => x * 2;
stu Button { label: str, press: fn() }

let steps: []fn(i64): i64 = [adder(1), twice, fn(x) => x * x];
let x = 3i64;
lop |f| steps { x = f(x); }
Io.out(x); // => 64

let b = Button { "ok", fn() { Io.out("pressed"); } };
b.press(); // => pressed
```

A parameter without a type takes functions too, and then the call costs no more
than that of a named function. That is how `map` and `sort_by` do it.

## Lists

`[]i64` is a list that grows. All elements have one type.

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
- `==` does not work on lists. `a.same(b)` compares the elements, and `a === b` tells whether
  both are the same list.
- `[a..b]` is the list of what `lop |i| a..b` counts, also with `..=` and `by`:

```o5s
Io.out("{[0..5]} {[1..=3]} {[10..0 by -5]}"); // => [0, 1, 2, 3, 4] [1, 2, 3] [10, 5]
let board = [0..2].map(fn(y) => [0..3].map(fn(x) => x * y));
Io.out(board); // => [[0, 0, 0], [0, 1, 2]]
```

- `..` puts all elements of a list into a new one:

```o5s
let some = [2, 3];
Io.out([1, ..some, 4, ..some]); // => [1, 2, 3, 4, 2, 3]
```

[Standard library](standard-library.md#lists-and-arrays) has all methods.

## Arrays

`[3]i64` has a fixed length, a constant. Its elements lie side by side, also in
several dimensions:

```o5s
con Size = 3;
let a: [Size]i64;
a[1] = 5;
let grid = [2][3]f64{ 1, 2, 3, 4, 5, 6 };
grid[1][2] *= 10;
Io.out("{a} {a.len} {grid[1][2]}"); // => [0, 5, 0] 3 60
let ones = [4]i64{ 1 };
Io.out(ones.sum()); // => 4
```

One value in the braces fills the whole array. Arrays have the methods of lists,
except for those that change the length. An index that is known to be wrong is
found while compiling.

Elements take only the space of their type: one byte for `[]u8` and `[]bool`, two
for `[]i16`, four for `[]f32`. A larger number that is stored in a small element keeps its
lowest bits, so that a buffer can be filled step by step. Only elements do that: a variable,
a field or a parameter needs the type written down. Unless the line itself shows that the
number fits, there is a warning. `u8.wrap(x)` says that it is meant, and `u8(x)` checks that
it fits:

```o5s
let bytes: []u8 = [1, 2, 3];
let word = 0x1234;
bytes[0] = u8.wrap(word);
bytes[1] = u8.wrap(word >> 8);
bytes.push(word & 15);
bytes.push(word); // warning: an `i32` may not fit in a `u8`, and then the element keeps only its lowest 8 bits
Io.out("{bytes} {i32(bytes[0]) * 1000}"); // => [52, 18, 3, 4, 52] 52000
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

let count: {str: i64};
lop |w| "a b a".split(" ") { count[w] = (count.get(w) ?? 0) + 1; }
Io.out(count); // => {a: 2, b: 1}
```

Keys are `str`, any whole number, `bool` or a plain enum. `m[k]` stops the program when the
key is missing; `m.get(k)` gives `nul` instead. A map keeps the order in which its
keys came in.

## Tuples

Parentheses put a few values together that do not need a name. This is how a
function gives back more than one:

```o5s
fn min_max(list: []i64): (i64, i64) => (list.min(), list.max());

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
words.sort_on(fn(w) => (w.len, w));
Io.out(words); // => [fig, kiwi, pear]
```

The parts can get names wherever a variable begins: in `let` and `con`, in loops,
in `if |...|` and in parameters. `_` leaves one out.

```o5s
let ages = { "Ada": 36, "Alan": 41 };
lop |(name, age), i| ages.pairs() { Io.put("{i}: {name} {age}; "); }
if |(host, _)| "localhost:80".split_once(":") { Io.put(host); }
Io.out(ages.pairs().map(fn((name, _)) => name)); // => 0: Ada 36; 1: Alan 41; localhost[Ada, Alan]
```

With more than two or three parts, or when it is not clear which is which, a struct
is better.

## Structs

```o5s
stu Vec {
    x: f64,
    y: f64 = 1,

    fn len2(): f64 => $x * $x + $y * $y,
    fn add(o: Vec): Vec => Vec { $x + o.x, $y + o.y },
    fn grow(k: f64): slf { $x *= k; $y *= k; ret slf; }
    fn dot(o: Vec): f64 => $x * o.x + $y * o.y,
    fn unit(): slf => Vec { x: 1, y: 0 },
}

let v = Vec { x: 3 };
Io.out("{v} {v.len2()}"); // => Vec { x: 3, y: 1 } 10
Io.out(v.add(Vec { 1, 1 }).grow(2)); // => Vec { x: 8, y: 4 }
Io.out(Vec.unit().dot(v)); // => 3
```

- Type names start with a capital letter.
- Fields come by name or in order, those in order first. One that is left out gets
  its default, or the empty value of its type.
- Methods stand in the struct and begin with `fn`. `slf` is the value before the dot, and
  `$x` its field or method `x`. A method that mentions neither is called on the type:
  `Vec.unit()`.
- What follows `=>` ends with a comma in there, as a field does.
- `..` makes a new one that differs only in the fields that are given:

```o5s
stu Style { color: str, size: i64 = 12, bold: bool }
let plain = Style { "black" };
let title = Style { ..plain, size: 20, bold: tru };
Io.out("{title.color} {title.size} {plain.size}"); // => black 20 12
```

### Operators

What the language itself uses starts with `op` instead of `fn`: `op +` `op -` `op *` `op /`
`op %` for the operators, `op cmp` for `<` and sorting, `op ==`, `op []` and `op []=`,
`op show` for text, `op next` for loops and `op wait` for `wat`. `op -()` without a
parameter is for `-x`.

```o5s
stu Money {
    cents: i64,
    op +(o: Money): Money => Money { $cents + o.cents },
    op *(k: i64): Money => Money { $cents * k },
    op cmp(o: Money): i64 => $cents - o.cents,
    op ==(o: Money): bool => $cents == o.cents,
    op show(): str => "${$cents / 100}.{$cents % 100:02}",
}
let price = Money { 250 };
Io.out(price * 2 + Money { 5 }); // => $5.05
Io.out([price * 3, price].min()); // => $2.50
Io.out(price + price == price * 2); // => tru
```

`op ==` with nothing behind it compares all fields. Without one `==` is an error, for it
could mean two things. `===` and `!==` ask the other one: whether both sides are the same
object.

```o5s
stu Spot { x: i32, y: i32, op ==, }
let a = Spot { 1, 2 };
let b = a;
let c = Spot { 1, 2 };
Io.out("{a == c} {a === c} {a === b}"); // => tru fls tru
Io.out([a, c].has(Spot { 1, 2 })); // => tru

stu Plain { x: i32 }
let p = Plain { 1 };
Io.out(p.x);
Io.out(p == p); // error: `Plain` says nothing about `==`
```

Brackets take as many values as the operator has parameters:

```o5s
stu Board {
    cells: []str = [0..9].map(fn(_) => "."),
    op [](x: siz, y: siz): str => $cells[y * 3 + x],
    op []=(x: siz, y: siz, to: str) { $cells[y * 3 + x] = to; }
}
let b = Board { };
b[1, 1] = "x";
b[2, 1] += "!";
Io.out("{b[1, 1]} {b[2, 1]}"); // => x .!
```

### Methods from outside

Methods can be added to built-in types, enums and structs of other files. Those of a struct
in the same file belong in its braces. `int`, `flo` and `num` stand for all
numbers of a kind there as well, while `fn i64.name()` is for an `i64` and nothing else:

```o5s
fn str.shout(): str => $upper() + "!";
fn list.second() => slf[1];
fn num.twice() => slf * 2;
fn u8.twice() => i32(slf) * 2;
Io.out("hey".shout() + ["a", "b"].second()); // => HEY!b
Io.out("{21.twice()} {1.5.twice()} {200u8.twice()}"); // => 42 3 400
```

Of several with the same name the one for the exact type is taken, then that of `int` or
`flo`, then that of `num`.

Inside of `if`, `lop` and `jmp` heads, a struct needs parentheses, because `{`
starts the block there: `if v == (Vec { 1, 2 }) { }`.

## Enums

```o5s
enm Color { Red, Green = 5, Blue }
let c = Color.Blue;
Io.out("{c} {i64(c)} {Color(5)}"); // => Blue 6 Green
Io.out(c == .Blue); // => tru
```

Where the type is known, `.Blue` is enough. `<` and sorting go by the numbers, as in
`c > .Red`. An enum can also stand for text:
`enm Op { Add = "+", Sub = "-" }` shows `Op.Add` as `+`.

Variants may carry fields, and `jmp` takes them out:

```o5s
enm Shape { Dot, Circle(r: f64), Rect(w: f64, h: f64) }
fn Shape.area(): f64 => jmp slf {
    .Dot => 0,
    .Circle(r) => 3.14 * r * r,
    .Rect(w, h) => w * h,
};
let shapes: []Shape = [.Circle(1), .Rect(2, 3), .Dot];
Io.out(shapes.map(fn(s) => s.area())); // => [3.14, 6, 0]
Io.out(shapes[1]); // => Rect(2, 3)
```

A `jmp` that forgets a variant does not compile, so a new variant shows every
place that has to know about it.

In a variant there can be more [patterns](#pattern-matching):

```o5s
enm Ex { Num(v: f64), Neg(of: Ex), Mul(a: Ex, b: Ex) }
fn Ex.simple(): Ex => jmp slf {
    .Neg(.Neg(x)) => x.simple(),
    .Mul(.Num(0), _) | .Mul(_, .Num(0)) => .Num(0),
    .Mul(.Num(a), .Num(b)) => .Num(a * b),
    _ => slf,
};
Io.out(Ex.Neg(.Neg(.Mul(.Num(2), .Num(3)))).simple()); // => Num(6)
if |.Num(v)| Ex.Num(2).simple() { Io.out("just {v}"); } // => just 2
```

Methods and operators of an enum stand outside of it. One with fields can be compared
once it has an `op ==`, and `op Name.==;` compares everything that a variant carries:

```o5s
enm Shape { Dot, Circle(r: f64) }
op Shape.==;
op Shape.*(k: f64): Shape => jmp slf { .Dot => .Dot, .Circle(r) => .Circle(r * k) };
Io.out(Shape.Circle(1) * 2 == .Circle(2)); // => tru
```

## Interfaces

An `itf` says which methods a type must have. A value of it can be of any type that
has them, so different ones fit in one list:

```o5s
itf Shape {
    fn area(): f64,
    fn name(): str,
    fn about(): str => "{$name()} of {$area()}",
}
stu Circle { r: f64, fn area(): f64 => 3 * $r * $r, fn name(): str => "circle" }
stu Square { a: f64, fn area(): f64 => $a * $a, fn name(): str => "square" }

let shapes: []Shape = [Circle { 1 }, Square { 2 }];
lop |s| shapes { Io.out(s.about()); } // => circle of 3
Io.out(shapes.sum_by(fn(s) => s.area())); // => square of 4
                                           // => 7
```

- A type says nowhere that it is a `Shape`. It becomes one where a `Shape` is wanted.
  If a method is missing, the compiler names it there.
- A method with a body, such as `about`, is there for all of them. More can be added
  outside: `fn Shape.twice(): f64 => $area() * 2;`.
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
    fn push(x: T) { $items.push(x); }
    fn pop(): ?T => $items.len == 0 ? nul : $items.pop(),
}
enm Tree[T] { Leaf(v: T), Fork(a: Tree[T], b: Tree[T]) }
fn Tree.all(): []T => jmp slf {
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

`?i64` is an `i64` or `nul`. Every other type is never `nul`.

```o5s
fn half(n: i64): ?i64 => n % 2 == 0 ? n / 2 : nul;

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
fn sum(text: str): ?i64 {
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

`!i64` is an `i64`, or the reason why there is none. A `!` right in front of a text makes one of
those, and the text is the reason:

```o5s
fn port(text: str): !i64 {
    let n = text.int() ?? ret !"`{text}` is no number";
    ret n < 65536 ? n : !"{n} is too large";
}

Io.out(port("80") ?? 0); // => 80
if |n| port("x") { Io.out(n); } el |why| { Io.out(why); } // => `x` is no number
Io.out(port("99999").why()); // => 99999 is too large
```

`try` in front of such a call is its value. When it has failed, the function ends
there and fails for the same reason:

```o5s
fn port(text: str): !i64 => text.int() ?? !"`{text}` is no number";
fn range(text: str): !(i64, i64) {
    let (from, to) = text.split_once("-") ?? ret !"there is no `-`";
    let a = try port(from);
    let b = try port(to);
    ret a <= b ? (a, b) : !"{a} comes after {b}";
}
Io.out("{range("80-90")} {range("80")} {range("80-x")}"); // => Ok((80, 90)) Bad(there is no `-`) Bad(`x` is no number)
```

`?? |why|` has the reason for what is done instead, for example to say more about it:

```o5s
fn port(text: str): !i64 => text.int() ?? !"`{text}` is no number";
fn line(n: i64, text: str): !i64 => port(text) ?? |why| ret !"line {n}: {why}";
Io.out(line(3, "x").why()); // => line 3: `x` is no number

let p = port("http") ?? |why| { Io.out("{why}, so it is 80"); 80 }; // => `http` is no number, so it is 80
port("-") ?? |why| Io.out(why); // => `-` is no number
```

- `!()` is for what has no value: `fn save(): !()`. It went well when the end is
  reached.
- The compiler warns when nobody looks at what such a call gives. `save() ?? {};`
  says that it does not matter.
- `!` takes only the text behind it, so a reason in a variable is `!"{why}"`. In front of a
  `bool` it is "not".
- `??`, `!`, `if |x|` and `jmp` work as with `?T`. The variants for `jmp` are
  `.Ok(v)` and `.Bad(why)`.
- `r.ok()` asks, `r.why()` is the reason, and `r.opt()` a `?T`.

There are no exceptions. `panic "why"` is for mistakes in the program itself and
ends it. Only a [task](#tasks) can fail without the rest of the program.

## Cleaning up

`fin` runs something when the block around it is left, whichever way that
happens. Write it right after what it undoes:

```o5s
fn work(n: i64): str {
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
Io.out("{a === same} {a === copy}"); // => tru fls
```

A number, a `bool` or a text has nothing to copy, so `|n|` is an error there; how far a number is
from 0 says `n.abs()`. Right behind `??` the bars hold [the reason](#things-that-can-fail), and a
copy needs parentheses: `r ?? (|x|)`.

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
fn fib(n: i64): i64 => n < 2 ? n : fib(n - 1) + fib(n - 2);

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
fn load(name: str): str { Tim.sleep(0.05); ret "<{name}>"; }

let from = Tim.clock();
let pages = wat ["a", "b", "c"].map(fn(n) => asy load(n));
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
fn visit() { hits += 1; } // error: a task has its own copy of `hits`
wat asy visit();
```

What several tasks work on goes into something that is made for it, all in
[`std.tsk`](standard-library.md#stdtsk):

```o5s
con Tsk = @("std.tsk");
let hits = Tsk.Count {};
let names = Tsk.cell(["Ada"]);
wat [1, 2, 3].map(fn(i) => asy {
    hits.add(i);
    names.with(fn(list) { list.push("user {i}"); });
});
Io.out("{hits.get()} {names.get().len}"); // => 6 4
```

`asy sta` declares a global that each task has for itself.

### Channels

Values go from task to task through a channel. A loop over it ends when it is
closed and empty:

```o5s
con Tsk = @("std.tsk");
let jobs: Tsk.Chan[i64];
let results: Tsk.Chan[(i64, i64)];
lop 4 {
    asy { lop |n| jobs { results.send((n, n * n)); } };
}
asy { lop |n| 1..=5 { jobs.send(n); } jobs.close(); };
let sum = 0;
lop 5 { let (_, square) = results.next()!; sum += square; }
Io.out(sum); // => 55
```

A plain `Chan` hands a value over when both sides are there. `Tsk.chan[i64](100)`
has room for 100, so that the sender can go on.

### When it ends, and when it fails

A task that is at its end closes its channels and waits for the tasks it has
started, and the program does the same. So nothing goes on behind your back.

A failure ends the task, and those it has started. `wat` passes it on to whoever
waits; `t.ok()` looks at it instead:

```o5s
fn risky(n: i64): i64 { if n > 2 { panic "{n} is too much"; } ret n; }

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
pub stu Item { name: str, price: f64 }
pub fn cheap(i: Item): bool => i.price < 10;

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

`ext "lib" fn name(params): type;` takes a function from a C library. The
library is linked as `-l<lib>`, as in `ext "m" fn cos(x: f64): f64;`. With
`"c"` it is the C library, which is linked anyway. The C compiler makes the
program (`o5s run` takes its native path), not the JIT.

```text
ext "c" fn strlen(s: str): siz;
ext "m" fn cos(x: f64): f64;
Io.out(strlen("hello")); // 5
Io.out(cos(0.0));        // 1
```

Arguments and results are passed as the C ABI of the machine says. `i32` is an `int`,
`i64` an `int64_t`, `u8` a `uint8_t` and so on, `siz` a `size_t`, `f32` a `float`, `f64` a
`double`, `bool` a 64-bit 0 or 1, and `str` a NUL-terminated `char *`. A `siz` below 0 stops
the program before it gets there, as a `size_t` never is; a `str` that a C function gives back is copied into
an O5Script text. Of a list or an array of numbers the function gets the address
of the first one and may write there, so its length has to go along as another
argument. Other types are refused.

`asm fn name(params): type => "...";` defines a function whose body is
assembly, called like any other function and following the C calling
convention. The text is assembled by the C compiler in Intel syntax:

```text
asm fn sys_write(fd: i64, buf: str, n: i64): i64 => "mov rax, 1\nsyscall\nret";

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
fn double(x: i64): i64 => x * 2;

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

## Warnings and `@` words

A warning is about what compiles but is hardly meant: a variable, parameter, function or type that
nobody uses, a field that nobody reads, a number that may be cut or overflows.
[Limits and errors](limits-and-errors.md#warnings) lists all of them. `o5s check` and `o5s build`
show them.

`@shh` says that it is meant. It stands in front of a declaration, a field, a parameter or a
statement and holds for all that is inside, best on a line of its own:

```o5s
stu Header {
    magic: u32,
    @shh
    spare: u32, // the format has it, and this program does not care
}
@shh
fn on_key(key: i32, held: bool) { Io.out("key {key}"); }
fn on_click(x: i32, y: i32) { Io.out("at {x}"); } // warning: `y` is never used
fn on_wheel(_: i32, @shh y: i32) { Io.out("wheel"); }

on_key(5, tru); // => key 5
on_click(1, 2); // => at 1
on_wheel(1, 2); // => wheel
Io.out(Header { 7 }.magic); // => 7
```

`_` in place of a name says the same of a parameter or of a part that is taken out, as often as
needed. A name such as `_y` is one like any other.

`@wrp` lets `+`, `-` and `*` wrap around in all that is inside, in every build, and nothing is
said about that either. It does not hold for the functions that are called there, and both
can stand in front of the same thing:

```o5s
@wrp
fn next(seed: u32): u32 => seed * 1664525 + 1013904223;
Io.out(next(next(1))); // => 1586005467
```

`@shh;` at the top of a file is about the whole file. Neither of them hides an error.
