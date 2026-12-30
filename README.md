# wasmdevkit

A portable C and C++ toolchain for WebAssembly for x64 Windows. It builds
freestanding `wasm32` and `wasm64` modules and WASI preview 1 (`wasip1`)
programs from one LLVM toolchain, and targets Wasm 3.0 by default. The
included `wasm-run.exe` is a full Wasm 3.0 interpreter that can run your
WASI programs, and `wasm-debug.exe` is a source-level debugger for them.
Unpack anywhere and put its `bin/` on `PATH`. It also works as an overlay:
unpack it over [w64devkit][] and both toolchains work side by side, because
every command in `bin/` has a Wasm-specific name.

## Targets

| Prefix          | Target                     | Libraries                      |
|-----------------|----------------------------|--------------------------------|
| `wasm32-`       | freestanding wasm32        | compiler-rt builtins           |
| `wasm64-`       | freestanding wasm64        | compiler-rt builtins           |
| `wasm32-wasip1-`| WASI preview 1 (`wasm-`)   | wasi-libc, libc++, libc++abi   |

Each prefix has `cc`, `c++`, `cpp`, `clang`, `clang++`, `ld`, `ar`,
`ranlib`, `nm`, `objdump`, `objcopy`, `strip`, `size`, `readelf`,
`addr2line`, `c++filt` and `clang-scan-deps`. `wasm32-wasip1-` also has
`gcc` and `g++`, which are clang under the names autoconf tries first, so
`./configure --host=wasm32-wasip1` works even with a native `gcc` on
`PATH`. `wasm-cc` and `wasm-c++` are short names for `wasm32-wasip1-cc`
and `wasm32-wasip1-c++`. The linker is `wasm-ld`.

The real compiler is one multicall program, `wasm-llvm.exe`, and the
commands above are small launchers for it. The language server is
`wasm-clangd`. Binaryen (`wasm-opt`, `wasm-merge`, `wasm-metadce`,
`wasm-ctor-eval`, `wasm-split`, `wasm-reduce`, `wasm-as`, `wasm-dis`),
likewise launchers for one multicall `wasm-binaryen.exe`, and
wabt (`wat2wasm`, `wasm2wat`, `wasm2c`, `wasm-objdump`, `wasm-interp`,
`wasm-validate`, `wasm-strip`, ...) are included. clang runs the included
`wasm-opt` on optimized links, except with `-g` or `-Og`. The wasm2c
runtime is in `share/wabt/wasm2c/`. If a module uses SIMD, which is on by
default, wasm2c's output also needs the headers of [SIMDe][], which aren't
included.

## Defaults

Configuration files beside the compiler (`bin/*.cfg`) set these defaults,
and command line options override them:

* Wasm 3.0 features: `-mcpu=lime1` plus bulk memory, tail calls and
  128-bit SIMD. Relaxed SIMD is opt-in (`-mrelaxed-simd`) because its
  results can differ between hosts.
* WASI: `setjmp`/`longjmp` work, implemented with Wasm exceptions. C++
  exceptions are on, and `-fno-exceptions` links a libc++ built without
  them, so its programs contain no exception instructions at all. Pass it
  when linking, too, which CMake's `add_compile_options()` doesn't.
  Exceptions use the standard exnref encoding, never the legacy one, both
  when compiling and when linking with LTO.
* Freestanding: no libc, no startup files, no entry point (`--no-entry`).
  Export functions with `[[clang::export_name("name")]]`. C++ has
  exceptions, RTTI, thread-safe statics and static destructors turned off.
  If you turn exceptions on, with `-fexceptions -fwasm-exceptions`, also
  pass `-mllvm -wasm-use-legacy-eh=false`, or they get the legacy encoding.
  With `-flto`, the link also needs
  `-Wl,-mllvm,-wasm-enable-eh,-mllvm,-wasm-use-legacy-eh=false`, or nothing
  is caught.

A WASI program is a command by default: `_start` runs `main`, then the
program exits. For a reactor, a module whose host calls its exports, link
with `-mexec-model=reactor`. It needs no `main`. It exports `_initialize`
in place of `_start`, and the host must call `_initialize` once, before
any other export, to run constructors and set up libc:

    wasm-cc -O2 -mexec-model=reactor -o lib.wasm lib.c

`wasm-run` runs only commands.

Every library is also built as LTO bitcode, used automatically with
`-flto`, so LTO optimizes the C and C++ runtimes along with the program.
The link takes its LTO level from `-O`, and `-Os` and `-Oz` use level 1,
because at the usual level 2 the runtimes would be inlined for speed;
`-Wl,--lto-O<n>` overrides it.

`wasm-opt` would ruin debug info, so clang doesn't run it with `-g` or
`-Og`. That leaves an `-O2 -g` module larger than an `-O2` one even after
stripping, so for a release, leave out `-g` or link with `-s`. Pass `-g`
when linking, too, as CMake and autoconf do, because a link with `-O2`
alone drops the debug info. `--no-wasm-opt` never runs it, and
`--wasm-opt` runs it on every optimized link, at the cost of missing and
wrong debug info.

`import std;` works after precompiling the standard library module:

    wasm32-wasip1-c++ -std=c++23 --precompile -o std.pcm \
        -Wno-reserved-module-identifier -D_WASI_EMULATED_SIGNAL \
        <wasmdevkit>/share/wasi-sysroot/share/libc++/v1/std.cppm
    wasm32-wasip1-c++ -std=c++23 -fmodule-file=std=std.pcm main.cpp std.pcm

CMake toolchain files are in `share/cmake/`:

    cmake -DCMAKE_TOOLCHAIN_FILE=<wasmdevkit>/share/cmake/wasm32-wasip1.cmake

With `wasm32-wasip1.cmake`, `ctest` and `try_run` run programs under
`wasm-run -d .`, which mounts the working directory.

## Running programs

`wasm-run`, or `wasm32-wasip1-run`, runs WASI preview 1 programs. It's
the WASI host from [Swashm][], an interpreter for all of Wasm 3.0,
exceptions included:

    wasm-cc -O2 -o hello.wasm hello.c
    wasm-run hello.wasm

Programs run in a sandbox: they see no files except through directories
mounted with `-d HOST[::GUEST]`, or `-r` for read-only, and no
environment variables unless passed with `-e NAME[=VALUE]` or `-E`. The
working directory is `/`, so mount one at `.` (`-d .`) or `/` for
relative paths to work. `-f N` limits the run to N units of fuel. Its
own failures exit with status 125. See Swashm's [doc/wasi.md][wasi] for
everything else.

Freestanding modules have no `_start`, so `wasm-run` can't run them.
[Wasmtime][] can call their exports with `--invoke`. Older versions of it
may lack Wasm exceptions, or need `-W exceptions=y` for them.

## Debugging

![wasm-debug, paused in a C++ program](docs/wasm-debug.png)

`wasm-debug` is a source-level debugger for WASI programs and freestanding
modules. Its window has the source beside the disassembly, local and global
variables, watches, the call stack, breakpoints, exceptions, and a console.
Compile and link with `-g`, and give it the program's command as `wasm-run`
takes it, except `-f`:

    wasm-cc -g -o hello.wasm hello.c
    wasm-debug hello.wasm

The keys are Visual Studio's, and F1 lists them. On a Mac, Cmd takes the
place of Ctrl, and Cmd+; also steps into a call, as macOS may keep F11 for
itself. KDE keeps Ctrl+F9 and Ctrl+F10, and Xfce Ctrl+F11 as well, but what
they do is also in the menus. F9 sets a breakpoint at the cursor, F5 runs to
it, and F10 steps, from the start of `main` if the program isn't running.
Ctrl+B sets one on a function by its name, for all its overloads, and stops
at each call, even where that was inlined. The command can be edited in the
window, too, where `<FILE` makes a file the program's standard input.
Otherwise, type its input in the console. Restarting loads the module again
if it was rebuilt, and breakpoints follow their lines through edits. Each
module's command, breakpoints, watches and choice of exceptions to stop at
are saved in `wasm-debug/` under `$XDG_CONFIG_HOME`, `$HOME/.config` or
`%APPDATA%`, the first of these that is set. Naming only the module, as
above, brings back its last command, arguments and all.

A freestanding module or a reactor has no `_start`, so name one of its
exports, followed by the arguments:

    wasm32-cc -g -o lib.wasm lib.c
    wasm-debug lib.wasm parse @input.txt 512 [4096]

Without a name, the debugger asks for one as you run the module, and lists
the exports. Ctrl+E calls another. For a pointer, a number is the address
itself, `@FILE` passes that of a file's contents, `[N]` that of N zero
bytes, and any other text that of itself, all zero-terminated. In
PowerShell, write `"@FILE"`, with the quotes. In the window, quotes make a
number text, and `@"FILE"` may have spaces. When the module calls an import
that nothing defines, the debugger stops, shows the arguments, and asks what
to return.

Values from C++'s library show what they hold, such as a string's text or a
map's items. For types of your own, put rules in a file named `types.views`
beside the module, or in a folder above it. See `wasm-debug/example.views`,
which is under `src/` in the kit.

The Watch pane takes expressions in C and C++, such as `((Node *)p)->len/2`
or `map["key"].size()`, computed as the program would. They can't call its
functions or change anything. `p,8` shows the 8 elements at a pointer, and
`n,x` a number in hexadecimal. Shift+F9 adds the expression at the cursor.

The Exceptions pane, behind the call stack, lists what the program throws,
with the line that throws it and the one that will catch it. If nothing will,
the debugger stops right there, before anything unwinds. The pane's buttons
have it stop at every throw instead, or at none. A `longjmp` counts as a
throw. When the program traps, the status bar says why, such as the address of
a bad access, or what a sanitizer found.

Optimized code works as well, though some of its variables will be gone.
Above `-O0`, clang merges all the traps in a function, so with
`-fsanitize-trap`, also pass `-fno-sanitize-merge` for a failed check to
stop on its own line.

## Build

In the repository, build with Docker, which writes a self-extracting
archive:

    docker build -t wasmdevkit .
    docker run --rm wasmdevkit >wasmdevkit.exe

The `test` target builds the same toolchain for Linux and runs the test
suite in `tests/`, WASI programs under both `wasm-run` and Wasmtime, then
the debugger's own tests:

    docker build --target test .

A version tag, `v` and the `VERSION` in the `Dockerfile`, makes a release
with GitHub Actions (`.github/workflows/release.yml`), with the annotated
tag's message as its notes. The programs in it are signed, and so is the
archive. A tag that ends in `-rc1` or the like makes only a draft.

The debugger also builds by itself, with CMake and w64devkit, in
`wasm-debug/`, or `src/wasm-debug/` in the kit. CMake downloads Swashm and
Dear ImGui:

    cmake -G Ninja -B build && cmake --build build

The same builds it on a Mac, with Xcode's command line tools, for macOS 13
or later. `build/wasm-debug.app` is for Finder and the Dock, and
`build/wasm-debug` for a shell. For signing with an identity from the
keychain, there's `-DSIGN_IDENTITY=NAME`.

On Linux, for Wayland and X11, it also needs SDL 3.2 or later. Debian 13,
Ubuntu 26.04, Fedora and Arch have it, in this order:

    apt install cmake g++ libsdl3-dev ninja-build
    dnf install cmake gcc-c++ ninja-build SDL3-devel
    pacman -S cmake gcc ninja sdl3

Where none is installed, CMake downloads SDL, too, and links it in. Ubuntu
24.04 has no package of it, and needs these instead:

    apt install cmake g++ libdbus-1-dev libdecor-0-dev libegl-dev libgl-dev \
        libgles2 libibus-1.0-dev libwayland-dev libx11-dev libxcursor-dev \
        libxext-dev libxfixes-dev libxi-dev libxkbcommon-dev libxrandr-dev \
        libxss-dev libxtst-dev ninja-build pkg-config

Without any SDL, `-DWINDOW=OFF` builds only the tests of the debugger's
engine. For text in Chinese, Japanese or Korean, the debugger needs the font of
`fonts-noto-cjk`, `google-noto-sans-cjk-fonts` or `noto-fonts-cjk`. The one
that Fedora installs by itself is of a kind that it can't read.

To install it for yourself, with a desktop entry and an icon:

    cmake --install build --prefix ~/.local
    update-desktop-database ~/.local/share/applications

Then file managers open `.wasm` files with it, if `~/.local/bin` was in
`PATH` as you logged in. The icon may take until the next login.

Its tests debug programs that the kit's compilers make. Without the kit in
`PATH`, the `kit` target has them for Linux, and `GUESTS` says where the
programs are. On Linux the window's tests also need Mesa (`libegl-mesa0` and
`libgl1-mesa-dri`, or `mesa-dri-drivers`), but no display. In `wasm-debug/`:

    docker build --target kit -t wasmdevkit-kit ..
    docker run --rm -u "$(id -u):$(id -g)" -v "${PWD}:${PWD}" -w "${PWD}" \
        wasmdevkit-kit sh -c 'cmake -G Ninja -S tests/guests -B build/guests &&
                              cmake --build build/guests'
    cmake -G Ninja -B build -DGUESTS="${PWD}/build/guests"
    cmake --build build && ctest --test-dir build

Patches are quilt queues in `src/`. The LLVM queue includes wasi-sdk's
patches for LLVM 23 and five of our own: `-fno-exceptions` selects the
libc++ built without exceptions, the LTO optimization level comes from
`-O`, ordinary objects that catch exceptions link with `-flto`, debug
info survives optimized links, and it no longer places variables in
locals that hold something else. The Binaryen queue adds the
`wasm-binaryen` multicall program, and keeps `wasm-opt -g` from
renumbering the locals that debug info refers to. The wabt queue makes
wabt build against msvcrt.dll.


[SIMDe]: https://github.com/simd-everywhere/simde
[Swashm]: https://github.com/skeeto/swashm
[Wasmtime]: https://wasmtime.dev/
[w64devkit]: https://github.com/skeeto/w64devkit
[wasi]: https://github.com/skeeto/swashm/blob/v0.6.2/doc/wasi.md
