// The vtable of IDirect3DDevice9 is shared by every device of the same d3d9.dll, so a throw-away device
// (null reference rasteriser, hidden window) is enough to find EndScene / Present / Reset, and patching
// them affects the game's real device.
#include "D3DHud.h"
#include "HudView.h"
#include "ImShared.h"
#include "KhaosPage.h"
#include "Win32Hooks.h"
#include "imgui.h"
#include "backends/imgui_impl_dx9.h"
#include <d3d9.h>
#include <algorithm>

namespace d3dhud {
namespace {
using EndSceneFn = HRESULT(STDMETHODCALLTYPE*)(IDirect3DDevice9*);
using PresentFn = HRESULT(STDMETHODCALLTYPE*)(IDirect3DDevice9*, const RECT*, const RECT*, HWND, const RGNDATA*);
using ResetFn = HRESULT(STDMETHODCALLTYPE*)(IDirect3DDevice9*, D3DPRESENT_PARAMETERS*);
EndSceneFn g_endScene = nullptr;
PresentFn g_present = nullptr;
ResetFn g_reset = nullptr;

ImGuiContext* g_ctx = nullptr;
IDirect3DDevice9* g_dev = nullptr;
bool g_backend = false, g_failed = false, g_drawn = false;
int g_faults = 0;
double g_prevTime = 0;
long g_frames = 0;

void ShutdownBackend() {
    if (g_backend && g_ctx) { ImGui::SetCurrentContext(g_ctx); ImGui_ImplDX9_Shutdown(); }
    g_backend = false; g_dev = nullptr;
}

bool Ensure(IDirect3DDevice9* dev) {
    if (!g_ctx) {
        g_ctx = ImGui::CreateContext();
        if (!g_ctx) return false;
        ImGui::SetCurrentContext(g_ctx);
        ImGuiIO& io = ImGui::GetIO();
        io.IniFilename = nullptr; io.LogFilename = nullptr;
        io.ConfigFlags |= ImGuiConfigFlags_NoMouseCursorChange;
        ImGui::StyleColorsDark();
    }
    ImGui::SetCurrentContext(g_ctx);
    if (g_backend && g_dev == dev) return true;
    ShutdownBackend();
    ImGui::SetCurrentContext(g_ctx);
    if (!ImGui_ImplDX9_Init(dev)) return false;
    g_backend = true; g_dev = dev;
    return true;
}

bool BackbufferSize(IDirect3DDevice9* dev, UINT& w, UINT& h, bool requireTarget) {
    IDirect3DSurface9 *rt = nullptr, *bb = nullptr;
    bool ok = false;
    if (SUCCEEDED(dev->GetBackBuffer(0, 0, D3DBACKBUFFER_TYPE_MONO, &bb)) && bb) {
        D3DSURFACE_DESC d;
        if (SUCCEEDED(bb->GetDesc(&d))) {
            w = d.Width; h = d.Height; ok = true;
            if (requireTarget) {
                ok = false;
                if (SUCCEEDED(dev->GetRenderTarget(0, &rt)) && rt) {
                    D3DSURFACE_DESC r;
                    // the same surface, or one with the back buffer's size and format (some renderers hand out a twin)
                    if (rt == bb || (SUCCEEDED(rt->GetDesc(&r)) && r.Width == d.Width && r.Height == d.Height && r.Format == d.Format)) ok = true;
                }
            }
        }
    }
    if (rt) rt->Release();
    if (bb) bb->Release();
    return ok;
}

long g_nEnd = 0, g_nEndOnTarget = 0, g_nPresent = 0, g_nDrawEnd = 0, g_nDrawPresent = 0;
double g_lastDraw = 0, g_lastLog = 0;
bool g_inFallback = false;

// Returns true when a frame was drawn.
bool DrawHud(IDirect3DDevice9* dev, bool requireTarget) {
    UINT w = 0, h = 0;
    if (!BackbufferSize(dev, w, h, requireTarget)) return false;
    if (requireTarget) ++g_nEndOnTarget;
    bool drawn = false;
    khaospage::Lock();  // ImGui keeps one global "current context": the page (other thread) must not run meanwhile
    try {
        if (Ensure(dev)) {
            ImGuiIO& io = ImGui::GetIO();
            double now = w32::Now();
            io.DeltaTime = g_prevTime > 0 ? (float)std::min(0.25, std::max(0.0005, now - g_prevTime)) : 1.0f / 60.0f;
            g_prevTime = now;
            io.DisplaySize = ImVec2((float)w, (float)h);
            ImGui_ImplDX9_NewFrame();
            ImGui::NewFrame();
            hudview::Draw(imshared::GetConfig(), imshared::GetHudSnapshot(1.0f), (float)w, (float)h);
            ImGui::EndFrame();
            ImGui::Render();
            ImGui_ImplDX9_RenderDrawData(ImGui::GetDrawData());
            drawn = true;
            if (++g_frames == 1) w32::Log("D3DHud: first frame drawn (%ux%u, %s)", w, h, requireTarget ? "in EndScene" : "in Present");
        } else {
            g_failed = true;
            w32::Log("D3DHud: could not start the DX9 backend");
        }
    } catch (...) {
        if (++g_faults >= 3) { g_failed = true; w32::Log("D3DHud: disabled after repeated faults"); }
    }
    khaospage::Unlock();
    return drawn;
}

HRESULT STDMETHODCALLTYPE HookEndScene(IDirect3DDevice9* dev) {
    ++g_nEnd;
    if (!g_failed && !g_inFallback && imshared::HudNeedsDraw()) {
        double now = w32::Now();
        // once per frame (Present re-arms it); also re-arms by itself if Present never reaches us
        if ((!g_drawn || now - g_lastDraw > 0.05) && DrawHud(dev, true)) { g_drawn = true; g_lastDraw = now; ++g_nDrawEnd; }
    }
    return g_endScene(dev);
}

HRESULT STDMETHODCALLTYPE HookPresent(IDirect3DDevice9* dev, const RECT* a, const RECT* b, HWND c, const RGNDATA* d) {
    ++g_nPresent;
    if (!g_failed && !g_drawn && imshared::HudNeedsDraw()) {
        // nothing was drawn during EndScene this frame (the render target was never the back buffer): draw now, in a scene of our own
        IDirect3DSurface9 *bb = nullptr, *old = nullptr;
        if (SUCCEEDED(dev->GetBackBuffer(0, 0, D3DBACKBUFFER_TYPE_MONO, &bb)) && bb) {
            dev->GetRenderTarget(0, &old);
            dev->SetRenderTarget(0, bb);
            if (SUCCEEDED(dev->BeginScene())) {
                g_inFallback = true;
                if (DrawHud(dev, false)) ++g_nDrawPresent;
                dev->EndScene();
                g_inFallback = false;
            }
            if (old) { dev->SetRenderTarget(0, old); old->Release(); }
            bb->Release();
        }
    }
    g_drawn = false;  // new frame
    double now = w32::Now();
    if (now - g_lastLog > 10.0 && imshared::HudNeedsDraw()) {
        g_lastLog = now;
        w32::Log("D3DHud: EndScene calls=%ld (on the back buffer=%ld) Present calls=%ld | frames drawn in EndScene=%ld in Present=%ld%s",
                 g_nEnd, g_nEndOnTarget, g_nPresent, g_nDrawEnd, g_nDrawPresent, g_failed ? " | DISABLED" : "");
    }
    return g_present(dev, a, b, c, d);
}
HRESULT STDMETHODCALLTYPE HookReset(IDirect3DDevice9* dev, D3DPRESENT_PARAMETERS* pp) {
    khaospage::Lock();
    if (g_backend && g_ctx) { ImGui::SetCurrentContext(g_ctx); ImGui_ImplDX9_InvalidateDeviceObjects(); }
    khaospage::Unlock();
    return g_reset(dev, pp);  // device objects are recreated by the next NewFrame
}

LRESULT CALLBACK DummyProc(HWND h, UINT m, WPARAM w, LPARAM l) { return DefWindowProcA(h, m, w, l); }

DWORD WINAPI Worker(void*) {
    for (int i = 0; i < 600 && !GetModuleHandleA("d3d9.dll"); ++i) Sleep(100);
    HMODULE d3d = GetModuleHandleA("d3d9.dll");
    if (!d3d) { w32::Log("D3DHud: d3d9.dll never loaded"); return 0; }
    Sleep(1500);
    using CreateFn = IDirect3D9*(WINAPI*)(UINT);
    auto create = (CreateFn)GetProcAddress(d3d, "Direct3DCreate9");
    if (!create) { w32::Log("D3DHud: Direct3DCreate9 not found"); return 0; }
    WNDCLASSEXA wc = {}; wc.cbSize = sizeof(wc); wc.lpfnWndProc = DummyProc; wc.hInstance = GetModuleHandleA(nullptr); wc.lpszClassName = "InputManagerLEDummy";
    RegisterClassExA(&wc);
    HWND win = CreateWindowExA(0, wc.lpszClassName, "", WS_OVERLAPPEDWINDOW, 0, 0, 64, 64, nullptr, nullptr, wc.hInstance, nullptr);
    IDirect3D9* d9 = create(D3D_SDK_VERSION);
    IDirect3DDevice9* dev = nullptr;
    if (d9 && win) {
        D3DPRESENT_PARAMETERS pp = {};
        pp.Windowed = TRUE; pp.SwapEffect = D3DSWAPEFFECT_DISCARD; pp.BackBufferFormat = D3DFMT_UNKNOWN; pp.hDeviceWindow = win;
        HRESULT hr = d9->CreateDevice(D3DADAPTER_DEFAULT, D3DDEVTYPE_NULLREF, win, D3DCREATE_SOFTWARE_VERTEXPROCESSING | D3DCREATE_DISABLE_DRIVER_MANAGEMENT, &pp, &dev);
        if (FAILED(hr)) w32::Log("D3DHud: could not create the probe device (0x%08lX)", (unsigned long)hr);
    }
    if (dev) {
        void** vt = *(void***)dev;
        g_reset = (ResetFn)vt[16]; g_present = (PresentFn)vt[17]; g_endScene = (EndSceneFn)vt[42];
        void *hr = (void*)HookReset, *hp = (void*)HookPresent, *he = (void*)HookEndScene;
        bool ok = w32::Patch(&vt[16], &hr, sizeof(void*)) && w32::Patch(&vt[17], &hp, sizeof(void*)) && w32::Patch(&vt[42], &he, sizeof(void*));
        w32::Log(ok ? "D3DHud: Direct3D 9 hooks installed (EndScene / Present / Reset)" : "D3DHud: could not patch the device vtable");
        dev->Release();
    }
    if (d9) d9->Release();
    if (win) DestroyWindow(win);
    UnregisterClassA(wc.lpszClassName, wc.hInstance);
    return 0;
}
}  // namespace

void Start() { if (HANDLE t = CreateThread(nullptr, 0, Worker, nullptr, 0, nullptr)) CloseHandle(t); }

}  // namespace d3dhud
