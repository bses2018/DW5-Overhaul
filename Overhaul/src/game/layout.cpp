#include "game/layout.h"

#include <algorithm>
#include <cmath>

namespace dw5::layout {
namespace {

constexpr float kShape = 4.0f / 3;
constexpr float kUnitsW = 512, kUnitsH = 448;
// Positions come in whole pixels. At 2560x1440 a piece that begins at 360 units is seen at 359.96: every limit
// that a piece may lie on has this much room, in units. Half a pixel at 1280x720 is 0.31.
constexpr float kSlack = 0.35f;
constexpr float kWider = 1.45f;  // how much wider a picture at the edge is drawn before it is repeated

struct Box {
  float x0, y0, x1, y1;
};

struct Edges {
  float left, right;  // of the real picture, in the game's pixels (0 and w are the 4:3 edges)
};
Edges Real(const Screen& s) {
  const float beyond = s.w * 0.5f * (1 / s.fit - 1);
  return {-beyond, s.w + beyond};
}

float Place(float x, const Screen& s, Side side) {
  const float at = s.w * 0.5f + (x - s.w * 0.5f) * s.fit;
  return side == Side::kLeft ? at - s.anchored : side == Side::kRight ? at + s.anchored : at;
}

uint32_t Blend(uint32_t a, uint32_t b, float t) {
  uint32_t r = 0;
  for (int i = 0; i < 32; i += 8) {
    const float x = static_cast<float>(a >> i & 255), y = static_cast<float>(b >> i & 255);
    r |= static_cast<uint32_t>(std::lround(x + (y - x) * t)) << i;
  }
  return r;
}

Corner Between(const Corner& a, const Corner& b, float x) {
  const float t = b.x == a.x ? 0 : (x - a.x) / (b.x - a.x);
  return {x, a.y + (b.y - a.y) * t, a.u + (b.u - a.u) * t, a.v + (b.v - a.v) * t, Blend(a.c, b.c, t)};
}

// The part between two upright lines, of a piece with upright sides.
bool Cut(Quad& q, float from, float to) {
  const float x0 = std::max(q.p[0].x, from), x1 = std::min(q.p[1].x, to);
  if (x1 <= x0) return false;
  const Quad all = q;
  for (int row = 0; row < 4; row += 2) {
    q.p[row] = Between(all.p[row], all.p[row + 1], x0);
    q.p[row + 1] = Between(all.p[row], all.p[row + 1], x1);
  }
  return true;
}

// Continues a piece from its left or right edge to `to`: plain ones with the colour of the edge,
// pictures with their mirror image.
int Continue(const Quad& q, bool plain, bool left, float to, Quad* out, int room) {
  const float width = q.p[1].x - q.p[0].x;
  float from = left ? q.p[0].x : q.p[1].x;
  int n = 0;
  bool turned = true;
  while (n < room && (left ? from > to + 0.01f : from < to - 0.01f)) {
    const float whole = plain ? std::fabs(to - from) : width;
    const float next = left ? std::max(to, from - whole) : std::min(to, from + whole);
    Quad e;
    for (int row = 0; row < 4; row += 2) {
      const Corner &a = q.p[row], &b = q.p[row + 1];
      Corner near_, far_;
      if (plain) {
        near_ = far_ = left ? a : b;
      } else {
        // turned: the edge at the seam is the piece's own edge on that side
        const float part = std::fabs(next - from) / width;
        const float at = turned == left ? 0.0f : 1.0f, away = at + (at == 0 ? part : -part);
        const auto pick = [&](float t) {
          Corner c = Between(a, b, a.x + (b.x - a.x) * t);
          c.c = (left ? a : b).c;  // the picture goes on, its fading does not start again
          return c;
        };
        near_ = pick(at);
        far_ = pick(away);
      }
      near_.x = from;
      far_.x = next;
      e.p[row] = left ? far_ : near_;
      e.p[row + 1] = left ? near_ : far_;
    }
    out[n++] = e;
    from = next;
    turned = !turned;
  }
  return n;
}

// Without a picture, or with a spot of one colour.
bool Plain(const Quad& q, bool textured) {
  if (!textured) return true;
  float u0 = q.p[0].u, u1 = u0, v0 = q.p[0].v, v1 = v0;
  for (const Corner& c : q.p) u0 = std::min(u0, c.u), u1 = std::max(u1, c.u), v0 = std::min(v0, c.v), v1 = std::max(v1, c.v);
  return u1 - u0 <= 0.0125f && v1 - v0 <= 0.03f;
}

// What slides out at the 4:3 edge fades there, as the picture goes on beyond it. part: how much is still inside.
float Shown(float part) { return std::clamp((part - 0.15f) / 0.45f, 0.0f, 1.0f); }

void Fade(Quad& q, float shown) {
  for (Corner& c : q.p) c.c = (c.c & 0xFFFFFF) | static_cast<uint32_t>(std::lround((c.c >> 24) * shown)) << 24;
}

}  // namespace

void Bars::Close() {
  if (open_ && pieces_ > 1) {
    const auto same = [&](const Known& k) {
      return std::fabs(k.y0 - y0_) < near_y_ && std::fabs(k.y1 - y1_) < near_y_ && std::fabs(k.first - first_) < near_x_;
    };
    Known* k = std::find_if(known_, known_ + count_, same);
    if (k == known_ + count_) {
      if (count_ < 64) ++count_;
      else k = known_ + (next_++ & 63);
    }
    *k = {y0_, y1_, first_, end_ - start_};
  }
  open_ = false;
}

float Bars::Of(const Quad& q, bool textured, const Screen& s) {
  if (s.w != w_ || s.h != h_) {  // another size: what is known was measured in other pixels
    *this = {};
    w_ = s.w, h_ = s.h;
    near_x_ = std::max(1.01f, s.w * 1.5f / 3840), near_y_ = std::max(1.01f, s.h * 1.5f / 2160);
  }
  const bool upright = q.p[0].x == q.p[2].x && q.p[1].x == q.p[3].x && q.p[0].y == q.p[1].y && q.p[2].y == q.p[3].y;
  const float x0 = q.p[0].x, x1 = q.p[1].x, y0 = q.p[0].y, y1 = q.p[2].y;
  if (!upright || !Plain(q, textured)) return Close(), -1.0f;
  if (x1 - x0 < 0.5f) return -1;  // they begin with an empty one
  if (open_ && std::fabs(y0 - y0_) < near_y_ && std::fabs(y1 - y1_) < near_y_ && std::fabs(x0 - end_) < near_x_ * 1.67f) {
    end_ = x1;
    ++pieces_;
  } else {
    Close();
    open_ = true;
    pieces_ = 1;
    y0_ = y0, y1_ = y1, start_ = x0, end_ = x1, first_ = x1 - x0, expected_ = 0;
    // A row not seen before: the rows of a menu are alike.
    for (int i = 0; i < count_; ++i) {
      const Known& k = known_[i];
      if (std::fabs(k.first - first_) >= near_x_ || std::fabs(k.y1 - k.y0 - (y1 - y0)) >= near_y_) continue;
      if (expected_ == 0) expected_ = k.length;
      if (std::fabs(k.y0 - y0) < near_y_) {
        expected_ = k.length;
        break;
      }
    }
  }
  if (pieces_ == 1 && expected_ == 0) return -1;
  const float length = std::max(expected_, end_ - start_);
  return Shown((std::min(start_ + length, s.w) - std::max(start_, 0.0f)) / length);
}

Screen MakeScreen(int w, int h, float widest) {
  Screen s;
  s.w = static_cast<float>(w);
  s.h = static_cast<float>(h);
  if (w <= 0 || h <= 0) return s;
  const float shape = s.w / s.h;
  s.fit = std::min(1.0f, kShape / shape);
  s.anchored = std::max(0.0f, (std::min(shape, widest) - kShape) * s.h * 0.5f);
  return s;
}

Side Battle::Of(float x0, float y0, float x1, float y1) {
  // Somebody speaks: the portrait at 10 to 74, the box from 78 on. A message runs across the whole picture.
  if (x0 <= 24 + kSlack && x1 >= 60 - kSlack && x1 <= 84 + kSlack && y0 >= 265 - kSlack && y0 <= 300 + kSlack && y1 <= 392 + kSlack) talking_ = true;
  if (y0 >= 325 - kSlack && y1 <= 392 + kSlack) {
    if (x0 <= 1 + kSlack && x1 >= 500 - kSlack) message_ = true;
    else if ((x0 >= 76 - kSlack && x0 <= 80 + kSlack) || (x0 >= 50 - kSlack && x0 <= 90 + kSlack && x1 - x0 >= 24 - kSlack)) talking_ = true;
    if (message_) return Side::kNone;
  }
  if (talking_ && x1 <= 84 + kSlack && y0 >= 265 - kSlack && y1 <= 392 + kSlack) return Side::kLeft;
  if (talking_ && y0 >= 325 - kSlack && y1 <= 392 + kSlack) return Side::kLeft;
  // Longer lines make the box grow upwards: its top was at 340 with one, and is at about 303 with two. It
  // reaches as far as 495.
  if (talking_ && x0 >= 70 - kSlack && y0 >= 262 - kSlack && y1 <= 392 + kSlack) return Side::kLeft;
  // The player's life and Musou: two low bars that grow with the officer, their end caps apart.
  if (x0 >= 60 - kSlack && x1 <= 404 + kSlack && y0 >= 385 - kSlack && y1 <= 422 + kSlack) return Side::kLeft;
  // The enemy's gauge is as long as the officer is strong, up to 412 for Lu Bu at Hu Lao Gate, and the strip
  // below it as long as the name: known by their rows. The morale gauge beside them has 19.9 to 36.1 and
  // 25.1 to 30.1, and the map begins at 66.
  const auto row = [&](float top, float bottom) { return std::fabs(y0 - top) < 0.9f && std::fabs(y1 - bottom) < 0.9f; };
  if (row(22, 40) || row(27, 35) || (y0 >= 38 - kSlack && y1 <= 62 + kSlack)) return Side::kLeft;
  if (x0 >= 355 - kSlack && (y1 <= 200 + kSlack || y0 >= 357)) return Side::kRight;  // morale, map, K.O. count: its large digits begin at 361.7
  // The closer view (R2): a disc around 436, 133 whose soft rim reaches from 371 to 500 and from 58 to 207, and the
  // marks on it. Lower than the map itself: its last slices used to stay in the middle.
  if (round_ && x0 >= 362 && x1 <= 510 && y0 >= 48 && y1 <= 216) return Side::kRight;
  // The rings around a place on the map start out much larger than the map.
  const float x = (x0 + x1) / 2, y = (y0 + y1) / 2;
  if (x >= 380 - kSlack && x <= 492 + kSlack && y >= 70 - kSlack && y <= 196 + kSlack && x1 - x0 <= 200 + kSlack && y1 - y0 <= 200 + kSlack) return Side::kRight;
  if ((x1 <= 345 + kSlack && y1 <= 66) || (x1 <= 100 && y1 <= 81)) return Side::kLeft;  // the enemy's gauge and name; the portrait
  if (x1 <= 175 + kSlack && y0 >= 84 - kSlack && y1 <= 200 + kSlack) return Side::kLeft;      // combo
  if (x1 <= 225 + kSlack && y0 >= 270 - kSlack && (x1 <= 73 || y0 >= 354)) return Side::kLeft;  // portraits, the player's gauges
  return Side::kNone;
}

// Positions of marks over units go round at the end of the packet's 16 bits.
float Unwrapped(float x, const Screen& s) { return s.turn > 0 && x < -0.37f * s.turn ? x + s.turn : x; }

bool Unwrap(Quad& q, const Screen& s) {
  if (s.turn <= 0) return false;
  bool wrapped = false;
  for (int row = 0; row < 4; row += 2)
    if (q.p[row].x - q.p[row + 1].x > s.turn / 2) q.p[row + 1].x += s.turn, wrapped = true;
  return wrapped;
}

int Arrange(const Quad& in, bool textured, const Screen& s, Side side, Quad* out, float bar) {
  if (side == Side::kWorld) {
    out[0] = in;
    for (Corner& c : out[0].p) c.x = Place(Unwrapped(c.x, s), s, side);
    return 1;
  }
  Box b{in.p[0].x, in.p[0].y, in.p[0].x, in.p[0].y};
  float du0 = in.p[0].u, du1 = du0, dv0 = in.p[0].v, dv1 = dv0;
  for (const Corner& c : in.p) {
    b = {std::min(b.x0, c.x), std::min(b.y0, c.y), std::max(b.x1, c.x), std::max(b.y1, c.y)};
    du0 = std::min(du0, c.u), du1 = std::max(du1, c.u);
    dv0 = std::min(dv0, c.v), dv1 = std::max(dv1, c.v);
  }
  if (side == Side::kRow) {
    const Edges real = Real(s);
    if (b.x1 <= real.left || b.x0 >= real.right) return 0;
    out[0] = in;
    for (Corner& c : out[0].p) c.x = Place(c.x, s, side);
    return 1;
  }
  if (b.x1 <= 0 || b.x0 >= s.w) return 0;  // it was parked outside
  int n = 0;
  out[n++] = in;
  const float ux = s.w / kUnitsW, uy = s.h / kUnitsH;
  if (side == Side::kNone) {
    // Backgrounds, veils and fades: as the game has them, over the whole picture. All of them alike, or
    // the edges of the layers would part. Clouds move past in two tiles, the second one a narrow strip.
    // The lowest layer of clouds begins at 131 of the 448 units.
    const bool across = b.x0 <= 1 && b.x1 >= s.w - 1;
    const bool tall = b.y1 - b.y0 >= ((b.y1 >= s.h - uy ? 300 : 330) - kSlack) * uy;
    const bool touches = b.x0 <= 1 || b.x1 >= s.w - 1;
    const bool upright = in.p[0].x == in.p[2].x && in.p[1].x == in.p[3].x && in.p[0].x < in.p[1].x;
    // The band under the weapons after a battle in Destiny Mode has the frames of the cards and its two headings painted
    // on: it stays with the cards, and its plain ends go on to the edges. A sheet of 512x104 in 512x128, 121 units high.
    if (across && textured && upright && std::fabs((b.y1 - b.y0) / uy - 121) < 1 && du1 - du0 > 0.98f && std::fabs(dv1 - dv0 - 0.8125f) < 0.02f) {
      const Edges real = Real(s);
      n += Continue(in, true, true, real.left, out + n, kMost - n);
      n += Continue(in, true, false, real.right, out + n, kMost - n);
      for (int i = 0; i < n; ++i)
        for (Corner& c : out[i].p) c.x = Place(c.x, s, side);
      return n;
    }
    if (across || (tall && (b.x1 - b.x0 >= (24 - kSlack) * ux || (textured && touches)))) {
      // The outermost half texel is mixed with the opposite side of the texture: many pixels wide at 4K.
      if (across && textured && upright && du1 - du0 >= 0.5f)
        for (int row = 0; row < 4; row += 2) out[0].p[row].x -= ux, out[0].p[row + 1].x += ux;
      return n;
    }
    const bool left = b.x0 <= 0.5f * ux, right = b.x1 >= s.w - 0.5f * ux;
    const bool plain = Plain(in, textured);
    if (plain && bar >= 0) {
      if (bar == 0) return 0;
      Fade(out[0], bar);
    }
    if (upright && (left || right)) {
      const Edges real = Real(s);
      const bool picture = b.x1 - b.x0 >= (100 - kSlack) * ux && b.y1 - b.y0 >= (100 - kSlack) * uy;
      const float seen = left ? b.x1 : s.w - b.x0;
      // Menus are parked beside the picture with the last soft edge of their shading inside it.
      const bool sliding = left ? b.x0 < -0.5f * ux : b.x1 > s.w + 0.5f * ux;
      if (plain && bar < 0 && sliding) {
        if (seen <= 16 * ux) return 0;
        const float shown = Shown(seen / (b.x1 - b.x0));
        if (shown <= 0) return 0;
        Fade(out[0], shown);
      }
      if (plain || picture) {
        // Pictures grow out of the 4:3 edge while they slide in.
        const float grown = plain ? 1.0f : std::min(1.0f, seen / (64 * ux));
        const float to = left ? real.left * grown : s.w + (real.right - s.w) * grown;
        if (picture && !plain) {
          // Made wider first, as far as that does not show; a mirror image only fills what is left.
          const float width = b.x1 - b.x0;
          const float wide = width * std::clamp((left ? b.x1 - to : to - b.x0) / width, 1.0f, kWider);
          for (int row = 0; row < 4; row += 2)
            (left ? out[0].p[row].x : out[0].p[row + 1].x) = left ? b.x1 - wide : b.x0 + wide;
        }
        const Quad whole = out[0];
        n += Continue(whole, plain, left, to, out + n, kMost - n);
        int kept = 0;
        for (int i = 0; i < n; ++i)
          if (Cut(out[i], left ? to : -1e9f, left ? 1e9f : to)) out[kept++] = out[i];
        n = kept;
      } else {
        // A label sliding in or out: whole, and fading where the 4:3 picture would have cut it off.
        const float shown = Shown(seen / (b.x1 - b.x0));
        if (shown <= 0) return 0;
        Fade(out[0], shown);
      }
    }
  }
  for (int i = 0; i < n; ++i)
    for (Corner& c : out[i].p) c.x = Place(c.x, s, side);
  return n;
}

bool Arrange(float* x, const float* y, int n, const Screen& s, Side side) {
  if (side == Side::kWorld) {
    for (int i = 0; i < n; ++i) x[i] = Place(Unwrapped(x[i], s), s, side);
    return true;
  }
  const auto [x0, x1] = std::minmax_element(x, x + n);
  const auto [y0, y1] = std::minmax_element(y, y + n);
  if (*x1 < 0 || *x0 > s.w) return false;
  if (side == Side::kNone) {
    if (*x0 <= 1 && *x1 >= s.w - 1) return true;
    if (n == 2 && *y1 - *y0 < 1) {
      const Edges real = Real(s);
      for (int i = 0; i < n; ++i) x[i] = x[i] <= 0.5f ? real.left : x[i] >= s.w - 0.5f ? real.right : x[i];
    }
  }
  for (int i = 0; i < n; ++i) x[i] = Place(x[i], s, side);
  return true;
}

}  // namespace dw5::layout
