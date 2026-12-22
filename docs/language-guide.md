# Language Guide

[Index](README.md) · Previous: [Overview](overview.md) · Next: [Standard library](standard-library.md)

- [Basics](#basics)
- [Variables](#variables)
- [Types](#types)
- [Operators](#operators)
- [Conditions](#conditions)
- [Loops](#loops)
- [Pattern Matching](#pattern-matching-jmp)
- [Functions](#functions)
- [Strings](#strings)
- [Arrays](#arrays)
- [Structs](#structs)
- [Enumerations](#enumerations)
- [Labels](#labels)
- [Modules](#modules)

## Basics

A program is a list of statements. The value of the last expression is the
result. Without one, the result is `0`.

```o5s
// Line comment
/* Block
   comment */
let width = 16;
let height = 9;
width / height * 9 // => 16
```

End statements with `;`. A newline does not end a statement, so a missing `;`
before a line that starts with an operator, `(` or `[` joins the two lines.

Names use ASCII letters, digits and `_`, and do not start with a digit.
Declarations must come before their use, except functions, which can be called
before they are declared.

## Variables

| Declaration | Lifetime | Can change |
| :--- | :--- | :--- |
| `let x = 1;` | Current block, current run | Yes |
| `sta x = 1;` | All runs of the program | Yes |
| `con x = 1;` | Constant | No |

```o5s
let speed = 10;
speed += 5;
speed -= 1;
speed *= 2;
speed /= 4;
speed // => 7
```

`+=`, `-=`, `*=` and `/=` exist. `%=`, `++` and `--` do not.

A block opens a scope. An inner `let` with the same name hides the outer one:

```o5s
let x = 1;
{
    let x = 2;
}
x // => 1
```

### State (`sta`)

The initializer runs once. Later runs keep the value.

```o5s
sta frames = 0;
frames += 1;
frames // => 1, then 2, then 3
```

`sta` holds numbers, strings, arrays and structs. Inside a function it works
like a C `static` variable. All callers share it:

```o5s
fun next(): num {
    sta id = 0;
    id += 1;
    ret id;
}
next() * 10 + next() // => 12, then 34
```

A computed initializer such as `sta start = #Time;` is evaluated the first time
the declaration is reached. When it stands at the top level, that is the first
run of the main program. A tag that runs earlier reads `0`.

### Constants (`con`)

A constant expression is computed at compile time and is visible in functions
and tags:

```o5s
con Mat = @("std.mat");
con HalfTurn = Mat.pi;
con Degrees = 180 / HalfTurn;

fun toDegrees(rad: num) => Mat.round(rad * Degrees);
toDegrees(Mat.pi / 2) // => 90
```

A `con` that depends on a run (`con b = #Bpm;`) is a read-only local. Functions
and tags cannot see it. A `con` array is also local to its frame. Structs cannot
be `con`.

```o5s
con Max = 100;
Max = 200; // compile error: CannotAssignToConstant
```

## Types

| Type | Values |
| :--- | :--- |
| `num` | 64-bit floating point. Also used for true (`1`) and false (`0`) |
| `str` | UTF-8 text of up to 256 bytes |
| `[N]num`, `[N]str`, `[N][M]num` | Fixed-size array |
| A `stu` name | Struct |
| An `enm` name | Same as `num` or `str`, documents intent |

Annotations are optional. A variable keeps the type of its first value:

```o5s
let count: num = 3;
let title: str = "Song";
let level = 5;
level = "high"; // compile error: TypeMismatch
```

Unannotated function parameters are *dynamic*: they accept a number or a string,
and are checked at run time only where it matters.

Number literals are decimal: `42`, `3.14`, `.5`. There is no exponent or
hexadecimal form.

> **Initialize strings.** `let s: str;` starts as the number `0`, and so do
> `str` array elements and struct fields that are not set. Write
> `let s = "";`.

### Truth

`0`, `NaN` and `""` are false. Everything else is true.

```o5s
0 ? "yes" : "no" // => "no"
"" ? "yes" : "no" // => "no"
"0" ? "yes" : "no" // => "yes"
```

## Operators

From loosest to tightest:

| Level | Operators | Notes |
| ---: | :--- | :--- |
| 1 | `a ? b : c` | Evaluates one branch only |
| 2 | `\|\|` | Returns the first true operand, else the last |
| 3 | `&&` | Returns the first false operand, else the last |
| 4 | `\|` | Bitwise or |
| 5 | `^` | Bitwise xor, not power |
| 6 | `&` | Bitwise and |
| 7 | `==` `!=` | Work on both types. Values of different types are never equal |
| 8 | `<` `<=` `>` `>=` | Numbers only |
| 9 | `<<` `>>` | Shifts |
| 10 | `+` `-` | `+` also joins strings |
| 11 | `*` `/` `%` | `%` keeps the sign of the left operand |
| 12 | `-x` `!x` `~x` | Negate, not, bitwise not |

```o5s
1 + 2 * 3 // => 7
-7 % 3 // => -1
2 ^ 3 // => 1
"" || "untitled" // => "untitled"
"3" == 3 // => 0
1 / 0 // => Infinity
5 % 0 // => NaN
```

As in C, `==` binds tighter than `&`. Use parentheses around bit tests:

```o5s
6 & 3 == 3 // => 0
(6 & 2) == 2 // => 1
```

Bitwise operators truncate their operands to 64-bit integers.

## Conditions

```o5s
let accuracy = 97.5;
if accuracy >= 100 {
    "perfect"
} lf accuracy >= 95 {
    "great"
} el {
    "good"
} // => "great"
```

Braces are required, parentheses are not. An `if` is a value only when it is the
last item of a block, has an `el`, and every branch ends in a value. It cannot
stand directly inside an expression. Use the ternary operator, or a block:

```o5s
let hp = 20;
let color = hp < 25 ? "red" : hp < 50 ? "yellow" : "green";
let bonus = { if hp > 10 { 5 } el { 0 } };
"{color} {bonus}" // => "red 5"
```

## Loops

There is one loop keyword, `lop`:

| Form | Runs |
| :--- | :--- |
| `lop 10 { }` | 10 times |
| `lop \|i\| 10 { }` | `i` from 0 to 9 |
| `lop \|i\| 2..5 { }` | `i` = 2, 3, 4 |
| `lop \|i\| 2..=5 { }` | `i` = 2, 3, 4, 5 |
| `lop \|v\| array { }` | Each element |
| `lop \|v, i\| array { }` | Each element with its index |
| `lop tru { }` or `lop 1 { }` | Until `out` or `ret` |

> **`lop 1 { }` is endless.** The literal `1` means "true", not "once".
> `lop n { }` with a variable that equals 1 runs once.

```o5s
let sum = 0;
lop |i| 1..=10 {
    if i % 2 { skp; }
    if i > 8 { out; }
    sum += i;
}
sum // => 20
```

`skp` continues with the next iteration and `out` leaves the innermost loop.
Loops count upward by 1. A range whose start is past its end runs zero times.
To count down or in larger steps, compute the value from the index:

```o5s
let text = "";
lop |i| 5 {
    let countdown = 5 - i;
    text = text + countdown + " ";
}
text // => "5 4 3 2 1 "
```

A loop variable can end at a fraction: `0..2.5` gives 0, 1, 2. The limit is
evaluated once, before the first iteration.

There is no `while`. Use an endless loop with `out`:

```o5s
let n = 27;
let steps = 0;
lop tru {
    if n == 1 { out; }
    n = n % 2 ? n * 3 + 1 : n / 2;
    steps += 1;
}
steps // => 111
```

## Pattern Matching (`jmp`)

`jmp` compares one value with a list of patterns and takes the first match.

| Pattern | Matches |
| :--- | :--- |
| `5`, `-1`, `"text"` | That value |
| `1 \| 2 \| 3` | Any of up to 8 patterns |
| `80..90` | 80 or more, less than 90 |
| `90..=100` | 90 to 100, both included |
| `Color.Red` | An enumeration member |
| `_` | Anything else |

```o5s
fun grade(acc: num): str {
    ret jmp acc {
        100 => "PP",
        95..100 => "S",
        90..95 => "A",
        _ => "B"
    };
}
grade(100) + grade(97.2) + grade(90) + grade(12) // => "PPSAB"
```

Patterns are literals or enumeration members. Variables and `con` names are not
allowed. Without `_`, an unmatched value gives `0`.

An arm can be a block, and `jmp` can stand alone as a statement:

```o5s
let combo = 0;
let misses = 0;
let judgement = "miss";
jmp judgement {
    "perfect" | "great" => { combo += 1; }
    "miss" => {
        combo = 0;
        misses += 1;
    }
    _ => { }
}
misses // => 1
```

**Jump tables.** `jmp` goes straight to the arm when every label is a whole
number, all labels lie within 64 consecutive values, and none is below -128.
With ranges, strings or wider gaps, the patterns are compared in order.

> **`skp` inside `jmp`.** In an arm, `skp` leaves the `jmp`. It does not
> continue the surrounding loop. `out` does leave the surrounding loop.

```o5s
let visited = 0;
lop |i| 5 {
    jmp i {
        1 => { skp; }
        3 => { out; }
        _ => { }
    }
    visited += 1;
}
visited // => 3
```

To continue the loop, test with `if` before the `jmp`.

### Fallthrough Form

Labels written with `:` behave like a C `switch`: execution continues into the
next label until `skp`. This form is a statement and has no value.

```o5s
let r = 0;
jmp 2 {
    1:
        r = 10;
        skp;
    2:
    3:
        r = 20;
        skp;
    _:
        r = 99;
}
r // => 20
```

## Functions

```o5s
fun area(w: num, h: num): num {
    ret w * h;
}
fun double(x) => x * 2;

double(area(3, 4)) // => 24
```

- A function takes up to 8 parameters.
- A `{ }` body must end every path with `ret`. A path that can reach the end is
  `MissingReturn`.
- An arrow body is a single expression.
- Functions can be called before their declaration and can call themselves.
- `con` in front of a parameter makes it read-only.

```o5s
fun factorial(con n: num): num {
    if n <= 1 { ret 1; }
    ret n * factorial(n - 1);
}
factorial(10) // => 3628800
```

At most 64 calls can be active at once, fewer when functions have many locals.
Deeper recursion fails with `StackOverflow`:

```o5s
fun depth(n: num): num {
    if n == 0 { ret 0; }
    ret 1 + depth(n - 1);
}
depth(63) // => 63
depth(64) // runtime error: StackOverflow
```

Numbers and strings are passed by value: assigning to such a parameter does not
affect the caller. Structs are passed [by reference](#references-and-copies).
Arrays cannot be passed or returned, so keep a shared array in a top-level
`sta`.

## Strings

`+` joins a string with a string or number. `{ }` inserts any expression:

```o5s
let bpm = 180;
let title = "Song";
"{title} @ {bpm} BPM, x2 = {bpm * 2}" // => "Song @ 180 BPM, x2 = 360"
"a" + 1 + 2 // => "a12"
1 + 2 + "a" // => "3a"
```

| Write | To get |
| :--- | :--- |
| `{{` `}}` | A literal `{` `}` |
| `\"` `\\` | A quote, a backslash |
| `\n` `\r` `\t` | Newline, carriage return, tab |

A string inside an inserted expression needs escaped quotes:

```o5s
let missCount = 0;
"{missCount == 0 ? \"FC\" : \"clear\"} {{raw}}" // => "FC {raw}"
```

Numbers are written in their shortest exact form: `1.5`, `3`,
`0.30000000000000004`. There is no format suffix such as `{x:0.00}`. Round the
value first:

```o5s
con Mat = @("std.mat");
let acc = 97.53186;
"{Mat.round(acc * 100) / 100}%" // => "97.53%"
```

Rounding drops trailing zeros (`97.5`). The
[fixed-decimal example](examples.md#fixed-decimals-and-clock-text) keeps them.

`+=` between two strings works. To append a number, use the long form:

```o5s
let s = "x";
s += "y";
s = s + 1;
s += 1; // compile error: TypeMismatch
s // => "xy1"
```

**Limits.** One string holds 256 bytes, not characters: `"한"` takes 3. One run
can build 64 KB in total, and every `+` counts the length of its result. Slices,
searches and lengths are in [`std.str`](standard-library.md#stdstr-text).

A string local from an inner block cannot be assigned directly to an outer
variable. Copy it with `|...|`:

```o5s
let label = "none";
{
    let inner = "ready";
    label = |inner|;
}
label // => "ready"
```

## Arrays

Arrays have a fixed size and hold numbers or strings.

```o5s
let scores = [10, 20, 30];
let zeros: [4]num;
let typed = [3]num{ 1, 2, 3 };

scores[1] = 25;
scores[1] += 5;
scores[1] + zeros[0] + typed.len // => 33
```

```o5s
let values = [4, 8, 15];
let weighted = 0;
lop |v, i| values {
    weighted += v * i;
}
weighted // => 38
```

Changing `v` does not change the array. Assign to `values[i]` instead.

Up to four dimensions are supported. `lop` over an array needs a single
dimension, so nest loops over `.len` for the others:

```o5s
let grid: [2][3]num;
lop |r| grid.len {
    lop |c| grid[0].len {
        grid[r][c] = r * 10 + c;
    }
}
grid[1][2] // => 12
```

An index must be a whole number inside the array:

```o5s
let a = [1, 2, 3];
let i = 3;
a[3] // compile error: IndexOutOfBounds
a[i] // runtime error: OutOfBounds
```

An array is not a value. It cannot be assigned to another variable, passed,
returned, compared or resized, and it cannot hold structs. Array sizes in
annotations are number literals, not `con` names.

## Structs

```o5s
stu Vec {
    x: num,
    y: num,

    lenSq(): num {
        ret slf.x * slf.x + slf.y * slf.y;
    },

    scale(k: num): slf {
        slf.x *= k;
        slf.y *= k;
    }
}

let v = Vec { x: 3, y: 4 };
let w = Vec { 1, 2 };
v.x += w.x;
v.scale(2).lenSq() // => 128
```

- Fields are `num`, `str` or another struct declared earlier. Arrays are not
  allowed as fields.
- Values can be named or in order. Numeric fields that are left out are `0`.
- `let v: Vec;` creates a zeroed struct.

### Methods and `slf`

`slf` is the struct the method was called on. There is no parameter for it: a
method that mentions `slf` receives it automatically. A method without `slf` is
a plain helper and can be called on the type:

```o5s
stu Angle {
    rad: num,
    fromDegrees(deg: num): num { ret deg * 3.141592653589793 / 180; },
    turn(by: num) { slf.rad += by; }
}

// Methods can be added after the declaration.
fun Angle.isZero(): num => slf.rad == 0;

let a = Angle { Angle.fromDegrees(180) };
a.turn(-a.rad);
a.isZero() // => 1
```

A method may omit `ret`. It then returns `0`, even when its last line is an
expression. A method declared `: slf` returns the struct itself, which allows
chaining (`v.scale(2).lenSq()`).

### References and Copies

Assigning or passing a struct refers to the same struct. `|...|` copies it:

```o5s
stu Point { x: num, y: num }

fun moveRef(p: Point) { p.x += 10; ret 0; }
fun moveCopy(p: |Point|) { p.x += 10; ret p.x; }

let a = Point { 1, 2 };
let same = a;
let copy = |a|;
same.x = 5;
moveRef(a);
moveCopy(a);
"{a.x} {copy.x}" // => "15 1"
```

A reference cannot outlive the struct it points to:

```o5s
stu Point { x: num, y: num }
let outer = Point { 0, 0 };
{
    let inner = Point { 1, 2 };
    outer = inner; // compile error: LifetimeError
}
```

`outer = |inner|;` is allowed there.

Structs are passed to functions by name. A literal (`f(Point { 1, 2 })`) is not
accepted, and a function cannot return a struct. Let the function fill a struct
the caller owns instead.

### Structs in `sta`

Fields of a `sta` struct can be read and assigned directly. Methods and
functions receive a temporary **copy** of it, so changes they make are lost:

```o5s
stu Counter { n: num, add() { slf.n += 1; } }
sta c = Counter { 0 };
c.add();
c.n // => 0, then 0
```

Change a local copy and write it back:

```o5s
stu Counter { n: num, add() { slf.n += 1; } }
sta c = Counter { 0 };
let work = |c|;
work.add();
c = |work|;
c.n // => 1, then 2
```

## Enumerations

```o5s
enm Judge {
    Miss,
    Good = 10,
    Great,
}
enm Mode { Easy = "easy", Hard = "hard" }

fun points(j: Judge): num {
    ret jmp j {
        Judge.Great => 300,
        Judge.Good => 100,
        _ => 0
    };
}
"{Judge.Great} {points(Judge.Great)} {Mode.Hard}" // => "11 300 hard"
```

Members count up from `0` or from the last explicit value. Explicit values are
whole numbers or strings, not both in one `enm`. Members are always written with
the name of the enumeration. The annotation is checked as `num` or `str` only: a
`Judge` variable accepts any number.

## Labels

`go $name` jumps to `$name` in the same function, tag or main program. Loops and
`jmp` cover most needs. Labels help with state machines:

```o5s
let tries = 0;
$again
tries += 1;
if tries < 3 { go $again; }
tries // => 3
```

## Modules

There are no built-in global functions. Import what the script uses:

```o5s
con Mat = @("std.mat");
con Std = @("std");
con Str = Std.Str;

Mat.max(3, 7) + Str.len("abc") // => 10
```

Imports are resolved at compile time and add no instructions. The path must be a
standard module. A script cannot import another file. An unknown path is not
reported at the import, only where the name is used. The functions are listed in
[Standard library](standard-library.md).
