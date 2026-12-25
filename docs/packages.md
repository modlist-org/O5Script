# Packages

[Index](README.md) · Previous: [Command line](cli.md) · Next: [Editors](editors.md)

A package is a git repository with a file `lib.o5s`. There is no registry and no
account: its address is its name for the whole world. `git` has to be installed.

## Use one

```sh
o5s add https://github.com/ada/vec          # the newest version
o5s add https://github.com/ada/vec@1.2.0    # or this one
```

Then `@("vec")` is its `lib.o5s`, and `@("vec.shape")` its `shape.o5s`, or
`@("vec.geo.shape")` its `geo/shape.o5s`:

```text
con Vec = @("vec");
con Shape = @("vec.shape");
```

| Command | |
| :--- | :--- |
| `o5s add <url>[@version]` | Brings in a package, or another version of one that is there. Without a version it is the newest, and the newest commit if the repository has none |
| `o5s remove <name>` | Takes it out, with everything that only it needed |
| `o5s fetch` | Gets what is missing, exactly as `o5s.lock` says: for a new clone of your program |
| `o5s update [name]` | Takes the newest versions with the same first number, of one package or of all that you have added |

Only these four use the network. `o5s run`, `build`, `check` and `test` say so when
a package is missing.

An address starts with `https://`, `ssh://`, `git@` or `file://`. For a private
repository git has to know your password or key already: nothing here asks for it.
If `git ls-remote <url>` works without a question, so does `o5s add`.

## The files

`o5s.ini`, beside `main.o5s`, says what the program needs. You can edit it, and
`o5s fetch` does the rest. A program without packages has no such file.

```ini
[needs]
vec = https://github.com/ada/vec 1.2.0
```

Behind the address is a version or a whole commit. The name on the left is the one
in `@("...")`: small letters, digits, `_` and `-`.

`o5s.lock` keeps the commit of every package, also of those that your packages
need. Put both files into git, and everybody gets the same sources.

`.o5s/` holds the sources, one directory for each package. It stays out of git;
`o5s add` puts it into `.gitignore`. A mistake in a package is shown with its path
in there, so you can open it. Do not change anything in it: that is lost with the
next version.

## Which version

A version is a git tag like `1.2.0` or `v1.2.0`. Others are ignored, and so are test
versions like `2.0.0-rc.1`, unless you name one or there is nothing else.

A package can need packages too. Of each one there is one version for the whole
program: the highest that anybody asks for. If you ask for `shape` 1.1.0 and `vec`
asks for 1.3.0, both get 1.3.0. Nobody gets 1.4.0, even if it exists, until someone
asks for it.

A new first number means that something has changed that others may rely on. So 1.3.0
and 2.0.0 cannot stand for each other, and `o5s` says who asks for what:

```text
o5s: `o5s.ini` needs `shape` 2.0.0, but `vec` needs 1.3.0, and these do not go together; a commit or a directory for `shape` in `o5s.ini` decides it for all
```

As it says, you have the last word. A commit or a directory in the `o5s.ini` of the
program counts for all packages, whatever they ask for.

## Work on both at once

Give a directory without a version, and it is used as it is, with every change that
you make there:

```sh
o5s add ../vec
```

When you are done, `o5s remove vec` and add its address. With a version, as in
`../vec@1.2.0`, the directory is a git repository like any other.

## Make one

1. Put a `lib.o5s` into a git repository. What is `pub` in there is what others can
   use.
2. If it needs packages itself, `o5s add` works there too.
3. Give it a version, and push that:

```sh
git tag 1.0.0
git push origin 1.0.0
```

```o5s
// lib.o5s
pub fun lerp(a: num, b: num, t: num): num => a + (b - a) * t;

tst "in the middle" { asr lerp(0, 10, 0.5) == 5; }
```

The last part of the address is its name, without `.git` at the end. Files of a
package import each other with paths, as in `@("shape.o5s")`, and cannot reach
anything outside of their package. Leave a tag where it is: those who have it in
their lock stay with the old commit.

## What is trusted

**A package is a program of someone else.** Once you run yours, the package can do all
that you can: read files, open connections, start programs. With `ext "file.c";` it
can bring C code. Look at what you add, and at what that needs: `o5s.lock` names all
of it.

What you can rely on:

- `o5s.lock` names commits, and a commit cannot change. Whoever takes over a
  repository, or moves a tag, reaches you only after your next `o5s add` or
  `o5s update`.
- Getting a package runs nothing of it: no hooks, no filters, no build steps. Its
  submodules are left out, and a symbolic link becomes a small file with the name
  that it leads to.
- Addresses that make git start other programs, such as `ext::`, are refused, and so
  are `http://` and `git://`, where anybody on the way could change the sources.
- While the program is compiled, no file of a package can import or embed anything
  from outside of it.
- A package is either there as a whole or not at all, also when `o5s` is stopped in
  the middle. Two at once in the same directory wait for each other.
- Passwords do not belong into `o5s.ini`, and an address with one is refused.

`o5s` does not look whether someone has changed the files in `.o5s/` afterwards.
Remove the directory and run `o5s fetch` if you want to be sure.
