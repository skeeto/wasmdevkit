# CMake toolchain file for wasmdevkit: freestanding wasm64 modules, with no
# libc and no entry point. Export functions with
# __attribute__((export_name("..."))).
#
#   cmake -DCMAKE_TOOLCHAIN_FILE=<wasmdevkit>/share/cmake/wasm64.cmake
set(CMAKE_SYSTEM_NAME Generic)
set(CMAKE_SYSTEM_PROCESSOR wasm64)
set(WASMDEVKIT_TRIPLE wasm64)
include("${CMAKE_CURRENT_LIST_DIR}/wasmdevkit-common.cmake")
