# CMake toolchain file for wasmdevkit: freestanding wasm32 modules, with no
# libc and no entry point. Export functions with
# __attribute__((export_name("..."))).
#
#   cmake -DCMAKE_TOOLCHAIN_FILE=<wasmdevkit>/share/cmake/wasm32.cmake
set(CMAKE_SYSTEM_NAME Generic)
set(CMAKE_SYSTEM_PROCESSOR wasm32)
set(WASMDEVKIT_TRIPLE wasm32)
include("${CMAKE_CURRENT_LIST_DIR}/wasmdevkit-common.cmake")
