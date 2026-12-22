# Standard Library

[Index](README.md) · Previous: [Language guide](language-guide.md) · Next: [Tags and hosts](tags-and-hosts.md)

| Module | Contents |
| :--- | :--- |
| [`std.mat`](#stdmat-math) | Math |
| [`std.fmt`](#stdfmt-formatting) | Format strings |
| [`std.str`](#stdstr-text) | Text length, slices, search, parsing |
| [`std.rng`](#stdrng-random-numbers) | Random numbers |
| [`std.nos`](#stdnos-noise) | Smooth noise |
| [`std.hsh`](#stdhsh-hashing) | String hash |
| [`std.dbg`](#stddbg-debugging) | Debug output, input, assertions |

Import one module, or all of them through `std`. The name on the left is free to
choose:

```o5s
con M = @("std.mat");
con Std = @("std");
M.abs(-2) + Std.Mat.abs(-3) // => 5
```

## `std.mat`: Math

| Function | Result |
| :--- | :--- |
| `sin(x)` `cos(x)` `tan(x)` | Trigonometry, in radians |
| `asin(x)` `acos(x)` `atan(x)` `atan2(y, x)` | Inverse trigonometry |
| `sqrt(x)` `pow(a, b)` | Square root, power |
| `exp(x)` `log(x)` | Exponential, natural logarithm |
| `abs(x)` | Absolute value |
| `floor(x)` `ceil(x)` `round(x)` | Down, up, nearest. Halves round away from zero |
| `min(a, b)` `max(a, b)` | Smaller, larger |
| `clamp(v, lo, hi)` | `v` limited to `lo`..`hi` |
| `lerp(a, b, t)` | `a + (b - a) * t`. `t` is not limited to 0..1 |

Constants: `pi`, `tau` (2π), `e`.

```o5s
con M = @("std.mat");
M.pow(2, 10) // => 1024
M.round(-2.5) // => -3
M.clamp(12, 0, 10) // => 10
M.lerp(10, 20, 0.25) // => 12.5
M.sin(M.pi / 2) // => 1
M.sqrt(-1) // => NaN
M.sin(1, 2) // compile error: ArgumentCountMismatch
```

## `std.fmt`: Formatting

`Fmt.f(format, ...)` fills placeholders in order.

| Placeholder | Inserts |
| :--- | :--- |
| `{}` | The next value |
| `{d}` | The next number without its fraction |

Write them as `{{}}` and `{{d}}` in source code. A single brace starts
[string interpolation](language-guide.md#strings), which runs first and turns
`{{}}` into `{}`.

```o5s
con Fmt = @("std.fmt");
Fmt.f("pos={{}} hp={{d}}", 1.5, 99.9) // => "pos=1.5 hp=99"
Fmt.f("{{}}/{{}}", "3", 10) // => "3/10"
```

Up to 7 values can follow the format. A missing value inserts nothing, extra
values are ignored, and `{d}` with a string inserts nothing. Other text in
braces, such as `{0.00}`, is kept as is.

Use interpolation for ordinary text. `Fmt.f` is useful when the format itself is
a value:

```o5s
con Fmt = @("std.fmt");
fun show(v: num, format: str): str => Fmt.f(format, v);
show(180.7, "BPM {{d}}") + " " + show(5, "x{{}}") // => "BPM 180 x5"
```

## `std.str`: Text

Positions and lengths are **bytes**. ASCII characters take 1 byte, others 2 to 4.

| Function | Result |
| :--- | :--- |
| `len(s)` | Length |
| `sub(s, a, b)` | Text from `a` up to, not including, `b` |
| `find(s, part)` | First position of `part`, or `-1` |
| `num(s)` | The number in `s`, or `NaN` |

```o5s
con Str = @("std.str");
Str.len("hello") // => 5
Str.len("한글") // => 6
Str.sub("hello", 1, 4) // => "ell"
Str.find("hello", "l") // => 2
Str.num("12.5") + 1 // => 13.5
Str.num("abc") // => NaN
Str.sub("hi", 0, 5) // runtime error: OutOfBounds
Str.len(5) // runtime error: InvalidType
```

`sub` can cut a multi-byte character in half. Limit it to ASCII text, or cut at
a position returned by `find`.

## `std.rng`: Random Numbers

| Function | Result |
| :--- | :--- |
| `next()` | 0 or more, less than 1 |
| `range(lo, hi)` | `lo` or more, less than `hi` |
| `seed(n)` | Restarts the sequence. `0` selects the default seed |

The sequence is the same for the same seed. A run does not reset it.

```o5s
con Mat = @("std.mat");
con Rng = @("std.rng");
Rng.seed(7);
let first = Rng.next();
Rng.seed(7);
let again = Rng.next();
let die = Mat.floor(Rng.range(1, 7));
first == again && die >= 1 && die <= 6 // => 1
```

The generator is shared by all programs on the same thread. Seed it in the
script when a result must be repeatable.

## `std.nos`: Noise

Smooth pseudo-random curves between -1 and 1 for wobble, drift and shake. The
same input always gives the same output.

| Function | Result |
| :--- | :--- |
| `per(x)` | One-dimensional noise |
| `per2(x, y)` | Two-dimensional noise |

```o5s
con Mat = @("std.mat");
con Nos = @("std.nos");
let near = Mat.abs(Nos.per(2.5) - Nos.per(2.501));
Nos.per(1.5) == Nos.per(1.5) && near < 0.01 // => 1
```

The pattern repeats every 1024 units.

## `std.hsh`: Hashing

`fnv(s)` turns a string into a whole number from 0 to 4294967295 (32-bit
FNV-1a). Use it to derive a stable value from a name:

```o5s
con Hsh = @("std.hsh");
Hsh.fnv("hello") // => 1335831723
Hsh.fnv("Song A") % 360 != Hsh.fnv("Song B") % 360 // => 1
```

## `std.dbg`: Debugging

| Function | Effect |
| :--- | :--- |
| `out(v)` | Adds `v` and a newline to the debug buffer. Returns `0` |
| `asr(cond)` `asr(cond, msg)` | Fails the run with `AssertionFailed` when `cond` is false |
| `in()` | Returns the line the host supplied, once |

```o5s
con Dbg = @("std.dbg");
fun half(n: num): num {
    Dbg.asr(n % 2 == 0, "n must be even");
    ret n / 2;
}
half(8) // => 4
half(7) // runtime error: AssertionFailed
```

- The script performs no I/O. The host reads the buffer after a run.
- The buffer holds 256 bytes. When the host does not read it, output accumulates
  until `out` fails with `StringTooLong`. Remove debug calls from finished
  scripts.
- `in()` fails with `InputEmpty` when no line was supplied. The CLI then reads
  one from standard input and restarts the run.
