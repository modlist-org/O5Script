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
| Go to definition | Also into `std`, and through `con Txt = @("std.txt")` to the file. *Go to declaration* stops at that line |
| Completion | Fields and methods after a `.`, names, types, and the paths in `@("")` |
| Parameters | Those of the function around the cursor, and which one is next |
| Outline | Functions, structs with their fields and methods, enums, constants, tests |
| Format | What `o5s fmt` does. A file with a mistake in it stays as it is |
| References | In all files of the project, and in this file while the cursor is on a name |
| Rename | In all files of the project |

The project is the directory that the editor names, and every `.o5s` file below it.
What is hidden is left out, and so are `node_modules`, `bin` and `obj`. Of a very
large one it looks into 2000 directories.

A rename is tried first. When the program would no longer mean the same, for
example because the new name is taken, the server refuses it and says why. It also
does when a file that uses the declaration has mistakes, since a place could be
missed there.

Files of `std` are inside of `o5s`. To show them, the server writes them to
`~/.cache/o5s/std`, or below `$XDG_CACHE_HOME`, as files that cannot be changed;
on Windows, to `%LOCALAPPDATA%\o5s\std`.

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
and `ctrl-]` goes to its definition. To format at each save:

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

Zed takes a new language only from an extension with a Tree-sitter grammar, and
there is none for O5Script yet. Settings alone cannot start the server there.

## Other editors

Any editor that can start a language server needs three things: the command
`o5s lsp`, files that end in `.o5s`, and the directory of the project. The flag
`--stdio`, which some editors add, changes nothing.

An editor without that can use `o5s check --json` and `o5s fmt -`, see
[Command line](cli.md#check).

## What it does not do

- It has no semantic colours, no search for names in the whole project, no quick
  fixes, and completion does not add an `@("...")` for you.
- In a function whose parameters have no types, and that nothing calls, the types
  are not known: there is no completion after a `.`, and no rename of what
  could be meant there.
- Changes that another program makes to closed files count once the editor tells
  the server, or with the next change in the editor.
