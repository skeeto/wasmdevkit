// imconfig.h: Dear ImGui's options as it's compiled (IMGUI_USER_CONFIG)
//
// This is free and unencumbered software released into the public domain.
#pragma once
#define IMGUI_USE_WCHAR32
#define IMGUI_DISABLE_OBSOLETE_FUNCTIONS
#define IMGUI_DISABLE_DEMO_WINDOWS
#define IMGUI_DISABLE_DEFAULT_FONT
#define ImDrawIdx unsigned int
#define IMGUI_ENABLE_WIN32_DEFAULT_IME_FUNCTIONS
extern "C" void wasmdebugassert(char const *expr, char const *file, int line);
#define IM_ASSERT(e) ((e) ? (void)0 : wasmdebugassert(#e, __FILE__, __LINE__))
