#include <algorithm>
#include <cstdio>
#include <set>

#include "app.h"

using namespace theme;

namespace {
std::string g_source, g_error;
Json g_look;

void Look(App& a) {
  g_look = Json(), g_error.clear();
  a.Ask("look", L"dw5_hdpack.py", {"inspect", g_source, "--game", a.game}, [](const Tool::State& s) { g_look = s.result, g_error = s.error; });
}

std::string Title(const Json& info) {
  const std::string name = info["name"].Str(), version = info["version"].Str(), author = info["author"].Str();
  return (name.empty() ? "A pack without a name" : name) + (version.empty() ? "" : " " + version) + (author.empty() ? "" : ", by " + author);
}

// ---- made on this PC -----------------------------------------------------------------------
std::set<std::string> g_chosen;
std::string g_chosen_for;  // the installation these belong to
Json g_scene;              // pictures: a progress that stands still
double g_scene_time = 0;

struct Level {
  const char *id, *name, *text;
};
constexpr Level kLevels[] = {{"low", "Low", "For using the PC meanwhile: one picture at a time, little of the processor, and short rests."},
                             {"normal", "Normal", "A good pace that leaves part of the processor free."},
                             {"high", "High", "As fast as this PC can."}};

struct Kind {
  const char *id, *text;
};
constexpr Kind kKinds[] = {{"menus", "Menus, the large paintings, and every word that is drawn anew instead of enlarged"},
                           {"portraits", "Officers in dialogues, lists and battle, and the picture cards"},
                           {"destiny", "The two modes brought back from Xtreme Legends"},
                           {"characters", "Officers, soldiers, created officers, horses and weapons"},
                           {"stages", "Ground, buildings, effects and maps"},
                           {"films", "The moving and the large still pictures behind the menus"},
                           {"empires", "What only Empires has. It also shows the pictures of the categories above, as far as they are made"}};

std::string Time(double s) {
  const long long m = static_cast<long long>(s / 60 + 0.5);
  if (m < 1) return "less than a minute";
  if (m < 60) return "about " + std::to_string(m) + " min";
  if (m < 600) return "about " + std::to_string(m / 60) + " h " + std::to_string(m % 60 / 5 * 5) + " min";
  if (m < 72 * 60) return "about " + std::to_string((m + 30) / 60) + " hours";
  return "about " + std::to_string((m + 720) / 1440) + " days";
}

std::string Number(long long n) {
  std::string s = std::to_string(n);
  for (int i = static_cast<int>(s.size()) - 3; i > 0; i -= 3) s.insert(static_cast<size_t>(i), ",");
  return s;
}

// The three levels side by side; returns the new one when it was changed.
std::string Levels(const std::string& now) {
  std::string chosen;
  ImGui::AlignTextToFramePadding();
  ImGui::TextUnformatted("Priority");
  const char* text = "";
  for (const Level& l : kLevels) {
    ImGui::SameLine(0, S(l.id == kLevels[0].id ? 14.f : 6.f));
    if (Button(l.name, now == l.id, S(96))) chosen = l.id;
    if (now == l.id) text = l.text;
  }
  Small(std::string(text) + " The graphics card is busy at every level, so games run slower beside it.", 0xCFC7B8);
  return chosen;
}

void Choose(App& a) {
  const std::string of = a.game + "|" + (a.make["counted"].On() ? "1" : "0") + (a.make["empires"].On() ? "1" : "0");
  if (g_chosen_for == of) return;
  g_chosen_for = of, g_chosen.clear();
  for (const Json& c : a.make["chosen"].array) g_chosen.insert(c.Str());
  if (g_chosen.empty() || !a.make["active"].On())
    for (const Json& c : a.make["categories"].array) g_chosen.insert(c["id"].Str());
}

void MakeEnded(App& a, const Tool::State& s) {
  a.LookAround();
  if (s.cancelled) return;
  if (!s.error.empty()) return a.Message("The work has stopped", s.error);
  std::string text = "All pictures of your choice are made.";
  if (const long long n = s.result["failed"].Int()) text += " " + Many(n, "picture") + " could not be made and stay as in the game; press the button again to try once more.";
  text += s.result["waiting"].On() ? " They come into the game when you close it." : " They are in the game.";
  a.Message("The HD pack is ready", text);
}

void StartMaking(App& a) {
  std::string list;
  for (const std::string& c : g_chosen) list += (list.empty() ? "" : ",") + c;
  const std::string level = a.make["level"].Str().empty() ? "normal" : a.make["level"].Str();
  if (!a.TellMaker(level, false)) return a.Message("The work was not started", "The launcher could not write into the folder of the game.");
  a.Run("make", "Making the HD pack", L"dw5_hdmake.py", {"run", "--game", a.game, "--port", a.port, "--choose", list}, [&a](const Tool::State& s) { MakeEnded(a, s); });
}

void Prepare(App& a) {
  g_chosen_for.clear();
  a.Run("count", "Counting the pictures and measuring the graphics card", L"dw5_hdmake.py", {"prepare", "--game", a.game, "--port", a.port}, [&a](const Tool::State& s) {
    a.LookAround();
    if (!s.error.empty() && !s.cancelled) a.Message("The HD pack cannot be made yet", s.error);
  });
}

void Working(App& a) {
  Job* job = a.Main();
  const Json& p = g_scene.Is(Json::Kind::kObject) ? g_scene : job->state.more;
  static std::string level;
  static bool pause = false;
  static ULONGLONG since = ~0ull;
  if (since != job->start) since = job->start, pause = false, level = a.make["level"].Str().empty() ? "normal" : a.make["level"].Str();
  const bool stopping = job->state.text == "Stopping ...";
  const bool known = p["of"].Int() > 0, still = pause || p["state"].Str() == "paused";
  const double part = p["total"].number > 0 ? p["done"].number / p["total"].number : -1;
  char percent[16] = "";
  if (known) std::snprintf(percent, sizeof(percent), "%.0f %%", std::floor(part * 100));
  Gauge(known ? static_cast<float>(part) : -1.f, stopping ? "Stopping ..." : known ? percent : "Starting ...", ImGui::GetFrameHeight() * 1.15f);
  const float room = ImGui::GetContentRegionAvail().x, x = ImGui::GetCursorPosX();
  const std::string left = still ? "Paused" : known && p["left"].number >= 0 ? Time(p["left"].number) + " left" : "";
  const float y = ImGui::GetCursorPosY();
  Text(known ? Number(p["pictures"].Int()) + " of " + Number(p["of"].Int()) + " pictures" : "The game, the discs and the graphics card are checked.");
  const float after = ImGui::GetCursorPosY();
  ImGui::SetCursorPos(ImVec2(x + room - ImGui::CalcTextSize(left.c_str()).x, y));
  ImGui::TextColored(V(still ? kWarn : kGold), "%s", left.c_str());
  ImGui::SetCursorPosY(after - S(4));
  std::string now = known ? "Now: " + p["text"].Str() + ", " + Number(p["inside"].Int()) + " of " + Number(p["inside_of"].Int()) + "." : "";
  if (const long long tile = p["tile"].Int(); tile && tile < 128) now += " In small pieces, because the card has little free memory.";
  const double seconds = job->still ? g_scene_time : static_cast<double>(GetTickCount64() - job->start) / 1000;
  char run[48];
  std::snprintf(run, sizeof(run), " Running for %d:%02d:%02d.", static_cast<int>(seconds) / 3600, static_cast<int>(seconds) / 60 % 60, static_cast<int>(seconds) % 60);
  Small(now + run, 0xCFC7B8);
  ImGui::Dummy(ImVec2(0, S(2)));
  if (const std::string l = Levels(level); !l.empty() && a.TellMaker(l, pause)) level = l;
  ImGui::Dummy(ImVec2(0, S(2)));
  if (Button(pause ? "Continue" : "Pause", pause, S(130), !stopping) && a.TellMaker(level, !pause)) pause = !pause;
  ImGui::SameLine(0, S(8));
  if (Button("Stop", false, S(130), !stopping)) job->tool.Cancel();
  Small("Every finished category comes into the game at once, or when you close the game. After a stop it goes on where it was. You can use the other pages and play; "
        "pause it for a smooth game. The PC does not go to sleep by itself meanwhile.", 0xCFC7B8);
}

void Categories(App& a) {
  const auto& all = a.make["categories"].array;
  const float room = ImGui::GetContentRegionAvail().x, x = ImGui::GetCursorPosX(), fh = ImGui::GetFrameHeight();
  const float at[] = {x + room - S(330), x + room - S(212), x + room - S(128)};
  const std::string level = a.make["level"].Str().empty() ? "normal" : a.make["level"].Str();
  double count = 0, bytes = 0, seconds = 0;
  bool any = false, whole = true;
  for (const Json& c : all) {
    const std::string id = c["id"].Str();
    const bool done = !c["left"].Int();
    bool on = done || g_chosen.count(id);
    ImGui::PushID(id.c_str());
    const float y = ImGui::GetCursorPosY();
    ImGui::BeginDisabled(done || a.Busy());
    if (Toggle("##on", &on)) on ? (void)g_chosen.insert(id) : (void)g_chosen.erase(id);
    ImGui::EndDisabled();
    ImGui::SetCursorPos(ImVec2(x + fh + S(12), y));
    ImGui::AlignTextToFramePadding();
    ImGui::TextUnformatted(c["name"].Str().c_str());
    const float below = ImGui::GetCursorPosY();
    const auto cell = [&](int i, const std::string& s, uint32_t colour) {
      ImGui::SetCursorPos(ImVec2(at[i], y));
      ImGui::AlignTextToFramePadding();
      ImGui::TextColored(V(colour), "%s", s.c_str());
    };
    const bool begun = !done && c["left"].Int() < c["count"].Int();
    cell(0, begun ? Number(c["left"].Int()) + " left" : Number(c["count"].Int()) + " pict.", kCream);
    cell(1, Bytes(done ? c["bytes"].number : c["bytes_left"].number), kCream);
    const Json& time = c["seconds"][level.c_str()];
    cell(2, done ? "Made" : time.Is(Json::Kind::kNumber) ? Time(time.number) : "", done ? kGood : kGold);
    ImGui::SetCursorPos(ImVec2(x + fh + S(12), below - S(5)));
    std::string text;
    for (const Kind& k : kKinds)
      if (id == k.id) text = k.text;
    if (const long long n = c["failed"].Int()) text += ". " + Many(n, "picture") + " could not be made";
    ImGui::PushTextWrapPos(at[0] - S(12));
    Small(text, 0xCFC7B8);
    ImGui::PopTextWrapPos();
    ImGui::PopID();
    if (!done && g_chosen.count(id)) any = true, count += c["left"].number, bytes += c["bytes_left"].number, seconds += time.number, whole &= time.Is(Json::Kind::kNumber);
  }
  if (!a.make["empires"].On()) Small("The pictures that only Empires has can be added when Empires is in the game (page \"Install\").");
  ImGui::Dummy(ImVec2(0, S(2)));
  const std::string l = Levels(level);
  if (!l.empty() && a.TellMaker(l, false)) a.make.object["level"].string = l;
  ImGui::Dummy(ImVec2(0, S(2)));
  const double need = bytes + a.make["work"].number, free = a.make["free"].number;
  if (any) {
    MarkedLine(Mark::kGood, Number(static_cast<long long>(count)) + " pictures, " + Bytes(bytes) + (whole ? ", " + Time(seconds) : ""),
               "Measured on this PC: " + a.make["card"].Str() + ". While it works, the time left follows the real pace.");
    if (free < need) MarkedLine(Mark::kBad, Bytes(need) + " needed with the work, " + Bytes(free) + " free", "Make room on the drive of the game, or choose fewer categories.");
    else MarkedLine(Mark::kGood, "Enough space", Bytes(need) + " needed with the work, " + Bytes(free) + " free.");
    if (Button(a.make["active"].On() ? "Continue the HD pack" : a.make["made"].Int() ? "Make these too" : "Make the HD pack", true, S(220), !a.Busy() && free >= need)) StartMaking(a);
    ImGui::SameLine(0, S(8));
  } else {
    bool all_done = true;
    for (const Json& c : all) all_done &= !c["left"].Int();
    MarkedLine(all_done ? Mark::kGood : Mark::kNone, all_done ? "Everything is made" : "Nothing is chosen", "");
  }
  if (Button("Measure again", false, 0, !a.Busy())) Prepare(a);
}

void MakeCard(App& a) {
  BeginCard("##make", "Make the HD pack");
  const Json& m = a.make;
  if (a.Making()) Working(a);
  else if (!a.there.ready) MarkedLine(Mark::kWarn, "The English version is not installed", "The pictures are made from what the launcher has installed. Start it on the Install page.");
  else if (!a.make_error.empty()) MarkedLine(Mark::kBad, "This does not work yet", a.make_error);
  else if (!m.Is(Json::Kind::kObject)) Dim("Looking at what is there ...");
  else if (!m["upscaler"].On()) MarkedLine(Mark::kBad, "The upscaler is missing", "The folder \"upscaler\" beside the launcher is not complete. Unpack the release again; antivirus software may have removed it.");
  else if (m["ready"].On() && !m["changed"].On()) Choose(a), Categories(a);
  else {
    Text("The large pictures are made on this PC, by your graphics card, from your own game and discs. Menu words are drawn anew with sharp outlines, small portraits from the pictures on "
         "your disc; everything else is enlarged two or four times.");
    if (m["changed"].On()) MarkedLine(Mark::kWarn, "The game has changed", "Its pictures have to be counted again. What is made already stays, as far as it still fits.");
    Small("First the launcher counts the pictures and measures your graphics card. That takes a few minutes and changes nothing in the game. Then you choose what is made, and see how long it will take.", 0xCFC7B8);
    if (Button("Count and measure", true, S(220), !a.Busy())) Prepare(a);
  }
  EndCard();
}
}  // namespace

void HdMakeScene(const Json& progress, double running) { g_scene = progress, g_scene_time = running, g_chosen_for.clear(); }

void HdScene(const std::string& source, const Json& look) { g_source = source, g_look = look; }

void PageHd(App& a) {
  if (!a.there.Installed()) {
    BeginCard("##none");
    MarkedLine(Mark::kWarn, "No English game yet", "The pictures go into the installed game. Install it first.");
    if (Button("To the Install page")) a.page = Place::kInstall;
    EndCard();
    return;
  }
  a.DrawJob("hd");
  a.DrawJob("count");
  MakeCard(a);
  ImGui::Dummy(ImVec2(0, S(2)));
  const bool free_ = !a.Busy() && !a.there.running;
  BeginCard("##now", "In the game");
  const long long made = a.make["made"].Int();
  if (made) {
    const bool shown = a.make["shown"].On(), waiting = a.make["waiting"].On() && !a.Making();  // while it works, that says nothing about the game
    MarkedLine(!shown || waiting ? Mark::kWarn : Mark::kGood, shown ? "Made on this PC" : "Made on this PC, but not in the game",
               Number(made) + (made == 1 ? " picture, " : " pictures, ") + Bytes(a.make["bytes"].number) + "." + (waiting ? " New ones come into the game when it is closed." : ""));
    if (Button(shown ? "Take them out of the game" : "Put them into the game", !shown, 0, free_))
      a.Run("hd", shown ? "Taking the pictures out of the game" : "Putting the pictures into the game", L"dw5_hdmake.py", {shown ? "hide" : "show", "--game", a.game}, [&a](const Tool::State& s) {
        a.LookAround();
        if (!s.error.empty() && !s.cancelled) a.Message("That did not work", s.error);
      });
    ImGui::SameLine(0, S(8));
    if (Button("Delete them ...", false, 0, free_))
      a.Question("Delete the pictures made on this PC?", Number(made) + (made == 1 ? " picture, " : " pictures, ") + Bytes(a.make["bytes"].number) + ". Making them again takes as long as the first time.", "Delete", [&a] {
        a.Run("hd", "Deleting the pictures", L"dw5_hdmake.py", {"delete", "--game", a.game}, [&a](const Tool::State& s) {
          a.LookAround();
          if (!s.error.empty()) a.Message("The pictures were not deleted", s.error);
        });
      });
  }
  if (!a.hd_error.empty()) MarkedLine(Mark::kBad, "The pictures could not be read", a.hd_error);
  else if (a.hd["installed"].On()) {
    MarkedLine(Mark::kGood, Title(a.hd["info"]), Many(a.hd["count"].Int(), "picture") + ", " + Bytes(a.hd["bytes"].number) + ".");
    if (!a.hd["info"]["description"].Str().empty()) Small(a.hd["info"]["description"].Str(), 0xCFC7B8);
    if (const long long n = a.hd["empires"].Int()) {
      const bool all = n == a.hd["count"].Int();
      MarkedLine(Mark::kGood, all ? "Only for Empires" : Many(n, "picture") + " of them only for Empires",
                 a.hd["empires_info"].object.empty() ? all ? "The Empires game shows them. Dynasty Warriors 5 itself keeps its own pictures." : "" : "From another pack: " + Title(a.hd["empires_info"]));
    }
  } else {
    MarkedLine(Mark::kNone, made ? "No imported pack" : "No HD pack", made ? "" : a.hd["shown"].Int() ? Many(a.hd["shown"].Int(), "large picture") + " from elsewhere, for example the redrawn menu words. They stay and come back when a pack is taken away."
                                                               : "The game shows its own pictures.");
  }
  if (a.hd["own"].Int() && a.hd["installed"].On()) Small("Kept aside: " + Many(a.hd["own"].Int(), "picture") + " from before. They show wherever the pack has none, and all of them when it is taken away.", 0xCFC7B8);
  for (int i = 0; i < a.settings.Count(); ++i)
    if (std::string(settings::File::At(i).key) == "hd_labels" && a.settings.Value(i) == 0)
      MarkedLine(Mark::kWarn, "Large pictures are switched off", "\"HD textures\" on the Settings page, under Graphics, has to be on.");
  if (a.hd["installed"].On() && Button("Take the pack away", false, 0, free_))
    a.Question("Take the HD pack away?", "Its " + Many(a.hd["count"].Int(), "picture") + " are deleted from the game. The pictures it had replaced come back.", "Take away", [&a] {
      a.Run("hd", "Taking the HD pack away", L"dw5_hdpack.py", {"remove", "--game", a.game}, [&a](const Tool::State& s) {
        a.LookAround();
        if (!s.error.empty()) a.Message("The pack could not be taken away", s.error);
      });
    });
  EndCard();
  ImGui::Dummy(ImVec2(0, S(2)));

  BeginCard("##new", "Or import a finished pack");
  if (Button("Choose a zip ...", false, 0, free_) && a.PickFile("HD pack", "HD packs", L"*.zip", &g_source)) Look(a);
  ImGui::SameLine(0, S(8));
  if (Button("Choose a folder ...", false, 0, free_) && a.PickFolder("Folder with the pictures (.dds)", &g_source)) Look(a);
  if (a.there.running) Small("The game is running. Close it to change its pictures.", kWarn);
  if (a.Asking("look")) Dim("Looking at the pictures ...");
  if (!g_error.empty()) MarkedLine(Mark::kBad, "This cannot be used", g_error);
  if (g_look["count"].Int()) {
    const double size = g_look["bytes"].number, room = g_look["free"].number;
    const bool linked = g_look["linked"].On(), fits = linked || room > size + 2e8;
    ImGui::Dummy(ImVec2(0, S(2)));
    MarkedLine(Mark::kGood, Title(g_look["info"]), Fit(g_source, ImGui::GetContentRegionAvail().x - S(40), true));
    if (!g_look["info"]["description"].Str().empty()) Small(g_look["info"]["description"].Str(), 0xCFC7B8);
    MarkedLine(Mark::kGood, Many(g_look["count"].Int(), "picture") + ", " + Bytes(size),
               g_look["replaces"].Int() ? Many(g_look["replaces"].Int(), "picture") + " that the game has now are replaced. They are kept and come back when the pack is taken away." : "");
    MarkedLine(fits ? Mark::kGood : Mark::kBad, linked ? "No extra space needed" : Bytes(size) + " needed, " + Bytes(room) + " free",
               linked ? "The folder is on the drive of the game: the pictures are shared with it." : fits ? "" : "Make room on the drive of the game first.");
    if (const long long n = g_look["empires"].Int())
      MarkedLine(Mark::kGood, n == g_look["count"].Int() ? "Only for Empires" : Many(n, "picture") + " of them only for Empires",
                 n == g_look["count"].Int() ? "The pictures that Dynasty Warriors 5 has now stay as they are." : "");
    if (g_look["bad_count"].Int()) {
      std::string first;
      for (size_t i = 0; i < g_look["bad"].array.size() && i < 3; ++i) first += (i ? "\n" : "") + g_look["bad"].array[i].Str();
      MarkedLine(Mark::kWarn, Many(g_look["bad_count"].Int(), "file") + " cannot be used and are left out", first);
    }
    if (Button("Import this pack", true, S(220), free_ && fits))
      a.Run("hd", "Importing the HD pack", L"dw5_hdpack.py", {"import", g_source, "--game", a.game}, [&a](const Tool::State& s) {
        a.LookAround();
        if (s.error.empty()) g_look = Json(), a.Message("The HD pack is in the game", Many(s.result["count"].Int(), "picture") + " were taken over.");
        else if (!s.cancelled) a.Message("The pack was not imported", s.error);
      });
  } else if (g_error.empty() && !a.Asking("look")) {
    Small("Pictures are DXT1 or DXT5 files named like the ones they replace, for example 0023bd37_128x128.dds. A pack.json beside them can give a name, version, author and "
          "description. Pictures that only Empires has belong into a folder hd_empires of the pack. Files with other names or formats are left out.", 0xCFC7B8);
  }
  EndCard();
}
