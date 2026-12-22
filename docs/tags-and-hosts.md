# Tags and Hosts

[Index](README.md) · Previous: [Standard library](standard-library.md) · Next: [Examples](examples.md)

The host is the application that runs the script. Values enter through host tags
(`#Name`) and leave through declared tags (`tag Name => ...`) and the result of
the main program.

## Host Tags (`#Name`)

```o5s
tag Line => "{#Title} @ {#Bpm}";
```

```text
#Title = "Song", #Bpm = 180 -> Line = "Song @ 180"
```

A host tag is read-only and can be used anywhere in an expression, including
functions. Any name is accepted at compile time; the host sees the list and
supplies the values. A tag without a value is `0`, or `""` when it is declared
as `str`.

The host declares each tag as `num`, `str` or dynamic (either, decided per run).
Undeclared tags are `num`. With declared types, misuse is a compile error:
`#Title * 2` is `TypeMismatch` when `Title` is `str`.

`#Name` always asks the host, also when the script itself declares `tag Name`.
Share a value inside a script through a function or a `sta` variable.

## Declaring Tags (`tag`)

```o5s
fun doubled() => #Bpm * 2;

tag Expression => #Bpm / 60;
tag Block => {
    let beat = 60 / #Bpm;
    beat * 1000
}
tag Early => {
    if #Bpm == 0 { ret "stopped"; }
    "{#Bpm} BPM"
}
tag Function => doubled;
```

```text
#Bpm = 120 -> Expression = 2, Block = 500, Early = "120 BPM", Function = 240
#Bpm = 0 -> Early = "stopped"
```

- A block returns its last expression. `ret` leaves early.
- `tag Name => function;` calls a function without parameters. It may be declared
  later in the file.
- A program can declare up to 64 tags. Names must be unique.

### Result Types

The compiler determines the type of every tag, so the host knows it before the
first run:

```o5s
tag Speed => #Bpm * 2;                          // num
tag Label => #Bpm > 300 ? "FAST" : "NORMAL";    // str
tag Mixed => #Bpm > 300 ? "FAST" : 0;           // dynamic
```

To keep a tag from becoming dynamic, return the same type from every path:

- Give every string `jmp` a `_` arm. Without it, an unmatched value yields `0`.
- Annotate function parameters or results: `fun f(n) => n;` is dynamic,
  `fun f(n: num) => n;` is `num`.

A run that breaks the known type fails with `InvalidType`.

## Main Program and Tags

Top-level statements form the main program. It and every tag are separate entry
points, run by the host in any order and any number of times. They share only
`sta` variables.

```o5s
sta best = 0;

tag Best => best;

if #Combo > best { best = #Combo; }
best
```

```text
#Combo = 12 -> main = 12, Best = 12
#Combo = 3 -> main = 12, Best = 12
```

Guidelines:

- **Do not rely on the order of tags.** A host may run a tag twice per frame, or
  not at all while nothing displays it.
- **Change a `sta` in one place.** When two tags both advance the same counter,
  it moves twice.
- **Use constant initializers** for `sta` variables read by tags. A top-level
  `sta s = #A;` is `0` in tags until the main program has run.

State belongs to the compiled program. Compiling again, or resetting the state,
starts over.

## Embedding in C#

Reference `O5Script.dll` and ship `libo5script.so` or `libo5script.dll` next to
it. Compile once, keep the program, and dispose it when done:

```csharp
using O5Script;
using O5Script.Common;

using var program = O5ScriptEngine.Compile("sta n = 0; n += #Step; n");

// Values are passed in the order of program.HostTags.
double first = program.ExecuteNum([2.0]);  // 2
double second = program.ExecuteNum([2.0]); // 4

program.ResetState();
double again = program.ExecuteNum([2.0]);  // 2
```

### Typed Host Tags

```csharp
using var program = O5ScriptEngine.Compile(
    "tag Label => \"{#Title} @ {#Bpm}\"; 0",
    name => name == "Title" ? O5StaticType.Str : O5StaticType.Num);

O5Value[] host = [new O5Value("Song"), new O5Value(180)];
O5Value label = program.EvalTag(0, host);       // "Song @ 180"

bool needsBpm = program.TagUsesHost(0, 1);      // true
O5StaticType type = program.TagTypes[0];        // Str
```

Tags are addressed by their index in `program.Tags`. The overloads that take a
tag name accept numeric host values only.

`TagUsesHost` and `MainUsesHost` tell which values a run may read, so the host
can skip computing the others.

### Errors

```csharp
try {
    O5ScriptEngine.Compile("let a = 1;\na = \"x\";");
} catch (O5CompileException e) {
    Console.WriteLine($"{e.Line}: {e.Error}"); // 2: TypeMismatch
}

using var program = O5ScriptEngine.Compile("let a = [1, 2]; a[#I]");
double value = program.ExecuteNum([5.0]);      // NaN
O5RunStatus status = program.LastStatus;       // OutOfBounds
```

A failed run returns `NaN`, `""` or `O5Value.Zero`. A script can return the same
values on success, so check the status. When threads share a program, use the
overloads with `out O5RunStatus status`.

### Other Members

| Member | Purpose |
| :--- | :--- |
| `O5ScriptEngine.IsAvailable` | Whether the native library is present and has the right ABI version |
| `program.SetStepLimit(n)` | Instructions per run. `0` restores the maximum of 1,000,000 |
| `O5ScriptEngine.DrainDebugOutput()` | Returns and clears `Dbg.out` text. Call it after a run, on the same thread |
| `O5ScriptEngine.FeedDebugInput(line)` | Supplies the next `Dbg.in()` line |
| `O5ScriptEngine.SeedRng(seed)` | Seeds `std.rng` on this thread |
| `O5ScriptEngine.EvalNum`, `EvalString`, `Eval` | Compile, run once and dispose |

### Threads

`O5ScriptProgram` runs one call at a time, so it can be shared. The random
generator and debug buffers are per thread. Hosts that use the C ABI directly
must not run one program on two threads at once.

## Embedding Through the C ABI

The exported functions and their value layout are listed in the
[specification](../SPEC.md#native-abi-version-3). A string result stays valid
until the next run on the same thread.

## Command Line

```bash
o5s script.o5s          # run a file
o5s -e "1 + 2 * 3"      # run an expression
o5s                     # interactive, one line per program
```

The CLI prints the result of the main program, then every tag:

```bash
$ o5s -e 'sta n = 5; tag Half => n / 2; "ready"'
ready
[Tag: #Half] => 2.5
```

- Host tags have no values here and read as `0`.
- A main result of `0` is not printed when the program declares tags.
- Tags that fail are skipped.
- All output goes to standard error, and the exit code is `0` even after an
  error. To check scripts automatically, use the library.
- In interactive mode every line is a new program. Variables do not carry over.
