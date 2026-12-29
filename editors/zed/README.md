# O5Script in Zed

Colours, outline, indentation, matching brackets and Vim's text objects, and from the
language server, `o5s lsp`: mistakes while typing, completion, renaming and formatting.

## Install

Zed builds the extension itself, for which it needs Rust from [rustup](https://rustup.rs).
Open the command palette, choose *zed: install dev extension* and pick the directory
`editors/zed`. The first time takes a while, as Zed also loads a C compiler for the
grammar. When something fails, *zed: open log* says why.

After a change here, use *Rebuild* next to O5Script in *zed: extensions*.

## Which `o5s`

The one on the PATH, else `bin/o5s` in the open folder. Another one goes into the
settings of Zed, or into `.zed/settings.json` of a project:

```json
{
  "lsp": {
    "o5s": { "binary": { "path": "/some/dir/o5s", "arguments": ["lsp"] } }
  }
}
```

The path can start at the open folder, as in `bin/o5s`. `arguments` has to be there: with a
path, Zed starts the program without asking the extension. In a folder that you do not
trust, Zed starts no language server.

For good order at each save:

```json
{ "languages": { "O5Script": { "format_on_save": "on" } } }
```

## Colours

`languages/o5script/highlights.scm` tells more apart than most themes have colours for. What
a theme does not know gets the colour of the part before the last dot. More goes into the
settings:

```json
{
  "theme_overrides": {
    "One Dark": {
      "syntax": {
        "keyword.declaration": { "color": "#74ade8" },
        "variable.special": { "font_style": "italic" }
      }
    }
  }
}
```

## The grammar

It is in `editors/tree-sitter-o5script`, but Zed does not take it from there.
`extension.toml` has three values, and Zed clones `repository` into `grammars/`, checks
out the commit `rev`, and builds the parser in the directory `path` of it. So `rev` has to
be a commit that `repository` has and that contains the grammar. After a rebase or a squash
it is another one.

To change the grammar:

1. Edit `grammar.js`, then run `tree-sitter generate` and `tree-sitter test` next to it.
   The tests for colours use `highlights.scm` from here.
2. Commit that with `src/`, and push.
3. Put the new commit into `rev`, and rebuild the extension.

To try a commit that is not pushed, let `repository` be the clone on your disk, such as
`file:///home/me/O5Script`, and delete `grammars/`: Zed does not reuse a clone of another
address.
