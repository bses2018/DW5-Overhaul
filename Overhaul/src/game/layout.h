#pragma once
#include <cstdint>

// Where the pieces of the 4:3 2D layer go in a wider picture. Pure arithmetic, no game in it.
//
// The game lays its screens out in 512x448 units over a 4:3 picture and parks what is not shown
// just outside. In a wider picture:
//   - everything keeps its proportions; menus stay in a 4:3 frame in the middle,
//   - backgrounds and fades (whole height, or whole width) cover the picture,
//   - panels and pictures that end at the 4:3 edge go on to the real one,
//   - what lay outside the 4:3 picture stays hidden,
//   - in battle the gauges, the map and the counters stand at the real edges.
namespace dw5::layout {

struct Screen {
  float w = 0, h = 0;    // pixels of the picture
  float fit = 1;         // 4:3 over the picture's shape, 1 = nothing to do
  float anchored = 0;    // pixels an anchored piece is moved to the side
  float turn = 0;        // pixels after which positions in the packets start again; 0 = never
};
Screen MakeScreen(int w, int h, float widest);  // widest: the shape that anchored pieces keep within

struct Corner {
  float x, y;   // pixels, as the game asks for them (its 4:3 layer stretched over the whole picture)
  float u, v;
  uint32_t c;
};
// Corners in the game's order: left top, right top, left bottom, right bottom.
struct Quad {
  Corner p[4];
};

// kWorld: stands over somebody in the 3D picture. kRow: one of a row that goes on beside the 4:3 picture.
enum class Side { kNone, kLeft, kRight, kWorld, kRow };

// Which edge of the picture a piece of the battle's HUD belongs to. Remembers, within a frame, whether
// the box at the bottom is somebody speaking (beside the player's gauges) or a message in the middle.
class Battle {
 public:
  void NewFrame() { talking_ = message_ = false; }
  Side Of(float x0, float y0, float x1, float y1);  // in units
  bool Talking() const { return talking_ && !message_; }
  void RoundMap(bool on) { round_ = on; }  // the closer view of the map is up: larger, with a soft rim

 private:
  bool talking_ = false, message_ = false, round_ = false;
};

// The dark bars and panels of the menus are made of two to four pieces side by side: one or two plain
// ones and a soft end. While they slide in or out they have to stay one thing. Which pieces belong
// together is seen as they are drawn, and remembered for the next time.
class Bars {
 public:
  // To be called for every piece of a menu, in order. How much of its bar is still to be seen, 0 to 1,
  // or less than 0 if the piece stands alone.
  float Of(const Quad& q, bool textured, const Screen& s);

 private:
  struct Known {
    float y0, y1, first, length;
  };
  void Close();
  Known known_[64] = {};
  int count_ = 0, next_ = 0;
  bool open_ = false;
  int pieces_ = 0;
  float w_ = 0, h_ = 0, near_x_ = 1.5f, near_y_ = 1.5f;  // size of the picture, what counts as the same place on it
  float y0_ = 0, y1_ = 0, start_ = 0, end_ = 0, first_ = 0, expected_ = 0;
};

// A piece whose right side lies beyond what a packet can hold comes back with that side far to the left,
// inside out over the whole picture (the last card of Destiny Mode's skills). Puts it right; true: it was one.
bool Unwrap(Quad& q, const Screen& s);

constexpr int kMost = 12;
// Writes what is to be drawn in place of the piece and returns how many; 0: nothing of it is to be seen.
int Arrange(const Quad& in, bool textured, const Screen& s, Side side, Quad* out, float bar = -1);  // bar: from Bars
// Lines and triangles: moves the n points; false: not to be drawn.
bool Arrange(float* x, const float* y, int n, const Screen& s, Side side);

}  // namespace dw5::layout
