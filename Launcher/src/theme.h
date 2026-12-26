#pragma once
#include <d3d11.h>
#include <imgui.h>

#include <cstdint>
#include <string>

// The look of the menu in the game (Overhaul\src\menu\overlay.cpp): a clouded sky over bare ground, gold plates, parchment in a
// bronze frame, pale lines that fade out. Everything is painted here; no picture of the game is used.
namespace theme {

constexpr uint32_t kCloud = 0x8F8C78, kCloudHi = 0xC2C0AE, kCloudLow = 0x625E4C, kGround = 0x5D4F43, kGroundLow = 0x2F2721;
constexpr uint32_t kParchment = 0xC9B59E, kParchmentHi = 0xDCCBB4, kFrame = 0x7D4823, kFrameHi = 0xB9885F;
constexpr uint32_t kPlate = 0xF2D08A, kPlateHi = 0xFBE6B6, kPlateLow = 0xB79A62, kPlateEdge = 0x2A2622;
constexpr uint32_t kInk = 0x20160D, kSoftInk = 0x6A4526, kEntry = 0xC6C2BA, kCream = 0xFFF6DC, kDim = 0xB8AFA2, kLine = 0xE4DFD4;
constexpr uint32_t kAmber = 0xE0A92E, kGold = 0xF3D47E, kSelect = 0xD9593A, kAlert = 0xA3290F, kGauge = 0x2F7F78, kGaugeHi = 0x7FC4B8;
constexpr uint32_t kGood = 0x9CCB86, kWarn = 0xF0B65A, kBad = 0xF08A6A;
constexpr float kFont = 17.0f;

enum class Mark { kGood, kWarn, kBad, kNone };

ImU32 Col(uint32_t rgb, int a = 255);
ImVec4 V(uint32_t rgb, float a = 1);
float S(float x);  // in the window's scale

void LoadFonts();
void SetScale(float scale);
bool MakeBackdrops(ID3D11Device* dev);
void DropBackdrops();

void DrawGround(ImDrawList* dl, ImVec2 a, ImVec2 b);
void DrawSky(ImDrawList* dl, ImVec2 a, ImVec2 b);
void Hairline(ImDrawList* dl, float x0, float x1, float y, int alpha);
void Parchment(ImDrawList* dl, ImVec2 a, ImVec2 b);
void DrawMark(ImDrawList* dl, ImVec2 centre, float r, Mark m);
void TitleAt(ImDrawList* dl, ImVec2 p, const char* text, float size);
ImVec2 TitleSize(const char* text, float size);
void SerifAt(ImDrawList* dl, ImVec2 p, const char* text, float size, ImU32 colour, ImU32 ring);
ImVec2 SerifSize(const char* text, float size);

// Widgets
void Heading(const char* text);                      // gold serif
void Text(const std::string& s, uint32_t colour = kCream);
void Dim(const std::string& s);
void Small(const std::string& s, uint32_t colour = kDim);
bool Button(const char* label, bool primary = false, float width = 0, bool enabled = true);
bool BigButton(const char* label, const char* below, ImVec2 size, bool enabled);
bool NavPlate(const char* label, bool here, Mark badge, float width);
void Gauge(float part, const std::string& text, float height = 0);  // part below 0: runs back and forth
void BeginCard(const char* id, const char* title = nullptr, float width = 0, float height = 0);
void EndCard();
void MarkedLine(Mark m, const std::string& title, const std::string& text);
bool PathRow(const char* id, const char* label, std::string* path, const char* empty, const char* button, float label_w);  // true: button pressed
bool Arrow(const char* id, bool up, bool enabled);
bool Link(const char* label);
bool Toggle(const char* id, bool* on);
void Badge(const char* text, uint32_t colour);
std::string Fit(const std::string& s, float room, bool keep_end);  // cut with "..." to what fits
bool SettingGauge(const char* id, float* v, float min, float max, const std::string& text);
bool GroupBar(const char* name, bool open, const std::string& summary);
bool OpenParchment(const char* id);  // a modal question; ends with CloseParchment when true
void CloseParchment();

}  // namespace theme
