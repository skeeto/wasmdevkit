# Shared part of the wasmdevkit CMake toolchain files: wasm32.cmake,
# wasm64.cmake, and wasm32-wasip1.cmake. Not a toolchain file by itself.
if(NOT WASMDEVKIT_TRIPLE)
  message(FATAL_ERROR "use wasm32.cmake, wasm64.cmake, or wasm32-wasip1.cmake")
endif()
get_filename_component(WASMDEVKIT_ROOT "${CMAKE_CURRENT_LIST_DIR}/../.." ABSOLUTE)
set(_wasmdevkit_exe "")
if(CMAKE_HOST_SYSTEM_NAME STREQUAL "Windows")
  set(_wasmdevkit_exe .exe)
endif()
set(_wasmdevkit "${WASMDEVKIT_ROOT}/bin/${WASMDEVKIT_TRIPLE}")

set(CMAKE_C_COMPILER "${_wasmdevkit}-cc${_wasmdevkit_exe}")
set(CMAKE_CXX_COMPILER "${_wasmdevkit}-c++${_wasmdevkit_exe}")
set(CMAKE_ASM_COMPILER "${_wasmdevkit}-cc${_wasmdevkit_exe}")
foreach(tool AR RANLIB NM OBJCOPY OBJDUMP READELF STRIP ADDR2LINE)
  string(TOLOWER ${tool} name)
  set(CMAKE_${tool} "${_wasmdevkit}-${name}${_wasmdevkit_exe}" CACHE FILEPATH "")
endforeach()
# Archivers for INTERPROCEDURAL_OPTIMIZATION (LTO), which would otherwise
# search PATH for llvm-ar and could find another LLVM's
foreach(lang C CXX)
  set(CMAKE_${lang}_COMPILER_AR "${CMAKE_AR}" CACHE FILEPATH "")
  set(CMAKE_${lang}_COMPILER_RANLIB "${CMAKE_RANLIB}" CACHE FILEPATH "")
endforeach()

set(CMAKE_FIND_ROOT_PATH_MODE_PROGRAM NEVER)
set(CMAKE_FIND_ROOT_PATH_MODE_LIBRARY ONLY)
set(CMAKE_FIND_ROOT_PATH_MODE_INCLUDE ONLY)
set(CMAKE_FIND_ROOT_PATH_MODE_PACKAGE ONLY)
