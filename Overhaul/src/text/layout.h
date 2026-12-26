#pragma once
#include <cstdint>
#include <string>
#include <vector>

// Line breaking for strings with English in them. Pure logic: no game memory, no
// graphics, so tests/text_test.cpp can run it over the whole script.
namespace dw5::text {

inline bool IsLead(uint8_t c) { return c >= 0xA1 && c <= 0xFA; }  // the game's own test for a Chinese character

// Whether the string has anything the game's font code would leave blank.
inline bool HasEnglish(const char* s) {
  for (auto* p = reinterpret_cast<const uint8_t*>(s); *p; ++p) {
    if (*p == 0x1b) {  // ESC C<colour>, ESC R, ESC M<icon>
      if (!p[1]) return false;
      ++p;
      if (*p != 'R' && p[1]) ++p;
    } else if (IsLead(*p)) {
      if (!p[1]) return false;
      ++p;
    } else if (*p > 0x20 && *p < 0x7f && (*p < '0' || *p > '9')) {
      return true;
    }
  }
  return false;
}

// Widths are in cells: 1 = one Chinese character.
struct Metrics {
  float ascii[128] = {};
};

struct Run {
  std::string ascii;  // empty for a Chinese character or a button icon
  int code = 0;       // Big5 code, 0 for an icon
  int colour = -1;    // -1 = the string's default
  int line = 0;
  float x = 0, w = 0;
};

struct Layout {
  std::vector<Run> runs;
  std::vector<float> widths;  // right edge of each line, from the text box's left
};

// first_x: where the first line starts; indent: where wrapped lines start; limit: right edge (<= 0: never wrap).
inline Layout Break(const char* str, const Metrics& m, float first_x, float indent, float limit, int colour = -1) {
  Layout out;
  if (limit > 0) limit += 0.01f;  // a box made for the text's own width must hold it, whatever the rounding
  out.widths.push_back(first_x);
  float x = first_x;
  int line = 0, col = colour;
  bool line_empty = true;
  auto newline = [&] {
    ++line;
    x = indent;
    out.widths.push_back(x);
    line_empty = true;
  };
  auto extend = [&](float to) {
    x = to;
    if (x > out.widths[line]) out.widths[line] = x;
  };
  auto add_ascii = [&](const char* s, size_t n, float w) {
    Run* r = out.runs.empty() ? nullptr : &out.runs.back();
    if (!r || r->ascii.empty() || r->line != line || r->colour != col) {
      out.runs.push_back({});
      r = &out.runs.back();
      r->colour = col, r->line = line, r->x = x;
    }
    r->ascii.append(s, n);
    r->w += w;
  };
  auto* p = reinterpret_cast<const uint8_t*>(str);
  // Width of the unbreakable piece starting at q (codes inside a word do not end it).
  auto word = [&](const uint8_t* q) {
    float w = 0;
    while (*q && *q != ' ' && *q != '\n' && !IsLead(*q)) {
      if (*q == 0x1b) {
        if (!q[1]) break;
        q += (q[1] != 'R' && q[2]) ? 3 : 2;
        continue;
      }
      if (*q < 128) w += m.ascii[*q];
      ++q;
    }
    return w;
  };
  bool at_word_start = true;
  while (*p) {
    const uint8_t c = *p;
    if (c == '\n') {
      newline();
      ++p;
      if (*p == ' ') ++p;
      at_word_start = true;
    } else if (c == 0x1b) {
      if (!p[1]) break;
      const uint8_t k = p[1];
      p += 2;
      if (k == 'R') {
        col = colour;
      } else if (*p) {
        if (k == 'C') col = (*p - '0') & 7;
        if (k == 'M') {
          out.runs.push_back({});
          Run& r = out.runs.back();
          r.colour = col, r.line = line, r.x = x, r.w = 1;
          extend(x + 1);
        }
        ++p;
      }
    } else if (IsLead(c)) {
      if (!p[1]) break;
      if (limit > 0 && !line_empty && x + 1 > limit) newline();
      out.runs.push_back({});
      Run& r = out.runs.back();
      r.code = c << 8 | p[1], r.colour = col, r.line = line, r.x = x, r.w = 1;
      extend(x + 1);
      line_empty = false;
      at_word_start = true;
      p += 2;
    } else if (c == ' ') {
      if (!line_empty) {  // no spaces at the start of a line
        const char sp = ' ';
        add_ascii(&sp, 1, m.ascii[32]);
        x += m.ascii[32];  // a trailing space does not widen the box
      }
      ++p;
      at_word_start = true;
    } else {
      if (at_word_start && limit > 0 && !line_empty && x + word(p) > limit) newline();
      at_word_start = false;
      if (c < 128 && c > 0x20) {
        const float w = m.ascii[c];
        if (limit > 0 && !line_empty && x + w > limit) newline();  // a single word longer than the line
        const char ch = static_cast<char>(c);
        add_ascii(&ch, 1, w);
        extend(x + w);
        line_empty = false;
      }
      ++p;
    }
  }
  return out;
}

inline float Widest(const Layout& l) {
  float w = 0;
  for (float v : l.widths) w = v > w ? v : w;
  return w;
}

// A text laid out in the size the player wants, or the largest below it that fits.
struct Fitted {
  Layout l;           // in cells of char_w * scale
  float scale = 1;
  bool even = true;   // the lines stand as far apart as in the game's own size
};
// wanted: 1 = the game's own size. first, indent, room: units of the screen, as char_w, the width of a Chinese character.
// lines: how many the box holds, 0 = not known, then as many as in the normal size.
inline Fitted Fit(const char* str, const Metrics& m, float wanted, float first, float indent, float room, float char_w, float lines) {
  const auto at = [&](float s) { return Break(str, m, first / (char_w * s), indent / (char_w * s), room / (char_w * s), -1); };
  Fitted f;
  int steps = static_cast<int>(wanted * 40 + 0.5f);  // of 2.5 %, so that the normal size is met exactly on the way down
  f.scale = steps / 40.f;
  f.l = at(f.scale);
  const bool known = lines > 0;
  if (!known) lines = static_cast<float>(f.scale == 1 ? f.l.widths.size() : at(1).widths.size());
  // Larger letters keep the distance of the lines, there is air between them; smaller ones may move together.
  const auto fits = [&] {
    if (static_cast<float>(f.l.widths.size()) * (f.scale < 1 ? f.scale : 1) > lines + 0.01f) return false;
    return known || f.scale <= 1 || Widest(f.l) * char_w * f.scale <= 480;  // a window the game makes to the measure of the text
  };
  while (!fits() && steps > 23) f.scale = --steps / 40.f, f.l = at(f.scale);
  // At the normal setting everything is drawn as it always was: what had to shrink stands closer together.
  f.even = (wanted != 1 || steps == 40) && static_cast<float>(f.l.widths.size()) <= lines + 0.01f;
  return f;
}

}  // namespace dw5::text
