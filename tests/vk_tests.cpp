#include "../core/VkCore.h"
#include <cstdio>
using namespace vkcore;
static int failures = 0;
#define CHECK(c) do { if (!(c)) { std::printf("FAIL line %d: %s\n", __LINE__, #c); ++failures; } } while (0)
static const KeyDef* Find(const Layout& l, int dik) { for (auto& r : l) for (auto& k : r.keys) if (k.dik == dik) return &k; return nullptr; }
int main() {
    Layout l = DefaultLayout();
    CHECK(l.size() == 5);
    // layout: rows do not overlap and are laid out left to right
    float w = 0, h = 0;
    auto p = Place(l, 40, 36, 4, &w, &h);
    for (size_t i = 0; i < p.size(); ++i)
        for (size_t j = i + 1; j < p.size(); ++j)
            if (p[i].row == p[j].row) CHECK(p[i].r.x + p[i].r.w <= p[j].r.x + 0.01f || p[j].r.x + p[j].r.w <= p[i].r.x + 0.01f);
    CHECK(w > 400 && h > 150);
    // navigation: left / right wrap inside a row
    State s; s.row = 1; s.col = 0;
    s.Move(l, 0, -1);
    CHECK(s.col == (int)l[1].keys.size() - 1);
    s.Move(l, 0, +1);
    CHECK(s.col == 0);
    // up / down land on the key above / below, not on a far one
    s.row = 1; s.col = 3;                 // 'e'
    int dik = l[1].keys[3].dik; CHECK(dik == 18);
    s.Move(l, +1, 0);
    CHECK(s.row == 2);
    const int below = l[2].keys[s.col].dik;
    CHECK(below == 32 || below == 33 || below == 31);   // d, f or s: under the 'e'
    s.Move(l, -1, 0);
    CHECK(s.row == 1 && l[1].keys[s.col].dik == 18);
    s.row = 0; s.Move(l, -1, 0);            // wraps from the top to the bottom row
    CHECK(s.row == 4);
    // typing: plain, one-shot Shift, Caps on letters only
    State t;
    Out o = t.Press(*Find(l, 30));            // a
    CHECK(o.valid && o.dik == 30 && o.mods == 0);
    t.Press(*Find(l, 42));                    // Shift
    CHECK(t.shiftOnce);
    o = t.Press(*Find(l, 30));
    CHECK(o.dik == 30 && (o.mods & kModShift));
    CHECK(!t.shiftOnce);                      // one-shot
    t.Press(*Find(l, 58));                    // Caps
    CHECK(t.caps);
    o = t.Press(*Find(l, 30)); CHECK(o.mods & kModShift);   // letter: shifted
    o = t.Press(*Find(l, 2));  CHECK(o.mods == 0);          // digit: not shifted by Caps
    o = t.Press(*Find(l, 57)); CHECK(o.dik == 57 && o.mods == 0);   // space
    t.Press(*Find(l, 58)); CHECK(!t.caps);
    // Close key
    const KeyDef* c = nullptr; for (auto& r : l) for (auto& k : r.keys) if (k.kind == kClose) c = &k;
    CHECK(c && t.Press(*c).close);
    CHECK(IsLetter(16) && IsLetter(50) && !IsLetter(2) && !IsLetter(57));
    std::printf(failures ? "%d FAILED\n" : "vk tests passed\n", failures);
    return failures ? 1 : 0;
}
