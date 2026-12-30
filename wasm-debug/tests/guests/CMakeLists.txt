# The guests: programs that the tests debug, by the kit's compilers
#
#   $ cmake -G Ninja -S tests/guests -B build/guests && ninja -C build/guests
#
# The main CMakeLists.txt includes this, if the kit is in PATH. It's also a
# project of its own, for a system without the kit: another one builds them,
# or the kit's container (README.md), and -DGUESTS=DIR has the tests use
# them. The debug info has the paths of these sources, so they have to be at
# the same path there.
#
# This is free and unencumbered software released into the public domain.
cmake_minimum_required(VERSION 3.25)
if(NOT PROJECT_NAME)
  project(guests LANGUAGES NONE)
endif()
get_filename_component(TESTS "${CMAKE_CURRENT_LIST_DIR}/.." ABSOLUTE)
if(NOT GUESTS)
  set(GUESTS "${CMAKE_CURRENT_BINARY_DIR}")
endif()

# All of them from one kit, as another program of a name may come first
find_program(KIT_wasm_cc wasm-cc)
get_filename_component(kit "${KIT_wasm_cc}" DIRECTORY)
set(missing)
set(guests)
foreach(tool wasm-cc wasm-c++ wasm32-cc wasm32-c++ wasm64-cc wasm64-c++
             wat2wasm wasm-as wasm-opt)
  string(MAKE_C_IDENTIFIER "KIT_${tool}" var)
  find_program(${var} ${tool} PATHS "${kit}" NO_DEFAULT_PATH)
  if(NOT ${var})
    list(APPEND missing ${tool})
  endif()
endforeach()

if(missing)
  if(PROJECT_NAME STREQUAL "guests")
    message(FATAL_ERROR "The kit is not in PATH: ${missing}")
  endif()
  return()
endif()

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
set(all)
if(PROJECT_NAME STREQUAL "guests")
  set(all ALL)
  # The library's source that a test looks at, which may only be here. The
  # debugger finds it beside the program.
  file(COPY "${kit}/../share/wasi-sysroot/include/wasm32-wasip1/c++/v1/__algorithm/sort.h"
       DESTINATION "${GUESTS}/c++/v1/__algorithm")
endif()
add_custom_target(guests ${all} DEPENDS ${guests})
