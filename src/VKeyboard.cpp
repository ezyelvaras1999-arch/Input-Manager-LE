#include "VKeyboard.h"
#include "CursorFix.h"
#include "ImShared.h"
#include "InputGate.h"
#include "Inject.h"
#include "VkView.h"
#include "Win32Hooks.h"
#include "imgui.h"
#include <cfloat>
#include <cmath>
#include <deque>

namespace vk {
namespace {
volatile LONG g_open = 0;
CRITICAL_SECTION g_cs;
bool g_csReady = false;
vkcore::Layout g_layout = vkcore::DefaultLayout();
vkcore::State g_state;
struct Cmd { bool down; uint32_t mask; };
std::deque<Cmd> g_cmds;
struct Hold { uint32_t mask; double next; };
std::vector<Hold> g_holds;
volatile LONG g_lx = 0, g_ly = 0;
int g_flashRow = -1, g_flashCol = -1;
double g_flashAt = -100, g_stickNext = 0;
bool g_stickWas = false, g_setTyping = false;

void EnsureCs() { if (!g_csReady) { InitializeCriticalSection(&g_cs); g_csReady = true; } }

bool IsCharKey(int d) { return (d >= 2 && d <= 13) || vkcore::IsLetter(d) || d == 26 || d == 27 || d == 39 || d == 40 || d == 41 || d == 43 || d == 51 || d == 52 || d == 53 || d == 57; }

HKL Layout() {
    HWND w = (HWND)cursorfix::GameWindow();
    return GetKeyboardLayout(w ? GetWindowThreadProcessId(w, nullptr) : 0);
}

// The character a key types with the player's own keyboard layout. Empty when it types nothing.
std::wstring CharFor(int dik, bool shift) {
    const UINT scan = (UINT)dik & 0x7F;
    const HKL l = Layout();
    const UINT vkc = MapVirtualKeyExW(scan, MAPVK_VSC_TO_VK_EX, l);
    if (!vkc) return L"";
    BYTE ks[256] = {};
    if (shift) { ks[VK_SHIFT] = 0x80; ks[VK_LSHIFT] = 0x80; }
    wchar_t buf[8] = {};
    const int n = ToUnicodeEx(vkc, scan, ks, buf, 8, 0x4, l);
    if (n <= 0) return L"";
    return std::wstring(buf, (size_t)n);
}

std::string Utf8(const std::wstring& w) {
    if (w.empty()) return "";
    char out[32] = {};
    const int n = WideCharToMultiByte(CP_UTF8, 0, w.c_str(), (int)w.size(), out, sizeof(out) - 1, nullptr, nullptr);
    return std::string(out, n > 0 ? (size_t)n : 0);
}

std::string Label(const vkcore::KeyDef& k, bool shifted) {
    if (k.kind != vkcore::kNormal || !IsCharKey(k.dik) || k.dik == 57) return k.label;
    const bool up = shifted || (g_state.caps && vkcore::IsLetter(k.dik));
    std::string s = Utf8(CharFor(k.dik, up));
    return s.empty() ? std::string(k.label) : s;
}

void SendDik(int dik, int mods) {
    const int textMode = imshared::GetConfig().vkTextMode;  // 0 keys only, 1 keys + characters, 2 characters (printable keys) only
    const bool printable = IsCharKey(dik);
    if (printable && textMode >= 1) {
        HWND w = (HWND)cursorfix::GameWindow();
        const std::wstring ch = CharFor(dik, (mods & vkcore::kModShift) != 0);
        if (w && !ch.empty() && ch[0] >= 0x20) PostMessageW(w, WM_CHAR, (WPARAM)ch[0], 0);
    }
    if (!(printable && textMode == 2)) inject::Pulse((uint32_t)dik, (mods & vkcore::kModShift) ? 1 : 0, 60);
}

void Perform(const vkcore::Out& o) {
    if (!o.valid) return;
    if (o.close) { Close(); return; }
    SendDik(o.dik, o.mods);
}

void Flash(int r, int c) { g_flashRow = r; g_flashCol = c; g_flashAt = ImGui::GetTime(); }

void PressSelected() {
    if (g_state.row < 0 || g_state.row >= (int)g_layout.size()) return;
    const auto& keys = g_layout[(size_t)g_state.row].keys;
    if (g_state.col < 0 || g_state.col >= (int)keys.size()) return;
    Flash(g_state.row, g_state.col);
    Perform(g_state.Press(keys[(size_t)g_state.col]));
}

// Pad shortcuts: B backspace, X space, Y shift, LB / RB cursor left / right, Start enter, Back close, LT caps, RT delete.
bool Repeats(uint32_t m) { return m == 0x2000 || m == 0x100 || m == 0x200 || m == 10 || m == 0x1 || m == 0x2 || m == 0x4 || m == 0x8; }

void PadDown(uint32_t m) {
    switch (m) {
        case 0x1: g_state.Move(g_layout, -1, 0); break;
        case 0x2: g_state.Move(g_layout, +1, 0); break;
        case 0x4: g_state.Move(g_layout, 0, -1); break;
        case 0x8: g_state.Move(g_layout, 0, +1); break;
        case 0x1000: PressSelected(); break;
        case 0x2000: SendDik(14, 0); break;       // B: Backspace
        case 0x4000: SendDik(57, 0); break;       // X: Space
        case 0x8000: g_state.ToggleShift(); break;  // Y: Shift (one key)
        case 0x100: SendDik(203, 0); break;       // LB: left
        case 0x200: SendDik(205, 0); break;       // RB: right
        case 0x10: SendDik(28, 0); break;         // Start: Enter
        case 0x20: Close(); break;                // Back: close
        case 9: g_state.ToggleCaps(); break;      // LT: Caps
        case 10: SendDik(211, 0); break;          // RT: Delete
        default: return;
    }
    if (Repeats(m)) { g_holds.push_back({m, ImGui::GetTime() + 0.4}); }
}

void ProcessInput() {
    std::deque<Cmd> q;
    EnsureCs();
    EnterCriticalSection(&g_cs); q.swap(g_cmds); LeaveCriticalSection(&g_cs);
    for (const Cmd& c : q) {
        if (c.down) PadDown(c.mask);
        else for (size_t i = 0; i < g_holds.size();) { if (g_holds[i].mask == c.mask) g_holds.erase(g_holds.begin() + (long)i); else ++i; }
    }
    const double now = ImGui::GetTime();
    for (auto& h : g_holds)                       // held buttons repeat
        if (now >= h.next) {
            const uint32_t m = h.mask;
            const bool nav = m == 0x1 || m == 0x2 || m == 0x4 || m == 0x8;
            h.next = now + (nav ? 0.12 : 0.06);
            if (nav) PadDown(m == 0x1 ? 0x1 : m == 0x2 ? 0x2 : m == 0x4 ? 0x4 : 0x8);
            else if (m == 0x2000) SendDik(14, 0); else if (m == 0x100) SendDik(203, 0); else if (m == 0x200) SendDik(205, 0); else if (m == 10) SendDik(211, 0);
        }
    // left stick moves the selection (with repeat)
    const float lx = (float)g_lx / 32767.0f, ly = (float)g_ly / 32767.0f;
    const bool active = std::fabs(lx) > 0.55f || std::fabs(ly) > 0.55f;
    if (active && now >= g_stickNext) {
        if (std::fabs(lx) > std::fabs(ly)) g_state.Move(g_layout, 0, lx > 0 ? +1 : -1);
        else g_state.Move(g_layout, ly > 0 ? -1 : +1, 0);
        g_stickNext = now + (g_stickWas ? 0.16 : 0.38);
    }
    if (!active) g_stickNext = 0;
    g_stickWas = active;
}
}  // namespace

bool IsOpen() { return g_open != 0; }

void Open() {
    EnsureCs();
    if (InterlockedExchange(&g_open, 1)) return;
    g_state.row = 2; g_state.col = 5; g_state.shiftOnce = false; g_state.caps = false;
    g_holds.clear();
    cursorfix::SetExtraCapture(true);
    inputgate::SetVirtualKeyboard(true);
    if (!imshared::TypingActive()) { imshared::SetTyping(true); g_setTyping = true; }  // other mods' hotkeys must not see what is typed
    w32::Log("virtual keyboard: open");
}

void Close() {
    if (!InterlockedExchange(&g_open, 0)) return;
    cursorfix::SetExtraCapture(false);
    inputgate::SetVirtualKeyboard(false);
    if (g_setTyping) { imshared::SetTyping(false); g_setTyping = false; }
    w32::Log("virtual keyboard: closed");
}

void Toggle() { if (IsOpen()) Close(); else Open(); }

void PadButton(uint32_t mask, bool down) {
    if (!IsOpen()) return;
    EnsureCs();
    EnterCriticalSection(&g_cs);
    if (g_cmds.size() < 64) g_cmds.push_back({down, mask});
    LeaveCriticalSection(&g_cs);
}
void PadSticks(int lx, int ly) { g_lx = lx; g_ly = ly; }

void FeedMouse(ImGuiIO& io, float w, float h) {
    if (!IsOpen()) { io.AddMousePosEvent(-FLT_MAX, -FLT_MAX); io.AddMouseButtonEvent(0, false); return; }
    HWND hw = (HWND)cursorfix::GameWindow();
    POINT pt = {};
    GetCursorPos(&pt);  // this DLL's own import: the game's frozen GetCursorPos hook does not apply here
    RECT rc = {0, 0, 0, 0};
    if (hw) { ScreenToClient(hw, &pt); GetClientRect(hw, &rc); }
    const float sx = rc.right > 0 ? w / (float)rc.right : 1.0f, sy = rc.bottom > 0 ? h / (float)rc.bottom : 1.0f;
    io.AddMousePosEvent((float)pt.x * sx, (float)pt.y * sy);
    io.AddMouseButtonEvent(0, (GetAsyncKeyState(VK_LBUTTON) & 0x8000) != 0);
}

void Draw(float w, float h) {
    if (!IsOpen()) return;
    ProcessInput();
    const imshared::Config cfg = imshared::GetConfig();
    vkview::Params p;
    p.displayW = w; p.displayH = h; p.scale = cfg.vkScale; p.opacity = cfg.hudOpacity < 0.4f ? 0.85f : cfg.hudOpacity;
    p.shiftOnce = g_state.shiftOnce; p.caps = g_state.caps; p.selRow = g_state.row; p.selCol = g_state.col;
    const double age = ImGui::GetTime() - g_flashAt;
    p.flashRow = g_flashRow; p.flashCol = g_flashCol; p.flash = age < 0.15 ? 1.0f : 0.0f;
    p.help = "Pad: D-pad/stick move  A type  B backspace  X space  Y shift  LB RB < >  LT caps  RT del  Start enter  Back close";
    vkview::Callbacks cb;
    cb.label = Label;
    cb.press = [](int r, int c, bool) {
        if (r < 0 || r >= (int)g_layout.size() || c < 0 || c >= (int)g_layout[(size_t)r].keys.size()) return;
        g_state.row = r; g_state.col = c;
        Flash(r, c);
        Perform(g_state.Press(g_layout[(size_t)r].keys[(size_t)c]));
    };
    vkview::Draw(p, g_layout, cb);
}
}  // namespace vk
