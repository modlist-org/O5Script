# Chips

[Index](README.md) · [Command line](cli.md) · [Standard library](standard-library.md) · [Embedding](embedding.md)

A program can run on a microcontroller with nothing below it: no system, no C
library, no files. It is the same language with the same checks, and
[`std.mcu`](#stdmcu) instead of the modules that need a system.

```text
con Mcu = @("std.mcu");

// A Raspberry Pi Pico: pin 25, as an output of the program.
con Resets = Mcu.Reg { 0x4000_C000 };
Resets.clear(1 << 5 | 1 << 8);
Resets.next(2).wait(1 << 5 | 1 << 8);
Mcu.Reg { 0x4001_40CC }.put(5);
Mcu.Reg { 0xD000_0024 }.put(1 << 25);

con Flip = Mcu.Reg { 0xD000_001C };
lop { Flip.put(1 << 25); Mcu.wait(500); }
```

```sh
o5s build blink.o5s --chip pico
```

This makes `blink.uf2`, which one copies onto the board, and takes about 1 KB.
[examples/blink.o5s](../examples/blink.o5s) does the same for three boards and
with more to say.

## What it takes

A C compiler: `arm-none-eabi-gcc` for ARM, `riscv-none-elf-gcc` or one of its other
names for RISC-V, or `zig`, which knows both. The first one that is there is taken,
or the one in `--cc`.

`o5s chips` lists the chips that it knows by name. Any other one is described by
what it has:

```sh
o5s build blink.o5s --chip cpu=m4f,flash=256K@0x08000000,ram=64K@0x20000000
o5s build blink.o5s --chip pico,stack=4K,out=semihosting
```

| | |
| :--- | :--- |
| `cpu` | `m0` `m0+` `m3` `m4` `m7` `m23` `m33`; with an `f` those that calculate with `f32` themselves, `m7d` also with `num`. For RISC-V `rv32imac` and the like |
| `flash` `ram` | How much, and where. Without `flash` the program is loaded into the RAM |
| `stack` | 2 KB, unless you say otherwise |
| `irqs` | How many interrupts there are |
| `clock` | How often the processor ticks in a second when it starts, as in `16M` |
| `mtime` | The same for the clock of a RISC-V |
| `out` | Where text goes: `rtt`, `semihosting` or `none`, see [Text](#text) |
| `fail` | What comes after a failure: `halt` or `restart` |
| `handler` | How much memory an interrupt handler may use, 256 bytes unless you say otherwise |

In a directory with a program, `o5s.ini` says it once and for all. `o5s build` then
builds for the chip, and `o5s build --chip none` for this machine:

```ini
[chip]
name = pico
stack = 4K
```

The end of the name after `-o` decides what is made: `.uf2` for boards that look
like a disk, `.hex` and `.bin` for the tools of the makers, `.elf` for debuggers. An
`.elf` is always there as well. `--debug` puts the names and lines of the C code in it.

## On this machine first

`o5s run` and `o5s test` work as always. There a register is plain memory, `Mcu.fire`
calls a handler, and `Mcu.wait` waits. So what a program works out, and what it does
with its registers, can be tested without the chip:

```o5s
con Mcu = @("std.mcu");
con Duty = Mcu.Reg { 0x4005_0014 };
fun dim(percent: int) { Duty.put(percent * 65535 ~/ 100); }

tst "dim" { dim(50); asr Duty.get() == 32767; }
dim(100);
Io.out("{Duty.get():x}"); // => ffff
```

`@chip`, `@cpu` and `@os` are texts that are known while compiling. An `if` or `jmp`
that asks for one only looks at the branch that fits; the others need not even
compile:

```o5s
fun light(on: bool) {
    if @chip == "rp2040" { give_to_pin(25, on); }
    el { Io.out(on ? "on" : "off"); }
}
light(tru); // => on
```

`@chip` is the last of the names in `o5s chips`, so `rp2040` for `pico`, or `cpu` for
one that has none. It is an empty text on a computer. `@cpu` is `arm` or `riscv32`.

## std.mcu

| Registers | |
| :--- | :--- |
| `Reg { address }` | One of 32 bits. `Reg8` and `Reg16` are for those that are smaller |
| `r.get()` `r.put(v)` | One instruction each, never left out and never moved |
| `r.set(bits)` `r.clear(bits)` `r.flip(bits)` | Changes some bits; the others stay |
| `r.has(bits)` | Whether all of these are 1 |
| `r.wait(bits, on = tru)` | Waits until they are, or until all are 0 |
| `r.next(n)` | The register `n` places further on |
| `r.field(from, n = 1)` | `n` bits that belong together, with `get()` and `put(v)` |

| Interrupts | |
| :--- | :--- |
| `on(n, f)` `off(n)` | Calls `f` at each interrupt `n`. The first one of a peripheral is 0 |
| `fire(n)` | Makes one happen |
| `alone(f)` | Runs `f` without any in between |
| `sleep()` | Lets the processor rest until something happens |

| Time | |
| :--- | :--- |
| `ms()` `us()` | Since the first of these calls |
| `wait(ms)` | Rests; handlers run meanwhile |
| `clock(hz)` | Says that the program has changed the speed of the processor |

| The rest | |
| :--- | :--- |
| `out(f)` | Sends text byte by byte to `f`, such as to a serial port |
| `on_fail(f)` | Runs before a failure stops the chip, to turn off a motor or a heater |
| `restart()` | Starts the chip again |
| `Ring[u8].of(64)` | A queue between a handler and the program, without a lock: `push(x)` gives `fls` when it is full, `len()`, `pop()` |

Registers cost nothing: `con Out = Mcu.Reg { 0x4001_0C0C };` takes no memory, and
`Out.set(1 << 5)` becomes the three instructions that one would write by hand.

## Interrupts

```o5s
con Mcu = @("std.mcu");
sta ticks: u32 = 0;
con Keys = Mcu.Ring[u8].of(16);
Mcu.on(7, fun() { ticks += 1; Keys.push(65); });

lop 0..3 { Mcu.fire(7); }
Io.out("{ticks} {Keys.len()} {Keys.pop()}"); // => 3 3 65
```

A handler may come at any moment, so there are rules, and the chip checks them:

- It can change numbers and `Ring`s. Texts, lists and structs that it makes are gone
  when it returns, and to keep one is a failure. It has some memory of its own for
  them, see `handler`.
- It cannot wait, as the time stands still in it.
- No other one runs meanwhile.

The program sees at once what a handler has changed, also numbers of 64 bits, which
take more than one step, and `ticks += 1` in the program is never torn apart. When
several of them have to fit together, use `Mcu.alone`.

An interrupt that nobody handles is a failure with its number.

## Memory

The RAM has the stack first, then the variables, and all the rest is for objects.
`o5s build` says how much of the flash and the RAM is taken.

- A constant that nobody changes stays in the flash: texts, and also lists, arrays
  and structs in a `con`, such as a font or a table of sines.
- Each round of an endless `lop` gives back what it used, as if there were a
  [`mem`](language-guide.md#memory) around it. Loops that end sooner or later do not;
  put one there yourself if they run long.
- When there is no more, the program ends with `out of memory`, and with `stack
  overflow` when calls go too deep. Neither writes over something else.

An `int` has 64 bits, which takes a chip two or more steps. The compiler goes through
the whole program and keeps what never gets that large in 32: counters, indexes,
lengths and all that is worked out from small numbers. For one that only you know to be
small, such as a counter that runs for years, say so with
[`i32`, `u32` and the like](language-guide.md#numbers). Use `f32` instead of `num`: few
chips calculate with `num` by themselves. `std.mat` gives an `f32` for an `f32`.

## Text

`Io.out` works, and so do the messages of failures, with their file and line.

| | |
| :--- | :--- |
| `out=rtt` | The usual one. A debugger reads the text from the memory while the program runs, in the format of Segger's RTT, which `probe-rs` and OpenOCD know. Without a debugger it is lost, and nothing waits for it |
| `out=semihosting` | The debugger stops the program for each text. For QEMU, and only with a debugger: without one the program stands still |
| `out=none` | Nothing, unless there is a `Mcu.out` |

`Mcu.out` sends it anywhere else:

```text
con Data = Mcu.Reg { 0x4000_C000 };
con Full = Mcu.Reg { 0x4000_C018 };
Mcu.out(fun(b) { Full.wait(1 << 5, fls); Data.put(b); });
```

## Failures

What stops a program elsewhere stops it here: a number that is too large, a place
that a list does not have, a `nul`. The message goes out, what `Mcu.on_fail` got runs,
and then the chip stands still, or starts again with `fail=restart`. A wrong address,
or a peripheral that has not been switched on, ends the same way.

## What there is

The whole language but for tasks, and the modules that only compute: `std.mat`
`std.vec` `std.bit` `std.big` `std.rng` `std.nos` `std.hsh` `std.col` `std.txt` `std.chr`
`std.rex` `std.jsn` `std.csv` `std.ini` `std.tom` `std.xml` `std.enc` `std.bin` `std.zip`
`std.ver`, and `std.io` for text. Files, the network, tasks and the terminal need a
system, and the compiler says so.

C code comes in with [`ext "file.c";`](embedding.md), a library for the chip with
`ext "driver.a" fun`, and single instructions with `asm fun`, in the language of the
chip's assembler:

```text
asm fun reverse(x: u32): u32 => "rev r0, r0\nbx lr";
```

## How sure this is

`bin/o5s run tests/chip.o5s bin/o5s` builds programs for five chips and runs them in
QEMU: a Cortex-M0, M3, M4 with `f32`, M7 with `num` and a RISC-V. What they print has to
be the same as on a computer, failures too. What QEMU does not have is not tested:
the start of a RP2040 and RP2350, the clock of the nRF52, and most chips in the
list, whose numbers come from their data sheets.

A program starts at the speed that the chip has by itself, which can be slow: a
RP2040 has some 6 MHz until the program starts its crystal. The time in `Mcu.ms` is as
exact as that, until `Mcu.clock` says better.
