#include "VkCore.h"
#include <cmath>

namespace vkcore {

Layout DefaultLayout() {
    Layout l;
    l.push_back({0.0f, {{1, 1.0f, "Esc", kNormal}, {2, 1, "1", kNormal}, {3, 1, "2", kNormal}, {4, 1, "3", kNormal}, {5, 1, "4", kNormal},
                        {6, 1, "5", kNormal}, {7, 1, "6", kNormal}, {8, 1, "7", kNormal}, {9, 1, "8", kNormal}, {10, 1, "9", kNormal},
                        {11, 1, "0", kNormal}, {12, 1, "-", kNormal}, {13, 1, "=", kNormal}, {14, 1.8f, "Backspace", kNormal}}});
    l.push_back({0.0f, {{15, 1.4f, "Tab", kNormal}, {16, 1, "q", kNormal}, {17, 1, "w", kNormal}, {18, 1, "e", kNormal}, {19, 1, "r", kNormal},
                        {20, 1, "t", kNormal}, {21, 1, "y", kNormal}, {22, 1, "u", kNormal}, {23, 1, "i", kNormal}, {24, 1, "o", kNormal},
                        {25, 1, "p", kNormal}, {26, 1, "[", kNormal}, {27, 1, "]", kNormal}, {43, 1.4f, "\\", kNormal}}});
    l.push_back({0.0f, {{58, 1.7f, "Caps", kCaps}, {30, 1, "a", kNormal}, {31, 1, "s", kNormal}, {32, 1, "d", kNormal}, {33, 1, "f", kNormal},
                        {34, 1, "g", kNormal}, {35, 1, "h", kNormal}, {36, 1, "j", kNormal}, {37, 1, "k", kNormal}, {38, 1, "l", kNormal},
                        {39, 1, ";", kNormal}, {40, 1, "'", kNormal}, {28, 2.1f, "Enter", kNormal}}});
    l.push_back({0.0f, {{42, 2.2f, "Shift", kShift}, {44, 1, "z", kNormal}, {45, 1, "x", kNormal}, {46, 1, "c", kNormal}, {47, 1, "v", kNormal},
                        {48, 1, "b", kNormal}, {49, 1, "n", kNormal}, {50, 1, "m", kNormal}, {51, 1, ",", kNormal}, {52, 1, ".", kNormal},
                        {53, 1, "/", kNormal}, {41, 1, "`", kNormal}}});
    l.push_back({0.0f, {{0, 1.8f, "Close", kClose}, {57, 6.4f, "Space", kNormal}, {203, 1, "Left", kNormal}, {200, 1, "Up", kNormal},
                        {208, 1, "Down", kNormal}, {205, 1, "Right", kNormal}, {211, 1.6f, "Del", kNormal}}});
    return l;
}

std::vector<Placed> Place(const Layout& l, float u, float keyH, float gap, float* totalW, float* totalH) {
    std::vector<Placed> out;
    float maxW = 0;
    for (size_t r = 0; r < l.size(); ++r) {
        float x = l[r].offset * u;
        for (size_t c = 0; c < l[r].keys.size(); ++c) {
            const KeyDef& k = l[r].keys[c];
            const float w = k.w * u + (k.w - 1.0f) * gap;  // wide keys swallow the gaps they cover
            out.push_back({(int)r, (int)c, {x, (float)r * (keyH + gap), w, keyH}, &k});
            x += w + gap;
        }
        if (x - gap > maxW) maxW = x - gap;
    }
    if (totalW) *totalW = maxW;
    if (totalH) *totalH = l.empty() ? 0.0f : (float)l.size() * (keyH + gap) - gap;
    return out;
}

bool IsLetter(int d) { return (d >= 16 && d <= 25) || (d >= 30 && d <= 38) || (d >= 44 && d <= 50); }
const char* BaseLabel(const KeyDef& k) { return k.label; }

void State::Move(const Layout& l, int dRow, int dCol) {
    if (l.empty()) return;
    if (row < 0) row = 0;
    if (row >= (int)l.size()) row = (int)l.size() - 1;
    if (dCol) {
        const int n = (int)l[(size_t)row].keys.size();
        col = ((col + dCol) % n + n) % n;
    }
    if (dRow) {
        // x centre of the current key, measured the same way Place() lays the rows out
        std::vector<Placed> p = Place(l, 1.0f, 1.0f, 0.0f, nullptr, nullptr);
        float cx = 0;
        for (auto& k : p) if (k.row == row && k.col == col) cx = k.r.x + k.r.w * 0.5f;
        const int nr = ((row + dRow) % (int)l.size() + (int)l.size()) % (int)l.size();
        float best = 1e9f; int bc = 0;
        for (auto& k : p) if (k.row == nr) {
            const float d = std::fabs(k.r.x + k.r.w * 0.5f - cx);
            if (d < best) { best = d; bc = k.col; }
        }
        row = nr; col = bc;
    }
}

Out State::Press(const KeyDef& k) {
    Out o;
    if (k.kind == kClose) { o.valid = true; o.close = true; return o; }
    if (k.kind == kShift) { shiftOnce = !shiftOnce; return o; }      // sets a state, sends nothing
    if (k.kind == kCaps) { caps = !caps; return o; }
    o.valid = true; o.dik = k.dik;
    if (shiftOnce || (caps && IsLetter(k.dik))) o.mods |= kModShift;
    shiftOnce = false;
    return o;
}

Out State::PressDik(int dik) {
    Out o; o.valid = true; o.dik = dik;
    return o;
}

}  // namespace vkcore
