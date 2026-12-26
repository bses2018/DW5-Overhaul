#include <algorithm>
#include <cfloat>
#include <cmath>
#include <set>

#include "app.h"

using namespace theme;
using settings::File;
using settings::Setting;
using settings::Type;

namespace {
const char* const kNames[] = {"Display", "Graphics", "Controls", "Game"};
int g_page = 0;
std::set<const settings::Group*> g_flipped;
bool g_all_open = false;
int g_look = -1;

std::string Summary(const File& f, const settings::Group& g) {  // what differs from the defaults
  std::string out;
  for (const int i : g.items) {
    const Setting& s = File::At(i);
    if (!f.Listed(i) || f.Value(i) == s.def) continue;
    out += (out.empty() ? "" : ", ") + std::string(s.label) + ": " + f.Shown(i, f.Value(i));
  }
  return out.empty() ? "Defaults" : out;
}

void Change(App& a, int i, float v) {
  if (!a.settings.Set(i, v)) a.Message("The setting was not saved", "Windows could not write to " + Utf8(a.settings.Path()) + ".");
}

void SettingRow(App& a, int i) {
  File& f = a.settings;
  const Setting& s = File::At(i);
  ImGui::PushID(i);
  const float width = ImGui::GetContentRegionAvail().x, half = std::floor(width * 0.6f), x = ImGui::GetCursorPosX(), y = ImGui::GetCursorPosY();
  const float top = ImGui::GetCursorScreenPos().y;
  ImGui::BeginGroup();
  ImGui::PushTextWrapPos(x + half - S(12));
  ImGui::AlignTextToFramePadding();
  ImGui::TextUnformatted(s.label);
  if (s.restart) {
    ImGui::SameLine(0, S(8));
    ImGui::PushFont(nullptr, kFont * 0.8f);
    ImGui::SetCursorPosY(y + S(8));
    ImGui::TextColored(V(kDim), "needs a restart");
    ImGui::PopFont();
  }
  ImGui::SetCursorPosY(ImGui::GetCursorPosY() - S(7));
  ImGui::PushFont(nullptr, kFont * 0.84f);
  ImGui::PushStyleColor(ImGuiCol_Text, V(0xC3BBAC));
  // The first sentence here, the whole text when the mouse is on it.
  const char* const locked = File::Locked(i);
  std::string help = locked ? locked : s.help;
  const size_t dot = help.find(". ");
  ImGui::TextUnformatted((dot == std::string::npos || g_look == i ? help : help.substr(0, dot + 1)).c_str());
  ImGui::PopStyleColor();
  ImGui::PopFont();
  ImGui::PopTextWrapPos();
  ImGui::EndGroup();
  const float below = ImGui::GetCursorPosY();
  ImGui::SetCursorPos(ImVec2(x + half, y + S(3)));
  const float reset = ImGui::GetFrameHeight() + S(6), w = width - half - reset;
  const float value = f.Value(i);
  ImGui::BeginDisabled(locked != nullptr);
  if (s.type == Type::kToggle) {
    bool on = value != 0;
    if (Toggle("##v", &on)) Change(a, i, on);
    ImGui::SameLine();
    ImGui::AlignTextToFramePadding();
    ImGui::TextUnformatted(on ? "On" : "Off");
  } else if (s.type == Type::kChoice) {
    ImGui::SetNextItemWidth(w);
    ImGui::PushStyleColor(ImGuiCol_Text, V(kInk));
    if (ImGui::BeginCombo("##v", f.Shown(i, value).c_str(), ImGuiComboFlags_HeightLarge)) {
      const auto& c = f.Choices(i);
      for (size_t k = 0; k < c.size(); ++k) {
        const bool here = static_cast<size_t>(value) == k;
        ImGui::PushID(static_cast<int>(k));
        if (ImGui::Selectable(c[k].c_str(), here)) Change(a, i, static_cast<float>(k));
        if (here) ImGui::SetItemDefaultFocus();
        ImGui::PopID();
      }
      ImGui::EndCombo();
    }
    ImGui::PopStyleColor();
  } else {
    ImGui::SetNextItemWidth(w);
    float v = value;
    if (SettingGauge("##v", &v, s.min, f.Max(i), f.Shown(i, value))) {
      if (s.step > 0) v = s.min + std::round((v - s.min) / s.step) * s.step;
      Change(a, i, v);
    }
  }
  ImGui::EndDisabled();
  if (value != s.def) {  // back to the default
    ImGui::SetCursorPos(ImVec2(x + width - ImGui::GetFrameHeight() + S(2), y + S(3)));
    const float h = ImGui::GetFrameHeight();
    const ImVec2 p = ImGui::GetCursorScreenPos(), c(p.x + h * 0.5f, p.y + h * 0.5f);
    if (ImGui::InvisibleButton("##def", ImVec2(h, h), ImGuiButtonFlags_EnableNav)) Change(a, i, s.def);
    const bool lit = ImGui::IsItemHovered() || ImGui::IsItemFocused();
    ImDrawList* dl = ImGui::GetWindowDrawList();
    const float r = h * 0.25f;
    dl->PathArcTo(c, r, -2.2f, 2.6f, 16);
    dl->PathStroke(Col(lit ? kCream : kGold), std::max(1.5f, S(1.8f)));
    const ImVec2 e(c.x + std::cos(-2.2f) * r, c.y + std::sin(-2.2f) * r);
    dl->AddTriangleFilled(ImVec2(e.x - r * 0.75f, e.y + r * 0.15f), ImVec2(e.x + r * 0.45f, e.y - r * 0.7f), ImVec2(e.x + r * 0.35f, e.y + r * 0.6f), Col(lit ? kCream : kGold));
    if (ImGui::IsItemHovered()) {
      ImGui::PushStyleColor(ImGuiCol_Text, V(kInk));
      ImGui::SetTooltip("Default: %s", f.Shown(i, s.def).c_str());
      ImGui::PopStyleColor();
    }
  }
  ImGui::SetCursorPos(ImVec2(x, std::max(below, y + ImGui::GetFrameHeight() + S(8)) - S(2)));
  const ImVec2 l = ImGui::GetCursorScreenPos();
  if (ImGui::IsWindowHovered(ImGuiHoveredFlags_ChildWindows) && ImGui::IsMouseHoveringRect(ImVec2(l.x, top), ImVec2(l.x + width, l.y)) && ImGui::GetIO().MouseDelta.y != 0) g_look = i;
  Hairline(ImGui::GetWindowDrawList(), l.x, l.x + width, l.y, 70);
  ImGui::Dummy(ImVec2(0, S(1)));
  ImGui::PopID();
}
}  // namespace

void SettingsScene(int page, bool all_open) { g_page = page, g_all_open = all_open; }

void PageSettings(App& a) {
  if (!a.there.Installed()) {
    BeginCard("##none");
    MarkedLine(Mark::kWarn, "No English game yet", "The settings belong to the installed game. Install it first.");
    if (Button("To the Install page")) a.page = Place::kInstall;
    EndCard();
    return;
  }
  const float w = std::floor((ImGui::GetContentRegionAvail().x - 3 * S(8)) / 4);
  for (int i = 0; i < 4; ++i) {
    if (i) ImGui::SameLine(0, S(8));
    if (NavPlate(kNames[i], g_page == i, Mark::kNone, w)) g_page = i, g_look = -1;
  }
  ImGui::Dummy(ImVec2(0, S(1)));
  if (a.there.running) MarkedLine(Mark::kWarn, "The game is running", "What you change here counts from the next start. In the game, use its own menu (F10).");
  bool changed = false;
  for (const settings::Group& g : File::Groups()) {
    if (static_cast<int>(g.page) != g_page) continue;
    const bool open = g_all_open || g.open != (g_flipped.count(&g) != 0);
    const char* name = std::string(g.name) == "This menu" ? "Menu in the game" : g.name;
    if (GroupBar(name, open, Summary(a.settings, g)) && !g_flipped.erase(&g)) g_flipped.insert(&g);
    for (const int i : g.items) changed |= a.settings.Value(i) != File::At(i).def;
    if (!open) continue;
    ImGui::Indent(S(12));
    for (const int i : g.items)
      if (a.settings.Listed(i)) SettingRow(a, i);
    ImGui::Unindent(S(12));
    ImGui::Dummy(ImVec2(0, S(3)));
  }
  ImGui::Dummy(ImVec2(0, S(2)));
  if (Button("Reset this page to defaults", false, 0, changed))
    a.Question("Reset this page?", std::string("Every setting of the page ") + kNames[g_page] + " goes back to its default, also those in closed groups.", "Reset", [&a] {
      for (const settings::Group& g : File::Groups())
        if (static_cast<int>(g.page) == g_page)
          for (const int i : g.items) Change(a, i, File::At(i).def);
    });
  ImGui::SameLine(0, S(12));
  if (Button("Open dw5overhaul.ini", false, 0, Exists(Utf8(a.settings.Path())))) a.OpenPath(Utf8(a.settings.Path()));
}
