# Limits and Errors

[Index](README.md) · Previous: [Examples](examples.md)

## Common Mistakes

| Code | Problem | Use |
| :--- | :--- | :--- |
| `el if x { }` | Else-if is one keyword | `lf x { }` |
| `lop 1 { }` | Endless | `lop 0..1 { }`, or no loop |
| `let s: str;` | Starts as `0`, not `""` | `let s = "";` |
| `s += 1` on a string | `TypeMismatch` | `s = s + 1` |
| `x & 1 == 0` | Means `x & (1 == 0)` | `(x & 1) == 0` |
| `2 ^ 3` | Bitwise xor | `Mat.pow(2, 3)` |
| `"{x:0.00}"` | `SyntaxError` | [`fixed2`](examples.md#fixed-decimals-and-clock-text) |
| `Fmt.f("{}", x)` | `SyntaxError` | `Fmt.f("{{}}", x)` |
| `skp` inside a `jmp` arm | Leaves the `jmp`, not the iteration | Test with `if` first |
| `stats.push(1)` on a `sta` struct | Changes a copy | [Copy and write back](language-guide.md#structs-in-sta) |
| `if` inside an expression | `SyntaxError` | `a ? b : c`, or `jmp` |
| A top-level `let` in a function or tag | `UndefinedVariable`, or `UndefinedFunction` for `tag T => x;` | `sta`, a constant `con`, or a parameter |
| A `con` name as a `jmp` pattern | `SyntaxError` | A literal or an `enm` member |

## Limits

### Per Run

| Limit | Value | Error |
| :--- | ---: | :--- |
| Instructions | 1,000,000 | `StepLimitExceeded` |
| Active calls | 64 | `StackOverflow` |
| Local slots across all active calls | 512 | `StackOverflow` |
| One string | 256 bytes | `StringTooLong` |
| Strings built | 64 KB | `OutOfStringMemory` |
| Unread debug output | 256 bytes | `StringTooLong` |

An instruction is one bytecode operation. A short loop body takes roughly 2 to
20 per iteration. The host can lower the instruction limit.

### Per Program

| Limit | Value | Error |
| :--- | ---: | :--- |
| Tags | 64 | `TooManyTags` |
| Different host tags | 128 | `TooManyHostTags` |
| Functions, including methods | 64 | `TooManyFuncs` |
| Local slots per function or tag | 128 | `TooManyLocals` |
| `sta` slots | 128 | `TooManyStates` |
| Top-level constants | 64 | `TooManyLocals` |
| Structs, enumerations | 16 each | `TooManyLocals` |
| Fields per struct | 16 | `TooManyLocals` |
| Methods per struct | 16 | `TooManyFuncs` |
| Members per enumeration | 32 | `TooManyLocals` |
| Imports | 16 | `TooManyLocals` |
| Bytecode operations | 8192 | `OutOfOps` |

A number or string uses one slot. Arrays use one slot per element, structs one
per field, including the fields of nested structs. The `let` variables of a
closed block free their slots. `sta` variables in functions count toward the
program total.

### Per Construct

| Limit | Value | Error |
| :--- | ---: | :--- |
| Function parameters, including `slf` | 8 | `TooManyLocals`, or `ArgumentCountMismatch` at the call |
| Values after the format in `Fmt.f` | 7 | `TooManyLocals` |
| Array dimensions | 4 | `TooManyDimensions` |
| `jmp` arms | 64 | `TooManyLocals` |
| Patterns per arm | 8 | `TooManyLocals` |
| Nested `jmp` | 8 | `NestingTooDeep` |
| Nested loops | 16 | `NestingTooDeep` |
| `out` or `skp` per loop | 64 each | `TooManyJumps` |
| Nested expressions and blocks | 128 | `NestingTooDeep` |

One process can hold 1024 compiled programs. The next compile fails with
`TooManyPrograms`.

## Compile Errors

C# reports them as `O5CompileException` with `Error` and `Line`. The C ABI uses
`o5s_last_error`.

| Error | Typical cause |
| :--- | :--- |
| `SyntaxError` | Unexpected token, unterminated string or comment, unknown character |
| `UndefinedVariable` | Unknown name, unknown field or label, or a variable of another frame |
| `UndefinedFunction` | Call to a function that is never declared, or `tag T => name;` with an unknown name |
| `UnknownType` | Annotation that is not `num`, `str`, or a declared struct or enumeration |
| `TypeMismatch` | String used as a number, wrong assigned type, wrong struct, or a whole struct used as a value |
| `ArgumentCountMismatch` | Wrong number of arguments |
| `MissingReturn` | A function path ends without `ret` |
| `ExpectedFunctionBody` | Neither `=>` nor `{` after the parameters |
| `DuplicateVariable` | Function, tag, label, struct, or enumeration member declared twice |
| `CannotAssignToConstant` | Assignment to a `con` |
| `LifetimeError` | Reference to a struct or string of an inner block, or a struct rebound inside a nested block |
| `BreakOutsideLoop`, `ContinueOutsideLoop` | `out` or `skp` with nothing to leave |
| `IndexOutOfBounds` | Literal index outside the array |
| `ArraySizeMismatch` | Element count differs from the declared size |
| `DimensionMismatch`, `TooManyDimensions` | Wrong number of indexes, uneven literal, or an invalid size |
| `ExpectedArrayDimension`, `ExpectedClosingBracket` | Malformed array type, literal or index |
| `StringLiteralTooLong` | String literal over 256 bytes |
| `StringPoolOverflow` | String literals over 64 KB in total |
| `StackMismatch` | A conditional `ret` inside a larger expression: `let z = 1 + { if c { ret 5; } 2 };` |

The `TooMany...`, `NestingTooDeep` and `OutOfOps` errors belong to the limits
above. `TooManyCalls` means more than 64 calls to functions that are declared
later; move the functions up.

## Runtime Errors

| C# `O5RunStatus` | Code | Cause |
| :--- | ---: | :--- |
| `Ok` | 0 | |
| `Invalid` | -1 | The program is disposed, or the tag does not exist |
| `StackOverflow` | -2 | Recursion too deep |
| `StackUnderflow` | -3 | Internal error, not expected from compiled scripts |
| `StepLimitExceeded` | -4 | Too many instructions |
| `InvalidType` | -5 | Host value or tag result of the wrong type, or a value of the wrong type passed to `std.str`, `std.hsh` or an index |
| `OutOfBounds` | -6 | Index or `Str.sub` range outside the data |
| `StringTooLong` | -7 | String or unread debug output over 256 bytes |
| `InputEmpty` | -8 | `Dbg.in()` without a supplied line |
| `AssertionFailed` | -9 | `Dbg.asr` condition was false |
| `OutOfStringMemory` | -10 | More than 64 KB of strings in one run |

Math never fails: division by zero gives `Infinity` or `NaN`, and invalid
arguments give `NaN`. A *dynamic* value that holds a string counts as `0` in
arithmetic and comparisons other than `+`, `==` and `!=`.
