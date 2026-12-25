#include "Inject.h"
#include <algorithm>
#include <vector>

namespace inject {
namespace {
CRITICAL_SECTION g_lock;
bool g_ready = false;
LONG g_ref[256];            // how many senders hold each key
bool g_reported[256];       // what the buffered (data) path has already told the game
double g_since[256];        // when the key went down (stuck-key safety)
long g_polls = 0, g_sent = 0;
struct Due { uint32_t dik; int mods; double at; long pollAtPress; };
std::vector<Due> g_due;
struct Later { uint32_t dik; int mods; int ms; double at; };
std::vector<Later> g_later;

void EnsureLock() {
    if (!g_ready) { InitializeCriticalSection(&g_lock); g_ready = true; }
}
const uint32_t kModKeys[3] = {42, 29, 56};  // Shift, Ctrl, Alt (left)

void Hold(uint32_t k, int delta) {
    if (k == 0 || k >= 256) return;
    if (delta > 0) { if (g_ref[k]++ == 0) g_since[k] = w32::Now(); }
    else if (g_ref[k] > 0) --g_ref[k];
}
void HoldCombo(uint32_t dik, int mods, int delta) {
    for (int i = 0; i < 3; ++i) if (mods & (1 << i)) Hold(kModKeys[i], delta);
    Hold(dik, delta);
}
}  // namespace

void Press(uint32_t dik, int mods) {
    EnsureLock(); EnterCriticalSection(&g_lock);
    HoldCombo(dik, mods, +1); ++g_sent;
    LeaveCriticalSection(&g_lock);
}
void Release(uint32_t dik, int mods) {
    EnsureLock(); EnterCriticalSection(&g_lock);
    HoldCombo(dik, mods, -1);
    LeaveCriticalSection(&g_lock);
}
void Pulse(uint32_t dik, int mods, int ms) {
    EnsureLock(); EnterCriticalSection(&g_lock);
    HoldCombo(dik, mods, +1); ++g_sent;
    g_due.push_back({dik, mods, w32::Now() + std::max(40, std::min(ms, 2000)) / 1000.0, g_polls});
    LeaveCriticalSection(&g_lock);
}
void PulseDelayed(uint32_t dik, int mods, int ms, int delayMs) {
    EnsureLock(); EnterCriticalSection(&g_lock);
    g_later.push_back({dik, mods, ms, w32::Now() + std::max(0, delayMs) / 1000.0});
    LeaveCriticalSection(&g_lock);
}
void ReleaseAll() {
    EnsureLock(); EnterCriticalSection(&g_lock);
    memset(g_ref, 0, sizeof(g_ref));
    g_due.clear();
    g_later.clear();
    LeaveCriticalSection(&g_lock);
}
void Tick() {
    EnsureLock(); EnterCriticalSection(&g_lock);
    const double now = w32::Now();
    for (size_t i = 0; i < g_later.size();) {  // delayed sends (macros) start now
        if (now >= g_later[i].at) {
            Later l = g_later[i]; g_later.erase(g_later.begin() + (long)i);
            HoldCombo(l.dik, l.mods, +1); ++g_sent;
            g_due.push_back({l.dik, l.mods, now + std::max(40, std::min(l.ms, 2000)) / 1000.0, g_polls});
        } else ++i;
    }
    for (size_t i = 0; i < g_due.size();) {
        // a pulse ends only after the game has polled the keyboard at least twice with the key down
        if (now >= g_due[i].at && g_polls - g_due[i].pollAtPress >= 2) { HoldCombo(g_due[i].dik, g_due[i].mods, -1); g_due.erase(g_due.begin() + (long)i); }
        else ++i;
    }
    for (int k = 0; k < 256; ++k)  // safety: nothing stays down for more than a minute
        if (g_ref[k] > 0 && now - g_since[k] > 60.0) g_ref[k] = 0;
    LeaveCriticalSection(&g_lock);
}
void ApplyState(uint8_t* keys) {
    if (!g_ready) return;
    EnterCriticalSection(&g_lock);
    ++g_polls;
    for (int k = 0; k < 256; ++k) if (g_ref[k] > 0) keys[k] |= 0x80;
    LeaveCriticalSection(&g_lock);
}
DWORD AppendData(DIDEVICEOBJECTDATA* d, DWORD n, DWORD capacity) {
    if (!g_ready) return n;
    EnterCriticalSection(&g_lock);
    ++g_polls;
    for (int k = 0; k < 256 && n < capacity; ++k) {
        const bool want = g_ref[k] > 0;
        if (want == g_reported[k]) continue;
        d[n].dwOfs = (DWORD)k;
        d[n].dwData = want ? 0x80 : 0;
        d[n].dwTimeStamp = GetTickCount();
        d[n].dwSequence = n > 0 ? d[n - 1].dwSequence + 1 : 0;
        d[n].uAppData = (UINT_PTR)-1;
        g_reported[k] = want;
        ++n;
    }
    LeaveCriticalSection(&g_lock);
    return n;
}
long SentCount() { return g_sent; }
}  // namespace inject
