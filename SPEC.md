# O5Script (.o5s) Language Specification

O5Script is an ultra-fast, zero-allocation, Turing-complete compiled scripting language designed exclusively for in-game math expressions, HUD overlays, and real-time state evaluation.

---

## 1. Types & Variables

### Types
- `num`: 64-bit IEEE 754 floating point number (`f64`). Standard number type.
- `str`: String type for text, labels, and formatting. Every double-quoted
  string is `str`, including `"{5}"`.
- Type annotations are optional (inferred by default) but can be explicitly annotated:
  ```o5s
  let a: num = 10;
  let s: str = "hello";
  ```

### Variables & State
- `let <ident>[: <type>] = <expr>;`: Local variable (valid only within current tick/scope).
- `sta <ident>[: <type>] = <expr>;`: Persistent state variable (retains its value across frames/ticks).
- `con <ident>[: <type>] = <expr>;`: Compile-time constant (constant folded).
  A `con` whose value is not constant (`con k = #A;`) is a read-only local.

**`sta` initializers** run once, before the first use after compile or
`resetState`. Constant ones are stored in the program; others (`sta s = #A;`)
are evaluated the first time the declaration is reached. `sta` supports `num`,
`str`, arrays and structs. State belongs to the program and survives runtime
errors.

**Scope**: functions and tags have their own frame. They see `sta` variables,
top-level constant `con`s, `enm`s, other functions, and their own locals. A
top-level `let` or non-constant `con` is `UndefinedVariable` there.

---

## 2. Control Flow & Loops

### Conditionals
- `if <cond> { ... }`: Conditional branch.
- `lf <cond> { ... }`: Else-if branch.
- `el { ... }`: Else branch.
- Ternary operator: `<cond> ? <then_expr> : <else_expr>`.

### Loops (`lop`)
- Infinite loop:
  ```o5s
  lop 1 { ... }
  lop tru { ... }
  ```
- Count loop (0 to count):
  ```o5s
  lop 10 { ... }
  lop |i| 10 { ... }      // captures loop index 'i' (optional |i|)
  ```
- Range loop:
  - Half-open range `min..max` (excludes `max`):
    ```o5s
    lop 1..20 { ... }
    lop |i| 1..20 { ... }   // captures loop index 'i' (1 to 19)
    ```
  - Inclusive range `min..=max` (includes `max`):
    ```o5s
    lop 1..=20 { ... }
    lop |i| 1..=20 { ... }  // captures loop index 'i' (1 to 20)
    ```
- The range limit is evaluated once. Loop variables exist only inside the loop.
- Loop control:
  - `out`: Loop break (escape current loop).
  - `skp`: Loop continue (skip to next iteration).

---

## 3. Functions & Tags

### Functions (`fun`)
- Block functions (explicit `ret` is mandatory):
  ```o5s
  fun add(a: num, b: num): num {
      ret a + b;
  }
  ```
- Lambdas / arrow expressions:
  ```o5s
  fun add(a, b) => a + b;
  ```
- Constant / Immutable parameters (`con`):
  Parameters can be marked immutable with `con`. Reassigning to them triggers a compile error:
  ```o5s
  fun printMsg(con msg: str) {
      // msg = "other"; // Compile error: CannotAssignToConstant
      ret msg;
  }
  ```
- Function-level static variables (`sta`):
  Variables declared with `sta` inside a function retain their values across subsequent calls (identical to C static variables):
  ```o5s
  fun counter(): num {
      sta count = 0;
      count += 1;
      ret count;
  }
  ```

### Tag Registration (`tag`)
Registers tags directly for the Overlayer engine (at most 64 per program).
Declaring a function or tag name twice is a compile error:
- Direct delegate / function mapping:
  ```o5s
  tag Moon_CRot => rot;
  ```
- Block evaluation (`ret` is optional; last expression automatically returned):
  ```o5s
  tag Moon_CRot => {
      let diff = #CamRotRad - rot;
      rot + diff * 0.5
  }
  ```

### Result Types
Every tag has a result type the host can read before running it: `num`, `str`,
or dynamic when it depends on the run. It is inferred from the values the tag
can return, looking through functions, `ret`, ternaries, branches and `jmp`:
```o5s
tag Speed => #CurBpm * 2;                          // num
tag Label => #CurBpm > 300 ? "FAST" : "NORMAL";    // str
tag Mixed => #CurBpm > 300 ? "FAST" : 0;           // dynamic
```
- A `jmp` without a `_` arm yields `0` when nothing matches, so one with string
  arms is dynamic.
- Unannotated parameters are dynamic. `fun f(n) => n;` returns dynamic, while
  `fun f(n: num) => n;` returns `num`.
- An unannotated function whose returns all have one type is treated as
  declared with it, so `fun f() => "x"; f() * 2` is `TypeMismatch`.
- A run that breaks the result type fails with `InvalidType`.

---

## 4. Evaluation Semantics

- **Inline Expressions & Blocks (`{ ... }`)**:
  `ret` is completely optional. The value of the last evaluated expression is automatically returned as the result:
  ```o5s
  {
      let speed = #CurBpm;
      speed > 300 ? "FAST" : "NORMAL"
  }
  ```
- **Branches**: when `if`/`lf`/`el` or a statement-form `jmp` is the last item of
  a block and every branch ends in a value, that value is the block's value.
- **Explicit `ret`**:
  `ret <expr>;` is supported for early return from functions or blocks.

## 5. Strings & Interpolation

- **Bounded Length (Zero-Heap)**:
  - Strings are strictly non-heap, bounded by a compile-time and runtime limit of 256 bytes (`max_str_len = 256`).
  - Literal strings exceeding 256 bytes fail with compile error `StringLiteralTooLong`.
  - Dynamic string concatenation exceeding 256 bytes fails with runtime error `StringTooLong`.
- **Host Tag Types**: the host declares each host tag as `num`, `str` or
  dynamic (either, decided per run) when it compiles the script. Tags it does
  not declare are `num`. Misusing a declared type is a compile error
  (`#SongTitle * 2` is `TypeMismatch`). A host value of the wrong type fails the
  run with `InvalidType`, one over 256 bytes with `StringTooLong`.
- String concatenation with `+` is supported (`"BPM: " + #CurBpm`).
- Embedded string interpolation:
  ```o5s
  "Current BPM: {#CurBpm}"
  ```
- To output literal `{` or `}` inside strings, escape with `{{` or `}}`:
  ```o5s
  "Literal brace: {{#CurBpm}}"   // outputs: Literal brace: {#CurBpm}
  ```

---

## 6. Operators & Literals

### Operators
- Arithmetic: `+`, `-`, `*`, `/`, `%`
- Logic: `&&`, `||`, `!`
- Bitwise: `&`, `|`, `^`, `~`, `<<`, `>>`
- Comparison: `==`, `!=`, `<`, `<=`, `>`, `>=`
- Power: `pow(a, b)` function provided by standard library.

### Literals
- Numbers: `123`, `3.14159`, `.5`
- Booleans: `0` (false), `1` (true). `tru` (1) and `fls` (0) defined in standard library.
- External Host Tags: `#<TagName>` (e.g. `#CurBpm`, `#Score`, `#CamRotRad`).
- Single-line comments: `// ...`
- Multi-line comments: `/* ... */`

---

## 7. Modules & Imports (`@`)

O5Script has **no global built-in functions** to prevent scope pollution and maintain strict zero-cost abstractions. All math and system utilities must be explicitly imported via compile-time module bindings using `@("...")`.

**nostd**: not importing anything *is* nostd. Module bindings resolve entirely at
compile time, so a script with no `@("std...")` import emits zero std-related
bytecode by construction. Game scripts stay import-free; `std.*` exists for
CLI testing and general-purpose fun.

### Module Syntax
- Import standard library:
  ```o5s
  con Std = @("std");
  con Mat = Std.Mat;
  ```
- Direct submodule import:
  ```o5s
  con Mat = @("std.mat");
  ```

### `Std.Mat` Functions & Constants
- Functions: `Mat.sin(x)`, `Mat.cos(x)`, `Mat.tan(x)`, `Mat.asin(x)`, `Mat.acos(x)`, `Mat.atan(x)`, `Mat.atan2(y, x)`, `Mat.sqrt(x)`, `Mat.abs(x)`, `Mat.floor(x)`, `Mat.ceil(x)`, `Mat.round(x)`, `Mat.min(a, b)`, `Mat.max(a, b)`, `Mat.clamp(v, min, max)`, `Mat.lerp(a, b, t)`, `Mat.pow(a, b)`, `Mat.log(x)`, `Mat.exp(x)`
- Constants (compile-time folded): `Mat.pi`, `Mat.e`, `Mat.tau`

### `Std.Dbg` (Debug I/O, Host-Drained)
Opt-in debug output/input. The VM never performs I/O itself: `out` appends to a
fixed 256B buffer the host drains (`o5s_dbg_take` / `DrainDebugOutput`), and
`in` reads a fixed 256B slot the host feeds (`o5s_dbg_feed` / `FeedDebugInput`).
Game (nostd) builds simply never import this module.
- `Dbg.out(v)`: Appends `v` + newline to the out-buffer. Returns `0`. Exceeding
  256B traps `StringTooLong`. The host must drain; undrained output accumulates.
- `Dbg.in()`: Returns the fed input line as `str` and consumes it. Traps
  `InputEmpty` when nothing was fed (the CLI catches this, reads one stdin line
  blocking, feeds it, and reruns with snapshot-restored state).

```o5s
con Dbg = @("std.dbg");
Dbg.out("tick");
Dbg.out(Dbg.in());
```

### `Std.Fmt` (Mini Printf)
Runtime string formatting (compile-time `"x={x}"` interpolation is separate).
`Fmt.f(fmtstr, args...)` supports at most 8 total operands (format string +
up to 7 args); more is a compile error. Placeholders: `{}` (next arg),
`{d}` (truncated integer), `{{` / `}}` (literal braces). Note: `{}` must be
written `{{}}` in source so compile-time interpolation leaves it intact.
Unknown `{...}` is copied literally, missing args render as `""`, and results
over 256B trap `StringTooLong`.

```o5s
con Fmt = @("std.fmt");
Fmt.f("pos={{}} hp={{d}}", 1.5, 99.9) // "pos=1.5 hp=99"
```

### `Std.Rng` (Deterministic PRNG)
Stack-friendly xorshift64* with one `u64` of thread-local state (zero heap).
State persists across runs; default seed is fixed for reproducibility.
- `Rng.next()`: `num` in `[0, 1)`.
- `Rng.range(lo, hi)`: `num` in `[lo, hi)`.
- `Rng.seed(n)`: Reseeds (`0` selects the default). Returns `0`. Hosts can also
  seed via `o5s_rng_seed` / `SeedRng`.

```o5s
con Rng = @("std.rng");
Rng.seed(7);
Rng.range(10, 20)
```

### `Std.Str` (String Utilities)
Byte-oriented (strings are UTF-8 bytes; indices are byte offsets).
- `Str.len(s)`: byte length.
- `Str.sub(s, a, b)`: zero-copy slice `[a, b)`. Out-of-range traps `OutOfBounds`.
- `Str.find(s, sub)`: first index or `-1` (empty needle matches at `0`).
- `Str.num(s)`: parse decimal; invalid input yields `NaN` (never traps).
  Non-`str` arguments trap `InvalidType`.

```o5s
con Str = @("std.str");
Str.sub("hello", 1, 4) // "ell"
```

### `Std.Hsh` (Hashing)
- `Hsh.fnv(s)`: FNV-1a 32-bit over bytes, exact in `num`. Use for tag dispatch
  or seed derivation (`Rng.seed(Hsh.fnv(name))`).

### `Std.Nos` (Deterministic Noise)
Stack-friendly value noise in `[-1, 1]` for HUD wobble and procedural motion.
Integer-lattice hashed, zero state; coordinates wrap mod 1024.
- `Nos.per(x)`, `Nos.per2(x, y)`.
- Non-finite input propagates `NaN` (never traps).

### `Dbg.Asr` (Assert)
- `Dbg.asr(cond[, msg])`: traps `AssertionFailed` when `cond` is falsy, after
  appending `assert failed[: msg]` to the drain buffer. Returns `0`.

### Declaration Stubs (`std/*.o5s`, IDE Click-Through)
Each module has a declaration stub under `std/` mirroring its import path
(`@("std.mat")` → `std/mat.o5s`). Stubs use valid O5S (dummy bodies) and are
compile-checked by test "std declaration stubs compile", so they cannot drift
from the compiler. They are the click-through anchor for future editor support
(a definition provider only needs the `@("std.X")` → `std/X.o5s` mapping).
One exception: `Dbg.out` is documented in comments only, since `out` is a
reserved keyword and cannot be a `fun` name.

---

## 8. Fixed-Size Arrays (Zig-Style)

Arrays are allocated purely as contiguous stack slots in the VM frame with zero heap allocation. Dynamic resizing (`push`/`pop`) is prohibited by design.

### Array Declaration & Types
- Type annotations: `[N]num`, `[N]str`, multi-dimensional `[N][M]num`.
- Untyped literal (type-inferred):
  ```o5s
  let a = [10, 20, 30];
  let m = [[1, 2], [3, 4]];
  ```
- Zig-style typed literal:
  ```o5s
  let a: [3]num = [3]num{ 10, 20, 30 };
  let m = [2][2]num{ [1, 2], [3, 4] };
  ```

### Indexing & Mutation
- Zero-based indexing: `a[0]`, `m[1][0]`.
- Element assignment & compound operators:
  ```o5s
  a[1] = 99;
  a[1] += 1;
  ```
- **Bounds Checking**:
  - Static out-of-bounds index: compile error (`IndexOutOfBounds`).
  - Dynamic out-of-bounds index: runtime error (`OutOfBounds` trap).

### Length Property (`.len`)
- Arrays are not values: only elements, `.len` and `lop` may use one. A bare
  literal or a partial index (`m[0]` of a 2D array) is `DimensionMismatch`.
- Compile-time folded zero-cost length access:
  ```o5s
  let len = a.len;       // 3
  let rows = m.len;      // 2
  ```

### Array Iteration (`lop`)
- Iterating values:
  ```o5s
  let sum = 0;
  lop |v| a {
      sum += v;
  }
  ```
- Iterating with value and index:
  ```o5s
  let sum = 0;
  lop |v, i| a {
      sum += v * i;
  }
  ```

---

## 9. Structures (`stu`) & Member Methods

O5Script structs are flat, contiguous memory layouts allocated directly on the VM execution stack. They carry **zero heap overhead** and zero garbage collection pressure.

### Declaration & Instantiation
```o5s
stu Point {
    x: num,
    y: num
}

// Named field initialization
let p = Point { x: 10, y: 20 };

// Positional field initialization
let p2 = Point { 10, 20 };
```

### Member Methods & Automatic `slf` Detection
Methods can be declared directly inside `stu` or externally with `fun StructName.method(...)`.
The compiler scans the function body for occurrences of `slf` (self):
- **If `slf` is used**: The compiler automatically injects the receiver as a pass-by-reference 0th parameter without requiring the user to declare it in the parameter list. The caller automatically pushes the relative stack offset, allowing direct, in-place mutation of caller stack fields.
- **If `slf` is NOT used**: The method is compiled as a zero-overhead static function with no receiver argument passed.

```o5s
stu Counter {
    val: num,
    step: num,

    // slf is automatically detected and injected:
    add() {
        slf.val += slf.step;
    },

    get(): num {
        ret slf.val;
    },

    // Pure helper (no slf) - compiled as static method:
    double(n: num): num {
        ret n * 2;
    }
}

let c = Counter { val: 10, step: 5 };
c.add();
let v = c.get(); // 15
```

### External Method Definition
Methods can also be attached after struct declaration:
```o5s
fun Point.translate(dx: num, dy: num) {
    slf.x += dx;
    slf.y += dy;
}
```

### Self Return (`: slf`) & Chaining
A method returning `: slf` returns its own receiver by reference (zero-copy,
same object — the `&mut self` equivalent). `ret slf;` is explicit; bare
`ret;` or falling off the end of an `: slf` method returns `slf` implicitly.
Results chain (`p.a().b()`), read fields (`p.a().x`), or bind as an alias
(`let q = p.a();` — `q` references `p`):
```o5s
stu Point {
    x: num,
    y: num,

    move(dx: num, dy: num): slf {
        slf.x += dx;
        slf.y += dy;
        ret slf;
    },

    bump(n: num): slf {
        slf.x += n;
        // implicit `ret slf;`
    }
}

let p = Point { x: 0, y: 0 };
p.move(1, 2).bump(3);
let q = p.move(10, 20); // q aliases p
q.x // 14
```
Rules: `: slf` is only valid on instance methods (implies `slf`); `slf`
results may only be chained, field-read, aliased with `let`, or used as a bare
statement — never as a numeric operand. Methods on `sta` receivers operate on a
scratch copy (single-call semantics apply per chain link).

### Nested Structs & Chained Invocations
Structs can contain other structs as fields. Method calls and mutations chain naturally with exact relative stack frame offsets:
```o5s
stu Engine {
    rpm: num,
    rev() {
        slf.rpm += 500;
    }
}

stu Car {
    engine: Engine,
    accelerate() {
        slf.engine.rev();
    }
}

let car = Car { engine: Engine { rpm: 1000 } };
car.accelerate();
car.engine.rpm // 1500
```

### Enumerations (`enm`)

`enm` is a compile-time constant set in the spirit of C enums and TypeScript
`const enum`: every use folds to a `push_num` / `push_str` (zero-cost, zero
allocation). Members auto-increment from `0` (C semantics); explicit values
must be integral (`num`) or strings (`str`); mixing both in one `enm` is a
compile error, as are duplicate member names. Duplicate *values* are allowed
(aliases). Access is always qualified (`Color.Red`); bare names stay unbound
(Zero Pollution). An `enm` name cannot collide with a `stu` name.

```o5s
enm Color {
    Red,          // 0
    Green = 10,
    Blue,         // 11
}

enm Level {
    Low = "low",
    High = "high",
}

let c: Color = Color.Red;  // annotation documents intent (checked as num)
jmp c {
    Color.Red => "red",    // labels fold; dense tables still apply
    _ => "other"
}
```

---

## 10. Value vs Reference Semantics (`|x|`) & Lifetime Safety

To guarantee ultra-fast execution, **structs (`stu`) and strings (`str`) are passed and assigned by reference by default**.

### Assignment Semantics
- `a = b;`: **Reference assignment**. Modifying fields of `a` directly mutates `b`.
- `a = |b|;`: **Deep copy**. Creates a duplicate copy of `b` in `a`'s memory slots.

```o5s
let a = Point { x: 1, y: 2 };
let b = a;     // Reference
b.x = 99;      // a.x is now 99!

let c = |a|;   // Deep copy
c.x = 0;       // a.x remains 99
```

Which struct a name refers to is fixed at compile time, so rebinding it inside
a nested scope (`if c { r = b; }`) is a `LifetimeError`. Passing a value of the
wrong struct type to a function is `TypeMismatch`.

### Function Parameter Passing
- Pass-by-reference (default):
  ```o5s
  fun mutate(p: Point) {
      p.x += 10;
  }
  ```
- Deep copy:
  ```o5s
  fun process(p: |Point|) {
      // p is a full local copy; caller's struct is never affected
  }
  ```

### Compile-Time Lifetime & Scope Protection
Assigning an inner-scoped struct reference to an outer-scoped variable produces a compile-time error (`LifetimeError`), preventing dangling references:
```o5s
let outer = Point { x: 0, y: 0 };
{
    let inner = Point { x: 10, y: 20 };
    // outer = inner; // Compile error: LifetimeError
}
```

---

## 11. Pattern Matching (`jmp`)

`jmp` provides pattern matching expressions and statements with C-like dense jump table optimization.

### Syntax & Patterns
- Single value: `10 => ...`
- Multiple values (OR): `2 | 3 => ...`
- Half-open range: `min..max => ...` (matches `min <= x < max`)
- Inclusive range: `min..=max => ...` (matches `min <= x <= max`)
- Wildcard / default: `_ => ...`

```o5s
// Expression form (evaluates to result value)
let label = jmp score {
    90..=100 => "A",
    80..90   => "B",
    70..80   => "C",
    _        => "F"
};

// Statement form
jmp code {
    1 | 2 => {
        // handle 1 or 2
    }
    10..=20 => {
        // handle range 10 to 20
    }
    _ => {
        // default
    }
}
```

### Jump Table Optimization
When all case labels are dense integer literals, the compiler automatically emits a `table_jmp` opcode (direct branch table dispatch in O(1) time), completely bypassing sequential conditional comparisons.

---

## 12. Jump Statements (`go` & Labels)

For low-level control flow in state machines or unrolled algorithms:
- Labels are declared with `$<name>`.
- Jumps are executed with `go $<name>;`.

```o5s
let i = 0;

$loop_start
if i >= 10 {
    go $loop_end;
}
i += 1;
go $loop_start;

$loop_end
```

---

## 13. Limits & Errors

| Limit | Value | When exceeded |
| :--- | :--- | :--- |
| Instructions per run | 1,000,000 | `StepLimitExceeded` |
| One string | 256 bytes | `StringTooLong` / `StringLiteralTooLong` |
| Strings built per run | 64 KB | `OutOfMemory` |
| Expression/block nesting | 128 | `NestingTooDeep` |
| Tags per program | 64 | `TooManyTags` |
| Host tags per program | 128 | `TooManyHostTags` |
| Live programs per process | 1024 | `TooManyPrograms` |

`o5s_last_error` (C#: `O5CompileException.Error` / `.Line`) reports the compile
error name and source line. The run functions return `0` or a negative code (C#:
`O5ScriptProgram.LastStatus`). One program must not run on two threads at once;
the C# wrapper serializes this. The RNG and the `Std.Dbg` buffers are per thread
and shared by all programs.

### Native ABI (version 3)
Hosts check `o5s_abi_version()` before anything else.

| Function | Purpose |
| :--- | :--- |
| `o5s_compile(src, len, host_types, count)` | Compiles. `host_types` has one byte per host tag in order of first appearance: `0` num, `1` str, `2` dynamic. Tags past `count` are num |
| `o5s_run`, `o5s_run_tag` | Runs with `f64` host values |
| `o5s_run_values`, `o5s_run_tag_values` | Runs with `O5Result` host values, numbers and strings mixed. Strings are only read during the call |
| `o5s_tag_type(h, tag)` | Result type of a tag, with the codes above. `-1` when there is no such tag |
| `o5s_tag_uses_host(h, tag, host)` | `1` when the tag may read the host tag, so the host can skip fetching the others. `tag` = tag count asks about the main program |
| `o5s_set_step_limit(h, limit)` | Instructions per run, up to the built-in limit. `0` restores it |

A string result stays valid until the next run on the same thread.

---

## 14. Performance & Architecture

- **Interpreter**: `native/src/vm.zig` defines what every program does, on any LLVM target. Each op is a function that tail-calls the next.
- **JIT**: on x86-64, `native/src/jit.zig` compiles a program on its third run. `flow.zig` first inlines small functions and works out the type and constant value of every slot; numbers then live in registers. The code only covers the common case: when a bounds check, a type or a limit would fail, it hands its exact state to the interpreter, which raises the error.
- **Same Results**: both engines give the same values, errors, state, random numbers and step counts. `jit_test.zig` compares them on random programs.
- **Zero Heap / Zero GC**: runs never allocate. Locals, arrays, structs and strings live in fixed per-thread buffers. Only compiling allocates.
- **Executable Memory**: pages are written first and then made executable, never both at once. If the system refuses, the program stays interpreted.
- **Measurements**: see the README.
