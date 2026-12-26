#include "app.h"

using namespace theme;

namespace {
std::string g_source, g_error;
Json g_preview;
bool g_destiny = false;

std::vector<std::string> Args(App& a, const char* what) {
  std::vector<std::string> v{what, g_source, "--pc", a.save, "--game", a.game, "--xl", a.xl};
  if (g_destiny) v.push_back("--destiny");
  return v;
}

void Preview(App& a) {
  g_preview = Json(), g_error.clear();
  if (g_source.empty()) return;
  a.Ask("preview", L"dw5_saves.py", Args(a, "preview"), [](const Tool::State& s) { g_preview = s.result, g_error = s.error; });
}

void Finished(App& a, const Tool::State& s, const char* done, const char* failed) {
  if (s.error.empty()) {
    a.saves = s.result;
    std::string text = done;
    if (!s.result["kept"].Str().empty()) text += "\n\nThe save from before is kept as " + s.result["kept"].Str() + ".";
    a.Message("Done", text);
    Preview(a);
  } else if (!s.cancelled) {
    a.Message(failed, s.error);
  }
}
}  // namespace

void SavesScene(const std::string& source, const Json& preview) { g_source = source, g_preview = preview; }

void PageSaves(App& a) {
  const bool free_ = !a.Busy();
  BeginCard("##pc", "Save of the PC game");
  const float room = ImGui::GetContentRegionAvail().x, y = ImGui::GetCursorPosY(), w = S(150);
  ImGui::PushTextWrapPos(room - 2 * w - S(20));
  if (!a.saves_error.empty()) MarkedLine(Mark::kBad, "The save could not be read", a.saves_error);
  else if (a.saves["exists"].On() && !a.saves["ok"].On()) MarkedLine(Mark::kBad, "The save has an unexpected size", "It is left alone.");
  else if (a.saves["exists"].On()) MarkedLine(Mark::kGood, "Last saved " + a.saves["when"].Str(), Fit(a.save, room - 2 * w - S(60), true));
  else MarkedLine(Mark::kWarn, "There is no save yet", "Start the game once and save, then come back.");
  ImGui::PopTextWrapPos();
  const float below = ImGui::GetCursorPosY();
  ImGui::SetCursorPos(ImVec2(ImGui::GetStyle().WindowPadding.x + room - 2 * w - S(8), y + S(4)));
  if (Button("Back up now", false, w, free_ && a.saves["ok"].On()))
    a.Run("saves", "Backing up the save", L"dw5_saves.py", {"backup", "--pc", a.save}, [&a](const Tool::State& s) {
      if (s.error.empty()) a.saves = s.result;
      else a.Message("No backup was made", s.error);
    });
  ImGui::SameLine(0, S(8));
  if (Button("Open folder", false, w, a.saves["exists"].On())) a.OpenPath(a.save.substr(0, a.save.find_last_of('\\')));
  ImGui::SetCursorPosY(below);
  ImGui::Dummy(ImVec2(0, 0));
  EndCard();
  ImGui::Dummy(ImVec2(0, S(2)));

  BeginCard("##ps2", "From the PlayStation 2");
  if (PathRow("card", "Memory card or save", &g_source, "Card image (.ps2), exported save (.psu) or BASLUS-21299", "Choose ...", S(190)) &&
      a.PickFile("Memory card or save of Xtreme Legends (USA)", "PlayStation 2 saves", L"*.ps2;*.psu;BASLUS-21299*", &g_source))
    Preview(a);
  Small("Only the save of Xtreme Legends (USA) is needed: what it took over from Dynasty Warriors 5 is part of it. The card is only read.", 0xCFC7B8);
  if (a.xl.empty()) MarkedLine(Mark::kWarn, "The Xtreme Legends disc is needed", "Names and starting values are read from it. Choose the disc image on the Install page.");
  if (!g_error.empty()) MarkedLine(Mark::kBad, "This cannot be brought over", g_error);
  if (a.Asking("preview")) Dim("Looking at the save ...");
  if (g_preview["changes"].Is(Json::Kind::kArray)) {
    const auto& changes = g_preview["changes"].array;
    ImGui::Dummy(ImVec2(0, S(2)));
    if (changes.empty()) MarkedLine(Mark::kGood, "The PC save already has everything", "");
    else {
      Heading("What would change");
      const float line = ImGui::GetTextLineHeightWithSpacing();
      ImGui::BeginChild("##list", ImVec2(0, std::min(static_cast<float>((changes.size() + 1) / 2), 8.f) * line + S(6)), 0);
      if (ImGui::BeginTable("##t", 2, ImGuiTableFlags_SizingStretchSame)) {
        for (const Json& c : changes) {
          ImGui::TableNextColumn();
          const long long n = c.array.size() == 2 ? c.array[0].Int() : 0;
          if (n) ImGui::TextUnformatted(Fit(n > 1 ? std::to_string(n) + " x " + c.array[1].Str() : c.array[1].Str(), ImGui::GetContentRegionAvail().x, false).c_str());
        }
        ImGui::EndTable();
      }
      ImGui::EndChild();
    }
    for (const Json& n : g_preview["notes"].array) MarkedLine(Mark::kWarn, n.Str(), "");
    if (Toggle("##destiny", &g_destiny)) Preview(a);
    ImGui::SameLine();
    ImGui::AlignTextToFramePadding();
    ImGui::TextUnformatted("Take the Destiny Mode game of the PlayStation 2, even if the PC save has one");
    if (Button("Import", true, S(200), free_ && !changes.empty() && !a.Asking("preview")))
      a.Question("Import this save?", "A backup of the PC save is made first. Records keep the better value; nothing that the PC save has gets lost.", "Import", [&a] {
        auto args = Args(a, "import");
        args.push_back("--expect");
        args.push_back(g_preview["expect"].Str());
        a.Run("saves", "Importing the save", L"dw5_saves.py", args, [&a](const Tool::State& s) { Finished(a, s, "The save was imported.", "Nothing was imported"); });
      });
  }
  EndCard();
  ImGui::Dummy(ImVec2(0, S(2)));

  BeginCard("##backups", "Backups");
  const auto& list = a.saves["backups"].array;
  if (list.empty()) Dim("None yet. One is made before every import and before every restore.");
  for (size_t i = 0; i < list.size() && i < 30; ++i) {
    const Json& b = list[i];
    ImGui::PushID(static_cast<int>(i));
    const std::string name = b["name"].Str(), why = b["why"].Str();
    const float at = ImGui::GetCursorPosY(), full = ImGui::GetContentRegionAvail().x;
    ImGui::AlignTextToFramePadding();
    ImGui::TextUnformatted(b["when"].Str().c_str());
    ImGui::SameLine(S(210));
    ImGui::TextColored(V(b["ok"].On() ? 0xCFC7B8 : kBad), "%s", !b["ok"].On() ? "damaged" : why == "import" ? "before an import" : why == "restore" ? "before a restore" : "made by hand");
    ImGui::SetCursorPos(ImVec2(ImGui::GetStyle().WindowPadding.x + full - S(120), at - S(2)));
    if (Button("Restore", false, S(120), free_ && b["ok"].On()))
      a.Question("Go back to this save?", "The PC save becomes the one from " + b["when"].Str() + ". The present one is backed up first.", "Restore", [&a, name] {
        a.Run("saves", "Restoring the save", L"dw5_saves.py", {"restore", name, "--pc", a.save},
              [&a](const Tool::State& s) { Finished(a, s, "The save was restored.", "Nothing was restored"); });
      });
    ImGui::PopID();
  }
  if (!list.empty() && Link("Open the folder of the backups")) a.OpenPath(a.saves["folder"].Str());
  EndCard();
}
