// text_test <strings.txt> <limit> <character width> <picture.bmp> [font] [size]
// Breaks every line of the file as the game would and reports how many lines each needs.
#include <windows.h>

#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <fstream>
#include <map>
#include <string>

#include "gfx/atlas.h"
#include "text/font.h"

using namespace dw5;

int main(int argc, char** argv) {
  if (argc < 5) return std::printf("usage: text_test <strings.txt> <limit> <character width> <picture.bmp> [font] [size]\n"), 2;
  if (!font::Init(argc > 5 ? argv[5] : "Segoe UI Semibold", argc > 6 ? static_cast<float>(std::atof(argv[6])) : 20.f, 600)) return 1;
  const float cw = static_cast<float>(std::atof(argv[3])), limit = static_cast<float>(std::atof(argv[2])) / cw;
  int bad = 0;
  auto check = [&](bool ok, const char* what) {
    std::printf("%s  %s\n", ok ? "ok  " : "FAIL", what);
    bad += !ok;
  };
  text::Metrics m;
  for (float& w : m.ascii) w = 0.5f;
  auto l = text::Break("aaaa bbbb cccc", m, 0, 0, 5);
  check(l.widths.size() == 2 && l.runs.size() == 2 && l.runs[0].ascii == "aaaa bbbb " && l.runs[1].ascii == "cccc", "wraps between words");
  check(l.widths[0] == 4.5f && l.widths[1] == 2.f, "trailing space is not part of the width");
  l = text::Break("\x1b" "C3Lu Bu\x1bR \"Hi\"", m, 0, 0, 50);
  check(l.runs.size() == 2 && l.runs[0].colour == 3 && l.runs[0].ascii == "Lu Bu" && l.runs[1].colour == -1, "colour codes split runs and are not drawn");
  l = text::Break("aaaaaaaaaaaa", m, 0, 0, 5);
  check(l.widths.size() == 2 && l.runs[0].ascii.size() == 10, "a word longer than the line is cut");
  check(!text::HasEnglish("\xa6\xe8 123 \x1b" "C3") && text::HasEnglish("\xa6\xe8" "a"), "Chinese and digits are left to the game");
  l = text::Break("\xa6\xe8" "ab", m, 0, 0, 5);
  check(l.runs.size() == 2 && l.runs[0].code == 0xa6e8 && l.runs[1].x == 1.f, "Chinese and English mix");
  l = text::Break("\x1b", m, 0, 0, 5);
  check(l.runs.empty(), "a cut-off code is harmless");

  std::ifstream in(argv[1]);
  std::string s;
  std::vector<std::string> bubbles = {"Yue Jin: I won't be denied next time..."};
  std::map<size_t, int> need;
  size_t slots = 0;
  std::string worst;
  float worst_w = 0;
  int over = 0;
  while (std::getline(in, s)) {
    bubbles.push_back(s);
    const auto r = text::Break(s.c_str(), font::Widths(), 0, 0, limit);
    ++need[r.widths.size()];
    slots = r.runs.size() > slots ? r.runs.size() : slots;
    const float w = text::Widest(text::Break(s.c_str(), font::Widths(), 0, 0, 0));
    if (w > worst_w) worst_w = w, worst = s;
    over += text::Widest(r) > limit + 0.011f;
  }
  check(over == 0, "no line is wider than its box");
  // The game sizes a speech bubble to the measured text and then draws into it: it must not wrap again.
  int again = 0;
  std::string first;
  for (const std::string& line : bubbles) {
    const float w = text::Widest(text::Break(line.c_str(), font::Widths(), 0, 0, 399 / 16.f));
    const auto once = text::Break(line.c_str(), font::Widths(), 0, 0, 399 / 16.f);
    if (text::Break(line.c_str(), font::Widths(), 0, 0, std::ceil(w * 16) / 16).widths.size() != once.widths.size() && !again++) first = line;
  }
  std::printf("%zu speeches, %d wrap again: %s\n", bubbles.size(), again, first.c_str());
  check(again == 0, "a speech fits the bubble made for it");
  for (auto [lines, n] : need) std::printf("%zu line(s): %d strings\n", lines, n);
  std::printf("most slots used: %zu; widest %.1f of %.1f per line: %s\n", slots, worst_w, limit, worst.c_str());

  // Picture: sample lines in the game's colours on a bubble-like background.
  const int W = 1000, H = 48 * 6;
  std::vector<uint32_t> pic(W * H, 0xB9AC97), t;
  const char* sample[6] = {"Zhuge Liang \"And I will go west to trouble Cao...\"", "ABCDEFGHIJKLMNOPQRSTUVWXYZ 0123456789", "abcdefghijklmnopqrstuvwxyz",
                           "\"Quickly! (gjpqy)\" - 100% & more?;:_[]", "Il1| rn m WWW iii", "Capture the base at Xia Pi!"};
  for (int i = 0; i < 6; ++i) {
    font::Render(sample[i], i % 2 ? 0x181418 : 0x000041, W, 48, &t);
    for (int k = 0; k < W * 48; ++k) {
      uint32_t& d = pic[i * 48 * W + k];
      const uint32_t a = t[k] >> 24;
      uint32_t o = 0;
      for (int c = 0; c < 24; c += 8) o |= (((t[k] >> c & 255) * a + (d >> c & 255) * (255 - a)) / 255) << c;
      d = o;
    }
  }
  BITMAPFILEHEADER fh = {0x4D42, static_cast<DWORD>(54 + pic.size() * 4), 0, 0, 54};
  BITMAPINFOHEADER ih = {40, W, -H, 1, 32, 0, 0, 0, 0, 0, 0};
  std::ofstream out(argv[4], std::ios::binary);
  out.write(reinterpret_cast<char*>(&fh), 14).write(reinterpret_cast<char*>(&ih), 40).write(reinterpret_cast<char*>(pic.data()), pic.size() * 4);
  std::printf("%s\n", bad ? "FAILED" : "all checks passed");
  return bad != 0;
}
