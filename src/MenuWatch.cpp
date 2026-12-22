// SKSE 1.7.3 headers: MenuManager singleton = *(MenuManager**)0x012E3548; menuTable (tHashSet<MenuTableItem>) at +0xA4:
//   +4 m_size (power of two), +0x18 m_entries; entry = { BSFixedString name (char*), IMenu* menuInstance (0 = closed),
//   void* constructor, Entry* next (0 = free slot) } = 16 bytes.
#include "MenuWatch.h"
#include "Win32Hooks.h"
#include <cctype>
#include <vector>

namespace menuwatch {
namespace {
constexpr uintptr_t kMenuManagerPtr = 0x012E3548;

bool Readable(const void* p, size_t n) {
    MEMORY_BASIC_INFORMATION mbi;
    if (!VirtualQuery(p, &mbi, sizeof(mbi))) return false;
    if (mbi.State != MEM_COMMIT || (mbi.Protect & (PAGE_NOACCESS | PAGE_GUARD))) return false;
    return (const uint8_t*)p + n <= (const uint8_t*)mbi.BaseAddress + mbi.RegionSize;
}

bool ReadOpen(std::vector<std::string>& out) {
    void** pp = (void**)kMenuManagerPtr;
    if (!Readable(pp, 4)) return false;
    uint8_t* mm = (uint8_t*)*pp;
    if (!mm || !Readable(mm, 0xC0)) return false;
    uint8_t* table = mm + 0xA4;
    uint32_t size = *(uint32_t*)(table + 4);
    uint8_t* entries = *(uint8_t**)(table + 0x18);
    if (!entries || size == 0 || size > 1024 || (size & (size - 1)) || !Readable(entries, (size_t)size * 16)) return false;
    for (uint32_t i = 0; i < size; ++i) {
        uint8_t* e = entries + (size_t)i * 16;
        if (!*(void**)(e + 12)) continue;      // free slot
        if (!*(void**)(e + 4)) continue;       // menu not open
        const char* name = *(const char**)e;
        if (!name || !Readable(name, 2)) continue;
        std::string s;
        for (int k = 0; k < 48 && Readable(name + k, 1) && name[k]; ++k) s += name[k];
        if (!s.empty()) out.push_back(s);
    }
    return true;
}

std::string Lower(std::string s) { for (auto& c : s) c = (char)std::tolower((unsigned char)c); return s; }
std::string Trim(const std::string& s) { size_t a = s.find_first_not_of(" \t"), b = s.find_last_not_of(" \t"); return a == std::string::npos ? "" : s.substr(a, b - a + 1); }

double g_next = 0;
bool g_blocking = false, g_warned = false;
std::string g_text, g_lastLogged;
}  // namespace

bool AnyBlockingMenuOpen(const char* ignoreCsv) {
    const double now = w32::Now();
    if (now < g_next) return g_blocking;
    g_next = now + 0.1;
    std::vector<std::string> open;
    if (!ReadOpen(open)) {
        if (!g_warned) { g_warned = true; w32::Log("MenuWatch: the game's menu table is not readable; menus are not detected"); }
        g_blocking = false; g_text.clear();
        return false;
    }
    std::vector<std::string> ignore;
    std::string csv = ignoreCsv ? ignoreCsv : "";
    for (size_t i = 0; i <= csv.size();) {
        size_t j = csv.find(',', i);
        if (j == std::string::npos) j = csv.size();
        std::string t = Trim(csv.substr(i, j - i));
        if (!t.empty()) ignore.push_back(Lower(t));
        i = j + 1;
    }
    bool blocking = false;
    std::string text;
    for (auto& n : open) {
        if (!text.empty()) text += ", ";
        text += n;
        bool ign = false;
        for (auto& g : ignore) if (Lower(n) == g) ign = true;
        if (!ign) blocking = true;
    }
    g_blocking = blocking; g_text = text;
    if (text != g_lastLogged) {  // so the log shows which menus the game really has open
        g_lastLogged = text;
        w32::Log("MenuWatch: open menus [%s] -> %s", text.c_str(), blocking ? "a menu is open" : "no menu");
    }
    return blocking;
}

std::string OpenMenusText() { return g_text; }
}  // namespace menuwatch
