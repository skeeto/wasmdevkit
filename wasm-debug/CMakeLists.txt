# wasm-debug: a source-level debugger for WebAssembly modules, x64 Windows
#
#   $ cmake -G Ninja -B build && cmake --build build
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
if(WIN32)
  enable_language(RC)
endif()

# The dependencies, which the kit's Dockerfile pins too. It gives us the
# archives, so a version or a hash that differs stops its build.
set(SWASHM_VERSION 0.6.2)
set(SWASHM_SHA256  1b1a73e4195a666c25e4d7382bcda5380fc9402cf0059003aa815ade38d9981e)
set(IMGUI_VERSION  1.93.0)                                    # docking branch
set(IMGUI_COMMIT   b916186e66aa3c02b72c6ca17455516512ed8049)  # v1.93.0-docking
set(IMGUI_SHA256   a8e9ed7adb544e2d528722e96a229272716fb9e220a4b9e2ceee5469d548f562)

if(NOT CMAKE_CXX_COMPILER_ID MATCHES "^(GNU|Clang|AppleClang)$")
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
# MACRO as VERSION; else the archive DEPS_DIR/FILE; else BASE/FILE.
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
  FetchContent_Declare(${name} URL "${url}" URL_HASH SHA256=${sha256})
  FetchContent_MakeAvailable(${name})
  if(IS_DIRECTORY "${url}")
    unset(FETCHCONTENT_SOURCE_DIR_${upper} CACHE)  # or it's kept for good
  endif()
endmacro()

dep(swashm ${SWASHM_VERSION} ${SWASHM_SHA256}
    https://github.com/skeeto/swashm/releases/download/v${SWASHM_VERSION}
    swashm-${SWASHM_VERSION}.tar.gz swashm.h SWASHM_VERSION)
if(WIN32)
  dep(imgui ${IMGUI_VERSION} ${IMGUI_SHA256}
      https://github.com/ocornut/imgui/archive
      ${IMGUI_COMMIT}.tar.gz imgui.h IMGUI_VERSION)
endif()


# Flags of our own translation units. Swashm's library and ImGui keep
# theirs.

add_library(coreflags INTERFACE)
target_include_directories(coreflags INTERFACE "${CMAKE_CURRENT_SOURCE_DIR}")
target_compile_options(coreflags INTERFACE
  -fno-exceptions -fno-rtti -fno-threadsafe-statics
  -Wall -Wextra -Wconversion -Wno-sign-conversion
  -Wno-unused-parameter -Wno-unused-function
  "$<$<CONFIG:Release>:-O2>"
  "$<$<CONFIG:Debug>:-g3;-Og;-fsanitize=undefined;-fsanitize-trap>")
if(CMAKE_CXX_COMPILER_ID STREQUAL "GNU")
  # GCC 16.2 at -O3 lost a line number in Prospero, whose files these are
  target_compile_options(coreflags INTERFACE -fno-ipa-bit-cp)
endif()
target_link_options(coreflags INTERFACE
  "$<$<CONFIG:Debug>:-fsanitize=undefined;-fsanitize-trap>")
target_link_libraries(coreflags INTERFACE swashm::swashm)
# Debug builds, and tests always, check arenas for aliasing (arenacheck.cpp)
target_compile_definitions(coreflags INTERFACE
  "$<$<CONFIG:Debug>:PROSPERO_ARENACHECK=1>")

# guest.cpp has Swashm's WASI host, whose flags are Swashm's own for it
# (wasi/CMakeLists.txt).
function(guestobject name)
  add_library(${name} OBJECT guest.cpp)
  target_link_libraries(${name} PRIVATE coreflags)
  target_compile_definitions(${name} PRIVATE WASM_DEBUG_GUEST ${ARGN})
  target_compile_options(${name} PRIVATE
    -fno-stack-protector -ffp-contract=off -fno-math-errno)
endfunction()


# The platform's threads, which guest.cpp needs too
if(WIN32)
  add_library(threads OBJECT threads_win32.cpp)
elseif(APPLE)
  add_library(threads OBJECT threads_darwin.cpp)
else()
  add_library(threads OBJECT threads_linux.cpp)
endif()
target_link_libraries(threads PRIVATE coreflags)


# The program

if(WIN32)
  add_library(imgui STATIC
    ${imgui_SOURCE_DIR}/imgui.cpp
    ${imgui_SOURCE_DIR}/imgui_draw.cpp
    ${imgui_SOURCE_DIR}/imgui_tables.cpp
    ${imgui_SOURCE_DIR}/imgui_widgets.cpp
    ${imgui_SOURCE_DIR}/backends/imgui_impl_dx11.cpp
    ${imgui_SOURCE_DIR}/backends/imgui_impl_win32.cpp)
  target_include_directories(imgui SYSTEM PUBLIC
    ${imgui_SOURCE_DIR} ${imgui_SOURCE_DIR}/backends)
  target_compile_definitions(imgui PUBLIC
    IMGUI_USER_CONFIG="${CMAKE_CURRENT_SOURCE_DIR}/imconfig.h")
  target_compile_options(imgui PRIVATE
    -fno-exceptions -fno-rtti -fno-threadsafe-statics
    "$<$<CONFIG:Release>:-O2>")
  target_link_libraries(imgui PUBLIC
    d3d11 d3dcompiler dwmapi gdi32 imm32 shell32 user32)

  # Icon, version, manifest and fonts
  configure_file(assets/wasm-debug.manifest.in wasm-debug.manifest @ONLY)
  configure_file(assets/wasm-debug.rc.in wasm-debug.rc @ONLY)
  set(rc "${CMAKE_CURRENT_BINARY_DIR}/wasm-debug.rc")
  file(GLOB assets CONFIGURE_DEPENDS assets/*)
  set_property(SOURCE "${rc}" PROPERTY OBJECT_DEPENDS "${assets}")
  # Alone, without include directories: windres fails if one has a space
  add_library(resources OBJECT "${rc}")

  guestobject(guest)
  function(windowprogram name)
    add_library(${name}-edge OBJECT gui_win32.cpp)
    target_link_libraries(${name}-edge PRIVATE imgui)
    target_compile_definitions(${name}-edge PRIVATE WASM_DEBUG_EDGE ${ARGN})
    target_compile_options(${name}-edge PRIVATE
      -fno-exceptions -fno-rtti -Wall -Wextra -Wno-unused-parameter
      -Wno-missing-field-initializers "$<$<CONFIG:Release>:-O2>")
    add_executable(${name} WIN32 main_win32.cpp $<TARGET_OBJECTS:${name}-edge>
                   $<TARGET_OBJECTS:guest> $<TARGET_OBJECTS:threads>
                   $<TARGET_OBJECTS:resources>)
    target_link_libraries(${name} PRIVATE coreflags imgui
      bcrypt comdlg32 kernel32 ntdll)
    target_compile_definitions(${name} PRIVATE
      WASM_DEBUG_VERSION="${PROJECT_VERSION}" ${ARGN})
    # No runtime DLLs, and a zero timestamp: the same sources, the same program
    target_link_options(${name} PRIVATE -static -Wl,--no-insert-timestamp)
  endfunction()
  windowprogram(wasm-debug)
  install(TARGETS wasm-debug)
endif()


# Tests, on any system. The guests are made by the kit's compilers, if they
# are in PATH, so that a change of the toolchain that breaks the debugger
# shows. Without them there are only Prospero's own modules to try.

enable_testing()
set(TESTS  "${CMAKE_CURRENT_SOURCE_DIR}/tests")
set(GUESTS "${CMAKE_CURRENT_BINARY_DIR}/guests")

guestobject(guesttest GUESTTEST)
function(testprogram name source)
  add_executable(${name} ${source} $<TARGET_OBJECTS:guesttest>
                 $<TARGET_OBJECTS:threads>)
  target_link_libraries(${name} PRIVATE coreflags)
  target_compile_definitions(${name} PRIVATE GUESTTEST PROSPERO_ARENACHECK=1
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
testprogram(session_test tests/session_test.cpp)
testprogram(values_test tests/values_test.cpp)
testprogram(thrown_test tests/thrown_test.cpp)
testprogram(fuzz_test main_fuzz.cpp)
file(GLOB found CONFIGURE_DEPENDS "${TESTS}/fuzz/*")  # what fuzzers have
if(WIN32)
  # The program, driven by a script (tests/script.cpp), in a hidden window
  windowprogram(window_test
    WASM_DEBUG_SCRIPT PROSPERO_ARENACHECK=1 TESTS="${TESTS}")
endif()

# All of them from one kit, as another program of a name may come first
find_program(KIT_wasm_cc wasm-cc)
get_filename_component(kit "${KIT_wasm_cc}" DIRECTORY)
set(missing)
foreach(tool wasm-cc wasm-c++ wasm32-cc wasm32-c++ wasm64-cc wasm64-c++
             wat2wasm wasm-as wasm-opt)
  string(MAKE_C_IDENTIFIER "KIT_${tool}" var)
  find_program(${var} ${tool} PATHS "${kit}" NO_DEFAULT_PATH)
  if(NOT ${var})
    list(APPEND missing ${tool})
  endif()
endforeach()

if(missing)
  message(STATUS "Few tests, as the kit is not in PATH: ${missing}")
  add_test(NAME engine COMMAND main_test)
  add_test(NAME fuzz COMMAND fuzz_test ${found})
else()
  set(guests)
  set(headers "${TESTS}/guests/checked.h" "${TESTS}/guests/exprs.h"
              "${TESTS}/guests/other.c" "${TESTS}/guests/kind.cpp"
              "${TESTS}/guests/unit.c"
              "${TESTS}/guests/two.h" "${TESTS}/guests/more/two.h"
              "${TESTS}/guests/include/c++/shelf.h")
  # OUTPUT.wasm of a source by one of the kit's commands, with flags
  function(guest output source tool)
    string(MAKE_C_IDENTIFIER "KIT_${tool}" var)
    add_custom_command(OUTPUT "${GUESTS}/${output}.wasm"
      COMMAND "${${var}}" ${ARGN} -o "${GUESTS}/${output}.wasm"
              "${TESTS}/guests/${source}"
      DEPENDS "${TESTS}/guests/${source}" ${headers} VERBATIM)
    set(guests ${guests} "${GUESTS}/${output}.wasm" PARENT_SCOPE)
  endfunction()
  foreach(name asker asks blocks bulk clock echo fileio files flood hello loop
               marks poller same sleeper talk trap two)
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
  guest(bytes32 bytes.c     wasm32-cc -g -O0)
  guest(bytes64 bytes.c     wasm64-cc -g -O0)
  guest(bump32  bump.c      wasm32-cc -g -O0)
  guest(bump64  bump.c      wasm64-cc -g -O0)
  guest(ctor    ctor.cpp    wasm32-c++ -g -O0)
  guest(signs   signs.cpp   wasm32-c++ -g -O0)
  guest(units   units.c     wasm-cc -g -O0 "${TESTS}/guests/unit.c")
  guest(bare    hello.c     wasm-cc -O2 -Wl,--strip-debug)
  guest(bare32  free.c      wasm32-cc -O1 -Wl,--strip-debug)
  guest(object  bytes.c     wasm32-cc -c)
  guest(style   style.cpp   wasm32-c++ -g -O0 -std=c++20)
  guest(traps   traps.c     wasm32-cc -g -O2 -fsanitize=undefined -fsanitize-trap)
  guest(mute    exports.c   wasm32-cc -g -O0)
  guest(legacy  thrower.cpp wasm-c++ -mllvm -wasm-use-legacy-eh=true
                            -Wl,-mllvm,-wasm-use-legacy-eh=true)
  guest(mine32  mine.cpp    wasm32-c++ -g -O0)
  guest(mine64  mine.cpp    wasm64-c++ -g -O0)
  guest(odd32   odd.cpp     wasm32-c++ -g -O0)
  guest(odd64   odd.cpp     wasm64-c++ -g -O0)
  guest(args32  args.cpp    wasm32-c++ -g -O0 -std=c++20)
  guest(args64  args.cpp    wasm64-c++ -g -O0 -std=c++20)
  guest(gone    gone.cpp    wasm32-c++ -g -O2)
  foreach(bits 32 64)
    set(other "${TESTS}/guests/other.c")  # with types of the same names
    guest(exprs-c${bits}   exprs.c   wasm${bits}-cc  -g -O0 -std=c23 -w "${other}")
    guest(exprs-cpp${bits} exprs.cpp wasm${bits}-c++ -g -O0 -std=c++23 -w "${other}")
    guest(names${bits}     names.cpp wasm${bits}-c++ -g -O0 -std=c++23 -w)
    guest(wide-c${bits}    wide.c    wasm${bits}-cc  -g -O0 -std=c23 -w)
    guest(wide-cpp${bits}  wide.c    wasm${bits}-c++ -x c++ -g -O0 -std=c++23 -w)
  endforeach()
  guest(refs    refs.wat    wat2wasm --debug-names)
  guest(raw     raw.wat     wat2wasm --debug-names)
  guest(empty   empty.wat   wat2wasm)
  foreach(level O0 O2 Og)
    foreach(name app loops session throws calls spin long first lines)
      guest(${name}-${level} ${name}.cpp wasm-c++ -g -${level})
    endforeach()
  endforeach()
  guest(tags     tags.wat    wat2wasm --debug-names)
  guest(spins    spins.wat   wat2wasm --debug-names)
  guest(nonnull  nonnull.wat wasm-as  -g -all --disable-custom-descriptors
        --disable-compact-imports)
  guest(pads     pads.wat    wat2wasm --debug-names)
  guest(nameless pads.wat    wat2wasm)
  guest(type64   type64.wat  wat2wasm --debug-names)
  guest(badseg   badseg.wat  wat2wasm)
  guest(ownbase  ownbase.cpp wasm-c++ -g -O0)
  guest(plain    throws.cpp  wasm-c++ -O0)
  guest(onetry   onetry.cpp  wasm-c++ -O2)  # which has wasm-opt go over it
  guest(onelto   onetry.cpp  wasm-c++ -O2 -flto)
  guest(deep64   deep64.c    wasm64-cc -g -O0)
  guest(eh64     eh64.cpp    wasm64-c++ -g -O0 -std=c++20 -fexceptions -fwasm-exceptions
        -frtti -mllvm -wasm-enable-eh -mllvm -wasm-use-legacy-eh=false)
  guest(ways     ways.cpp    wasm-c++ -g -O0)
  guest(nodebug  nodebug.cpp wasm-c++ -c -O0)
  guest(foreign  foreign.cpp wasm-c++ -g -O0 "${GUESTS}/nodebug.wasm")
  add_custom_command(OUTPUT "${GUESTS}/foreign.wasm" APPEND
    DEPENDS "${GUESTS}/nodebug.wasm")
  foreach(level O0 Og O1 O2 O3 Os)
    guest(funcs-${level} funcs.cpp wasm-c++ -g -${level})
  endforeach()
  guest(funcs-lto funcs.cpp wasm-c++ -g -O2 -flto)
  foreach(level O0 O2 Os)
    guest(whats-${level} whats.cpp wasm-c++ -g -${level} -std=c++20)
  endforeach()
  foreach(level O0 O1 O2 O3 Og Os Oz lto)
    set(flags -g -${level})
    if(level STREQUAL lto)
      set(flags -g -O2 -flto)
    endif()
    guest(catches-${level} catches.cpp wasm-c++ ${flags})
    if(level MATCHES "O0|O2|Os|lto")
      guest(resumes-${level} resumes.cpp wasm-c++ ${flags} -std=c++20)
      guest(jumps-${level}   jumps.c     wasm-cc  ${flags})
      guest(jumpers-${level} jumpers.cpp wasm-c++ ${flags})
      guest(kinds-${level}   kinds.cpp   wasm-c++ ${flags} "${TESTS}/guests/kind.cpp")
    endif()
  endforeach()
  # The pads made anew, with the C++ runtime's functions inline in them
  add_custom_command(OUTPUT "${GUESTS}/inlined.wasm"
    COMMAND "${KIT_wasm_opt}" --strip-dwarf -g -O2 --always-inline-max-function-size=100
            "${GUESTS}/catches-O2.wasm" -o "${GUESTS}/inlined.wasm"
    DEPENDS "${GUESTS}/catches-O2.wasm" VERBATIM)
  list(APPEND guests "${GUESTS}/inlined.wasm")
  foreach(level O0 O2)
    guest(faults-${level} faults.cpp wasm-c++ -g -${level} -Wno-everything
          -D_LIBCPP_HARDENING_MODE=_LIBCPP_HARDENING_MODE_FAST)
    guest(checks-${level} checks.cpp wasm-c++ -g -${level} -Wno-everything
          -fsanitize=undefined -fsanitize-trap -fno-sanitize-merge)
  endforeach()
  guest(holds   holds.cpp   wasm-c++ -g -O0 -std=c++26 -w -mexec-model=reactor)
  foreach(level O0 Og O2)
    guest(types-${level} types.cpp wasm-c++ -g -${level} -std=c++26)
    set(flags -g -${level} "-I${TESTS}/guests/include")
    guest(visits-${level}   visits.cpp wasm-c++ ${flags})
    guest(visits-${level}ub visits.cpp wasm-c++ ${flags} -fsanitize=undefined
          -fsanitize-trap -fno-sanitize-merge)
  endforeach()
  # Two builds of one program, by a relative path, so that it may be moved
  foreach(build edit1 edit2 again1 again2)
    string(REGEX REPLACE "[0-9]" "" name ${build})
    configure_file("${TESTS}/guests/${build}/${name}.c"
                   "${GUESTS}/${build}/${name}.c" COPYONLY)
    add_custom_command(OUTPUT "${GUESTS}/${build}/${name}.wasm"
      COMMAND "${KIT_wasm_cc}" -g -O0 -ffile-compilation-dir=. -o ${name}.wasm
              ${name}.c
      WORKING_DIRECTORY "${GUESTS}/${build}"
      DEPENDS "${GUESTS}/${build}/${name}.c" VERBATIM)
    list(APPEND guests "${GUESTS}/${build}/${name}.wasm")
  endforeach()
  file(MAKE_DIRECTORY "${GUESTS}/mnt")
  file(CONFIGURE OUTPUT "${GUESTS}/mnt/input.txt" NEWLINE_STYLE LF
       CONTENT "some text in a file\n")
  file(CONFIGURE OUTPUT "${GUESTS}/mnt/in put.txt" NEWLINE_STYLE LF
       CONTENT "some text in a file\n")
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
  guesttest(guest-stop    guest_test "${GUESTS}" pause step write streams)
  guesttest(guest-call    guest_test "${GUESTS}" exports imports command listing
                          answers)
  guesttest(guest-way     guest_test "${GUESTS}" way)
  guesttest(guest-stress  guest_test "${GUESTS}" stress)
  guesttest(session       session_test "${GUESTS}" "${CMAKE_CURRENT_BINARY_DIR}/scratch")
  add_test(NAME scratch COMMAND "${CMAKE_COMMAND}" -E rm -rf
           "${CMAKE_CURRENT_BINARY_DIR}/scratch")
  set_tests_properties(scratch PROPERTIES FIXTURES_SETUP scratch)
  set_tests_properties(session PROPERTIES FIXTURES_REQUIRED "guests;scratch")
  guesttest(values        values_test "${GUESTS}")
  guesttest(damage        values_test "${GUESTS}" damage 40 1)
  guesttest(thrown        thrown_test "${GUESTS}")
  guesttest(thrown-damage thrown_test "${GUESTS}" damage 40 1)
  set(small ${guests})
  list(FILTER small EXCLUDE REGEX "/(types-|holds)")  # which need more than ROOM_SIZE
  guesttest(fuzz          fuzz_test ${found} ${small})
  guesttest(joint-stops   joint_test "${GUESTS}" session raw here waits pause throw
                          return unwind count marks lines visits close dying
                          kill cost)
  guesttest(joint-long    joint_test "${GUESTS}" long)
  guesttest(joint-same    joint_test "${GUESTS}" same)
  guesttest(joint-jitter  joint_test "${GUESTS}" jitter)
  guesttest(guest-block   guest_test "${GUESTS}" blocked orphan)
  if(WIN32)
    # Layouts that were saved, good ones and damaged
    add_test(NAME layouts COMMAND "${CMAKE_COMMAND}" -E copy_directory
             "${GUESTS}/layouts" "${GUESTS}/cfg")  # as each window saves its own over it
    set_tests_properties(layouts PROPERTIES FIXTURES_SETUP layouts)
    file(GLOB layouts CONFIGURE_DEPENDS "${TESTS}/layouts/*.ini")
    foreach(layout ${layouts})
      get_filename_component(name "${layout}" NAME_WE)
      configure_file("${layout}" "${GUESTS}/layouts/${name}/wasm-debug/layout.ini" COPYONLY)
      set(script docked)
      if(EXISTS "${TESTS}/layouts/${name}.txt")
        set(script "${name}")
      endif()
      guesttest(layout-${name} window_test hello.wasm)
      set_tests_properties(layout-${name} PROPERTIES WORKING_DIRECTORY "${GUESTS}"
        FIXTURES_REQUIRED "guests;layouts" ENVIRONMENT
        "WASM_DEBUG_SCRIPT=${TESTS}/layouts/${script}.txt;XDG_CONFIG_HOME=${GUESTS}/cfg/${name}")
    endforeach()
    # A folder whose name is longer in UTF-8 than in UTF-16. It's there only
    # for its test, as w64devkit's rm can't remove it. The COST has ctest -j
    # remove it soon, not among the last.
    string(REPEAT "開" 110 wide)
    add_test(NAME wide COMMAND "${CMAKE_COMMAND}" -E make_directory "${GUESTS}/${wide}")
    add_test(NAME wide-gone COMMAND "${CMAKE_COMMAND}" -E rm -rf "${GUESTS}/${wide}")
    set_tests_properties(wide PROPERTIES FIXTURES_SETUP wide FIXTURES_REQUIRED guests)
    set_tests_properties(wide-gone PROPERTIES FIXTURES_CLEANUP wide COST 1000)
    guesttest(folder-wide window_test ../hello.wasm)
    set_tests_properties(folder-wide PROPERTIES WORKING_DIRECTORY "${GUESTS}/${wide}"
      FIXTURES_REQUIRED "guests;wide" ENVIRONMENT
      "WASM_DEBUG_SCRIPT=${TESTS}/scripts/begin.txt;XDG_CONFIG_HOME=")
    # Scripts for the window, each with the command that it begins with
    file(GLOB scripts CONFIGURE_DEPENDS "${TESTS}/scripts/*.txt")
    foreach(script ${scripts})
      get_filename_component(name "${script}" NAME_WE)
      file(STRINGS "${script}" command REGEX "^# command: " LIMIT_COUNT 1)
      string(REPLACE "# command: " "" command "${command}")
      separate_arguments(command WINDOWS_COMMAND "${command}")
      guesttest(window-${name} window_test ${command})
      set_tests_properties(window-${name} PROPERTIES WORKING_DIRECTORY "${GUESTS}"
        ENVIRONMENT "WASM_DEBUG_SCRIPT=${script};XDG_CONFIG_HOME=")
    endforeach()
    # What is saved, by a window and then by another
    set(saved "${GUESTS}/cfg/saved")
    add_test(NAME saved COMMAND "${CMAKE_COMMAND}" -E rm -rf "${saved}")
    set_tests_properties(saved PROPERTIES FIXTURES_SETUP saved)
    foreach(script first then)
      guesttest(saved-${script} window_test app-O0.wasm)
      set_tests_properties(saved-${script} PROPERTIES WORKING_DIRECTORY "${GUESTS}"
        FIXTURES_REQUIRED "guests;saved" ENVIRONMENT
        "WASM_DEBUG_SCRIPT=${TESTS}/scripts/saved/${script}.txt;XDG_CONFIG_HOME=${saved}")
    endforeach()
    set_tests_properties(saved-then PROPERTIES DEPENDS saved-first)
    # It holds up whoever opens the file that these read
    set_tests_properties(guest-block guest-run guest-call guest-stress session
                         PROPERTIES RESOURCE_LOCK input.txt)
  endif()
endif()
