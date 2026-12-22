# Examples

[Index](README.md) · Previous: [Tags and hosts](tags-and-hosts.md) · Next: [Limits and errors](limits-and-errors.md)

Every program on this page is complete. Save it as `name.o5s` and run it with
`o5s name.o5s`. The CLI passes `0` for every `#Tag`, so the results shown for
programs with host tags need a host. The
[notation](README.md#notation-in-code-blocks) is explained in the index.

**Math and loops:** [Fibonacci](#fibonacci) · [Mandelbrot](#mandelbrot) ·
[Numeric integration](#numeric-integration)
**Arrays and structs:** [Array statistics](#array-statistics) ·
[Vectors](#vectors-with-chained-methods) · [Insertion sort](#insertion-sort)
**State:** [Rolling average](#rolling-average) · [Smoothing](#smoothing) ·
[Running deviation](#running-deviation-with-a-struct)
**HUD text:** [Status line](#status-line) ·
[Fixed decimals](#fixed-decimals-and-clock-text) · [Progress bar](#progress-bar) ·
[Combo tracker](#combo-tracker) · [Stable color](#stable-color-and-wobble)

## Fibonacci

Iterative. The time grows with `n`:

```o5s
fun fib(n: num): num {
    let a = 0;
    let b = 1;
    lop n {
        let next = a + b;
        a = b;
        b = next;
    }
    ret a;
}

fib(50) // => 12586269025
```

Recursive. The number of calls grows exponentially: `fib(20)` makes 21,891 calls,
and `fib(23)` exceeds the 1,000,000 instruction limit:

```o5s
fun fib(n: num): num {
    if n < 2 { ret n; }
    ret fib(n - 1) + fib(n - 2);
}

fib(20) // => 6765
fib(23) // runtime error: StepLimitExceeded
```

## Mandelbrot

`escape` counts the iterations until a point leaves the circle of radius 2. The
main program draws a small picture. 9 rows of 27 characters plus newlines stay
under the 256-byte string limit:

```o5s
con Width = 27;
con Height = 9;
con MaxIter = 40;

fun escape(cx: num, cy: num): num {
    let zx = 0;
    let zy = 0;
    lop |i| MaxIter {
        let xx = zx * zx;
        let yy = zy * zy;
        if xx + yy > 4 { ret i; }
        zy = 2 * zx * zy + cy;
        zx = xx - yy + cx;
    }
    ret MaxIter;
}

let picture = "";
lop |row| Height {
    lop |col| Width {
        let n = escape(col / (Width - 1) * 3 - 2.1, row / (Height - 1) * 2.4 - 1.2);
        picture = picture + (jmp n {
            0..3 => " ",
            3..6 => ".",
            6..40 => "+",
            _ => "#"
        });
    }
    picture = picture + "\n";
}
picture
```

```text
         ...........
     ...........+++.....
   .........++######+++...
  .....+#+++##########+....
 ####################++....
  .....+#+++##########+....
   .........++######+++...
     ...........+++.....
         ...........
```

## Numeric Integration

Simpson's rule for the area under `sin` from 0 to π, which is exactly 2:

```o5s
con Mat = @("std.mat");

fun f(x: num): num => Mat.sin(x);

fun integrate(from: num, to: num, steps: num): num {
    let h = (to - from) / steps;
    let sum = f(from) + f(to);
    lop |i| 1..steps {
        sum += f(from + i * h) * (i % 2 ? 4 : 2);
    }
    ret sum * h / 3;
}

let area = integrate(0, Mat.pi, 100);
Mat.round(area * 1000000) / 1000000 // => 2
```

`steps` must be even.

## Array Statistics

```o5s
con Mat = @("std.mat");

let hits = [12, -4, 7, 0, -9, 3];

let sum = 0;
let low = hits[0];
let high = hits[0];
lop |v| hits {
    sum += v;
    low = Mat.min(low, v);
    high = Mat.max(high, v);
}

"avg {sum / hits.len}, low {low}, high {high}" // => "avg 1.5, low -9, high 12"
```

## Vectors with Chained Methods

Methods that return `: slf` can be chained. `add` takes another struct by
reference:

```o5s
con Mat = @("std.mat");

stu Vec {
    x: num,
    y: num,

    add(o: Vec): slf {
        slf.x += o.x;
        slf.y += o.y;
    },

    scale(k: num): slf {
        slf.x *= k;
        slf.y *= k;
    },

    length(): num {
        ret Mat.sqrt(slf.x * slf.x + slf.y * slf.y);
    }
}

stu Body { pos: Vec, vel: Vec }

let ball = Body { pos: Vec { 0, 0 }, vel: Vec { 3, 4 } };

lop 10 {
    let step = |ball.vel|;
    step.scale(0.5);
    ball.pos.add(step);
}

"{ball.pos.x}, {ball.pos.y}, distance {ball.pos.length()}" // => "15, 20, distance 25"
```

`|ball.vel|` copies the velocity, so `scale` does not change the original.

## Insertion Sort

Arrays cannot be passed to functions, so the loop works on the array in place:

```o5s
let a = [5, 2, 9, 1, 7];

lop |i| 1..a.len {
    let v = a[i];
    let j = i;
    lop tru {
        if j == 0 { out; }
        if a[j - 1] <= v { out; }
        a[j] = a[j - 1];
        j -= 1;
    }
    a[j] = v;
}

let text = "";
lop |v, i| a {
    text = text + (i > 0 ? ", " : "") + v;
}
text // => "1, 2, 5, 7, 9"
```

## Rolling Average

A ring buffer keeps the last values. `sta` arrays start at zero and keep their
content between frames. `filled` keeps the average correct until the buffer is
full:

```o5s
sta buf: [4]num;
sta at = 0;
sta filled = 0;

tag AvgFps => {
    buf[at] = #Fps;
    at = (at + 1) % buf.len;
    if filled < buf.len { filled += 1; }

    let sum = 0;
    lop |v| buf { sum += v; }
    sum / filled
}
```

```text
#Fps = 60 -> AvgFps = 60
#Fps = 30 -> AvgFps = 45
#Fps = 60 -> AvgFps = 50
#Fps = 90 -> AvgFps = 60
#Fps = 20 -> AvgFps = 50
```

Change `[4]` to average more frames, up to 128 `sta` slots per program. Adding up
60 values takes about 40 ns once the program is compiled.

## Smoothing

Moves toward the target by a share of the remaining distance. Snapping at the end
keeps the display from creeping:

```o5s
con Mat = @("std.mat");
sta shown = 0;

tag SmoothScore => {
    shown = Mat.lerp(shown, #Score, 0.5);
    if Mat.abs(#Score - shown) < 1 { shown = #Score; }
    Mat.round(shown)
}
```

```text
#Score = 1000 -> SmoothScore = 500
#Score = 1000 -> SmoothScore = 750
#Score = 1000 -> SmoothScore = 875
```

The speed depends on the frame rate. With the frame time available as `#Dt` in
seconds, use `1 - Mat.exp(-8 * #Dt)` in place of `0.5`.

## Running Deviation with a Struct

Mean and standard deviation of all hit errors without storing them (Welford's
method). Methods receive a copy of a `sta` struct, so the tag works on a local
copy and writes it back:

```o5s
con Mat = @("std.mat");

stu Stats {
    count: num,
    mean: num,
    m2: num,

    push(v: num) {
        slf.count += 1;
        let d = v - slf.mean;
        slf.mean += d / slf.count;
        slf.m2 += d * (v - slf.mean);
    },

    deviation(): num {
        ret slf.count > 0 ? Mat.sqrt(slf.m2 / slf.count) : 0;
    }
}

sta stats: Stats;

tag HitDeviation => {
    let s = |stats|;
    s.push(#HitError);
    stats = |s|;
    s.deviation()
}

tag HitMean => stats.mean;
```

```text
#HitError = 2 -> HitDeviation = 0, HitMean = 2
#HitError = 6 -> HitDeviation = 2, HitMean = 4
#HitError = 4 -> HitMean = 4
```

`HitDeviation` adds a sample every time it runs. `HitMean` only reads. In the last
line, `HitDeviation` did not run.

## Status Line

Text, numbers and conditions in one tag:

```o5s
con Mat = @("std.mat");

fun grade(acc: num): str {
    ret jmp acc {
        100 => "PP",
        95..100 => "S",
        90..95 => "A",
        80..90 => "B",
        _ => "C"
    };
}

tag Status => {
    let acc = Mat.round(#Accuracy * 100) / 100;
    let combo = #Combo > 0 ? " x{#Combo}" : "";
    "{#Title} | {#Bpm} BPM | {acc}% [{grade(acc)}]{combo}"
}

tag GradeColor => jmp grade(#Accuracy) {
    "PP" | "S" => "FFD700",
    "A" => "7CFC00",
    _ => "FFFFFF"
};
```

```text
#Title = "Song", #Bpm = 180, #Accuracy = 97.5312, #Combo = 42 -> Status = "Song | 180 BPM | 97.53% [S] x42", GradeColor = "FFD700"
#Title = "Song", #Bpm = 180, #Accuracy = 71, #Combo = 0 -> Status = "Song | 180 BPM | 71% [C]", GradeColor = "FFFFFF"
```

The host must declare `Title` as `str`. See
[Typed host tags](tags-and-hosts.md#typed-host-tags).

## Fixed Decimals and Clock Text

Interpolation drops trailing zeros. These functions keep a fixed width:

```o5s
con Mat = @("std.mat");

fun pad2(n: num): str => (n < 10 ? "0" : "") + n;

fun fixed2(v: num): str {
    let cents = Mat.round(Mat.abs(v) * 100);
    let sign = v < 0 && cents > 0 ? "-" : "";
    ret sign + Mat.floor(cents / 100) + "." + pad2(cents % 100);
}

fun clock(seconds: num): str {
    let s = Mat.max(0, Mat.floor(seconds));
    ret Mat.floor(s / 60) + ":" + pad2(s % 60);
}

tag Accuracy => "{fixed2(#Acc)}%";
tag Time => "{clock(#Pos)} / {clock(#Length)}";
```

```text
#Acc = 97.5, #Pos = 65.9, #Length = 183 -> Accuracy = "97.50%", Time = "1:05 / 3:03"
#Acc = 100, #Pos = 0, #Length = 59 -> Accuracy = "100.00%", Time = "0:00 / 0:59"
#Acc = -0.049 -> Accuracy = "-0.05%"
```

## Progress Bar

```o5s
con Mat = @("std.mat");

fun bar(ratio: num, width: num): str {
    let filled = Mat.round(Mat.clamp(ratio, 0, 1) * width);
    let text = "";
    lop |i| width {
        text = text + (i < filled ? "=" : "-");
    }
    ret text;
}

tag Progress => {
    if #Length <= 0 { ret "[no song]"; }
    let ratio = #Pos / #Length;
    "[{bar(ratio, 10)}] {Mat.floor(ratio * 100)}%"
}
```

```text
#Pos = 45, #Length = 180 -> Progress = "[===-------] 25%"
#Pos = 180, #Length = 180 -> Progress = "[==========] 100%"
#Pos = 0, #Length = 0 -> Progress = "[no song]"
```

## Combo Tracker

Compares with the previous frame to detect a break. An enumeration names the
states:

```o5s
enm Event { None, Up, Break }

sta last = 0;
sta best = 0;

fun detect(combo: num): num {
    let event = Event.None;
    if combo > last { event = Event.Up; }
    lf combo < last { event = Event.Break; }
    last = combo;
    if combo > best { best = combo; }
    ret event;
}

tag Combo => {
    let combo = #Combo;
    jmp detect(combo) {
        Event.Up => "x{combo}!",
        Event.Break => "BREAK (best {best})",
        _ => "x{combo}"
    }
}
```

```text
#Combo = 1 -> Combo = "x1!"
#Combo = 2 -> Combo = "x2!"
#Combo = 2 -> Combo = "x2"
#Combo = 0 -> Combo = "BREAK (best 2)"
#Combo = 0 -> Combo = "x0"
```

## Stable Color and Wobble

A hash gives every title its own hue. Noise moves a label smoothly:

```o5s
con Mat = @("std.mat");
con Hsh = @("std.hsh");
con Nos = @("std.nos");

tag TitleHue => Hsh.fnv(#Title) % 360;
tag OffsetX => Mat.round(Nos.per(#Time * 2) * 10 * 100) / 100;
```

```text
#Title = "Song A", #Time = 0.25 -> TitleHue = 223, OffsetX = -5.19
#Title = "Song B", #Time = 0.3 -> TitleHue = 42, OffsetX = -3.77
```
