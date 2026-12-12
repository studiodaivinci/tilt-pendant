// Shared drawing helpers for the pendant's modes. Plain C++ (no Arduino), so the PC harness runs the same code.
// Use these instead of the fluid's renderer: colour packing, the round screen's rows, the colorways, cheap
// fixed-point trig, and the "software dome" (soft highlight at 10-11 o'clock + darker rim) every mode sits under.
// Float math here is for setup()-time tables only; the per-pixel helpers are integer.
#pragma once
#include <stdint.h>
#include <string.h>
#include <math.h>

// Put a mode's hottest per-pixel or per-particle function in IRAM (the C3 runs code from a 16 KB flash cache):
// `MODE_HOT void splat() {...}`. Use sparingly; IRAM is small.
#if defined(ARDUINO)
#include "esp_attr.h"
#define MODE_HOT IRAM_ATTR
#else
#define MODE_HOT
#endif

namespace gfx {

static const int W = 160;           // the panel is 160x160; the visible area is the inscribed circle (r = 80 px)

// ---- colour ------------------------------------------------------------------------------------------------
struct Colorway { const char* name; float field[3], deep[3], bright[3]; };
static const int NCOLORWAYS = 3;
static const Colorway COLORWAYS[NCOLORWAYS] = {
  {"lagoon", {0.030f, 0.060f, 0.120f}, {0.00f, 0.20f, 0.30f}, {0.30f, 0.95f, 0.86f}},
  {"ember",  {0.090f, 0.035f, 0.050f}, {0.36f, 0.05f, 0.06f}, {1.00f, 0.55f, 0.32f}},
  {"violet", {0.050f, 0.035f, 0.110f}, {0.16f, 0.05f, 0.38f}, {0.82f, 0.62f, 1.00f}},
};
static inline const Colorway& colorway(int cw) { return COLORWAYS[cw < 0 || cw >= NCOLORWAYS ? 0 : cw]; }

// The colorway in 0-255 RGB, for integer code: field = the dark background, deep = the dark tint, bright = the glow.
struct Palette { uint8_t field[3], deep[3], bright[3]; };
static inline Palette palette(int cw) {
  const Colorway& c = colorway(cw);
  Palette p;
  for (int k = 0; k < 3; k++) {
    p.field[k] = (uint8_t)(c.field[k] * 255.0f + 0.5f);
    p.deep[k] = (uint8_t)(c.deep[k] * 255.0f + 0.5f);
    p.bright[k] = (uint8_t)(c.bright[k] * 255.0f + 0.5f);
  }
  return p;
}

static const uint8_t BAYER[4][4] = {{0, 8, 2, 10}, {12, 4, 14, 6}, {3, 11, 1, 9}, {15, 7, 13, 5}};

// 8-bit RGB -> RGB565 with a 4x4 ordered dither (smooth gradients, no shimmer: the pattern is fixed to the pixel),
// bytes swapped for the panel. Values outside 0-255 are clamped.
static inline uint16_t pack(int r, int g, int b, int x, int y) {
  int d = BAYER[y & 3][x & 3];
  r = (r + (d >> 1)) >> 3; g = (g + (d >> 2)) >> 2; b = (b + (d >> 1)) >> 3;
  if (r > 31) r = 31; if (g > 63) g = 63; if (b > 31) b = 31;
  if (r < 0) r = 0; if (g < 0) g = 0; if (b < 0) b = 0;
  uint16_t c = (uint16_t)((r << 11) | (g << 5) | b);
  return (uint16_t)((c >> 8) | (c << 8));
}

// a framebuffer pixel (panel byte order) back to 8-bit RGB
static inline void unpack(uint16_t v, int& r, int& g, int& b) {
  uint16_t c = (uint16_t)((v >> 8) | (v << 8));
  r = (c >> 11) << 3; g = ((c >> 5) & 63) << 2; b = (c & 31) << 3;
}

// ---- the round screen --------------------------------------------------------------------------------------
// Per row y, the visible circle's first and last pixel (row is empty if L > R). The same circle the fluid draws.
// Pixels outside it are never seen: write 0 there.
struct RoundMask {
  uint8_t L[W], R[W];
  RoundMask() {
    for (int i = 0; i < W; i++) {
      float dy = i + 0.5f - 80.0f, half = 80.0f * 80.0f - dy * dy;
      if (half <= 0) { L[i] = 1; R[i] = 0; }
      else { float hx = sqrtf(half); L[i] = (uint8_t)ceilf(80.0f - hx); R[i] = (uint8_t)fminf(159.0f, floorf(80.0f + hx - 0.5f)); }
    }
  }
};
static inline const RoundMask& mask() { static const RoundMask m; return m; }

// ---- fixed-point maths -------------------------------------------------------------------------------------
// Angles are uint16_t (65536 = one turn, so they wrap for free); results are Q14 (16384 = 1.0).
static const int16_t SIN_TAB[257] = {
    0, 402, 804, 1205, 1606, 2006, 2404, 2801, 3196, 3590, 3981, 4370, 4756, 5139, 5520, 5897,
    6270, 6639, 7005, 7366, 7723, 8076, 8423, 8765, 9102, 9434, 9760, 10080, 10394, 10702, 11003, 11297,
    11585, 11866, 12140, 12406, 12665, 12916, 13160, 13395, 13623, 13842, 14053, 14256, 14449, 14635, 14811, 14978,
    15137, 15286, 15426, 15557, 15679, 15791, 15893, 15986, 16069, 16143, 16207, 16261, 16305, 16340, 16364, 16379,
    16384, 16379, 16364, 16340, 16305, 16261, 16207, 16143, 16069, 15986, 15893, 15791, 15679, 15557, 15426, 15286,
    15137, 14978, 14811, 14635, 14449, 14256, 14053, 13842, 13623, 13395, 13160, 12916, 12665, 12406, 12140, 11866,
    11585, 11297, 11003, 10702, 10394, 10080, 9760, 9434, 9102, 8765, 8423, 8076, 7723, 7366, 7005, 6639,
    6270, 5897, 5520, 5139, 4756, 4370, 3981, 3590, 3196, 2801, 2404, 2006, 1606, 1205, 804, 402,
    0, -402, -804, -1205, -1606, -2006, -2404, -2801, -3196, -3590, -3981, -4370, -4756, -5139, -5520, -5897,
    -6270, -6639, -7005, -7366, -7723, -8076, -8423, -8765, -9102, -9434, -9760, -10080, -10394, -10702, -11003, -11297,
    -11585, -11866, -12140, -12406, -12665, -12916, -13160, -13395, -13623, -13842, -14053, -14256, -14449, -14635, -14811, -14978,
    -15137, -15286, -15426, -15557, -15679, -15791, -15893, -15986, -16069, -16143, -16207, -16261, -16305, -16340, -16364, -16379,
    -16384, -16379, -16364, -16340, -16305, -16261, -16207, -16143, -16069, -15986, -15893, -15791, -15679, -15557, -15426, -15286,
    -15137, -14978, -14811, -14635, -14449, -14256, -14053, -13842, -13623, -13395, -13160, -12916, -12665, -12406, -12140, -11866,
    -11585, -11297, -11003, -10702, -10394, -10080, -9760, -9434, -9102, -8765, -8423, -8076, -7723, -7366, -7005, -6639,
    -6270, -5897, -5520, -5139, -4756, -4370, -3981, -3590, -3196, -2801, -2404, -2006, -1606, -1205, -804, -402,
    0};
static inline int isin(uint16_t a) { int i = a >> 8, f = a & 255; int s0 = SIN_TAB[i]; return s0 + (((SIN_TAB[i + 1] - s0) * f) >> 8); }
static inline int icos(uint16_t a) { return isin((uint16_t)(a + 16384)); }

static inline uint32_t isqrt(uint32_t n) {  // floor(sqrt(n))
  uint32_t res = 0, bit = 1u << 30;
  while (bit > n) bit >>= 2;
  while (bit) {
    if (n >= res + bit) { n -= res + bit; res = (res >> 1) + bit; } else res >>= 1;
    bit >>= 2;
  }
  return res;
}

// ---- the software dome -------------------------------------------------------------------------------------
// The virtual glass every mode sits under (the fluid's look): a soft highlight at 10-11 o'clock in
// the pendant's frame, and an edge that darkens by up to 45% from 72% of the radius out. setup() with the pendant's
// up and right screen vectors (as given to Mode::setup), then per pixel: apply() to a lit colour before pack().
struct Dome {
  uint8_t hlx[W], hly[W];   // separable highlight
  uint8_t vig[1601];        // edge shade (255 = none) by r^2 / 4, r in px from the centre

  void setup(int upX, int upY, int rightX, int rightY) {
    float hcx = -0.38f * rightX + 0.50f * upX, hcy = -0.38f * rightY + 0.50f * upY;
    bool rightIsX = rightX != 0;
    float wx = rightIsX ? 0.30f : 0.17f, wy = rightIsX ? 0.17f : 0.30f;
    for (int i = 0; i < W; i++) {
      float d = (i + 0.5f - 80.0f) / 80.0f;
      hlx[i] = (uint8_t)(255.0f * expf(-((d - hcx) / wx) * ((d - hcx) / wx)) + 0.5f);
      hly[i] = (uint8_t)(255.0f * expf(-((d - hcy) / wy) * ((d - hcy) / wy)) + 0.5f);
    }
    for (int i = 0; i <= 1600; i++) {
      float r = sqrtf(i * 4.0f) / 80.0f;
      float e = r - 0.72f; if (e < 0) e = 0;
      float v = 1.0f - 0.45f * fminf(e / 0.28f, 1.0f);
      vig[i] = (uint8_t)(v * 255.0f + 0.5f);
    }
  }
  // additive highlight at a pixel, 0..26 in 8-bit units (what the fluid adds over its liquid)
  inline int hl(int x, int y) const { return (hlx[x] * hly[y] * 26) >> 16; }
  // edge shade at a pixel, 0..255 multiplier
  inline int shade(int x, int y) const {
    int rx = 2 * x - 159, ry = 2 * y - 159, q = (rx * rx + ry * ry) >> 4;
    return vig[q > 1600 ? 1600 : q];
  }
  // put a lit colour (8-bit channels) under the glass: darken toward the rim, add the highlight
  inline void apply(int& r, int& g, int& b, int x, int y) const {
    int s = shade(x, y), h = hl(x, y);
    r = ((r * s) >> 8) + h; g = ((g * s) >> 8) + h; b = ((b * s) >> 8) + h;
  }
  // The fluid's empty field, ready to send: the colorway's field, darker toward the rim, a faint highlight, black
  // outside the circle. Float maths: call it from setup() into a buffer you own (W*W pixels, 51 KB), not per frame.
  void background(int colorwayIndex, uint16_t* out) const {
    const Colorway& cw = colorway(colorwayIndex);
    for (int y = 0; y < W; y++)
      for (int x = 0; x < W; x++) {
        float dx = (x + 0.5f - 80.0f) / 80.0f, dy = (y + 0.5f - 80.0f) / 80.0f, r2 = dx * dx + dy * dy;
        if (r2 > 1.0f) { out[y * W + x] = 0; continue; }
        float sh = 1.0f - 0.35f * r2;
        float e = sqrtf(r2) - 0.72f; if (e < 0) e = 0;
        float v = 1.0f - 0.45f * fminf(e / 0.28f, 1.0f);
        float h = 0.10f * (hlx[x] / 255.0f) * (hly[y] / 255.0f);
        int c[3];
        for (int ch = 0; ch < 3; ch++) c[ch] = (int)(((cw.field[ch] * sh + 0.012f) * v + h) * 255.0f + 0.5f);
        out[y * W + x] = pack(c[0], c[1], c[2], x, y);
      }
  }
};

// Scale a whole frame's brightness (k: 0..256, 256 = unchanged), dithered. About 25k pixels: for short effects only.
static inline void scaleFrame(uint16_t* fb, int k) {
  if (k >= 256) return;
  const RoundMask& m = mask();
  for (int y = 0; y < W; y++) {
    uint16_t* o = fb + y * W;
    for (int x = m.L[y]; x <= m.R[y]; x++) {
      if (!o[x]) continue;
      int r, g, b; unpack(o[x], r, g, b);
      o[x] = pack((r * k) >> 8, (g * k) >> 8, (b * k) >> 8, x, y);
    }
  }
}

}  // namespace gfx
