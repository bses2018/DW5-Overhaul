// Copyright (c) 2026 the makers of Dynasty Warriors 5 Ultimate Definitive Edition. GNU General Public License, version 3.
#include "dw5_textures.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <string>
#include <vector>

#include <xxhash.h>

#include <rex/cvar.h>
#include <rex/logging.h>

#include "dw5_icons.h"

REXCVAR_DEFINE_INT32(dw5_buttons, 0, "Dynasty Warriors 5", "Button pictures: 0 as on the disc (Xbox), 1 PlayStation");

namespace rex::graphics::dw5 {
namespace {

// The sheets that hold button pictures, by the checksum of their data on the European disc, and where in them.
struct Place {
  Icon icon;
  int16_t x0, y0, x1, y1;  // emptied first
  float cx, cy, size;
};
const std::vector<Place> kHints = {
    {Icon::kCircle, 288, 504, 318, 535, 303.2f, 519, 28.5f},  {Icon::kCross, 319, 504, 347, 535, 333.4f, 519, 25.5f},
    {Icon::kCross, 348, 504, 378, 535, 363.2f, 519, 28.5f},   {Icon::kTriangle, 378, 504, 408, 535, 393.2f, 519, 28.5f},
    {Icon::kSquare, 408, 504, 438, 535, 423.2f, 519, 28.5f},  {Icon::kDpad, 438, 504, 468, 534, 453.2f, 519, 28.5f},
    {Icon::kDpadSides, 468, 504, 498, 534, 483, 519, 28.5f},  {Icon::kDpadUpDown, 498, 504, 528, 534, 512.8f, 519, 28.5f},
    {Icon::kL1, 288, 536, 319, 561, 304, 548.4f, 28},         {Icon::kL2, 320, 536, 346, 564, 333, 549.6f, 28},
    {Icon::kR1, 348, 536, 379, 561, 364, 548.4f, 28},         {Icon::kR2, 383, 536, 408, 564, 395, 549.6f, 28},
    {Icon::kSelect, 468, 534, 500, 550, 484.6f, 541.7f, 28}, {Icon::kNone, 500, 534, 503, 543, 0, 0, 0},
};
const std::vector<Place> kGallery = {
    {Icon::kDpad, 31, 3, 61, 34, 45.6f, 18, 27},     {Icon::kL1, 0, 78, 31, 104, 16, 90.6f, 27},      {Icon::kR1, 31, 78, 61, 104, 46, 90.6f, 27},
    {Icon::kSquare, 31, 110, 61, 142, 45.6f, 126, 27.5f}, {Icon::kTriangle, 31, 146, 61, 178, 45.6f, 162, 27.5f},
};
const std::vector<Place> kTabs = {{Icon::kTabL1, 0, 0, 48, 36, 24, 18, 28}, {Icon::kTabR1, 0, 36, 48, 72, 24, 54, 28}};
const std::vector<Place> kPad = {{Icon::kPad, 0, 0, 512, 256, 0, 0, 28}}, kPadLines = {{Icon::kPadLines, 0, 0, 512, 256, 0, 0, 28}};
struct Sheet {
  uint64_t sum;
  uint32_t width, height;
  const std::vector<Place>* places;
};
const Sheet kSheets[] = {{0x01f289a19307f4a1, 1024, 1024, &kHints}, {0xafed119a421c7cdc, 1024, 1024, &kHints},  // English
                         {0x89cbd30a82e8e360, 1024, 1024, &kHints},  {0x7b4ea4f7abc14fde, 1024, 1024, &kHints},  // French
                         {0x729d4e2ea5dbe991, 1024, 1024, &kHints},  {0x1534d47c444d1a22, 1024, 1024, &kHints},  // German
                         {0xc47562458dc3660b, 256, 256, &kGallery},  {0x9ddc2fe7e689d90d, 256, 256, &kGallery},  // English, French
                         {0x7e4841fced4b6b5c, 256, 256, &kGallery},  {0xd7cdd4fd65957fd2, 64, 128, &kTabs},      // German; pages
                         {0xc0d6f9722ab78efc, 512, 256, &kPad},      {0x5a0ef5a20043c70e, 512, 256, &kPadLines}};
constexpr uint32_t kDxt5 = 20;

// ---- blocks of 4 x 4 (DXT5; the disc has each pair of bytes swapped) ------------------------------------------------
uint32_t Pack565(const float* c) {
  const auto q = [](float v, int n) { return static_cast<uint32_t>(std::clamp(v * n / 255 + .5f, 0.f, static_cast<float>(n))); };
  return q(c[2], 31) << 11 | q(c[1], 63) << 5 | q(c[0], 31);
}
void Colours(uint32_t a, uint32_t b, int out[4][3]) {  // blue, green, red
  const uint32_t v[2] = {a, b};
  for (int i = 0; i < 2; ++i) {
    const int r = v[i] >> 11, g = v[i] >> 5 & 63, bl = v[i] & 31;
    out[i][0] = bl << 3 | bl >> 2, out[i][1] = g << 2 | g >> 4, out[i][2] = r << 3 | r >> 2;
  }
  for (int k = 0; k < 3; ++k) out[2][k] = (2 * out[0][k] + out[1][k]) / 3, out[3][k] = (out[0][k] + 2 * out[1][k]) / 3;
}
void Alphas(int a, int b, int out[8]) {
  out[0] = a, out[1] = b;
  if (a > b) for (int i = 1; i < 7; ++i) out[i + 1] = ((7 - i) * a + i * b) / 7;
  else {
    for (int i = 1; i < 5; ++i) out[i + 1] = ((5 - i) * a + i * b) / 5;
    out[6] = 0, out[7] = 255;
  }
}

void Decode(const uint8_t* in, uint8_t px[16][4]) {
  int al[8], c[4][3];
  Alphas(in[0], in[1], al);
  uint64_t ai = 0;
  for (int i = 0; i < 6; ++i) ai |= static_cast<uint64_t>(in[2 + i]) << (8 * i);
  Colours(in[8] | in[9] << 8, in[10] | in[11] << 8, c);
  for (int i = 0; i < 16; ++i) {
    const int k = in[12 + i / 4] >> (i % 4 * 2) & 3;
    for (int n = 0; n < 3; ++n) px[i][n] = static_cast<uint8_t>(c[k][n]);
    px[i][3] = static_cast<uint8_t>(al[ai >> (3 * i) & 7]);
  }
}

void Encode(const uint8_t px[16][4], uint8_t* out) {
  int lo = 255, hi = 0, al[8];
  for (int i = 0; i < 16; ++i) lo = std::min<int>(lo, px[i][3]), hi = std::max<int>(hi, px[i][3]);
  if (hi == lo) hi == 255 ? --lo : ++hi;
  out[0] = static_cast<uint8_t>(hi), out[1] = static_cast<uint8_t>(lo);
  Alphas(hi, lo, al);
  uint64_t ai = 0;
  for (int i = 0; i < 16; ++i) {
    int best = 0;
    for (int k = 1; k < 8; ++k) if (std::abs(al[k] - px[i][3]) < std::abs(al[best] - px[i][3])) best = k;
    ai |= static_cast<uint64_t>(best) << (3 * i);
  }
  for (int i = 0; i < 6; ++i) out[2 + i] = static_cast<uint8_t>(ai >> (8 * i));
  // Colours: every pair of the block's own colours as ends, the best one wins. What cannot be seen does not count.
  uint32_t best_a = 0, best_b = 0, bits = 0;
  float least = 1e30f;
  uint32_t own[16];
  int count = 0;
  for (int i = 0; i < 16; ++i) {
    const float e[3] = {static_cast<float>(px[i][0]), static_cast<float>(px[i][1]), static_cast<float>(px[i][2])};
    if (px[i][3] && std::find(own, own + count, Pack565(e)) == own + count) own[count++] = Pack565(e);
  }
  for (int p = 0; p < count; ++p)
    for (int q = p; q < count; ++q) {
      uint32_t a = own[p], b = own[q];
      if (a < b) std::swap(a, b);
      int c[4][3];
      Colours(a, b, c);
      float sum = 0;
      uint32_t idx = 0;
      for (int i = 0; i < 16 && sum < least; ++i) {
        float near = 1e30f;
        int k = 0;
        for (int j = 0; j < 4; ++j) {
          float d = 0;
          for (int n = 0; n < 3; ++n) d += static_cast<float>((c[j][n] - px[i][n]) * (c[j][n] - px[i][n]));
          if (d < near) near = d, k = j;
        }
        sum += near * px[i][3];
        idx |= static_cast<uint32_t>(k) << (2 * i);
      }
      if (sum < least) least = sum, best_a = a, best_b = b, bits = idx;
    }
  if (best_a == best_b) bits = 0;
  out[8] = static_cast<uint8_t>(best_a), out[9] = static_cast<uint8_t>(best_a >> 8);
  out[10] = static_cast<uint8_t>(best_b), out[11] = static_cast<uint8_t>(best_b >> 8);
  std::memcpy(out + 12, &bits, 4);
}

// ---- painting ---------------------------------------------------------------------------------------------------------
struct Painted {
  const Sheet* sheet;
  Seen t;
  uint8_t* data;
  std::vector<std::pair<uint32_t, std::vector<uint8_t>>> disc, ours;  // offset and 16 bytes of each block that changes
  int style;                                                       // what is in the data now
};
std::vector<Painted> g_painted;

uint32_t BlockAt(const Seen& t, uint32_t x, uint32_t y) {  // XGAddress2DTiledOffset, blocks of 16 bytes
  if (!t.tiled) return y * t.row_bytes + x * 16;
  const uint32_t aw = t.row_bytes / 16, macro = ((x >> 5) + (y >> 5) * (aw >> 5)) << 11, micro = ((x & 7) + ((y & 6) << 2)) << 4;
  const uint32_t off = macro + ((micro & ~15u) << 1) + (micro & 15) + ((y & 8) << 7) + ((y & 1) << 4);
  return ((off & ~511u) << 3) + ((off & 448) << 2) + (off & 63) + ((y & 16) << 7) + ((((y & 8) >> 2) + (x >> 3) & 3) << 6);
}

void Swap(const uint8_t* in, uint8_t* out, uint32_t endian) {
  const int turn = endian == 1 ? 1 : endian == 2 ? 3 : 0;
  for (int i = 0; i < 16; ++i) out[i] = in[i ^ turn];
}

void Prepare(Painted& p) {
  const uint32_t bw = p.t.width / 4, bh = p.t.height / 4;
  std::vector<uint8_t> touched(static_cast<size_t>(bw) * bh);
  std::vector<uint32_t> px(static_cast<size_t>(p.t.width) * p.t.height);
  for (const Place& a : *p.sheet->places)
    for (int y = a.y0 / 4; y <= (a.y1 - 1) / 4; ++y)
      for (int x = a.x0 / 4; x <= (a.x1 - 1) / 4; ++x) {
        uint8_t& done = touched[static_cast<size_t>(y) * bw + x];
        if (done) continue;
        done = 1;
        const uint32_t at = BlockAt(p.t, x, y);
        uint8_t b[16], c[16][4];
        Swap(p.data + at, b, p.t.endian);
        Decode(b, c);
        for (int i = 0; i < 16; ++i) std::memcpy(&px[static_cast<size_t>(y * 4 + i / 4) * p.t.width + x * 4 + i % 4], c[i], 4);
        p.disc.emplace_back(at, std::vector<uint8_t>(p.data + at, p.data + at + 16));
      }
  for (const Place& a : *p.sheet->places)
    for (int y = a.y0; y < a.y1; ++y) std::fill_n(&px[static_cast<size_t>(y) * p.t.width + a.x0], a.x1 - a.x0, 0u);
  for (const Place& a : *p.sheet->places)
    if (!DrawIcon(px.data(), static_cast<int>(p.t.width), static_cast<int>(p.t.height), a.icon, a.cx, a.cy, a.size)) return;
  for (uint32_t y = 0; y < bh; ++y)
    for (uint32_t x = 0; x < bw; ++x) {
      if (!touched[static_cast<size_t>(y) * bw + x]) continue;
      uint8_t c[16][4], b[16], s[16];
      for (int i = 0; i < 16; ++i) std::memcpy(c[i], &px[static_cast<size_t>(y * 4 + i / 4) * p.t.width + x * 4 + i % 4], 4);
      Encode(c, b);
      Swap(b, s, p.t.endian);
      p.ours.emplace_back(BlockAt(p.t, x, y), std::vector<uint8_t>(s, s + 16));
    }
}

bool Has(const Painted& p, int style) {
  for (const auto& [at, block] : style ? p.ours : p.disc)
    if (std::memcmp(p.data + at, block.data(), 16)) return false;
  return true;
}

void Paint(Painted& p, int style) {
  for (const auto& [at, block] : style ? p.ours : p.disc) std::memcpy(p.data + at, block.data(), 16);
  p.style = style;
}

int Wanted() { return REXCVAR_GET(dw5_buttons) == 1 ? 1 : 0; }

uint64_t Sum(const Seen& t, const uint8_t* data) {  // without what lies between the rows of a small picture
  const uint32_t used = t.width / 4 * 16, rows = t.height / 4;
  if (t.tiled || t.format != kDxt5 || used >= t.row_bytes) return XXH3_64bits(data, t.size);
  std::vector<uint8_t> v;
  v.reserve(static_cast<size_t>(used) * rows);
  for (uint32_t y = 0; y < rows; ++y) v.insert(v.end(), data + y * t.row_bytes, data + y * t.row_bytes + used);
  return XXH3_64bits(v.data(), v.size());
}

void Dump(const Seen& t, const uint8_t* data, uint64_t sum) {
  // To find a picture of the game: DW5_TEXTURE_DUMP names a folder that gets one file for each texture, the seven numbers
  // of Seen and the data as the game has it.
  static const std::string folder = [] {
    const char* v = std::getenv("DW5_TEXTURE_DUMP");
    return std::string(v ? v : "");
  }();
  if (folder.empty()) return;
  if (!sum) sum = Sum(t, data);
  char name[64];
  std::snprintf(name, sizeof(name), "/%016llx_%ux%u_%u.bin", static_cast<unsigned long long>(sum), t.width, t.height, t.format);
  const std::string path = folder + name;
  if (FILE* there = std::fopen(path.c_str(), "rb")) {
    std::fclose(there);
    return;
  }
  if (FILE* f = std::fopen(path.c_str(), "wb")) {
    std::fwrite(&t, sizeof(t), 1, f);
    std::fwrite(data, 1, t.size, f);
    std::fclose(f);
  }
}

}  // namespace

bool OnTexture(const Seen& t, uint8_t* data) {
  if (!data || !t.size) return false;
  uint64_t sum = 0;
  if (t.format == kDxt5 && std::any_of(std::begin(kSheets), std::end(kSheets), [&](const Sheet& s) { return s.width == t.width && s.height == t.height; })) {
    sum = Sum(t, data);
    for (const Sheet& s : kSheets) {
      if (s.sum != sum || s.width != t.width || s.height != t.height) continue;
      std::erase_if(g_painted, [&](const Painted& p) { return p.data == data; });
      Painted p{&s, t, data, {}, {}, 0};
      Prepare(p);
      if (p.ours.size() == p.disc.size()) {
        REXLOG_INFO("dw5: a sheet with button pictures, {}x{}, {} blocks", t.width, t.height, p.ours.size());
        Dump(t, data, sum);
        if (Wanted()) Paint(p, 1);
        g_painted.push_back(std::move(p));
        return Wanted() != 0;
      }
      return false;
    }
  }
  Dump(t, data, sum);
  return false;
}

void OnFrame(const std::function<void(uint32_t, uint32_t)>& changed) {
  const int want = Wanted();
  // Only while the sheet is still what we left there: the game may have put something else in its place.
  for (Painted& p : g_painted)
    if (p.style != want && Has(p, p.style)) Paint(p, want), changed(p.t.address, p.t.size);
}

}  // namespace rex::graphics::dw5
