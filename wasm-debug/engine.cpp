// engine.cpp: a guest, its debug info and its stops, for the tests too
//
// What is above that, the user's session and the window, isn't here.
//
// guest.cpp, which has Swashm's WASI host in it, is a translation unit of
// its own, and here is only its interface.
//
// This is free and unencumbered software released into the public domain.
#include "base.cpp"

// Provided by the platform layer, with what base.cpp asks for: reserve
// address space, or report out-of-memory, and release it.
static Region *os_reserve(iz cap);
static void    os_release(Region *);

#include "guest.cpp"
#include "support.cpp"
#include "quad.cpp"
#include "lineinfo.cpp"
#include "dwarfvars.cpp"
#include "wasmvars.cpp"
#include "plugdebug.cpp"
#include "wasmcode.cpp"
#include "demangle.cpp"
#include "exn.cpp"
#include "steps.cpp"
#include "frames.cpp"
#include "thrown.cpp"
#include "run.cpp"
