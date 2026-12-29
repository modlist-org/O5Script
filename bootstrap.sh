#!/bin/sh
# Builds bin/o5s. bootstrap/o5.c is the compiler as C, made by itself: it
# compiles the sources in compiler/, and the result compiles them once more.
# Both have to write the same C. Only the last one is worth the time that it
# takes to make a fast program of it, and that `o5s build` does. `--checked`: a
# compiler rather fails than goes on with a number that has wrapped around.
#
#   ./bootstrap.sh          build
#   ./bootstrap.sh --seed   build, then update bootstrap/o5.c
#   ./bootstrap.sh --libs   build, then the libraries that src/O5Script ships,
#                           with zig: they run on any Linux from glibc 2.17 on
set -e
cd "$(dirname "$0")"
exe=
libs="-lm -pthread -ldl"
# Windows, in the shell of Git or MSYS2. MinGW itself has no `cc`.
case "$(uname)" in MINGW*|MSYS*)
    CC="${CC:-gcc}"
    exe=.exe
    libs="-static -Wl,--stack=8388608 -lws2_32" ;;
esac
cc="${CC:-cc} -std=gnu11 -w -fno-math-errno -fno-trapping-math -ffp-contract=off"
to_c="build compiler/main.o5s --checked --emit c --rt compiler/rt.c -o"
export CLICOLOR_FORCE= FORCE_COLOR=
mkdir -p bin/tmp
stage() { $cc -O0 -o "bin/tmp/$1$exe" "$2" $libs; }
writes() { "bin/tmp/$1$exe" $to_c "$2" 2> bin/tmp/log || { cat bin/tmp/log >&2; exit 1; }; }
stage seed bootstrap/o5.c
writes seed bin/tmp/a.c
stage a bin/tmp/a.c
writes a bin/tmp/b.c
if ! cmp -s bin/tmp/a.c bin/tmp/b.c; then
    # The seed is older than the sources: one more round settles it.
    stage b bin/tmp/b.c
    writes b bin/tmp/c.c
    cmp bin/tmp/b.c bin/tmp/c.c || { echo "the compiler does not reproduce itself" >&2; exit 1; }
    mv bin/tmp/b$exe bin/tmp/a$exe
fi
# Less code, and for a compiler just as fast; not every C compiler knows all of these.
tight="-freorder-blocks-algorithm=simple -fno-partial-inlining -fno-shrink-wrap-separate"
echo "int x;" > bin/tmp/x.c
${CC:-cc} $tight -c -o bin/tmp/x.o bin/tmp/x.c 2> bin/tmp/log || tight=
bin/tmp/a$exe build compiler/main.o5s --checked --cc "${CC:-cc} $tight" -o bin/tmp/o5s$exe 2> bin/tmp/log || { cat bin/tmp/log >&2; exit 1; }
mv bin/tmp/o5s$exe bin/o5s$exe
if [ "$1" = "--seed" ]; then cp bin/tmp/b.c bootstrap/o5.c; fi
rm -r bin/tmp
echo "bin/o5s"
if [ "$1" = "--libs" ]; then
    to=src/O5Script/runtimes
    # x86-64-v2 is what the JIT needs anyway: every processor since 2009.
    bin/o5s build compiler/embed.o5s --checked --lib --cc "zig cc -target x86_64-linux-gnu.2.17 -mcpu=x86_64_v2 -Wl,-soname,libo5script.so" -o $to/libo5script.so
    bin/o5s build compiler/embed.o5s --checked --lib --cc "zig cc -target x86_64-windows-gnu -mcpu=x86_64_v2 -Wl,--out-implib=$to/libo5script.lib" -o $to/libo5script.dll
    ls -l $to
fi
