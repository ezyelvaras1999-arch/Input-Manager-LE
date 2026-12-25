#include "VkView.h"
#include "imgui.h"
#include <algorithm>
#include <cfloat>

namespace vkview {
namespace {
ImU32 Col(float r, float g, float b, float a) { return IM_COL32((int)(r * 255), (int)(g * 255), (int)(b * 255), (int)(std::min(1.0f, std::max(0.0f, a)) * 255)); }
bool Repeatable(int dik) { return dik == 14 || dik == 57 || dik == 203 || dik == 205 || dik == 200 || dik == 208 || dik == 211; }
}  // namespace

Result Draw(const Params& p, const vkcore::Layout& layout, const Callbacks& cb) {
    Result res;
    const float u = 44.0f * p.scale, keyH = u * 0.92f, gap = u * 0.08f, pad = u * 0.35f, helpH = u * 0.75f, rad = u * 0.14f;
    float tw = 0, th = 0;
    std::vector<vkcore::Placed> placed = vkcore::Place(layout, u, keyH, gap, &tw, &th);
    const float winW = tw + 2 * pad, winH = th + 2 * pad + helpH;
    res.pad = pad; res.unit = u; res.keyH = keyH; res.gap = gap;

    ImGui::SetNextWindowPos(ImVec2(p.displayW * 0.5f, p.displayH - u * 0.7f), ImGuiCond_Always, ImVec2(0.5f, 1.0f));
    ImGui::SetNextWindowSize(ImVec2(winW, winH));
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(0, 0));
    ImGui::PushStyleVar(ImGuiStyleVar_WindowBorderSize, 0.0f);
    const ImGuiWindowFlags flags = ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_NoSavedSettings | ImGuiWindowFlags_NoMove |
                                   ImGuiWindowFlags_NoNav | ImGuiWindowFlags_NoFocusOnAppearing | ImGuiWindowFlags_NoBackground |
                                   ImGuiWindowFlags_NoScrollbar | ImGuiWindowFlags_NoScrollWithMouse | ImGuiWindowFlags_NoBringToFrontOnFocus;
    if (ImGui::Begin("##im_vk", nullptr, flags)) {
        ImDrawList* dl = ImGui::GetWindowDrawList();
        const ImVec2 o = ImGui::GetWindowPos();
        res.originX = o.x; res.originY = o.y;
        dl->AddRectFilled(o, ImVec2(o.x + winW, o.y + winH), Col(0.04f, 0.04f, 0.06f, 0.55f + 0.4f * p.opacity), u * 0.3f);
        dl->AddRect(o, ImVec2(o.x + winW, o.y + winH), Col(1, 1, 1, 0.35f), u * 0.3f, 0, std::max(1.0f, u * 0.04f));
        ImFont* font = ImGui::GetFont();
        const bool shifted = p.shiftOnce;

        for (const auto& k : placed) {
            const ImVec2 a(o.x + pad + k.r.x, o.y + pad + k.r.y);
            const ImVec2 b(a.x + k.r.w, a.y + k.r.h);
            ImGui::SetCursorScreenPos(a);
            char id[24]; std::snprintf(id, sizeof(id), "##k%d_%d", k.row, k.col);
            ImGui::InvisibleButton(id, ImVec2(k.r.w, k.r.h));
            const bool hovered = ImGui::IsItemHovered(), active = ImGui::IsItemActive();
            if (ImGui::IsItemClicked(0)) { if (cb.press) cb.press(k.row, k.col, false); }
            else if (active && Repeatable(k.def->dik) && ImGui::GetIO().MouseDownDuration[0] > 0.45f) {
                // held with the mouse: repeat (Backspace, arrows, Space...)
                static double last = 0;
                const double now = ImGui::GetTime();
                if (now - last > 0.06) { last = now; if (cb.press) cb.press(k.row, k.col, true); }
            }
            const bool sel = k.row == p.selRow && k.col == p.selCol;
            const bool flash = k.row == p.flashRow && k.col == p.flashCol && p.flash > 0.0f;
            const bool on = (k.def->kind == vkcore::kShift && p.shiftOnce) || (k.def->kind == vkcore::kCaps && p.caps);
            ImU32 fill = Col(1, 1, 1, 0.10f + 0.08f * p.opacity);
            if (hovered) fill = Col(1, 1, 1, 0.26f);
            if (on) fill = Col(1.0f, 0.85f, 0.35f, 0.55f);
            if (active || flash) fill = Col(1, 1, 1, 0.70f);
            const ImU32 line = sel ? Col(1.0f, 0.85f, 0.35f, 1.0f) : Col(1, 1, 1, 0.45f + 0.4f * p.opacity);
            dl->AddRectFilled(a, b, fill, rad);
            dl->AddRect(a, b, line, rad, 0, sel ? std::max(2.5f, u * 0.07f) : std::max(1.2f, u * 0.035f));

            std::string text = cb.label ? cb.label(*k.def, shifted) : std::string(k.def->label);
            if (text.empty()) text = k.def->label;
            float fs = keyH * 0.42f;
            ImVec2 ts = font->CalcTextSizeA(fs, FLT_MAX, 0.0f, text.c_str());
            if (ts.x > k.r.w * 0.86f) { fs *= k.r.w * 0.86f / ts.x; ts = font->CalcTextSizeA(fs, FLT_MAX, 0.0f, text.c_str()); }
            const ImU32 tc = (active || flash) ? Col(0.05f, 0.05f, 0.08f, 1) : Col(1, 1, 1, 0.9f);
            dl->AddText(font, fs, ImVec2((a.x + b.x) * 0.5f - ts.x * 0.5f, (a.y + b.y) * 0.5f - ts.y * 0.5f), tc, text.c_str());
        }
        if (p.help && *p.help) {
            const float fs = helpH * 0.42f;
            ImVec2 ts = font->CalcTextSizeA(fs, FLT_MAX, 0.0f, p.help);
            dl->AddText(font, fs, ImVec2(o.x + (winW - ts.x) * 0.5f, o.y + winH - helpH * 0.5f - ts.y * 0.5f - pad * 0.2f), Col(1, 1, 1, 0.65f), p.help);
        }
    }
    ImGui::End();
    ImGui::PopStyleVar(2);
    return res;
}

}  // namespace vkview
