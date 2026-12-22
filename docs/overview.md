# Overview

[Index](README.md) · Next: [Language guide](language-guide.md)

## What O5Script Is

O5Script is an embedded scripting language. A host application compiles a
script once and runs it many times, typically once per frame. The host passes
in values (`#Bpm`, `#Title`) and reads back the result of the program or of the
tags it declares.

It is built for small, frequent computations: smoothing a value, formatting a
line of HUD text, grading a score, averaging the last 60 frames. It has no file,
network or thread access, and it cannot call back into the host.

| Part | Role |
| :--- | :--- |
| `libo5script.so` / `libo5script.dll` | Compiler, interpreter and JIT behind a C ABI, written in Zig |
| `O5Script.dll` | C# wrapper: `O5ScriptEngine`, `O5ScriptProgram` |
| `o5s` | Command-line runner and REPL |

## Design Goals

| Goal | How it is met |
| :--- | :--- |
| No allocation per run | Locals, arrays, structs and strings live in fixed per-thread buffers. Only compiling allocates |
| A script cannot hang the host | Every run stops after 1,000,000 instructions. The host can lower the limit per program |
| A script cannot corrupt the host | Indexes, types, string lengths, stack and call depth are checked. A failure ends the run with an error code |
| Mistakes surface early | Types are inferred and checked at compile time where they are known |
| Nothing hidden in scope | There are no global functions. Every library is imported explicitly with `@("...")` |
| Same results everywhere | The interpreter defines the behavior. The JIT must match it in values, errors, state and step counts |

## How a Program Runs

1. **Compile.** The source becomes verified bytecode. Errors carry a name and a
   line number.
2. **Run.** The host runs the *main program* (all top-level statements) or a
   single `tag`. Each is a separate entry point.
3. **Read.** The run produces one number or one string, or an error code.

```o5s
sta runs = 0;

tag Runs => runs;

runs += 1;
"main has run {runs} times"
```

```text
main = "main has run 1 times", Runs = 1
main = "main has run 2 times", Runs = 2
```

Reading `Runs` does not execute `runs += 1`, because that statement belongs to
the main program. See [Tags and hosts](tags-and-hosts.md#main-program-and-tags).

### Frame Isolation

Functions and tags run in their own frame. They see `sta` variables, constant
top-level `con`s, enumerations, modules and other functions. A top-level `let`
is out of reach, so no temporary leaks from one entry point into another:

```o5s
con Scale = 2;
sta total = 10;
let temp = 5;

fun ok() => total * Scale;
fun bad() => temp; // compile error: UndefinedVariable
ok() // => 20
```

Locals start fresh in every run. Only `sta` variables survive, and they belong
to one compiled program: two programs never share state.

## Safety

| Risk | Result |
| :--- | :--- |
| Endless loop | `StepLimitExceeded` |
| Endless recursion | `StackOverflow` |
| Index outside an array | `OutOfBounds`, or `IndexOutOfBounds` at compile time for a literal index |
| String over 256 bytes | `StringTooLong` |
| Building over 64 KB of strings in one run | `OutOfStringMemory` in C#, `OutOfMemory` in the CLI |
| Host value of the wrong type | `InvalidType` |
| Reference to a struct that goes out of scope | `LifetimeError` at compile time |

A failed run does not invalidate the program. State written before the failure
is kept, and the next run starts normally. All limits are listed in
[Limits and errors](limits-and-errors.md).

Generated machine code is written first and then made executable, never both at
once. When the system refuses executable memory, the program stays interpreted.

## Interpreter and JIT

A program starts in the interpreter. On its third run it is compiled to machine
code when the platform allows it:

- x86-64 with SSE4.1
- Linux, Windows or macOS

Everywhere else, and for the few programs the JIT refuses, the interpreter
keeps running it with the same results.

Compiled code handles the common case only. When a bounds check, a type or a
limit is about to fail, it hands its exact state to the interpreter, which
continues from that instruction and raises the error. Scripts need no changes
and no annotations to benefit.

## Performance

Time per run on Linux x86-64 (Ryzen 9 9950X):

| Workload | Time |
| :--- | ---: |
| `#Acc * 2 + #Combo / 10` | 7.6 ns |
| Loop, 10,000 iterations | 5.8 µs |
| Recursive `fib(20)`, 21,891 calls | 20.3 µs |
| 5,000 struct method calls | 2.8 µs |
| `"BPM {#Bpm} \| {#Acc}% \| x{#Combo}"` | 78.9 ns |
| Compiling a small script to machine code, once | about 6 µs |

The [README](../README.md#performance) compares these with the earlier
interpreter and includes the C# call overhead. Reproduce them with
`(cd native && zig build bench)`.

What keeps a script fast:

- Compute with numbers and build text last. String building is the slowest
  common operation.
- Annotate function parameters (`n: num`). This also turns type mistakes into
  compile errors.
- Prefer `jmp` with whole-number labels over long `if`/`lf` chains. It can become
  a [jump table](language-guide.md#pattern-matching-jmp).

## ABI

The native library exports a C ABI, currently **version 3**. A host calls
`o5s_abi_version()` first and rejects any other version. The function list is in
the [specification](../SPEC.md#native-abi-version-3). C# hosts use the wrapper
described in [Tags and hosts](tags-and-hosts.md#embedding-in-c), which performs
this check.
