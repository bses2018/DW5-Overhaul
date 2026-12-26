#include <algorithm>

#include "app.h"

using namespace theme;

namespace {
void Answer(App& a, const Tool::State& s, const char* title) {
  if (s.error.empty() && s.result["mods"].Is(Json::Kind::kArray)) a.mods = s.result;
  if (!s.error.empty() && !s.cancelled) a.Message(title, s.error);
}

void Arrange(App& a, std::vector<std::string> order, const std::vector<std::string>& on) {
  const auto list = [](const std::vector<std::string>& v) {
    std::string s;
    for (const std::string& x : v) s += (s.empty() ? "" : ",") + x;
    return s;
  };
  a.Ask("arrange", L"dw5_mods.py", {"set", "--game", a.game, "--order=" + list(order), "--on=" + list(on)},
        [&a](const Tool::State& s) { Answer(a, s, "The list was not saved"); });
}

void Add(App& a, const std::string& from) {
  a.Run("mods", "Taking over the mod", L"dw5_mods.py", {"add", from, "--game", a.game}, [&a](const Tool::State& s) { Answer(a, s, "This mod was not taken over"); });
}
}  // namespace

void PageMods(App& a) {
  if (!a.there.Installed()) {
    BeginCard("##none");
    MarkedLine(Mark::kWarn, "No English game yet", "Mods go into the installed game. Install it first.");
    if (Button("To the Install page")) a.page = Place::kInstall;
    EndCard();
    return;
  }
  a.DrawJob("mods");
  const bool free_ = !a.Busy() && !a.there.running && !a.Asking("arrange");
  static std::string from;
  if (Button("Add a zip ...", true, 0, free_) && a.PickFile("Mod", "Mods", L"*.zip", &from)) Add(a, from);
  ImGui::SameLine(0, S(8));
  if (Button("Add a folder ...", false, 0, free_) && a.PickFolder("Folder of the mod (with mod.json)", &from)) Add(a, from);
  ImGui::SameLine(0, S(8));
  if (Button("Open the mods folder", false, 0, Exists(Join(a.Home(), "mods")))) a.OpenPath(Join(a.Home(), "mods"));
  if (a.there.running) Small("The game is running. Close it to change the mods.", kWarn);
  if (!a.mods_error.empty()) MarkedLine(Mark::kBad, "The mods could not be read", a.mods_error);

  if (a.mods["changed"].On()) {
    BeginCard("##apply");
    const float y = ImGui::GetCursorPosY(), w = S(200), room = ImGui::GetContentRegionAvail().x;
    ImGui::PushTextWrapPos(room - w - S(12));
    MarkedLine(Mark::kWarn, "The list has changed", "The game does not follow yet. PLAY does this by itself, too.");
    ImGui::PopTextWrapPos();
    ImGui::SetCursorPos(ImVec2(ImGui::GetStyle().WindowPadding.x + room - w, y + S(6)));
    if (Button("Put into the game", true, w, free_))
      a.Run("mods", "Putting the mods into the game", L"dw5_mods.py", {"apply", "--game", a.game}, [&a](const Tool::State& s) {
        Answer(a, s, "The mods could not be put into the game");
        a.LookAround();
      });
    EndCard();
  }

  const std::vector<Json> mods = a.mods["mods"].array;  // a copy: an answer may replace the list while it is drawn
  std::vector<std::string> order, on;
  for (const Json& m : mods) {
    order.push_back(m["id"].Str());
    if (m["enabled"].On()) on.push_back(m["id"].Str());
  }
  if (mods.empty() && !a.Asking("mods")) {
    BeginCard("##empty", "No mods yet");
    Dim("A mod is a folder or a zip with a mod.json, and beside it");
    ImGui::Bullet(), Dim("entries\\<number>.bin: an entry of the game's data file (0 to 2170 LINKDATA, 2171 and up LINKDAT2)");
    ImGui::Bullet(), Dim("hd\\<checksum>_<width>x<height>.dds: a large picture, named as in an HD pack");
    Dim("Everything else is left alone: the game has no way to load other files yet.");
    EndCard();
  }
  for (size_t i = 0; i < mods.size(); ++i) {
    const Json& m = mods[i];
    const std::string id = m["id"].Str(), error = m["error"].Str();
    bool enabled = m["enabled"].On();
    ImGui::PushID(id.c_str());
    BeginCard("##mod");
    const float room = ImGui::GetContentRegionAvail().x, x = ImGui::GetCursorPosX(), y = ImGui::GetCursorPosY(), fh = ImGui::GetFrameHeight();
    ImGui::BeginDisabled(!free_ || (!error.empty() && !enabled));
    if (Toggle("##on", &enabled)) {
      if (enabled) on.push_back(id);
      else on.erase(std::remove(on.begin(), on.end(), id), on.end());
      Arrange(a, order, on);
    }
    ImGui::EndDisabled();
    const float tools = fh * 0.92f * 2 + S(6) + S(100) + S(10), text_x = x + fh + S(12);
    ImGui::SetCursorPos(ImVec2(text_x, y));
    ImGui::BeginGroup();
    ImGui::PushTextWrapPos(x + room - tools - S(12));
    ImGui::AlignTextToFramePadding();
    ImGui::TextUnformatted(m["name"].Str().c_str());
    if (!m["version"].Str().empty()) {
      ImGui::SameLine(0, S(8));
      ImGui::TextColored(V(kDim), "%s", m["version"].Str().c_str());
    }
    std::string what;
    if (!m["author"].Str().empty()) what = "by " + m["author"].Str() + ".  ";
    if (m["entries"].Int()) what += Many(m["entries"].Int(), "data entry", "data entries");
    if (m["pictures"].Int()) what += (m["entries"].Int() ? ", " : "") + Many(m["pictures"].Int(), "picture");
    ImGui::PushFont(nullptr, kFont * 0.86f);
    ImGui::PushStyleColor(ImGuiCol_Text, V(0xCFC7B8));
    if (!what.empty()) ImGui::SetCursorPosY(ImGui::GetCursorPosY() - S(5)), ImGui::TextUnformatted(what.c_str());
    if (!m["description"].Str().empty()) ImGui::SetCursorPosY(ImGui::GetCursorPosY() - S(5)), ImGui::TextUnformatted(m["description"].Str().c_str());
    ImGui::PopStyleColor();
    const auto note = [&](const std::string& s, uint32_t colour) {
      ImGui::SetCursorPosY(ImGui::GetCursorPosY() - S(3));
      ImGui::PushStyleColor(ImGuiCol_Text, V(colour));
      ImGui::TextUnformatted(s.c_str());
      ImGui::PopStyleColor();
    };
    if (!error.empty()) note("Not used: " + error, kBad);
    for (const Json& n : m["notes"].array) note(n.Str(), kWarn);
    ImGui::PopFont();
    ImGui::PopTextWrapPos();
    ImGui::EndGroup();
    const float below = ImGui::GetCursorPosY();
    ImGui::SetCursorPos(ImVec2(x + room - tools, y + S(1)));
    if (Arrow("##up", true, free_ && i > 0)) std::swap(order[i], order[i - 1]), Arrange(a, order, on);
    ImGui::SameLine(0, S(6));
    if (Arrow("##down", false, free_ && i + 1 < mods.size())) std::swap(order[i], order[i + 1]), Arrange(a, order, on);
    ImGui::SameLine(0, S(10));
    ImGui::SetCursorPosY(y - S(1));
    if (Button("Delete", false, S(100), free_))
      a.Question("Delete this mod?", "\"" + m["name"].Str() + "\" is taken out of the game and its folder mods\\" + id + " is deleted.", "Delete", [&a, id] {
        a.Run("mods", "Taking the mod away", L"dw5_mods.py", {"delete", id, "--game", a.game}, [&a](const Tool::State& s) {
          Answer(a, s, "The mod was not deleted");
          a.LookAround();
        });
      });
    ImGui::SetCursorPosY(std::max(below, ImGui::GetCursorPosY()));
    ImGui::Dummy(ImVec2(0, 0));
    EndCard();
    ImGui::PopID();
  }

  const auto& both = a.mods["conflicts"].array;
  if (!both.empty()) {
    BeginCard("##conflicts", "Conflicts");
    Small("More than one mod changes these. The one further down in the list is used.", 0xCFC7B8);
    const auto name = [&](const std::string& id) {
      for (const Json& m : mods)
        if (m["id"].Str() == id) return m["name"].Str();
      return id;
    };
    for (size_t i = 0; i < both.size() && i < 12; ++i) {
      const auto& ids = both[i]["mods"].array;
      std::string others;
      for (size_t k = 0; k + 1 < ids.size(); ++k) others += (k ? ", " : "") + name(ids[k].Str());
      MarkedLine(Mark::kWarn, both[i]["what"].Str(), "Used: " + name(ids.back().Str()) + ".  Not used: " + others + ".");
    }
    if (both.size() > 12) Small("... and " + std::to_string(both.size() - 12) + " more.");
    EndCard();
  }
}
