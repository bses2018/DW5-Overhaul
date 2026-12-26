#include "text/font.h"

#include <windows.h>

#include <cmath>

#include "gfx/atlas.h"

namespace dw5::font {
namespace {
HFONT g_font = nullptr;
HDC g_dc = nullptr;
text::Metrics g_metrics;
int g_advance[128] = {};  // real pixels
int g_baseline = 0;
}  // namespace

bool Init(const char* face, float size, int weight) {
  g_dc = CreateCompatibleDC(nullptr);
  LOGFONTA lf = {};
  lf.lfHeight = -static_cast<LONG>(std::lround(size * atlas::kScale));
  lf.lfWeight = weight;
  lf.lfCharSet = ANSI_CHARSET;
  lf.lfOutPrecision = OUT_TT_ONLY_PRECIS;
  lf.lfQuality = ANTIALIASED_QUALITY;
  strncpy_s(lf.lfFaceName, face, _TRUNCATE);
  g_font = CreateFontIndirectA(&lf);
  if (!g_dc || !g_font) return false;
  SelectObject(g_dc, g_font);
  if (!GetCharWidth32A(g_dc, 0, 127, g_advance)) return false;
  for (int c = 32; c < 127; ++c) g_metrics.ascii[c] = static_cast<float>(g_advance[c]) / (kCell * atlas::kScale);
  // Centre capitals-to-descender in the 23 visible rows of a cell.
  GLYPHMETRICS cap = {}, low = {};
  const MAT2 id = {{0, 1}, {0, 0}, {0, 0}, {0, 1}};
  GetGlyphOutlineA(g_dc, 'H', GGO_METRICS, &cap, 0, nullptr, &id);
  GetGlyphOutlineA(g_dc, 'g', GGO_METRICS, &low, 0, nullptr, &id);
  const int up = cap.gmptGlyphOrigin.y, down = static_cast<int>(low.gmBlackBoxY) - low.gmptGlyphOrigin.y;
  const int room = 23 * atlas::kScale;
  g_baseline = (room - (up + down)) / 2 + up;
  return true;
}

const text::Metrics& Widths() { return g_metrics; }

void Render(const std::string& s, uint32_t rgb, int w, int h, std::vector<uint32_t>* out) {
  out->assign(static_cast<size_t>(w) * h, rgb & 0xFFFFFF);
  BITMAPINFO bi = {};
  bi.bmiHeader.biSize = sizeof(bi.bmiHeader);
  bi.bmiHeader.biWidth = w;
  bi.bmiHeader.biHeight = -h;
  bi.bmiHeader.biPlanes = 1;
  bi.bmiHeader.biBitCount = 32;
  void* bits = nullptr;
  HBITMAP bmp = CreateDIBSection(g_dc, &bi, DIB_RGB_COLORS, &bits, nullptr, 0);
  if (!bmp) return;
  HGDIOBJ old = SelectObject(g_dc, bmp);
  SelectObject(g_dc, g_font);
  SetBkMode(g_dc, TRANSPARENT);
  SetTextColor(g_dc, RGB(255, 255, 255));
  SetTextAlign(g_dc, TA_BASELINE | TA_LEFT);
  std::vector<INT> dx;
  for (char c : s) dx.push_back(g_advance[c & 127]);
  ExtTextOutA(g_dc, 0, g_baseline, 0, nullptr, s.c_str(), static_cast<UINT>(s.size()), dx.data());
  GdiFlush();
  const auto* src = static_cast<const uint32_t*>(bits);
  for (size_t i = 0; i < out->size(); ++i) (*out)[i] |= ((src[i] >> 8) & 0xFF) << 24;
  SelectObject(g_dc, old);
  DeleteObject(bmp);
}

}  // namespace dw5::font
