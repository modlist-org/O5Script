# O5Script (`.o5s`)

Ultra-fast, zero-allocation, compiled scripting language designed for in-game HUDs, real-time math expressions, and state evaluation.

**Documentation:** [Overview](docs/overview.md) · [Language guide](docs/language-guide.md) · [Standard library](docs/standard-library.md) · [Tags and hosts](docs/tags-and-hosts.md) · [Examples](docs/examples.md) · [Limits and errors](docs/limits-and-errors.md) · [Specification](SPEC.md)

---

## Features

- **Zero-Heap Core**: Fixed-size stack-allocated arrays (`[3]num`, `[2][2]num`), flat contiguous structs (`stu`), and bounded strings (`max_str_len = 256`, 16-byte Fat Pointers). 0 byte GC/heap overhead on evaluation hot paths.
- **Zero-Cost Structures & Methods (`stu`)**:
  - Member methods with automatic `slf` (self) detection & stack relative offset passing (pass-by-reference).
  - Pure static helper methods compiled with 0 overhead when `slf` is unused.
  - Value vs Reference semantics: Default pass-by-reference (`a = b`) and explicit deep copy syntax (`a = |b|`, `fun f(a: |Point|)`).
  - Compile-time escape analysis (`LifetimeError`).
- **Control Flow & Pattern Matching**:
  - Loops: `lop 10`, `lop |i| 0..10` (half-open), `lop |i| 0..=10` (inclusive), `lop |v, idx| arr`.
  - Conditionals: `if`, `lf` (else if), `el` (else), ternary `? :`.
  - Pattern matching (`jmp`): Expression and statement matching with range (`0..=1`), single, OR (`2 | 3`), default (`_`), and dense jump table dispatch (`table_jmp`).
  - Low-level jumps: `go $label` and `$label`.
- **Functions & State**:
  - Block functions with mandatory `ret`, lambdas (`fun sq(x) => x * x;`), and recursion.
  - Function-level static variables (`sta`) retaining values across calls (C static semantics).
  - Immutable / constant parameters (`fun f(con msg: str)`).
- **Tag Direct Binding**:
  - Function delegate: `tag Name => Func;`
  - Block tags: `tag Name => { ... }` (implicit return of last expression)
  - Number and string host tags (`#CurBpm`, `#Title`), and a known result type per tag.
- **Zero Pollution**: No global built-in functions. Modules imported at compile time via `@("std")` and `@("std.mat")`.
- **Cross-Platform Dual Runtime**:
  - Native Zig execution engine (`libo5script.so` / `libo5script.dll`) + standalone CLI (`o5s`).
  - High-performance C# / .NET bindings (`O5ScriptEngine`).

---

## Performance

A program is interpreted at first. On x86-64 (Linux, Windows, macOS) it is
compiled to machine code on its third run, which takes about 6 µs for a small
script. Elsewhere, and for the few programs the JIT refuses, it stays
interpreted with the same results.

Time per run, Linux x86-64:

| Workload | Interpreter before | Now |
| :--- | ---: | ---: |
| `#Acc * 2 + #Combo / 10` | 35.2 ns | 7.6 ns |
| Loop, 10,000 iterations | 135.1 µs | 5.8 µs |
| Loop with branches and `%`, 10,000 iterations | 387.8 µs | 12.7 µs |
| `fib(20)`, 21,891 calls | 250.6 µs | 20.3 µs |
| 5,000 struct method calls | 93.5 µs | 2.8 µs |
| `"BPM {#Bpm} \| {#Acc}% \| x{#Combo}"` | 106.1 ns | 78.9 ns |
| C# `EvalTag`, number | 59.7 ns | 13.9 ns |
| C# `EvalTag`, unchanged text | 87.3 ns | 59.7 ns |

Reproduce with `(cd native && zig build bench)` and
`dotnet run -c Release --project tests/O5Script.Bench`.

---

## Quick Example

```o5s
con Mat = @("std.mat");
sta counter = 0;

// Struct with member methods (slf is automatically detected & passed by reference)
stu Counter {
    val: num,
    step: num,

    add() {
        slf.val += slf.step;
    },

    get(): num {
        ret slf.val;
    }
}

// Function with recursion and static state
fun factorial(n: num): num {
    if n <= 1 {
        ret 1;
    }
    ret n * factorial(n - 1);
}

// Pattern matching expression with inclusive ranges
fun classifyScore(score: num): str {
    ret jmp score {
        90..=100 => "A",
        80..90   => "B",
        70..80   => "C",
        _        => "F"
    };
}

// Instantiation and method mutation
let c = Counter { val: 10, step: 5 };
c.add();
let total = c.get(); // 15

// Direct tag delegate mapping
tag Fact5 => get_fact;

// Block tag with persistent state
tag Ticks => {
    counter += 1;
    counter
}

fun get_fact() => factorial(5);

// String interpolation
"Score: {classifyScore(95)}, Fact(5): {factorial(5)}, Total: {total}"
```

---

## CLI Usage

```bash
# Run a script file
o5s script.o5s

# Evaluate inline expression
o5s -e "let s = 0; lop |i| 0..=10 { s += i; } s"

# REPL mode
o5s
```

---

## Embedding in C#

```csharp
using var program = O5ScriptEngine.Compile("sta n = 0; n += #Step; n");
// program.HostTags is ["Step"]; pass values in that order.
double value = program.ExecuteNum([2.0]);
if (program.LastStatus != O5RunStatus.Ok) { /* value is NaN */ }
```

`Compile` throws `O5CompileException` with the error name and line.

To use string host tags, say what each one holds:

```csharp
using var program = O5ScriptEngine.Compile(
    "tag Label => \"{#Title} @ {#Bpm}\"; 0",
    name => name == "Title" ? O5StaticType.Str : O5StaticType.Num);
O5Value[] host = [new O5Value("Song"), new O5Value(180)];
O5Value label = program.EvalTag(0, host, out O5RunStatus status); // "Song @ 180"
// program.TagTypes[0] is Str; program.TagUsesHost(0, 1) is true.
```

The native library ships as `libo5script.so` / `libo5script.dll`. Keep that name
next to `O5Script.dll`: `o5script.dll` would be the same file on Windows.

## Build & Test

```bash
(cd native && zig build test)              # compiler, VM, JIT, fuzz tests
./native/build.sh                          # Linux/macOS host, copied into runtimes/
./native/build.sh x86_64-windows-gnu       # Windows, cross-compiled
dotnet test tests/O5Script.Tests           # needs the native library above
```

---

## License

[MIT License](LICENCE.md) © 2026 modlist
