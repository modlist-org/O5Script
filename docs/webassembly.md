# WebAssembly

[Index](README.md) · [Command line](cli.md) · [Limits and errors](limits-and-errors.md)

A program can become a `.wasm` file, for browsers, for node and for everything else
that knows WASI, the system interface of WebAssembly (preview 1).

## Through a C compiler

`zig` has all it takes:

```sh
o5s build game.o5s --cc "zig cc -target wasm32-wasi" -o game.wasm
```

In node, `node:wasi` runs it. This gives the program its arguments and the files of
the current directory:

```js
import { WASI } from 'node:wasi';
import { readFileSync } from 'node:fs';
const [,, file, ...args] = process.argv;
const wasi = new WASI({ version: 'preview1', args: [file, ...args], env: process.env, preopens: { '.': '.' }, returnOnExit: true });
const module = new WebAssembly.Module(readFileSync(file));
process.exitCode = wasi.start(new WebAssembly.Instance(module, wasi.getImportObject()));
```

## What is different there

Everything that a program works out is the same, down to the text of a failure.

| | |
| :--- | :--- |
| Tasks | There are no threads. A program with `asy`, or with something that uses it such as the server of `std.web`, is refused while building |
| Processes, sockets, raw keys | Fail like anything else, with `Function not implemented` as `Io.why()` |
| Files | Only those in directories that the host hands over (`preopens`) |
| Memory | At most 2 GB. The program asks for that at its start and takes less if there is less; what it does not use costs nothing |
| Calls | May go some thousands deep, 6000 to 11000 for small functions, before the program ends with `stack overflow`. An executable has far more room |
| `Os.name()`, `Os.cpu()` | `wasi`, `wasm32` |
| `tst` blocks | The first failure ends the run, unless the flags [below](#the-compiler-itself) are there |

C files that a program brings with `ext "file.c";` see `__wasi__`. Addresses have 32
bits there, but each word of an object still has 64: declare references in a struct
as `O5_WORD void *name;`.

## The compiler itself

`o5s` can be built the same way. It goes on after a mistake by jumping out of what
it was doing, which takes the exceptions of WebAssembly, and those take two more
flags:

```sh
o5s build compiler/main.o5s -o o5s.wasm \
    --cc "zig cc -target wasm32-wasi -mexception-handling -mllvm -wasm-enable-sjlj"
```

`check`, `fmt` and `build --emit c` do there what they do elsewhere. `run` and `test`
would need machine code or a C compiler, and there is neither.

## Tests

`bin/o5s run tests/wasm.o5s bin/o5s` builds the tests of the language as WebAssembly
and runs them in node, then compares the compiler as WebAssembly with the other
one. It takes `zig` and `node`, and is no part of the usual tests.
