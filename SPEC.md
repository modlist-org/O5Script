# O5Script specification

Version 0.6. The [language guide](docs/language-guide.md) explains the same with
examples; this is the short reference.

1. [Source text](#1-source-text)
2. [Types](#2-types)
3. [Declarations](#3-declarations)
4. [Statements](#4-statements)
5. [Expressions](#5-expressions)
6. [Text and formats](#6-text-and-formats)
7. [Generic code](#7-generic-code)
8. [Functions as values](#8-functions-as-values)
9. [Memory](#9-memory)
10. [Failures](#10-failures)
11. [Tasks](#11-tasks)
12. [Running a program](#12-running-a-program)
13. [Grammar](#13-grammar)

## 1. Source text

- UTF-8. White space only separates. `// ...` and `/* ... */` are comments.
- Names consist of letters, digits and `_` and do not start with a digit. Names of
  structs, enums and interfaces start with `A` to `Z`.
- `$name` is one word. Behind `out` and `skp` and in front of `: lop` it is the
  [label](#4-statements) of a loop, everywhere else a member of `slf`: `$x` is what others
  write as `value.x`, and `$0` the first part of a tuple.
- Keywords: `asm asr asy con el enm ext fin fls fn if itf jmp let lf lop mem nul out panic pub ret skp sta stu tru try tst wat`.
  After a dot every word is a name. `slf` and `_` are names with a meaning of
  their own. `by` means something only in the head of a loop, and `op` only where a
  declaration or a method can begin.

| Literal | |
| :--- | :--- |
| `42` `1_000` `0xFF` `0o17` `0b101` | `i32`, or the number type that is wanted there |
| `1.5` `1e9` | `f64`, or `f32` where that is wanted. There is a digit on both sides of the dot |
| `10u8` `0xFFu32` `1_u64` `5siz` `1.5f32` `1f32` | The type at the end: `u8` to `u64`, `i8` to `i64`, `siz`, `f32`, `f64` |
| `'a'` `'\n'` `'한'` | `i32`, or what is wanted there: the number of the character |
| `"text"` `"{x} and {y:.2}"` | `str`, see [6](#6-text-and-formats) |
| `` `C:\new {x}` `` | `str`, exactly as it is written, also over several lines |
| `tru` `fls` | `bool` |
| `nul` | A missing value |
| `[1, 2]` `[..a, 3]` | List; `..a` stands for all elements of the list `a`, and for the bytes of a text in a `[]u8` |
| `[a..b]` `[a..=b by k]` | List of what `lop \|i\| a..b` counts |
| `[2]i64{ 1, 2 }` | Array |
| `{ "a": 1 }` | Map |
| `(1, "a")` | Tuple |

## 2. Types

| Type | Values | Empty value |
| :--- | :--- | :--- |
| `i8` `i16` `i32` `i64` | Integers with a sign and that many bits | `0` |
| `u8` `u16` `u32` `u64` | Integers from 0 with that many bits | `0` |
| `siz` | Integers with a sign, for lengths and indexes: 64 bits, or 32 on small chips and in WebAssembly | `0` |
| `f64` `f32` | 64-bit and 32-bit floating point (IEEE 754) | `0` |
| `bool` | `tru`, `fls` | `fls` |
| `str` | Immutable bytes, meant as UTF-8 | `""` |
| `[]T` | List | A new empty list |
| `[n]T` | Array; `n` is a constant of at least 1 | `n` empty values |
| `{K: V}` | Map; `K` is `str`, an integer, `bool` or a plain enum | A new empty map |
| `?T` | `T` or `nul`. There is no optional of an optional | `nul` |
| `!T`, `!()` | A `T`, or a text that says why there is none; `!()` has no value either way. An enum with the variants `Ok(v: T)`, or `Ok`, and `Bad(why: str)` | None |
| `(A, B)` | Tuple: a struct without a name, whose fields are `.0`, `.1` ... | The empty values of its parts |
| `Name`, `Mod.Name`, `Name[T]` | Struct, enum or interface | Struct: every field's default. Plain enum: the first variant. Enum with fields and interface: none |
| `fn(A, B): R` | Function | None |
| `!` | No value: the result of what never returns. Nothing may touch it from behind that could be a type | |
| `slf` | In methods, the type they belong to | |

**Numbers.** A literal has no type of its own: it takes the one that is wanted, or that of
the other side of an operator, and is an error when that has no room for it. With neither it
is an `i32`, or an `f64` if it has a fraction. What is worked out from literals alone is one
as well.

- Two operands of one type give that type: `u8 + u8` is a `u8`. Two integers of different
  types give the smallest type of at least 32 bits that has room for both: `u8` and `i16` an
  `i32`, `u32` and `i32` or `siz` an `i64`, `i32` and `siz` a `siz`. A `u64` with a type that
  has a sign is an error; `u64(x)` or `u64.wrap(x)` converts.
- `f32` with an `f32`, an integer or a literal is an `f32`, anything with an `f64` an `f64`.
- By itself a number becomes one of a type that has room for all of its values: `u8` an
  `i16`, `i32` a `siz`, `siz` an `i64`; and every integer an `f64` or `f32`, an `f32` an `f64`.
  This is the same for every target. All else is written down: `i32(e)`.
- `x += e` and the like give the type of `x`. What does not fit is an [overflow](#10-failures).
- Elements of `[]u8`, `[n]i16` and so on are for bulk data: storing a larger integer keeps
  its lowest bits, also a literal. It is a warning unless the expression shows that the
  value fits, as `x & 255` does; of a variable only the type counts. `u8.wrap(x)` keeps the
  bits and `u8(x)` checks them, both without a warning.
- An overflow of `+ - * /` or `-e` between constants is a warning. When the program gets there it
  is one like any other.
- A type parameter `T` stands for the type of what is given for it. For several numbers it is
  the one that all of them become by themselves, or else what `+` of them would have.

`T.min` and `T.max` are the ends of a number type, for `f32` and `f64` the lowest and
the highest finite number, and `T.bits` is how many bits it has. `T.fit(n)` is a `?T`: `nul`
for a whole number that does not fit.

**Any number.** `int` stands for every type of integer, `flo` for `f32` and `f64`, and `num`
for both. They are no types of values. They stand for the type of a parameter, `fn f(x: num)`,
where the function is compiled for the type of what is passed, and an integer that is passed
for a `flo` becomes an `f64`; and for what a method belongs to, `fn int.twice() => slf * 2;`.
Of several methods the one of the exact type goes first, `fn u8.hex(): str`, then that of `int`
or `flo`, then that of `num`. Where a method says `slf` as a type, that is the exact type.

**Values and references.** Numbers, `bool`, `str`, plain enums and functions
behave as values. Lists, arrays, maps, structs, tuples and enums with fields are
references: assigning and passing them does not copy. `|e|` is a copy of all that
can be reached from `e`; what occurs twice, or in a circle, does so in the copy. A number,
a `bool` or a `str` has nothing to copy, so that is an error, but not in generic code.

**Conversions** that happen by themselves: numbers to a larger type, as above; `T` to `?T` and `!T`;
`nul` to `?T`; `!"why"` to any `!T`; any type to an interface whose methods it has; `!`
to anything; `[]` and `{}` to any list and map; a function to a `fn`
type that it fits. Everything else is an error.

**Inference.** `let x = e;` has the type of `e`, whatever is assigned to it later. Only one
that starts as `[]` or `{}` gets the type of what is first put in.

## 3. Declarations

At the top of a file, in any order:

| | |
| :--- | :--- |
| `fn name(a: T, b, c: T = e): R { ... }` | Function. `=> e;` is short for `{ ret e; }` |
| `fn Type.name(...)` | Method of an enum, an interface, a struct of another file, of `str`, `bool`, a type of number, all of `int`, `flo` or `num`, or of every `list`, `map`, `opt`, `stu` or `enm`. Those of a struct of this file stand inside of it |
| `op Type.+(o: T): R { ... }` | What an [operator](#operators) does with such a type |
| `stu Name { x: T, y: T = e, fn m() { ... } op +(o: T): R => e, }` | Struct: fields, methods and operators. `=> e` ends with a comma there, like a field |
| `stu Name[T] { ... }` `enm Name[T] { ... }` `fn name[T](...)` | The same with names for types, see [7](#7-generic-code) |
| `enm Name { A, B = 5, C }` | Plain enum. A value is one more than the one before; the first is 0 |
| `enm Name { A = "+" }` | The variant is shown as this text |
| `enm Name { A, B(x: T) }` | Enum with fields |
| `itf Name { fn m(x: T): R, op show(): str, fn n() { ... } }` | Interface: any type with the methods and operators that have no body here |
| `sta name: T = e;` | Global variable |
| `asy sta name: T = e;` | Global that every task has for itself, see [11](#11-tasks) |
| `con name = e;` | Constant, module, or another name for a type or function |
| `ext name: T;` | Value from the host |
| `ext fn name(a: T): R;` | Function from C or the host |
| `ext "lib" fn name(a: T): R;` | Function of a C library, passed as C does |
| `asm fn name(a: T): R => "...";` | Function in assembly |
| `ext "file.c";` | C code of this module |
| `tst "name" { ... }` | Test |

- `pub` before a declaration makes it visible to other files. Methods always are.
- `@("path")` is a module, `@str("path")` the contents of a file, and `@gz("path")`
  the same as gzip data. Paths are relative to the file. A `con` has to name a module
  before it is used.
- `@type(x)` is the name of a type, or of that of a value, which is not worked out.
- `@os`, `@cpu` and `@chip` are texts that say what the program is made for, and `@bare`
  is a `bool`: whether it does without a C library. Of an `if`, `jmp`, `? :`, `&&` or `||`
  whose condition has one of these five, only the part that is taken is looked at.
- Globals are set before the main program starts, each after those it needs. A
  value that depends on itself is an error.
- Parameters are variables of the function; with `con` in front they cannot
  change. A result type that is left out is inferred, except for functions that
  need it for a call to themselves. `_` is a parameter without a name, and there can be
  several. Every way through a function ends with a value of
  that type; only one that gives `!()` may also reach its end, or use `ret;`.
- A parameter with `= e` may be left out in a call, and so may those behind it,
  which need a value too. `e` is evaluated anew in every such call, in the module
  of the function; it does not see the other parameters.
- A method that mentions `slf` or a `$name` is called as `value.name(...)`, any other as
  `Type.name(...)` or on a value. `slf` itself cannot be assigned to.
- A value becomes one of an interface by itself where that is wanted. The methods are
  looked up there, as for a call: they take as many parameters, of types that those of
  the interface fit, and give what fits its result. The value stays the same object. A
  method with a body belongs to the interface itself.
- Methods of the module in use come before those of the standard library.

<a id="operators"></a>**Operators.** What the language itself uses starts with `op` instead of
`fn`:

| | Used by |
| :--- | :--- |
| `op +(o)` `op -(o)` `op *(o)` `op /(o)` `op %(o)` | `a + b`, `a - b`, `a * b`, `a / b`, `a % b`; also when only `b` has it and `a` is a number |
| `op -()` | `-a`. A type can have both kinds of `op -` |
| `op ==(o): bool` | `a == b` and `a != b`. `op ==` with nothing behind it compares all fields |
| `op cmp(o): i32` | `<` `<=` `>` `>=`, sorting, `min` and `max`: less than 0, 0 or more than 0, of any type of integer. Tuples and plain enums can do that without it |
| `op show(): str` | Text: `"{a}"` |
| `op [](i)` | `a[i]`, and with more parameters `a[i, j]` |
| `op []=(i, x)` | `a[i] = x`. `a[i] += x` calls both; `a` and `i` are evaluated once |
| `op next(): ?T` | `lop \|x\| a { }` |
| `op wait(): T` | `wat a` |

- Those with a name can be called by it too: `a.show()`. The others only happen through their
  sign. `fn add` or `fn show` is a method like any other.
- Outside of the type it is `op Color.+(o: Color): Color => e;` and `op Shape.==;`. What signs do with
  the types of the language cannot be changed.
- An operator always has a value it belongs to, whether it mentions `slf` or not.

**Attributes.** Two words stand in front of a declaration, a method, a field, a variant,
a parameter or a statement, also a block. They hold for all that is written inside of it,
but not for the functions that it calls. Both can be there, and neither hides an error:

| | |
| :--- | :--- |
| `@shh` | No [warnings](docs/limits-and-errors.md#warnings). `@shh;` at the top of a file is about all of it |
| `@wrp` | What `+ - *`, `-e` and `x += e` give for integers wraps around in the type, in every [build](#10-failures), and there is no warning about it |

The other statements in the main file form the main program. Imported files have
none.

## 4. Statements

| | |
| :--- | :--- |
| `let x: T = e;` `let x: T;` `let x = e;` | Variable of this block |
| `con x = e;` | The same, but it never changes |
| `let (a, _) = e;` | A variable for each part of a tuple or struct; `_` is none, any number of times. Parts can be `(b, c)` themselves |
| `sta x = e;` | Global that only this block can name |
| `p = e;` `p += e;` ... | Assignment to a variable, `v.f`, `l[i]` or `m[k]`. The place is evaluated once |
| `(a, b) = (e, e);` `(a, b) = e;` | Several assignments, after all of the right side has been evaluated |
| `asr e;` `asr e, why;` | Fails unless `e` is true |
| `fin e;` `fin { ... }` | Runs when the block around it is left |
| `lop ... { }` | Loop |
| `e;` | Evaluates `e` |

`{ }`, `if`, `jmp` and `mem` need no `;` as statements. A name may be declared
again; the later one hides the earlier one from there on.

**`fin`.** Those of a block run at its end, the last one first, whichever way it is
left: at its last statement, by `ret`, `out` or `skp`. The value of a `ret` or of
the block is worked out before. A `fin` cannot leave itself with `ret`, nor a loop
outside of it. After a failure it does not run.

**Loops.** The parts of the head are evaluated once, before the first round,
except for a condition and an optional, which are evaluated before every round.

| | |
| :--- | :--- |
| `lop { }` | Endless |
| `lop c { }` | `bool`: while it is true |
| `lop n { }`, `lop \|i\| n { }` | An integer: `n` rounds, `i` from 0 and of the same type |
| `lop \|i\| a..b { }`, `a..=b` | Up to `b`, without or with it. `i` has the type of `a + b` |
| `lop \|i\| a..b by k { }` | In steps of `k`, which may be negative |
| `lop \|x, i\| e { }` | Elements of a list or array, bytes of a text, and the index |
| `lop \|k, v\| m { }` | Entries of a map, in the order in which the keys were added |
| `lop \|x\| o { }` | `?T`: while it has a value, which is `x` |
| `lop \|x\| s { }` | What `s.next()` gives, until that is `nul` |
| `lop \|name, x\| s { }` | The fields of a struct: a round of its own for each, in which `x` has the type of the field and stands for it |

Instead of a name there can be `(a, b)` for the parts, as in `let`; this also goes
for `if |x|` and for parameters. Loop variables cannot be assigned to. A list may grow during a loop over it: the
length is looked at before each round. `$name: lop ...` gives a loop a label for
`out $name` and `skp $name`.

## 5. Expressions

From the loosest to the tightest:

| Operators | |
| :--- | :--- |
| `c ? a : b` | |
| `\|\|` | |
| `&&` | |
| `==` `!=` `===` `!==` `<` `<=` `>` `>=` | Do not chain |
| `??` | From right to left |
| `\|` | |
| `^` | |
| `&` | |
| `<<` `>>` | |
| `+` `-` | |
| `*` `/` `%` | |
| `-e` `!e` `~e` `\|e\|` `asy e` `wat e` `try e` | |
| `e.name` `e?.name` `e(...)` `e[i]` `e[a..b]` `e!` | |

Operands are evaluated from left to right. `&&`, `||`, `??` and `? :` evaluate only
what they need.

- **`+ - *`** give the type that [2](#2-types) says. When an integer has no room there, that is
  an [overflow](#10-failures). `+` also joins two texts.
- **`/`** of two integers rounds towards zero and gives the same type as `+`.
  What the result is for changes nothing: `let x: f64 = 7 / 2` is `3`. **`%`** has the
  sign of its left side. For integers, `/` and `%` by zero fail.
- **`& | ^ ~ << >>`** work on integers. `& | ^` have a type by the
  same rule, `~ << >>` that of their left side. `>>` keeps the sign. Shifting by as many
  bits as the type has, or by less than 0, moves every bit out; with a constant that is an
  error. A `siz` counts as 32 bits there.
- **`==`** compares what is in both sides: numbers, texts, `bool`s, plain enums, tuples, and
  structs and enums with fields that have an [`op ==`](#operators). Without one, such an enum can
  be compared with a variant that has no fields, and a struct not at all. `?T` compares with
  `nul`, with a `T` and with another one. Lists, arrays, maps and enums with fields have
  `a.same(b)` for it, which uses the `op ==` of what is in them. Two values of an interface need an
  `op ==(o: Name): bool` in it. Functions cannot be compared. NaN is not equal to anything.
- **`===`** and **`!==`** tell whether both sides are the same object: structs, lists, arrays, maps
  and enums with fields. It costs one comparison of two addresses. For what is a value, such as a
  number or a text, and for a value of an interface it is an error.
- **`< <= > >=`** compare numbers, texts byte by byte, plain enums by their
  numbers, and tuples of such parts: the first part that differs decides. Both
  sides have the same type, but for numbers.
- **`a ?? b`** is the value of `a`, or `b` if `a` is `nul` or a `!T` without a value.
  In **`a ?? |x| b`**, for a `!T`, `x` is the reason. As a statement neither has a
  value, and `b` can be of any type. Bars right behind `??` are never a copy; that one is
  `a ?? (|x|)`. **`e!`** is the value of `e` and fails for `nul`, and for a `!T` with its reason.
- **`e?.name`** goes into the value of a `?T`. Everything behind it up to the end of
  the postfix operators, as in `e?.a.b(c)[d]`, is only evaluated if there is a value,
  and gives a `?U`; else it is `nul`. Such a place can be assigned to, which does
  nothing, and evaluates nothing more, without a value. The `?` touches both sides.
- **`try e`** is the value of a `?T` or `!T`. Without one it leaves the function like
  `ret`, with `nul` or the same reason, so the function has to give a `?U` or `!U`.
- **`e[i]`** counts from 0 and fails outside of the length; on a map it fails for a
  key that is missing. **`e[a..b]`** is a new list or text; both ends may be left
  out.
- **`f(e, x: e)`**: arguments can have the name of their parameter, after those
  without one. This works for declared functions and methods, not for functions
  as values. They are evaluated in the order of the parameters.
- **`(e, e)`** makes a tuple, and `t.0` is its first part.
- **`Name { e, x: e }`** makes a struct: fields in order, by name, or the first
  ones in order and the others by name. In **`Name { ..e, x: e }`** the fields that are
  left out are those of another `Name`. In the head of `if`, `lop` and `jmp` it
  needs parentheses.
- **`[a..b]`**, **`[a..=b]`**, **`[a..b by k]`** make a new list of the numbers
  that `i` has in `lop |i| a..b`, or of others where such a list is wanted. An empty range gives an empty list.
- **`Enum.Variant`**, **`Enum.Variant(e)`**; `.Variant` where the type is known.
  `Enum(n)` is the plain variant with the number `n` and fails if there is none.
- **`i64(e)`**, **`u8(e)`** and those of the other integers take numbers, `bool` and
  plain enums, drop the fraction, and fail for what does not fit. **`u8.wrap(e)`** and
  its like take an integer and keep its lowest bits. **`f64(e)`** and **`f32(e)`** take
  a number. They are conversions to a type; there are no functions that nobody declares or
  imports. The text of a value is `"{e}"`, and that of a `[]u8` with UTF-8 in it `bytes.str()`.
- **`panic e`** fails with the text of `e` as the reason and has the type `!`.
- **`!"why"`**, also with values in it or between backticks, is a `!T` without a value, and the text
  is the reason. `!` takes only the text right behind it: `!"{a}{b}"`, not `!"a" + b`. In front of
  anything else it is "not", for a `bool`.

**Blocks** are expressions. The value of `{ ...; e }` is `e`, and without a last
expression there is none.

**`if c { a } lf d { b } el { e }`** has a value when all branches do. `if |x| e { }`
runs its block with the value of the `?T` or `!T` `e`, if there is one. For a `!T` the
last branch can be `el |why| { }`, which gets the reason.

**`jmp e { pattern => e, ... }`** takes the first arm that fits, and
**`pattern if c => e`** only fits if `c` is true:

| Pattern | |
| :--- | :--- |
| `5` `-1` `'a'` `"text"` `tru` `Name` `Mod.Name` | A constant. A name for one starts with a capital letter |
| `a..b` `a..=b` | A range, without or with its end |
| `x` | Everything; `x` is the value |
| `_` | Everything |
| `.Variant` `.Variant(p, q)` | A variant, and patterns for its fields; those left out can be anything |
| `(p, q)` | A tuple, or a struct by the order of its fields |
| `[p, q]` | A list with as many elements |
| `[p, .., q]` `[p, ..x, q]` | One with at least as many; `x` is a new list of those between |
| `nul` | An optional without a value. In the arms behind it, `x` is the value of one that has it: `jmp o { nul => 0, x => x }` |
| `p \| q` | Either. Both have the same names, with the same types |

A pattern for a `T` also fits a `?T` with such a value. The value is evaluated once,
and its parts are looked at from left to right. The names cannot be assigned to.

Together the arms have to cover every value, not counting those with a condition, and
each has to be reachable. Tuples, structs, lists, optionals, enums, `bool` and integers
can be covered without a `_`. When the arms give values, those have a common type.

**`if |pattern| e { }`** runs its block if `e` fits, for patterns that are more than
names: `if |.Circle(r)| shape { }`, `if |[first, ..]| list { }`.

**`ret e`**, **`ret`**, **`panic e`**, **`out`** and **`skp`** are expressions of the type `!`, so they
can follow `??` and `=>`.

**`mem { ... }`** is a block that gives its memory back, see [9](#9-memory).

## 6. Text and formats

`{e}` in a text inserts a value, `{e:format}` one in a format. `\{` is a brace, and so is a `}`
that closes no value: `"\{{x}}"` is `{5}` for 5. Between backticks nothing has a meaning.
Escapes: `\n \r \t \0 \\ \" \' \{ \xHH \u{H...}`. A text may contain line ends.

```text
format = [ "<" | ">" ] [ "0" ] [ width ] [ "." decimals ] [ "x" | "b" ]
```

`<` puts the value to the left of its width, `0` fills with zeros, `x` shows an
integer in hexadecimal and `b` in binary, a negative one as the bits of its type. The
width counts characters.

| Value | Shown as |
| :--- | :--- |
| Integers | `-5` |
| `f64`, `f32` | The shortest digits that give the same number of that type: `0.1`, `2`, `1e+100`, `NaN`, `-Infinity` |
| `bool`, `nul` | `tru`, `fls`, `nul` |
| List, array | `[1, 2]` |
| Map | `{a: 1, b: 2}` |
| Struct, tuple | `Name { x: 1, y: 2 }`, `(1, 2)` |
| Enum | `Name`, `Name(1)`, or the text of the variant |

An `op show(): str` replaces the form of a struct or enum. Functions cannot be
shown.

## 7. Generic code

A parameter without a type takes any type. The function is checked and compiled
once for each combination of argument types, as if they were written there. Without any
call a generic function is not checked.

`fn first[T](xs: []T): ?T` gives a type a name. What it stands for is found out
from the arguments and from the type that is wanted, or written down:
`first[f64]([])`. `stu Queue[T]` and `enm Res[T, E]` are a type for every
combination: `Queue[i64]`. In `Queue { [1, 2] }` and `Queue.of(list)` the types are
found out as well.

`T.name(...)` calls a method of the type itself. Every plain enum has `T.all()`,
the list of its variants. `T.from(text)` gives a `?T` for numbers, `bool`, `str`
and plain enums.

## 8. Functions as values

`fn(a, b: T) => e` and `fn(a) { ... }` are functions without a name. They can use
the variables around them, as copies made when the function is made. Those copies
cannot be assigned to. A `sta` is not copied.

Every function has a type of its own, so calls through generic parameters and
variables are direct calls. Where a `fn(A): R` is wanted, any function that takes
the same number of arguments fits if `A` converts to its parameters and its result
to `R`. Parameters without a type get theirs from there. A `fn` type without a
result takes functions with any result. A function with values of its own for some
parameters still takes all of them as a value.

## 9. Memory

Objects live until the program ends. `mem { ... }` frees, at its end, all objects
made while it ran, except for those that are still reachable from the value of the
block, from variables and globals, and from older objects. That holds for every
way out of it, also `ret`, `out` and `skp`. References to objects that stay remain
valid. `mem` never changes the result of a program.

## 10. Failures

A failure ends the program with a message and the place, and the exit code 1. A
host gets it as the result of the call. In a task it ends only the task, and is
told to whoever waits for that, see [11](#11-tasks). Nothing else catches it.

Failures are: division of an integer by zero, and of the least one by -1, an
index or slice out of range, a missing key, `!` on `nul`, `i64(e)` and `Enum(e)`
that do not fit, a failed `asr`, `panic`, `pop` from an empty list, calls that go
too deep, and no memory left.

Overflow is one as well, or not: that of `+ - *`, `-e` and `x += e` on integers depends on how
the program is built, and nothing else does.

| | A result that does not fit in its type |
| :--- | :--- |
| `o5s run`, also with `--native`, `o5s test`, `o5s repl`, `o5s build --debug`, a script in a host | Fails |
| `o5s build` | Keeps its lowest bits: `200u8 + 100u8` is `44` |
| Behind `@wrp`, see [3](#3-declarations) | Keeps its lowest bits, everywhere |

An index that comes from such a number is checked like any other. `lop |i| a..=b` fails in every
build when `b` is the largest number of an `i64`, `u64` or `siz`.

## 11. Tasks

`asy f(x)` and `asy { ... }` start a task and go on at once. The value is a
`Task[T]` of `std.tsk`, where `T` is what `f` gives, or `bool` if that is nothing.
`wat t` waits for the end and is that value; it works for a list of tasks as well,
and for everything with an `op wait`. Tasks run at the same time on all
processors, except for the main program they are not tied to a thread, and there
can be hundreds of thousands.

**What they share.** Nothing. A task starts with a copy of its arguments, of the
variables that its block uses, and of the globals that its code can get to; what
it gives, what is sent through a channel and what is in a `Tsk.cell` is copied
too. Within one copy, what was one object stays one. A global that nothing ever
changes is not copied. All memory of a task is free at its end.

So a change of a global in a task would be lost, and it is an error to write one
in code that a task can get to, also when it only changes something inside of the
global. The same goes for what a function takes along that is made outside of the
task, and for a list or map from outside that a block only fills. An `asy sta` can
be changed: each task starts with a copy of the value that its starter had. One
of the type `Rng.Gen` goes on with numbers of its own in each task.

**The end.** A task that has come to its end closes the channels that it has made
and waits for all the tasks that it has started. The program does the same.

**Failures.** A task that fails stops those that it has started. `wat` on it fails
with the same message, and `t.ok()` tells about it instead. When nobody has asked
by the end of the task that started it, that one fails as well. As a statement,
`asy f();` starts a task that nobody waits for: if it fails, that is written to
the error stream, and the program goes on and has the exit code 1 at its end.

`t.stop()` ends a task the next time it waits for something, and with it those it
has started. When all tasks wait for each other, the ones that could never go on
fail.

Tasks need a program of their own: scripts in a host and libraries (`--lib`)
cannot have them.

## 12. Running a program

The globals are set, then the main program runs. `o5s test` sets the globals and
runs the tests of a file one after the other instead of its main program.

A host calls the `pub fn`s and the main program, whose value is that of its last
expression. Globals keep their values between calls.

## 13. Grammar

`[ x ]` is optional, `{ x }` any number of times, `x % ","` a list with commas, and
one more comma is allowed at its end.

```text
file      = [ "@shh" ";" ] { [ "pub" ] decl | test | stmt }
attr      = "@shh" | "@wrp"
            any number of them in front of decl, test, method, field, variant, each of params, and stmt
decl      = "fn" [ name "." ] name [ types ] params [ ":" type ] body
          | "op" name "." opname params [ ":" type ] body | "op" name "." "==" ";"
          | "ext" [ string ] "fn" name params [ ":" type ] ";"
          | "asm" "fn" name params [ ":" type ] "=>" string ";"
          | "ext" string ";"
          | "ext" name ":" type ";"
          | "stu" Name [ types ] "{" { field "," | method } "}"
          | "enm" Name [ types ] "{" variant % "," "}"
          | "itf" Name "{" { method | wanted "," } "}"
          | [ "asy" ] "sta" name [ ":" type ] [ "=" expr ] ";"
          | "con" name [ ":" type ] "=" expr ";"
test      = "tst" string block
types     = "[" Name % "," "]"
params    = "(" ( [ "con" ] names [ ":" type ] [ "=" expr ] ) % "," ")"
names     = name | "(" names % "," ")"
body      = block | "=>" expr ";"
field     = name ":" type [ "=" expr ]
method    = ( "fn" name [ types ] | "op" opname ) params [ ":" type ] ( block [ "," ] | "=>" expr "," )
          | "op" "==" ","
wanted    = ( "fn" name | "op" opname ) params [ ":" type ]
opname    = "+" | "-" | "*" | "/" | "%" | "==" | "[" "]" | "[" "]" "=" | "cmp" | "show" | "next" | "wait"
            the last field, method or wanted of a type needs no ","
variant   = name [ params | "=" ( [ "-" ] integer | string ) ]

type      = "?" type | "!" [ type | "(" ")" ] | "slf" | [ name "." ] name [ "[" type % "," "]" ]
          | "[" [ expr ] "]" type | "{" type ":" type "}"
          | "fn" "(" type % "," ")" [ ":" type ] | "(" type "," type % "," ")"

block     = "{" { stmt } [ expr ] "}"
stmt      = ( "let" | "con" | "sta" ) name [ ":" type ] [ "=" expr ] ";"
          | ( "let" | "con" ) "(" names % "," ")" "=" expr ";"
          | expr [ assignop expr ] ";"
          | "asr" expr [ "," expr ] ";"
          | "fin" ( block | expr [ assignop expr ] ";" )
          | [ label ":" ] "lop" [ "|" names [ "," names ] "|" ] [ head ] block
          | if | jmp | "mem" block | block | ";"
head      = expr | range
range     = expr ( ".." | "..=" ) expr [ "by" expr ]
label     = "$" name
assignop  = "=" | "+=" | "-=" | "*=" | "/=" | "%=" | "&=" | "|=" | "^=" | "<<=" | ">>="

expr      = binary [ "?" expr ":" expr ]
binary    = unary { operator unary | "??" "|" names "|" unary }
unary     = "!" string | ( "-" | "!" | "~" | "asy" | "wat" | "try" ) unary | "|" expr "|" { postfix }
          | primary { postfix }
postfix   = ( "." | "?." ) ( name | integer ) | "(" ( [ name ":" ] expr ) % "," ")" | "!"
          | "{" [ ".." expr "," ] ( [ name ":" ] expr ) % "," "}" | "[" type % "," "]"
          | "[" expr % "," "]" | "[" [ expr ] ".." [ expr ] "]"
primary   = literal | name | "$" ( name | integer ) | "." name | "(" expr % "," ")" | block | if | jmp | "mem" block
          | "[" ( [ ".." ] expr ) % "," "]" | "[" range "]" | "[" expr "]" type "{" expr % "," "}"
          | "{" ( expr ":" expr ) % "," "}"
          | "fn" params [ ":" type ] ( block | "=>" expr )
          | "@" "(" string ")" | "@str" "(" string ")" | "@gz" "(" string ")" | "@type" "(" expr ")" | "@os" | "@cpu" | "@chip" | "@bare"
          | "ret" [ expr ] | "panic" expr | ( "out" | "skp" ) [ label ]
if        = "if" [ "|" ( names | pattern ) "|" ] expr block
            { "lf" [ "|" ( names | pattern ) "|" ] expr block } [ "el" [ "|" names "|" ] block ]
jmp       = "jmp" expr "{" { pattern [ "if" expr ] "=>" ( block [ "," ] | expr "," ) } "}"
pattern   = one { "|" one }
one       = "_" | name | "nul" | "." name [ "(" pattern % "," ")" ]
          | "(" pattern % "," ")" | "[" ( pattern | ".." [ name ] ) % "," "]"
          | expr [ ( ".." | "..=" ) expr ]
```
