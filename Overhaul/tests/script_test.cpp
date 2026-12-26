// The second script: the game's reading of a battle message with ours put in front of it. The game's own
// function is replaced by one that does the same (0x598C60). No window, no Direct3D.
//   script_test <US lines, each "voice<tab>line">     with dw5script.dat next to it
#include <windows.h>

#include <cstdio>
#include <fstream>

#include "text/layout.h"
#include "text/script.cpp"

namespace {
int g_failed = 0;
void Expect(bool ok, const std::string& what) {
  if (!ok) ++g_failed;
  if (!ok || g_failed == 0) std::printf("%s  %s\n", ok ? "ok  " : "FAIL", what.c_str());
}
int g_voice = 0;
int __cdecl Game(char* dst, const char* src, int again, int, int) {
  src += 2;
  strcpy_s(dst, 1024, src);
  for (char* p = dst; *p; ++p) {
    if (*p == 0x1B && p[1] == 'I') p[1] = 'C', p[2] = '3';
    if (*p == '@') {
      *p = 0;
      if (!again) g_voice = atoi(p + 1);
      break;
    }
  }
  return 0;
}
// The slider "Text scale" over every English text of the patch, in boxes like the game's.
void ScaleChecks(const char* dat) {
  using namespace dw5::text;
  std::ifstream f(dat, std::ios::binary);
  const std::string d((std::istreambuf_iterator<char>(f)), {});
  Expect(d.size() > 24, "the English texts are there");
  if (d.size() <= 24) return;
  uint32_t h[6];
  std::memcpy(h, d.data(), sizeof(h));
  const size_t pool = 24 + h[2] * 16 + h[4] * 12 + h[5] * 8;
  Metrics m;
  for (int c = 32; c < 127; ++c) m.ascii[c] = std::strchr("iljI.,:;'!| ", c) ? 0.27f : std::strchr("mwMW", c) ? 0.8f : c >= 'A' && c <= 'Z' ? 0.6f : 0.5f;
  int texts = 0, same = 0, over = 0, wide = 0, larger = 0, kept = 0, tried = 0, grown = 0, all = 0;
  for (uint32_t i = 0; i < h[2]; ++i) {
    uint32_t e[4];
    std::memcpy(e, d.data() + 24 + 16 * i, sizeof(e));
    const char* s = d.data() + pool + e[3];
    ++texts;
    for (const float cells : {8.f, 16.f, 25.f, 0.f}) {
      for (const float lines : {0.f, 2.f, 3.f}) {
        const float room = cells * 16;
        const Fitted one = Fit(s, m, 1, 0, 0, room, 16, lines);
        // As it was before the slider.
        float scale = 1;
        Layout l = Break(s, m, 0, 0, cells);
        while (lines > 0 && l.widths.size() * scale > lines + 0.01f && scale > 0.6f) scale -= 0.025f, l = Break(s, m, 0, 0, cells / scale);
        same += std::abs(one.scale - scale) > 0.001f || one.l.widths != l.widths || (scale < 1 && one.even);
        const float limit = lines > 0 ? lines : static_cast<float>(Break(s, m, 0, 0, cells).widths.size());
        for (const float w : {0.75f, 0.9f, 1.1f, 1.25f}) {
          const Fitted g = Fit(s, m, w, 0, 0, room, 16, lines);
          ++tried;
          over += g.scale > 0.6f && g.l.widths.size() * std::min(g.scale, 1.f) > limit + 0.01f;
          wide += cells > 0 && Widest(g.l) * 16 * g.scale > room + 0.5f;
          larger += g.scale > w + 0.001f || (w > 1 && g.scale < one.scale - 0.001f);
          if (w == 1.25f) ++all, grown += g.scale > one.scale + 0.01f;
          if (cells > 0 || lines > 0) continue;
          // A window made to the measure of the text: drawing in it must come to the same lines.
          const Fitted again = Fit(s, m, w, 0, 0, std::ceil(Widest(g.l) * 16 * g.scale), 16, 0);
          if (again.l.widths.size() != g.l.widths.size() && kept++ < 4)
            std::printf("      wanted %.2f measured %.3f %zu lines %.1f, drawn %.3f %zu lines: %.150s\n", w, g.scale, g.l.widths.size(),
                        Widest(g.l) * 16 * g.scale, again.scale, again.l.widths.size(), s);
        }
      }
    }
  }
  std::printf("      %d texts, %d layouts; at 125%% larger in %d of %d\n", texts, tried, grown, all);
  Expect(same == 0, "at 100% every text stands as before: " + std::to_string(same) + " differ");
  Expect(over == 0, "no text has more lines than its box holds: " + std::to_string(over));
  Expect(wide == 0, "no line is wider than its box: " + std::to_string(wide));
  Expect(larger == 0, "never above the wanted size, never below the normal one when larger is wanted: " + std::to_string(larger));
  Expect(kept == 0, "measured and drawn lines agree: " + std::to_string(kept));
}
}  // namespace

int main(int argc, char** argv) {
  using namespace dw5;
  using namespace dw5::script;
  if (argc < 2) return 2;
  if (argc > 2) ScaleChecks(argv[2]);
  Read_o = &Game;
  const auto read = [](const std::string& line) {
    char buffer[128];
    memset(buffer, 0x55, sizeof(buffer));
    Hook_Read(buffer, line.c_str(), 0, 0, 0);
    bool inside = false;
    for (int i = 0; i < 100; ++i) inside |= buffer[i] == 0;
    bool clean = true;
    for (int i = 100; i < 128; ++i) clean &= buffer[i] == 0x55;
    return inside && clean ? std::string(buffer) : std::string("(written past the end)");
  };
  const std::string head = "54\x1bIF" "Cao Cao\x1bR: ";
  std::string us;  // line 1897 as it is on the US disc, without the head and the number: from the file, not from here
  {
    std::ifstream f(argv[1], std::ios::binary);
    for (std::string l; std::getline(f, l);)
      if (l.rfind("01897\t" + head, 0) == 0) us = l.substr(6 + head.size(), l.find("@01897") - 6 - head.size());
  }
  Expect(us.size() > 3, "line 1897 is in the file");
  const bool loaded = Load();
  Expect(loaded, "the script is there");
  g_choice.value = 1;
  VoiceLanguage = [] { return 1; };
  g_language = true;
  Expect(!Active(), "with the English voices nothing is active");
  g_language = false;
  Expect(!Active(), "without the game's voice setting nothing is active");
  int lines = 0, past = 0, other = 0;
  std::ifstream f(argv[1], std::ios::binary);
  size_t longest = 0;
  for (std::string l; std::getline(f, l); ++lines) {
    const size_t tab = l.find('\t');
    const std::string line = l.substr(tab + 1), out = read(line);
    g_voice = -1;
    read(line);
    past += out[0] == '(';
    other += g_voice != atoi(l.c_str());
    // The name comes on top: 11 letters where "%s" stands.
    longest = std::max(longest, out.size());
    const std::string shown = strings::Expand(out.c_str());
    char whole[1024];
    Game(whole, line.c_str(), 1, 0, 0);
    if (shown != whole) ++other;
  }
  Expect(lines > 1000, std::to_string(lines) + " US lines read");
  Expect(!past, std::to_string(past) + " lines written past the game's 100 bytes");
  Expect(!other, std::to_string(other) + " lines changed or with another voice");
  Expect(longest < 88, "longest line handed to the game: " + std::to_string(longest));
  if (loaded) {
    const char* text = Spoken(1897, us.c_str(), us.size());
    Expect(text && strstr(text, "this Xia Pi shall be your grave"), std::string("line 1897: ") + (text ? text : "none"));
    Expect(!Spoken(1897, us.c_str(), us.size() - 1) && !Spoken(1898, us.c_str(), us.size()), "another text or number: none of ours");
    for (size_t i = 1; i < g_line_count; ++i)
      if (g_lines[i].voice < g_lines[i - 1].voice) Expect(false, "the lines are not in order");
    g_language = true;
    VoiceLanguage = [] { return 0; };
    g_voice = 0;
    const std::string out = strings::Expand(read(head + us + "@01897").c_str());
    Expect(g_voice == 1897 && out.find(": \x1b" "C3Lu Bu\x1bR, this Xia Pi") != std::string::npos && out.rfind("\x1b" "C3Cao Cao\x1bR: ", 0) == 0,
           "in the battle: " + out);
    g_choice.value = 0;
    Expect(strings::Expand(read(head + us + "@01897").c_str()) == "\x1b" "C3Cao Cao\x1bR: \x1b" "C3" + us.substr(3),
           "switched to the US script: the US line");
  }
  std::printf("%d failed\n", g_failed);
  return g_failed != 0;
}
