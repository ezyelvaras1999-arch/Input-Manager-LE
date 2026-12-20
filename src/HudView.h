// On-screen key monitor drawing (Dear ImGui only, no Windows dependency, so it can be tested anywhere).
#pragma once
#include "ImShared.h"
#include <string>
#include <vector>

namespace hudview {

struct Key { uint32_t code = 0; std::string label; float width = 1.0f; };
struct Row { float offset = 0.0f; std::vector<Key> keys; };

std::string ShortLabel(uint32_t code);                          // "W", "TAB", "LMB", "RB" ...
bool ParseRow(const char* spec, Row& out);                      // false for an empty / invalid row
std::vector<Row> ParseRows(const imshared::Config& cfg);

// Draws the keyboard + mouse. Call between ImGui::NewFrame() and Render().
void Draw(const imshared::Config& cfg, const imshared::HudSnapshot& snap, float displayW, float displayH);

}  // namespace hudview
