# O5Script Documentation

O5Script (`.o5s`) is a small compiled language for values that change every
frame: HUD text, math expressions and per-frame state inside a host
application.

| Page | Contents |
| :--- | :--- |
| [Overview](overview.md) | What O5Script is, design goals, how a program runs, safety, performance |
| [Language guide](language-guide.md) | Variables, types, operators, control flow, functions, arrays, structs, strings |
| [Standard library](standard-library.md) | `std.mat`, `std.fmt`, `std.str`, `std.rng`, `std.nos`, `std.hsh`, `std.dbg` |
| [Tags and hosts](tags-and-hosts.md) | `#Tag` inputs, `tag` outputs, state between frames, C# embedding, the CLI |
| [Examples](examples.md) | Complete programs: Fibonacci, Mandelbrot, rolling average, structs, HUD tags |
| [Limits and errors](limits-and-errors.md) | Every limit, compile error and runtime error, and common mistakes |

The [language specification](../SPEC.md) is the short reference. These pages
explain the same language with runnable code.

## First Program

```o5s
con Mat = @("std.mat");
sta shown = 0;

// Moves a quarter of the way to the current BPM every frame.
tag SmoothBpm => {
    shown += (#Bpm - shown) * 0.25;
    Mat.round(shown)
}

tag Pace => #Bpm >= 200 ? "FAST" : "NORMAL";
```

```text
#Bpm = 200 -> SmoothBpm = 50, Pace = "FAST"
#Bpm = 200 -> SmoothBpm = 88, Pace = "FAST"
#Bpm = 100 -> SmoothBpm = 91, Pace = "NORMAL"
```

- `#Bpm` is a value the host passes in.
- `tag` declares a value the host can read.
- `sta` keeps its value between runs. `let` does not.
- `con` names a constant or an imported module.
- The last expression of a block is its value.

## Keywords

Keywords are at most three letters. There is no `else`, `for`, `while`,
`break` or `return`.

| Keyword | Meaning | Keyword | Meaning |
| :--- | :--- | :--- | :--- |
| `let` | Local variable | `out` | Leave a loop (break) |
| `sta` | Variable kept between runs | `skp` | Next loop iteration (continue) |
| `con` | Constant or module | `jmp` | Pattern match |
| `if` | If | `go` | Jump to a `$label` |
| `lf` | Else if | `fun` | Function |
| `el` | Else | `ret` | Return |
| `lop` | Loop | `tag` | Value exported to the host |
| `tru`, `fls` | `1`, `0` | `stu`, `enm` | Struct, enumeration |

## Notation in Code Blocks

| Comment or block | Meaning |
| :--- | :--- |
| `// => 5` | Value of the expression on that line. Strings are shown in quotes |
| `// => 1, then 2` | Values of consecutive runs of the same program |
| `// compile error: Name` | The line is rejected with that error |
| `// runtime error: Name` | The program compiles, and running the line fails with that error |
| `#Bpm = 180 -> Pace = "NORMAL"` | One run: host values on the left, tag results on the right. Lines run in order |

Host tag names such as `#Bpm` are examples. The host decides which names exist.
