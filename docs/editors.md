# Editors

[Index](README.md) · Previous: [Packages](packages.md) · Next: [Embedding](embedding.md)

`o5s lsp` is a language server: an editor starts it and talks to it over its
standard input and output, in the
[Language Server Protocol](https://microsoft.github.io/language-server-protocol/).
It is part of `o5s`, so there is nothing else to install.

## What it does

| | |
| :--- | :--- |
| Mistakes | While you type, in every open file, also in text that is not saved. The other place that a mistake has to do with comes along |
| Hover | The declaration of a name, its type, and the comment above it |
| Colours | What each word is: a module, a struct, an enum, a variant, a field, a parameter and so on, which a grammar can only guess. See [Colours](#colours) |
| Go to definition | Also into `std`, and through `con Txt = @("std.txt")` to the file. *Go to declaration* stops at that line |
| Go to type | To the struct, enum or interface of a value |
| Go to implementations | All types that can stand for an interface, or all methods that a call through one can reach |
| Calls | Who calls a function, and what it calls, one step after the other |
| Completion | Fields and methods after a `.` and a `$`, names, types, and the paths in `@("")`. See [Completion](#completion) |
| Parameters | Those of the function around the cursor, and which one is next |
| Quick fixes | For what is wrong at the cursor. See [Quick fixes](#quick-fixes) |
| Hints between the words | The type of a variable that has none written, also in `fn(x) => x` and `lop \|x\|`, what a function gives, and the names of parameters where a call has only `tru` or a number |
| Outline | Functions, structs with their fields and methods, enums, constants, tests |
| Search for names | In all files of the project, saved or not. `gral` finds `grow_all`, and `vec.len` a `len` that belongs to `Vec` |
| Format | What `o5s fmt` does. A file with a mistake in it stays as it is |
| References | In all files of the project, and in this file while the cursor is on a name |
| Rename | In all files of the project |
| Links | A click on the path in `@("lib.o5s")` opens the file |
| Folding and selecting | Blocks, imports and comments can be folded, and a selection grows from a name to its call, its statement and its block |
| Tests | *Run test* above each `tst` |

The project is the directory that the editor names, and every `.o5s` file below it.
What is hidden is left out, and so are `node_modules`, `bin`, `obj` and `target`.
Of a very large one it looks into 2000 directories.

A rename is tried first. When the program would no longer mean the same, for
example because the new name is taken, the server refuses it and says why. It also
does when a file that uses the declaration has mistakes, since a place could be
missed there.

Files of `std` are inside of `o5s`. To show them, the server writes them to
`~/.cache/o5s/std`, or below `$XDG_CACHE_HOME`, as files that cannot be changed;
on Windows, to `%LOCALAPPDATA%\o5s\std`.

### Completion

A name that the file has not brought in yet is offered as well: `Jsn`, or `Shapes`
for a file `shapes.o5s` that has something `pub`. Choosing it also writes
`con Jsn = @("std.jsn");` behind the other imports. `Jsn.` does the same with what
is in the module.

A parameter without a type can be anything. What calls the function says what it
is, or else what the function does with it: behind `t.name` come only types that
have a `name`. When that says nothing either, the list has the members of all
types, and each one tells of which, as in `on str` or `on MyStruct`.

### Quick fixes

| For | |
| :--- | :--- |
| A name that is not there | Import its module, write the module in front, or change it to the one that is meant |
| What nobody uses | Put `@shh` in front, call the parameter `_`, or remove the import |
| A number that may not fit | `u8.wrap(...)` or `u8(...)` around it |
| `==` for a struct without `op ==` | Write `===`, or add `op ==,` to the struct |
| A value of another type | `"{x}"`, `x != 0`, `i32(x)` |
| What may be `nul`, or fail | `?.`, `!`, `try` or `?? {}` |
| Something that is missing | `fn`, `op`, `;`, `,`, the arms of a `jmp`, the methods for an `itf`, `pub` in another file |
| What is written in another way | `slf`, `$x`, `.Red`, `let` for a `con` that changes |

### Colours

They come on top of those of the grammar. VS Code and Neovim show them without a
setting. In Zed they are off until `settings.json` says otherwise, and so are the
lines above the tests and the hints:

```json
{
  "languages": { "O5Script": { "semantic_tokens": "combined" } },
  "code_lens": "on",
  "inlay_hints": { "enabled": true }
}
```

Which colour it is, the theme says, and some have one colour for several things. In
VS Code, this tells modules from types, and parameters from variables:

```json
{
  "editor.semanticTokenColorCustomizations": {
    "rules": { "namespace:o5s": "#d19a66", "parameter:o5s": { "italic": true } }
  }
}
```

## VS Code

The directory `editors/vscode` of this repository is an extension that starts the
server by itself. Choose *Developer: Install Extension from Location...* in the
command palette and pick the directory.

## Neovim

From 0.11 on, in `init.lua`:

```lua
vim.filetype.add({ extension = { o5s = 'o5s' } })
vim.lsp.config('o5s', { cmd = { 'o5s', 'lsp' }, filetypes = { 'o5s' }, root_markers = { 'main.o5s', '.git' } })
vim.lsp.enable('o5s')
```

`K` shows what is under the cursor, `grn` renames it, `grr` lists where it is used
and `ctrl-]` goes to its definition. `gra` shows the quick fixes and
`gri` the implementations. For the hints between the words, call
`vim.lsp.inlay_hint.enable()`. To format at each save:

```lua
vim.api.nvim_create_autocmd('BufWritePre', { pattern = '*.o5s', callback = function() vim.lsp.buf.format() end })
```

## Helix

In `~/.config/helix/languages.toml`:

```toml
[language-server.o5s]
command = "o5s"
args = ["lsp"]

[[language]]
name = "o5s"
scope = "source.o5s"
file-types = ["o5s"]
roots = ["main.o5s"]
comment-tokens = "//"
indent = { tab-width = 4, unit = "    " }
language-servers = ["o5s"]
auto-format = true
```

`hx --health o5s` shows whether Helix finds the server.

## Zed

The directory `editors/zed` of this repository is a Zed extension with a
Tree-sitter grammar that starts `o5s lsp` automatically. Choose *zed: install
dev extension* in the command palette and pick `editors/zed` (see
[editors/zed/README.md](../editors/zed/README.md)). To enable semantic colours,
test lenses and inlay hints in Zed, add the settings shown under
[Colours](#colours) above.

## Other editors

Any editor that can start a language server needs three things: the command
`o5s lsp`, files that end in `.o5s`, and the directory of the project. The flag
`--stdio`, which some editors add, changes nothing.

An editor without that can use `o5s check --json` and `o5s fmt -`, see
[Command line](cli.md#check).

## What it does not do

- Quick fixes are for one mistake each; there is none for a whole file at once, and
  no other changes, such as making a function out of some lines.
- In a function whose parameters have no types, and that nothing calls, the types
  are not known. Completion guesses there, but there are no hints, and no rename
  of what could be meant.
- *Run test* runs the file as it is on the disk. VS Code saves it first; elsewhere
  the server asks for that. Other tests with that name in their own run as well.
- Changes that another program makes to closed files count once the editor tells
  the server, or with the next change in the editor.
