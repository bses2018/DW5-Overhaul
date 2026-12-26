// What hd_world.py does for each pixel: colours put right after the upscaler, smaller levels, DXT1 and DXT5.
// gcc -O3 -march=x86-64-v3 -ffast-math -shared -static -o texcook.dll texcook.c
// For processors without AVX2: gcc -O3 -march=x86-64-v2 -ffast-math -shared -static -o texcook_sse.dll texcook.c
#include <stdint.h>
#include <stdlib.h>
#include <string.h>
#include <math.h>
#define API __declspec(dllexport)
typedef uint8_t u8;
static inline float cl(float v, float a, float b) { return v < a ? a : v > b ? b : v; }
static inline u8 b8(float v) { return (u8)(cl(v, 0, 255) + .5f); }

// big: W x H x n, k times small: w x h x n. big is changed so that it gives small again when it is averaged down.
API void correct(u8 *big, const u8 *small, int w, int h, int n, int k, int turns) {
  int W = w * k, i, x, y, c, t;
  float *e = malloc(sizeof(float) * w * h * n);
  for (t = 0; t < turns; t++) {
    for (y = 0; y < h; y++) for (x = 0; x < w; x++) for (c = 0; c < n; c++) {
      int s = 0;
      for (i = 0; i < k; i++) for (int j = 0; j < k; j++) s += big[((y * k + i) * (size_t)W + x * k + j) * n + c];
      e[(y * (size_t)w + x) * n + c] = small[(y * (size_t)w + x) * n + c] - (float)s / (k * k);
    }
    for (y = 0; y < h * k; y++) {
      float fy = (y + .5f) / k - .5f; int y0 = (int)floorf(fy), y1 = y0 + 1; float ty = fy - y0;
      if (y0 < 0) y0 = 0; if (y1 >= h) y1 = h - 1;
      const float *r0 = e + (size_t)y0 * w * n, *r1 = e + (size_t)y1 * w * n; u8 *o = big + (size_t)y * W * n;
      for (x = 0; x < W; x++) {
        float fx = (x + .5f) / k - .5f; int x0 = (int)floorf(fx), x1 = x0 + 1; float tx = fx - x0;
        if (x0 < 0) x0 = 0; if (x1 >= w) x1 = w - 1;
        for (c = 0; c < n; c++) {
          float v = (r0[x0 * n + c] * (1 - tx) + r0[x1 * n + c] * tx) * (1 - ty) + (r1[x0 * n + c] * (1 - tx) + r1[x1 * n + c] * tx) * ty;
          o[x * n + c] = b8(o[x * n + c] + v);
        }
      }
    }
  }
  free(e);
}

// Half the size, RGBA. weighted: colours count as much as they can be seen (pictures of the menus).
API void halve(const u8 *a, int w, int h, u8 *o, int weighted) {
  int W = w > 1 ? w / 2 : 1, H = h > 1 ? h / 2 : 1, dx = w > 1, dy = h > 1;
  for (int y = 0; y < H; y++) for (int x = 0; x < W; x++) {
    const u8 *p[4]; int X = dx ? 2 * x : x, Y = dy ? 2 * y : y;
    p[0] = a + ((size_t)Y * w + X) * 4; p[1] = p[0] + 4 * dx; p[2] = p[0] + (size_t)4 * w * dy; p[3] = p[2] + 4 * dx;
    int s = p[0][3] + p[1][3] + p[2][3] + p[3][3]; u8 *q = o + ((size_t)y * W + x) * 4;
    for (int c = 0; c < 3; c++) q[c] = weighted && s ? (p[0][c] * p[0][3] + p[1][c] * p[1][3] + p[2][c] * p[2][3] + p[3][c] * p[3][3] + s / 2) / s
                                                     : (p[0][c] + p[1][c] + p[2][c] + p[3][c] + 2) / 4;
    q[3] = (s + 2) / 4;
  }
}

// The colours of what can be seen carried on under what cannot (alpha up to 24): pull and push. RGBA in place, alpha stays.
API void bleed(u8 *a, int w, int h) {
  int lw[16], lh[16], n = 0, x, y, c; float *l[16];
  lw[0] = w; lh[0] = h; l[0] = malloc(sizeof(float) * 4 * w * h);
  for (x = 0; x < w * h; x++) { float s = a[x * 4 + 3] > 24 ? a[x * 4 + 3] / 255.f : 0; for (c = 0; c < 3; c++) l[0][x * 4 + c] = a[x * 4 + c] * s; l[0][x * 4 + 3] = s; }
  while (lw[n] > 1 || lh[n] > 1) {
    int W = (lw[n] + 1) / 2, H = (lh[n] + 1) / 2; float *o = calloc((size_t)W * H * 4, sizeof(float));
    for (y = 0; y < lh[n]; y++) for (x = 0; x < lw[n]; x++) for (c = 0; c < 4; c++) o[((y / 2) * W + x / 2) * 4 + c] += l[n][(y * lw[n] + x) * 4 + c];
    n++; lw[n] = W; lh[n] = H; l[n] = o;
  }
  for (int i = n - 1; i >= 0; i--) for (y = 0; y < lh[i]; y++) for (x = 0; x < lw[i]; x++) {
    float *p = l[i] + (y * lw[i] + x) * 4;
    if (p[3] < 1e-4f) { const float *q = l[i + 1] + ((y / 2) * lw[i + 1] + x / 2) * 4; if (q[3] > 0) for (c = 0; c < 4; c++) p[c] = q[c] / q[3] * 1e-3f; }
  }
  for (x = 0; x < w * h; x++) if (a[x * 4 + 3] <= 24 && l[0][x * 4 + 3] > 0) for (c = 0; c < 3; c++) a[x * 4 + c] = b8(l[0][x * 4 + c] / l[0][x * 4 + 3]);
  for (int i = 0; i <= n; i++) free(l[i]);
}

static uint16_t p565(const float *c) { return (uint16_t)((int)(cl(c[0], 0, 255) * 31 / 255 + .5f) << 11 | (int)(cl(c[1], 0, 255) * 63 / 255 + .5f) << 5 | (int)(cl(c[2], 0, 255) * 31 / 255 + .5f)); }
static void u565(uint16_t p, float *c) { int r = p >> 11, g = p >> 5 & 63, b = p & 31; c[0] = r << 3 | r >> 2; c[1] = g << 2 | g >> 4; c[2] = b << 3 | b >> 2; }

static float choose(const float c[16][3], const float *wt, uint16_t p0, uint16_t p1, uint32_t *bits) {
  float pal[4][3], err = 0; uint32_t b = 0; u565(p0, pal[0]); u565(p1, pal[1]);
  for (int k = 0; k < 3; k++) { pal[2][k] = (2 * pal[0][k] + pal[1][k]) / 3; pal[3][k] = (pal[0][k] + 2 * pal[1][k]) / 3; }
  for (int i = 0; i < 16; i++) {
    float best = 1e30f; int j = 0;
    for (int q = 0; q < 4; q++) { float r = c[i][0] - pal[q][0], g = c[i][1] - pal[q][1], u = c[i][2] - pal[q][2], d = r * r * .9f + g * g * 1.4f + u * u * .7f; if (d < best) best = d, j = q; }
    err += best * wt[i]; b |= (uint32_t)j << (2 * i);
  }
  *bits = b; return err;
}

static void colour(const float c[16][3], const float *wt, u8 *o) {
  float m[3] = {0}, s = 0, v[6] = {0}, ax[3] = {.5f, .7f, .5f};
  for (int i = 0; i < 16; i++) { s += wt[i]; for (int k = 0; k < 3; k++) m[k] += c[i][k] * wt[i]; }
  for (int k = 0; k < 3; k++) m[k] /= s;
  for (int i = 0; i < 16; i++) { float r = c[i][0] - m[0], g = c[i][1] - m[1], b = c[i][2] - m[2], w = wt[i]; v[0] += r * r * w; v[1] += r * g * w; v[2] += r * b * w; v[3] += g * g * w; v[4] += g * b * w; v[5] += b * b * w; }
  for (int t = 0; t < 8; t++) { float x = v[0] * ax[0] + v[1] * ax[1] + v[2] * ax[2], y = v[1] * ax[0] + v[3] * ax[1] + v[4] * ax[2], z = v[2] * ax[0] + v[4] * ax[1] + v[5] * ax[2], n = sqrtf(x * x + y * y + z * z); if (n < 1e-6f) break; ax[0] = x / n; ax[1] = y / n; ax[2] = z / n; }
  float lo = 1e9f, hi = -1e9f;
  for (int i = 0; i < 16; i++) if (wt[i] > .02f * s / 16) { float t = (c[i][0] - m[0]) * ax[0] + (c[i][1] - m[1]) * ax[1] + (c[i][2] - m[2]) * ax[2]; if (t < lo) lo = t; if (t > hi) hi = t; }
  if (hi < lo) hi = lo = 0;
  uint16_t b0 = 0, b1 = 0; uint32_t bb = 0; float be = 1e30f;
  for (int start = 0; start < 2; start++) {
    float in = start ? (hi - lo) / 16 : 0, e0[3], e1[3];
    for (int k = 0; k < 3; k++) e0[k] = m[k] + ax[k] * (hi - in), e1[k] = m[k] + ax[k] * (lo + in);
    for (int turn = 0; turn < 3; turn++) {
      uint16_t p0 = p565(e0), p1 = p565(e1); uint32_t bits;
      if (p0 < p1) { uint16_t t = p0; p0 = p1; p1 = t; }
      float err = choose(c, wt, p0, p1, &bits); if (p0 == p1) bits = 0;
      if (err < be) be = err, b0 = p0, b1 = p1, bb = bits; else if (turn) break;
      // the best ends for this choice
      static const float W[4] = {1, 0, 2 / 3.f, 1 / 3.f}; float aa = 0, ab = 0, bq = 0, x[3] = {0}, y[3] = {0};
      for (int i = 0; i < 16; i++) { float q = W[bits >> (2 * i) & 3], r = 1 - q, w = wt[i]; aa += q * q * w; ab += q * r * w; bq += r * r * w; for (int k = 0; k < 3; k++) x[k] += q * c[i][k] * w, y[k] += r * c[i][k] * w; }
      float det = aa * bq - ab * ab; if (det < 1e-4f * s * s / 256) break;
      for (int k = 0; k < 3; k++) e0[k] = (x[k] * bq - y[k] * ab) / det, e1[k] = (y[k] * aa - x[k] * ab) / det;
    }
  }
  if (b0 == b1) { bb = 0; }                    // equal ends: in DXT1 this is the mode with a hole, number 0 is still solid
  memcpy(o, &b0, 2); memcpy(o + 2, &b1, 2); memcpy(o + 4, &bb, 4);
}

static int alphas(const u8 *a, int a0, int a1, uint64_t *bits) {
  int pal[8] = {a0, a1}, err = 0; uint64_t b = 0;
  if (a0 > a1) for (int i = 1; i < 7; i++) pal[1 + i] = ((7 - i) * a0 + i * a1) / 7;
  else { for (int i = 1; i < 5; i++) pal[1 + i] = ((5 - i) * a0 + i * a1) / 5; pal[6] = 0; pal[7] = 255; }
  for (int i = 0; i < 16; i++) { int best = 1 << 30, j = 0; for (int q = 0; q < 8; q++) { int d = a[i] - pal[q]; d *= d; if (d < best) best = d, j = q; } err += best; b |= (uint64_t)j << (3 * i); }
  *bits = b; return err;
}

// Whole levels: w, h multiples of 4, or smaller than 4 (the last ones). weighted as in halve.
API void encode(const u8 *im, int w, int h, int five, int weighted, u8 *out) {
  int bs = five ? 16 : 8;
  for (int y = 0; y < h; y += 4) for (int x = 0; x < w; x += 4, out += bs) {
    float c[16][3], wt[16]; u8 a[16];
    for (int i = 0; i < 16; i++) { int X = x + (i & 3), Y = y + (i >> 2); if (X >= w) X = X % w; if (Y >= h) Y = Y % h; const u8 *p = im + ((size_t)Y * w + X) * 4; c[i][0] = p[0]; c[i][1] = p[1]; c[i][2] = p[2]; a[i] = p[3]; wt[i] = weighted ? p[3] / 255.f + 1e-3f : 1; }
    u8 *o = out;
    if (five) {
      int lo = 255, hi = 0, l2 = 255, h2 = 0; uint64_t b, b2;
      for (int i = 0; i < 16; i++) { if (a[i] < lo) lo = a[i]; if (a[i] > hi) hi = a[i]; if (a[i] > 0 && a[i] < l2) l2 = a[i]; if (a[i] < 255 && a[i] > h2) h2 = a[i]; }
      int e = alphas(a, hi, lo, &b), a0 = hi, a1 = lo;
      if (e && (lo == 0 || hi == 255) && l2 < h2) { int f = alphas(a, l2, h2, &b2); if (f < e) b = b2, a0 = l2, a1 = h2; }
      if (hi == lo) b = 0;
      o[0] = a0; o[1] = a1; for (int i = 0; i < 6; i++) o[2 + i] = (u8)(b >> (8 * i));
      o += 8;
      if (weighted && hi <= 2) { memset(out, 0, 16); continue; }
    }
    colour(c, wt, o);
  }
}
