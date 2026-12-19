#!/bin/sh
# Build libunwind, libc++abi, and libc++ for wasm32-wasip1 into $SYSROOT as
# one variant: with exceptions (eh) or without (noeh), as ordinary objects
# or as LTO bitcode. Headers go to /x-libcxx/include/VARIANT for merging.
# usage: libcxx.sh eh|noeh [lto]
set -e
exn=$1
lto=${2:-}
triple=wasm32-wasip1
flags="--no-default-config --target=$triple $WASM_CFLAGS"
libdir=/$triple/$exn
runtimes="libcxx;libcxxabi"
exceptions=OFF

if [ "$exn" = eh ]; then
    exceptions=ON
    runtimes="libunwind;$runtimes"
    flags="$flags -fwasm-exceptions -mllvm -wasm-use-legacy-eh=false"
fi
if [ -n "$lto" ]; then
    flags="$flags -flto=full"
    libdir="$libdir/llvm-lto/$(clang -dumpversion)"
fi

build=/x-libcxx/$exn$lto
cmake -G Ninja -S /dl/llvm/runtimes -B "$build" \
    -DCMAKE_BUILD_TYPE=Release \
    -DCMAKE_AR=/native/bin/llvm-ar \
    -DCMAKE_ASM_FLAGS="$flags" \
    -DCMAKE_C_COMPILER=clang \
    -DCMAKE_C_COMPILER_WORKS=ON \
    -DCMAKE_C_FLAGS="$flags" \
    -DCMAKE_C_FLAGS_RELEASE="-O2 -DNDEBUG" \
    -DCMAKE_C_LINKER_DEPFILE_SUPPORTED=OFF \
    -DCMAKE_CXX_COMPILER=clang++ \
    -DCMAKE_CXX_COMPILER_WORKS=ON \
    -DCMAKE_CXX_FLAGS="$flags" \
    -DCMAKE_CXX_FLAGS_RELEASE="-O2 -DNDEBUG" \
    -DCMAKE_CXX_LINKER_DEPFILE_SUPPORTED=OFF \
    -DCMAKE_INSTALL_INCLUDEDIR="/x-libcxx/include/$exn$lto" \
    -DCMAKE_INSTALL_PREFIX="$SYSROOT" \
    -DCMAKE_NM=/native/bin/llvm-nm \
    -DCMAKE_POSITION_INDEPENDENT_CODE=OFF \
    -DCMAKE_RANLIB=/native/bin/llvm-ranlib \
    -DCMAKE_SYSROOT="$SYSROOT" \
    -DCMAKE_SYSTEM_NAME=WASI \
    -DCMAKE_SYSTEM_PROCESSOR=wasm32 \
    -DCMAKE_SYSTEM_VERSION=1 \
    -DLIBCXX_ABI_VERSION=2 \
    -DLIBCXX_CXX_ABI=libcxxabi \
    -DLIBCXX_ENABLE_ABI_LINKER_SCRIPT=OFF \
    -DLIBCXX_ENABLE_EXCEPTIONS=$exceptions \
    -DLIBCXX_ENABLE_FILESYSTEM=ON \
    -DLIBCXX_ENABLE_SHARED=OFF \
    -DLIBCXX_ENABLE_THREADS=ON \
    -DLIBCXX_ENABLE_TIME_ZONE_DATABASE=OFF \
    -DLIBCXX_HAS_EXTERNAL_THREAD_API=OFF \
    -DLIBCXX_HAS_MUSL_LIBC=OFF \
    -DLIBCXX_HAS_PTHREAD_API=ON \
    -DLIBCXX_HAS_WIN32_THREAD_API=OFF \
    -DLIBCXX_INCLUDE_BENCHMARKS=OFF \
    -DLIBCXX_INCLUDE_TESTS=OFF \
    -DLIBCXX_LIBDIR_SUFFIX="$libdir" \
    -DLIBCXXABI_ENABLE_EXCEPTIONS=$exceptions \
    -DLIBCXXABI_ENABLE_SHARED=OFF \
    -DLIBCXXABI_ENABLE_THREADS=ON \
    -DLIBCXXABI_HAS_EXTERNAL_THREAD_API=OFF \
    -DLIBCXXABI_HAS_PTHREAD_API=ON \
    -DLIBCXXABI_HAS_WIN32_THREAD_API=OFF \
    -DLIBCXXABI_INCLUDE_TESTS=OFF \
    -DLIBCXXABI_LIBDIR_SUFFIX="$libdir" \
    -DLIBCXXABI_SILENT_TERMINATE=ON \
    -DLIBCXXABI_USE_LLVM_UNWINDER=$exceptions \
    -DLIBUNWIND_ENABLE_SHARED=OFF \
    -DLIBUNWIND_ENABLE_THREADS=ON \
    -DLIBUNWIND_INCLUDE_TESTS=OFF \
    -DLIBUNWIND_LIBDIR_SUFFIX="$libdir" \
    -DLIBUNWIND_USE_COMPILER_RT=ON \
    -DLLVM_COMPILER_CHECKED=ON \
    -DLLVM_ENABLE_RUNTIMES="$runtimes" \
    -DLLVM_INCLUDE_TESTS=OFF \
    -DUNIX=ON
ninja -C "$build" install
