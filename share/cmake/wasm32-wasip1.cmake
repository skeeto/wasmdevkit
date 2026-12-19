# CMake toolchain file for wasmdevkit: WASI preview 1 programs
#
#   cmake -DCMAKE_TOOLCHAIN_FILE=<wasmdevkit>/share/cmake/wasm32-wasip1.cmake
set(CMAKE_SYSTEM_NAME WASI)
set(CMAKE_SYSTEM_VERSION 1)
set(CMAKE_SYSTEM_PROCESSOR wasm32)
set(WASMDEVKIT_TRIPLE wasm32-wasip1)
include("${CMAKE_CURRENT_LIST_DIR}/wasmdevkit-common.cmake")
set(CMAKE_FIND_ROOT_PATH "${WASMDEVKIT_ROOT}/share/wasi-sysroot")
# Run programs, for try_run and ctest, under Swashm's WASI host with the
# working directory mounted, so that relative paths work.
set(CMAKE_CROSSCOMPILING_EMULATOR "${_wasmdevkit}-run${_wasmdevkit_exe};-d;.")
