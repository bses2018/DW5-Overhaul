// Copyright (c) 2026 the makers of Dynasty Warriors 5 Ultimate Definitive Edition. GNU General Public License, version 3.
#include "dw5_settings.h"

#include <windows.h>

#include <cmath>
#include <cstdlib>
#include <fstream>
#include <map>
#include <string>

#include <rex/cvar.h>
#include <rex/hook.h>
#include <rex/logging.h>

REXCVAR_DEFINE_BOOL(dw5_skip_logos, true, "Dynasty Warriors 5", "Start with the opening movie instead of the logos of the companies");
REXCVAR_DEFINE_INT32(dw5_button_icons, 0, "Dynasty Warriors 5", "Button icons: 0 by the connected controller, 1 PlayStation, 2 Xbox");

namespace dw5settings {
namespace {

struct Item {
  int sheet;  // 0 picture, 1 distance and effects, 2 controls, camera and sound
  const char *group, *name, *help, *flag;
  bool restart, text;
  struct {
    const char *shown, *value;
  } choices[7];
};

constexpr const char* kHd = "dw5_hd";  // lives in the port's graphics (dw5_hd.cpp)

const Item kItems[] = {
    {0, "PICTURE", "Render resolution",
     "Internal resolution of the 3D picture. Above the resolution of your display it is supersampling (SSAA), the cleanest anti-aliasing there is; best is twice its height. 4K takes about 2 GB of video memory; 8K is for cards with 12 GB or more.",
     "resolution_scale", true, false, {{"720p (original)", "1"}, {"1440p (2x)", "2"}, {"4K (3x)", "3"}, {"2880p (4x)", "4"}, {"3600p (5x)", "5"}, {"8K (6x)", "6"}}},
    {0, "PICTURE", "Anti-aliasing",
     "Empires always draws its battles with 4x MSAA, the most its console could do. FXAA smooths what is left in the finished picture; Extreme catches more edges and softens text slightly more. Applies at once.",
     "swap_post_effect", false, true, {{"4x MSAA (original)", "none"}, {"4x MSAA + FXAA", "fxaa"}, {"4x MSAA + FXAA Extreme", "fxaa_extreme"}}},
    {0, "PICTURE", "Anisotropic filtering",
     "Keeps the ground and walls sharp where they are seen at a flat angle. 16x is the sharpest and costs next to nothing. Applies at once.",
     "anisotropic_override", false, false, {{"Game default", "-1"}, {"Off", "0"}, {"2x", "2"}, {"4x", "3"}, {"8x", "4"}, {"16x", "5"}}},
    {0, "PICTURE", "HD textures",
     "Uses the upscaled textures of the HD pack, shared with Dynasty Warriors 5. Full needs about 1 to 3 GB more video memory, Half about a quarter of that. Applies at once.",
     kHd, false, false, {{"Off", "0"}, {"Full", "1"}, {"Half", "2"}}},
    {0, "PICTURE", "Aspect ratio",
     "Automatic lets battles fill a display that is not 16:9: the camera shows more of the battlefield at the sides and the gauges and the map stand at the edges, while menus stay 16:9 in the middle. Applies at once.",
     "dw5_screen", false, false, {{"Automatic", "0"}, {"Always 16:9", "1"}, {"Stretch", "2"}}},
    {1, "DRAW DISTANCE", "Draw distance",
     "How far ground, buildings, soldiers and their shadows are drawn before the haze hides them, as a multiple of the game's own distance. 3x costs processor and graphics card time. Applies at once.",
     "dw5_draw_distance", false, false, {{"1x (original)", "1.0"}, {"1.5x", "1.5"}, {"2x", "2.0"}, {"2.5x", "2.5"}, {"3x", "3.0"}}},
    {1, "DRAW DISTANCE", "Object detail (LOD)",
     "How far buildings and objects keep their detailed models before the game switches to the simple ones. Removes most of the visible model changes. Applies at once.",
     "dw5_object_detail", false, false, {{"1x (original)", "1.0"}, {"1.5x", "1.5"}, {"2x", "2.0"}, {"3x", "3.0"}, {"4x", "4.0"}}},
    {1, "DRAW DISTANCE", "Distant scenery",
     "How far hills, walls and other large scenery behind the haze are drawn, as a multiple of the game's own distance. Applies at once.",
     "dw5_scenery", false, false, {{"1x (original)", "1.0"}, {"1.25x", "1.25"}, {"1.5x", "1.5"}, {"1.75x", "1.75"}, {"2x", "2.0"}}},
    {1, "LIGHT", "Bloom",
     "The soft glow that bright areas such as the sky, fire and hit sparks spread over the picture around them. Off gives a clearer picture with more contrast. Applies at once.",
     "dw5_bloom", false, false, {{"On", "true"}, {"Off", "false"}}},
    {1, "LIGHT", "Bloom intensity",
     "Weight of the glow when it is added to the picture. 100% is the game's own value. Applies at once.",
     "dw5_bloom_intensity", false, false, {{"25%", "0.25"}, {"50%", "0.5"}, {"75%", "0.75"}, {"100% (original)", "1.0"}, {"125%", "1.25"}, {"150%", "1.5"}, {"200%", "2.0"}}},
    {1, "LIGHT", "Bloom threshold",
     "How bright something has to be before it glows. Higher keeps the glow to fire, sparks and the sun and takes the haze off a pale sky. Applies at once.",
     "dw5_bloom_threshold", false, false, {{"0.5x", "0.5"}, {"1x (original)", "1.0"}, {"1.5x", "1.5"}, {"2x", "2.0"}, {"3x", "3.0"}, {"4x", "4.0"}}},
    {1, "LIGHT", "Musou glow",
     "The glow around officers whose Musou gauge is full. Off leaves the gauge as the only sign. Applies at once.",
     "dw5_musou_glow", false, false, {{"On", "true"}, {"Off", "false"}}},
    {2, "CAMERA", "Horizontal sensitivity",
     "How fast the right stick turns the camera around your officer in battle. Off gives the original camera. Applies at once.",
     "dw5e_rstick_camera_speed", false, false, {{"Off", "0"}, {"Slow", "0.03"}, {"Normal", "0.05"}, {"Fast", "0.075"}, {"Very fast", "0.1"}}},
    {2, "CAMERA", "Vertical sensitivity",
     "How fast the right stick raises and lowers the camera. The height stays where you leave it and your officer stays in view. Off leaves the height to the game. Applies at once.",
     "dw5_camera_tilt", false, false, {{"Off", "0.0"}, {"Slow", "0.5"}, {"Normal", "1.0"}, {"Fast", "1.5"}, {"Very fast", "2.0"}}},
    {2, "CAMERA", "Invert horizontal axis",
     "Right stick to the right turns the view to the left, and the other way round. Applies at once.",
     "dw5e_rstick_camera_invert", false, false, {{"Off", "false"}, {"On", "true"}}},
    {2, "CAMERA", "Invert vertical axis",
     "Right stick up looks down, and the other way round. Applies at once.",
     "dw5_camera_tilt_invert", false, false, {{"Off", "false"}, {"On", "true"}}},
    {2, "CAMERA", "Camera distance",
     "Distance of the battle camera to your officer, as a multiple of the game's own. Walls still bring it closer. Applies at once.",
     "dw5_camera_distance", false, false, {{"0.8x", "0.8"}, {"1x (original)", "1.0"}, {"1.2x", "1.2"}, {"1.4x", "1.4"}, {"1.6x", "1.6"}, {"1.8x", "1.8"}, {"2x", "2.0"}}},
    {2, "CAMERA", "Camera height",
     "How much steeper than usual the battle camera looks down on your officer, until you choose a height with the right stick. Applies at once.",
     "dw5_camera_height", false, false, {{"Original", "0.0"}, {"+5 degrees", "5.0"}, {"+10 degrees", "10.0"}, {"+15 degrees", "15.0"}, {"+20 degrees", "20.0"}, {"+30 degrees", "30.0"}}},
    {2, "CAMERA", "Field of view",
     "Multiplies the battle camera's field of view (the tangent of half its angle). Higher shows more of the battlefield and makes officers smaller. Menus and scenes keep theirs. Applies at once.",
     "dw5_camera_fov", false, false, {{"0.9x", "0.9"}, {"1x (original)", "1.0"}, {"1.1x", "1.1"}, {"1.2x", "1.2"}, {"1.3x", "1.3"}, {"1.4x", "1.4"}, {"1.5x", "1.5"}}},
    {2, "CAMERA", "Auto-follow delay",
     "Seconds after you let go of the right stick until the game's own camera swings behind your running officer again. Applies at once.",
     "dw5_camera_hold", false, false, {{"0 s", "0.0"}, {"0.5 s", "0.5"}, {"1 s", "1.0"}, {"1.5 s", "1.5"}, {"3 s", "3.0"}, {"5 s", "5.0"}, {"10 s", "10.0"}}},
    {2, "BUTTONS, START AND SOUND", "Button icons",
     "The buttons the game shows in its hints. Automatic follows the connected controller. Applies at once.",
     "dw5_button_icons", false, false, {{"Automatic", "0"}, {"PlayStation", "1"}, {"Xbox", "2"}}},
    {2, "BUTTONS, START AND SOUND", "Company logos",
     "The KOEI and Omega Force logos when Empires starts. Skipped, it starts with its opening movie.",
     "dw5_skip_logos", true, false, {{"Skip", "true"}, {"Show", "false"}}},
    {2, "BUTTONS, START AND SOUND", "Sound",
     "Mutes everything in Empires: music, voices and effects. Applies at once.",
     "audio_mute", false, false, {{"On", "false"}, {"Muted", "true"}}},
};
constexpr int kItemCount = static_cast<int>(std::size(kItems));

std::filesystem::path g_file;
std::map<std::string, std::string> g_chosen;  // flag -> value, only what the player has set
int g_at_start[kItemCount];
bool g_started = false;

int Count(const Item& i) {
  int n = 0;
  while (n < static_cast<int>(std::size(i.choices)) && i.choices[n].shown) ++n;
  return n;
}

int Current(const Item& item) {  // -1: something the menu has no name for
  const std::string now = rex::cvar::GetFlagByName(item.flag);
  for (int n = 0; n < Count(item); ++n) {
    const char* v = item.choices[n].value;
    if (now == v) return n;
    char *end_a = nullptr, *end_b = nullptr;  // 0.05 may come back as 0.050000
    const double a = std::strtod(now.c_str(), &end_a), b = std::strtod(v, &end_b);
    if (end_a != now.c_str() && !*end_a && end_b != v && !*end_b && std::fabs(a - b) < 1e-6) return n;
  }
  return -1;
}

void Save() {
  if (g_file.empty()) return;
  std::ofstream f(g_file, std::ios::trunc);
  f << "# Chosen in the menu of Dynasty Warriors 5 Empires (F10)\n";
  for (const Item& i : kItems)
    if (const auto at = g_chosen.find(i.flag); at != g_chosen.end())
      f << i.flag << " = " << (i.text ? "\"" : "") << at->second << (i.text ? "\"" : "") << "\n";
  if (!f.flush()) REXLOG_WARN("dw5: the settings could not be written");
}

// Is there an HD pack? In the folder dw5_hd.cpp takes: the one set, or that of the game that started this one.
bool HdPack() {
  std::filesystem::path game;
  if (const std::string set = rex::cvar::GetFlagByName("dw5_hd_folder"); !set.empty()) {
    game = std::filesystem::path(std::u8string(set.begin(), set.end()));
  } else if (const char* id = std::getenv("DW5_RETURN_TO")) {
    if (const HANDLE process = OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION, FALSE, std::strtoul(id, nullptr, 10))) {
      wchar_t exe[1024];
      DWORD length = static_cast<DWORD>(std::size(exe));
      if (QueryFullProcessImageNameW(process, 0, exe, &length)) game = std::filesystem::path(exe).parent_path();
      CloseHandle(process);
    }
  }
  if (game.empty()) return false;
  for (const wchar_t* folder : {L"hd", L"hd_empires"}) {
    WIN32_FIND_DATAW f;
    if (const HANDLE h = FindFirstFileW((game / folder / L"*.dds").c_str(), &f); h != INVALID_HANDLE_VALUE) {
      FindClose(h);
      return true;
    }
  }
  return false;
}

}  // namespace

void Load(const std::filesystem::path& folder) {
  g_file = folder / "dw5_settings.toml";
  std::ifstream f(g_file);
  bool fine = true;
  for (std::string line; std::getline(f, line);) {
    if (line.empty() || line[0] == '#') continue;
    const size_t at = line.find(" = ");
    const Item* item = nullptr;
    if (at != line.npos)
      for (const Item& i : kItems)
        if (line.compare(0, at, i.flag) == 0) item = &i;
    std::string value = at == line.npos ? "" : line.substr(at + 3);
    if (value.size() > 1 && value.front() == '"' && value.back() == '"') value = value.substr(1, value.size() - 2);
    bool known = false;
    for (int n = 0; item && n < Count(*item); ++n) known |= value == item->choices[n].value;
    if (known) g_chosen[item->flag] = value;
    else fine = false;  // changed by hand, or from another version: only what we know is used
  }
  f.close();
  if (!fine) Save();
  if (!g_chosen.empty()) rex::cvar::LoadConfig(g_file);
}

std::vector<dw5menu::Row> Rows() {
  if (!g_started) {
    g_started = true;
    for (int i = 0; i < kItemCount; ++i) g_at_start[i] = Current(kItems[i]);
  }
  static const bool hd = HdPack();
  std::vector<dw5menu::Row> rows;
  for (int i = 0; i < kItemCount; ++i) {
    const Item& item = kItems[i];
    if (item.flag == kHd && !hd) continue;
    dw5menu::Row r;
    r.id = i, r.sheet = item.sheet, r.group = item.group, r.name = item.name, r.help = item.help, r.at = Current(item);
    r.waits = item.restart && r.at != g_at_start[i];
    r.restart = item.restart;
    for (int n = 0; n < Count(item); ++n) r.choices.push_back(item.choices[n].shown);
    rows.push_back(r);
  }
  return rows;
}

void Choose(int row, int choice) {
  if (row < 0 || row >= kItemCount || choice < 0 || choice >= Count(kItems[row])) return;
  const Item& item = kItems[row];
  const char* value = item.choices[choice].value;
  if (!rex::cvar::SetFlagByName(item.flag, value)) {
    REXLOG_WARN("dw5: {} does not take {}", item.flag, value);
    return;
  }
  REXLOG_INFO("dw5: {} = {}", item.flag, value);
  g_chosen[item.flag] = value;
  Save();
}

int ButtonIcons() { return REXCVAR_GET(dw5_button_icons); }

}  // namespace dw5settings

// The function that plays data\movie\<r3>.wmv; it answers 1 if the player cut it short. The start (0x820FFA18) plays 0, the logo of KOEI,
// 1, that of Omega Force, and the opening, 17, each only if the one before was not cut short. Anything else that plays them still can.
REX_EXTERN(__imp__sub_822B9288);
REX_HOOK_RAW(sub_822B9288) {
  const auto from = static_cast<uint32_t>(ctx.lr);
  if (((ctx.r3.u32 == 0 && from == 0x820FFA44) || (ctx.r3.u32 == 1 && from == 0x820FFA5C)) && REXCVAR_GET(dw5_skip_logos)) {
    REXLOG_INFO("dw5: logo {} left out", ctx.r3.u32);
    ctx.r3.u64 = 0;
    return;
  }
  __imp__sub_822B9288(ctx, base);
}
