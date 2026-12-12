// Draws the fluid as smooth liquid into a 160x160 RGB565 frame (bytes already swapped for the panel).
// The look: a deep field, liquid bright at the surface and deep below, a bright meniscus,
// a soft dome highlight at 10-11 o'clock and a darker edge. Plain C++, shared with the PC harness.
//
// How: particles are splatted into an 80x80 density field (2 px cells) and blurred (a 7-tap binomial, so the skin
// reads as one smooth, rounded outline and a few particles as a round bead; lifted near the glass so the liquid
// still meets it); the liquid is where the field passes a threshold, with a soft edge. Depth below the surface is
// found on a 40x40 grid by marching "up" (against gravity) through the field to where it drops below the threshold,
// and picks the colour: a bright meniscus at the skin, deep colour in the core.
#pragma once
#include <stdint.h>
#include <string.h>
#include <math.h>
#include "fluid.h"
#include "gfx.h"

#define RHOT HOT

namespace render {

static const int W = 160;
static const int FR = 80;            // density field, 2 px per cell
static const int DR = 40;            // depth field, 4 px per cell
static const float PART_R_PX = 75.5f;  // the particles' boundary circle on screen, px from the centre
static const int T = 36;             // field threshold (Q8 particles per cell, after the blur)
static const int EDGE = 10;          // half width of the soft edge, field units
static const int TM = 24;            // the depth search's threshold: a little below T, so small gaps don't stop it
                                     // and the meniscus still sits on the drawn skin
static const float RIM_LIFT = 2.5f;  // the field's lift at the particles' boundary near the glass (gain 1 + this)
static const int MAXS = 19;          // depth march: steps of 2 px
static const int GAP = 8;            // below this depth (quarter px) a thin spot in the field is still liquid
static const float DEEP_PX = 40.0f;  // depth at which the liquid reaches its deep colour
#ifndef TEMPORAL
#define TEMPORAL 150                 // share of the new frame in the drawn surface (256 = no smoothing over time)
#endif

// The colorways and the dithered RGB565 pack() live in gfx.h, shared with the other modes.
using gfx::Colorway;
using gfx::COLORWAYS;
using gfx::BAYER;
using gfx::pack;

struct Renderer {
  uint32_t (*clk)() = nullptr;   // optional: time each stage into prof[] (splat, depth, pixels)
  uint32_t prof[3] = {0};
  uint16_t F[FR * FR];
  uint16_t Fp[FR * FR];         // last frame's field, for smoothing over time
  int16_t D[DR * DR];           // signed depth below the surface, quarter pixels
  uint16_t bg[W * W];           // the empty field, ready to send
  uint8_t lut[256][3];          // liquid colour by depth (quarter px)
  uint16_t lut565[16][256];     // the same, dithered and packed for each Bayer cell: the plain middle uses it as is
  uint8_t plainL[W], plainR[W]; // per row: x range with no edge shading
  uint8_t hlL[W], hlR[W];       // per row: x range the highlight touches (empty if L > R)
  uint8_t vig[1601];            // edge shade by r^2/4
  uint8_t hlx[W], hly[W];       // dome highlight, separable
  uint8_t spanL[W], spanR[W];   // the circle's extent on each row
  // near the glass the blur loses the mass beyond the wall, which would pull the liquid's edge in from the glass
  // and draw a meniscus along it: the field is lifted there by r (Q6 gain by r^2 / 8 past RIMQ0)
  static const int RIMQ0 = 66 * 66 / 8;
  uint8_t rimGain[1601 - RIMQ0];
  uint8_t fk[W], fw[W];         // pixel -> density-field cell and weight (Q8)
  uint8_t dk[W], dw[W];         // pixel -> depth-field cell and weight
  int32_t rowF[FR], rowD[DR];
  float upx, upy;               // unit vector against gravity, screen coords
  bool primed = false;
  int32_t sQ8;                  // screen px per sim cell, Q8

  // up/right: the pendant's up (cord end) and right, as screen unit vectors (axis aligned)
  void setup(int colorway, int upX, int upY, int rightX, int rightY) {
    const Colorway& cw = COLORWAYS[colorway < 0 || colorway > 2 ? 0 : colorway];
    sQ8 = (int32_t)(PART_R_PX / (fluid::R_PART / 65536.0f) * 256.0f + 0.5f);
    upx = (float)upX; upy = (float)upY;
    for (int i = 0; i < W; i++) {
      float c = i + 0.5f;
      float f = (c - 1.0f) / 2.0f; int k = (int)floorf(f); float w = f - k;
      if (k < 0) { k = 0; w = 0; } if (k > FR - 2) { k = FR - 2; w = 1; }
      fk[i] = (uint8_t)k; fw[i] = (uint8_t)(w * 255.0f + 0.5f);
      f = (c - 2.0f) / 4.0f; k = (int)floorf(f); w = f - k;
      if (k < 0) { k = 0; w = 0; } if (k > DR - 2) { k = DR - 2; w = 1; }
      dk[i] = (uint8_t)k; dw[i] = (uint8_t)(w * 255.0f + 0.5f);
      float dy = c - 80.0f, half = 80.0f * 80.0f - dy * dy;
      if (half <= 0) { spanL[i] = 1; spanR[i] = 0; }
      else { float hx = sqrtf(half); spanL[i] = (uint8_t)ceilf(80.0f - hx); spanR[i] = (uint8_t)fminf(159.0f, floorf(80.0f + hx - 0.5f)); }
    }
    // highlight centre and widths in the pendant's frame: 0.38 left of centre, 0.50 up; widths 0.30 x 0.17
    float hcx = -0.38f * rightX + 0.50f * upX, hcy = -0.38f * rightY + 0.50f * upY;
    bool rightIsX = rightX != 0;
    float wx = rightIsX ? 0.30f : 0.17f, wy = rightIsX ? 0.17f : 0.30f;
    for (int i = 0; i < W; i++) {
      float d = (i + 0.5f - 80.0f) / 80.0f;
      hlx[i] = (uint8_t)(255.0f * expf(-((d - hcx) / wx) * ((d - hcx) / wx)) + 0.5f);
      hly[i] = (uint8_t)(255.0f * expf(-((d - hcy) / wy) * ((d - hcy) / wy)) + 0.5f);
    }
    for (int q = RIMQ0; q <= 1600; q++) {
      float r = sqrtf(q * 8.0f), e = (r - 66.0f) / (PART_R_PX + 1.5f - 66.0f);
      e = e < 0 ? 0 : (e > 1 ? 1 : e);
      rimGain[q - RIMQ0] = (uint8_t)(64.0f * (1.0f + RIM_LIFT * e * e) + 0.5f);
    }
    for (int i = 0; i <= 1600; i++) {
      float r = sqrtf(i * 4.0f) / 80.0f;
      float e = r - 0.72f; if (e < 0) e = 0;
      float v = 1.0f - 0.45f * fminf(e / 0.28f, 1.0f);
      vig[i] = (uint8_t)(v * 255.0f + 0.5f);
    }
    for (int q = 0; q < 256; q++) {
      float dpx = q / 4.0f, dn = fminf(dpx / DEEP_PX, 1.0f);
      float a = powf(1.0f - dn, 1.6f);
      float m = 0.85f * expf(-(dpx / 1.3f) * (dpx / 1.3f));
      for (int ch = 0; ch < 3; ch++) {
        float col = cw.bright[ch] * a + cw.deep[ch] * (1.0f - a);
        col = col + (cw.bright[ch] * 0.75f + 0.25f) * m;
        lut[q][ch] = (uint8_t)(fminf(col, 1.0f) * 255.0f + 0.5f);
      }
    }
    for (int q = 0; q < 256; q++)
      for (int k = 0; k < 16; k++) lut565[k][q] = pack(lut[q][0], lut[q][1], lut[q][2], k & 3, k >> 2);
    for (int y = 0; y < W; y++) {
      float dy = y + 0.5f - 80.0f, half = 0.72f * 80.0f * 0.72f * 80.0f - dy * dy;
      if (half <= 4.0f) { plainL[y] = 1; plainR[y] = 0; }
      else { float hx = sqrtf(half) - 1.0f; plainL[y] = (uint8_t)ceilf(80.0f - hx); plainR[y] = (uint8_t)floorf(80.0f + hx - 1.0f); }
      int L = W, R = -1;
      for (int x = 0; x < W; x++) if (((hlx[x] * hly[y] * 26) >> 16) > 0) { if (x < L) L = x; R = x; }
      if (R < 0) { hlL[y] = 1; hlR[y] = 0; } else { hlL[y] = (uint8_t)L; hlR[y] = (uint8_t)R; }
    }
    for (int y = 0; y < W; y++)
      for (int x = 0; x < W; x++) {
        float dx = (x + 0.5f - 80.0f) / 80.0f, dy = (y + 0.5f - 80.0f) / 80.0f, r2 = dx * dx + dy * dy;
        if (r2 > 1.0f) { bg[y * W + x] = 0; continue; }
        float shade = 1.0f - 0.35f * r2;
        float e = sqrtf(r2) - 0.72f; if (e < 0) e = 0;
        float v = 1.0f - 0.45f * fminf(e / 0.28f, 1.0f);
        float h = 0.10f * (hlx[x] / 255.0f) * (hly[y] / 255.0f);
        int c[3];
        for (int ch = 0; ch < 3; ch++) c[ch] = (int)(((cw.field[ch] * shade + 0.012f) * v + h) * 255.0f + 0.5f);
        bg[y * W + x] = pack(c[0], c[1], c[2], x, y);
      }
  }

  inline int sampleF(int fx, int fy) const {  // Q8 field coordinates, bilinear
    if (fx < 0 || fy < 0 || fx >= (FR - 1) * 256 || fy >= (FR - 1) * 256) return 0;
    int ix = fx >> 8, iy = fy >> 8, tx = fx & 255, ty = fy & 255;
    const uint16_t* p = &F[iy * FR + ix];
    int a = p[0] * (256 - tx) + p[1] * tx, b = p[FR] * (256 - tx) + p[FR + 1] * tx;
    return (a * (256 - ty) + b * ty) >> 16;
  }

  RHOT void splat(const fluid::Sim& sim) {
    memset(F, 0, sizeof(F));
    for (int i = 0; i < sim.np; i++) {
      int X = 80 * 256 + (int)(((int64_t)(sim.px[i] - fluid::CEN) * sQ8) >> 16);  // Q8 px
      int Y = 80 * 256 + (int)(((int64_t)(sim.py[i] - fluid::CEN) * sQ8) >> 16);
      int fx = (X - 256) >> 1, fy = (Y - 256) >> 1;   // Q8 field units (centres at 2k+1 px)
      int ix = (fx + 128) >> 8, iy = (fy + 128) >> 8;
      if (ix < 1 || iy < 1 || ix > FR - 2 || iy > FR - 2) continue;
      int tx = fx - (ix << 8), ty = fy - (iy << 8);
      int wx[3] = {((128 - tx) * (128 - tx)) >> 9, 192 - ((tx * tx) >> 8), ((128 + tx) * (128 + tx)) >> 9};
      int wy[3] = {((128 - ty) * (128 - ty)) >> 9, 192 - ((ty * ty) >> 8), ((128 + ty) * (128 + ty)) >> 9};
      uint16_t* p = &F[(iy - 1) * FR + ix - 1];
      for (int b = 0; b < 3; b++, p += FR) {
        p[0] += (uint16_t)((wx[0] * wy[b]) >> 8);
        p[1] += (uint16_t)((wx[1] * wy[b]) >> 8);
        p[2] += (uint16_t)((wx[2] * wy[b]) >> 8);
      }
    }
    // a 1-6-15-20-15-6-1 blur each way (three 1-2-1 passes in one): closes the gaps between particles and rounds the
    // skin, so bumps the size of a particle melt into one smooth outline and a few particles read as a round bead
    {
      int tb[FR + 6];
      int* t = tb + 3;
      tb[0] = tb[1] = tb[2] = tb[FR + 3] = tb[FR + 4] = tb[FR + 5] = 0;
      for (int y = 0; y < FR; y++) {
        uint16_t* p = &F[y * FR];
        for (int k = 0; k < FR; k++) t[k] = p[k];
        for (int k = 0; k < FR; k++)
          p[k] = (uint16_t)((t[k - 3] + t[k + 3] + 6 * (t[k - 2] + t[k + 2]) + 15 * (t[k - 1] + t[k + 1]) + 20 * t[k]) >> 6);
      }
      for (int x = 0; x < FR; x++) {
        uint16_t* p = &F[x];
        for (int k = 0; k < FR; k++) t[k] = p[k * FR];
        const int rx = 2 * x - 79, rx2 = rx * rx;
        for (int k = 0; k < FR; k++) {
          int v = (t[k - 3] + t[k + 3] + 6 * (t[k - 2] + t[k + 2]) + 15 * (t[k - 1] + t[k + 1]) + 20 * t[k]) >> 6;
          int ry = 2 * k - 79, q = (rx2 + ry * ry) >> 3;   // r^2 / 8, px
          if (q > RIMQ0) { v = (v * rimGain[q > 1600 ? 1600 - RIMQ0 : q - RIMQ0]) >> 6; if (v > 65535) v = 65535; }
          p[k * FR] = (uint16_t)v;
        }
      }
    }
    if (TEMPORAL < 256) {
      if (!primed) { memcpy(Fp, F, sizeof F); primed = true; }
      for (int i = 0; i < FR * FR; i++) { F[i] = (uint16_t)((F[i] * TEMPORAL + Fp[i] * (256 - TEMPORAL)) >> 8); Fp[i] = F[i]; }
    }
  }

  RHOT void depth() {
    int sx = (int)(upx * 256.0f), sy = (int)(upy * 256.0f);   // one step = one field cell = 2 px
    for (int j = 0; j < DR; j++)
      for (int i = 0; i < DR; i++) {
        int cx = 4 * i + 2 - 80, cy = 4 * j + 2 - 80;
        int16_t& out = D[j * DR + i];
        if (cx * cx + cy * cy > 84 * 84) { out = -24; continue; }
        int fx = 512 * i + 128, fy = 512 * j + 128;
        int v0 = sampleF(fx, fy), prev = v0;
        if (v0 >= TM) {
          int d = MAXS * 2 * 4;
          for (int k = 1; k <= MAXS; k++) {
            fx += sx; fy += sy;
            int v = sampleF(fx, fy);
            if (v < TM) { int frac = ((prev - TM) << 8) / (prev - v + 1); d = (((k - 1) << 8) + frac) >> 5; break; }
            prev = v;
          }
          out = (int16_t)d;
        } else {
          int d = -24;
          for (int k = 1; k <= 3; k++) {
            fx -= sx; fy -= sy;
            int v = sampleF(fx, fy);
            if (v >= TM) { int frac = ((TM - prev) << 8) / (v - prev + 1); d = -((((k - 1) << 8) + frac) >> 5); break; }
            prev = v;
          }
          out = (int16_t)d;
        }
      }
    // soften: depth straight up makes columns under each ripple
    for (int y = 0; y < DR; y++) {
      int16_t* p = &D[y * DR];
      int prev = p[0];
      for (int k = 1; k < DR - 1; k++) { int cur = p[k]; p[k] = (int16_t)((prev + 2 * cur + p[k + 1]) >> 2); prev = cur; }
    }
    for (int x = 0; x < DR; x++) {
      int16_t* p = &D[x];
      int prev = p[0];
      for (int k = 1; k < DR - 1; k++) { int cur = p[k * DR]; p[k * DR] = (int16_t)((prev + 2 * cur + p[(k + 1) * DR]) >> 2); prev = cur; }
    }
  }

  // gx, gy: gravity in screen coords (any scale). out: 160*160 pixels
  RHOT void draw(const fluid::Sim& sim, float gx, float gy, uint16_t* out) {
    float gl = sqrtf(gx * gx + gy * gy);
    if (gl > 1e-3f) {
      float nx = -gx / gl, ny = -gy / gl, k = fminf(gl * 0.5f, 0.35f);   // weak tilt turns "up" slowly
      upx = upx * (1.0f - k) + nx * k; upy = upy * (1.0f - k) + ny * k;
      float l = sqrtf(upx * upx + upy * upy); if (l > 1e-4f) { upx /= l; upy /= l; }
    }
    uint32_t t0 = clk ? clk() : 0;
    splat(sim);
    uint32_t t1 = clk ? clk() : 0;
    depth();
    uint32_t t2 = clk ? clk() : 0;
    for (int y = 0; y < W; y++) {
      uint16_t* o = out + y * W;
      const uint16_t* b = bg + y * W;
      int L = spanL[y], R = spanR[y];
      if (L > R) { memset(o, 0, W * 2); continue; }
      if (L > 0) memset(o, 0, L * 2);
      if (R < W - 1) memset(o + R + 1, 0, (W - 1 - R) * 2);
      int k0 = fk[y], w = fw[y];
      const uint16_t* f0 = &F[k0 * FR]; const uint16_t* f1 = f0 + FR;
      for (int k = 0; k < FR; k++) rowF[k] = f0[k] * (256 - w) + f1[k] * w;   // Q8 scaled
      int d0 = dk[y], dwy = dw[y];
      const int16_t* e0 = &D[d0 * DR]; const int16_t* e1 = e0 + DR;
      for (int k = 0; k < DR; k++) rowD[k] = e0[k] * (256 - dwy) + e1[k] * dwy;
      int hy = hly[y];
      int ry = 2 * y - 159;
      int pL = plainL[y], pR = plainR[y], hL = hlL[y], hR = hlR[y];
      const uint16_t (*l565)[256] = &lut565[(y & 3) * 4];
      const int FT = (T - EDGE) << 8, DT = GAP << 8;
      for (int x = L; x <= R; x++) {
        int kx = fk[x], jx = dk[x];
        int fa = rowF[kx], fb = rowF[kx + 1], da = rowD[jx], db = rowD[jx + 1];
        if (fa <= FT && fb <= FT && da <= DT && db <= DT) { o[x] = b[x]; continue; }   // empty: the common case
        int wx = fw[x], vx = dw[x];
        int val = (fa * (256 - wx) + fb * wx) >> 16;
        int dq = (da * (256 - vx) + db * vx) >> 16;
        int a = val <= T - EDGE ? 0 : (val >= T + EDGE ? 256 : ((val - (T - EDGE)) << 8) / (2 * EDGE));
        if (dq > GAP) { int ad = (dq - GAP) * 32; if (ad > a) a = ad > 256 ? 256 : ad; }   // fill gaps inside
        if (a == 0) { o[x] = b[x]; continue; }
        if (dq < 0) dq = 0; if (dq > 255) dq = 255;
        if (a == 256 && x >= pL && x <= pR && (x < hL || x > hR)) { o[x] = l565[x & 3][dq]; continue; }
        int rx = 2 * x - 159;
        int sh = vig[(rx * rx + ry * ry) >> 4 > 1600 ? 1600 : (rx * rx + ry * ry) >> 4];
        int hl = (hlx[x] * hy * 26) >> 16;
        int r = ((lut[dq][0] * sh) >> 8) + hl, g = ((lut[dq][1] * sh) >> 8) + hl, bl = ((lut[dq][2] * sh) >> 8) + hl;
        if (a < 256) {
          uint16_t c = (uint16_t)((b[x] >> 8) | (b[x] << 8));
          int br = (c >> 11) << 3, bgc = ((c >> 5) & 63) << 2, bb = (c & 31) << 3;
          r = br + (((r - br) * a) >> 8); g = bgc + (((g - bgc) * a) >> 8); bl = bb + (((bl - bb) * a) >> 8);
        }
        o[x] = pack(r, g, bl, x, y);
      }
    }
    if (clk) { uint32_t t3 = clk(); prof[0] += t1 - t0; prof[1] += t2 - t1; prof[2] += t3 - t2; }
  }
};

}  // namespace render
