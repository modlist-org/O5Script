# O5Script in editors

| | Colours | Indentation | Mistakes | Completion, renaming, ... |
| :--- | :--- | :--- | :--- | :--- |
| [VS Code](#vs-code) | yes | yes | while typing | yes |
| [Zed](#zed) | yes | yes | while typing | yes |
| [Vim](#vim-and-neovim) | yes | yes, as `o5s fmt` does it | with `:make` | with a plugin for language servers |
| [Neovim](#vim-and-neovim) | yes | yes, as `o5s fmt` does it | while typing | yes |

All of them use the `o5s` on your PATH. What happens while typing comes from its
language server, `o5s lsp`; without that command there are colours, indentation,
snippets, `:make`, and running and testing files. [Colours](#colours) says what is told
apart.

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
- [Snippets](#snippets) have the names of the keywords: `fn`, `stu`, `jmp`, `tst` and so on.
- For good order at each save, put this into the settings:

```json
"[o5s]": { "editor.formatOnSave": true }
```

What the server says is in the output panel, under *O5Script*. In a folder that
you do not trust there are only colours and snippets.

### Snippets

| | |
| :--- | :--- |
| `fn` `fne` `fnv` `asm` | A function, one in one line, one without a name, one in machine instructions |
| `stu` `enm` `itf` | A struct, an enum, an interface |
| `fnm` `$` | In a `stu`: a method, and `$name`, a member of the value itself |
| `op` `opeq` `opshow` | In a `stu`: `op +` and the like, `op ==`, `op show` |
| `opt` | `op Name.+`, for an enum or a type of another file |
| `if` `ifv` `lf` `el` `jmp` | A condition, an `if \|v\|`, and what else there is |
| `lop` `lopi` `lopx` `lopkv` `lopl` | A loop, one over numbers, a list, a map, and one with a label |
| `fail` `panic` | `ret !"why";` and `panic "why";` |
| `wrap` | `u8.wrap(x)`, for `siz`, `i32` and the others too |
| `@shh` `@wrp` | No warnings; numbers wrap around |
| `main` `con` `out` `let` `fin` `mem` `asy` `tst` | A first program, a module, a line of output, and so on |

## Zed

The extension is in `editors/zed`, with a Tree-sitter grammar in
`editors/tree-sitter-o5script`. Open the command palette, choose *zed: install dev extension*
and pick the directory `editors/zed`. Zed builds it, for which it needs Rust from
[rustup](https://rustup.rs). It takes the `o5s` on the PATH, or else `bin/o5s` in the open
folder. [Its page](zed/README.md) tells how to name another one, format at each save, and
change colours.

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
- Vim takes some dark terminals for light ones. `set background=dark` in the `~/.vimrc` makes the
  colours readable there.

The language server in Neovim 0.11 or newer, in `init.lua`:

```lua
vim.lsp.config('o5s', { cmd = { 'o5s', 'lsp' }, filetypes = { 'o5s' }, root_markers = { 'main.o5s', '.git' } })
vim.lsp.enable('o5s')
```

## Colours

Every kind has a scope in VS Code and a group in Vim that no other kind has. Most get the
colour that the theme has for it. Those marked with a dot would look like something else in most
themes, so they have a colour of their own, one for dark and one for light themes.

| | | VS Code | Vim |
| :--- | :--- | :--- | :--- |
| `if` `lop` `ret` `panic` `try` ..., the `!` of `!"why"` | | `keyword.control` | `o5sConditional` `o5sRepeat` `o5sStatement` `o5sFail` |
| `fn` `op` `stu` `let` `pub` `asm` `by` ... | | `storage.type` | `o5sDeclaration` `o5sStorage` |
| `@shh` `@wrp` `@os` `@str("a.txt")` `@("std.io")` | • | `entity.name.function.decorator` | `o5sAttribute` |
| `$name` | • | `variable.other.property.self` | `o5sOwn` |
| `slf` | • | `variable.language.self` | `o5sSelf` |
| The label in `$name: lop` and `out $name` | • | `entity.name.label` | `o5sLabel` |
| `tru` `fls` | • | `constant.language.boolean` | `o5sBoolean` |
| `nul` | • | `constant.language.null` | `o5sNul` |
| `i32` `siz` `f64` `bool` `str` ... | • | `support.type.primitive` | `o5sBasicType` |
| `int` `flo` `num` | • | `support.type.loose` | `o5sLooseType` |
| `Rock`, `Lex.Token` | | `entity.name.type` | `o5sType` |
| `.Red`, `Color.Red` | • | `variable.other.enummember` | `o5sVariant` |
| A function where it is declared | | `entity.name.function` | `o5sFunction` |
| The sign in `op +`, `op ==`, `op []=` | | `entity.name.function.operator` | `o5sSign` |
| A call | | `entity.name.function.call`, `.member`, `.self` | `o5sCall` `o5sMethodCall` `o5sOwnCall` |
| `x.name` | | `variable.other.property` | `o5sMember` |
| `===` `!==` | • | `keyword.operator.identity` | `o5sSame` |
| `??` `?.` | • | `keyword.operator.optional` | `o5sMaybe` |
| `=>` | • | `keyword.operator.arrow` | `o5sArrowSign` |
| `..` `..=` | • | `keyword.operator.range` | `o5sRange` |
| `"text"` | | `string.quoted.double` | `o5sString` |
| `` `text` `` | | `string.quoted.other.raw` | `o5sRaw` |
| `\n` | | `constant.character.escape` | `o5sEscape` |
| The `{` `}` around a value in a text | | `punctuation.definition.template-expression` | `o5sSpecial` |
| `// text` | | `comment.line.double-slash` | `o5sComment` |
| `/// text` | | `comment.line.documentation` | `o5sDocComment` |

An editor does not know what a name stands for. So `A.B` is a type in `x: A.B`, `[]A.B` and
`A.B { }`, and a variant elsewhere.

All scopes end in `.o5s`, and `source.o5s keyword.control` in a rule means those of O5Script.
The extension brings two lists of rules, one for all themes, and one on top of it for those with
`Light` in their name. A list in the settings replaces it. With these two, labels are red, and
the rest is left to the theme:

```json
"editor.tokenColorCustomizations": {
  "textMateRules": [{ "scope": "entity.name.label.o5s", "settings": { "foreground": "#ff0000" } }],
  "[*Light*]": { "textMateRules": [] }
}
```

In Vim, `:hi link` gives a group the colour of another one. In the `~/.vimrc` it stands
behind `syntax on` and `colorscheme`, which would undo it:

```vim
hi link o5sOwn Identifier
```

## Changing the grammars

`editors/test/run.sh` compares what the grammars for VS Code and Vim make of every `.o5s` file
here with the lexer of the compiler, kind by kind, and the indentation of Vim with the files.
`test/hard.o5s` has everything that is hard to get right. A new keyword goes into

- `vscode/syntaxes/o5s.tmLanguage.json` and `vim/syntax/o5s.vim`, at two places in each: the
  list for its colour, and the one of words that can be the name of a field;
- `test/tokens.o5s`, if it is one for control flow;
- `tree-sitter-o5script/grammar.js` and `zed/languages/o5script/highlights.scm`, see
  [the page for Zed](zed/README.md#the-grammar).

The colours of their own are in `vscode/package.json` and at the end of `vim/syntax/o5s.vim`.
