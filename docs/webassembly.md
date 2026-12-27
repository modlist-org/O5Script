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

## Without a C library

With `--bare` the file is much smaller: about 460 bytes for a program that says hello,
instead of 29 KB.

```sh
o5s build game.o5s --bare --cc "zig cc -target wasm32-wasi" -o game.wasm
```

It asks its host only for what the program uses. Printing, input, arguments,
environment variables, files as a whole (`Io.read`, `Io.write`, `Io.append`,
`Io.remove`), `Io.clock`, `Tim.now`, `Tim.sleep`, `Rng.seed_any`, `Os.name` and `Os.cpu`
are there, and sound that nobody hears. What else needs a system is refused while building, with the place of the
call. More memory comes piece by piece, up to 2 GB; with `-Wl,--max-memory=<bytes>` in
`--cc` it can be less.

## In a page

Then functions of the page are those of a library called `env`, and every `pub fun` of
the file that is built is one that the page can call:

```o5s
ext "env" fun fill(x: num, y: num, w: num, h: num, color: int);
ext "env" fun write(text: str, x: num, y: num);

sta x = 0.0;
sta keys: {str: bool} = {};

pub fun key(name: str, down: bool) { keys[name] = down; }
pub fun frame(dt: num) {
    if keys.get("ArrowRight") ?? fls { x += 200.0 * dt; }
    fill(x, 80.0, 20.0, 20.0, 0xFF8800);
    write("x is {x:.0}", 10.0, 20.0);
}
```

A program like this that prints nothing, reads nothing and asks for no time needs no
WASI at all, only the page. This is all that the page needs for it:

```js
// o5s.js: starts a program that `o5s build --bare` made as WebAssembly. `imports` gets
// the same helpers as are given back, and makes the functions for `ext "env" fun`.
export async function load(bytes, imports = () => ({})) {
  let run;
  const at = (address, size) => new Uint8Array(run.memory.buffer, address, size);
  const decode = (address, size) => new TextDecoder().decode(at(address, size));
  const help = {
    // A text of the program, and one for it.
    text: address => decode(address, new DataView(run.memory.buffer).getUint32(address - 8, true)),
    give: text => {
      const from = new TextEncoder().encode(text), address = run.o5_text(from.length);
      at(address, from.length).set(from);
      return address;
    },
    // `n` numbers of a list of the program, such as `list(Float32Array, address, n)`.
    list: (Kind, address, n) => new Kind(run.memory.buffer, address, Number(n)),
  };
  const env = { ...imports(help), o5_fail: (address, size) => { throw new Error(decode(address, size)); } };
  run = (await WebAssembly.instantiate(bytes, { env })).instance.exports;
  run._start();
  return { ...help, run };
}
```

```js
import { load } from './o5s.js';
const c = document.querySelector('canvas').getContext('2d');
const bytes = await (await fetch('game.wasm')).arrayBuffer();
const game = await load(bytes, ({ text }) => ({
  fill: (x, y, w, h, color) => { c.fillStyle = '#' + color.toString(16).padStart(6, '0'); c.fillRect(x, y, w, h); },
  write: (what, x, y) => { c.fillStyle = 'black'; c.fillText(text(what), x, y); },
}));
for (const kind of ['keydown', 'keyup']) addEventListener(kind, e => game.run.key(game.give(e.key), kind === 'keydown'));
let last = performance.now();
requestAnimationFrame(function next(now) {
  c.clearRect(0, 0, c.canvas.width, c.canvas.height);
  game.run.frame((now - last) / 1000);
  last = now;
  requestAnimationFrame(next);
});
```

| In the program | In the page |
| :--- | :--- |
| `num`, `f32`, `i8`, `i16`, `i32`, `u8`, `u16` | A number. One that comes from the page loses the bits that do not fit |
| `u32` | A number that is below 0 from 2147483648 on when it arrives; `n >>> 0` puts that right |
| `int`, `u64` | A `BigInt`: `5n`, `BigInt(n)`, `Number(n)`. A `u64` may arrive below 0, `BigInt.asUintN(64, n)` puts that right |
| `bool` | 0 or 1, and anything but 0 is `tru` |
| `str` | An address: `text(address)` gives the text, and `give("...")` one for the program |
| A list or an array of numbers | Only from the program, as the address of its first number. The length has to go along, and the page may write there |

A `pub fun` with other types is left out, and `o5s build` says so.

- What a call has made is gone when the next one begins, unless a global variable has
  it. So a game may run for days and never needs `mem`. The page has to use a text or a list
  before it calls again.
- `_start` runs the program itself, once, before anything else. `load` does that.
- After a failure the page gets an `Error` with the message, and every other call fails.
- A function of the page that is called by the program cannot call the program back,
  except to `give` it a text as its result.
- With a program that does print or read, the page has to stand in for WASI as well: the
  module says what it takes from `wasi_snapshot_preview1`.

## What is different there

Everything that a program works out is the same, down to the text of a failure. The
rest of this table is about programs with a C library.

| | |
| :--- | :--- |
| Tasks | There are no threads. A program with `asy`, or with something that uses it such as the server of `std.web`, is refused while building |
| Processes, sockets, raw keys | Fail like anything else, with the reason `Function not implemented` |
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
one. It does the same for programs with `--bare`, and calls one as a page would, by the
code above. It takes `zig` and `node`, and is no part of the usual tests.
