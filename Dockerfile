# wasm-debug/CMakeLists.txt has VERSION, too, for builds of its own.
ARG VERSION=0.1.0 \
    PREFIX=/wasmdevkit \
    LLVM_VERSION=23.1.8

# The stage that build-llvm has its build tools from. It waits for all of
# native-llvm, as two builds of LLVM at once may take more memory than there
# is. With native-tools it doesn't, for a machine that builds only that one.
ARG TOOLS=native-llvm

# Pinned by digest: when the tag moves, every stage misses the build cache,
# including the native LLVM build.
FROM debian:trixie-slim@sha256:353279db7fe205451ab3aaf24621c31ce51c344b72fc8a1e9e8003dc03833747 AS base
ARG PREFIX
ENV PREFIX=$PREFIX

RUN apt-get update && apt-get install --yes --no-install-recommends \
  build-essential cmake lld ninja-build p7zip-full python3 quilt xz-utils

# Download stages: each independently downloads, verifies, and unpacks its
# own sources into /dl/. Version+hash ARGs are local to each stage so that
# changing one dependency only invalidates its own download stage cache.
# Source directories are normalized (no version in the directory name).

FROM base AS dl-llvm
ARG LLVM_VERSION \
    LLVM_SHA256=3c29e3e3f31b01df916fabbbf3590bb1901e6e88f96daa1891f9722a33916433
WORKDIR /dl
ADD --checksum=sha256:$LLVM_SHA256 \
    https://github.com/llvm/llvm-project/releases/download/llvmorg-$LLVM_VERSION/llvm-project-$LLVM_VERSION.src.tar.xz ./
RUN mkdir llvm \
 && tar xJf llvm-project-$LLVM_VERSION.src.tar.xz -C llvm --strip-components=1

FROM base AS dl-wasi-libc
ARG WASI_LIBC_VERSION=wasi-sdk-35 \
    WASI_LIBC_SHA256=358520a0c584a4a0312d63fea5d7d3a004b7f9b36bc99a51c94522b40a9480ba
WORKDIR /dl
ADD --checksum=sha256:$WASI_LIBC_SHA256 \
    https://github.com/WebAssembly/wasi-libc/archive/refs/tags/$WASI_LIBC_VERSION.tar.gz \
    ./wasi-libc-$WASI_LIBC_VERSION.tar.gz
RUN mkdir wasi-libc \
 && tar xzf wasi-libc-$WASI_LIBC_VERSION.tar.gz -C wasi-libc --strip-components=1

# Test-only runtime, never shipped: runs the Linux test corpus.
FROM base AS dl-wasmtime
ARG WASMTIME_VERSION=51.0.2 \
    WASMTIME_SHA256=e612cc8230a5c48671944e35d5f49ebe485c4280ab5caed201ec52b6e5f6ebfe
WORKDIR /dl
ADD --checksum=sha256:$WASMTIME_SHA256 \
    https://github.com/bytecodealliance/wasmtime/releases/download/v$WASMTIME_VERSION/wasmtime-v$WASMTIME_VERSION-x86_64-linux.tar.xz ./
RUN mkdir wasmtime \
 && tar xJf wasmtime-v$WASMTIME_VERSION-x86_64-linux.tar.xz -C wasmtime \
        --strip-components=1

FROM base AS dl-binaryen
ARG BINARYEN_VERSION=134.a \
    BINARYEN_SHA256=955ae90b20ea8fe8780ce889e5db61e3509f1bd18e069b5b6cce0fbaee500582
WORKDIR /dl
ADD --checksum=sha256:$BINARYEN_SHA256 \
    https://github.com/WebAssembly/binaryen/archive/refs/tags/version_$BINARYEN_VERSION.tar.gz \
    ./binaryen-$BINARYEN_VERSION.tar.gz
RUN mkdir binaryen \
 && tar xzf binaryen-$BINARYEN_VERSION.tar.gz -C binaryen --strip-components=1

FROM base AS dl-wabt
ARG WABT_VERSION=1.0.42 \
    WABT_SHA256=a76cda3c174a43097863a07fc0b0c202f770f53e21806ea2636f167d1ffb1e30
WORKDIR /dl
ADD --checksum=sha256:$WABT_SHA256 \
    https://github.com/WebAssembly/wabt/releases/download/$WABT_VERSION/wabt-$WABT_VERSION.tar.xz ./
RUN mkdir wabt \
 && tar xJf wabt-$WABT_VERSION.tar.xz -C wabt --strip-components=1

# Swashm's WASI preview 1 host, shipped as wasm32-wasip1-run (alias
# wasm-run). Swashm is an interpreter for Wasm 3.0, memory64 included.
FROM base AS dl-swashm
ARG SWASHM_VERSION=0.6.2 \
    SWASHM_SHA256=1b1a73e4195a666c25e4d7382bcda5380fc9402cf0059003aa815ade38d9981e
WORKDIR /dl
ADD --checksum=sha256:$SWASHM_SHA256 \
    https://github.com/skeeto/swashm/releases/download/v$SWASHM_VERSION/swashm-$SWASHM_VERSION.tar.gz ./
RUN mkdir swashm \
 && tar xzf swashm-$SWASHM_VERSION.tar.gz -C swashm --strip-components=1

# Dear ImGui's docking branch at v1.93.0-docking, for wasm-debug. For builds
# of its own, wasm-debug/CMakeLists.txt pins this and Swashm, too. It checks
# the archives, so its versions and hashes must be the ones here.
FROM base AS dl-imgui
ARG IMGUI_COMMIT=b916186e66aa3c02b72c6ca17455516512ed8049 \
    IMGUI_SHA256=a8e9ed7adb544e2d528722e96a229272716fb9e220a4b9e2ceee5469d548f562
WORKDIR /dl
ADD --checksum=sha256:$IMGUI_SHA256 \
    https://github.com/ocornut/imgui/archive/$IMGUI_COMMIT.tar.gz ./
RUN mkdir imgui \
 && tar xzf $IMGUI_COMMIT.tar.gz -C imgui --strip-components=1

# Signs releases, and isn't shipped
FROM base AS dl-aas-sign
ARG AAS_SIGN_VERSION=1.2.2 \
    AAS_SIGN_SHA256=d95c02a6ddcb7d707a2f9a6f6b3ca9b23cffcc513b4e9ffa307b1c79d95040b7
WORKDIR /dl
ADD --checksum=sha256:$AAS_SIGN_SHA256 \
    https://github.com/skeeto/aas-sign/releases/download/v$AAS_SIGN_VERSION/aas-sign-$AAS_SIGN_VERSION.tar.gz ./
RUN mkdir aas-sign \
 && tar xzf aas-sign-$AAS_SIGN_VERSION.tar.gz -C aas-sign --strip-components=1

FROM base AS dl-7z
ARG Z7_VERSION=2301 \
    Z7_SHA256=356071007360e5a1824d9904993e8b2480b51b570e8c9faf7c0f58ebe4bf9f74
WORKDIR /dl
ADD --checksum=sha256:$Z7_SHA256 \
    https://downloads.sourceforge.net/project/sevenzip/7-Zip/23.01/7z$Z7_VERSION-src.tar.xz ./
RUN mkdir 7z \
 && tar xJf 7z$Z7_VERSION-src.tar.xz -C 7z

# LLVM sources with the patch queue applied, shared by the native and the
# Windows builds. Patch queues are applied with quilt, ordered by each
# queue's series file, and the .pc/ state is removed afterward.
FROM dl-llvm AS src-llvm
WORKDIR /dl/llvm
COPY src/llvm/ $PREFIX/src/llvm/
RUN QUILT_PATCHES=$PREFIX/src/llvm quilt push -a \
 && rm -rf .pc

# Native (Linux) toolchain from the same patched LLVM. It builds the
# sysroot and runs the test corpus. LTO bitcode in the sysroot is only
# usable by this exact LLVM version. TableGen and the other build tools
# that the Windows build needs come first, in a stage of their own.
FROM base AS native-tools
COPY --from=src-llvm /dl/llvm /dl/llvm
WORKDIR /x-llvm
RUN --network=none cmake -G Ninja -S /dl/llvm/llvm -B . \
        -DCMAKE_BUILD_TYPE=Release \
        -DCMAKE_INSTALL_PREFIX=/native \
        -DCLANG_VENDOR=wasmdevkit \
        -DLLVM_DEFAULT_TARGET_TRIPLE=wasm32-unknown-wasip1 \
        -DLLVM_DISTRIBUTION_COMPONENTS="clang;clang-resource-headers;lld;llvm-addr2line;llvm-ar;llvm-cxxfilt;llvm-dwarfdump;llvm-nm;llvm-objcopy;llvm-objdump;llvm-ranlib;llvm-readelf;llvm-readobj;llvm-size;llvm-strings;llvm-strip;llvm-symbolizer" \
        -DLLVM_ENABLE_LIBEDIT=OFF \
        -DLLVM_ENABLE_LIBXML2=OFF \
        -DLLVM_ENABLE_PROJECTS="clang;lld;clang-tools-extra" \
        -DLLVM_ENABLE_ZLIB=OFF \
        -DLLVM_ENABLE_ZSTD=OFF \
        -DLLVM_INCLUDE_BENCHMARKS=OFF \
        -DLLVM_INCLUDE_EXAMPLES=OFF \
        -DLLVM_INCLUDE_TESTS=OFF \
        -DLLVM_INCLUDE_UTILS=OFF \
        -DLLVM_PARALLEL_COMPILE_JOBS=12 \
        -DLLVM_PARALLEL_LINK_JOBS=2 \
        -DLLVM_TARGETS_TO_BUILD=WebAssembly \
        -DLLVM_USE_LINKER=lld \
 && ninja llvm-tblgen llvm-min-tblgen clang-tblgen \
        clang-tidy-confusable-chars-gen \
 && mkdir -p /native/tools \
 && cp bin/llvm-tblgen bin/llvm-min-tblgen bin/clang-tblgen \
        bin/clang-tidy-confusable-chars-gen /native/tools/

# The build tree goes in the same step, and so stays out of the build cache,
# which a release keeps at GitHub.
FROM native-tools AS native-llvm
RUN --network=none ninja install-distribution-stripped \
 && rm -rf /x-llvm/*

FROM $TOOLS AS tools

FROM dl-wasi-libc AS src-wasi-libc
WORKDIR /dl/wasi-libc
COPY src/wasi-libc/ $PREFIX/src/wasi-libc/
RUN QUILT_PATCHES=$PREFIX/src/wasi-libc quilt push -a \
 && rm -rf .pc

# The sysroot is built once, by the native toolchain, and shipped as-is in
# the Windows kit: compiler-rt builtins for every target, then wasi-libc,
# then libc++ in four variants. Libraries use the same Wasm 3.0 baseline as
# the configuration files. --no-default-config keeps any configuration
# file out of the library builds.
FROM base AS sysroot
COPY --from=native-llvm /native/ /native/
COPY --from=src-llvm /dl/llvm /dl/llvm
COPY --from=src-wasi-libc /dl/wasi-libc /dl/wasi-libc
ENV PATH=/native/bin:$PATH \
    SYSROOT=/native/share/wasi-sysroot \
    WASM_CFLAGS="-mcpu=lime1 -mbulk-memory -mtail-call -msimd128"

WORKDIR /x-compiler-rt
RUN --network=none set -e; \
    for triple in wasm32-unknown-unknown wasm64-unknown-unknown \
                  wasm32-unknown-wasip1; do \
      case $triple in \
        *-wasip1) system=WASI ;; \
        *) system=Generic ;; \
      esac; \
      cmake -G Ninja -S /dl/llvm/compiler-rt -B $triple \
        -DCMAKE_BUILD_TYPE=Release \
        -DCMAKE_AR=/native/bin/llvm-ar \
        -DCMAKE_ASM_FLAGS="--no-default-config $WASM_CFLAGS" \
        -DCMAKE_C_COMPILER=clang \
        -DCMAKE_C_COMPILER_TARGET=$triple \
        -DCMAKE_C_COMPILER_WORKS=ON \
        -DCMAKE_C_FLAGS="--no-default-config $WASM_CFLAGS" \
        -DCMAKE_C_FLAGS_RELEASE="-O2 -DNDEBUG" \
        -DCMAKE_C_LINKER_DEPFILE_SUPPORTED=OFF \
        -DCMAKE_CXX_COMPILER=clang++ \
        -DCMAKE_CXX_COMPILER_WORKS=ON \
        -DCMAKE_CXX_FLAGS="--no-default-config $WASM_CFLAGS" \
        -DCMAKE_CXX_FLAGS_RELEASE="-O2 -DNDEBUG" \
        -DCMAKE_CXX_LINKER_DEPFILE_SUPPORTED=OFF \
        -DCMAKE_INSTALL_PREFIX=$(clang -print-resource-dir) \
        -DCMAKE_NM=/native/bin/llvm-nm \
        -DCMAKE_RANLIB=/native/bin/llvm-ranlib \
        -DCMAKE_SYSTEM_NAME=$system \
        -DCMAKE_SYSTEM_PROCESSOR=${triple%%-*} \
        -DCMAKE_SYSTEM_VERSION=1 \
        -DCOMPILER_RT_BAREMETAL_BUILD=ON \
        -DCOMPILER_RT_BUILD_CRT=OFF \
        -DCOMPILER_RT_BUILD_CTX_PROFILE=OFF \
        -DCOMPILER_RT_BUILD_GWP_ASAN=OFF \
        -DCOMPILER_RT_BUILD_LIBFUZZER=OFF \
        -DCOMPILER_RT_BUILD_MEMPROF=OFF \
        -DCOMPILER_RT_BUILD_ORC=OFF \
        -DCOMPILER_RT_BUILD_PROFILE=OFF \
        -DCOMPILER_RT_BUILD_SANITIZERS=OFF \
        -DCOMPILER_RT_BUILD_XRAY=OFF \
        -DCOMPILER_RT_DEFAULT_TARGET_ONLY=ON \
        -DCOMPILER_RT_HAS_FPIC_FLAG=OFF \
        -DCOMPILER_RT_INCLUDE_TESTS=OFF \
        -DLLVM_ENABLE_PER_TARGET_RUNTIME_DIR=ON; \
      ninja -C $triple install; \
    done

# wasi-libc, plain and as LTO bitcode (lib/wasm32-wasip1/llvm-lto/VERSION)
WORKDIR /x-wasi-libc
RUN --network=none set -e; \
    for lto in "" full; do \
      cmake -G Ninja -S /dl/wasi-libc -B build$lto \
        -DCMAKE_BUILD_TYPE=Release \
        -DCMAKE_AR=/native/bin/llvm-ar \
        -DCMAKE_ASM_FLAGS="--no-default-config $WASM_CFLAGS" \
        -DCMAKE_C_COMPILER=clang \
        -DCMAKE_C_COMPILER_WORKS=ON \
        -DCMAKE_C_FLAGS="--no-default-config $WASM_CFLAGS" \
        -DCMAKE_C_FLAGS_RELEASE="-O2 -DNDEBUG" \
        -DCMAKE_C_LINKER_DEPFILE_SUPPORTED=OFF \
        -DCMAKE_INSTALL_PREFIX=$SYSROOT \
        -DCMAKE_NM=/native/bin/llvm-nm \
        -DCMAKE_RANLIB=/native/bin/llvm-ranlib \
        -DBINDINGS_TARGET=OFF \
        -DBUILD_SHARED=OFF \
        -DBUILTINS_LIB=$(clang --target=wasm32-wasip1 -print-libgcc-file-name) \
        -DLTO=$lto \
        -DMALLOC=dlmalloc \
        -DSETJMP=ON \
        -DSIMD=ON \
        -DTARGET_TRIPLE=wasm32-wasip1 \
        -DUSE_WASM_COMPONENT_LD=OFF; \
      ninja -C build$lto install; \
    done

# libc++ variants. Headers identical across eh/noeh go to the shared
# per-target directory, the rest to include/wasm32-wasip1/{eh,noeh}/. Clang
# only looks for libc++ headers when include/c++/v1 exists.
COPY src/libcxx.sh $PREFIX/src/
RUN --network=none sh $PREFIX/src/libcxx.sh noeh \
 && sh $PREFIX/src/libcxx.sh eh \
 && sh $PREFIX/src/libcxx.sh noeh lto \
 && sh $PREFIX/src/libcxx.sh eh lto
WORKDIR /x-libcxx/include
RUN find eh/c++ noeh/c++ -type f | cut -d/ -f2- | sort -u | while read f; do \
      if cmp -s eh/$f noeh/$f; then \
        install -D -m644 eh/$f $SYSROOT/include/wasm32-wasip1/$f; \
      else \
        for v in eh noeh; do \
          if [ -f $v/$f ]; then \
            install -D -m644 $v/$f $SYSROOT/include/wasm32-wasip1/$v/$f; \
          fi; \
        done; \
      fi; \
    done \
 && mkdir -p $SYSROOT/include/c++/v1

# Binaryen sources with the patch queue applied, shared by the native and
# the Windows builds.
FROM dl-binaryen AS src-binaryen
WORKDIR /dl/binaryen
COPY src/binaryen/ $PREFIX/src/binaryen/
RUN QUILT_PATCHES=$PREFIX/src/binaryen quilt push -a \
 && rm -rf .pc

# Native Binaryen for the tests: like the kit's, their optimized links go
# through wasm-opt.
FROM base AS native-binaryen
COPY --from=src-binaryen /dl/binaryen /dl/binaryen
WORKDIR /x-binaryen
RUN --network=none cmake -G Ninja -S /dl/binaryen -B . \
        -DCMAKE_BUILD_TYPE=Release \
        -DBUILD_MIMALLOC=OFF \
        -DBUILD_SHARED_LIBS=OFF \
        -DBUILD_TESTS=OFF \
        -DENABLE_WERROR=OFF \
        -DINSTALL_LIBS=OFF \
 && ninja wasm-binaryen

# Native wat2wasm, for wasm-debug's tests
FROM base AS native-wabt
COPY --from=dl-wabt /dl/wabt /dl/wabt
WORKDIR /x-wabt
RUN --network=none cmake -G Ninja -S /dl/wabt -B . \
        -DCMAKE_BUILD_TYPE=Release \
        -DBUILD_LIBWASM=OFF \
        -DBUILD_TESTS=OFF \
        -DUSE_INTERNAL_SHA256=ON \
 && ninja wat2wasm

# Linux mirror of the Windows kit: the same configuration files beside the
# native clang, plus the command names the Windows launchers provide. On
# Linux clang reads its target from argv[0], so wasm-cc, whose name has no
# target, must be a script. It builds for any processor, and on a Mac it's
# what compiles the programs for wasm-debug's tests.
FROM base AS kit
COPY --from=sysroot /native/ /native/
ENV PATH=/native/bin:$PATH
COPY --from=native-binaryen /x-binaryen/bin/wasm-binaryen /native/bin/
COPY --from=native-wabt /x-wabt/wat2wasm /native/bin/
COPY src/cfg/ $PREFIX/src/cfg/
WORKDIR /native/bin
RUN sh $PREFIX/src/cfg/generate.sh . $(clang -dumpversion | cut -d. -f1) \
 && ln -s clang wasm32-wasip1-gcc \
 && ln -s clang wasm32-wasip1-g++ \
 && for t in wasm32 wasm64 wasm32-wasip1; do \
      for n in cc c++ cpp clang clang++; do \
        ln -s clang $t-$n; \
      done; \
    done \
 && printf '#!/bin/sh\nexec wasm32-wasip1-clang "$@"\n' >wasm-cc \
 && printf '#!/bin/sh\nexec wasm32-wasip1-clang++ "$@"\n' >wasm-c++ \
 && chmod +x wasm-cc wasm-c++ \
 && ln -s wasm-binaryen wasm-opt \
 && ln -s wasm-binaryen wasm-as

# The tests of the toolchain. This Wasmtime is for x86-64.
FROM kit AS test
COPY --from=dl-wasmtime /dl/wasmtime/wasmtime /usr/local/bin/
COPY --from=dl-swashm /dl/swashm /dl/swashm
RUN --network=none cmake -G Ninja -S /dl/swashm -B /x-swashm \
        -DCMAKE_BUILD_TYPE=Release \
        -DCMAKE_CXX_COMPILER=g++ \
        -DSWASHM_TESTS=OFF \
        -DSWASHM_TOOLS=OFF \
        -DSWASHM_WASI=ON \
 && ninja -C /x-swashm swashm-wasi \
 && cp /x-swashm/wasi/swashm-wasi /native/bin/wasm32-wasip1-run \
 && ln -s wasm32-wasip1-run /native/bin/wasm-run
COPY share/cmake/ /native/share/cmake/
COPY tests/ /tests/
RUN --network=none sh /tests/run.sh

# wasm-debug's tests, on programs that this clang compiles, so that a change
# of the toolchain that breaks debug info, or the debugger, shows. The window
# is the one for Linux, which Mesa draws here without a display.
RUN apt-get update \
 && apt-get install --yes --no-install-recommends \
      libegl-mesa0 libgl1-mesa-dri libsdl3-dev
COPY --from=dl-imgui /dl/imgui /dl/imgui
COPY wasm-debug/ $PREFIX/src/wasm-debug/
RUN --network=none cmake -G Ninja -S $PREFIX/src/wasm-debug -B /x-wasm-debug \
        -DCMAKE_BUILD_TYPE=Release \
        -DCMAKE_CXX_COMPILER=g++ \
        -DDEPS=LOCAL \
        -DDEPS_DIR=/dl \
 && ninja -C /x-wasm-debug all guests
RUN --network=none ctest --test-dir /x-wasm-debug --output-on-failure -j$(nproc)

# Windows cross compiler: Debian's mingw-w64 GCC with POSIX threads, so
# std::thread and std::mutex work. src/cmake/mingw.cmake links everything
# statically, so no runtime DLLs are shipped.
FROM base AS cross
RUN apt-get install --yes --no-install-recommends \
      g++-mingw-w64-x86-64-posix
COPY src/cmake/ $PREFIX/src/cmake/

# One multicall wasm-llvm.exe holds clang, lld, and the binutils. The
# distribution list decides which tools join it. clangd cannot join, so it
# is a separate wasm-clangd.exe. Both leave out the static analyzer and
# clang-tidy's checks, the largest parts no Wasm build needs.
FROM cross AS build-llvm
COPY --from=src-llvm /dl/llvm /dl/llvm
COPY --from=tools /native/tools/ /native/tools/
WORKDIR /x-llvm
RUN --network=none cmake -G Ninja -S /dl/llvm/llvm -B . \
        -DCMAKE_BUILD_TYPE=MinSizeRel \
        -DCMAKE_TOOLCHAIN_FILE=$PREFIX/src/cmake/mingw.cmake \
        -DCLANG_ENABLE_STATIC_ANALYZER=OFF \
        -DCLANG_TIDY_ENABLE_STATIC_ANALYZER=OFF \
        -DCLANG_VENDOR=wasmdevkit \
        -DCLANGD_BUILD_XPC=OFF \
        -DCLANGD_ENABLE_REMOTE=OFF \
        -DCLANGD_TIDY_CHECKS=OFF \
        -DLLVM_DEFAULT_TARGET_TRIPLE=wasm32-unknown-wasip1 \
        -DLLVM_DISTRIBUTION_COMPONENTS="clang;clang-scan-deps;lld;llvm-ar;llvm-cxxfilt;llvm-nm;llvm-objcopy;llvm-objdump;llvm-readobj;llvm-size;llvm-symbolizer" \
        -DLLVM_ENABLE_LIBEDIT=OFF \
        -DLLVM_ENABLE_LIBXML2=OFF \
        -DLLVM_ENABLE_PROJECTS="clang;lld;clang-tools-extra" \
        -DLLVM_ENABLE_ZLIB=OFF \
        -DLLVM_ENABLE_ZSTD=OFF \
        -DLLVM_HOST_TRIPLE=x86_64-w64-windows-gnu \
        -DLLVM_INCLUDE_BENCHMARKS=OFF \
        -DLLVM_INCLUDE_EXAMPLES=OFF \
        -DLLVM_INCLUDE_TESTS=OFF \
        -DLLVM_INCLUDE_UTILS=OFF \
        -DLLVM_NATIVE_TOOL_DIR=/native/tools \
        -DLLVM_PARALLEL_COMPILE_JOBS=12 \
        -DLLVM_PARALLEL_LINK_JOBS=1 \
        -DLLVM_TARGETS_TO_BUILD=WebAssembly \
        -DLLVM_TOOL_LLVM_DRIVER_BUILD=ON \
 && ninja llvm-driver clangd \
 && mkdir -p /out/bin \
 && cp bin/llvm.exe /out/bin/wasm-llvm.exe \
 && cp bin/clangd.exe /out/bin/wasm-clangd.exe \
 && rm -rf /x-llvm/*

# Binaryen, as one multicall wasm-binaryen.exe behind launchers, like
# wasm-llvm.exe. Statically linked tools would each carry their own 16 MB
# copy of the library, and a shared libbinaryen.dll would need the GCC
# runtime DLLs. clang runs wasm-opt, when it finds it beside itself, after
# an optimized link without -g or -Og.
FROM cross AS build-binaryen
COPY --from=src-binaryen /dl/binaryen /dl/binaryen
WORKDIR /x-binaryen
RUN --network=none cmake -G Ninja -S /dl/binaryen -B . \
        -DCMAKE_BUILD_TYPE=Release \
        -DCMAKE_TOOLCHAIN_FILE=$PREFIX/src/cmake/mingw.cmake \
        -DBUILD_MIMALLOC=OFF \
        -DBUILD_SHARED_LIBS=OFF \
        -DBUILD_TESTS=OFF \
        -DENABLE_WERROR=OFF \
        -DINSTALL_LIBS=OFF \
 && ninja wasm-binaryen \
 && mkdir -p /out/bin \
 && cp bin/wasm-binaryen.exe /out/bin/

# wabt, plus the wasm2c runtime sources, gathered in one directory.
FROM cross AS build-wabt
COPY --from=dl-wabt /dl/wabt /dl/wabt
COPY src/wabt/ $PREFIX/src/wabt/
RUN cd /dl/wabt \
 && QUILT_PATCHES=$PREFIX/src/wabt quilt push -a \
 && rm -rf .pc
WORKDIR /x-wabt
RUN --network=none cmake -G Ninja -S /dl/wabt -B . \
        -DCMAKE_BUILD_TYPE=Release \
        -DCMAKE_TOOLCHAIN_FILE=$PREFIX/src/cmake/mingw.cmake \
        -DBUILD_LIBWASM=OFF \
        -DBUILD_TESTS=OFF \
        -DUSE_INTERNAL_SHA256=ON \
 && ninja wasm-interp wasm-objdump wasm-stats wasm-strip \
        wasm-validate wasm2c wasm2wat wast2json wat-desugar wat2wasm \
 && mkdir -p /out/bin /out/share/wabt/wasm2c \
 && cp wasm-interp.exe wasm-objdump.exe wasm-stats.exe \
        wasm-strip.exe wasm-validate.exe wasm2c.exe wasm2wat.exe \
        wast2json.exe wat-desugar.exe wat2wasm.exe /out/bin/ \
 && cp /dl/wabt/wasm2c/wasm-rt*.h /dl/wabt/wasm2c/wasm-rt*.c \
        /dl/wabt/wasm2c/wasm-rt*.inc /out/share/wabt/wasm2c/

FROM cross AS build-swashm
COPY --from=dl-swashm /dl/swashm /dl/swashm
WORKDIR /x-swashm
RUN --network=none cmake -G Ninja -S /dl/swashm -B . \
        -DCMAKE_BUILD_TYPE=Release \
        -DCMAKE_TOOLCHAIN_FILE=$PREFIX/src/cmake/mingw.cmake \
        -DSWASHM_TESTS=OFF \
        -DSWASHM_TOOLS=OFF \
        -DSWASHM_WASI=ON \
 && ninja swashm-wasi \
 && mkdir -p /out/bin \
 && cp wasi/swashm-wasi.exe /out/bin/wasm32-wasip1-run.exe

# The debugger, with Swashm and Dear ImGui linked in
FROM cross AS build-wasm-debug
ARG VERSION
COPY --from=dl-swashm /dl/*.tar.gz /dl/
COPY --from=dl-imgui /dl/*.tar.gz /dl/
COPY wasm-debug/ $PREFIX/src/wasm-debug/
WORKDIR /x-wasm-debug
RUN --network=none cmake -G Ninja -S $PREFIX/src/wasm-debug -B . \
        -DCMAKE_BUILD_TYPE=Release \
        -DCMAKE_TOOLCHAIN_FILE=$PREFIX/src/cmake/mingw.cmake \
        -DDEPS=LOCAL \
        -DDEPS_DIR=/dl \
        -DWASM_DEBUG_VERSION=$VERSION \
 && ninja wasm-debug \
 && mkdir -p /out/bin \
 && cp wasm-debug.exe /out/bin/

# Command launchers from src/launchers.txt. Each runs wasm-llvm.exe with
# its command name as the first argument.
FROM cross AS build-launchers
COPY src/alias.c src/launchers.txt $PREFIX/src/
WORKDIR /out/bin
RUN grep -v '^#' $PREFIX/src/launchers.txt | grep . \
  | while read name exe cmd; do \
      x86_64-w64-mingw32-gcc-posix -DEXE=$exe.exe -DCMD="$exe${cmd:+ $cmd}" \
        -Oz -fno-asynchronous-unwind-tables -fno-builtin \
        -Wl,--gc-sections -s -nostdlib \
        -o $name.exe $PREFIX/src/alias.c -lkernel32 || exit 1; \
    done

FROM cross AS build-7z
COPY --from=dl-7z /dl/ /dl/
WORKDIR /dl/7z
COPY src/7z.mak $PREFIX/src/
RUN sed -i s/CommCtrl/commctrl/ $(grep -Rl CommCtrl CPP/) \
 && make -f $PREFIX/src/7z.mak -j$(nproc) \
        CC=x86_64-w64-mingw32-gcc-posix \
        CXX=x86_64-w64-mingw32-g++-posix \
        LDFLAGS="-mwindows -static -s -Wl,--gc-sections"

# Every program for Windows, so that a release can build them apart from the
# sysroot. The 7-Zip module that makes an archive extract itself is beside
# them, as it isn't part of the kit.
FROM scratch AS windows
COPY --from=build-llvm /out/ /out/
COPY --from=build-binaryen /out/ /out/
COPY --from=build-wabt /out/ /out/
COPY --from=build-swashm /out/ /out/
COPY --from=build-wasm-debug /out/ /out/
COPY --from=build-launchers /out/ /out/
COPY --from=build-7z /dl/7z/7z.sfx /7z/

# Assemble the kit. The sysroot and clang's resource directory (headers
# and compiler-rt) come from the native build: they are target files, the
# same on every host.
FROM cross AS final
ARG VERSION LLVM_VERSION
COPY --from=windows /out/ $PREFIX/
COPY --from=sysroot /native/lib/clang/ $PREFIX/lib/clang/
COPY --from=sysroot /native/share/wasi-sysroot/ $PREFIX/share/wasi-sysroot/
COPY --from=windows /7z/ /7z/
COPY --from=src-llvm /dl/llvm/llvm/LICENSE.TXT /licenses/llvm.txt
COPY --from=dl-wasi-libc /dl/wasi-libc/ /licenses/wasi-libc/
COPY --from=dl-binaryen /dl/binaryen/LICENSE /licenses/binaryen.txt
COPY --from=dl-wabt /dl/wabt/LICENSE /licenses/wabt.txt
COPY --from=dl-swashm /dl/swashm/UNLICENSE /licenses/swashm.txt
COPY --from=dl-imgui /dl/imgui/LICENSE.txt /licenses/imgui.txt
COPY src $PREFIX/src
COPY wasm-debug/ $PREFIX/src/wasm-debug/
COPY README.md Dockerfile UNLICENSE $PREFIX/
COPY share/ $PREFIX/share/
WORKDIR $PREFIX
RUN sh src/cfg/generate.sh bin ${LLVM_VERSION%%.*} \
 && sed -i '/^!\[/,+1d' README.md \
 && cp /licenses/llvm.txt COPYING.LLVM.txt \
 && cp /licenses/binaryen.txt COPYING.Binaryen.txt \
 && cp /licenses/wabt.txt COPYING.wabt.txt \
 && cp /licenses/swashm.txt COPYING.Swashm.txt \
 && cp /licenses/imgui.txt COPYING.ImGui.txt \
 && cp src/wasm-debug/assets/FONTS COPYING.fonts.txt \
 && w=/licenses/wasi-libc \
 && for f in LICENSE LICENSE-MIT libc-bottom-half/cloudlibc/LICENSE \
             libc-top-half/musl/COPYRIGHT fts/musl-fts/COPYING; do \
      printf '%s\n%s\n\n' "$f" "$(echo $f | tr '[:print:]' =)"; \
      cat $w/$f; \
      printf '\n'; \
    done >COPYING.wasi-libc.txt \
 && cp /usr/share/doc/mingw-w64-x86-64-dev/copyright \
        COPYING.MinGW-w64-runtime.txt \
 && echo $VERSION >VERSION.txt
# Overlay guarantee: every command is Wasm-specific by name, so nothing in
# bin/ can shadow, or be shadowed by, another toolchain. No executable may
# need a DLL from the cross compiler's runtime.
RUN cd bin \
 && for f in *; do \
      case $f in \
        wasm*|wat2wasm.exe|wat-desugar.exe|wast2json.exe) ;; \
        *) echo "bin/$f: name is not Wasm-specific"; exit 1 ;; \
      esac; \
    done \
 && for f in *.exe; do \
      x86_64-w64-mingw32-objdump -p $f | grep 'DLL Name:' \
        | grep -i -E 'lib(gcc|stdc|winpthread)' && exit 1; \
    done; true

# The rest is for releases, but for the last stage, which is the default.
# See .github/workflows/release.yml.

# The part of the sysroot stage that others take from it
FROM scratch AS native
COPY --from=sysroot /native/ /native/

# The sources of what the kit is built from
FROM base AS source
COPY --from=dl-llvm /dl/*.* /source/
COPY --from=dl-wasi-libc /dl/*.* /source/
COPY --from=dl-binaryen /dl/*.* /source/
COPY --from=dl-wabt /dl/*.* /source/
COPY --from=dl-swashm /dl/*.* /source/
COPY --from=dl-imgui /dl/*.* /source/
COPY --from=dl-7z /dl/*.* /source/
COPY --from=dl-aas-sign /dl/*.* /source/

# Signs at `docker run` time, so no secret is ever in an image. aas-sign
# reaches GitHub and Azure over HTTPS, and needs the certificates.
FROM base AS signer
RUN apt-get install --yes --no-install-recommends ca-certificates
COPY --from=dl-aas-sign /dl/aas-sign /dl/aas-sign
RUN --network=none cmake -G Ninja -S /dl/aas-sign -B /x-aas-sign \
        -DCMAKE_BUILD_TYPE=Release \
 && ninja -C /x-aas-sign aas-sign \
 && cp /x-aas-sign/aas-sign /usr/local/bin/
COPY src/sign-and-pack.sh /
CMD ["sh", "/sign-and-pack.sh"]

# A kit of one program, to try the signing before hours of building
FROM signer AS trial
COPY --from=build-launchers /out/bin/wasm-cc.exe $PREFIX/bin/
COPY --from=build-7z /dl/7z/7z.sfx /7z/

# The kit, for the same script to sign and pack
FROM signer AS signed
COPY --from=final $PREFIX/ $PREFIX/
COPY --from=final /7z/ /7z/

FROM final AS pack
RUN 7z a -mx=9 -mtm=- /wasmdevkit.7z $PREFIX
CMD ["cat", "/7z/7z.sfx", "/wasmdevkit.7z"]
