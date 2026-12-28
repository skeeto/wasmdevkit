// wasm-debug.cpp: a debugger for WebAssembly, all of it but the platform
//
//   $ cmake -B build && cmake --build build
//
// engine.cpp runs a program and finds its way in its source, session.cpp is
// what a user has of that, gui.cpp and panes.cpp show it, and actions.cpp is
// what they can do.
//
// This is free and unencumbered software released into the public domain.
#include "engine.cpp"
#include "platform.cpp"
#include "highlight.cpp"
#include "functions.cpp"
#include "module.cpp"
#include "console.cpp"
#include "command.cpp"
#include "session.cpp"

#include "imgui.h"
#include "imgui_internal.h"
#include "platform_gui.cpp"
#include "sched.cpp"
#include "glue.cpp"
#include "theme.cpp"
#include "listing.cpp"
#include "gui.cpp"
#include "actions.cpp"
#include "panes.cpp"
#include "window.cpp"
