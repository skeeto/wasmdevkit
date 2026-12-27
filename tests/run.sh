#!/bin/sh
# Build the test corpus for every target and library variant, run it, and
# inspect the binaries. WASI commands run under both wasm-run (Swashm) and
# Wasmtime; exported functions run under Wasmtime. Prints each check, then exits non-zero
# if any failed. Expects the wasmdevkit commands on PATH.
set -u
src=$(cd "$(dirname "$0")" && pwd)
bin=$(dirname "$(command -v wasm32-wasip1-cc)")
sysroot=$bin/../share/wasi-sysroot
work=$(mktemp -d)
cd "$work"
failed=0
run="wasmtime run -W exceptions=y"

fail() {
    echo "FAIL: $*"
    failed=$((failed + 1))
}

# build OUTPUT COMMAND...
build() {
    out=$1
    shift
    if "$@" -o "$out"; then
        echo "ok: $* -o $out"
    else
        fail "$* -o $out"
    fi
}

# expect WANT COMMAND...: standard output must equal WANT
expect() {
    want=$1
    shift
    if got=$("$@"); then
        if [ "$got" = "$want" ]; then
            echo "ok: $* => $got"
        else
            fail "$*: got '$got', want '$want'"
        fi
    else
        fail "$*: exit status $?"
    fi
}

# wasi WANT FILE.wasm [ARG]...: run a WASI command under both runtimes
wasi() {
    want=$1
    shift
    expect "$want" wasm-run "$@"
    expect "$want" $run "$@"
}

# status WANT COMMAND...: the exit status must equal WANT
status() {
    want=$1
    shift
    "$@" >/dev/null 2>&1
    got=$?
    if [ $got -eq "$want" ]; then
        echo "ok: $* exits $got"
    else
        fail "$*: exit status $got, want $want"
    fi
}

# smaller A B: file A must be no larger than file B
smaller() {
    a=$(wc -c <"$1")
    b=$(wc -c <"$2")
    if [ "$a" -le "$b" ]; then
        echo "ok: $1 ($a) <= $2 ($b)"
    else
        fail "$1 ($a) > $2 ($b)"
    fi
}

# present PATTERN COMMAND... / absent PATTERN COMMAND...: grep -E the
# command's standard output and standard error. For absent, the command must
# also succeed.
present() {
    pattern=$1
    shift
    if "$@" 2>&1 | grep -E -q -- "$pattern"; then
        echo "ok: $* has '$pattern'"
    else
        fail "$*: no '$pattern'"
    fi
}
absent() {
    pattern=$1
    shift
    if ! "$@" >absent.log 2>&1; then
        fail "$*: exit status not 0"
    elif grep -E -q -- "$pattern" absent.log; then
        fail "$*: has '$pattern'"
    else
        echo "ok: $* lacks '$pattern'"
    fi
}

# Driver: configuration files, libraries, and startup files
present 'Configuration file: .*/wasm32-unknown-wasip1\.cfg' \
    wasm32-wasip1-cc -### -c "$src/hello.c"
present 'Configuration file: .*/wasm32-unknown-wasip1-clang\+\+\.cfg' \
    wasm32-wasip1-c++ -### -c "$src/exceptions.cpp"
present 'Configuration file: .*/wasm32\.cfg' \
    wasm32-cc -### -c "$src/freestanding.c"
present 'Configuration file: .*/wasm64-clang\+\+\.cfg' \
    wasm64-c++ -### -c "$src/freestanding.cpp"
present '"-lunwind"' wasm32-wasip1-c++ -### "$src/exceptions.cpp"
present 'wasm32-wasip1/eh"' wasm32-wasip1-c++ -### "$src/exceptions.cpp"
present 'wasm32-wasip1/noeh"' \
    wasm32-wasip1-c++ -fno-exceptions -### "$src/noexcept.cpp"
absent '"-lunwind"' wasm32-wasip1-c++ -fno-exceptions -### "$src/noexcept.cpp"
absent 'crt1|"-lc"' wasm32-cc -### "$src/freestanding.c"

# LTO level from -O, with -Os and -Oz at 1; -Wl,--lto-O comes later and wins
for o in 0:0 1:1 2:2 3:3 s:1 z:1 g:1 fast:3; do
    present "\"--lto-O${o#*:}\"" wasm32-wasip1-cc -O${o%:*} -flto -### "$src/hello.c"
done
present '"--lto-O1".*"--lto-O3"' \
    wasm32-wasip1-cc -Os -flto -Wl,--lto-O3 -### "$src/hello.c"
absent 'lto-O' wasm32-wasip1-cc -O2 -### "$src/hello.c"
absent 'lto-O' wasm32-wasip1-cc -flto -### "$src/hello.c"

# wasm-opt: clang runs it after an optimized link, at a level that it has,
# but not with -g, -Og or -r, unless told to with --wasm-opt
for o in -O1:1 -O2:2 -O3:3 -O03:3 -O4:3 -O5:3 -Ofast:3 -Os:s -Oz:z \
         "-Og -O2:2" "-Og --wasm-opt:1" "-O2 -g0:2" "-O2 -g -g0:2" \
         "-O2 -g -ggdb0:2" "-O2 -g -s:2" "-O2 -g -Wl,-s:2" \
         "-O2 -g -Wl,--strip-debug:2"; do
    present "wasm-opt\".* \"-O${o##*:}\" \"--strip-dwarf\"" \
        wasm32-wasip1-cc ${o%:*} -### "$src/hello.c"
done
present 'wasm-opt".* "-O2" "-g"' \
    wasm32-wasip1-cc -O2 -g --wasm-opt -### "$src/hello.c"
for o in "" -O0 -g -Og "-O2 -g" "-Os -ggdb" "-O2 -g0 -g1" "-O2 -gdwarf-5" \
         "-Og -g" "-O2 -r" "-O2 --no-wasm-opt"; do
    absent 'wasm-opt"' wasm32-wasip1-cc $o -### "$src/hello.c"
done

# Freestanding modules
for arch in wasm32 wasm64; do
    flags=
    if [ $arch = wasm64 ]; then
        flags="-W memory64=y"
    fi
    build fs-$arch.wasm $arch-cc -O2 "$src/freestanding.c"
    expect 1 $run $flags --invoke mulhi fs-$arch.wasm 4294967296 4294967296
    expect 142857143 $run $flags --invoke quot fs-$arch.wasm 1000000007 7
    expect -128 $run $flags --invoke copy fs-$arch.wasm 3
    absent 'Type: IMPORT' llvm-readobj --sections fs-$arch.wasm
    build fscxx-$arch.wasm $arch-c++ -O2 "$src/freestanding.cpp"
    expect 32 $run $flags --invoke area fscxx-$arch.wasm 4
    build fsdbg-$arch.wasm $arch-cc -O2 -g "$src/freestanding.c"
    present 'freestanding\.c:8' llvm-objdump -d -l fsdbg-$arch.wasm
done

# WASI programs, unoptimized, optimized, and with LTO
for opt in -O0 -O2 "-O2 -flto"; do
    v=$(echo "$opt" | tr -d ' -')
    build hello-$v.wasm wasm32-wasip1-cc $opt "$src/hello.c"
    wasi "hello, wasi" hello-$v.wasm
    build reactor-$v.wasm \
        wasm32-wasip1-cc $opt -mexec-model=reactor "$src/reactor.c"
    expect 42 $run --invoke check reactor-$v.wasm 40
    build setjmp-$v.wasm wasm32-wasip1-cc $opt "$src/setjmp.c"
    wasi "longjmp 3" setjmp-$v.wasm
    build eh-$v.wasm wasm32-wasip1-c++ $opt "$src/exceptions.cpp"
    wasi "caught depth 5" eh-$v.wasm
    build noeh-$v.wasm \
        wasm32-wasip1-c++ $opt -fno-exceptions "$src/noexcept.cpp"
    wasi 012 noeh-$v.wasm

    # Exceptions and setjmp use exnref, never the legacy instructions
    for f in setjmp eh; do
        present '\btry_table\b' llvm-objdump -d $f-$v.wasm
        absent '\b(try|delegate|rethrow)\b' llvm-objdump -d $f-$v.wasm
    done
    absent '\b(try_table|throw|throw_ref)\b' llvm-objdump -d noeh-$v.wasm
    absent 'Type: TAG' llvm-readobj --sections noeh-$v.wasm
done

# Ordinary and LTO objects, each linked without and with -flto
for c in "" -flto; do
    build mixed$c.o wasm32-wasip1-c++ -O2 $c -c "$src/exceptions.cpp"
    for l in "" -flto; do
        build mixed$c-link$l.wasm wasm32-wasip1-c++ -O2 $l mixed$c.o
        wasi "caught depth 5" mixed$c-link$l.wasm
    done
done

# An ordinary object that takes an LTO object's function for a variable is an
# error
echo 'extern int f; int main(void) { return f; }' >use.c
echo 'int f(void) { return 0; }' >def.c
build use.o wasm32-wasip1-cc -O2 -c use.c
build def.o wasm32-wasip1-cc -O2 -flto -c def.c
present 'symbol type mismatch: f' wasm32-wasip1-cc -O2 -flto use.o def.o

# -Os -flto is no larger than -Os
build iostream-Os.wasm wasm32-wasip1-c++ -Os "$src/iostream.cpp"
build iostream-Oslto.wasm wasm32-wasip1-c++ -Os -flto "$src/iostream.cpp"
smaller iostream-Oslto.wasm iostream-Os.wasm
wasi "hello world
caught" iostream-Oslto.wasm

# Optimized links work at every level, and when stripped, which must leave
# wasm-opt the module's features
for opt in -Og "-Og --wasm-opt" -O4 -O5 -Ofast "-O2 -g -s"; do
    v=$(echo "$opt" | tr -d ' -')
    build eh-$v.wasm wasm32-wasip1-c++ $opt "$src/exceptions.cpp"
    wasi "caught depth 5" eh-$v.wasm
done

# So does an object made by a partial link
build partial.o wasm32-wasip1-cc -O2 -r -nostdlib "$src/hello.c"
build partial.wasm wasm32-wasip1-cc -O2 partial.o
wasi "hello, wasi" partial.wasm

# Debug info survives optimized links, and it fits the code: the backtrace
# of a trap has the right line
for opt in -O0 -Og -O2 -Os "-O2 -flto" "-O2 -gdwarf-5" "-O2 --wasm-opt"; do
    v=$(echo "$opt" | tr -d ' -')
    build trap-$v.wasm wasm32-wasip1-cc -g $opt "$src/trap.c"
    present 'trap\.c:7:' env WASMTIME_BACKTRACE_DETAILS=1 $run trap-$v.wasm
done
absent 'reorder-locals' \
    env BINARYEN_PASS_DEBUG=1 wasm-opt -O2 -g -o opt.wasm trap-O2.wasm

# A variable's location ends where another variable takes its local
build locals.wasm wasm32-wasip1-cc -O2 -g "$src/locals.c"
llvm-dwarfdump --name=i --name=old locals.wasm >locals.txt
expect '("i") ok
("old") ok' awk '
    / 0x0 / { lo = substr($1, 2, 10); hi = substr($2, 1, 10); local = $5 }
    /DW_AT_name/ {
        print $2, local==last && lo<end ? "overlaps" : "ok"
        last = local
        end = hi
    }' locals.txt

# Without -g, a link drops the debug info of its inputs, DWARF 5 included
for v in 4 5; do
    build hello-dwarf$v.o wasm32-wasip1-cc -O2 -gdwarf-$v -c "$src/hello.c"
    build hello-dwarf$v.wasm wasm32-wasip1-cc -O2 hello-dwarf$v.o
    wasi "hello, wasi" hello-dwarf$v.wasm
    absent 'debug_' llvm-readobj --sections hello-dwarf$v.wasm
done

# import std
build std.pcm wasm32-wasip1-c++ -std=c++23 -O2 \
    -Wno-reserved-module-identifier -D_WASI_EMULATED_SIGNAL --precompile \
    "$sysroot/share/libc++/v1/std.cppm"
build importstd.wasm wasm32-wasip1-c++ -std=c++23 -O2 \
    -fmodule-file=std=std.pcm "$src/importstd.cpp" std.pcm
wasi "import std 23" importstd.wasm

# wasm-cc is wasm32-wasip1-cc by another name
build wasmcc.wasm wasm-cc -O2 "$src/hello.c"
wasi "hello, wasi" wasmcc.wasm

# So are the names autoconf tries first. Without wasm32-wasip1-gcc it takes
# a native gcc.
build gcc.wasm wasm32-wasip1-gcc -O2 "$src/hello.c"
wasi "hello, wasi" gcc.wasm
build g++.wasm wasm32-wasip1-g++ -O2 "$src/exceptions.cpp"
wasi "caught depth 5" g++.wasm

# wasm-run: files only through mounts, and the program's exit status
build cat.wasm wasm-cc -O2 "$src/cat.c"
echo mounted >input.txt
expect mounted wasm-run -r . cat.wasm input.txt
status 1 wasm-run cat.wasm input.txt
status 2 wasm-run cat.wasm
status 125 wasm-run nonexistent.wasm

# CMake toolchain file, with LTO through INTERPROCEDURAL_OPTIMIZATION
if cmake -G Ninja -S "$src/cmake" -B cmake \
        -DCMAKE_TOOLCHAIN_FILE="$bin/../share/cmake/wasm32-wasip1.cmake" \
        -DCMAKE_BUILD_TYPE=Release \
        -DCMAKE_INTERPROCEDURAL_OPTIMIZATION=ON >cmake.log 2>&1 \
   && cmake --build cmake >>cmake.log 2>&1; then
    echo "ok: cmake build"
else
    cat cmake.log
    fail "cmake build"
fi
present '-flto' cat cmake/build.ninja
if (cd cmake && ctest --output-on-failure) >ctest.log 2>&1; then
    echo "ok: ctest under CMAKE_CROSSCOMPILING_EMULATOR"
else
    cat ctest.log
    fail "ctest"
fi
wasi "hello, wasi" cmake/hello
wasi "caught depth 5" cmake/exceptions
if cmake -G Ninja -S "$src/cmake" -B cmakedbg \
        -DCMAKE_TOOLCHAIN_FILE="$bin/../share/cmake/wasm32-wasip1.cmake" \
        -DCMAKE_BUILD_TYPE=RelWithDebInfo >cmake.log 2>&1 \
   && cmake --build cmakedbg >>cmake.log 2>&1; then
    echo "ok: cmake build, RelWithDebInfo"
else
    cat cmake.log
    fail "cmake build, RelWithDebInfo"
fi
present 'hello\.c:5' llvm-objdump -d -l cmakedbg/hello

if [ $failed -ne 0 ]; then
    echo "$failed checks failed"
    exit 1
fi
echo "all checks passed"
