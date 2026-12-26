// layout_view <width> <height> <out.bmp> <dump.txt>...
// Runs recorded frames (probe's DUMP) through the layout and paints the pieces as plain boxes, one frame
// under the other. Reports bars that are torn: plain pieces of one row with a gap between them, or a part of
// a bar that hangs in the air because the part towards the edge is missing.
// <out.bmp> "list": writes what the layout made of every piece instead: number of the piece, then x y u v of two corners.
#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <fstream>
#include <map>
#include <string>
#include <vector>

#include "game/layout.h"

using namespace dw5::layout;

int main(int argc, char** argv) {
  if (argc < 5) return 2;
  const int w = std::atoi(argv[1]), h = std::atoi(argv[2]), frames = argc - 4;
  const Screen s = MakeScreen(w, h, 100);
  const int k = 4, pw = w / k, ph = h / k;
  std::vector<uint8_t> px(static_cast<size_t>(pw) * ph * frames * 3, 110);
  Bars bars;
  int torn = 0, piece = 0;
  const bool list = !std::strcmp(argv[3], "list");
  for (int f = 0; f < frames; ++f) {
    std::ifstream in(argv[4 + f]);
    std::string line;
    const bool fight = std::strstr(argv[4 + f], "battle_");  // a frame of a battle: its rules instead of the menus'
    Battle battle;
    struct Part { float x0, x1; };
    std::map<std::pair<int, int>, std::vector<Part>> rows;
    std::map<std::pair<int, int>, bool> crosses;
    while (std::getline(in, line)) {
      float x[4], y[4], u[4], v[4];
      unsigned t0, t1, c0, c1;
      if (std::sscanf(line.c_str(), "quad %f,%f %f,%f %f,%f %f,%f %f/%f %f/%f %f/%f %f/%f tex %X %X c %X %X", &x[0], &y[0], &x[1], &y[1], &x[2], &y[2], &x[3], &y[3],
                      &u[0], &v[0], &u[1], &v[1], &u[2], &v[2], &u[3], &v[3], &t0, &t1, &c0, &c1) != 20) continue;
      Quad q, out[kMost];
      for (int i = 0; i < 4; ++i) q.p[i] = {x[i] * w / 512, y[i] * h / 448, u[i], v[i], i < 2 ? c0 : c1};
      const bool textured = t0 || t1;
      const Side side = fight ? battle.Of(x[0], y[0], x[3], y[3]) : Side::kNone;
      const float bar = fight ? -1 : bars.Of(q, textured, s);
      const int n = Arrange(q, textured, s, side, out, bar);
      if (list) {
        for (int i = 0; i < n; ++i)
          std::printf("%d %.2f %.2f %.5f %.5f %.2f %.2f %.5f %.5f\n", piece, out[i].p[0].x, out[i].p[0].y, out[i].p[0].u, out[i].p[0].v, out[i].p[3].x, out[i].p[3].y, out[i].p[3].u,
                      out[i].p[3].v);
        ++piece;
        continue;
      }
      const bool plain = !textured || (std::fabs(u[1] - u[0]) <= 0.0125f && std::fabs(v[2] - v[0]) <= 0.03f);
      const auto key = std::pair{static_cast<int>(y[0] + 0.5f), static_cast<int>(y[2] + 0.5f)};
      if (plain && x[1] - x[0] > 1 && (c0 >> 24) > 8 && y[2] - y[0] < 330 && y[2] - y[0] > 12 && x[0] < 0 && x[1] > -400) crosses[key] = true;
      for (int i = 0; i < n; ++i) {
        const Corner *a = out[i].p, *b = out[i].p + 3;
        const float al = std::min(1.0f, (a->c >> 24) / 128.0f);
        if (plain && al > 0.02f && y[2] - y[0] > 12 && y[2] - y[0] < 330 && b->x - a->x > 0.5f) rows[key].push_back({a->x, b->x});
        const int g[3] = {textured && !plain ? 200 : 20, textured && !plain ? 160 : 20, textured && !plain ? 90 : 20};
        for (int py = std::max(0, static_cast<int>(a->y / k)); py < std::min(ph, static_cast<int>(b->y / k)); ++py)
          for (int pxl = std::max(0, static_cast<int>(a->x / k)); pxl < std::min(pw, static_cast<int>(b->x / k)); ++pxl) {
            if (a->x <= 2 && b->x >= w - 2) continue;
            uint8_t* p = &px[(static_cast<size_t>(f * ph + py) * pw + pxl) * 3];
            for (int c = 0; c < 3; ++c) p[c] = static_cast<uint8_t>(p[c] + (g[c] - p[c]) * al * 0.8f);
          }
      }
    }
    for (auto& [key, parts] : rows) {
      if (!crosses[key]) continue;
      std::sort(parts.begin(), parts.end(), [](Part a, Part b) { return a.x0 < b.x0; });
      float end = parts[0].x1;
      bool ok = parts[0].x0 <= 1;
      for (const Part& p : parts) {
        if (p.x0 > end + 2 && p.x0 < w * 0.45f) ok = false;
        end = std::max(end, p.x1);
      }
      if (!ok) {
        ++torn;
        if (torn <= 12) std::printf("torn: %s row %d-%d begins at %.0f\n", std::strrchr(argv[4 + f], '/') ? std::strrchr(argv[4 + f], '/') : argv[4 + f], key.first, key.second, parts[0].x0);
      }
    }
  }
  if (list) return 0;
  if (std::strcmp(argv[3], "-")) {
    const int tall = ph * frames, pad = (4 - pw * 3 % 4) % 4, size = 54 + (pw * 3 + pad) * tall;
    uint8_t head[54] = {'B', 'M'};
    const auto put = [&](int at, int v) { std::memcpy(head + at, &v, 4); };
    put(2, size), put(10, 54), put(14, 40), put(18, pw), put(22, -tall), put(26, 1 | 24 << 16);
    std::ofstream o(argv[3], std::ios::binary);
    o.write(reinterpret_cast<char*>(head), 54);
    for (int r = 0; r < tall; ++r) o.write(reinterpret_cast<char*>(&px[static_cast<size_t>(r) * pw * 3]), pw * 3), o.write("\0\0\0", pad);
  }
  std::printf("%d frames, %d torn bars\n", frames, torn);
  return torn > 0;
}
