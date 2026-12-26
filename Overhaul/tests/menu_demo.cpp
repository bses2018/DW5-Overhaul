// Stands in for src/menu/battle.cpp in the menu_demo DLL: a battle that is always on, and
// settings of every kind on every page, as other modules will register them.
#include "core/log.h"
#include "core/settings.h"
#include "menu/battle.h"

int g_demo_holds = 0, g_demo_releases = 0;  // for menu_test

namespace dw5::battle {
bool InProgress() { return true; }
bool Running() { return true; }
void Hold(bool on) {
  ++(on ? g_demo_holds : g_demo_releases);
  LOG("demo: hold %s", on ? "on" : "off");
}
bool Woken() { return false; }
}  // namespace dw5::battle

namespace {
using dw5::settings::Page;
using dw5::settings::Setting;
using dw5::settings::Type;

Setting g_demo[] = {
    {Page::kDisplay, "display", "resolution", "Resolution",
     "The size of the picture. Desktop follows the screen the game is on. Sizes above your screen's are scaled down, which "
     "smooths edges at the cost of speed.",
     Type::kChoice, 0, 0, 5, 1, "Desktop\0" "1280 x 720\0" "1920 x 1080\0" "2560 x 1440\0" "3840 x 2160\0" "5120 x 2880 (scaled down)\0", true},
    {Page::kDisplay, "display", "hud", "HUD on wide and tall screens",
     "Centred keeps the shape the game was drawn for. Stretched fills the whole screen, distorted.", Type::kChoice, 0, 0, 1, 1,
     "4:3, centred\0Stretched to fill the screen\0"},
    {Page::kDisplay, "display", "fov", "Field of view", "How much of the battlefield you see. 1.00 is as shipped.", Type::kFloat, 1,
     0.75f, 1.5f, 0.05f},
    {Page::kDisplay, "display", "vsync", "V-Sync", "No tearing; the display sets the pace.", Type::kToggle, 1, 0, 1, 1},
    {Page::kImage, "image", "msaa", "Anti-aliasing (MSAA)",
     "Smooths the outlines of characters, weapons and buildings. It does not smooth leaves or shimmer inside textures. Costs "
     "graphics card time and video memory: at 4K about 0.2 GB for 2x, 0.4 GB for 4x and 0.8 GB for 8x. Try 4x first. The HUD "
     "and the menus are not touched.",
     Type::kChoice, 0, 0, 3, 1, "Off\0" "2x\0" "4x\0" "8x\0"},
    {Page::kImage, "image", "aniso", "Anisotropic filtering", "Keeps ground and wall textures sharp at an angle.", Type::kChoice, 0, 0,
     4, 1, "Game default\0" "2x\0" "4x\0" "8x\0" "16x\0"},
    {Page::kImage, "shadows", "shadow_size", "Shadow resolution", "Larger is sharper.", Type::kChoice, 0, 0, 3, 1,
     "1024 (as shipped)\0" "2048\0" "4096\0" "8192\0", true},
    {Page::kImage, "shadows", "shadow_stable", "Stable shadows", "Stops shadows crawling when the camera moves.", Type::kToggle, 0, 0, 1, 1},
    {Page::kImage, "draw_distance", "buildings", "Buildings", "How far buildings are drawn.", Type::kFloat, 1, 1, 4, 0.25f, nullptr,
     false, nullptr, {0}, nullptr, "x%.2f"},
    {Page::kImage, "draw_distance", "soldiers", "Soldiers", "How far soldiers are drawn.", Type::kInt, 100, 50, 400, 10, nullptr, false,
     nullptr, {0}, nullptr, "%.0f m"},
    {Page::kImage, "draw_distance", "fog", "Fog distance", "Pushes the haze back.", Type::kFloat, 1, 1, 3, 0.1f},
    {Page::kDisplay, "hdr", "hdr", "HDR", "Brighter highlights on an HDR display. Needs Windows' own HDR switch on.", Type::kToggle, 0, 0, 1, 1},
    {Page::kDisplay, "hdr", "peak", "Peak brightness", "Your display's brightest white.", Type::kInt, 1000, 400, 4000, 50, nullptr, false,
     nullptr, {0}, nullptr, "%.0f nits"},
    {Page::kGameplay, "gameplay", "speed", "A setting with a rather long name that needs two lines", "Only for the test.", Type::kInt, 3, 0,
     10, 1},
    // A name after the section has been left and entered again.
    {Page::kImage, "image", "sharpen", "Sharpening", "Only for the test.", Type::kFloat, 0, 0, 1, 0.05f},
    {Page::kGameplay, "Destiny", "starting_weapon", "Destiny Mode: starting weapon",
     "The weapon a new officer sets out with, first grade, with the moves that belong to it. It takes the place of the one you pick "
                          "when you create the officer; the figure there still holds the picked one. Officers already under way keep "
                          "what they have. Weapons found later are of any kind.",
     Type::kChoice, 3, 0, 4, 1, "Picked in the game\0Cao Cao: Broad Sword\0Lu Bu: Halberd\0Meng Huo: Nanman Gauntlet\0Sun Shang Xiang: Chakram\0"},
    {Page::kGameplay, "Destiny", "promotion_own_weapon", "Destiny Mode: own weapon at promotions",
     "A promotion brings a better weapon of the type your officer has equipped. Off: of your commander's type, as "
     "the game has it. With one of the three plain weapons equipped it is always your commander's, since those have "
     "no better grades.", Type::kToggle, 0, 0, 1, 1},
};

}  // namespace

// Called by device_test before DirectInput starts.
extern "C" __declspec(dllexport) void MenuDemo() {
  for (Setting& s : g_demo) dw5::settings::Register(s);
}
