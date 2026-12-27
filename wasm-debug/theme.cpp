// theme.cpp: the dark and light palettes
//
// Colors are packed as ImGui packs them, so this file needs no ImGui. After
// prospero's src/theme.cpp, whose syntax colors these are, without its
// transcript, terminal and charts.
//
// This is free and unencumbered software released into the public domain.

struct Palette {
    b32 dark;
    u32 clear;       // between docked windows
    u32 panel;       // window background
    u32 text;
    u32 dim;         // hints, headers, line numbers
    u32 border;
    u32 menubar;
    u32 edge;        // around fields and check boxes
    u32 frame;       // fields: at rest, under the mouse, active
    u32 framehover;
    u32 frameactive;
    u32 selrow;      // a selected row, under the mouse, pressed
    u32 rowhover;
    u32 rowpress;
    u32 btnhover;    // buttons have no fill at rest
    u32 btnpress;
    u32 btnon;       // a toggle that is on
    u32 tabbar;
    u32 tab;
    u32 tabsel;
    u32 accent;
    u32 scroll;      // scroll bars: track, grab, under the mouse, pressed
    u32 grab;
    u32 grabhover;
    u32 grabpress;
    u32 codebg;      // source, disassembly and console
    u32 codetext;
    u32 gutter;
    u32 sel;         // selected text
    u32 find;        // text found
    u32 hl[HL_COUNT];
    u32 red;         // breakpoints, errors
    u32 amber;       // where it is stopped
    u32 green;       // callers' frames, success
    u32 changed;     // a value that changed at the last step
    u32 status;      // the status bar: running or idle, and stopped
    u32 statusstop;
    u32 statustext;
};

static constexpr u32 rgb(i32 r, i32 g, i32 b)
{
    return 0xff000000u | (u32)b<<16 | (u32)g<<8 | (u32)r;
}

static constexpr u32 hex(u32 v)  // 0xrrggbb
{
    return 0xff000000u | (v&255)<<16 | (v&0xff00) | v>>16;
}

static u32 fade(u32 color, f32 alpha)
{
    return (color & 0xffffff) | (u32)((f32)(color>>24)*alpha + 0.5f)<<24;
}

static Palette themedark = {
    .dark        = 1,
    .clear       = hex(0x17181b),
    .panel       = hex(0x212226),
    .text        = hex(0xdcdee3),
    .dim         = hex(0x8b919c),
    .border      = hex(0x36383f),
    .menubar     = hex(0x2a2b30),
    .edge        = hex(0x666b78),
    .frame       = hex(0x2d2f36),
    .framehover  = hex(0x383b44),
    .frameactive = hex(0x434753),
    .selrow      = hex(0x2c4a70),
    .rowhover    = hex(0x2c3441),
    .rowpress    = hex(0x34507a),
    .btnhover    = hex(0x3b3e47),
    .btnpress    = hex(0x4a4e5a),
    .btnon       = hex(0x2f5f99),
    .tabbar      = hex(0x1c1d20),
    .tab         = hex(0x26272c),
    .tabsel      = hex(0x34363e),
    .accent      = hex(0x4c9df3),
    .scroll      = hex(0x1c1d20),
    .grab        = hex(0x44474f),
    .grabhover   = hex(0x5a5e68),
    .grabpress   = hex(0x707580),
    .codebg      = hex(0x1b1c1f),
    .codetext    = hex(0xd4d6db),
    .gutter      = hex(0x232428),
    .sel         = hex(0x2a5486),
    .find        = hex(0x6b5a1f),
    .hl = {
        hex(0xd4d6db),
        rgb(118, 160, 115),  // comment
        rgb(198, 140, 228),  // keyword
        rgb( 86, 182, 194),  // type
        rgb(214, 157, 133),  // string
        rgb(181, 206, 168),  // number
        rgb(197, 134, 192),  // preprocessor
        rgb(156, 220, 254),  // variable
        rgb(220, 220, 170),  // function
        rgb( 98, 170, 246),  // input
        rgb(255, 143, 128),  // error
    },
    .red         = hex(0xe5534b),
    .amber       = hex(0xf2c04a),
    .green       = hex(0x6fc38a),
    .changed     = hex(0xff8f80),
    .status      = hex(0x2a2b30),
    .statusstop  = hex(0x8a5a12),
    .statustext  = hex(0xf2f3f5),
};

static Palette themelight = {
    .dark        = 0,
    .clear       = hex(0xd9dbe0),
    .panel       = hex(0xf4f5f7),
    .text        = hex(0x1f2328),
    .dim         = hex(0x676d78),
    .border      = hex(0xcbced6),
    .menubar     = hex(0xe9ebef),
    .edge        = hex(0x9aa0ac),
    .frame       = hex(0xffffff),
    .framehover  = hex(0xe6effb),
    .frameactive = hex(0xd3e4fa),
    .selrow      = hex(0xc4dcf8),
    .rowhover    = hex(0xe0ebf9),
    .rowpress    = hex(0xb4d0f2),
    .btnhover    = hex(0xd9dde5),
    .btnpress    = hex(0xc6ccd8),
    .btnon       = hex(0xa9cdf6),
    .tabbar      = hex(0xe3e5ea),
    .tab         = hex(0xe3e5ea),
    .tabsel      = hex(0xffffff),
    .accent      = hex(0x1f6fd0),
    .scroll      = hex(0xf0f1f4),
    .grab        = hex(0xc2c6cf),
    .grabhover   = hex(0xa3a9b5),
    .grabpress   = hex(0x868d9b),
    .codebg      = hex(0xffffff),
    .codetext    = hex(0x24292f),
    .gutter      = hex(0xf3f4f7),
    .sel         = hex(0xb4d5fe),
    .find        = hex(0xffe59a),
    .hl = {
        hex(0x24292f),
        rgb( 72, 118,  72),  // comment
        rgb(152,  30, 160),  // keyword
        rgb(  0, 104, 122),  // type
        rgb(163,  60,  20),  // string
        rgb( 20,  92,  60),  // number
        rgb(110,  60, 190),  // preprocessor
        rgb(  0,  72, 150),  // variable
        rgb(116,  83,  10),  // function
        rgb( 24,  98, 190),  // input
        rgb(186,  36,  28),  // error
    },
    .red         = hex(0xcf3a35),
    .amber       = hex(0xe09a00),
    .green       = hex(0x2c8a4b),
    .changed     = hex(0xc0261c),
    .status      = hex(0xe9ebef),
    .statusstop  = hex(0xf6d58a),
    .statustext  = hex(0x24292f),
};
