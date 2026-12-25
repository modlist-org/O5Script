#!/bin/sh
# Builds bin/o5s. bootstrap/o5.c is the compiler as C, made by itself: it
# compiles the sources in compiler/, and the result compiles them once more.
# Both have to write the same C.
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
cc="${CC:-cc} -std=gnu11 -O2 -w -fno-math-errno -fno-trapping-math -ffp-contract=off"
to_c="build compiler/main.o5s --emit c --rt compiler/rt.c -o"
export CLICOLOR_FORCE= FORCE_COLOR=
mkdir -p bin/tmp
$cc -o bin/tmp/seed$exe bootstrap/o5.c $libs
bin/tmp/seed$exe $to_c bin/tmp/a.c 2> bin/tmp/log || { cat bin/tmp/log >&2; exit 1; }
$cc -o bin/tmp/a$exe bin/tmp/a.c $libs
bin/tmp/a$exe $to_c bin/tmp/b.c 2> bin/tmp/log || { cat bin/tmp/log >&2; exit 1; }
if ! cmp -s bin/tmp/a.c bin/tmp/b.c; then
    # The seed is older than the sources: one more round settles it.
    $cc -o bin/tmp/b$exe bin/tmp/b.c $libs
    bin/tmp/b$exe $to_c bin/tmp/c.c 2> bin/tmp/log || { cat bin/tmp/log >&2; exit 1; }
    cmp bin/tmp/b.c bin/tmp/c.c || { echo "the compiler does not reproduce itself" >&2; exit 1; }
    mv bin/tmp/b$exe bin/tmp/a$exe
fi
mv bin/tmp/a$exe bin/o5s$exe
if [ "$1" = "--seed" ]; then cp bin/tmp/b.c bootstrap/o5.c; fi
rm -r bin/tmp
echo "bin/o5s"
if [ "$1" = "--libs" ]; then
    to=src/O5Script/runtimes
    # x86-64-v2 is what the JIT needs anyway: every processor since 2009.
    bin/o5s build compiler/embed.o5s --lib --cc "zig cc -target x86_64-linux-gnu.2.17 -mcpu=x86_64_v2 -Wl,-soname,libo5script.so" -o $to/libo5script.so
    bin/o5s build compiler/embed.o5s --lib --cc "zig cc -target x86_64-windows-gnu -mcpu=x86_64_v2 -Wl,--out-implib=$to/libo5script.lib" -o $to/libo5script.dll
    ls -l $to
fi
