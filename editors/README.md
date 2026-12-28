# O5Script in editors

| | Colours | Indentation | Mistakes | Completion, renaming, ... |
| :--- | :--- | :--- | :--- | :--- |
| [VS Code](#vs-code) | yes | yes | while typing | yes |
| [Vim](#vim-and-neovim) | yes | yes, as `o5s fmt` does it | with `:make` | with a plugin for language servers |
| [Neovim](#vim-and-neovim) | yes | yes, as `o5s fmt` does it | while typing | yes |

All of them use the `o5s` on your PATH. What happens while typing comes from its
language server, `o5s lsp`; without that command there are colours, indentation,
snippets, `:make`, and running and testing files.

## VS Code

Nothing has to be built. Open the command palette, choose *Developer: Install
Extension from Location...* and pick the directory `editors/vscode`. It stays
where it is, so an update of this repository updates the extension too.

For a file to pass on, `vsce package` in `editors/vscode` makes a `.vsix`, and
`code --install-extension o5script-0.6.0.vsix` installs that.

- *O5Script: Run This File* and *Test This File* are in the command palette and
  behind the ▷ at the top right of a file.
- The setting `o5s.path` names another `o5s`, such as `bin/o5s` in the open
  folder.
- Snippets have the names of the keywords: `fn`, `stu`, `jmp`, `tst` and so on.
  `fne` is a function in one line, `fnv` one without a name, `ifv` an `if |v|`,
  `lopi`, `lopx` and `lopkv` are loops over numbers, lists and maps.
- For good order at each save, put this into the settings:

```json
"[o5s]": { "editor.formatOnSave": true }
```

What the server says is in the output panel, under *O5Script*. In a folder that
you do not trust there are only colours and snippets.

## Vim and Neovim

As a package, from this repository:

```sh
# Vim
mkdir -p ~/.vim/pack/o5s/start
ln -s "$PWD/editors/vim" ~/.vim/pack/o5s/start/o5s

# Neovim
mkdir -p ~/.local/share/nvim/site/pack/o5s/start
ln -s "$PWD/editors/vim" ~/.local/share/nvim/site/pack/o5s/start/o5s
```

Vim needs these lines in its `~/.vimrc`, Neovim does so by itself:

```vim
filetype plugin indent on
syntax on
```

- `:make` checks the file and fills the quickfix list; `:cnext` goes on.
- `gg=G` indents the whole file. `:%!o5s fmt -` also puts the spaces in order; if
  the file has a mistake, `u` brings it back.
- `:setlocal foldmethod=syntax` folds blocks.

The language server in Neovim 0.11 or newer, in `init.lua`:

```lua
vim.lsp.config('o5s', { cmd = { 'o5s', 'lsp' }, filetypes = { 'o5s' }, root_markers = { 'main.o5s', '.git' } })
vim.lsp.enable('o5s')
```

## Changing the grammars

`editors/test/run.sh` compares what both grammars make of every `.o5s` file here
with the lexer of the compiler, and the indentation of Vim with the files. A new
keyword goes into `vscode/syntaxes/o5s.tmLanguage.json` and `vim/syntax/o5s.vim`,
at two places in each: the list for its colour, and the one of words that can be
the name of a field. `test/hard.o5s` has everything that is hard to get right.
