# wasm-debug: a source-level debugger for WebAssembly modules, x64 Windows
#
#   $ cmake -B build && cmake --build build
#
# Needs GCC 13 or Clang 17, or later: Swashm and the engine use GNU C++, so
# not MSVC. The two dependencies come from DEPS_DIR (deps/) if they are
# there, each as its source directory or as the archive named below. If
# not, DEPS says what to do:
#
#   FETCH  download it
#   LOCAL  stop: never the network, as the kit's Dockerfile builds it
#
# On other systems it builds only the tests: the engine is portable, the
# program is not.
#
# This is free and unencumbered software released into the public domain.
cmake_minimum_required(VERSION 3.25)
set(WASM_DEBUG_VERSION 0.1.0 CACHE STRING "Version: wasmdevkit's")
project(wasm-debug VERSION ${WASM_DEBUG_VERSION} LANGUAGES CXX)

# The dependencies, which the kit's Dockerfile pins too. It gives us the
# archives, so a version or a hash that differs stops its build.
set(SWASHM_VERSION 0.6.1)
set(SWASHM_SHA256  9016c5d7d580b8529f9941873f6c0af793cc1e11e4fb9f047dfd017d5693741c)

if(NOT CMAKE_CXX_COMPILER_ID MATCHES "^(GNU|Clang)$")
  message(FATAL_ERROR "wasm-debug: GCC or Clang required")
endif()
if(WIN32 AND NOT CMAKE_SIZEOF_VOID_P EQUAL 8)
  message(FATAL_ERROR "wasm-debug: x64 only")
endif()
if(NOT CMAKE_BUILD_TYPE AND NOT CMAKE_CONFIGURATION_TYPES)
  set(CMAKE_BUILD_TYPE Release)
endif()
set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)
set(CMAKE_CXX_SCAN_FOR_MODULES OFF)


# Dependencies

set(DEPS FETCH CACHE STRING "Dependencies not in DEPS_DIR: FETCH or LOCAL")
set_property(CACHE DEPS PROPERTY STRINGS FETCH LOCAL)
set(DEPS_DIR "${CMAKE_CURRENT_SOURCE_DIR}/deps" CACHE PATH
    "Where the dependencies' sources or archives may be")
string(TOUPPER "${DEPS}" deps)
if(NOT deps MATCHES "^(FETCH|LOCAL)$")
  message(FATAL_ERROR "DEPS is FETCH or LOCAL, not ${DEPS}")
endif()

# Declare NAME for FetchContent: DEPS_DIR/NAME, whose HEADER must define
# MACRO as VERSION; else the archive DEPS_DIR/FILE; else BASE/FILE. What
# follows is FetchContent_Declare's, for an archive.
include(FetchContent)
macro(dep name version sha256 base file header macro)
  string(TOUPPER ${name} upper)
  set(url "${base}/${file}")
  if(EXISTS "${DEPS_DIR}/${name}/${header}")
    set(url "${DEPS_DIR}/${name}")
    get_filename_component(FETCHCONTENT_SOURCE_DIR_${upper} "${url}" ABSOLUTE)
    file(STRINGS "${url}/${header}" line REGEX "^#define +${macro} ")
    if(NOT line MATCHES "\"${version}\"")
      set(level WARNING)      # perhaps on purpose, to try another
      if(deps STREQUAL "LOCAL")
        set(level FATAL_ERROR)
      endif()
      message(${level} "${url} is not ${name} ${version}: ${line}")
    endif()
  elseif(EXISTS "${DEPS_DIR}/${file}")
    set(url "${DEPS_DIR}/${file}")
  elseif(deps STREQUAL "LOCAL")
    message(FATAL_ERROR "DEPS=LOCAL, but \"${DEPS_DIR}\" (DEPS_DIR) has "
                        "neither ${name}/ nor ${file}")
  endif()
  message(STATUS "${name} ${version}: ${url}")
  FetchContent_Declare(${name} URL "${url}" URL_HASH SHA256=${sha256} ${ARGN})
  FetchContent_MakeAvailable(${name})
endmacro()

# Until a release of Swashm has them, the patches that guest.cpp needs
set(patches)
find_program(PATCH patch REQUIRED)
foreach(name stdio listing waits)
  list(APPEND patches COMMAND "${PATCH}" -p1 -i
       "${CMAKE_CURRENT_SOURCE_DIR}/../src/swashm/${name}.patch")
endforeach()
list(POP_FRONT patches)
dep(swashm ${SWASHM_VERSION} ${SWASHM_SHA256}
    https://github.com/skeeto/swashm/releases/download/v${SWASHM_VERSION}
    swashm-${SWASHM_VERSION}.tar.gz swashm.h SWASHM_VERSION
    PATCH_COMMAND ${patches})
if(NOT EXISTS "${swashm_SOURCE_DIR}/wasi/listing.cpp")
  message(FATAL_ERROR "${swashm_SOURCE_DIR} lacks src/swashm's patches")
endif()


# Flags of our own translation units. Swashm's library keeps its own.

add_library(coreflags INTERFACE)
target_include_directories(coreflags INTERFACE "${CMAKE_CURRENT_SOURCE_DIR}")
target_compile_options(coreflags INTERFACE
  -fno-exceptions -fno-rtti -fno-threadsafe-statics
  -Wall -Wextra -Wno-unused-parameter -Wno-unused-function
  "$<$<CONFIG:Release>:-O2>"
  "$<$<CONFIG:Debug>:-g3;-Og;-fsanitize=undefined;-fsanitize-trap>")
if(CMAKE_CXX_COMPILER_ID STREQUAL "GNU")
  # GCC 16.2 at -O3 lost a line number in Prospero, whose files these are
  target_compile_options(coreflags INTERFACE -fno-ipa-bit-cp)
endif()
target_link_options(coreflags INTERFACE
  "$<$<CONFIG:Debug>:-fsanitize=undefined;-fsanitize-trap>")
target_link_libraries(coreflags INTERFACE swashm::swashm)

# guest.cpp has Swashm's WASI host, whose flags are Swashm's own for it
# (wasi/CMakeLists.txt).
function(guestobject name)
  add_library(${name} OBJECT guest.cpp)
  target_link_libraries(${name} PRIVATE coreflags)
  target_compile_definitions(${name} PRIVATE WASM_DEBUG_GUEST ${ARGN})
  target_compile_options(${name} PRIVATE
    -fno-stack-protector -ffp-contract=off -fno-math-errno)
endfunction()


# Tests, on any system. The guests are made by the kit's compilers, if they
# are in PATH, so that a change of the toolchain that breaks the debugger
# shows. Without them there are only Prospero's own modules to try.

enable_testing()
include(ProcessorCount)
set(TESTS  "${CMAKE_CURRENT_SOURCE_DIR}/tests")
set(GUESTS "${CMAKE_CURRENT_BINARY_DIR}/guests")

guestobject(guesttest GUESTTEST)
function(testprogram name source)
  add_executable(${name} ${source} $<TARGET_OBJECTS:guesttest>)
  target_link_libraries(${name} PRIVATE coreflags)
  target_compile_definitions(${name} PRIVATE GUESTTEST
    TESTS="${TESTS}" GUESTS="${GUESTS}")
  if(WIN32)
    target_link_options(${name} PRIVATE -static)
    target_link_libraries(${name} PRIVATE ntdll bcrypt)
  else()
    find_package(Threads REQUIRED)
    target_link_libraries(${name} PRIVATE Threads::Threads)
  endif()
endfunction()
testprogram(main_test  main_test.cpp)
testprogram(guest_test tests/guest_test.cpp)
testprogram(joint_test tests/joint_test.cpp)

# All of them from one kit, as another program of a name may come first
find_program(KIT_wasm_cc wasm-cc)
get_filename_component(kit "${KIT_wasm_cc}" DIRECTORY)
set(missing)
foreach(tool wasm-cc wasm-c++ wasm32-cc wasm64-cc wat2wasm)
  string(MAKE_C_IDENTIFIER "KIT_${tool}" var)
  find_program(${var} ${tool} PATHS "${kit}" NO_DEFAULT_PATH)
  if(NOT ${var})
    list(APPEND missing ${tool})
  endif()
endforeach()

if(missing)
  message(STATUS "Few tests, as the kit is not in PATH: ${missing}")
  add_test(NAME engine COMMAND main_test)
else()
  set(guests)
  # OUTPUT.wasm of a source by one of the kit's commands, with flags
  function(guest output source tool)
    string(MAKE_C_IDENTIFIER "KIT_${tool}" var)
    add_custom_command(OUTPUT "${GUESTS}/${output}.wasm"
      COMMAND "${${var}}" ${ARGN} -o "${GUESTS}/${output}.wasm"
              "${TESTS}/guests/${source}"
      DEPENDS "${TESTS}/guests/${source}" VERBATIM)
    set(guests ${guests} "${GUESTS}/${output}.wasm" PARENT_SCOPE)
  endfunction()
  foreach(name bulk clock echo fileio files flood hello loop poller sleeper trap)
    guest(${name} ${name}.c wasm-cc -g -O0)
  endforeach()
  guest(thrower thrower.cpp wasm-c++ -g -O0)
  guest(reactor reactor.c   wasm-cc  -g -O0 -mexec-model=reactor)
  guest(nest    nest.c      wasm32-cc -g -O0)
  guest(simd    simd.c      wasm32-cc -g -O0)
  guest(free32  free.c      wasm32-cc -g -O0)
  guest(free64  free.c      wasm64-cc -g -O0)
  guest(imports free.c      wasm32-cc -g -O0 -Wl,--import-memory,--import-table)
  guest(shared  free.c      wasm32-cc -g -O0 -matomics
                            -Wl,--shared-memory,--max-memory=1048576)
  guest(exports32 exports.c wasm32-cc -g -O0 -Wl,--export-all)
  guest(exports64 exports.c wasm64-cc -g -O0 -Wl,--export-all)
  guest(refs    refs.wat    wat2wasm --debug-names)
  guest(raw     raw.wat     wat2wasm --debug-names)
  foreach(level O0 O2 Og)
    foreach(name app loops session throws calls spin long)
      guest(${name}-${level} ${name}.cpp wasm-c++ -g -${level})
    endforeach()
  endforeach()
  file(MAKE_DIRECTORY "${GUESTS}/mnt")
  file(WRITE "${GUESTS}/mnt/input.txt" "some text in a file\n")
  add_custom_target(guests DEPENDS ${guests})

  add_test(NAME guests COMMAND "${CMAKE_COMMAND}" --build "${CMAKE_BINARY_DIR}"
           --target guests)
  set_tests_properties(guests PROPERTIES FIXTURES_SETUP guests)
  # In parts of a minute at most, to run beside each other
  function(guesttest name program)
    add_test(NAME ${name} COMMAND ${program} ${ARGN})
    set_tests_properties(${name} PROPERTIES FIXTURES_REQUIRED guests
                         TIMEOUT 300)
  endfunction()
  guesttest(engine        main_test)
  guesttest(guest-run     guest_test "${GUESTS}" run fault restart kill limits)
  guesttest(guest-stop    guest_test "${GUESTS}" pause step write)
  guesttest(guest-call    guest_test "${GUESTS}" exports imports command listing
                          answers)
  guesttest(guest-way     guest_test "${GUESTS}" way)
  guesttest(guest-stress  guest_test "${GUESTS}" stress)
  guesttest(joint-stops   joint_test "${GUESTS}" session raw here waits pause throw
                          return unwind count marks close dying kill cost)
  guesttest(joint-long    joint_test "${GUESTS}" long)
  guesttest(joint-same    joint_test "${GUESTS}" same)
  guesttest(joint-jitter  joint_test "${GUESTS}" jitter)
  if(WIN32)
    guesttest(guest-block guest_test "${GUESTS}" blocked orphan)
    # It holds up whoever opens the file that these read
    set_tests_properties(guest-block guest-run guest-call guest-stress
                         PROPERTIES RESOURCE_LOCK input.txt)
  endif()
endif()
