#include "HudView.h"
#include "imgui.h"
#include <algorithm>
#include <cfloat>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>

namespace hudview {
namespace {

const char* kDik[256] = {};
bool g_init = false;
void InitNames() {
    if (g_init) return;
    g_init = true;
    const char* top = "1234567890";
    for (int i = 0; i < 10; ++i) { static char b[10][2]; b[i][0] = top[i]; b[i][1] = 0; kDik[2 + i] = b[i]; }
    kDik[1] = "ESC"; kDik[12] = "-"; kDik[13] = "="; kDik[14] = "BKSP"; kDik[15] = "TAB";
    const char* r1 = "QWERTYUIOP"; for (int i = 0; i < 10; ++i) { static char b[10][2]; b[i][0] = r1[i]; b[i][1] = 0; kDik[16 + i] = b[i]; }
    kDik[26] = "["; kDik[27] = "]"; kDik[28] = "ENTER"; kDik[29] = "CTRL";
    const char* r2 = "ASDFGHJKL"; for (int i = 0; i < 9; ++i) { static char b[9][2]; b[i][0] = r2[i]; b[i][1] = 0; kDik[30 + i] = b[i]; }
    kDik[39] = ";"; kDik[40] = "'"; kDik[41] = "`"; kDik[42] = "SHIFT"; kDik[43] = "\\";
    const char* r3 = "ZXCVBNM"; for (int i = 0; i < 7; ++i) { static char b[7][2]; b[i][0] = r3[i]; b[i][1] = 0; kDik[44 + i] = b[i]; }
    kDik[51] = ","; kDik[52] = "."; kDik[53] = "/"; kDik[54] = "SHIFT"; kDik[55] = "NUM*"; kDik[56] = "ALT"; kDik[57] = "SPACE"; kDik[58] = "CAPS";
    static const char* fk[] = {"F1", "F2", "F3", "F4", "F5", "F6", "F7", "F8", "F9", "F10"};
    for (int i = 0; i < 10; ++i) kDik[59 + i] = fk[i];
    kDik[69] = "NUM"; kDik[70] = "SCRL"; kDik[87] = "F11"; kDik[88] = "F12";
    kDik[156] = "ENTER"; kDik[157] = "CTRL"; kDik[184] = "ALT"; kDik[199] = "HOME"; kDik[200] = "UP"; kDik[201] = "PGUP";
    kDik[203] = "LEFT"; kDik[205] = "RIGHT"; kDik[207] = "END"; kDik[208] = "DOWN"; kDik[209] = "PGDN"; kDik[210] = "INS"; kDik[211] = "DEL";
    kDik[219] = "WIN"; kDik[220] = "WIN";
}

bool Down(const std::vector<uint32_t>& held, uint32_t code) { return std::find(held.begin(), held.end(), code) != held.end(); }
bool Recent(const std::vector<imshared::HudSnapshot::Press>& p, uint32_t code, float within) {
    for (auto& x : p) if (x.code == code && x.age <= within) return true;
    return false;
}

ImVec2 Norm(ImVec2 v) { float l = std::sqrt(v.x * v.x + v.y * v.y); return l > 1e-5f ? ImVec2(v.x / l, v.y / l) : ImVec2(0, 0); }

// Parallelogram leaning to the right, with rounded corners.
void Shape(ImDrawList* dl, ImVec2 p, float w, float h, float skew, float r, ImU32 fill, ImU32 line, float th) {
    ImVec2 c[4] = {ImVec2(p.x + skew, p.y), ImVec2(p.x + skew + w, p.y), ImVec2(p.x + w, p.y + h), ImVec2(p.x, p.y + h)};
    std::vector<ImVec2> pts;
    for (int i = 0; i < 4; ++i) {
        ImVec2 prev = c[(i + 3) % 4], cur = c[i], next = c[(i + 1) % 4];
        ImVec2 dp = Norm(ImVec2(prev.x - cur.x, prev.y - cur.y)), dn = Norm(ImVec2(next.x - cur.x, next.y - cur.y));
        ImVec2 a(cur.x + dp.x * r, cur.y + dp.y * r), b(cur.x + dn.x * r, cur.y + dn.y * r);
        for (int s = 0; s <= 6; ++s) {  // quadratic curve a -> cur -> b
            float t = s / 6.0f, u = 1.0f - t;
            pts.push_back(ImVec2(u * u * a.x + 2 * u * t * cur.x + t * t * b.x, u * u * a.y + 2 * u * t * cur.y + t * t * b.y));
        }
    }
    if (fill >> 24) dl->AddConvexPolyFilled(pts.data(), (int)pts.size(), fill);
    dl->AddPolyline(pts.data(), (int)pts.size(), line, ImDrawFlags_Closed, th);
}

void Label(ImDrawList* dl, ImVec2 centre, const std::string& text, float size, ImU32 col, float maxW) {
    ImFont* font = ImGui::GetFont();
    ImVec2 ts = font->CalcTextSizeA(size, FLT_MAX, 0.0f, text.c_str());
    if (ts.x > maxW && ts.x > 0) { size *= maxW / ts.x; ts = font->CalcTextSizeA(size, FLT_MAX, 0.0f, text.c_str()); }
    const ImVec2 p(centre.x - ts.x * 0.5f, centre.y - ts.y * 0.5f);
    const float bold = std::max(0.6f, size * 0.035f);  // the built-in font is thin: draw it twice, a hair apart
    dl->AddText(font, size, ImVec2(p.x + bold, p.y), col, text.c_str());
    dl->AddText(font, size, p, col, text.c_str());
}

ImU32 Col(float r, float g, float b, float a) { return IM_COL32((int)(r * 255), (int)(g * 255), (int)(b * 255), (int)(std::min(1.0f, std::max(0.0f, a)) * 255)); }
}  // namespace

std::string ShortLabel(uint32_t code) {
    InitNames();
    if (code < 256) return kDik[code] ? kDik[code] : ("K" + std::to_string(code));
    if (code < 266) {
        static const char* m[] = {"LMB", "RMB", "MMB", "M4", "M5", "M6", "M7", "M8", "WHL+", "WHL-"};
        return m[code - 256];
    }
    switch (code - 266) {
        case 0x0001: return "UP"; case 0x0002: return "DOWN"; case 0x0004: return "LEFT"; case 0x0008: return "RIGHT";
        case 0x0010: return "START"; case 0x0020: return "BACK"; case 0x0040: return "LS"; case 0x0080: return "RS";
        case 0x0100: return "LB"; case 0x0200: return "RB"; case 0x1000: return "A"; case 0x2000: return "B";
        case 0x4000: return "X"; case 0x8000: return "Y"; case 9: return "LT"; case 10: return "RT";
    }
    return "PAD";
}

bool ParseRow(const char* spec, Row& out) {
    out = Row{};
    if (!spec || !*spec) return false;
    std::string s = spec;
    size_t semi = s.find(';');
    if (semi == std::string::npos) return false;
    out.offset = (float)std::atof(s.substr(0, semi).c_str());
    size_t i = semi + 1;
    while (i <= s.size()) {
        size_t j = s.find(',', i);
        if (j == std::string::npos) j = s.size();
        std::string item = s.substr(i, j - i);
        i = j + 1;
        size_t a = item.find_first_not_of(" \t");
        if (a == std::string::npos) { if (j >= s.size()) break; continue; }
        item = item.substr(a);
        Key k;
        size_t c1 = item.find(':');
        std::string codeStr = item.substr(0, c1);
        k.code = (uint32_t)std::strtoul(codeStr.c_str(), nullptr, 10);
        if (c1 != std::string::npos) {
            size_t c2 = item.find(':', c1 + 1);
            k.label = item.substr(c1 + 1, c2 == std::string::npos ? std::string::npos : c2 - c1 - 1);
            if (c2 != std::string::npos) k.width = (float)std::atof(item.substr(c2 + 1).c_str());
        }
        if (k.width < 0.4f) k.width = 0.4f;
        if (k.width > 8.0f) k.width = 8.0f;
        if (k.code == 0 && codeStr != "0") { if (j >= s.size()) break; continue; }
        if (k.label.empty()) k.label = ShortLabel(k.code);
        if (out.keys.size() < 16) out.keys.push_back(k);
        if (j >= s.size()) break;
    }
    return !out.keys.empty();
}

std::vector<Row> ParseRows(const imshared::Config& cfg) {
    std::vector<Row> rows;
    for (int i = 0; i < imshared::Config::kHudRows; ++i) {
        Row r;
        if (ParseRow(cfg.hudRows[i], r)) rows.push_back(r);
        else if (!rows.empty() || cfg.hudRows[i][0]) rows.push_back(Row{});  // keep empty rows between used ones
    }
    while (!rows.empty() && rows.back().keys.empty()) rows.pop_back();
    return rows;
}

static void DrawMonitor(const imshared::Config& cfg, const imshared::HudSnapshot& snap, float W, float H) {
    if (!cfg.hudKeyMonitor) return;
    if (cfg.hudHideInMenus && snap.menuOpen) return;  // a game menu is open
    std::vector<Row> rows = ParseRows(cfg);
    if (rows.empty() && !cfg.hudShowMouse) return;
    if (!cfg.hudAlways && snap.held.empty() && snap.presses.empty()) return;

    const float u = 46.0f * cfg.hudScale, keyH = u * 0.94f, gap = u * 0.08f, skew = keyH * 0.24f, rad = u * 0.15f;
    const float th = std::max(1.5f, u * 0.055f);
    const float op = cfg.hudOpacity;
    const ImU32 lineIdle = Col(1, 1, 1, 0.30f + 0.70f * op), fillIdle = Col(1, 1, 1, 0.16f * op);
    const ImU32 lineDown = Col(1, 1, 1, 1.0f), fillDown = Col(1, 1, 1, 0.45f + 0.5f * op);
    const ImU32 textIdle = Col(1, 1, 1, 0.35f + 0.65f * op), textDown = Col(0.05f, 0.05f, 0.08f, 0.95f);

    // size
    float kbW = 0;
    for (auto& r : rows) {
        float x = r.offset * u;
        for (auto& k : r.keys) x += k.width * u + gap;
        kbW = std::max(kbW, x);
    }
    const float mw = u * 1.75f, btnH = u * 1.0f, bodyH = u * 1.55f, sideW = u * 0.26f;
    const float mouseTopRow = rows.size() >= 2 ? 1.0f : 0.0f;
    const float mouseX = (rows.empty() ? 0.0f : kbW + skew + u * 0.12f) + sideW;
    const float mouseH = btnH + gap + bodyH;
    const float totalW = mouseX + (cfg.hudShowMouse ? mw + skew * 1.6f : 0.0f) + (rows.empty() ? 0.0f : 0.0f);
    float totalH = rows.empty() ? 0.0f : rows.size() * (keyH + gap);
    if (cfg.hudShowMouse) totalH = std::max(totalH, mouseTopRow * (keyH + gap) + mouseH);
    const float winW = (cfg.hudShowMouse ? totalW : kbW + skew) + 2.0f;
    const float winH = totalH + 2.0f;

    const float margin = 16.0f * cfg.hudScale;
    const bool right = cfg.hudCorner == 1 || cfg.hudCorner == 3, bottom = cfg.hudCorner >= 2;
    ImGui::SetNextWindowPos(ImVec2(right ? W - margin : margin, bottom ? H - margin : margin), ImGuiCond_Always,
                            ImVec2(right ? 1.0f : 0.0f, bottom ? 1.0f : 0.0f));
    ImGui::SetNextWindowSize(ImVec2(winW, winH));
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(0, 0));
    ImGui::PushStyleVar(ImGuiStyleVar_WindowBorderSize, 0.0f);
    const ImGuiWindowFlags flags = ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_NoInputs | ImGuiWindowFlags_NoNav |
                                   ImGuiWindowFlags_NoFocusOnAppearing | ImGuiWindowFlags_NoSavedSettings |
                                   ImGuiWindowFlags_NoMove | ImGuiWindowFlags_NoBackground | ImGuiWindowFlags_NoScrollbar;
    if (ImGui::Begin("##im_hud", nullptr, flags)) {
        ImDrawList* dl = ImGui::GetWindowDrawList();
        const ImVec2 o = ImGui::GetWindowPos();
        const float inset = 1.0f;

        for (size_t ri = 0; ri < rows.size(); ++ri) {
            float x = rows[ri].offset * u;
            const float y = (float)ri * (keyH + gap);
            for (auto& k : rows[ri].keys) {
                const float w = k.width * u;
                const bool down = Down(snap.held, k.code);
                ImVec2 p(o.x + inset + x, o.y + inset + y);
                Shape(dl, p, w, keyH, skew, rad, down ? fillDown : fillIdle, down ? lineDown : lineIdle, th);
                Label(dl, ImVec2(p.x + skew * 0.5f + w * 0.5f, p.y + keyH * 0.5f), k.label, keyH * 0.46f, down ? textDown : textIdle, w * 0.80f);
                x += w + gap;
            }
        }

        if (cfg.hudShowMouse) {
            const float mx = o.x + inset + mouseX, my = o.y + inset + mouseTopRow * (keyH + gap);
            const bool l = Down(snap.held, 256), r = Down(snap.held, 257), m = Down(snap.held, 258);
            const bool m4 = Down(snap.held, 259), m5 = Down(snap.held, 260);
            const bool up = Recent(snap.presses, 264, 0.25f), dn = Recent(snap.presses, 265, 0.25f);
            const float wheelW = mw * 0.17f, btnW = (mw - wheelW - 2 * gap) * 0.5f, s1 = skew * 0.85f;
            // body first (it sits below the buttons)
            Shape(dl, ImVec2(mx, my + btnH + gap), mw, bodyH, skew * 0.75f, rad * 1.6f, fillIdle, lineIdle, th);
            Shape(dl, ImVec2(mx, my), btnW, btnH, s1, rad * 1.3f, l ? fillDown : fillIdle, l ? lineDown : lineIdle, th);
            Shape(dl, ImVec2(mx + btnW + gap + wheelW + gap, my), btnW, btnH, s1, rad * 1.3f, r ? fillDown : fillIdle, r ? lineDown : lineIdle, th);
            const bool wheelOn = m || up || dn;
            Shape(dl, ImVec2(mx + btnW + gap + skew * 0.05f, my + btnH * 0.13f), wheelW, btnH * 0.70f, s1 * 0.3f, wheelW * 0.45f,
                  wheelOn ? fillDown : fillIdle, wheelOn ? lineDown : lineIdle, th);
            const float cx = mx + btnW + gap + wheelW * 0.5f + s1 * 0.25f;
            if (up) { float ty = my + btnH * 0.06f; dl->AddTriangleFilled(ImVec2(cx, ty), ImVec2(cx - wheelW * 0.45f, ty + wheelW * 0.6f), ImVec2(cx + wheelW * 0.45f, ty + wheelW * 0.6f), lineDown); }
            if (dn) { float ty = my + btnH * 0.9f; dl->AddTriangleFilled(ImVec2(cx, ty), ImVec2(cx - wheelW * 0.45f, ty - wheelW * 0.6f), ImVec2(cx + wheelW * 0.45f, ty - wheelW * 0.6f), lineDown); }
            // side buttons on the left edge of the body
            const float sy = my + btnH + gap + bodyH * 0.12f, sh = bodyH * 0.24f;
            Shape(dl, ImVec2(mx - sideW - gap, sy), sideW, sh, skew * 0.3f, sideW * 0.4f, m4 ? fillDown : fillIdle, m4 ? lineDown : lineIdle, th);
            Shape(dl, ImVec2(mx - sideW - gap + skew * 0.05f, sy + sh + gap), sideW, sh, skew * 0.3f, sideW * 0.4f, m5 ? fillDown : fillIdle, m5 ? lineDown : lineIdle, th);
        }
    }
    ImGui::End();
    ImGui::PopStyleVar(2);
}

// Messages and the typing-mode indicator: shown even when the key monitor is off.
static void DrawOverlay(const imshared::Config& cfg, const imshared::HudSnapshot& snap, float W) {
    if (snap.toasts.empty() && !snap.typing) return;
    const float k = cfg.hudScale;
    ImGui::SetNextWindowPos(ImVec2(W * 0.5f, 22.0f * k), ImGuiCond_Always, ImVec2(0.5f, 0.0f));
    ImGui::SetNextWindowBgAlpha(0.0f);
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(0, 0));
    ImGui::PushStyleVar(ImGuiStyleVar_WindowBorderSize, 0.0f);
    const ImGuiWindowFlags flags = ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_NoInputs | ImGuiWindowFlags_NoNav |
                                   ImGuiWindowFlags_NoFocusOnAppearing | ImGuiWindowFlags_NoSavedSettings |
                                   ImGuiWindowFlags_NoMove | ImGuiWindowFlags_NoBackground | ImGuiWindowFlags_AlwaysAutoResize;
    ImGui::PushFont(nullptr, ImGui::GetStyle().FontSizeBase * k * 1.35f);
    if (ImGui::Begin("##im_overlay", nullptr, flags)) {
        ImDrawList* dl = ImGui::GetWindowDrawList();
        auto line = [&](const std::string& text, ImVec4 col, ImVec4 bg) {
            const ImVec2 ts = ImGui::CalcTextSize(text.c_str());
            const ImVec2 pad(12.0f * k, 6.0f * k);
            const ImVec2 p = ImGui::GetCursorScreenPos();
            dl->AddRectFilled(ImVec2(p.x - pad.x, p.y - pad.y), ImVec2(p.x + ts.x + pad.x, p.y + ts.y + pad.y), ImGui::ColorConvertFloat4ToU32(bg), 8.0f * k);
            ImGui::TextColored(col, "%s", text.c_str());
            ImGui::Dummy(ImVec2(0, pad.y * 2.0f));
        };
        if (snap.typing) line("TYPING MODE", ImVec4(1.0f, 0.85f, 0.35f, 1.0f), ImVec4(0.12f, 0.09f, 0.0f, 0.78f));
        for (const auto& t : snap.toasts) {
            float a = t.age < 2.0f ? 1.0f : std::max(0.0f, 1.0f - (t.age - 2.0f));
            line(t.text, ImVec4(1, 1, 1, a), ImVec4(0.05f, 0.05f, 0.07f, 0.75f * a));
        }
    }
    ImGui::End();
    ImGui::PopFont();
    ImGui::PopStyleVar(2);
}

void Draw(const imshared::Config& cfg, const imshared::HudSnapshot& snap, float W, float H) {
    DrawMonitor(cfg, snap, W, H);
    DrawOverlay(cfg, snap, W);
}

}  // namespace hudview
