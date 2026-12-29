# Embedding

[Index](README.md) · Previous: [Editors](editors.md) · Next: [Examples](examples.md)

[Scripts in a .NET program](#scripts-in-a-net-program) ·
[Scripts in a C program](#scripts-in-a-c-program) ·
[What a script may do](#what-a-script-may-do) ·
[C code in a program](#c-code-in-a-program) ·
[C libraries and assembly](#c-libraries-and-assembly) ·
[A library in O5Script](#a-library-in-o5script)

## A script for a host

A script says what it takes from the host and what it gives back:

```text
// Values the host sets.
ext Bpm: f64;
ext Combo: i64;
// A function the host provides.
ext fn beep(hz: f64);

// Stays from call to call.
sta shown = 0.0;

pub fn Pace(): str => Bpm >= 200 ? "FAST" : "NORMAL";

pub fn Smooth(): str {
    shown += (Bpm - shown) * 0.25;
    ret "{shown:.0}";
}

pub fn Hit(good: bool) { if !good { beep(220); } }

"{Combo}x"
```

- `ext Name: type;` is an input. It keeps its value until the host sets it again.
- `ext fn name(...): type;` is a function the host provides.
- `pub fn` is a function the host can call.
- What stands outside of functions is the main program. Its last expression is
  its value.

### What can cross the border

| In the script | In .NET | In C, as an `o5s_value` |
| :--- | :--- | :--- |
| `i64` | `long`, and an `int` by itself | `i` |
| `f64` | `double`, and whole numbers by themselves | `num` |
| `bool` | `bool` | `i`, 0 or 1 |
| `str` | `string`; `null` arrives as `""` | `str` with `len` bytes of UTF-8 |
| No result | `default` | The type is `O5S_NONE` |

The script itself can calculate with every type. On the way out, as the result of a
`pub fn` and in what an `ext fn` is given, any other whole number but a `u64` goes too: the
host gets it as an `i64`. On the way in there might be no room for it, so inputs, parameters
of a `pub fn` and the result of an `ext fn` are an `i64`, which `i32(Combo)` makes smaller. An
`f32` becomes an `f64` where the function says that it gives one.

## Scripts in a .NET program

The package targets .NET Standard 2.0 and 2.1 and .NET 10, and brings the native
library for x86-64 Linux (glibc 2.17 or newer) and Windows.

```csharp
using O5Script;
using O5Script.Common;

using O5ScriptProgram hud = O5ScriptEngine.Compile(source, "hud.o5s");
hud.Bind("beep", args => { Console.WriteLine($"beep {args[0].Num}"); return default; });

hud.SetInput("Bpm", 187.0);
hud.SetInput("Combo", 12);
Console.WriteLine(hud.Run());               // 12x
Console.WriteLine(hud.Call("Pace"));        // NORMAL
hud.Call("Hit", false);                     // beep 220
```

Once per frame, look names up before and use the calls that do not throw:

```csharp
int bpm = hud.FindInput("Bpm");
int smooth = hud.FindFunction("Smooth");

// Every frame:
hud.SetInput(bpm, song.Bpm);
if (hud.TryCallText(smooth, out string text)) label.Text = text;
else log.Warn(hud.LastError);
```

`TryCallText` gives the result of any function as text. It allocates nothing as
long as the text stays the same. A call takes some 20 ns.

| Member | |
| :--- | :--- |
| `O5ScriptEngine.Compile(source, name)` | Throws `O5CompileException` with all `Errors` |
| `O5ScriptEngine.Eval(source)` | The value of a main program |
| `SetInput(name or index, value)` | Refuses values of the wrong type; `i64` fits `f64` |
| `Run()`, `Call(name or index, args)` | Throw `O5RunException` when the script fails |
| `TryCall`, `TryCallText` | Return `false` instead; `LastError` has the reason |
| `Bind(name, function)` | Provides an `ext fn`. An exception in it fails the script |
| `Functions`, `Inputs`, `HostFunctions`, `Warnings` | What the script has |
| `UsesInput(function, input)` | Whether a call may read an input. If not, the host need not work it out |
| `SetLimit(steps)`, `Reset()`, `TakeOutput()` | See [below](#what-a-script-may-do) |

Every member may be used from any thread; calls into the same program wait for
each other. A host function cannot use the program that is calling it, and must
not wait for another thread that does.

`Compile` throws `DllNotFoundException` when there is no native library that fits,
and says where it looked: next to `O5Script.dll` and the program, there in
`runtimes`, and where NuGet puts it. The variable `O5SCRIPT_PATH` can name a file.

## Scripts in a C program

[include/o5script.h](../include/o5script.h) describes every function. The library
is `src/O5Script/runtimes/libo5script.so` or `.dll`; `./bootstrap.sh --libs`
makes both, and needs `zig` for it.

```c
#include "o5script.h"
#include <stdio.h>
#include <string.h>

int main(void) {
    const char *text = "ext Bpm: f64;\npub fn Pace(): str => Bpm >= 200 ? \"FAST\" : \"NORMAL\";";
    o5s_program *p = o5s_compile(text, strlen(text), "hud.o5s");
    for (int i = 0; i < o5s_notes(p); i++) {
        int line, col;
        const char *what = o5s_note(p, i, &line, &col, 0);
        printf("%d:%d: %s\n", line, col, what);
    }
    o5s_input_values(p)[0].num = 187;
    o5s_value v;
    // Function 0 is the main program, so the first `pub fn` is 1.
    if (o5s_call(p, 1, 0, 0, &v) == O5S_OK) printf("%.*s\n", (int)v.len, v.str);
    else puts(o5s_failure(p, 0, 0));
    o5s_free(p);
}
```

## What a script may do

A script is one file that can import the standard library and nothing else. What
reaches outside is refused while compiling: files, the network, input from the
console, the time of day, other processes and C code. So are
[tasks](language-guide.md#tasks) and channels. `Io.out` works: the host gets the
text from `TakeOutput()` or `o5s_output`, up to 64 KB.

| Limit | |
| :--- | :--- |
| Time | 100 million steps for each call. A step is a round of a loop or a call. `SetLimit` changes it, 0 turns it off |
| Memory | 256 MB for each script. Each call works like a `mem` block, so only what the globals hold stays; that can be up to half of it |
| Depth | A call that goes too deep for the stack of its thread fails like any other mistake |
| Parameters | 32 for each function that crosses the border |

After a failure the script can be called again. Its globals are as the failed call
left them; `Reset()` starts them over. When memory ran out, they may have started
over already.

These limits stop scripts with mistakes. They are not a wall against somebody who
attacks the compiler itself: run code from strangers in a process of its own.

The machine code needs x86-64. Elsewhere `Compile` reports an error.

## C code in a program

`ext "file.c";` pastes a C file into a program, and `ext fn` says what is in it:

```text
ext "tools.c";
ext fn twice(x: i64): i64;
ext fn hello(name: str): str;
```

```c
// tools.c
static i64 twice(O5 *c, i64 x) { return 2 * x; }
static void *hello(O5 *c, void *name) {
    O5Str *s = name;
    char text[100];
    int n = snprintf(text, sizeof text, "hello %.*s", (int)s->n, s->b);
    return o5_str(c, text, n);
}
```

Every function gets the runtime `c` first.

| In the program | In the C file |
| :--- | :--- |
| `i64`, `u64` | `i64`, the `int64_t` of the runtime |
| `i8` `i16` `i32`, `bool`, and `u8` `u16` `u32` | `iw`, and `uw`: 64 bits like `i64`, but 32 on chips |
| `siz` | `i64`, and `iw` on chips |
| `f64`, `f32` | `double`, `float` |
| `str` | A `void *` to an `O5Str` with the length `n` and the bytes `b` |

`o5_str(c, bytes, length)` makes a new text. A `fn` parameter gets the
address of the code, and takes only the name of a function or one that uses
nothing from around it.

With `--debug`, gcc keeps a `static` function that nobody calls, and all that it
needs. As `static inline` it goes there too.

Several tasks may be in the same C function at once, on different threads, so what
is `static` there needs a lock.

Programs with C files go through the C compiler, also with `o5s run`. An O5Script
file that needs C code brings it along, so whoever imports it notices nothing.

## C libraries and assembly

A function of a C library can be declared with its library in front of `fn`:

```text
ext "c" fn strlen(s: str): siz;     // libc, linked anyway
ext "m" fn cos(x: f64): f64;        // libm, linked as -lm
ext "GL" fn glClear(mask: i64);     // libGL, linked as -lGL
```

The library name is what goes behind `-l` for the C compiler; a name with `.so`
or a path with `/` goes to the compiler as it is. `"c"` adds nothing. Arguments and the result use the C ABI:

| In O5Script | In C |
| :--- | :--- |
| `i8` `i16` `i32` `i64` | `int8_t`, `int16_t`, `int32_t` (an `int`), `int64_t` |
| `u8` `u16` `u32` `u64` | `uint8_t`, `uint16_t`, `uint32_t`, `uint64_t` |
| `siz` | `size_t`. One below 0 stops the program before the call |
| `f32` `f64` | `float`, `double` |
| `bool` | 0 or 1 with 64 bits |
| `str` | `char *` with a 0 behind the text. One that comes back is copied into a new text, and a null pointer becomes `""` |
| A list or an array of numbers | The address of the first one, only as an argument |

Other types are refused. Calls are made by the C compiler, so a program with
one always takes the `--native` way.

`asm fn name(params): type => "text";` defines a function written in
assembly. It follows the same C calling convention as a C library function
and can be called from O5Script like any other function:

```text
asm fn sys_write(fd: i64, buf: str, n: i64): i64 => "mov rax, 1\nsyscall\nret";

let s = "hello\n";
let n = sys_write(1, s, s.len);
```

The text is Intel syntax (`.intel_syntax noprefix`) and is assembled by the C
compiler. On System V x86-64 (Linux, macOS) the first integer arguments are in
`rdi`, `rsi`, `rdx`, `rcx`, `r8`, `r9`, the first floating-point arguments in
`xmm0`-`xmm7`, and the result is in `rax` or `xmm0`; Windows x64 uses its own
integer registers. A `str` arrives as a pointer to its bytes, so the length is
not next to it; pass `s.len` as another argument when the assembly needs the
length. `o5s build --bare` links no C library at all, and on Linux it is the usual way
to make a small program with system calls written as `asm fn`. There one of one or two
simple instructions, and one that is called from a single place, stands where it is called:
no `ret`, and no other registers than those in its text. It has to follow the convention all the
same, and nothing else about it changes.

On a [chip](chips.md) the text is what its assembler takes, in the unified syntax for
ARM. There an `i64` takes two registers and a `u32` one: `asm fn f(a: i64, b: u32)`
gets `a` in `r0` and `r1`, and `b` in `r2`. Addresses have 32 bits, but each word of an
object still has 64, so a C file declares references in a struct as `O5_WORD void *name;`.

## A library in O5Script

`o5s build --lib` makes a shared library. A C file is its interface: `o5_lib` sets
the program up, and each `pub fn name` is there as `o5x_name`.

```text
// fib.o5s
ext "fib.c";
pub fn fib(n: i64): i64 => n < 2 ? n : fib(n - 1) + fib(n - 2);
```

```c
// fib.c
static void o5_lib(void);
static i64 o5x_fib(i64 n);
__attribute__((visibility("default"))) int64_t fib(int64_t n) {
    static int ready;
    // The runtime gets its memory first: here at most 256 MB.
    if (!ready) { o5_heap_open(C, 1 << 28); o5_lib(); ready = 1; }
    return o5x_fib(n);
}
```

```sh
o5s build fib.o5s --lib -o libfib.so
```

There is one runtime for the whole library, so only one thread at a time may be in
it, and it cannot have tasks or channels. A failure in it ends the whole program.
`libo5script` itself is made this way,
from `compiler/embed.o5s`.
