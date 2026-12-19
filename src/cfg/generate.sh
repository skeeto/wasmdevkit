#!/bin/sh
# Generate clang configuration files from the templates beside this script.
# usage: generate.sh DESTDIR LLVM_MAJOR
#
# clang names a configuration file after the target triple, normalized
# when the command prefix is a full triple (wasm32-wasip1 becomes
# wasm32-unknown-wasip1) but kept as-is for a bare architecture (wasm32).
set -e
dst=$1
major=$2
src=$(dirname "$0")

cp "$src/common.cfg.in" "$dst/wasmdevkit-common.cfg"
for arch in wasm32 wasm64; do
    for t in "" -clang++; do
        sed -e "s/@ARCH@/$arch/g" -e "s/@LLVM_MAJOR@/$major/g" \
            "$src/freestanding$t.cfg.in" >"$dst/$arch$t.cfg"
    done
done
for t in "" -clang++; do
    cp "$src/wasip1$t.cfg.in" "$dst/wasm32-unknown-wasip1$t.cfg"
done
