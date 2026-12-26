#include "menu/options.h"

#include <windows.h>

#include <algorithm>
#include <cstring>
#include <string>

#include "core/config.h"
#include "core/settings.h"
#include "gfx/prompts.h"
#include "input/gamepad.h"

namespace dw5::options {
namespace {

using settings::Page;
using settings::Setting;
using settings::Type;

Setting g_prompts{Page::kControls, "controller", "prompts", "Button prompts",
                  "The glyphs in the key hints and in this menu. Automatic follows whatever you used last, controller "
                  "or keyboard.",
                  Type::kChoice, 0, 0, 4, 1, "Automatic\0Keyboard\0Xbox\0PlayStation\0Nintendo\0", false,
                  [](const Setting& s) { config::Edit().prompts = settings::Nth(s.words, s.Int()); }};

Setting g_confirm{Page::kControls, "controller", "cross_confirm", "Confirm button in menus",
                  "Bottom: A / Cross confirms and B / Circle goes back, as on the English console versions. Right: the "
                  "other way round, as this PC version shipped. Battle buttons do not change.",
                  Type::kChoice, 1, 0, 1, 1, "Right (B / Circle)\0Bottom (A / Cross)\0", false, [](const Setting& s) {
                    config::Edit().cross_confirm = s.On();
                    prompts::ApplyConfirm();
                  }};

Setting g_deadzone{Page::kControls, "controller", "stick_deadzone", "Analog stick dead zone",
                   "How far a stick must move before it counts. Raise it if your officer walks or the camera turns on "
                   "its own; lower it for finer control.",
                   Type::kFloat, 0.15f, 0, 0.9f, 0.01f, nullptr, false,
                   [](const Setting& s) { config::Edit().stick_deadzone = s.Float(); }};

Setting g_dpad{Page::kControls, "controller", "dpad_as_stick", "D-pad as left stick",
               "The game never reads a d-pad. With this on, the d-pad moves your officer and the menu selection.",
               Type::kToggle, 1, 0, 1, 1, nullptr, false, [](const Setting& s) { config::Edit().dpad_as_stick = s.On(); }};

Setting g_rumble{Page::kControls, "controller", "rumble", "Vibration", "Rumble of the controller on hits and Musou attacks. Applies at once.", Type::kToggle, 1, 0, 1, 1,
                 nullptr, false, [](const Setting& s) {
                   for (int i = 0; i < gamepad::kMaxPads; ++i) gamepad::Rumble(i, 0, 0, 0);  // while it still can
                   config::Edit().rumble = s.On();
                 }};

Setting g_position{Page::kControls, "menu", "position", "Overlay position",
                   "Where this menu appears. A side bar leaves most of the game visible beside it.", Type::kChoice, 2, 0, 2, 1,
                   "Centre window\0Left side bar\0Right side bar\0"};

Setting g_pause{Page::kControls, "menu", "pause", "Freeze the battle while open",
                "The battle stands still while this menu is open. After each change the game moves on for a moment, so "
                "that you can see the result. Menus, event scenes and movies are never held.",
                Type::kToggle, 0, 0, 1, 1};

Setting g_banner{Page::kControls, "menu", "banner", "Banner at the start",
                 "For the first ten seconds of the game a banner tells how to open this menu, with the buttons of your "
                 "controller or keyboard. Switched on here, it comes back the next time the game starts.",
                 Type::kToggle, 1, 0, 1, 1};

// Which drop-downs are not as they start out, one bit for each Group::id. On no page.
Setting g_flipped{Page::kCount, "menu", "groups", "Drop-downs", "", Type::kInt, 0, 0, 0x7FFFF, 1};

Setting g_background{Page::kDisplay, "window", "pause_in_background", "Pause in the background",
                     "Suspends the game while another window has the focus. Off: it plays on without sound, as shipped.", Type::kToggle, 1, 0,
                     1, 1, nullptr, false, [](const Setting& s) { config::Edit().pause_in_background = s.On(); }};

std::string g_fonts;  // "one\0two\0"
Setting g_font{Page::kGameplay, "text", "font", "Typeface", "The TrueType font that the English text in the game is drawn with.", Type::kChoice, 0, 0, 0, 1,
               nullptr, true};

Setting g_size{Page::kGameplay, "text", "font_size", "Font size",
               "Height of the English letters, in units of the game's 512 x 448 layout. 24 is as tall as a Chinese character.",
               Type::kFloat, 20, 12, 24, 0.5f, nullptr, true};

Setting g_weight{Page::kGameplay, "text", "font_weight", "Font weight",
                 "How bold the English letters are: 400 is normal, 600 semibold, 700 bold. Fonts that lack a weight use "
                 "the nearest one.",
                 Type::kInt, 600, 100, 900, 100, nullptr, true};

bool Installed(const char* face) {
  LOGFONTA lf = {};
  lf.lfCharSet = DEFAULT_CHARSET;
  strncpy_s(lf.lfFaceName, face, _TRUNCATE);
  bool found = false;
  const HDC dc = GetDC(nullptr);
  EnumFontFamiliesExA(dc, &lf, [](const LOGFONTA*, const TEXTMETRICA*, DWORD, LPARAM p) {
    *reinterpret_cast<bool*>(p) = true;
    return 0;
  }, reinterpret_cast<LPARAM>(&found), 0);
  ReleaseDC(nullptr, dc);
  return found;
}

// The fonts to choose from: common Windows faces, and the one in the ini whatever it is.
void ListFonts(const std::string& current) {
  static const char* const kFaces[] = {"Segoe UI Semibold", "Segoe UI",  "Arial",   "Calibri", "Candara",
                                       "Corbel",            "Tahoma",    "Verdana", "Trebuchet MS",
                                       "Georgia",           "Palatino Linotype",    "Times New Roman"};
  int n = 0;
  bool have = false;
  for (const char* f : kFaces) {
    const bool is = _stricmp(f, current.c_str()) == 0;
    if (!is && n && !Installed(f)) continue;  // the first one is the default and always listed
    g_fonts.append(f, std::strlen(f) + 1);
    have |= is;
    ++n;
  }
  if (!have && !current.empty()) {
    g_fonts.append(current.c_str(), current.size() + 1);
    ++n;
  }
  g_font.choices = g_font.words = g_fonts.c_str();
  g_font.max = static_cast<float>(n - 1);
}

// config::Load has read the file already: show what it made of it.
void Add(Setting& s, float current) {
  settings::Register(s);
  s.value = current;
}

}  // namespace

void Register() {
  static bool done = false;
  if (done) return;
  done = true;
  const config::Settings& c = config::Get();
  g_prompts.words = "auto\0keyboard\0xbox\0playstation\0nintendo\0";
  settings::Register(g_prompts);
  g_prompts.value = 0;
  for (int i = 0; const char* w = settings::Nth(g_prompts.words, i); ++i)
    if (c.prompts == w) g_prompts.value = static_cast<float>(i);
  Add(g_confirm, c.cross_confirm);
  Add(g_deadzone, c.stick_deadzone);
  Add(g_dpad, c.dpad_as_stick);
  Add(g_rumble, c.rumble);
  settings::Register(g_position);
  settings::Register(g_pause);
  settings::Register(g_banner);
  settings::Register(g_flipped);
  Add(g_background, c.pause_in_background);
  ListFonts(c.font);
  settings::Register(g_font);
  Add(g_size, c.font_size);
  Add(g_weight, static_cast<float>(c.font_weight));
}

Position MenuPosition() { return static_cast<Position>(g_position.Int()); }
bool PauseBattle() { return g_pause.On(); }
bool StartBanner() { return g_banner.On(); }

bool Listed(const Setting& s) {
  static const struct {
    const char *section, *key, *needs;  // needs: the setting of the section that has to be on
  } kKeys[] = {{"HDR", "paper_white", "enabled"},     {"HDR", "peak_brightness", "enabled"}, {"HDR", "highlights", "enabled"},
               {"Bloom", "intensity", "enabled"},     {"Bloom", "threshold", "enabled"},     {"Camera", "speed_x", "right_stick"},
               {"Camera", "speed_y", "right_stick"},  {"Camera", "invert_x", "right_stick"}, {"Camera", "invert_y", "right_stick"},
               {"Camera", "hold", "right_stick"}};
  for (const auto& k : kKeys)
    if (std::strcmp(k.section, s.section) == 0 && std::strcmp(k.key, s.key) == 0)
      for (const Setting* other : settings::All())
        if (std::strcmp(other->section, k.section) == 0 && std::strcmp(other->key, k.needs) == 0 && !other->On()) return false;
  return true;
}

namespace {

struct Plan {
  Page page;
  int id;  // never used again for another one: it is a bit in the ini. Up to 18
  const char* name;
  const char* help;
  bool open;
  const char* none;
  struct {
    const char *section, *key, *sum;
  } items[8];
};

const Plan kPlans[] = {
    {Page::kDisplay, 0, "Screen", "Resolution, window, frame rate and field of view.", true, "",
     {{"Display", "resolution", "!%s"}, {"Display", "borderless"}, {"Display", "frame_rate", "!%s"}, {"Display", "field_of_view"}}},
    {Page::kDisplay, 1, "HDR", "Output in high dynamic range, with the brightness of your display.", false, "Off",
     {{"HDR", "enabled", "On"}, {"HDR", "paper_white"}, {"HDR", "peak_brightness", "%s"}, {"HDR", "highlights"}}},
    {Page::kDisplay, 2, "Widescreen and HUD", "How the battle and its gauges use a screen that is wider than 4:3.", false, "As shipped",
     {{"Display", "wide_view", "Hor+"}, {"Display", "hud_fit", "HUD corrected"}, {"Display", "hud_span"}}},
    {Page::kDisplay, 3, "Start and Windows", "What the game shows when it starts, frame pacing, and how it gets along with Windows.", false, "As shipped",
     {{"Display", "precise_60", "Paced"}, {"window", "pause_in_background", "Pauses in background"}, {"Display", "dpi_aware"},
      {"Display", "skip_logos", "No logos"}}},

    {Page::kImage, 4, "Anti-aliasing and filtering", "Smooth edges, and ground textures that stay sharp into the distance.", true, "As shipped",
     {{"Antialiasing", "msaa", "%s MSAA"}, {"Antialiasing", "post_aa", "%s"}, {"Antialiasing", "anisotropic", "%s AF"}}},
    {Page::kImage, 5, "Shadows", "Sharpness and steadiness of the shadows.", true, "As shipped",
     {{"Shadows", "map_size", "%s"}, {"Shadows", "stable", "Stable"}}},
    {Page::kImage, 6, "Draw distance", "How far soldiers, objects and scenery are drawn, and how far away they keep their full detail.", true, "",
     {{"Draw distance", "draw_distance", "!%s"}, {"Draw distance", "object_detail"}, {"Draw distance", "scenery"}}},
    {Page::kImage, 7, "Bloom and glow", "The glow of bright areas and of a full Musou gauge.", false, "Off",
     {{"Bloom", "enabled", "Bloom"}, {"Bloom", "intensity"}, {"Bloom", "threshold"}, {"Effects", "musou_glow", "Musou glow"}}},
    {Page::kImage, 8, "Textures", "Larger pictures in place of the game's own.", false, "As shipped",
     {{"Textures", "hd_labels", "HD textures"}, {"Textures", "hd_size", "%s size"}}},

    {Page::kControls, 9, "Controller", "Button prompts, confirm button, vibration and sticks.", true, "",
     {{"controller", "prompts", "!%s"}, {"controller", "cross_confirm"}, {"controller", "rumble", "Vibration"},
      {"controller", "stick_deadzone"}, {"controller", "dpad_as_stick"}}},
    {Page::kControls, 10, "Camera", "Turning the camera with the right stick.", false, "As shipped",
     {{"Camera", "right_stick", "Free camera"}, {"Camera", "speed_x"}, {"Camera", "speed_y"}, {"Camera", "invert_x"},
      {"Camera", "invert_y"}, {"Camera", "hold"}}},
    {Page::kControls, 11, "This menu", "Where the menu appears, whether the battle waits for it, and the banner at the start.", false, "",
     {{"menu", "position", "!%s"}, {"menu", "pause", "Freezes the battle"}, {"menu", "banner"}}},

    {Page::kGameplay, 12, "English text", "Size and wording of the English text in the game.", true, "",
     {{"text", "scale", "!%s"}, {"text", "japanese_script"}}},
    {Page::kGameplay, 13, "Destiny Mode", "Your officer's weapons in Destiny Mode.", true, "As shipped",
     {{"Destiny", "starting_weapon", "Own first weapon"}, {"Destiny", "promotion_own_weapon", "Own weapon type"}}},
    {Page::kGameplay, 14, "Typeface", "The font that the English text is drawn with.", false, "",
     {{"text", "font", "!%s"}, {"text", "font_size"}, {"text", "font_weight"}}},
    {Page::kGameplay, 15, "Diagnostics", "Logs that help to find the cause of a fault.", false, "Off",
     {{"Diagnostics", "fault_log", "Crash log"}, {"Diagnostics", "frame_log", "Frame times"}}},
};

std::vector<Group> g_groups[static_cast<int>(Page::kCount)];

void MakeGroups() {
  for (auto& page : g_groups) page.clear();
  std::vector<Setting*> left(settings::All());
  for (const Plan& p : kPlans) {
    Group g{p.id, p.name, p.help, p.open, p.none, {}};
    for (const auto& item : p.items) {
      if (!item.key) break;
      const auto at = std::find_if(left.begin(), left.end(), [&](const Setting* s) {
        return s->page == p.page && std::strcmp(s->section, item.section) == 0 && std::strcmp(s->key, item.key) == 0;
      });
      if (at == left.end()) continue;
      g.items.push_back({*at, item.sum});
      left.erase(at);
    }
    if (!g.items.empty()) g_groups[static_cast<int>(p.page)].push_back(std::move(g));
  }
  // What a module has added since, under the name of its section.
  for (Setting* s : left) {
    if (s->page >= Page::kCount) continue;
    std::string name = s->section;
    std::replace(name.begin(), name.end(), '_', ' ');
    if (!name.empty()) name[0] = static_cast<char>(toupper(static_cast<unsigned char>(name[0])));
    auto& page = g_groups[static_cast<int>(s->page)];
    auto at = std::find_if(page.begin(), page.end(), [&](const Group& g) { return g.id < 0 && g.name == name; });
    if (at == page.end()) at = page.insert(page.end(), Group{-1, name, "", true, "", {}});
    at->items.push_back({s, nullptr});
  }
}

std::vector<std::string> g_closed;  // of those without an id, until the game ends

}  // namespace

const std::vector<Group>& Groups(Page page) {
  static size_t made = 0;
  if (made != settings::All().size()) {
    MakeGroups();
    made = settings::All().size();
  }
  return g_groups[static_cast<int>(page)];
}

bool Open(const Group& g) {
  if (g.id < 0) return std::find(g_closed.begin(), g_closed.end(), g.name) == g_closed.end();
  return g.open != ((g_flipped.Int() >> g.id & 1) != 0);
}

void SetOpen(const Group& g, bool open) {
  if (Open(g) == open) return;
  if (g.id >= 0) settings::Set(g_flipped, static_cast<float>(g_flipped.Int() ^ 1 << g.id));
  else if (open) g_closed.erase(std::find(g_closed.begin(), g_closed.end(), g.name));
  else g_closed.push_back(g.name);
}

}  // namespace dw5::options
