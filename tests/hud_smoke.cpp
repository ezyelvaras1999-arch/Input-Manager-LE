// Headless check of the key monitor drawing: parsing, idle hiding, and that every corner draws without ImGui assertions.
#include "../src/HudView.h"
#include "imgui.h"
#include <cstdio>
static int failures = 0;
#define CHECK(c) do { if (!(c)) { std::printf("FAIL line %d: %s\n", __LINE__, #c); ++failures; } } while (0)

static int Frame(const imshared::Config& cfg, const imshared::HudSnapshot& snap) {
    ImGui::GetIO().DeltaTime = 1.0f / 60.0f;
    ImGui::NewFrame();
    hudview::Draw(cfg, snap, 1280, 720);
    ImGui::EndFrame(); ImGui::Render();
    return ImGui::GetDrawData()->TotalVtxCount;
}

int main() {
    // parsing
    hudview::Row r;
    CHECK(hudview::ParseRow("1.5;15:TAB:1.4,16:Q,17", r));
    CHECK(r.offset > 1.49f && r.offset < 1.51f);
    CHECK(r.keys.size() == 3);
    CHECK(r.keys[0].code == 15 && r.keys[0].label == "TAB" && r.keys[0].width > 1.39f);
    CHECK(r.keys[1].label == "Q");
    CHECK(r.keys[2].label == "W");                     // default label from the scan code
    CHECK(!hudview::ParseRow("", r));
    CHECK(!hudview::ParseRow("no semicolon", r));
    CHECK(hudview::ShortLabel(256) == "LMB" && hudview::ShortLabel(266 + 0x1000) == "A");
    imshared::Config def;
    CHECK(hudview::ParseRows(def).size() == 4);

    ImGuiContext* ctx = ImGui::CreateContext();
    ImGuiIO& io = ImGui::GetIO();
    io.IniFilename = nullptr;
    unsigned char* px; int w, h; io.Fonts->GetTexDataAsRGBA32(&px, &w, &h);
    io.DisplaySize = ImVec2(1280, 720);

    imshared::Config cfg;
    cfg.hudKeyMonitor = true;
    imshared::HudSnapshot idle, busy;
    busy.held = {15, 17, 256};
    busy.presses.push_back({264, 0.05f});
    for (int corner = 0; corner < 4; ++corner) { cfg.hudCorner = corner; CHECK(Frame(cfg, busy) > 200); }
    cfg.hudCorner = 2;
    CHECK(Frame(cfg, idle) > 200);                     // always visible
    cfg.hudAlways = false;
    CHECK(Frame(cfg, idle) == 0);                      // idle and hidden
    CHECK(Frame(cfg, busy) > 200);
    cfg.hudAlways = true; cfg.hudShowMouse = false;
    int noMouse = Frame(cfg, busy);
    cfg.hudShowMouse = true;
    CHECK(Frame(cfg, busy) > noMouse);
    for (int i = 0; i < imshared::Config::kHudRows; ++i) cfg.hudRows[i][0] = 0;
    CHECK(Frame(cfg, busy) > 0);                       // mouse only
    cfg.hudShowMouse = false;
    CHECK(Frame(cfg, busy) == 0);                      // nothing to draw
    // hidden while a game menu is open, only when asked to
    cfg = imshared::Config();
    cfg.hudKeyMonitor = true;
    busy.menuOpen = true;
    CHECK(Frame(cfg, busy) > 200);                      // option off: still drawn
    cfg.hudHideInMenus = true;
    CHECK(Frame(cfg, busy) == 0);                       // option on and a menu is open
    busy.menuOpen = false;
    CHECK(Frame(cfg, busy) > 200);                      // no menu: drawn
    cfg.hudHideInMenus = false;
    // messages and the typing indicator show even with the monitor switched off
    cfg = imshared::Config();                           // monitor off
    cfg.hudAlways = true;
    CHECK(Frame(cfg, busy) == 0);
    // an auto-sized ImGui window is hidden on its very first frame: look at the second one
    imshared::HudSnapshot msg;
    msg.toasts.push_back({"Typing mode ON", 0.2f});
    Frame(cfg, msg);
    int one = Frame(cfg, msg);
    CHECK(one > 20);
    imshared::HudSnapshot typing; typing.typing = true;
    Frame(cfg, typing);
    CHECK(Frame(cfg, typing) > 20);
    msg.toasts.push_back({"Another message", 2.5f});
    Frame(cfg, msg);
    CHECK(Frame(cfg, msg) > one);
    ImGui::DestroyContext(ctx);
    std::printf(failures ? "%d FAILED\n" : "hud smoke ok\n", failures);
    return failures ? 1 : 0;
}
