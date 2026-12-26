#include "game/wide_labels.h"

#include <cmath>

namespace dw5::wide_labels {
namespace {

// In texels of the PC pictures, which are the US ones 1.5 times as large. The main menu and the camp need
// nothing: the game shows all of their pictures.
// EnglishPatch\tools\disc_art.py makes the pictures and has the same numbers.
struct Rule {
  unsigned char w, h;  // size of the texture, powers of two
  float had, row;      // what the game shows of a row, from the left edge of the texture
  float shows;         // what there is to show
  float real;          // and how wide that is: more than `shows` if the texture had no room for it
  float keeps;         // which point stays where it is: 0 the left end, 1 the right end
  const char* name;
};
constexpr Rule kRules[] = {
    {8, 6, 252, 60, 252, 516, 0, "Encyclopedia: titles"},
    {8, 7, 156, 36, 252, 372, 0, "The Three Kingdoms, Officers"},
    {8, 9, 240, 36, 252, 456, .5f, "battles"},
    {8, 9, 168, 72, 252, 312, 0, "Challenge Mode: courses"},
    {7, 7, 96, 36, 126, 168, 1, "results: Acquired, Discarded"},
    {8, 8, 156, 36, 180, 180, 0, "Xtreme Mode: Destination, Inventory"},
    {7, 7, 72, 36, 126, 168, 0, "Buy, Upgrade, Exit"},
    {8, 8, 132, 36, 156, 156, .5f, "New, Duplicate"},
    {8, 10, 204, 36, 216, 216, 1, "Dynasty Warrior, Angel of Battle"},
    {7, 5, 72, 24, 96, 96, .5f, "Shop, Blacksmith on the map"},
    {6, 5, 60, 30, 60, 72, .5f, "Alive, Slain"},
};

bool g_on = false;

bool Near(float a, float b) { return std::fabs(a - b) <= 2.5f; }

}  // namespace

void Enable() { g_on = true; }

const char* Widen(layout::Quad& q, unsigned texture_size) {
  if (!g_on) return nullptr;
  const unsigned w = texture_size & 0xFF, h = texture_size >> 8 & 0xFF;
  if (w > 11 || h > 11) return nullptr;
  const float tw = static_cast<float>(1 << w), th = static_cast<float>(1 << h);
  // Upright, not turned: left, right, left, right.
  if (q.p[0].u != q.p[2].u || q.p[1].u != q.p[3].u || q.p[0].x != q.p[2].x || q.p[1].x != q.p[3].x) return nullptr;
  const float left = q.p[0].u * tw, right = q.p[1].u * tw, high = std::fabs(q.p[2].v - q.p[0].v) * th;
  // The names of the modes end where the pictures of the bodyguards' skills begin on the shared sheet (648): in high
  // resolution a line of those shows beside the name.
  if (w == 10 && h == 10 && Near(right, 648) && right > 646 && left < 520 && Near(high, 36)) {
    constexpr float kTrim = 2;
    const float part = kTrim / (right - left);
    q.p[1].x = q.p[3].x -= (q.p[1].x - q.p[0].x) * part;
    q.p[1].u = q.p[3].u -= kTrim / tw;
    return "names of the modes";
  }
  if (left < -1 || left > 1.5f) return nullptr;
  for (const Rule& r : kRules) {
    if (r.w != w || r.h != h || !Near(right, r.had) || !Near(high, r.row)) continue;
    const float width = q.p[1].x - q.p[0].x, more = width * (r.real / r.had - 1);
    q.p[0].x = q.p[2].x -= more * r.keeps;
    q.p[1].x = q.p[3].x += more * (1 - r.keeps);
    q.p[1].u = q.p[3].u = (r.shows - (r.had - right)) / tw;
    return r.name;
  }
  return nullptr;
}

}  // namespace dw5::wide_labels
