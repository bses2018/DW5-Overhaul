// English text for a game whose font code only knows Chinese.
//
// Its text functions skip every single-byte character except digits, and each text
// box has a fixed number of character slots (50 in a speech bubble, 4 on many
// labels). So a stretch of English on one line in one colour is drawn into our own
// sheet as a single picture and handed over as one very wide "character".
// Strings without English letters still go through the game's own functions.
#include "text/english.h"

#include <windows.h>
#include <intrin.h>

#include <algorithm>
#include <cmath>
#include <map>
#include <string>
#include <vector>

#include "core/config.h"
#include "core/hooks.h"
#include "core/log.h"
#include "core/settings.h"
#include "game/display.h"
#include "gfx/atlas.h"
#include "text/font.h"
#include "text/hints.h"
#include "text/labels.h"
#include "text/layout.h"
#include "text/names.h"
#include "text/script.h"
#include "text/strings.h"

namespace dw5::text {
namespace {

// ---- the game's side ---------------------------------------------------------
#pragma pack(push, 1)
struct TextState {       // 0x89DAC0
  int char_w, char_h;    // size of one character on the 512x448 screen
  int16_t indent, gap;   // wrapped lines' extra indent; space between lines
  int left, top, right, bottom;
  int x, y, z;
  int default_colour, colour;
};
#pragma pack(pop)
static_assert(sizeof(TextState) == 0x30);
TextState& State() { return *reinterpret_cast<TextState*>(0x89DAC0); }

using DrawFn = int(__cdecl*)(uint8_t* buf, int type, int max, int pad, const char* str);
using MeasureFn = int(__cdecl*)(const char* str, int limit, int char_w, int* width, int indent);
using BoxFn = void(__cdecl*)(const char* str, int char_w, int char_h, int gap, int* w, int* h);
using CountFn = int(__cdecl*)(const char* str);
using NarrationFn = void(__cdecl*)(int arg, const char* str);
using GlyphFn = uint8_t*(__cdecl*)(uint8_t* buf, int glyph, TextState* st);
DrawFn g_draw = nullptr;
MeasureFn g_measure = nullptr;
BoxFn g_box = nullptr;
CountFn g_count = nullptr;
NarrationFn g_narration = nullptr;
using SceneFn = void(__cdecl*)(const char* str);
SceneFn g_scene_place = nullptr, g_scene_line = nullptr;

const auto GlyphIndex = reinterpret_cast<int(__cdecl*)(int code)>(0x5C1D20);
const auto Quad = reinterpret_cast<void(__cdecl*)(void* buf, uint32_t lo, uint32_t hi, int x, int y, int z, int w, int h, int u,
                                                  int v, int tw, int th, int, int)>(0x5C3930);
const auto QuadEx = reinterpret_cast<void(__cdecl*)(void* buf, uint32_t lo, uint32_t hi, int x, int y, int z, int w, int h,
                                                    int u, int v, int tw, int th, int, int, int, int)>(0x5C39B0);
GlyphFn GlyphDrawer(int type) { return reinterpret_cast<GlyphFn*>(0x699E60)[type]; }
int BlankGlyph() { return *reinterpret_cast<uint16_t*>(0x89F1C4); }

// The game's eight text colours, measured from its font sheets.
const uint32_t kColours[8] = {0xB4AEB4, 0x410000, 0x004400, 0x000041, 0x393800, 0x390039, 0x393839, 0x181418};

// ---- sheets ------------------------------------------------------------------
atlas::Ref g_tex[atlas::kPages];
int g_pages = 0;  // pages usable, -1 = failed

bool Ready() {
  if (g_pages) return g_pages > 0;
  g_pages = -1;
  const auto& cfg = config::Get();
  if (!font::Init(cfg.font.c_str(), cfg.font_size, cfg.font_weight)) {
    LOG("text: cannot create the font '%s'", cfg.font.c_str());
    return false;
  }
  int ok = 0;
  while (ok < atlas::kPages && atlas::Create(ok, atlas::kLog2Units, atlas::kLog2Units, atlas::kScale, &g_tex[ok])) ++ok;
  g_pages = ok ? ok : -1;
  return ok > 0;
}

// ---- picture cache -----------------------------------------------------------
constexpr int kRowsPerPage = atlas::kUnits / font::kCell;
struct Row {
  int used = 0;
  uint32_t last = 0;
  std::vector<std::string> keys;
};
struct Picture {
  int page = 0, row = 0, u = 0, w = 0;
};
std::vector<Row> g_rows;
std::map<std::string, Picture> g_pictures;
uint32_t g_clock = 0;

// units: width to reserve, at least as wide as the text.
const Picture* GetPicture(const std::string& s, int colour, int units) {
  if (units <= 0 || units > atlas::kUnits - 4) return nullptr;
  if (g_rows.empty()) g_rows.resize(static_cast<size_t>(kRowsPerPage) * g_pages);
  ++g_clock;
  std::string key = s;
  key.push_back(static_cast<char>('0' + colour));
  key += std::to_string(units);
  if (auto it = g_pictures.find(key); it != g_pictures.end()) {
    g_rows[it->second.page * kRowsPerPage + it->second.row].last = g_clock;
    return &it->second;
  }
  const int need = units + 2;
  int best = -1, oldest = 0;
  for (int i = 0; i < static_cast<int>(g_rows.size()); ++i) {
    if (g_rows[i].used + need <= atlas::kUnits && (best < 0 || g_rows[i].used > g_rows[best].used)) best = i;
    if (g_rows[i].last < g_rows[oldest].last) oldest = i;
  }
  if (best < 0) {
    best = oldest;
    for (const auto& k : g_rows[best].keys) g_pictures.erase(k);
    g_rows[best] = {};
  }
  Row& row = g_rows[best];
  Picture p{best / kRowsPerPage, best % kRowsPerPage, row.used, units};
  std::vector<uint32_t> argb;
  const int pw = need * atlas::kScale, ph = font::kCell * atlas::kScale;
  font::Render(s, kColours[colour & 7], pw, ph, &argb);
  atlas::Write(p.page, p.u * atlas::kScale, p.row * font::kCell * atlas::kScale, pw, ph, argb.data());
  row.used += need;
  row.last = g_clock;
  row.keys.push_back(key);
  return &(g_pictures[key] = p);
}

// ---- drawing -----------------------------------------------------------------
struct Placed {
  float x, w;  // screen units from the box's left
  int line;
};
std::vector<Placed> g_last;       // what the last English draw put in each slot
std::vector<float> g_last_width;  // and how wide its lines are

// Draws English `cells` wide as one slot; returns its width on screen, 0 if it did not work.
int DrawAscii(void* buf, int type, const std::string& s, float cells, int colour, int x, int y, int z, float char_w, int char_h) {
  // Whole screen units, so the picture is not stretched by rounding.
  const float units = cells * font::kCell;
  const float per = char_w / font::kCell;  // screen units per sheet unit
  const int sw = std::max(1, static_cast<int>(std::ceil(units * per)));
  const int tw = static_cast<int>(std::lround(sw / per));
  const Picture* p = GetPicture(s, colour & 7, std::max(tw, static_cast<int>(std::ceil(units))));
  if (!p) return 0;
  const atlas::Ref t = g_tex[p->page];
  const int v = p->row * font::kCell;
  if (type == 0)
    Quad(buf, t.lo, t.hi, x, y, z, sw, char_h, p->u, v, tw, 23, -1, -1);
  else
    QuadEx(buf, t.lo, t.hi, x, y, z, sw, char_h, p->u, v, tw, 23, 2, 1, -1, -1);
  return sw;
}

// Places where the game itself works out x from the byte length of the text, half a character per
// byte, so that it ends at (kRight) or is centred on (kCentre) a fixed point. English is not that
// wide, so the point is worked out again and the real width used. By return address.
enum class Align { kLeft, kRight, kCentre };
// Return addresses in the pages of Destiny Mode.
constexpr uintptr_t kSkillRank = 0x562193, kOfficerRank = 0x55DEF4, kCampRank = 0x5A4DA5, kObjective = 0x44E74B, kObjectiveTime = 0x44E8A5,
                    kRatedObjective = 0x569266, kArmor = 0x562BEA, kEditorArmor = 0x487A5B, kMotion = 0x488061;

Align AlignOf(uintptr_t caller) {
  static const uintptr_t right[] = {0x452D09, 0x452E34, 0x452ED6, 0x4535AB, 0x453B1F, 0x463537, 0x46ADE6, 0x485E8F,
                                    0x485F13, 0x485F73, 0x5051B8, 0x53F47E, 0x55DEF4, 0x55EA2C, 0x56C322, 0x5793E9,
                                    0x57A283, 0x5A4C07, 0x5A4CC0, 0x5A4DA5, 0x5A4FC2, 0x5A6DF0, 0x5A7000, kSkillRank, kObjectiveTime};
  static const uintptr_t centre[] = {0x463A9C, kMotion, 0x521731, 0x5781C0, 0x58185B, 0x5822B2, 0x58455B, 0x587A71};
  if (std::find(std::begin(right), std::end(right), caller) != std::end(right)) return Align::kRight;
  if (std::find(std::begin(centre), std::end(centre), caller) != std::end(centre)) return Align::kCentre;
  return Align::kLeft;
}

// The Encyclopedia's page of an officer. The game writes the name and the life over the portrait (352 to 480,
// 72 to 221). With a portrait they go under the emblem and under the portrait; without one they stay.
namespace officer_page {
constexpr uintptr_t kName = 0x480612, kYears = 0x4806AA, kLife = 0x480716;  // return addresses
constexpr int kLeft = 276, kNameY = 143, kYearsY = 165, kLifeY = 208, kRight = 482, kBottom = 396;

// All three are parts of one page, whose portrait has its texture at 0x578, or 0.
bool HasPortrait(const uint8_t* buf, int offset) {
  const auto* page = buf - offset;
  return *reinterpret_cast<const uint64_t*>(page + 0x578) != 0;
}

// Returns how many lines there is room for, 0 = as the game has it.
float Place(uintptr_t caller, const uint8_t* buf, TextState& st) {
  if (caller == kName && HasPortrait(buf, 0x640)) {
    st.left = st.x = kLeft;
    st.top = st.y = kNameY;
  } else if (caller == kLife && HasPortrait(buf, 0xC70)) {
    st.left = st.x = kLeft;
    st.right = kRight;
    st.top = st.y = kLifeY;
    return static_cast<float>(kBottom - kLifeY + st.gap) / (st.char_h + st.gap);
  }
  return 0;
}

void(__cdecl* g_digits)(uint8_t* buf, int n, int x, int y, int z, int w, int h, int, const char* str) = nullptr;
void __cdecl Hook_Digits(uint8_t* buf, int n, int x, int y, int z, int w, int h, int kind, const char* str) {
  if (reinterpret_cast<uintptr_t>(_ReturnAddress()) == kYears && HasPortrait(buf, 0x880)) x = kLeft, y = kYearsY;
  g_digits(buf, n, x, y, z, w, h, kind, str);
}
}  // namespace officer_page

settings::Setting g_scale{settings::Page::kGameplay, "text", "scale", "Text scale",
                          "Size of the English text: speech, descriptions, lists and messages. Where a box has no room for larger letters they stay "
                          "as large as fits. The painted words of the menus keep their size. Text already on the screen follows when it is next drawn.",
                          settings::Type::kInt, 100, 75, 125, 5, nullptr, false, nullptr, {0}, nullptr, "%.0f%%"};

Fitted Fit(const char* str, float first, float indent, float room, float char_w, float lines) {
  return text::Fit(str, font::Widths(), g_scale.Float() / 100, first, indent, room, char_w, lines);
}

// How many lines the caller's box is made for, 0 = do not care.
float LinesOf(uintptr_t caller, int max, float room) {
  if (caller == 0x5A5DC8) return 3.2f;  // the talk before a battle in Musou Mode has a little room to spare
  // From 12 on also narrow boxes: what an item or a horse does stands in two lines of eight.
  if (max < 12 || max > 200 || room < 4 || (max < 20 && max <= room)) return 0;
  return std::ceil(max / room - 0.01f);
}

// Room of a short label in characters, where there is more than the text needed in Chinese.
float CellsOf(uintptr_t caller, int max) {
  if (caller == 0x5A6DF0) return 5.0f;  // an officer's rank; its number is moved to the left in labels.cpp
  if (caller == 0x5A7000) return 3.7f;  // a bodyguard's rank
  if (caller == kSkillRank || caller == kOfficerRank || caller == kCampRank || caller == kObjectiveTime) return 6.0f;
  if (caller == kMotion) return 5.5f;  // a list of 120 units, made wider in geometry.py
  if (caller == kObjective) return 7.4f;  // up to its number
  if (caller == kRatedObjective) return 7.2f;
  if (caller == kArmor || caller == kEditorArmor) return 12.0f;
  return static_cast<float>(max);
}

// Where a text that ends at a fixed place ends, in characters from its start. The game makes the start out of the length of
// the Chinese text; two places are fixed.
float EndOf(uintptr_t caller, int bytes) {
  if (caller == kSkillRank) return 2.0f;
  if (caller == kObjectiveTime) return 10.0f;
  return static_cast<float>(bytes / 2);
}

// For finding what is still to be translated: each Chinese text once.
void LogChinese(const char* str, void* caller, const char* where) {
  if (!config::Get().log_text || !str || HasEnglish(str)) return;
  const auto* p = reinterpret_cast<const uint8_t*>(str);
  while (*p && *p < 0xA4) p += *p >= 0x81 && p[1] ? 2 : 1;  // punctuation and full-width signs do not count
  if (!*p) return;
  static std::map<std::string, int> seen;
  if (seen.size() < 2000 && seen[str]++ == 0) LOG("text: still Chinese (%s, from %p): '%.200s'", where, caller, str);
}

int __cdecl Hook_Draw(uint8_t* buf, int type, int max, int pad, const char* str) {
  const int bytes = str ? static_cast<int>(strlen(str)) : 0;  // what the caller counted
  const uintptr_t caller = reinterpret_cast<uintptr_t>(_ReturnAddress());
  str = strings::Expand(str);
  LogChinese(str, _ReturnAddress(), "draw");
  if (!str || type < 0 || type > 1 || !HasEnglish(str) || !Ready()) {
    g_last.clear();
    return g_draw(buf, type, max, pad, str);
  }
  TextState& st = State();
  if (st.char_w <= 0) return g_draw(buf, type, max, pad, str);
  const float page = officer_page::Place(caller, buf, st);
  const float normal = static_cast<float>(st.char_w), first = static_cast<float>(st.x - st.left), room = static_cast<float>(st.right - st.left);
  // A text box holds `max` Chinese characters: smaller letters if English needs more lines than that.
  Fitted f = Fit(str, first, st.indent, room, normal, page > 0 ? page : LinesOf(caller, max, room / normal));
  // A short label has room for `max` Chinese characters: squeeze longer English into it.
  const bool label = max <= 16 && f.l.widths.size() == 1;
  const float cells = CellsOf(caller, max);
  const auto wide = [&] { return f.l.widths[0] * f.scale - first / normal; };  // in cells of the normal size
  if (label && f.scale > 1 && wide() > cells) {  // not larger first
    f.scale = std::max(1.f, f.scale * cells / wide());
    f.l = Break(str, font::Widths(), first / (normal * f.scale), st.indent / (normal * f.scale), room / (normal * f.scale), -1);
  }
  const Layout& l = f.l;
  const float scale = f.scale, cw = normal * scale;
  const int char_h = static_cast<int>(std::lround(st.char_h * scale));
  const float pitch = (st.char_h + st.gap) * (f.even ? 1 : scale);
  const int middle = f.even ? static_cast<int>(std::lround(st.char_h * (1 - scale) / 2)) : 0;  // letters in the middle of their line
  float squeeze = 1;
  const float start = first / cw;  // where the layout begins; st.x can still move below
  if (label) {
    const float w = wide();
    if (w > cells) squeeze = std::max(0.6f, cells / w);
    if (const Align align = AlignOf(caller); align != Align::kLeft) {
      const float spare = (EndOf(caller, bytes) - w * squeeze) * normal;
      st.x += static_cast<int>(std::lround(align == Align::kRight ? spare : spare / 2));
    }
  }
  if (config::Get().log_text) {
    static std::map<std::pair<void*, int>, int> seen;
    if (seen[{_ReturnAddress(), max}]++ < 3)
      LOG("text: from %p max=%d type=%d cell=%dx%d room=%.1f lines=%zu runs=%zu squeeze=%.2f scale=%.2f '%.60s'", _ReturnAddress(), max, type,
          st.char_w, st.char_h, room / cw, l.widths.size(), l.runs.size(), squeeze, scale, str);
  }
  g_last.clear();
  g_last_width.clear();
  for (float w : l.widths) g_last_width.push_back(w * cw);
  const int top = st.y, x0 = st.x;
  const float origin = (st.x - st.left) / cw;
  int n = 0;
  const int size = type == 0 ? 0x40 : 0x90;
  for (const Run& r : l.runs) {
    if (n >= max) break;
    if (r.ascii.empty() && !r.code) continue;  // icons are drawn elsewhere
    const float rx = r.line == 0 ? origin + (r.x - start) * squeeze : r.x;
    const int colour = r.colour < 0 ? st.default_colour : r.colour;
    const int x = st.left + static_cast<int>(std::lround(rx * cw));
    const int y = top + middle + static_cast<int>(std::lround(r.line * pitch));
    if (r.code) {
      TextState one = st;
      one.x = x, one.y = y, one.colour = colour;
      one.char_w = static_cast<int>(std::lround(cw)), one.char_h = char_h;
      GlyphDrawer(type)(buf, GlyphIndex(r.code), &one);
      g_last.push_back({rx * cw, cw, r.line});
    } else {
      const int sw = DrawAscii(buf, type, r.ascii, r.w, colour, x, y, st.z, cw * squeeze, char_h);
      if (!sw) continue;
      g_last.push_back({rx * cw, static_cast<float>(sw), r.line});
    }
    buf += size;
    ++n;
  }
  const int last_line = static_cast<int>(l.widths.size()) - 1;
  st.x = last_line == 0 ? x0 + static_cast<int>(std::lround((l.widths[0] - start) * squeeze * cw))
                        : st.left + static_cast<int>(std::lround(l.widths[last_line] * cw));
  st.y = top + static_cast<int>(std::lround(last_line * pitch));
  if (pad) {
    TextState blank = st;
    for (int i = n; i < max; ++i, buf += size) GlyphDrawer(type)(buf, BlankGlyph(), &blank);
  }
  return n;
}

int __cdecl Hook_Measure(const char* str, int limit, int char_w, int* width, int indent) {
  str = strings::Expand(str);
  if (!str || char_w <= 0 || !HasEnglish(str) || !Ready()) return g_measure(str, limit, char_w, width, indent);
  const Fitted f = Fit(str, 0, static_cast<float>(indent), static_cast<float>(limit), static_cast<float>(char_w), 0);
  if (width) *width = static_cast<int>(std::ceil(Widest(f.l) * char_w * f.scale));
  return static_cast<int>(f.l.widths.size());
}

void __cdecl Hook_Box(const char* str, int char_w, int char_h, int gap, int* w, int* h) {
  str = strings::Expand(str);
  if (!str || !HasEnglish(str) || !Ready()) return g_box(str, char_w, char_h, gap, w, h);
  const Fitted f = Fit(str, 0, 0, 0, static_cast<float>(char_w), 0);
  *w = static_cast<int>(std::ceil(Widest(f.l) * char_w * f.scale));
  *h = static_cast<int>(f.l.widths.size()) * (char_h + gap) - gap;
}

// Callers multiply this by the character width to centre a string.
int __cdecl Hook_Count(const char* str) {
  str = strings::Expand(str);
  if (!str || !HasEnglish(str) || !Ready()) return g_count(str);
  const Fitted f = Fit(str, 0, 0, 0, 16, 0);
  return static_cast<int>(std::ceil(Widest(f.l) * f.scale));
}

// The game spaces the slots of a centred line one Chinese character apart after they are drawn,
// which would squash an English line into the width of one: put ours back.
void Centre(const char* str, uintptr_t slots) {
  if (!str || !HasEnglish(str)) return;
  const float scale = display::HudWidth() / 512.0f;
  auto* slot = reinterpret_cast<uint8_t*>(slots);
  for (const Placed& p : g_last) {
    const float x = (512 - g_last_width[p.line]) / 2 + p.x;
    *reinterpret_cast<int16_t*>(slot + 0x28) = static_cast<int16_t>((static_cast<int>(x * scale) + 0x800) << 4);
    *reinterpret_cast<int16_t*>(slot + 0x38) = static_cast<int16_t>((static_cast<int>((x + p.w) * scale) + 0x800) << 4);
    slot += 0x40;
  }
}

void __cdecl Hook_Narration(int arg, const char* str) {
  str = strings::Expand(str);
  g_narration(arg, str);
  Centre(str, 0x85FC40);
}

// Event scenes of Musou Mode: the name of the place, and what is being said.
void __cdecl Hook_ScenePlace(const char* str) {
  str = strings::Expand(str);
  g_scene_place(str);
  Centre(str, 0x7733F8);
}

void __cdecl Hook_SceneLine(const char* str) {
  str = strings::Expand(str);
  g_scene_line(str);
  Centre(str, 0x7747C8);
}

}  // namespace

bool FontReady() { return Ready(); }

float LabelWidth(const std::string& s, float char_w) {
  return Ready() ? Widest(Break(s.c_str(), font::Widths(), 0, 0, 0)) * char_w : 0;
}

bool DrawLabel(void* quad, const std::string& s, int colour, int x, int y, int z, float char_w, int char_h) {
  return Ready() && DrawAscii(quad, 0, s, LabelWidth(s, 1), colour, x, y, z, char_w, char_h) != 0;
}

void DrawIcon(void* quad, const atlas::Ref& sheet, const prompts::IconRect& icon, int x, int y, int z, int w, int h) {
  Quad(quad, sheet.lo, sheet.hi, x, y, z, w, h, icon.u, icon.v, icon.w, icon.h, -1, -1);
}

void Install() {
  static bool done = false;
  if (done) return;
  done = true;
  settings::Register(g_scale);
  struct Hook {
    uintptr_t at;
    uint8_t bytes[12];
    void* detour;
    void** original;
    const char* name;
  } const list[] = {
      {0x5C2970, {0x8b, 0x44, 0x24, 0x14, 0x8b, 0x4c, 0x24, 0x10, 0x8b, 0x54, 0x24, 0x0c}, reinterpret_cast<void*>(&Hook_Draw), reinterpret_cast<void**>(&g_draw), "text draw"},
      {0x5C2130, {0x51, 0x53, 0x55, 0x56, 0x8b, 0x74, 0x24, 0x14, 0x8a, 0x1e, 0x57, 0x33}, reinterpret_cast<void*>(&Hook_Measure), reinterpret_cast<void**>(&g_measure), "text measure"},
      {0x5C2650, {0x8b, 0x44, 0x24, 0x04, 0x53, 0x8b, 0x5c, 0x24, 0x1c, 0x55, 0x8b, 0x6c}, reinterpret_cast<void*>(&Hook_Box), reinterpret_cast<void**>(&g_box), "text box"},
      {0x5C26E0, {0x8b, 0x54, 0x24, 0x04, 0x8a, 0x0a, 0x33, 0xc0, 0x84, 0xc9, 0x74, 0x39}, reinterpret_cast<void*>(&Hook_Count), reinterpret_cast<void**>(&g_count), "text count"},
      {0x58A870, {0x83, 0xec, 0x08, 0x53, 0x56, 0x57, 0x8b, 0x7c, 0x24, 0x1c, 0x6a, 0x01}, reinterpret_cast<void*>(&Hook_Narration), reinterpret_cast<void**>(&g_narration), "narration"},
      {0x4D7EA0, {0x51, 0x53, 0x56, 0x57, 0x68, 0xc0, 0x01, 0x00, 0x00, 0x68, 0x00, 0x02}, reinterpret_cast<void*>(&Hook_ScenePlace), reinterpret_cast<void**>(&g_scene_place), "scene place"},
      {0x4D7FA0, {0x51, 0x53, 0x56, 0x8b, 0x74, 0x24, 0x10, 0x57, 0x6a, 0x01, 0x6a, 0x00}, reinterpret_cast<void*>(&Hook_SceneLine), reinterpret_cast<void**>(&g_scene_line), "scene line"},
      {0x5A5130, {0x83, 0xec, 0x0c, 0x8b, 0x44, 0x24, 0x2c, 0x85, 0xc0, 0x53, 0x8b, 0x5c}, reinterpret_cast<void*>(&officer_page::Hook_Digits), reinterpret_cast<void**>(&officer_page::g_digits), "digits"},
  };
  const uint8_t helpers[4][8] = {{0x53, 0x8b, 0x5c, 0x24, 0x08, 0x56, 0x57, 0x33}, {0x8b, 0x54, 0x24, 0x04, 0x57, 0x33, 0xc0, 0x8b},
                                 {0x8b, 0x44, 0x24, 0x38, 0x8b, 0x4c, 0x24, 0x34}, {0x56, 0x57, 0x83, 0xcf, 0xff, 0xb8, 0x02, 0x00}};
  const uintptr_t helper_at[4] = {0x5C1D20, 0x5C3930, 0x5C39B0, 0x417580};
  bool known = true;
  for (const Hook& h : list) known &= hooks::Matches(h.at, h.bytes, sizeof(h.bytes));
  for (int i = 0; i < 4; ++i) known &= hooks::Matches(helper_at[i], helpers[i], sizeof(helpers[i]));
  if (!known) {
    LOG("text: this is not the game version the English text code knows; left alone");
    return;
  }
  for (const Hook& h : list) hooks::Detour(reinterpret_cast<void*>(h.at), h.detour, h.original, h.name);
  hints::Install();
  names::Install();
  script::Install();
  strings::Install();
  labels::Install();
}

}  // namespace dw5::text
