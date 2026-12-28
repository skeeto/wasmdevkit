// gui_win32.cpp: the window, Direct3D 11, and Dear ImGui's backends
//
// Two halves share this file. With WASM_DEBUG_EDGE it is a translation unit
// of its own, the only one to see windows.h, d3d11.h and the backends,
// behind the plain C functions declared here. Without, main_win32.cpp
// includes it for the core's side: the os_gui* functions, which fit
// those to the core's types. Trimmed from prospero's src/gui_win32.cpp.
//
// This is free and unencumbered software released into the public domain.

using c16 = decltype(u'0');

enum { W32IN_MOVE, W32IN_BUTTON, W32IN_WHEEL, W32IN_KEY, W32IN_TEXT, W32IN_FOCUS, W32IN_OTHER };
enum { W32SHOW_NONE, W32SHOW_DRAW, W32SHOW_ALL };
enum { GEOM_X, GEOM_Y, GEOM_W, GEOM_H, GEOM_MAX, GEOM_OK, GEOM_COUNT };

struct W32Hooks {
    void *gui;
    void (*input)(void *, int kind);           // after ImGui had the event
    void (*wake)(void *);                      // the wake flag was cleared
    void (*force)(void *);                     // the next frame must present
    void (*scale)(void *, float);
    void (*minimized)(void *, int);
    void (*tick)(void *);                      // inside one: draw if due
    void (*frame)(void *);                     // draw now
    void (*placed)(void *, int const *geom);
    void (*systheme)(void *, int dark);
    void (*close)(void *);                     // a request
    void (*drop)(void *, c16 const *path);     // a file, on the window
};

extern "C" void     *w32gui_open(W32Hooks *, int const *geom);
extern "C" void      w32gui_show(void *);
extern "C" int       w32gui_wait(void *, long long us);
extern "C" void      w32gui_wake(void *);
extern "C" void      w32gui_newframe(void *);
extern "C" void      w32gui_present(void *, int how, unsigned clear);
extern "C" long long w32gui_refresh(void *);
extern "C" void      w32gui_keyrepeat(void *, float *delay, float *interval);
extern "C" float     w32gui_doubleclick(void);
extern "C" void      w32gui_theme(void *, int dark);
extern "C" int       w32gui_systheme(void *);
extern "C" float     w32gui_scale0(void);
extern "C" void      w32gui_title(void *, c16 const *);
extern "C" void      w32gui_close(void *);
extern "C" int       w32gui_opendialog(void *, c16 *path, int cap, c16 const *folder);
extern "C" void      w32gui_message(void *, c16 const *);              // a box, to be read
extern "C" void     *w32gui_font(int id, int *len);                    // a resource, or null
extern "C" char const *w32gui_adapter(void *);
#if WASM_DEBUG_SCRIPT
extern "C" int       w32gui_shot(void *, c16 const *path);             // the frame, a BMP
extern "C" void      w32gui_size(void *, int w, int h);                // of what is in the window
#endif

#if WASM_DEBUG_EDGE

#define _WIN32_WINNT 0x0a00  // Windows 10
#include <windows.h>
#include <commdlg.h>
#include <shellapi.h>
#include <dwmapi.h>
#include <d3d11.h>
#include <dxgi.h>
#include "imgui.h"
#include "imgui_impl_win32.h"
#include "imgui_impl_dx11.h"

extern IMGUI_IMPL_API LRESULT ImGui_ImplWin32_WndProcHandler(HWND, UINT, WPARAM, LPARAM);

enum {
    WM_APP_WAKE = WM_APP + 1,
    TIMER_MODAL = 1,
    PATH_MOST   = 1 << 15,
    DWMWA_DARK    = 20,  // DWMWA_USE_IMMERSIVE_DARK_MODE,
    DWMWA_OLDDARK = 19,  //   and before Windows 10 2004
};

struct W32Gui {
    W32Hooks                hooks;
    HWND                    hwnd;
    HANDLE                  timer;       // high-resolution waitable timer
    ID3D11Device           *device;
    ID3D11DeviceContext    *context;
    IDXGISwapChain         *swapchain;
    ID3D11RenderTargetView *rtv;
    int                     warp;        // the hardware device failed: WARP
    int                     presented;   // this device has shown a frame
    LONG                    wakeflag;    // a wake message is queued,
    int                     woken;       //   or came, and hooks.wake is to be called
    int                     occluded;
    int                     inmodal;     // inside a move, size or menu loop
    int                     width, height;
    int                     framedark;   // the title bar: -1 unset, 0, 1
    int                     showmax;
    float                   repdelay;    // the key repeat: seconds to the
    float                   repgap;      // first, and between
    char                    adapter[256];
};

static void keyrepeat(W32Gui *w)
{
    UINT delay = 1, speed = 31;
    SystemParametersInfoW(SPI_GETKEYBOARDDELAY, 0, &delay, 0);
    SystemParametersInfoW(SPI_GETKEYBOARDSPEED, 0, &speed, 0);
    delay = delay>3  ? 3  : delay;
    speed = speed>31 ? 31 : speed;
    w->repdelay = 0.25f * (float)(delay + 1);
    w->repgap   = 1 / (2.5f + 27.5f*(float)speed/31);
}

extern "C" void w32gui_keyrepeat(void *p, float *delay, float *interval)
{
    W32Gui *w = (W32Gui *)p;
    *delay    = w->repdelay;
    *interval = w->repgap;
}

static int systemdark(void)
{
    DWORD v = 1, n = sizeof(v);
    LSTATUS r = RegGetValueW(
        HKEY_CURRENT_USER,
        L"Software\\Microsoft\\Windows\\CurrentVersion\\Themes\\Personalize",
        L"AppsUseLightTheme", RRF_RT_REG_DWORD, 0, &v, &n
    );
    return r==ERROR_SUCCESS && v==0;
}

static int makertv(W32Gui *w)
{
    ID3D11Texture2D *back = 0;
    if (FAILED(w->swapchain->GetBuffer(0, IID_PPV_ARGS(&back)))) {
        return 0;
    }
    HRESULT r = w->device->CreateRenderTargetView(back, 0, &w->rtv);
    back->Release();
    return SUCCEEDED(r);
}

static void resetdevice(W32Gui *w);

static void resize(W32Gui *w, int width, int height)
{
    if (!w->swapchain || width<=0 || height<=0) {
        return;
    }
    if (width==w->width && height==w->height) {
        return;
    }
    if (w->rtv) {
        w->rtv->Release();
        w->rtv = 0;
    }
    w->width  = width;
    w->height = height;
    HRESULT r = w->swapchain->ResizeBuffers(0, (UINT)width, (UINT)height,
                                            DXGI_FORMAT_UNKNOWN, 0);
    if (FAILED(r) || !makertv(w)) {
        resetdevice(w);
    }
}

static int inputkind(UINT msg)
{
    switch (msg) {
    case WM_MOUSEMOVE:
    case WM_NCMOUSEMOVE:
        return W32IN_MOVE;
    case WM_LBUTTONDOWN: case WM_LBUTTONDBLCLK: case WM_LBUTTONUP:
    case WM_RBUTTONDOWN: case WM_RBUTTONDBLCLK: case WM_RBUTTONUP:
    case WM_MBUTTONDOWN: case WM_MBUTTONDBLCLK: case WM_MBUTTONUP:
    case WM_XBUTTONDOWN: case WM_XBUTTONDBLCLK: case WM_XBUTTONUP:
        return W32IN_BUTTON;
    case WM_MOUSEWHEEL:
    case WM_MOUSEHWHEEL:
        return W32IN_WHEEL;
    case WM_KEYDOWN: case WM_KEYUP: case WM_SYSKEYDOWN: case WM_SYSKEYUP:
        return W32IN_KEY;
    case WM_CHAR:
        return W32IN_TEXT;
    case WM_SETFOCUS:
        return W32IN_FOCUS;
    case WM_KILLFOCUS: case WM_MOUSELEAVE: case WM_NCMOUSELEAVE:
    case WM_INPUTLANGCHANGE: case WM_DEVICECHANGE: case WM_SETTINGCHANGE:
        return W32IN_OTHER;
    }
    return -1;
}

static void placed(W32Gui *w)
{
    if (!w->hwnd || IsIconic(w->hwnd) || !IsWindowVisible(w->hwnd)) {
        return;
    }
    WINDOWPLACEMENT wp = {};
    wp.length = sizeof(wp);
    GetWindowPlacement(w->hwnd, &wp);
    RECT r = wp.rcNormalPosition;
    if (!IsZoomed(w->hwnd)) {
        GetWindowRect(w->hwnd, &r);
    }
    int geom[GEOM_COUNT] = {
        (int)r.left, (int)r.top, (int)(r.right-r.left), (int)(r.bottom-r.top),
        IsZoomed(w->hwnd)!=0, 1,
    };
    w->hooks.placed(w->hooks.gui, geom);
}

static void wake(W32Gui *w)
{
    if (w->woken) {
        w->woken = 0;
        InterlockedExchange(&w->wakeflag, 0);  // before it looks: what's next is another
        w->hooks.wake(w->hooks.gui);
    }
}

static LRESULT CALLBACK wndproc(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp)
{
    W32Gui *w = (W32Gui *)GetWindowLongPtrW(hwnd, GWLP_USERDATA);
    if (!w) {
        return DefWindowProcW(hwnd, msg, wp, lp);
    }
    W32Hooks *h = &w->hooks;
    if ((msg==WM_KEYDOWN || msg==WM_KEYUP || msg==WM_SYSKEYDOWN || msg==WM_SYSKEYUP) &&
            wp==VK_CANCEL) {
        wp = VK_PAUSE;  // the same key with Ctrl
    }
    if (ImGui_ImplWin32_WndProcHandler(hwnd, msg, wp, lp)) {
        return 1;
    }
    if ((msg==WM_KEYDOWN || msg==WM_SYSKEYDOWN) && !(lp & (1<<30))) {
        keyrepeat(w);
    }
    int kind = inputkind(msg);
    if (kind >= 0) {
        h->input(h->gui, kind);
    }

    switch (msg) {
    case WM_APP_WAKE:
        w->woken = 1;  // a posted message comes before all input, so no more is done here
        return 0;

    case WM_SIZE:
        if (wp == SIZE_MINIMIZED) {
            h->minimized(h->gui, 1);
            return 0;
        }
        resize(w, LOWORD(lp), HIWORD(lp));
        h->minimized(h->gui, 0);
        h->force(h->gui);
        h->frame(h->gui);  // at once, even inside a modal resize
        placed(w);
        return 0;
    case WM_MOVE:
        placed(w);
        return 0;

    case WM_ENTERSIZEMOVE:
    case WM_ENTERMENULOOP:
        w->inmodal = 1;
        SetTimer(hwnd, TIMER_MODAL, 10, 0);
        return 0;
    case WM_EXITSIZEMOVE:
    case WM_EXITMENULOOP:
        w->inmodal = 0;
        KillTimer(hwnd, TIMER_MODAL);
        return 0;
    case WM_TIMER:
        if (wp == TIMER_MODAL) {
            wake(w);
            h->tick(h->gui);
            return 0;
        }
        break;

    case WM_PAINT: {
        PAINTSTRUCT ps;
        BeginPaint(hwnd, &ps);
        EndPaint(hwnd, &ps);
        w->occluded = 0;
        h->minimized(h->gui, 0);
        h->force(h->gui);
        if (w->inmodal) {
            h->frame(h->gui);
        }
    } return 0;

    case WM_ACTIVATE:
        if (LOWORD(wp)!=WA_INACTIVE && w->occluded) {
            w->occluded = 0;
            h->minimized(h->gui, 0);
            h->force(h->gui);
        }
        break;

    case WM_DPICHANGED: {
        RECT *r = (RECT *)lp;
        SetWindowPos(hwnd, 0, r->left, r->top, r->right-r->left,
                     r->bottom-r->top, SWP_NOZORDER|SWP_NOACTIVATE);
        h->scale(h->gui, (float)HIWORD(wp) / 96.0f);
        h->force(h->gui);
    } return 0;

    case WM_SETTINGCHANGE:
        if (lp && !lstrcmpW((LPCWSTR)lp, L"ImmersiveColorSet")) {
            h->systheme(h->gui, systemdark());
        }
        break;

    case WM_SYSKEYDOWN:
        if (wp!=VK_F4 && wp!=VK_SPACE) {
            return 0;  // no menu loop for F10 or Alt
        }
        break;
    case WM_SYSCOMMAND:
        if ((wp & 0xfff0)==SC_KEYMENU && lp!=' ') {
            return 0;  // but Alt+Space opens the window's own menu
        }
        break;

    case WM_CLOSE:
        h->close(h->gui);
        return 0;

    case WM_DROPFILES: {
        HDROP    d = (HDROP)wp;
        wchar_t *p = (wchar_t *)HeapAlloc(GetProcessHeap(), 0, PATH_MOST*sizeof(wchar_t));
        if (p && DragQueryFileW(d, 0, p, PATH_MOST)) {
            h->drop(h->gui, (c16 const *)p);
        }
        if (p) HeapFree(GetProcessHeap(), 0, p);
        DragFinish(d);
    } return 0;

    case WM_DESTROY:
        PostQuitMessage(0);
        return 0;
    }
    return DefWindowProcW(hwnd, msg, wp, lp);
}

static int makedevice(W32Gui *w, D3D_DRIVER_TYPE type)
{
    DXGI_SWAP_CHAIN_DESC sd = {};
    sd.BufferCount       = 2;
    sd.BufferDesc.Format = DXGI_FORMAT_R8G8B8A8_UNORM;
    sd.BufferUsage       = DXGI_USAGE_RENDER_TARGET_OUTPUT;
    sd.OutputWindow      = w->hwnd;
    sd.SampleDesc.Count  = 1;
    sd.Windowed          = TRUE;
    sd.SwapEffect        = DXGI_SWAP_EFFECT_FLIP_DISCARD;
    D3D_FEATURE_LEVEL levels[] = {D3D_FEATURE_LEVEL_11_0, D3D_FEATURE_LEVEL_10_0};
    D3D_FEATURE_LEVEL got;
    HRESULT r = D3D11CreateDeviceAndSwapChain(
        0, type, 0, 0, levels, 2, D3D11_SDK_VERSION, &sd, &w->swapchain,
        &w->device, &got, &w->context
    );
    if (r == DXGI_ERROR_INVALID_CALL) {
        sd.SwapEffect = DXGI_SWAP_EFFECT_DISCARD;  // before Windows 10
        r = D3D11CreateDeviceAndSwapChain(
            0, type, 0, 0, levels, 2, D3D11_SDK_VERSION, &sd, &w->swapchain,
            &w->device, &got, &w->context
        );
    }
    return r == S_OK;
}

static void dropdevice(W32Gui *w)
{
    if (w->rtv)       w->rtv->Release();
    if (w->swapchain) w->swapchain->Release();
    if (w->context)   w->context->Release();
    if (w->device)    w->device->Release();
    w->rtv       = 0;
    w->swapchain = 0;
    w->context   = 0;
    w->device    = 0;
}

static int makedevices(W32Gui *w)
{
    int  ok = 0;
    char env[8];
    w->warp |= GetEnvironmentVariableA("WASM_DEBUG_WARP", env, sizeof(env)) != 0;  // to try it
    if (!w->warp) {
        ok = makedevice(w, D3D_DRIVER_TYPE_HARDWARE) && makertv(w);
        if (!ok) {
            dropdevice(w);
            w->warp = 1;
        }
    }
    if (!ok) {
        ok = makedevice(w, D3D_DRIVER_TYPE_WARP) && makertv(w);
        if (!ok) {
            dropdevice(w);
            return 0;
        }
    }
    IDXGIFactory *factory = 0;
    if (SUCCEEDED(w->swapchain->GetParent(IID_PPV_ARGS(&factory)))) {
        factory->MakeWindowAssociation(w->hwnd, DXGI_MWA_NO_ALT_ENTER);
        factory->Release();
    }
    IDXGIDevice  *dxgi = 0;
    IDXGIAdapter *ad   = 0;
    if (SUCCEEDED(w->device->QueryInterface(IID_PPV_ARGS(&dxgi)))) {
        if (SUCCEEDED(dxgi->GetAdapter(&ad))) {
            DXGI_ADAPTER_DESC desc = {};
            ad->GetDesc(&desc);
            WideCharToMultiByte(CP_UTF8, 0, desc.Description, -1, w->adapter,
                                sizeof(w->adapter), 0, 0);
            ad->Release();
        }
        dxgi->Release();
    }
    w->presented = 0;
    return 1;
}

static void resetdevice(W32Gui *w)
{
    if (!w->presented) {
        w->warp = 1;
    }
    char const *(*clipboard)(ImGuiContext *) = ImGui::GetPlatformIO().Platform_GetClipboardTextFn;
    ImGui_ImplDX11_Shutdown();
    ImGui_ImplWin32_Shutdown();
    ImGui::GetPlatformIO().Platform_GetClipboardTextFn = clipboard;  // the core's own
    dropdevice(w);
    if (!makedevices(w)) {
        w32gui_message(w, u"Could not create a Direct3D 11 device.");
        ExitProcess(2);
    }
    ImGui_ImplWin32_Init(w->hwnd);
    ImGui_ImplDX11_Init(w->device, w->context);
    w->hooks.force(w->hooks.gui);
}

extern "C" void *w32gui_open(W32Hooks *hooks, int const *geom)
{
    W32Gui *w = (W32Gui *)HeapAlloc(GetProcessHeap(), HEAP_ZERO_MEMORY, sizeof(W32Gui));
    if (!w) {
        return 0;
    }
    w->hooks     = *hooks;
    w->framedark = -1;
    keyrepeat(w);
    w->timer = CreateWaitableTimerExW(0, 0, CREATE_WAITABLE_TIMER_HIGH_RESOLUTION,
                                      TIMER_ALL_ACCESS);
    if (!w->timer) {
        w->timer = CreateWaitableTimerW(0, 0, 0);
    }

    HINSTANCE   inst = GetModuleHandleW(0);
    int         big  = GetSystemMetrics(SM_CXICON);
    int         tiny = GetSystemMetrics(SM_CXSMICON);
    WNDCLASSEXW wc   = {};
    wc.cbSize        = sizeof(wc);
    wc.style         = CS_CLASSDC;
    wc.lpfnWndProc   = wndproc;
    wc.hInstance     = inst;
    wc.hCursor       = LoadCursorW(0, (LPCWSTR)IDC_ARROW);
    wc.hIcon         = (HICON)LoadImageW(inst, MAKEINTRESOURCEW(1), IMAGE_ICON, big, big, 0);
    wc.hIconSm       = (HICON)LoadImageW(inst, MAKEINTRESOURCEW(1), IMAGE_ICON, tiny, tiny, 0);
    wc.lpszClassName = L"wasm-debug";
    RegisterClassExW(&wc);

    // Where it was, if a display is still there that has its title, and no
    // larger than there is room for
    int      third = geom[GEOM_W]/3;
    RECT     title = {geom[GEOM_X]+third, geom[GEOM_Y]+8, geom[GEOM_X]+2*third, geom[GEOM_Y]+24};
    HMONITOR on    = geom[GEOM_OK] ? MonitorFromRect(&title, MONITOR_DEFAULTTONULL) : 0;
    int      x     = on ? geom[GEOM_X] : CW_USEDEFAULT;
    int      y     = on ? geom[GEOM_Y] : CW_USEDEFAULT;
    int      width = geom[GEOM_W];
    int      high  = geom[GEOM_H];
    MONITORINFO m  = {};
    m.cbSize = sizeof(m);
    if (GetMonitorInfoW(on ? on : MonitorFromPoint({0, 0}, MONITOR_DEFAULTTOPRIMARY), &m)) {
        int w1 = m.rcWork.right - m.rcWork.left;
        int h1 = m.rcWork.bottom - m.rcWork.top;
        width = width<w1 ? width : w1;
        high  = high<h1  ? high  : h1;
    }
    w->showmax = geom[GEOM_MAX];
    w->hwnd = CreateWindowExW(
        0, L"wasm-debug", L"wasm-debug", WS_OVERLAPPEDWINDOW, x, y,
        width, high, 0, 0, inst, 0
    );
    if (!w->hwnd) {
        return 0;
    }
    DragAcceptFiles(w->hwnd, TRUE);
    if (!makedevices(w)) {
        DestroyWindow(w->hwnd);
        return 0;
    }
    RECT cr;
    GetClientRect(w->hwnd, &cr);
    w->width  = cr.right;
    w->height = cr.bottom;
    ImGui_ImplWin32_Init(w->hwnd);
    ImGui_ImplDX11_Init(w->device, w->context);
    hooks->scale(hooks->gui, ImGui_ImplWin32_GetDpiScaleForHwnd(w->hwnd));
    SetWindowLongPtrW(w->hwnd, GWLP_USERDATA, (LONG_PTR)w);
    return w;
}

extern "C" void w32gui_show(void *p)
{
    W32Gui *w = (W32Gui *)p;
    ShowWindow(w->hwnd, w->showmax ? SW_SHOWMAXIMIZED : SW_SHOWDEFAULT);
}

extern "C" int w32gui_wait(void *p, long long us)
{
    W32Gui *w = (W32Gui *)p;
    if (us < 0) {
        MsgWaitForMultipleObjectsEx(0, 0, INFINITE, QS_ALLINPUT, MWMO_INPUTAVAILABLE);
    } else if (us > 0) {
        LARGE_INTEGER due;
        due.QuadPart = -us * 10;  // relative, in 100 ns units
        SetWaitableTimer(w->timer, &due, 0, 0, 0, 0);
        MsgWaitForMultipleObjectsEx(1, &w->timer, INFINITE, QS_ALLINPUT,
                                    MWMO_INPUTAVAILABLE);
    }
    MSG m;
    while (PeekMessageW(&m, 0, 0, 0, PM_REMOVE)) {
        if (m.message == WM_QUIT) {
            return 0;
        }
        TranslateMessage(&m);
        DispatchMessageW(&m);
    }
    wake(w);
    return 1;
}

extern "C" void w32gui_wake(void *p)
{
    W32Gui *w = (W32Gui *)p;
    if (!InterlockedExchange(&w->wakeflag, 1)) {
        PostMessageW(w->hwnd, WM_APP_WAKE, 0, 0);
    }
}

extern "C" void w32gui_newframe(void *)
{
    ImGui_ImplDX11_NewFrame();
    ImGui_ImplWin32_NewFrame();
}

extern "C" void w32gui_present(void *p, int how, unsigned clear)
{
    W32Gui     *w  = (W32Gui *)p;
    ImDrawData *dd = ImGui::GetDrawData();
    if (how == W32SHOW_NONE) {
        for (int i = 0; dd->Textures && i < dd->Textures->Size; i++) {
            ImTextureData *tex = (*dd->Textures)[i];
            if (tex->Status != ImTextureStatus_OK) {
                ImGui_ImplDX11_UpdateTexture(tex);
            }
        }
        return;
    }
    float rgba[4] = {
        (float)(clear&255)/255, (float)(clear>>8&255)/255,
        (float)(clear>>16&255)/255, 1,
    };
    w->context->OMSetRenderTargets(1, &w->rtv, 0);
    w->context->ClearRenderTargetView(w->rtv, rgba);
    ImGui_ImplDX11_RenderDrawData(dd);
    if (how == W32SHOW_DRAW) {
        return;
    }
    HRESULT r = w->swapchain->Present(1, 0);
    if (r == DXGI_STATUS_OCCLUDED) {
        w->occluded = 1;
        w->hooks.minimized(w->hooks.gui, 1);
    } else if (FAILED(r)) {
        resetdevice(w);
    } else {
        w->presented = 1;
    }
}

extern "C" char const *w32gui_adapter(void *p)
{
    return ((W32Gui *)p)->adapter;
}

#if WASM_DEBUG_SCRIPT
extern "C" void w32gui_size(void *p, int width, int height)
{
    W32Gui *w = (W32Gui *)p;
    RECT    r = {0, 0, width, height};
    AdjustWindowRectExForDpi(&r, WS_OVERLAPPEDWINDOW, 0, 0, GetDpiForWindow(w->hwnd));
    SetWindowPos(w->hwnd, 0, 0, 0, r.right-r.left, r.bottom-r.top,
                 SWP_NOMOVE|SWP_NOZORDER|SWP_NOACTIVATE);
}

// Draw the frame again and save it, from the GPU: needs no desktop.
extern "C" int w32gui_shot(void *p, c16 const *path)
{
    W32Gui          *w    = (W32Gui *)p;
    ID3D11Texture2D *back = 0;
    ID3D11Texture2D *copy = 0;
    w32gui_present(p, W32SHOW_DRAW, 0);
    if (FAILED(w->swapchain->GetBuffer(0, IID_PPV_ARGS(&back)))) {
        return 0;
    }
    D3D11_TEXTURE2D_DESC td;
    back->GetDesc(&td);
    td.Usage          = D3D11_USAGE_STAGING;
    td.BindFlags      = 0;
    td.CPUAccessFlags = D3D11_CPU_ACCESS_READ;
    td.MiscFlags      = 0;
    int ok = 0;
    if (SUCCEEDED(w->device->CreateTexture2D(&td, 0, &copy))) {
        w->context->CopyResource(copy, back);
        D3D11_MAPPED_SUBRESOURCE m;
        if (SUCCEEDED(w->context->Map(copy, 0, D3D11_MAP_READ, 0, &m))) {
            DWORD size = td.Width*td.Height*4;
            BITMAPFILEHEADER fh = {};
            BITMAPINFOHEADER ih = {};
            fh.bfType     = 0x4d42;
            fh.bfOffBits  = sizeof(fh) + sizeof(ih);
            fh.bfSize     = fh.bfOffBits + size;
            ih.biSize     = sizeof(ih);
            ih.biWidth    = (LONG)td.Width;
            ih.biHeight   = -(LONG)td.Height;
            ih.biPlanes   = 1;
            ih.biBitCount = 32;
            BYTE *px = (BYTE *)HeapAlloc(GetProcessHeap(), 0, size);
            for (UINT y = 0; px && y < td.Height; y++) {
                BYTE *s = (BYTE *)m.pData + y*m.RowPitch;
                BYTE *d = px + y*td.Width*4;
                for (UINT x = 0; x < td.Width; x++, s += 4, d += 4) {
                    d[0] = s[2]; d[1] = s[1]; d[2] = s[0]; d[3] = 255;
                }
            }
            HANDLE f = CreateFileW((LPCWSTR)path, GENERIC_WRITE, 0, 0, CREATE_ALWAYS, 0, 0);
            DWORD  n;
            ok = px && f!=INVALID_HANDLE_VALUE &&
                 WriteFile(f, &fh, sizeof(fh), &n, 0) &&
                 WriteFile(f, &ih, sizeof(ih), &n, 0) &&
                 WriteFile(f, px, size, &n, 0);
            if (f != INVALID_HANDLE_VALUE) CloseHandle(f);
            if (px) HeapFree(GetProcessHeap(), 0, px);
            w->context->Unmap(copy, 0);
        }
        copy->Release();
    }
    back->Release();
    return ok;
}
#endif

extern "C" long long w32gui_refresh(void *p)
{
    W32Gui *w = (W32Gui *)p;
    HDC dc = GetDC(w->hwnd);
    int hz = GetDeviceCaps(dc, VREFRESH);
    ReleaseDC(w->hwnd, dc);
    return 1000000 / (hz>1 ? hz : 60);
}

extern "C" float w32gui_doubleclick(void)  // seconds
{
    return (float)GetDoubleClickTime()/1000;
}

extern "C" void w32gui_theme(void *p, int dark)
{
    W32Gui *w = (W32Gui *)p;
    if (!w->hwnd || w->framedark==dark) {
        return;
    }
    BOOL    v = dark;
    HRESULT r = DwmSetWindowAttribute(w->hwnd, DWMWA_DARK, &v, sizeof(v));
    if (FAILED(r)) {
        r = DwmSetWindowAttribute(w->hwnd, DWMWA_OLDDARK, &v, sizeof(v));
    }
    if (w->framedark>=0 && IsWindowVisible(w->hwnd)) {
        BOOL active = GetActiveWindow() == w->hwnd;
        SendMessageW(w->hwnd, WM_NCACTIVATE, !active, 0);
        SendMessageW(w->hwnd, WM_NCACTIVATE, active, 0);
    }
    w->framedark = dark;
}

extern "C" int w32gui_systheme(void *)
{
    return systemdark();
}

extern "C" float w32gui_scale0(void)
{
    return ImGui_ImplWin32_GetDpiScaleForMonitor(
        MonitorFromPoint({0, 0}, MONITOR_DEFAULTTOPRIMARY)
    );
}

extern "C" void w32gui_title(void *p, c16 const *s)
{
    SetWindowTextW(((W32Gui *)p)->hwnd, (LPCWSTR)s);
}

extern "C" int w32gui_opendialog(void *p, c16 *path, int cap, c16 const *folder)
{
    W32Gui       *w  = (W32Gui *)p;
    OPENFILENAMEW of = {};
    path[0] = 0;
    of.lStructSize = sizeof(of);
    of.hwndOwner   = w->hwnd;
    of.lpstrFilter = L"WebAssembly modules (*.wasm)\0*.wasm\0All files\0*.*\0";
    of.lpstrFile   = (wchar_t *)path;
    of.nMaxFile    = (DWORD)cap;
    of.lpstrInitialDir = (LPCWSTR)folder;
    of.Flags       = OFN_FILEMUSTEXIST | OFN_NOCHANGEDIR | OFN_EXPLORER;
    return GetOpenFileNameW(&of);
}

extern "C" void w32gui_close(void *p)
{
    W32Gui *w = (W32Gui *)p;
    SetWindowLongPtrW(w->hwnd, GWLP_USERDATA, 0);
    ImGui_ImplDX11_Shutdown();
    ImGui_ImplWin32_Shutdown();
    dropdevice(w);
    DestroyWindow(w->hwnd);
    w->hwnd = 0;
}

extern "C" void w32gui_message(void *p, c16 const *text)
{
    #if WASM_DEBUG_SCRIPT  // nobody is there to close it
    char  s[1<<10];
    int   n   = WideCharToMultiByte(CP_UTF8, 0, (LPCWSTR)text, -1, s, sizeof(s), 0, 0);
    DWORD out = 0;
    (void)p;
    WriteFile(GetStdHandle(STD_ERROR_HANDLE), s, n>0 ? (DWORD)n-1 : 0, &out, 0);
    #else
    MessageBoxW(p ? ((W32Gui *)p)->hwnd : 0, (LPCWSTR)text, L"wasm-debug", MB_ICONERROR);
    #endif
}

extern "C" void *w32gui_font(int id, int *len)
{
    HRSRC r = FindResourceW(0, MAKEINTRESOURCEW(id), MAKEINTRESOURCEW(10));  // RT_RCDATA
    *len = r ? (int)SizeofResource(0, r) : 0;
    return r ? LockResource(LoadResource(0, r)) : 0;
}

extern "C" void wasmdebugmain();

int WINAPI WinMain(HINSTANCE, HINSTANCE, LPSTR, int)
{
    wasmdebugmain();
    return 0;
}


#else  // the core's side, included by main_win32.cpp

static_assert((i32)W32IN_KEY==INPUT_KEY && (i32)W32IN_OTHER==INPUT_OTHER);
static_assert((i32)W32SHOW_DRAW==PRESENT_DRAW && (i32)W32SHOW_ALL==PRESENT_SHOW);

static void hookinput(void *g, int kind)        { gui_input((Gui *)g, kind); }
static void hookwake(void *g)                   { gui_wake((Gui *)g); }
static void hookforce(void *g)                  { gui_force((Gui *)g); }
static void hookscale(void *g, float s)         { gui_scale((Gui *)g, s); }
static void hookminimized(void *g, int on)      { gui_minimized((Gui *)g, on); }
static void hooktick(void *g)                   { gui_tick((Gui *)g); }
static void hookframe(void *g)                  { gui_frame((Gui *)g); }
static void hooksystheme(void *g, int dark)     { gui_systheme((Gui *)g, dark); }
static void hookclose(void *g)                  { gui_close((Gui *)g); }

static void hookplaced(void *g, int const *m)
{
    gui_placed((Gui *)g, {m[GEOM_X], m[GEOM_Y], m[GEOM_W], m[GEOM_H], m[GEOM_MAX], m[GEOM_OK]});
}

static void hookdrop(void *g, c16 const *path)
{
    Arena a = newarena(((Gui *)g)->dropmem);
    gui_open((Gui *)g, slashes(fromwide(&a, (c16 *)path)));
}

static b32 os_guiopen(Os *os, Gui *g, Arena, WinGeom at)
{
    W32Hooks h = {};
    h.gui       = g;
    h.input     = hookinput;
    h.wake      = hookwake;
    h.force     = hookforce;
    h.scale     = hookscale;
    h.minimized = hookminimized;
    h.tick      = hooktick;
    h.frame     = hookframe;
    h.placed    = hookplaced;
    h.systheme  = hooksystheme;
    h.close     = hookclose;
    h.drop      = hookdrop;
    if (!at.ok) {
        f32 s = w32gui_scale0();
        at.w  = (i32)(1360*s);
        at.h  = (i32)(860*s);
    }
    int geom[GEOM_COUNT] = {at.x, at.y, at.w, at.h, at.max, at.ok};
    os->gui = w32gui_open(&h, geom);
    if (!os->gui) {
        return 0;
    }
    gui_systheme(g, w32gui_systheme(os->gui));
    return 1;
}

static void os_guishow(Os *os)                 { w32gui_show(os->gui); }
static b32  os_guiwait(Os *os, i64 us)         { return w32gui_wait(os->gui, us); }
static void os_guinewframe(Os *os)             { w32gui_newframe(os->gui); }
static i64  os_guirefresh(Os *os)              { return w32gui_refresh(os->gui); }
static f32  os_guidoubleclick(Os *)            { return w32gui_doubleclick(); }
static void os_guitheme(Os *os, b32 dark)      { if (os->gui) w32gui_theme(os->gui, dark); }
static void os_guiclose(Os *os)                { w32gui_close(os->gui); }
static char const *os_guiadapter(Os *os)       { return w32gui_adapter(os->gui); }
static void os_guikeyrepeat(Os *os, f32 *a, f32 *b) { w32gui_keyrepeat(os->gui, a, b); }
static void os_guipresent(Os *os, i32 how, u32 clear)
{
    w32gui_present(os->gui, how, clear);
}

static void os_guititle(Os *os, Arena scratch, Str title)
{
    w32gui_title(os->gui, towide(&scratch, title));
}

static Str os_guiopenfile(Os *os, Arena *a, Str folder)
{
    Arena t    = carve(a, 2*PATH_ROOM);
    c16  *path = alloc<c16>(&t, PATH_CAP);
    c16  *from = towide(&t, folder);
    for (iz i = 0; from[i]; i++) {
        from[i] = from[i]=='/' ? u'\\' : from[i];
    }
    return w32gui_opendialog(os->gui, path, PATH_CAP, from) ? slashes(fromwide(a, path)) : Str{};
}

static void os_guitell(Os *os, Arena scratch, Str s)
{
    w32gui_message(os->gui, towide(&scratch, s));
}

static Str os_font(Os *, i32 id)
{
    i32 len = 0;
    u8 *r   = (u8 *)w32gui_font(id, &len);
    return {r, len};
}

// It's mapped, and only the parts that are drawn from are ever read.
static Str os_systemfont(Os *, Arena scratch, Str name)
{
    c16 *w = alloc<c16>(&scratch, PATH_CAP);
    if (!GetSystemWindowsDirectoryW(w, PATH_CAP)) {
        return {};
    }
    Str path = concat(&scratch, concat(&scratch, fromwide(&scratch, w), "\\Fonts\\"), name);
    uz  h    = CreateFileW(widepath(&scratch, path), GENERIC_READ, FILE_SHARE_ALL, 0,
                           OPEN_EXISTING, 0, 0);
    if (h == INVALID_HANDLE_VALUE) {
        return {};
    }
    i64 len = 0;
    uz  map = GetFileSizeEx(h, &len) && len<=0x7fffffff
            ? CreateFileMappingW(h, 0, PAGE_READONLY, 0, 0, 0) : 0;
    Str r   = {map ? MapViewOfFile(map, FILE_MAP_READ, 0, 0, 0) : 0, len};
    if (map) {
        CloseHandle(map);
    }
    CloseHandle(h);
    return r;
}

#if WASM_DEBUG_SCRIPT
static b32 os_guishot(Os *os, Arena scratch, Str path)
{
    return w32gui_shot(os->gui, towide(&scratch, path));
}
#endif

#endif
