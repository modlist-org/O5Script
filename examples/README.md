# Examples

Programs to run, read and change. Each one is a single file, and the comment at
its head says what it can do. Start one with `o5s examples/life.o5s`, and run its
tests with `o5s test examples/life.o5s`.

| | | Start it with |
| :--- | :--- | :--- |
| [blink](blink.o5s) | Morse code with the light of a small board, or here | `o5s build blink.o5s --chip pico` |
| [calc](calc.o5s) | A calculator with variables: tokens, a parser, a tree | `o5s calc.o5s "2 ^ 10 / 3"` |
| [chat](chat.o5s) | A chat with a server and clients, one task for each guest | `o5s chat.o5s serve`, then `o5s chat.o5s Ada` |
| [chip8](chip8.o5s) | A small computer from 1977 that runs old games | `o5s chip8.o5s` |
| [dig](dig.o5s) | A game: gems, stones that fall, and bats | `o5s dig.o5s` |
| [donut](donut.o5s) | A donut that turns | `o5s donut.o5s` |
| [fetch](fetch.o5s) | Asks many addresses at once, with a progress line | `o5s fetch.o5s example.com` |
| [grep](grep.o5s) | Searches whole directories, on all processors | `o5s grep.o5s "fn \w+" std` |
| [life](life.o5s) | Conway's Game of Life | `o5s life.o5s gun` |
| [mandel](mandel.o5s) | A flight into the Mandelbrot set | `o5s mandel.o5s` |
| [maze](maze.o5s) | Digs a maze and finds the way through | `o5s maze.o5s` |
| [notes](notes.o5s) | Notes in the browser: a server, a page and a file | `o5s notes.o5s` |
| [ray](ray.o5s) | A ray tracer with shadows and mirrors | `o5s ray.o5s -o balls.ppm` |
| [spaceship](spaceship.o5s) | A game in 1.7 KB: rocks that break in two, shots, sound. Linux on x86-64 | `o5s build spaceship.o5s --bare --small --squeeze`, then `./spaceship` |
| [sprite](sprite.o5s) | Turns a small picture into text for the sprites of a game | `o5s sprite.o5s ship.png` |
| [todo](todo.o5s) | A list of things to do, kept as JSON | `o5s todo.o5s add buy tea -d friday` |

Those that move end with `q`, chip8 and dig with escape, and spaceship when its window is
closed. Shorter programs with what they print are in
[docs/examples.md](../docs/examples.md).
