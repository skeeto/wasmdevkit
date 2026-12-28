# Built by run.sh through share/cmake/wasm32-wasip1.cmake, once with LTO,
# whose tests run under CMAKE_CROSSCOMPILING_EMULATOR, and once with debug
# info.
cmake_minimum_required(VERSION 3.20)
project(wasmdevkit-test C CXX)
enable_testing()
add_executable(hello ../hello.c)
add_executable(exceptions ../exceptions.cpp)
add_executable(mixed ../exceptions.cpp ../reactor.c)  # C++ with C in it
add_executable(clinked ../noexcept.cpp ../reactor.c)  # and linked as C
set_target_properties(clinked PROPERTIES LINKER_LANGUAGE C)
add_executable(cat ../cat.c)
file(WRITE ${CMAKE_CURRENT_BINARY_DIR}/input.txt "mounted\n")
add_test(NAME hello COMMAND hello)
set_tests_properties(hello PROPERTIES PASS_REGULAR_EXPRESSION "hello, wasi")
add_test(NAME exceptions COMMAND exceptions)
add_test(NAME mixed COMMAND mixed)
set_tests_properties(exceptions mixed PROPERTIES
  PASS_REGULAR_EXPRESSION "caught depth 5")
add_test(NAME clinked COMMAND clinked)
set_tests_properties(clinked PROPERTIES PASS_REGULAR_EXPRESSION "012")
add_test(NAME cat COMMAND cat input.txt)
set_tests_properties(cat PROPERTIES PASS_REGULAR_EXPRESSION "^mounted")
