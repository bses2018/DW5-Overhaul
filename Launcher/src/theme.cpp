#include "theme.h"

#include <imgui_internal.h>

#include <algorithm>
#include <cfloat>
#include <cmath>
#include <vector>

#include "tool.h"

namespace theme {
namespace {
float g_scale = 1;
ImFont *g_body = nullptr, *g_entry = nullptr, *g_title = nullptr;
ID3D11ShaderResourceView *g_ground = nullptr, *g_clouds = nullptr;

struct Rgb {
  float r, g, b;
};
Rgb Light(uint32_t c) { return {static_cast<float>(c >> 16 & 255), static_cast<float>(c >> 8 & 255), static_cast<float>(c & 255)}; }
Rgb Mix(Rgb a, Rgb b, float t) {
  t = std::clamp(t, 0.f, 1.f);
  return {a.r + (b.r - a.r) * t, a.g + (b.g - a.g) * t, a.b + (b.b - a.b) * t};
}
float Grain(int x, int y, uint32_t seed) {
  uint32_t h = static_cast<uint32_t>(x) * 374761393u + static_cast<uint32_t>(y) * 668265263u + seed * 2246822519u;
  h = (h ^ (h >> 13)) * 1274126177u;
  return static_cast<float>((h ^ (h >> 16)) & 0xFFFF) / 65535.f;
}
float Smooth(float x, float y, uint32_t seed) {
  const int ix = static_cast<int>(std::floor(x)), iy = static_cast<int>(std::floor(y));
  float fx = x - ix, fy = y - iy;
  fx = fx * fx * (3 - 2 * fx), fy = fy * fy * (3 - 2 * fy);
  const float a = Grain(ix, iy, seed), b = Grain(ix + 1, iy, seed), c = Grain(ix, iy + 1, seed), d = Grain(ix + 1, iy + 1, seed);
  return a + (b - a) * fx + (c - a + (a - b - c + d) * fx) * fy;
}
float Layers(float x, float y, int n, uint32_t seed) {
  float sum = 0, weight = 0.5f, all = 0;
  for (int i = 0; i < n; ++i, x *= 2, y *= 2, weight *= 0.55f) sum += Smooth(x, y, seed + i) * weight, all += weight;
  return sum / all;
}

template <typename F>
ID3D11ShaderResourceView* Paint(ID3D11Device* dev, int w, int h, F colour) {
  std::vector<uint32_t> px(static_cast<size_t>(w) * h);
  for (int y = 0; y < h; ++y)
    for (int x = 0; x < w; ++x) {
      const Rgb c = colour(static_cast<float>(x) / w, static_cast<float>(y) / h);
      const auto byte = [](float v) { return static_cast<uint32_t>(std::clamp(v, 0.f, 255.f)); };
      px[static_cast<size_t>(y) * w + x] = 0xFF000000 | byte(c.b) << 16 | byte(c.g) << 8 | byte(c.r);
    }
  D3D11_TEXTURE2D_DESC d{static_cast<UINT>(w), static_cast<UINT>(h), 1, 1, DXGI_FORMAT_R8G8B8A8_UNORM, {1, 0}, D3D11_USAGE_IMMUTABLE, D3D11_BIND_SHADER_RESOURCE, 0, 0};
  const D3D11_SUBRESOURCE_DATA data{px.data(), static_cast<UINT>(w) * 4, 0};
  ID3D11Texture2D* t = nullptr;
  ID3D11ShaderResourceView* v = nullptr;
  if (SUCCEEDED(dev->CreateTexture2D(&d, &data, &t))) {
    dev->CreateShaderResourceView(t, nullptr, &v);
    t->Release();
  }
  return v;
}
ImTextureRef Picture(ID3D11ShaderResourceView* v) { return ImTextureRef(static_cast<ImTextureID>(reinterpret_cast<intptr_t>(v))); }

ImFont* LoadFont(std::initializer_list<const wchar_t*> files, const ImFontConfig* config = nullptr) {
  wchar_t dir[MAX_PATH] = {};
  GetWindowsDirectoryW(dir, MAX_PATH);
  for (const wchar_t* f : files) {
    const std::wstring w = std::wstring(dir) + L"\\Fonts\\" + f;
    if (GetFileAttributesW(w.c_str()) == INVALID_FILE_ATTRIBUTES) continue;
    if (ImFont* font = ImGui::GetIO().Fonts->AddFontFromFileTTF(Utf8(w).c_str(), kFont, config)) return font;
  }
  return nullptr;
}

void Ring(ImDrawList* dl, ImFont* f, float size, ImVec2 p, const char* text, ImU32 col, float r) {
  for (int i = 0; i < 8; ++i) {
    const float t = i * 0.785398f;
    dl->AddText(f, size, ImVec2(p.x + std::cos(t) * r, p.y + std::sin(t) * r), col, text);
  }
}

void Slanted(ImDrawList* dl, ImVec2 a, ImVec2 b, float slant, ImU32 left, ImU32 right) {
  const ImVec2 uv = dl->_Data->TexUvWhitePixel;
  dl->PrimReserve(6, 4);
  const auto i = static_cast<ImDrawIdx>(dl->_VtxCurrentIdx);
  for (const int n : {0, 1, 2, 0, 2, 3}) dl->PrimWriteIdx(static_cast<ImDrawIdx>(i + n));
  dl->PrimWriteVtx(ImVec2(a.x + slant, a.y), uv, left);
  dl->PrimWriteVtx(ImVec2(b.x + slant, a.y), uv, right);
  dl->PrimWriteVtx(b, uv, right);
  dl->PrimWriteVtx(ImVec2(a.x, b.y), uv, left);
}

// state: 0 dull metal, 1 hovered, 2 gold
void Plate(ImDrawList* dl, ImVec2 a, ImVec2 b, int state, int alpha = 255) {
  const float slant = (b.y - a.y) * 0.3f, edge = std::max(2.f, std::round(3 * g_scale)), y = b.y - edge;
  const float at_edge = slant * edge / (b.y - a.y);
  const auto dim = [&](int v) { return v * alpha / 255; };
  Slanted(dl, ImVec2(a.x, y), ImVec2(b.x - slant, b.y), at_edge, Col(kPlateEdge, alpha), Col(kPlateEdge, dim(190)));
  const ImU32 l = state == 2 ? Col(kPlate, alpha) : state ? Col(kPlateLow, alpha) : Col(0x8C7D68, dim(235));
  const ImU32 r = state == 2 ? Col(kPlateHi, alpha) : state ? Col(kPlate, alpha) : Col(0x6B5E50, dim(215));
  Slanted(dl, ImVec2(a.x + at_edge, a.y), ImVec2(b.x - slant + at_edge, y), slant - at_edge, l, r);
  const float t = std::max(1.f, std::round(g_scale));
  dl->AddRectFilled(ImVec2(a.x + slant, a.y), ImVec2(b.x, a.y + t), Col(0xFFF6DA, dim(state == 2 ? 230 : 90)));
}

struct Pressed {
  bool pressed, hovered, held;
  ImVec2 a, b;
};
Pressed Area(const char* id, ImVec2 size, bool enabled) {
  Pressed p{};
  p.a = ImGui::GetCursorScreenPos();
  p.b = ImVec2(p.a.x + size.x, p.a.y + size.y);
  ImGui::BeginDisabled(!enabled);
  p.pressed = ImGui::InvisibleButton(id, size, ImGuiButtonFlags_EnableNav);
  ImGui::EndDisabled();
  p.hovered = enabled && (ImGui::IsItemHovered() || (ImGui::IsItemFocused() && GImGui->NavCursorVisible));
  p.held = enabled && ImGui::IsItemActive();
  if (p.hovered) ImGui::SetMouseCursor(ImGuiMouseCursor_Hand);
  return p;
}
const char* End(const char* label) { return ImGui::FindRenderedTextEnd(label); }
}  // namespace

ImU32 Col(uint32_t rgb, int a) { return IM_COL32((rgb >> 16) & 255, (rgb >> 8) & 255, rgb & 255, a); }
ImVec4 V(uint32_t rgb, float a) { return ImVec4(((rgb >> 16) & 255) / 255.f, ((rgb >> 8) & 255) / 255.f, (rgb & 255) / 255.f, a); }
float S(float x) { return x * g_scale; }

void LoadFonts() {
  // Behind each the Chinese glyphs of Windows, for folder names.
  const auto chinese = [] {
    ImFontConfig c;
    c.MergeMode = true;
    LoadFont({L"msjh.ttc", L"msyh.ttc", L"mingliu.ttc", L"simsun.ttc"}, &c);
  };
  g_body = LoadFont({L"seguisb.ttf", L"segoeui.ttf"});
  if (!g_body) g_body = ImGui::GetIO().Fonts->AddFontDefault();
  chinese();
  g_entry = LoadFont({L"palab.ttf", L"georgiab.ttf"});
  if (!g_entry) g_entry = g_body;
  else chinese();
  g_title = LoadFont({L"Candarab.ttf", L"trebucbd.ttf"});
  if (!g_title) g_title = g_body;
  else if (ImFont* figures = g_title) {  // Candara's figures hang below the line: they come from Trebuchet
    static const ImWchar kDigits[] = {'0', '9', 0};
    figures->Sources[0]->GlyphExcludeRanges = kDigits;
    ImFontConfig c;
    c.MergeMode = true;
    LoadFont({L"trebucbd.ttf"}, &c);
  }
}

void SetScale(float scale) {
  g_scale = scale;
  ImGuiStyle& s = ImGui::GetStyle();
  s = ImGuiStyle();
  ImGui::StyleColorsDark(&s);
  s.FontSizeBase = kFont;
  s.FrameRounding = s.GrabRounding = s.ScrollbarRounding = 1;
  s.WindowBorderSize = s.ChildBorderSize = 0;
  s.WindowPadding = ImVec2(18, 14);
  s.FramePadding = ImVec2(10, 5);
  s.ItemSpacing = ImVec2(10, 8);
  s.ScrollbarSize = 11;
  s.GrabMinSize = 12;
  s.ScaleAllSizes(scale);
  s.PopupBorderSize = s.FrameBorderSize = std::max(1.f, std::round(1.5f * scale));
  s.FontScaleMain = scale;
  ImVec4* c = s.Colors;
  c[ImGuiCol_Text] = V(kCream);
  c[ImGuiCol_TextDisabled] = V(kDim);
  c[ImGuiCol_WindowBg] = c[ImGuiCol_ChildBg] = V(0, 0);
  c[ImGuiCol_PopupBg] = V(kParchment, 0.99f);
  c[ImGuiCol_Border] = V(kFrame);
  c[ImGuiCol_FrameBg] = V(kParchment);
  c[ImGuiCol_FrameBgHovered] = c[ImGuiCol_FrameBgActive] = V(kParchmentHi);
  c[ImGuiCol_CheckMark] = V(kInk);
  c[ImGuiCol_CheckboxSelectedBg] = V(kPlate);
  c[ImGuiCol_Button] = V(kPlate, 0.92f);
  c[ImGuiCol_ButtonHovered] = c[ImGuiCol_ButtonActive] = V(kPlateHi);
  c[ImGuiCol_HeaderHovered] = c[ImGuiCol_HeaderActive] = V(kPlateHi);
  c[ImGuiCol_Header] = V(kPlate);
  c[ImGuiCol_ScrollbarBg] = V(0, 0.3f);
  c[ImGuiCol_ScrollbarGrab] = V(0x9C8420);
  c[ImGuiCol_ScrollbarGrabHovered] = c[ImGuiCol_ScrollbarGrabActive] = V(0xC9AC32);
  c[ImGuiCol_NavCursor] = V(kSelect);
  c[ImGuiCol_ModalWindowDimBg] = V(0x0C0906, 0.62f);
}

bool MakeBackdrops(ID3D11Device* dev) {
  g_ground = Paint(dev, 768, 768, [](float x, float y) {
    const float depth = 0.35f + y, streak = Layers(x * 9 / depth, y * 34 / depth, 4, 7), pebble = Grain(static_cast<int>(x * 768), static_cast<int>(y * 768), 3);
    const Rgb c = Mix(Light(kGround), Light(kGroundLow), 0.12f + 0.62f * y);
    const float k = 0.62f + 0.72f * streak + 0.09f * (pebble - 0.5f);
    return Rgb{c.r * k, c.g * k, c.b * k};
  });
  g_clouds = Paint(dev, 1024, 128, [](float x, float y) {
    const float puff = Layers(x * 8 + Layers(x * 5, y * 2, 2, 40), y * 3, 5, 21);
    Rgb c = Mix(Light(kCloudLow), Light(kCloudHi), (puff - 0.22f) * 1.75f);
    const float dx = (x - 0.05f) * 8, dy = y - 0.52f, far_ = std::sqrt(dx * dx + dy * dy), turn = std::atan2(dy, dx);
    float arm = std::fmod(far_ * 5.2f - turn / 6.2831853f + 8, 1.f);
    arm = std::fabs(arm - 0.5f) * 2;
    const float ink = std::clamp((arm - 0.4f) * 2.6f, 0.f, 1.f) * std::clamp(1.25f - far_ * 2.3f, 0.f, 1.f);
    c = Mix(c, Light(0x4C4839), ink * 0.8f);
    return Mix(c, Light(kCloud), 0.25f + 0.2f * y);
  });
  return g_ground && g_clouds;
}

void DropBackdrops() {
  for (ID3D11ShaderResourceView** v : {&g_ground, &g_clouds}) {
    if (*v) (*v)->Release();
    *v = nullptr;
  }
}

void DrawGround(ImDrawList* dl, ImVec2 a, ImVec2 b) { dl->AddImage(Picture(g_ground), a, b); }
void DrawSky(ImDrawList* dl, ImVec2 a, ImVec2 b) {
  const float part = std::min(1.f, (b.y - a.y) / (b.x - a.x) * 8);  // the clouds keep their shape
  dl->AddImage(Picture(g_clouds), a, b, ImVec2(0, 0.52f * (1 - part)), ImVec2(1, 0.52f * (1 - part) + part));
}

void Hairline(ImDrawList* dl, float x0, float x1, float y, int alpha) {
  y = std::floor(y);
  const float h = std::max(1.f, std::round(g_scale)), m = std::floor(x0 + (x1 - x0) * 0.55f);
  dl->AddRectFilled(ImVec2(x0, y), ImVec2(m, y + h), Col(kLine, alpha));
  dl->AddRectFilledMultiColor(ImVec2(m, y), ImVec2(x1, y + h), Col(kLine, alpha), Col(kLine, 0), Col(kLine, 0), Col(kLine, alpha));
}

void Parchment(ImDrawList* dl, ImVec2 a, ImVec2 b) {
  const float t = std::max(1.f, std::round(2 * g_scale));
  dl->AddRectFilled(ImVec2(a.x + 2 * t, a.y + 2 * t), ImVec2(b.x + 1.5f * t, b.y + 1.5f * t), Col(0, 70));
  dl->AddRectFilledMultiColor(a, b, Col(kParchmentHi), Col(kParchment), Col(kParchment), Col(kParchmentHi));
  dl->AddRect(a, b, Col(kFrame), 0, t);
  dl->AddRect(ImVec2(a.x + t, a.y + t), ImVec2(b.x - t, b.y - t), Col(kFrameHi, 200), 0, std::max(1.f, t * 0.5f));
}

void DrawMark(ImDrawList* dl, ImVec2 c, float r, Mark m) {
  const uint32_t colour = m == Mark::kGood ? kGood : m == Mark::kWarn ? kWarn : m == Mark::kBad ? kBad : kDim;
  const float t = std::max(1.5f, r * 0.28f);
  dl->AddCircleFilled(c, r, Col(0x17120D, 190));
  dl->AddCircle(c, r, Col(colour, m == Mark::kNone ? 150 : 255), 0, std::max(1.f, r * 0.16f));
  if (m == Mark::kGood) {
    const ImVec2 p[] = {{c.x - r * 0.45f, c.y + r * 0.02f}, {c.x - r * 0.12f, c.y + r * 0.38f}, {c.x + r * 0.48f, c.y - r * 0.36f}};
    dl->AddPolyline(p, 3, Col(colour), t);
  } else if (m == Mark::kWarn) {
    dl->AddLine(ImVec2(c.x, c.y - r * 0.52f), ImVec2(c.x, c.y + r * 0.12f), Col(colour), t);
    dl->AddCircleFilled(ImVec2(c.x, c.y + r * 0.45f), t * 0.6f, Col(colour));
  } else if (m == Mark::kBad) {
    const float k = r * 0.36f;
    dl->AddLine(ImVec2(c.x - k, c.y - k), ImVec2(c.x + k, c.y + k), Col(colour), t);
    dl->AddLine(ImVec2(c.x - k, c.y + k), ImVec2(c.x + k, c.y - k), Col(colour), t);
  } else {
    dl->AddCircleFilled(c, t * 0.6f, Col(colour, 170));
  }
}

ImVec2 TitleSize(const char* text, float size) {
  ImGui::PushFont(g_title, size);
  const ImVec2 v = ImGui::CalcTextSize(text);
  ImGui::PopFont();
  return v;
}

void TitleAt(ImDrawList* dl, ImVec2 p, const char* text, float size) {
  ImGui::PushFont(g_title, size);
  ImFont* f = ImGui::GetFont();
  const float px = ImGui::GetFontSize();
  Ring(dl, f, px, p, text, Col(0xEFEBDC, 40), 4.5f * g_scale);
  Ring(dl, f, px, p, text, Col(0xF6F2E4, 110), 2.4f * g_scale);
  const int from = dl->VtxBuffer.Size;
  for (int i = 0; i < 2; ++i) dl->AddText(f, px, ImVec2(p.x + i * std::max(0.6f, 0.8f * g_scale), p.y), Col(0xFFFFFF), text);
  ImGui::ShadeVertsLinearColorGradientKeepAlpha(dl, from, dl->VtxBuffer.Size, ImVec2(p.x, p.y + px * 0.25f), ImVec2(p.x, p.y + px * 0.85f), Col(0x120D09), Col(0x7A4A17));
  ImGui::PopFont();
}

ImVec2 SerifSize(const char* text, float size) {
  ImGui::PushFont(g_entry, size);
  const ImVec2 v = ImGui::CalcTextSize(text);
  ImGui::PopFont();
  return v;
}

void SerifAt(ImDrawList* dl, ImVec2 p, const char* text, float size, ImU32 colour, ImU32 ring) {
  ImGui::PushFont(g_entry, size);
  p = ImVec2(std::floor(p.x), std::floor(p.y));
  Ring(dl, ImGui::GetFont(), ImGui::GetFontSize(), p, text, ring, std::max(1.f, 1.4f * g_scale));
  dl->AddText(p, colour, text);
  ImGui::PopFont();
}

void Heading(const char* text) {
  const ImVec2 sz = SerifSize(text, kFont * 1.12f);
  SerifAt(ImGui::GetWindowDrawList(), ImGui::GetCursorScreenPos(), text, kFont * 1.12f, Col(kGold), Col(0x2A1703, 210));
  ImGui::Dummy(sz);
}

void Text(const std::string& s, uint32_t colour) {
  ImGui::PushStyleColor(ImGuiCol_Text, V(colour));
  ImGui::PushTextWrapPos(0);
  ImGui::TextUnformatted(s.c_str());
  ImGui::PopTextWrapPos();
  ImGui::PopStyleColor();
}
void Dim(const std::string& s) { Text(s, 0xD8D2C6); }
void Small(const std::string& s, uint32_t colour) {
  ImGui::PushFont(nullptr, kFont * 0.86f);
  Text(s, colour);
  ImGui::PopFont();
}

bool Button(const char* label, bool primary, float width, bool enabled) {
  const ImVec2 sz = ImGui::CalcTextSize(label, End(label));
  const float h = std::floor(ImGui::GetFrameHeight() * 1.12f), w = width > 0 ? width : std::floor(sz.x + h * 1.35f);
  const Pressed p = Area(label, ImVec2(w, h), enabled);
  ImDrawList* dl = ImGui::GetWindowDrawList();
  Plate(dl, p.a, p.b, primary || p.held ? 2 : p.hovered ? 1 : 0, enabled ? 255 : 95);
  if (primary && p.hovered) dl->AddRectFilled(ImVec2(p.a.x + h * 0.3f, p.a.y), ImVec2(p.b.x - h * 0.3f, p.b.y - S(3)), Col(0xFFFFFF, 40));
  const bool ink = primary || p.held || p.hovered;
  dl->AddText(ImVec2(std::floor(p.a.x + (w - sz.x) * 0.5f), std::floor(p.a.y + (h - S(3) - sz.y) * 0.5f)), Col(ink ? kInk : kCream, enabled ? 255 : 120), label, End(label));
  return p.pressed;
}

bool BigButton(const char* label, const char* below, ImVec2 size, bool enabled) {
  const Pressed p = Area(label, size, enabled);
  ImDrawList* dl = ImGui::GetWindowDrawList();
  Plate(dl, p.a, p.b, enabled ? 2 : 0, enabled ? 255 : 150);
  if (p.hovered) dl->AddRectFilled(ImVec2(p.a.x + size.y * 0.3f, p.a.y), ImVec2(p.b.x - size.y * 0.3f, p.b.y - S(3)), Col(0xFFFFFF, 45));
  const ImVec2 sz = TitleSize(label, kFont * 1.9f);
  const float low = below && *below ? S(9) : 0;
  const ImVec2 at(std::floor(p.a.x + (size.x - sz.x) * 0.5f), std::floor(p.a.y + (size.y - sz.y) * 0.5f - low - S(1)));
  if (enabled) TitleAt(dl, at, label, kFont * 1.9f);
  else {
    ImGui::PushFont(g_title, kFont * 1.9f);
    dl->AddText(at, Col(0x2A221A), label);
    ImGui::PopFont();
  }
  if (low > 0) {
    ImGui::PushFont(nullptr, kFont * 0.84f);
    const std::string cut = Fit(below, size.x - size.y * 0.7f, false);
    dl->AddText(ImVec2(std::floor(p.a.x + (size.x - ImGui::CalcTextSize(cut.c_str()).x) * 0.5f), std::floor(at.y + sz.y - S(3))), Col(enabled ? kSoftInk : 0x2A221A), cut.c_str());
    ImGui::PopFont();
  }
  return p.pressed;
}

bool NavPlate(const char* label, bool here, Mark badge, float width) {
  const float h = std::floor(S(40));
  const Pressed p = Area(label, ImVec2(width, h), true);
  ImDrawList* dl = ImGui::GetWindowDrawList();
  Plate(dl, p.a, p.b, here ? 2 : p.hovered ? 1 : 0, here || p.hovered ? 255 : 225);
  const ImVec2 sz = SerifSize(label, kFont * 1.12f);
  const ImVec2 at(p.a.x + h * 0.5f, p.a.y + (h - S(3) - sz.y) * 0.5f);
  if (here || p.hovered) SerifAt(dl, at, label, kFont * 1.12f, Col(kInk), Col(0xFFF6DA, 60));
  else SerifAt(dl, at, label, kFont * 1.12f, Col(kCream), Col(0x2A1F14, 200));
  if (badge != Mark::kNone) DrawMark(dl, ImVec2(p.b.x - h * 0.55f, p.a.y + (h - S(3)) * 0.5f), S(8), badge);
  return p.pressed;
}

void Gauge(float part, const std::string& text, float height) {
  const float w = ImGui::GetContentRegionAvail().x, h = height > 0 ? height : ImGui::GetFrameHeight(), t = std::max(1.f, std::round(1.5f * g_scale));
  const ImVec2 a = ImGui::GetCursorScreenPos(), b(a.x + w, a.y + h);
  ImDrawList* dl = ImGui::GetWindowDrawList();
  dl->AddRectFilled(a, b, Col(0x4A443E, 245));
  dl->AddRectFilledMultiColor(a, ImVec2(b.x, a.y + h * 0.4f), Col(0, 90), Col(0, 90), Col(0, 0), Col(0, 0));
  float x0 = a.x + t, x1 = std::floor(a.x + t + (w - 2 * t) * std::clamp(part, 0.f, 1.f));
  if (part < 0) {
    const float at = 0.5f - 0.5f * std::cos(static_cast<float>(ImGui::GetTime()) * 2);
    x0 = a.x + t + (w - 2 * t) * 0.75f * at, x1 = x0 + (w - 2 * t) * 0.25f;
  }
  if (x1 > x0 + t) {
    dl->AddRectFilledMultiColor(ImVec2(x0, a.y + t), ImVec2(x1, b.y - t), Col(0x1F5E58), Col(kGauge), Col(kGauge), Col(0x1F5E58));
    dl->AddRectFilledMultiColor(ImVec2(x0, a.y + t), ImVec2(x1, a.y + h * 0.42f), Col(kGaugeHi, 150), Col(kGaugeHi, 190), Col(kGaugeHi, 0), Col(kGaugeHi, 0));
    if (part >= 0) dl->AddRectFilled(ImVec2(x1 - t, a.y + t), ImVec2(x1 + t, b.y - t), Col(kCream));
  }
  dl->AddRect(a, b, Col(0xC9C4B4, 230), 0, t);
  if (!text.empty()) {
    const std::string cut = Fit(text, w - S(16), false);
    const ImVec2 sz = ImGui::CalcTextSize(cut.c_str());
    ImVec2 at(std::floor(a.x + (w - sz.x) * 0.5f), std::floor(a.y + (h - sz.y) * 0.5f));
    if (part >= 0 && x1 + S(5) > at.x && x1 - S(5) < at.x + sz.x)  // beside the mark, not under it
      at.x = std::floor(x1 + S(6) + sz.x < b.x ? x1 + S(6) : x1 - S(6) - sz.x);
    dl->AddText(ImVec2(at.x + 1, at.y + 1), Col(0, 170), cut.c_str());
    dl->AddText(at, Col(kCream), cut.c_str());
  }
  ImGui::Dummy(ImVec2(w, h));
}

void BeginCard(const char* id, const char* title, float width, float height) {
  ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(S(18), S(12)));
  ImGui::BeginChild(id, ImVec2(width, height), ImGuiChildFlags_AlwaysUseWindowPadding | (height > 0 ? 0 : ImGuiChildFlags_AutoResizeY),
                    height > 0 ? 0 : ImGuiWindowFlags_NoScrollbar | ImGuiWindowFlags_NoScrollWithMouse);
  ImGui::PopStyleVar();
  const ImVec2 a = ImGui::GetWindowPos(), b(a.x + ImGui::GetWindowWidth(), a.y + ImGui::GetWindowHeight());
  ImDrawList* dl = ImGui::GetWindowDrawList();
  dl->PushClipRect(a, b);
  dl->AddRectFilledMultiColor(a, b, Col(0x17120D, 190), Col(0x17120D, 135), Col(0x17120D, 135), Col(0x17120D, 190));
  const float t = std::max(1.f, std::round(g_scale));
  dl->AddRectFilled(a, ImVec2(a.x + 3 * t, b.y), Col(kPlateLow));
  Hairline(dl, a.x, b.x, a.y, 120);
  dl->PopClipRect();
  if (title) {
    Heading(title);
    const ImVec2 p = ImGui::GetCursorScreenPos();
    Hairline(dl, p.x, p.x + ImGui::GetContentRegionAvail().x, p.y - S(3), 90);
    ImGui::Dummy(ImVec2(0, S(2)));
  }
}
void EndCard() { ImGui::EndChild(); }

void MarkedLine(Mark m, const std::string& title, const std::string& text) {
  const ImVec2 p = ImGui::GetCursorScreenPos();
  const float r = S(8.5f), h = ImGui::GetTextLineHeight();
  DrawMark(ImGui::GetWindowDrawList(), ImVec2(p.x + r, p.y + h * 0.54f), r, m);
  ImGui::Indent(r * 2 + S(11));
  Text(title);
  if (!text.empty()) {
    ImGui::SetCursorPosY(ImGui::GetCursorPosY() - S(6));
    Small(text, m == Mark::kBad ? kBad : m == Mark::kWarn ? kWarn : 0xCFC7B8);
  }
  ImGui::Unindent(r * 2 + S(11));
}

std::string Fit(const std::string& s, float room, bool keep_end) {
  if (ImGui::CalcTextSize(s.c_str()).x <= room) return s;
  size_t lo = 0, hi = s.size();
  const auto cut = [&](size_t n) {  // n bytes stay, never half a character
    if (keep_end) {
      size_t at = s.size() - n;
      while (at < s.size() && (s[at] & 0xC0) == 0x80) ++at;
      return "..." + s.substr(at);
    }
    while (n && (s[n] & 0xC0) == 0x80) --n;
    return s.substr(0, n) + "...";
  };
  while (lo < hi) {
    const size_t n = (lo + hi + 1) / 2;
    if (ImGui::CalcTextSize(cut(n).c_str()).x <= room) lo = n;
    else hi = n - 1;
  }
  return cut(lo);
}

bool PathRow(const char* id, const char* label, std::string* path, const char* empty, const char* button, float label_w) {
  ImGui::PushID(id);
  const float h = ImGui::GetFrameHeight(), y = ImGui::GetCursorPosY();
  ImGui::AlignTextToFramePadding();
  ImGui::TextUnformatted(label);
  ImGui::SameLine(label_w);
  const float bw = std::floor(ImGui::CalcTextSize(button).x + h * 1.5f), w = ImGui::GetContentRegionAvail().x - bw - S(8);
  const ImVec2 a = ImGui::GetCursorScreenPos(), b(a.x + w, a.y + h);
  ImDrawList* dl = ImGui::GetWindowDrawList();
  dl->AddRectFilled(a, b, Col(path->empty() ? 0x8F8070 : kParchment, path->empty() ? 150 : 255));
  dl->AddRect(a, b, Col(kFrame), 0, std::max(1.f, std::round(1.5f * g_scale)));
  const std::string text = Fit(path->empty() ? empty : *path, w - S(18), true);
  dl->AddText(ImVec2(a.x + S(9), std::floor(a.y + (h - ImGui::GetTextLineHeight()) * 0.5f)), Col(kInk, path->empty() ? 200 : 255), text.c_str());
  ImGui::Dummy(ImVec2(w, h));
  if (!path->empty() && ImGui::IsItemHovered() && text != *path) {
    ImGui::PushStyleColor(ImGuiCol_Text, V(kInk));
    ImGui::SetTooltip("%s", path->c_str());
    ImGui::PopStyleColor();
  }
  ImGui::SameLine(0, S(8));
  ImGui::SetCursorPosY(y - (std::floor(h * 1.12f) - h) * 0.5f);
  const bool pressed = Button(button, false, bw);
  ImGui::PopID();
  return pressed;
}

bool Arrow(const char* id, bool up, bool enabled) {
  const float h = ImGui::GetFrameHeight() * 0.92f;
  const Pressed p = Area(id, ImVec2(h, h), enabled);
  ImDrawList* dl = ImGui::GetWindowDrawList();
  const ImVec2 c((p.a.x + p.b.x) * 0.5f, (p.a.y + p.b.y) * 0.5f);
  dl->AddRectFilled(p.a, p.b, Col(p.hovered ? kPlate : 0x8C7D68, enabled ? 230 : 70), S(1));
  const float r = h * 0.24f, k = up ? -1.f : 1.f;
  const ImU32 ink = Col(p.hovered ? kInk : kCream, enabled ? 255 : 90);
  const ImVec2 tip(c.x, c.y + k * r), l(c.x - r, c.y - k * r * 0.6f), q(c.x + r, c.y - k * r * 0.6f);
  if (up) dl->AddTriangleFilled(tip, q, l, ink);
  else dl->AddTriangleFilled(tip, l, q, ink);
  return p.pressed;
}

bool Link(const char* label) {
  const ImVec2 sz = ImGui::CalcTextSize(label, End(label));
  const Pressed p = Area(label, sz, true);
  ImDrawList* dl = ImGui::GetWindowDrawList();
  dl->AddText(p.a, Col(p.hovered ? kCream : kGold), label, End(label));
  dl->AddLine(ImVec2(p.a.x, p.b.y), ImVec2(p.b.x, p.b.y), Col(p.hovered ? kCream : kGold, 150), std::max(1.f, std::round(g_scale)));
  return p.pressed;
}

bool Toggle(const char* id, bool* on) { return ImGui::Checkbox(id, on); }

void Badge(const char* text, uint32_t colour) {
  ImGui::PushFont(nullptr, kFont * 0.8f);
  const ImVec2 sz = ImGui::CalcTextSize(text), a = ImGui::GetCursorScreenPos();
  const float pad = S(7);
  ImDrawList* dl = ImGui::GetWindowDrawList();
  const ImVec2 b(a.x + sz.x + 2 * pad, a.y + sz.y + S(4));
  dl->AddRectFilled(a, b, Col(0x17120D, 170), S(2));
  dl->AddRect(a, b, Col(colour, 200), S(2), std::max(1.f, std::round(g_scale)));
  dl->AddText(ImVec2(a.x + pad, a.y + S(2)), Col(colour), text);
  ImGui::Dummy(ImVec2(b.x - a.x, b.y - a.y));
  ImGui::PopFont();
}

bool SettingGauge(const char* id, float* v, float min, float max, const std::string& text) {
  const float w = ImGui::CalcItemWidth(), h = ImGui::GetFrameHeight(), t = std::max(1.f, std::round(1.5f * g_scale));
  const ImVec2 a = ImGui::GetCursorScreenPos(), b(a.x + w, a.y + h);
  const float x = std::floor(a.x + t + (w - 2 * t) * (max > min ? std::clamp((*v - min) / (max - min), 0.f, 1.f) : 0));
  ImDrawList* dl = ImGui::GetWindowDrawList();
  dl->AddRectFilled(a, b, Col(0x4A443E, 245));
  dl->AddRectFilledMultiColor(a, ImVec2(b.x, a.y + h * 0.4f), Col(0, 90), Col(0, 90), Col(0, 0), Col(0, 0));
  if (x > a.x + t) {
    dl->AddRectFilledMultiColor(ImVec2(a.x + t, a.y + t), ImVec2(x, b.y - t), Col(0x1F5E58), Col(kGauge), Col(kGauge), Col(0x1F5E58));
    dl->AddRectFilledMultiColor(ImVec2(a.x + t, a.y + t), ImVec2(x, a.y + h * 0.42f), Col(kGaugeHi, 150), Col(kGaugeHi, 190), Col(kGaugeHi, 0), Col(kGaugeHi, 0));
  }
  const float mark = std::clamp(x, a.x + 2 * t, b.x - 2 * t);  // seen at both ends, too
  dl->AddRectFilled(ImVec2(mark - t, a.y + t), ImVec2(mark + t, b.y - t), Col(kCream));
  dl->AddRect(a, b, Col(0xC9C4B4, 230), 0, t);
  const ImVec2 sz = ImGui::CalcTextSize(text.c_str());
  const float gap = S(3);
  float at = std::floor((a.x + b.x - sz.x) * 0.5f);
  if (x + t + gap > at && x - t - gap < at + sz.x) at = std::floor(x + t + gap + sz.x < b.x ? x + t + gap : x - t - gap - sz.x);
  dl->AddText(ImVec2(at, std::floor(a.y + (h - sz.y) * 0.5f)), Col(kCream), text.c_str());
  for (const ImGuiCol c : {ImGuiCol_Text, ImGuiCol_FrameBg, ImGuiCol_FrameBgHovered, ImGuiCol_FrameBgActive, ImGuiCol_SliderGrab, ImGuiCol_SliderGrabActive, ImGuiCol_Border})
    ImGui::PushStyleColor(c, V(0, 0));
  const bool moved = ImGui::SliderFloat(id, v, min, max, "%.3f", ImGuiSliderFlags_AlwaysClamp | ImGuiSliderFlags_NoInput);
  ImGui::PopStyleColor(7);
  return moved;
}

bool GroupBar(const char* name, bool open, const std::string& summary) {
  const float w = ImGui::GetContentRegionAvail().x, h = std::floor(ImGui::GetFrameHeight() * 1.15f), t = std::max(1.f, std::round(g_scale));
  const Pressed p = Area(name, ImVec2(w, h), true);
  ImDrawList* dl = ImGui::GetWindowDrawList();
  dl->AddRectFilledMultiColor(p.a, p.b, Col(0x17120D, p.hovered ? 120 : 185), Col(0x17120D, 70), Col(0x17120D, 70), Col(0x17120D, p.hovered ? 120 : 185));
  dl->AddRectFilled(p.a, ImVec2(p.a.x + 3 * t, p.b.y), Col(p.hovered ? kPlateHi : kPlateLow));
  Hairline(dl, p.a.x, p.b.x, p.b.y - t, 170);
  const ImVec2 c(p.a.x + h * 0.62f, p.a.y + h * 0.5f);
  const float r = h * 0.2f;
  const ImU32 gold = Col(p.hovered ? kCream : kGold);
  if (open) dl->AddTriangleFilled(ImVec2(c.x - 0.95f * r, c.y - 0.7f * r), ImVec2(c.x + 0.95f * r, c.y - 0.7f * r), ImVec2(c.x, c.y + r), gold);
  else dl->AddTriangleFilled(ImVec2(c.x - 0.7f * r, c.y - 0.95f * r), ImVec2(c.x + r, c.y), ImVec2(c.x - 0.7f * r, c.y + 0.95f * r), gold);
  const ImVec2 sz = SerifSize(name, kFont * 1.1f);
  SerifAt(dl, ImVec2(p.a.x + h * 1.12f, p.a.y + (h - sz.y) * 0.5f), name, kFont * 1.1f, gold, Col(0x2A1703, 210));
  if (!open && !summary.empty()) {
    ImGui::PushFont(nullptr, kFont * 0.86f);
    const std::string cut = Fit(summary, w - h * 2 - sz.x, false);
    const ImVec2 ss = ImGui::CalcTextSize(cut.c_str());
    dl->AddText(ImVec2(std::floor(p.b.x - h * 0.3f - ss.x), std::floor(p.a.y + (h - ss.y) * 0.5f)), Col(0xD8D2C6), cut.c_str());
    ImGui::PopFont();
  }
  return p.pressed;
}

bool OpenParchment(const char* id) {
  const ImVec2 screen = ImGui::GetMainViewport()->Size;
  ImGui::SetNextWindowPos(ImVec2(screen.x * 0.5f, screen.y * 0.48f), ImGuiCond_Always, ImVec2(0.5f, 0.5f));
  ImGui::SetNextWindowSize(ImVec2(std::min(S(560), screen.x - S(40)), 0));
  ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(S(24), S(20)));
  ImGui::PushStyleColor(ImGuiCol_PopupBg, V(0, 0));
  ImGui::PushStyleVar(ImGuiStyleVar_PopupBorderSize, 0);
  const bool open = ImGui::BeginPopupModal(id, nullptr, ImGuiWindowFlags_NoTitleBar | ImGuiWindowFlags_NoResize | ImGuiWindowFlags_NoMove | ImGuiWindowFlags_AlwaysAutoResize);
  ImGui::PopStyleVar(2);
  ImGui::PopStyleColor();
  if (open) {
    const ImVec2 a = ImGui::GetWindowPos(), b(a.x + ImGui::GetWindowWidth(), a.y + ImGui::GetWindowHeight());
    ImDrawList* dl = ImGui::GetWindowDrawList();
    dl->PushClipRectFullScreen();
    Parchment(dl, a, b);
    dl->PopClipRect();
    ImGui::PushStyleColor(ImGuiCol_Text, V(kInk));
  }
  return open;
}
void CloseParchment() {
  ImGui::PopStyleColor();
  ImGui::EndPopup();
}

}  // namespace theme
