// gui_darwin.mm: the window, Metal, and Dear ImGui's backends
//
// A translation unit of its own, the only one to see Cocoa, Metal and the
// backends, behind the plain C functions of gui_edge.cpp. All of it is on the
// main thread but edge_wake and edge_message.
//
// The menus are the system's, made anew from the core's table as each opens.
// They show their keys, but those go to ImGui alone.
//
// This is free and unencumbered software released into the public domain.
#include "gui_edge.cpp"

#import <Cocoa/Cocoa.h>
#import <Metal/Metal.h>
#import <QuartzCore/CAMetalLayer.h>
#include <float.h>
#include <mach-o/getsect.h>
#include <mach-o/ldsyms.h>
#include <stdio.h>
#include "imgui.h"
#include "imgui_impl_metal.h"
#include "imgui_impl_osx.h"

@interface GuiView : NSView
@end

@interface GuiMenuBar : NSMenu
@end

@interface GuiDelegate : NSObject <NSApplicationDelegate, NSWindowDelegate, NSMenuDelegate>
@end

static struct {
    EdgeHooks               hooks;
    NSWindow               *window;
    GuiView                *view;
    GuiDelegate            *delegate;
    CAMetalLayer           *layer;
    id<MTLDevice>           device;
    id<MTLCommandQueue>     queue;
    id<MTLTexture>          format;      // one pixel, which tells ImGui the layer's format
    id<MTLTexture>          canvas;      // what a script draws on, as it has no window to see
    id<NSObject>            activity;    // it isn't to be slowed down while it's covered
    int                     wakeflag;    // hooks.wake is to be called
    int                     indialog;    // inside a frame, so there's to be no other
    int                     framedark;   // the title bar: -1 unset, 0, 1
} gui;

static void wake(void)
{
    if (__atomic_exchange_n(&gui.wakeflag, 0, __ATOMIC_ACQ_REL)) {
        gui.hooks.wake(gui.hooks.gui);
    }
}

static int systemdark(void)
{
    NSArray *names = @[NSAppearanceNameAqua, NSAppearanceNameDarkAqua];
    NSString *best = [NSApp.effectiveAppearance bestMatchFromAppearancesWithNames:names];
    return [best isEqualToString:NSAppearanceNameDarkAqua];
}

// The mouse has no button down. ImGui doesn't hear of it from a loop of the
// system's own, such as for the window's edge, and would take no keys.
static void letgo(void)
{
    for (int i = 0; i < ImGuiMouseButton_COUNT; i++) {
        if (ImGui::IsMouseDown(i)) {
            ImGui::GetIO().AddMouseButtonEvent(i, 0);
            gui.hooks.input(gui.hooks.gui, EDGE_BUTTON);
        }
    }
}

static void redraw(void)
{
    gui.hooks.force(gui.hooks.gui);
    gui.hooks.frame(gui.hooks.gui);
}

static void placed(void)
{
    NSWindow *w = gui.window;
    if (!w.visible || w.miniaturized || w.styleMask&NSWindowStyleMaskFullScreen) {
        return;
    }
    NSRect r   = w.frame;
    CGFloat h  = NSMaxY(NSScreen.screens.firstObject.frame);  // y goes down from its top
    int geom[GEOM_COUNT] = {
        (int)r.origin.x, (int)(h - NSMaxY(r)), (int)r.size.width, (int)r.size.height, 0, 1,
    };
    gui.hooks.placed(gui.hooks.gui, geom);
}


// Menus

// A key by its label, as "Cmd+Shift+F5", for a menu to show.
static void setkey(NSMenuItem *item, char const *label)
{
    static struct { NSString *name; NSEventModifierFlags flag; } const mods[] = {
        {@"Cmd",    NSEventModifierFlagCommand}, {@"Ctrl",  NSEventModifierFlagControl},
        {@"Option", NSEventModifierFlagOption},  {@"Shift", NSEventModifierFlagShift},
    };
    NSString            *s     = @(label);
    NSEventModifierFlags flags = 0;
    for (int i = 0; i < 4; i++) {
        NSString *head = [mods[i].name stringByAppendingString:@"+"];
        if ([s hasPrefix:head]) {
            flags |= mods[i].flag;
            s      = [s substringFromIndex:head.length];
            i      = -1;  // they come in any order
        }
    }
    if ([s hasPrefix:@"Num "]) {
        flags |= NSEventModifierFlagNumericPad;
        s      = [s substringFromIndex:4];
    } else if (s.length>1 && [s hasPrefix:@"F"]) {
        int n = [s substringFromIndex:1].intValue;
        s = [NSString stringWithFormat:@"%C", (unichar)(NSF1FunctionKey+n-1)];
    }
    item.keyEquivalent             = s.lowercaseString;
    item.keyEquivalentModifierMask = flags;
}

// Fill a menu from the rows at i on, to its end. Returns the row after that.
static int fillmenu(NSMenu *m, EdgeItem const *rows, int i)
{
    m.autoenablesItems = NO;
    for (; rows[i].kind != ITEM_END; i++) {
        EdgeItem const *r = rows + i;
        if (r->kind == ITEM_LINE) {
            [m addItem:NSMenuItem.separatorItem];
            continue;
        }
        NSMenuItem *item = [[NSMenuItem alloc] initWithTitle:@(r->name) action:0 keyEquivalent:@""];
        item.enabled = r->can;
        item.state   = r->on ? NSControlStateValueOn : NSControlStateValueOff;
        item.tag     = r->id;
        [m addItem:item];
        if (r->kind == ITEM_MENU) {
            item.submenu = [[NSMenu alloc] initWithTitle:item.title];
            i = fillmenu(item.submenu, rows, i+1) - 1;
            continue;
        }
        item.target = gui.delegate;
        item.action = @selector(chosen:);
        if (r->key) {
            setkey(item, r->key);
        }
    }
    return i + 1;
}

// Only the menus that aren't the core's take keys. ImGui has the others, which
// would be done twice.
@implementation GuiMenuBar

- (BOOL)performKeyEquivalent:(NSEvent *)event
{
    for (NSMenuItem *item in self.itemArray) {
        if (!item.submenu.delegate && [item.submenu performKeyEquivalent:event]) {
            return YES;
        }
    }
    return NO;
}

@end

static NSMenu *addmenu(NSMenu *bar, NSString *title)
{
    NSMenuItem *item = [[NSMenuItem alloc] initWithTitle:title action:0 keyEquivalent:@""];
    item.submenu = [[NSMenu alloc] initWithTitle:title];
    [bar addItem:item];
    return item.submenu;
}

static NSMenuItem *additem(NSMenu *m, NSString *title, SEL action, NSString *key)
{
    return [m addItemWithTitle:title action:action keyEquivalent:key];
}

static void makemenus(void)
{
    NSMenu     *bar  = [[GuiMenuBar alloc] initWithTitle:@""];
    NSMenu     *app  = addmenu(bar, @"wasm-debug");
    NSMenuItem *item = additem(app, @"About wasm-debug", @selector(chosen:), @"");
    item.target = gui.delegate;
    item.tag    = CHOICE_ABOUT;
    [app addItem:NSMenuItem.separatorItem];
    additem(app, @"Hide wasm-debug", @selector(hide:), @"h");
    item = additem(app, @"Hide Others", @selector(hideOtherApplications:), @"h");
    item.keyEquivalentModifierMask |= NSEventModifierFlagOption;
    additem(app, @"Show All", @selector(unhideAllApplications:), @"");
    [app addItem:NSMenuItem.separatorItem];
    additem(app, @"Quit wasm-debug", @selector(terminate:), @"q");

    int             n     = 0;
    int             depth = 0;
    EdgeItem const *rows  = gui.hooks.menus(gui.hooks.gui, &n);
    for (int i = 0; i < n; i++) {
        if (rows[i].kind==ITEM_MENU && !depth++) {
            NSString *title = @(rows[i].name);
            if ([title isEqualToString:@"Help"]) {
                NSMenu *w = addmenu(bar, @"Window");
                additem(w, @"Minimize", @selector(performMiniaturize:), @"m");
                additem(w, @"Zoom", @selector(performZoom:), @"");
                item = additem(w, @"Enter Full Screen", @selector(toggleFullScreen:), @"f");
                item.keyEquivalentModifierMask |= NSEventModifierFlagControl;
                [w addItem:NSMenuItem.separatorItem];
                additem(w, @"Bring All to Front", @selector(arrangeInFront:), @"");
                NSApp.windowsMenu = w;
            }
            NSMenu *m = addmenu(bar, title);
            m.delegate = gui.delegate;
            fillmenu(m, rows, i+1);
            if ([title isEqualToString:@"Help"]) {
                NSApp.helpMenu = m;
            }
        }
        depth -= rows[i].kind == ITEM_END;
    }
    NSApp.mainMenu = bar;
}


// Events

@implementation GuiView

- (CALayer *)makeBackingLayer
{
    return gui.layer;
}

- (BOOL)wantsUpdateLayer         { return YES; }
- (BOOL)isOpaque                 { return YES; }
- (BOOL)acceptsFirstMouse:(NSEvent *)event { return YES; }
- (void)keyDown:(NSEvent *)event {}     // or it beeps, as nobody has it
- (void)keyUp:(NSEvent *)event   {}

- (void)fit
{
    #if WASM_DEBUG_SCRIPT
    CGFloat s = 1;
    #else
    CGFloat s = self.window ? self.window.backingScaleFactor : 1;
    #endif
    gui.layer.contentsScale = s;
    gui.layer.drawableSize  = CGSizeMake(self.bounds.size.width*s, self.bounds.size.height*s);
}

- (void)setFrameSize:(NSSize)size
{
    [super setFrameSize:size];
    [self fit];
    if (self.window.visible) {
        redraw();  // at once, even as the user drags its edge
        placed();
    }
}

- (void)viewDidChangeBackingProperties
{
    [super viewDidChangeBackingProperties];
    [self fit];
    gui.hooks.force(gui.hooks.gui);
}

- (void)updateTrackingAreas
{
    [super updateTrackingAreas];
    for (NSTrackingArea *t in self.trackingAreas) {
        [self removeTrackingArea:t];
    }
    NSTrackingAreaOptions how = NSTrackingMouseEnteredAndExited | NSTrackingActiveAlways |
                                NSTrackingInVisibleRect;
    [self addTrackingArea:[[NSTrackingArea alloc] initWithRect:NSZeroRect options:how
                                                         owner:self userInfo:nil]];
}

- (void)mouseEntered:(NSEvent *)event {}

- (void)mouseExited:(NSEvent *)event
{
    if (!NSEvent.pressedMouseButtons) {  // else it's dragging something
        ImGui::GetIO().AddMousePosEvent(-FLT_MAX, -FLT_MAX);
        gui.hooks.input(gui.hooks.gui, EDGE_OTHER);
    }
}

- (NSDragOperation)draggingEntered:(id<NSDraggingInfo>)info
{
    return NSDragOperationCopy;
}

- (BOOL)performDragOperation:(id<NSDraggingInfo>)info
{
    NSArray *urls = [info.draggingPasteboard readObjectsForClasses:@[NSURL.class]
        options:@{NSPasteboardURLReadingFileURLsOnlyKey: @YES}];
    NSURL *url = urls.firstObject;
    if (url) {
        gui.hooks.drop(gui.hooks.gui, url.fileSystemRepresentation);
    }
    return url != nil;
}

@end

@implementation GuiDelegate

- (void)chosen:(NSMenuItem *)item
{
    gui.hooks.choose(gui.hooks.gui, (int)item.tag);
}

- (void)menuNeedsUpdate:(NSMenu *)menu
{
    int             n     = 0;
    int             depth = 0;
    EdgeItem const *rows  = gui.hooks.menus(gui.hooks.gui, &n);
    for (int i = 0; i < n; i++) {
        if (rows[i].kind==ITEM_MENU && !depth++ && [menu.title isEqualToString:@(rows[i].name)]) {
            [menu removeAllItems];
            fillmenu(menu, rows, i+1);
            return;
        }
        depth -= rows[i].kind == ITEM_END;
    }
}

// Inside a loop of the system's, as a menu is open or an edge is dragged
- (void)tick:(NSTimer *)timer
{
    if (!gui.indialog) {
        wake();
        gui.hooks.tick(gui.hooks.gui);
    }
}

- (void)application:(NSApplication *)app openURLs:(NSArray<NSURL *> *)urls
{
    if (urls.firstObject.fileURL) {
        gui.hooks.drop(gui.hooks.gui, urls.firstObject.fileSystemRepresentation);
    }
}

- (BOOL)applicationSupportsSecureRestorableState:(NSApplication *)app { return YES; }

- (void)applicationWillTerminate:(NSNotification *)note
{
    gui.hooks.end(gui.hooks.gui);
    _exit(0);  // with the guest's thread, if it's in a system call
}

- (void)observeValueForKeyPath:(NSString *)path ofObject:(id)object
                        change:(NSDictionary *)change context:(void *)context
{
    gui.hooks.systheme(gui.hooks.gui, systemdark());
}

- (BOOL)windowShouldClose:(NSWindow *)window
{
    gui.hooks.close(gui.hooks.gui);
    return NO;
}

- (void)windowDidMove:(NSNotification *)note { placed(); }

- (void)windowDidBecomeKey:(NSNotification *)note
{
    gui.hooks.input(gui.hooks.gui, EDGE_FOCUS);
}

- (void)windowDidResignKey:(NSNotification *)note
{
    gui.hooks.input(gui.hooks.gui, EDGE_OTHER);
}

- (void)windowDidChangeOcclusionState:(NSNotification *)note
{
    int seen = (gui.window.occlusionState & NSWindowOcclusionStateVisible) != 0;
    gui.hooks.minimized(gui.hooks.gui, !seen);
    if (seen) {
        gui.hooks.force(gui.hooks.gui);
    }
}

// The edge moves along with what is drawn in it.
- (void)windowWillStartLiveResize:(NSNotification *)note
{
    gui.layer.presentsWithTransaction = YES;
}

- (void)windowDidEndLiveResize:(NSNotification *)note
{
    gui.layer.presentsWithTransaction = NO;
    letgo();
}

@end

// Whether it takes hold of the window's edge to resize it, which isn't a click
// on what is there.
static int onedge(NSEvent *e)
{
    CGFloat edge = 3;
    NSPoint p    = e.locationInWindow;
    return e.type==NSEventTypeLeftMouseDown && e.window==gui.window &&
           !(gui.window.styleMask&NSWindowStyleMaskFullScreen) &&
           (p.x<edge || p.x>=gui.view.bounds.size.width-edge || p.y<edge);
}

static int inputkind(NSEvent *e)
{
    switch (e.type) {
    case NSEventTypeMouseMoved:
    case NSEventTypeLeftMouseDragged:
    case NSEventTypeRightMouseDragged:
    case NSEventTypeOtherMouseDragged:
        return EDGE_MOVE;
    case NSEventTypeLeftMouseDown:  case NSEventTypeLeftMouseUp:
    case NSEventTypeRightMouseDown: case NSEventTypeRightMouseUp:
    case NSEventTypeOtherMouseDown: case NSEventTypeOtherMouseUp:
        return EDGE_BUTTON;
    case NSEventTypeScrollWheel:
        return EDGE_WHEEL;
    case NSEventTypeKeyDown: case NSEventTypeKeyUp: case NSEventTypeFlagsChanged:
        return EDGE_KEY;
    default:
        return -1;
    }
}


// The edge

static void setdefaults(void)  // before there's an application to read them
{
    [NSUserDefaults.standardUserDefaults registerDefaults:@{
        @"NSTreatUnknownArgumentsAsOpen": @"NO",     // main has them
        @"ApplePressAndHoldEnabled":      @NO,       // a key repeats, and offers no accents
        @"NSDisabledDictationMenuItem":        @YES, // which it adds to a menu named Edit,
        @"NSDisabledCharacterPaletteMenuItem": @YES,
        @"NSFullScreenMenuItemEverywhere":     @NO,  //   and to one named View
    }];
}

// Where it was, if a display is still there that has its title, else in the
// middle, and no larger than there is room for.
static NSRect placeof(int const *geom)
{
    NSScreen *on = 0;
    CGFloat   h  = NSMaxY(NSScreen.screens.firstObject.frame);
    NSRect    r  = NSMakeRect(geom[GEOM_X], h-geom[GEOM_Y]-geom[GEOM_H], geom[GEOM_W],
                              geom[GEOM_H]);
    NSPoint title = NSMakePoint(NSMidX(r), NSMaxY(r)-14);
    for (NSScreen *s in NSScreen.screens) {
        on = geom[GEOM_OK] && NSPointInRect(title, s.visibleFrame) ? s : on;
    }
    NSRect room = (on ? on : NSScreen.mainScreen).visibleFrame;
    CGFloat top = NSMaxY(r);
    r.size.width  = MIN(r.size.width,  room.size.width);
    r.size.height = MIN(r.size.height, room.size.height);
    r.origin.y    = top - r.size.height;
    if (!on) {
        r.origin.x = floor(NSMidX(room) - r.size.width/2);
        r.origin.y = floor(NSMidY(room) - r.size.height/2);
    }
    return r;
}

static id<MTLTexture> newtexture(NSUInteger w, NSUInteger h)
{
    MTLTextureDescriptor *d = [MTLTextureDescriptor
        texture2DDescriptorWithPixelFormat:MTLPixelFormatBGRA8Unorm width:w height:h mipmapped:NO];
    d.usage       = MTLTextureUsageRenderTarget;
    d.storageMode = MTLStorageModePrivate;
    return [gui.device newTextureWithDescriptor:d];
}

extern "C" void *edge_open(EdgeHooks *hooks, int const *geom)
{
    gui.hooks     = *hooks;
    gui.framedark = -1;
    gui.device    = MTLCreateSystemDefaultDevice();
    gui.queue     = [gui.device newCommandQueue];
    gui.format    = gui.device ? newtexture(1, 1) : 0;
    if (!gui.queue || !gui.format) {
        return 0;
    }
    setdefaults();
    [NSApplication sharedApplication];
    NSWindow.allowsAutomaticWindowTabbing = NO;
    gui.delegate   = [GuiDelegate new];
    NSApp.delegate = gui.delegate;
    #if WASM_DEBUG_SCRIPT
    [NSApp setActivationPolicy:NSApplicationActivationPolicyProhibited];
    #else
    [NSApp setActivationPolicy:NSApplicationActivationPolicyRegular];
    #endif

    gui.layer = [CAMetalLayer layer];
    gui.layer.device               = gui.device;
    gui.layer.pixelFormat          = MTLPixelFormatBGRA8Unorm;
    gui.layer.maximumDrawableCount = 2;
    CGColorSpaceRef srgb = CGColorSpaceCreateWithName(kCGColorSpaceSRGB);
    gui.layer.colorspace = srgb;
    CGColorSpaceRelease(srgb);

    NSWindowStyleMask style = NSWindowStyleMaskTitled | NSWindowStyleMaskClosable |
                              NSWindowStyleMaskMiniaturizable | NSWindowStyleMaskResizable;
    NSRect at = placeof(geom);
    gui.window = [[NSWindow alloc] initWithContentRect:[NSWindow contentRectForFrameRect:at
                                                                               styleMask:style]
                                             styleMask:style backing:NSBackingStoreBuffered
                                                 defer:NO];
    if (!gui.window) {
        return 0;
    }
    gui.window.releasedWhenClosed      = NO;
    gui.window.restorable              = NO;  // the core has its place
    gui.window.acceptsMouseMovedEvents = YES;
    gui.window.contentMinSize          = NSMakeSize(200, 150);
    gui.window.collectionBehavior     |= NSWindowCollectionBehaviorFullScreenPrimary;
    gui.window.title                   = @"wasm-debug";
    gui.view = [[GuiView alloc] initWithFrame:NSMakeRect(0, 0, 100, 100)];
    gui.view.wantsLayer                = YES;
    gui.view.layerContentsRedrawPolicy = NSViewLayerContentsRedrawDuringViewResize;
    gui.window.contentView = gui.view;
    [gui.view registerForDraggedTypes:@[NSPasteboardTypeFileURL]];
    [gui.view fit];

    ImGui_ImplOSX_Init(gui.view);
    ImGui_ImplMetal_Init(gui.device);
    #if WASM_DEBUG_SCRIPT
    ImGui::GetIO().ConfigFlags |= ImGuiConfigFlags_NoMouseCursorChange;  // it's the user's
    #endif
    gui.window.delegate = gui.delegate;
    makemenus();
    [NSApp addObserver:gui.delegate forKeyPath:@"effectiveAppearance" options:0 context:0];
    NSTimer *timer = [NSTimer timerWithTimeInterval:0.01 target:gui.delegate
                                           selector:@selector(tick:) userInfo:nil repeats:YES];
    [NSRunLoop.mainRunLoop addTimer:timer forMode:NSEventTrackingRunLoopMode];
    gui.activity = [NSProcessInfo.processInfo
        beginActivityWithOptions:NSActivityUserInitiatedAllowingIdleSystemSleep
                          reason:@"It debugs a program"];
    [NSApp finishLaunching];
    return &gui;
}

extern "C" void edge_show(void *)
{
    [gui.window makeKeyAndOrderFront:nil];
    [NSApp activateIgnoringOtherApps:YES];
}

extern "C" int edge_wait(void *, long long us)
{
    @autoreleasepool {
        NSDate *until = us<0 ? NSDate.distantFuture : [NSDate dateWithTimeIntervalSinceNow:us/1e6];
        if (!us || __atomic_load_n(&gui.wakeflag, __ATOMIC_ACQUIRE)) {
            until = NSDate.distantPast;
        }
        for (NSEvent *e; (e = [NSApp nextEventMatchingMask:NSEventMaskAny untilDate:until
                                                    inMode:NSDefaultRunLoopMode dequeue:YES]);) {
            until = NSDate.distantPast;
            [NSApp sendEvent:e];
            if (onedge(e)) {
                ImGui::GetIO().ClearEventsQueue();
            }
            if (e.type == NSEventTypeMouseMoved) {  // else it would be a drag
                letgo();
            }
            int kind = inputkind(e);
            if (kind >= 0) {
                gui.hooks.input(gui.hooks.gui, kind);
            }
        }
        wake();
    }
    return 1;
}

extern "C" void edge_wake(void *)  // on any thread
{
    if (!__atomic_exchange_n(&gui.wakeflag, 1, __ATOMIC_ACQ_REL)) {
        @autoreleasepool {
            [NSApp postEvent:[NSEvent otherEventWithType:NSEventTypeApplicationDefined
                                                location:NSZeroPoint modifierFlags:0 timestamp:0
                                            windowNumber:0 context:nil subtype:0 data1:0 data2:0]
                     atStart:NO];
        }
    }
}

static MTLRenderPassDescriptor *newpass(id<MTLTexture> to, unsigned clear)
{
    MTLRenderPassDescriptor *pass = [MTLRenderPassDescriptor renderPassDescriptor];
    pass.colorAttachments[0].texture     = to;
    pass.colorAttachments[0].loadAction  = MTLLoadActionClear;
    pass.colorAttachments[0].storeAction = MTLStoreActionStore;
    pass.colorAttachments[0].clearColor  = MTLClearColorMake(
        (clear&255)/255.0, (clear>>8&255)/255.0, (clear>>16&255)/255.0, 1);
    return pass;
}

static void drawon(id<MTLCommandBuffer> buffer, id<MTLTexture> to, unsigned clear)
{
    id<MTLRenderCommandEncoder> encoder =
        [buffer renderCommandEncoderWithDescriptor:newpass(to, clear)];
    ImGui_ImplMetal_RenderDrawData(ImGui::GetDrawData(), buffer, encoder);
    [encoder endEncoding];
}

extern "C" void edge_newframe(void *)
{
    @autoreleasepool {
        ImGui_ImplMetal_NewFrame(newpass(gui.format, 0));
        ImGui_ImplOSX_NewFrame(gui.view);
        #if WASM_DEBUG_SCRIPT
        ImGui::GetIO().DisplayFramebufferScale = ImVec2(1, 1);  // the same on every display
        #endif
    }
}

extern "C" void edge_present(void *, int how, unsigned clear)
{
    @autoreleasepool {
        ImDrawData *dd = ImGui::GetDrawData();
        if (how == EDGE_NONE) {
            for (int i = 0; dd->Textures && i < dd->Textures->Size; i++) {
                ImTextureData *tex = (*dd->Textures)[i];
                if (tex->Status != ImTextureStatus_OK) {
                    ImGui_ImplMetal_UpdateTexture(tex);
                }
            }
            return;
        }
        id<MTLCommandBuffer> buffer = [gui.queue commandBuffer];
        if (how == EDGE_DRAW) {
            CGSize size = gui.layer.drawableSize;
            if (gui.canvas.width!=(NSUInteger)size.width ||
                    gui.canvas.height!=(NSUInteger)size.height) {
                gui.canvas = newtexture((NSUInteger)size.width, (NSUInteger)size.height);
            }
            drawon(buffer, gui.canvas, clear);
            [buffer commit];
            [buffer waitUntilCompleted];
            return;
        }
        id<CAMetalDrawable> drawable = [gui.layer nextDrawable];
        if (!drawable) {
            gui.hooks.force(gui.hooks.gui);  // to try again
            return;
        }
        drawon(buffer, drawable.texture, clear);
        if (gui.layer.presentsWithTransaction) {
            [buffer commit];
            [buffer waitUntilScheduled];
            [drawable present];
        } else {
            [buffer presentDrawable:drawable];
            [buffer commit];
        }
    }
}

extern "C" char const *edge_adapter(void *)
{
    static char name[256];
    snprintf(name, sizeof(name), "%s", gui.device.name.UTF8String);
    return name;
}

extern "C" int edge_menus(void *)
{
    #if WASM_DEBUG_SCRIPT
    return 0;  // they are there, but nobody sees them
    #else
    return 1;
    #endif
}

#if WASM_DEBUG_SCRIPT
extern "C" int edge_menu(void *, char const *path)
{
    @autoreleasepool {
        NSString *rest = @(path);
        NSMenu   *m    = NSApp.mainMenu;
        for (;;) {
            NSRange    slash = [rest rangeOfString:@"/"];
            NSInteger  i     = [m indexOfItemWithTitle:rest];
            if (i >= 0) {
                if (![m itemAtIndex:i].enabled) {
                    return 0;
                }
                [m performActionForItemAtIndex:i];
                return 1;
            } else if (slash.location == NSNotFound) {
                return 0;
            }
            m    = [m itemWithTitle:[rest substringToIndex:slash.location]].submenu;
            rest = [rest substringFromIndex:slash.location+1];
            if (!m) {
                return 0;
            }
            [m.delegate menuNeedsUpdate:m];
        }
    }
}

extern "C" void edge_size(void *, int width, int height)
{
    [gui.window setContentSize:NSMakeSize(width, height)];
}

extern "C" int edge_shot(void *, char const *path)
{
    @autoreleasepool {
        edge_present(0, EDGE_DRAW, 0);
        NSUInteger w    = gui.canvas.width;
        NSUInteger h    = gui.canvas.height;
        NSUInteger size = w*h*4;
        id<MTLBuffer>        pixels = [gui.device newBufferWithLength:size
                                                  options:MTLResourceStorageModeShared];
        id<MTLCommandBuffer> buffer = [gui.queue commandBuffer];
        id<MTLBlitCommandEncoder> copy = [buffer blitCommandEncoder];
        [copy copyFromTexture:gui.canvas sourceSlice:0 sourceLevel:0
                 sourceOrigin:MTLOriginMake(0, 0, 0) sourceSize:MTLSizeMake(w, h, 1)
                     toBuffer:pixels destinationOffset:0 destinationBytesPerRow:w*4
          destinationBytesPerImage:size];
        [copy endEncoding];
        [buffer commit];
        [buffer waitUntilCompleted];

        enum { FILEHEADER = 14, HEADER = FILEHEADER + 40 };
        unsigned char head[HEADER] = {'B', 'M'};
        unsigned      vals[]       = {HEADER+(unsigned)size, 0, HEADER, 40, (unsigned)w,
                                      -(unsigned)h, 32<<16|1};
        memcpy(head+2, vals, sizeof(vals));
        FILE *f  = fopen(path, "wb");
        int   ok = f && fwrite(head, HEADER, 1, f)==1 && fwrite(pixels.contents, size, 1, f)==1;
        return f && !fclose(f) && ok;
    }
}
#endif

extern "C" long long edge_refresh(void *)
{
    NSScreen *s  = gui.window.screen ? gui.window.screen : NSScreen.mainScreen;
    NSInteger hz = s.maximumFramesPerSecond;
    return 1000000 / (hz>1 ? hz : 60);
}

extern "C" void edge_keyrepeat(void *, float *delay, float *interval)
{
    *delay    = (float)NSEvent.keyRepeatDelay;
    *interval = (float)NSEvent.keyRepeatInterval;
}

extern "C" float edge_doubleclick(void)  // seconds
{
    return (float)NSEvent.doubleClickInterval;
}

extern "C" void edge_theme(void *, int dark)
{
    if (gui.framedark != dark) {
        gui.framedark = dark;
        gui.window.appearance = [NSAppearance appearanceNamed:
            dark ? NSAppearanceNameDarkAqua : NSAppearanceNameAqua];
    }
}

extern "C" int edge_systheme(void *)
{
    return systemdark();
}

extern "C" float edge_scale0(void)
{
    return 1;  // all is in points
}

extern "C" void edge_title(void *, char const *s)
{
    gui.window.title = @(s);
}

extern "C" int edge_opendialog(void *, char *path, int cap, char *folder)
{
    @autoreleasepool {
        NSOpenPanel *panel = [NSOpenPanel openPanel];
        panel.directoryURL = [NSURL fileURLWithPath:@(folder) isDirectory:YES];
        panel.message      = @"Open a WebAssembly module";
        path[0] = 0;
        gui.indialog = 1;
        NSModalResponse r = [panel runModal];
        gui.indialog = 0;
        letgo();
        [gui.window makeKeyWindow];
        return r==NSModalResponseOK &&
               [panel.URL getFileSystemRepresentation:path maxLength:(NSUInteger)cap];
    }
}

extern "C" void edge_close(void *)
{
    gui.window.delegate = nil;
    [NSApp removeObserver:gui.delegate forKeyPath:@"effectiveAppearance"];
    ImGui_ImplMetal_Shutdown();
    ImGui_ImplOSX_Shutdown();
    [gui.window orderOut:nil];
}

extern "C" void edge_message(void *, char const *text)  // on any thread
{
    #if WASM_DEBUG_SCRIPT  // nobody is there to close it
    fputs(text, stderr);
    #else
    CFStringRef s = CFStringCreateWithCString(0, text, kCFStringEncodingUTF8);
    CFOptionFlags r = 0;
    CFUserNotificationDisplayAlert(0, kCFUserNotificationStopAlertLevel, 0, 0, 0,
                                   CFSTR("wasm-debug"), s, 0, 0, 0, &r);
    CFRelease(s);
    #endif
}

extern "C" void *edge_font(int id, int *len)  // linked in as sections (CMakeLists.txt)
{
    char          name[16];
    unsigned long n = 0;
    snprintf(name, sizeof(name), "__font%d", id);
    void *r = getsectiondata(&_mh_execute_header, "__TEXT", name, &n);
    *len = (int)n;
    return r;
}
