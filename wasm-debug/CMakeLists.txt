# wasm-debug: a source-level debugger for WebAssembly modules, for x64 Windows,
# macOS and Linux
#
#   $ cmake -G Ninja -B build && cmake --build build
#
# Needs GCC 13 or Clang 17, or later: Swashm and the engine use GNU C++, so
# not MSVC. The dependencies are Swashm and ImGui, and on Linux SDL, unless
# the system has it (CMAKE_DISABLE_FIND_PACKAGE_SDL3=ON doesn't look). They
# come from DEPS_DIR (deps/) if they are there, each as its source directory
# or as the archive named below. If not, DEPS says what to do:
#
#   FETCH  download it
#   LOCAL  stop: never the network, as the kit's Dockerfile builds it
#
# With WINDOW=OFF it builds only the tests of the engine, which need neither
# SDL nor ImGui.
#
# This is free and unencumbered software released into the public domain.
cmake_minimum_required(VERSION 3.25)
if(CMAKE_HOST_SYSTEM_NAME STREQUAL "Darwin" AND NOT CMAKE_OSX_DEPLOYMENT_TARGET)
  set(CMAKE_OSX_DEPLOYMENT_TARGET 13.0 CACHE STRING "The oldest macOS to run it" FORCE)
endif()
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
set(OWNSDL_VERSION 3.4.22)                                    # not in the kit
set(OWNSDL_SHA256  60311d7eb782ba4db8dcf29c01c25e04071973a464a31dd96016dcdbe3ec9427)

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

option(WINDOW "Build wasm-debug, and not only the tests of its engine" ON)
set(DEPS FETCH CACHE STRING "Dependencies not in DEPS_DIR: FETCH or LOCAL")
set_property(CACHE DEPS PROPERTY STRINGS FETCH LOCAL)
set(DEPS_DIR "${CMAKE_CURRENT_SOURCE_DIR}/deps" CACHE PATH
    "Where the dependencies' sources or archives may be")
string(TOUPPER "${DEPS}" deps)
if(NOT deps MATCHES "^(FETCH|LOCAL)$")
  message(FATAL_ERROR "DEPS is FETCH or LOCAL, not ${DEPS}")
endif()

# Declare NAME for FetchContent: DEPS_DIR/NAME, if the line of its file IN that
# matches REGEX has "VERSION"; else the archive DEPS_DIR/FILE; else BASE/FILE.
include(FetchContent)
macro(dep name version sha256 base file in regex)
  string(TOUPPER ${name} upper)
  set(url "${base}/${file}")
  if(EXISTS "${DEPS_DIR}/${name}/${in}")
    set(url "${DEPS_DIR}/${name}")
    get_filename_component(FETCHCONTENT_SOURCE_DIR_${upper} "${url}" ABSOLUTE)
    file(STRINGS "${url}/${in}" line REGEX "${regex}")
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
    swashm-${SWASHM_VERSION}.tar.gz swashm.h "^#define +SWASHM_VERSION ")
if(WINDOW)
  dep(imgui ${IMGUI_VERSION} ${IMGUI_SHA256}
      https://github.com/ocornut/imgui/archive
      ${IMGUI_COMMIT}.tar.gz imgui.h "^#define +IMGUI_VERSION ")
endif()

# The system's SDL, else one of our own, linked statically and without the
# parts that have no use here
if(WINDOW AND NOT WIN32 AND NOT APPLE)
  find_package(SDL3 3.2 CONFIG QUIET)
  if(SDL3_FOUND)
    message(STATUS "sdl3 ${SDL3_VERSION}: ${SDL3_DIR}")
  else()
    message(STATUS "sdl3: none is installed (libsdl3-dev, SDL3-devel or sdl3), "
                   "so it's built from source")
    set(SDL_SHARED OFF)
    set(SDL_STATIC ON)
    set(SDL_UNIX_CONSOLE_BUILD ON)  # or it stops, with an answer less apt than ours
    foreach(part TEST_LIBRARY TESTS EXAMPLES INSTALL AUDIO CAMERA GPU HAPTIC HIDAPI
                 JOYSTICK KMSDRM POWER RENDER SENSOR TRAY VULKAN)
      set(SDL_${part} OFF)
    endforeach()
    dep(sdl3 ${OWNSDL_VERSION} ${OWNSDL_SHA256}
        https://github.com/libsdl-org/SDL/releases/download/release-${OWNSDL_VERSION}
        SDL3-${OWNSDL_VERSION}.tar.gz CMakeLists.txt "^project.SDL3 ")
    # It stops if only some of X11's development files are there. Else it
    # leaves out what it doesn't find, and says little about that.
    set(without "")
    foreach(part WAYLAND X11 OPENGL DBUS IBUS)
      get_directory_property(has DIRECTORY "${sdl3_SOURCE_DIR}" DEFINITION HAVE_${part})
      if(NOT has)
        string(APPEND without " ${part}")
      endif()
    endforeach()
    if(without)     # CMake keeps failed checks: look again next time
      foreach(check OPENGL OPENGL_GLX OPENGL_EGL OPENGLES_V1 OPENGLES_V2)
        unset(HAVE_${check} CACHE)
      endforeach()
    endif()
    if(without MATCHES "WAYLAND X11")
      message(FATAL_ERROR "wasm-debug: SDL 3.2 or later isn't installed. Its package is "
        "libsdl3-dev on Debian and Ubuntu, SDL3-devel on Fedora, and sdl3 on Arch. "
        "Where there's none, building it from source needs the packages that the README "
        "names. Without SDL, -DWINDOW=OFF builds only the tests of the engine.")
    elseif(without)
      message(WARNING "The development files are missing for these parts of SDL:${without}")
    endif()
  endif()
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

if(WINDOW)
  add_library(imgui STATIC
    ${imgui_SOURCE_DIR}/imgui.cpp
    ${imgui_SOURCE_DIR}/imgui_draw.cpp
    ${imgui_SOURCE_DIR}/imgui_tables.cpp
    ${imgui_SOURCE_DIR}/imgui_widgets.cpp)
  target_include_directories(imgui SYSTEM PUBLIC
    ${imgui_SOURCE_DIR} ${imgui_SOURCE_DIR}/backends)
  target_compile_definitions(imgui PUBLIC
    IMGUI_USER_CONFIG="${CMAKE_CURRENT_SOURCE_DIR}/imconfig.h")
  target_compile_options(imgui PRIVATE
    -fno-exceptions -fno-rtti -fno-threadsafe-statics
    "$<$<CONFIG:Release>:-O2>")
  guestobject(guest)
endif()

if(NOT WINDOW)
  message(STATUS "Only the tests of the engine, by WINDOW")
elseif(WIN32)
  target_sources(imgui PRIVATE
    ${imgui_SOURCE_DIR}/backends/imgui_impl_dx11.cpp
    ${imgui_SOURCE_DIR}/backends/imgui_impl_win32.cpp)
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
elseif(APPLE)
  target_sources(imgui PRIVATE
    ${imgui_SOURCE_DIR}/backends/imgui_impl_metal.mm
    ${imgui_SOURCE_DIR}/backends/imgui_impl_osx.mm)
  target_compile_options(imgui PRIVATE -fobjc-arc)
  target_link_libraries(imgui PUBLIC "-framework Cocoa" "-framework GameController"
                        "-framework Metal" "-framework QuartzCore")

  # The fonts, by the numbers that gui.cpp has for them
  set(assets "${CMAKE_CURRENT_SOURCE_DIR}/assets")
  set(fonts "${assets}/Roboto-Medium.ttf" "${assets}/JetBrainsMono-Regular.ttf"
            "${assets}/codicon.ttf")
  function(windowprogram name)
    add_library(${name}-edge OBJECT gui_darwin.mm)
    target_link_libraries(${name}-edge PRIVATE imgui)
    target_compile_definitions(${name}-edge PRIVATE WASM_DEBUG_EDGE ${ARGN})
    target_compile_options(${name}-edge PRIVATE -fobjc-arc
      -fno-exceptions -fno-rtti -Wall -Wextra -Wno-unused-parameter
      "$<$<CONFIG:Release>:-O2>")
    add_executable(${name} main_darwin.cpp $<TARGET_OBJECTS:${name}-edge>
                   $<TARGET_OBJECTS:guest> $<TARGET_OBJECTS:threads>)
    target_link_libraries(${name} PRIVATE coreflags imgui)
    target_compile_definitions(${name} PRIVATE
      WASM_DEBUG_VERSION="${PROJECT_VERSION}" ${ARGN})
    set(n 0)
    foreach(font ${fonts})
      math(EXPR n "${n}+1")
      target_link_options(${name} PRIVATE
                          "SHELL:-sectcreate __TEXT __font${n} \"${font}\"")
    endforeach()
    set_property(TARGET ${name} PROPERTY LINK_DEPENDS "${fonts}")
  endfunction()
  windowprogram(wasm-debug)

  # The application, for Finder and the Dock. An ad hoc signature changes with
  # each build, so such a build has a name of its own to the system. The build
  # number is the time, as the system takes the highest of the copies it knows.
  set(SIGN_IDENTITY "" CACHE STRING "Signs the application (empty: ad hoc)")
  set(BUNDLE_ID com.nullprogram.wasm-debug)
  set(sign "${SIGN_IDENTITY}")
  if(NOT SIGN_IDENTITY)
    string(APPEND BUNDLE_ID .dev)
    set(sign -)
  endif()
  set(signopts --timestamp=none)
  if(SIGN_IDENTITY MATCHES "^Developer ID Application")
    set(signopts --options runtime --timestamp)
  endif()
  set(app "${CMAKE_CURRENT_BINARY_DIR}/wasm-debug.app")
  configure_file("${assets}/Info.plist.in" Info.plist @ONLY)
  add_custom_command(OUTPUT "${app}/Contents/MacOS/wasm-debug"
    COMMAND "${CMAKE_COMMAND}" -E make_directory
            "${app}/Contents/MacOS" "${app}/Contents/Resources"
    COMMAND "${CMAKE_COMMAND}" -E copy
            "${CMAKE_CURRENT_BINARY_DIR}/Info.plist" "${app}/Contents/Info.plist"
    COMMAND sh -c "plutil -replace CFBundleVersion -string $(date +%s) \"$1\"" sh
            "${app}/Contents/Info.plist"
    COMMAND "${CMAKE_COMMAND}" -E copy
            "${assets}/wasm-debug.icns" "${app}/Contents/Resources/wasm-debug.icns"
    COMMAND "${CMAKE_COMMAND}" -E copy
            $<TARGET_FILE:wasm-debug> "${app}/Contents/MacOS/wasm-debug"
    COMMAND codesign --force ${signopts} --sign "${sign}" "${app}"
    DEPENDS wasm-debug "${CMAKE_CURRENT_BINARY_DIR}/Info.plist"
            "${assets}/wasm-debug.icns"
    COMMENT "Putting together wasm-debug.app" VERBATIM)
  add_custom_target(app ALL DEPENDS "${app}/Contents/MacOS/wasm-debug")
  install(DIRECTORY "${app}" DESTINATION . USE_SOURCE_PERMISSIONS)
else()
  target_sources(imgui PRIVATE
    ${imgui_SOURCE_DIR}/backends/imgui_impl_opengl3.cpp
    ${imgui_SOURCE_DIR}/backends/imgui_impl_sdl3.cpp)
  target_link_libraries(imgui PUBLIC SDL3::SDL3 ${CMAKE_DL_LIBS})

  find_package(Threads REQUIRED)
  set(assets "${CMAKE_CURRENT_SOURCE_DIR}/assets")
  file(GLOB fonts CONFIGURE_DEPENDS "${assets}/*.ttf")
  set_property(SOURCE gui_sdl.cpp PROPERTY OBJECT_DEPENDS "${fonts}")  # by .incbin
  function(windowprogram name)
    add_library(${name}-edge OBJECT gui_sdl.cpp)
    target_link_libraries(${name}-edge PRIVATE imgui)
    target_compile_definitions(${name}-edge PRIVATE WASM_DEBUG_EDGE ASSETS="${assets}" ${ARGN})
    target_compile_options(${name}-edge PRIVATE
      -fno-exceptions -fno-rtti -Wall -Wextra -Wno-unused-parameter
      -Wno-missing-field-initializers "$<$<CONFIG:Release>:-O2>")
    add_executable(${name} main_linux.cpp $<TARGET_OBJECTS:${name}-edge>
                   $<TARGET_OBJECTS:guest> $<TARGET_OBJECTS:threads>)
    target_link_libraries(${name} PRIVATE coreflags imgui Threads::Threads)
    target_compile_definitions(${name} PRIVATE
      WASM_DEBUG_VERSION="${PROJECT_VERSION}" ${ARGN})
  endfunction()
  windowprogram(wasm-debug)

  # With a desktop entry and an icon, by the ID that gui_sdl.cpp has, too
  include(GNUInstallDirs)
  set(id com.nullprogram.wasm-debug)
  install(TARGETS wasm-debug)
  install(FILES "${assets}/wasm-debug.desktop" RENAME ${id}.desktop
          DESTINATION "${CMAKE_INSTALL_DATADIR}/applications")
  install(FILES "${assets}/wasm-debug.svg" RENAME ${id}.svg
          DESTINATION "${CMAKE_INSTALL_DATADIR}/icons/hicolor/scalable/apps")
endif()


# Tests, on any system. The guests are made by the kit's compilers, if they
# are in PATH, so that a change of the toolchain that breaks the debugger
# shows. Without them, and no GUESTS, there are only Prospero's own modules
# to try.

enable_testing()
set(TESTS  "${CMAKE_CURRENT_SOURCE_DIR}/tests")
set(GUESTS "" CACHE PATH "The guests, if built elsewhere (tests/guests/)")
if(GUESTS)
  file(GLOB guests CONFIGURE_DEPENDS "${GUESTS}/*.wasm"
       "${GUESTS}/edit?/*.wasm" "${GUESTS}/again?/*.wasm")
  if(NOT guests)
    message(FATAL_ERROR "No guests in GUESTS, ${GUESTS}")
  endif()
else()
  set(GUESTS "${CMAKE_CURRENT_BINARY_DIR}/guests")
  include(tests/guests/CMakeLists.txt)
endif()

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
if(WINDOW)
  # The program, driven by a script (tests/script.cpp), in a hidden window
  windowprogram(window_test
    WASM_DEBUG_SCRIPT PROSPERO_ARENACHECK=1 TESTS="${TESTS}")
endif()

if(NOT guests)
  message(STATUS "Few tests, as the kit is not in PATH: ${missing}")
  add_test(NAME engine COMMAND main_test)
  add_test(NAME fuzz COMMAND fuzz_test ${found})
else()
  if(TARGET guests)
    add_test(NAME guests COMMAND "${CMAKE_COMMAND}" --build "${CMAKE_BINARY_DIR}"
             --target guests)
    set_tests_properties(guests PROPERTIES FIXTURES_SETUP guests)
  endif()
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
  if(TARGET window_test)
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
  endif()
  if(WIN32 AND TARGET window_test)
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
  endif()
  if(TARGET window_test)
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
    if(NOT WIN32 AND NOT APPLE)
      # Drawn by OpenGL ES, for which few machines have need
      guesttest(window-gles window_test app-O0.wasm)
      set_tests_properties(window-gles PROPERTIES WORKING_DIRECTORY "${GUESTS}" ENVIRONMENT
        "WASM_DEBUG_SCRIPT=${TESTS}/scripts/picture.txt;XDG_CONFIG_HOME=;WASM_DEBUG_GLES=1")
      set_tests_properties(window-picture window-gles PROPERTIES RESOURCE_LOCK picture.bmp)
    endif()
  endif()
  if(WIN32)
    # It holds up whoever opens the file that these read
    set_tests_properties(guest-block guest-run guest-call guest-stress session
                         PROPERTIES RESOURCE_LOCK input.txt)
  endif()
endif()
