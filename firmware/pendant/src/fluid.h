// FLIP fluid in a round container, in 16.16 fixed point (the ESP32-C3 has no floating-point unit).
// After Matthias Mueller's "Ten Minute Physics" FLIP demo (the method mitxela's fluid pendant uses), with the
// box walls replaced by a circle and gravity free to point any way in the screen's plane.
// Based on code Copyright 2022 Matthias Mueller - Ten Minute Physics, MIT License (see THIRD_PARTY.md).
// Units: grid cells (1 cell = ONE) and seconds. Plain C++, no Arduino, so the PC test harness runs the same code.
#pragma once
#include <stdint.h>
#include <string.h>
#include <math.h>

#if defined(ARDUINO)
#include "esp_attr.h"
#define HOT IRAM_ATTR
#else
#define HOT
#endif

namespace fluid {

typedef int32_t q16;
static const q16 ONE = 65536;
static const q16 HALF = 32768;
static inline q16 qmul(q16 a, q16 b) { return (q16)(((int64_t)a * b) >> 16); }
static inline q16 qf(double f) { return (q16)(f * 65536.0 + (f >= 0 ? 0.5 : -0.5)); }
static inline int imin(int a, int b) { return a < b ? a : b; }
static inline int imax(int a, int b) { return a > b ? a : b; }
static inline q16 qclamp(q16 v, q16 lo, q16 hi) { return v < lo ? lo : (v > hi ? hi : v); }

static inline uint32_t isqrt32(uint32_t n) {  // floor(sqrt(n))
  uint32_t res = 0, bit = 1u << 30;
  while (bit > n) bit >>= 2;
  while (bit) {
    if (n >= res + bit) { n -= res + bit; res = (res >> 1) + bit; } else res >>= 1;
    bit >>= 2;
  }
  return res;
}
// 2^32 / d for d in Q16 (so x * recip(d) >> 16 == x / d), using only a 32-bit divide
static inline uint32_t recip(q16 d) { uint32_t q = (uint32_t)d >> 2; return q ? 0x40000000u / q : 0x7fffffffu; }

static inline uint32_t isqrt64(uint64_t n) {  // floor(sqrt(n))
  uint64_t res = 0, bit = (uint64_t)1 << 62;
  while (bit > n) bit >>= 2;
  while (bit) {
    if (n >= res + bit) { n -= res + bit; res = (res >> 1) + bit; } else res >>= 1;
    bit >>= 2;
  }
  return (uint32_t)res;
}

// ---- tuning ------------------------------------------------------------------------------------------------
static const int G = 32;                    // grid cells across
static const int NC = G * G;
static const int MAXP = 1500;
static const q16 CEN = (G / 2) * ONE;       // container centre
static const q16 R_WALL = qf(G / 2.0 - 1.0);   // cells whose centre is further out are solid
#ifndef PR_F
#define PR_F 0.34
#endif
static const q16 PR = qf(PR_F);             // particle radius
static const q16 R_PART = qf(G / 2.0 - 1.0 - PR_F - 0.45);  // particles' centres stay inside this circle
static const q16 MD = 2 * PR;               // particles push apart below this distance
static const int PN = 49;                   // particle hash grid: cells of 2/3 grid cell
static const int PNN = PN * PN;
#ifndef PRESSURE_ITERS
#define PRESSURE_ITERS 30
#endif
#ifndef PUSH_ITERS
#define PUSH_ITERS 1
#endif
static const q16 RELAX = qf(1.9);
#ifndef FLIP_F
#define FLIP_F 0.4
#endif
static const q16 FLIP = qf(FLIP_F);
#ifndef KDRIFT_F
#define KDRIFT_F 15.0
#endif
static const q16 KDRIFT = qf(KDRIFT_F);      // how hard over-packed cells push out (cells/s per extra particle)
#ifndef DAMP_F
#define DAMP_F 0.993
#endif
static const q16 DAMP = qf(DAMP_F);         // velocity kept per step: below 1 lets waves die down
static const q16 VMAX = qf(320.0);          // speed cap (cells/s), a fixed-point safety net
// Surface tension (2026-12-07, "needs better surface tension"): CSF on the grid. After each step, skin() finds the
// skin (fluid cells next to air), its normal (the gradient of the density, clamped at rest) and its curvature, and
// stores curvature x normal as a force field; the next step pulls skin particles along it and damps them a little.
// A bump or a thin sheet is pulled back into the body, a dent fills, a splash rounds into drops that merge again.
#ifndef COHESION_F
#define COHESION_F 1600.0
#endif
static const q16 COHESION = qf(COHESION_F);  // cells/s^2 per unit of curvature (1/cell)
#ifndef SURF_DAMP_F
#define SURF_DAMP_F 0.10
#endif
static const q16 SURF_DAMP = qf(SURF_DAMP_F);  // extra velocity lost per step by a particle on the skin (calmer)

// Per instance, so another mode (sand) can run its own, thicker liquid; the defaults are the fluid's.
struct Tune {
  q16 damp = DAMP, flip = FLIP, kdrift = KDRIFT, cohesion = COHESION, surfDamp = SURF_DAMP;
  int pressureIters = PRESSURE_ITERS, pushIters = PUSH_ITERS;
  // cells whose centre is further out than this are solid (init() only). The fluid's G/2 - 1 leaves a ring of
  // empty cells along the glass (particles stop at R_PART), which the projection lets the liquid fall into every
  // step: part of the fluid's lively boil. A body that must come to rest (the sand) seals it with ~R_PART.
  float wallR = G / 2.0f - 1.0f;
  q16 pull = 0;            // (solve) how hard an under-packed cell inside the body draws in; 0: not at all (the fluid)
  double seedSp = 1.02;   // seed()'s spacing, in particle diameters
  double restScale = 1.0; // rest density = the first step's mean x this: a body seeded looser than a fresh liquid
                          // (to start at the packing it keeps once stirred) still measures its rest by the tight one
};

enum { FLUID = 0, AIR = 1, SOLID = 2 };

typedef uint32_t (*ClockFn)();

struct Sim {
  ClockFn clk = nullptr;     // optional: time each stage (microseconds) into prof[]
  uint32_t prof[7] = {0};
  Tune tune;
  q16 u[NC], v[NC], du[NC], dv[NC], pu[NC], pv[NC], dens[NC];
  uint8_t s[NC], type[NC];
  uint8_t nbits[NC];         // which of left/right/bottom/top neighbours are open (1,2,4,8)
  q16 relaxBy[16];           // RELAX / (number of open neighbours), by nbits
  uint16_t flist[NC];
  int nf;
  q16 rest;

  int np;
  q16 px[MAXP], py[MAXP], vx[MAXP], vy[MAXP];
  uint16_t first[PNN + 1], ids[MAXP];
  int32_t pushTab[256];     // Q12
  int32_t pushK;

  void init(int count, q16 downX, q16 downY) {
    ClockFn keep = clk;
    Tune keepT = tune;
    memset(this, 0, sizeof(*this));
    clk = keep; tune = keepT;
    for (int i = 0; i < G; i++)
      for (int j = 0; j < G; j++) {
        double dx = i + 0.5 - G / 2.0, dy = j + 0.5 - G / 2.0;
        s[i * G + j] = (sqrt(dx * dx + dy * dy) <= tune.wallR) ? 1 : 0;
      }
    for (int i = 1; i < G - 1; i++)
      for (int j = 1; j < G - 1; j++) {
        int c = i * G + j;
        nbits[c] = (s[c - G] ? 1 : 0) | (s[c + G] ? 2 : 0) | (s[c - 1] ? 4 : 0) | (s[c + 1] ? 8 : 0);
      }
    for (int b = 0; b < 16; b++) {
      int n = (b & 1) + ((b >> 1) & 1) + ((b >> 2) & 1) + ((b >> 3) & 1);
      relaxBy[b] = n ? RELAX / n : 0;
    }
    // push-apart factor 0.5*(MD-d)/d, tabulated by d^2 so the inner loop needs no square root or division
    double md = MD / 65536.0, md2 = md * md;
    q16 md2q = (q16)(md2 * 65536.0);
    pushK = (int32_t)((256.0 * 65536.0) / md2q);
    for (int k = 0; k < 256; k++) {
      double d = sqrt((k + 0.5) / 256.0 * md2);
      double f = 0.5 * (md - d) / d;
      if (f > 6.0) f = 6.0;
      pushTab[k] = (int32_t)(f * 4096.0 + 0.5);
    }
    seed(count, downX, downY);
  }

  // Hexagonal packing filling the circle from the "down" side up, until count particles are placed.
  void seed(int count, q16 downX, q16 downY) {
    double gx = downX / 65536.0, gy = downY / 65536.0, gl = sqrt(gx * gx + gy * gy);
    if (gl < 1e-6) { gx = 0; gy = 1; } else { gx /= gl; gy /= gl; }
    double sp = MD / 65536.0 * tune.seedSp, rp = R_PART / 65536.0, c = CEN / 65536.0;
    // rows from the bottom (in a frame where "down" is +y') upward, written straight into the particle arrays
    np = 0;
    double rowH = sp * 0.8660254;
    int want = imin(count, MAXP);
    for (int r = 0; np < want; r++) {
      double yy = rp - r * rowH;
      if (yy < -rp) break;
      double off = (r & 1) ? sp * 0.5 : 0.0;
      int slots = 0;
      for (double xx = -rp + off; xx <= rp; xx += sp) if (xx * xx + yy * yy <= rp * rp) slots++;
      int left = want - np;
      if (left < slots) {   // the top row: spread what's left evenly across it, so the surface starts level
        double hw = sqrt(rp * rp - yy * yy);
        for (int k = 0; k < left; k++) {
          double xx = -hw + (k + 0.5) * (2.0 * hw / left);
          double wx = xx * gy + yy * gx, wy = -xx * gx + yy * gy;
          px[np] = qf(c + wx); py[np] = qf(c + wy); vx[np] = vy[np] = 0;
          np++;
        }
        break;
      }
      for (double xx = -rp + off; xx <= rp && np < want; xx += sp) {
        if (xx * xx + yy * yy > rp * rp) continue;
        double wx = xx * gy + yy * gx, wy = -xx * gx + yy * gy;   // rotate so +yy points along gravity
        px[np] = qf(c + wx); py[np] = qf(c + wy); vx[np] = vy[np] = 0;
        np++;
      }
    }
    rest = 0;
  }

  HOT void integrate(q16 dt, q16 gx, q16 gy) {
    q16 ax = qmul(gx, dt), ay = qmul(gy, dt);
    const q16 damp = tune.damp;
    // surface tension from the last step's skin(): a particle on the skin gets the force field (curvature x normal,
    // bilinear) and loses a little more speed
    const bool coh = rest > 0 && tune.cohesion > 0;
    const q16 kk = coh ? qmul(tune.cohesion, dt) : 0, dampSkin = qmul(damp, ONE - tune.surfDamp);
    for (int i = 0; i < np; i++) {
      q16 a, b;
      int c = 0;
      if (coh) {
        int xi = imin(imax(px[i] >> 16, 1), G - 2), yi = imin(imax(py[i] >> 16, 1), G - 2);
        c = xi * G + yi;
        if (!(du[c] | dv[c])) c = 0;
      }
      if (c) {   // on the skin: its own motion is damped more (not gravity: the skin weighs what the body does)
        Stencil st;
        stencil(px[i], py[i], HALF, HALF, st);
        q16 fx = qmul(pu[st.n0], st.d0) + qmul(pu[st.n1], st.d1) + qmul(pu[st.n2], st.d2) + qmul(pu[st.n3], st.d3);
        q16 fy = qmul(pv[st.n0], st.d0) + qmul(pv[st.n1], st.d1) + qmul(pv[st.n2], st.d2) + qmul(pv[st.n3], st.d3);
        a = qmul(vx[i], dampSkin) + ax + qmul(fx, kk); b = qmul(vy[i], dampSkin) + ay + qmul(fy, kk);
      } else {
        a = qmul(vx[i], damp) + ax; b = qmul(vy[i], damp) + ay;
      }
      a = qclamp(a, -VMAX, VMAX); b = qclamp(b, -VMAX, VMAX);
      vx[i] = a; vy[i] = b;
      px[i] += qmul(a, dt); py[i] += qmul(b, dt);
    }
  }

  inline int hcell(q16 x) const { int c = (int)(((int64_t)x * 3) >> 17); return c < 0 ? 0 : (c >= PN ? PN - 1 : c); }

  HOT void pushApart(int iters) {
    memset(first, 0, sizeof(first));
    for (int i = 0; i < np; i++) first[hcell(px[i]) * PN + hcell(py[i])]++;
    int sum = 0;
    for (int c = 0; c < PNN; c++) { sum += first[c]; first[c] = (uint16_t)sum; }
    first[PNN] = (uint16_t)sum;
    for (int i = 0; i < np; i++) { int c = hcell(px[i]) * PN + hcell(py[i]); ids[--first[c]] = (uint16_t)i; }
    const q16 md2 = qmul(MD, MD);
    for (int it = 0; it < iters; it++) {
      for (int i = 0; i < np; i++) {
        q16 x = px[i], y = py[i];
        int cx = hcell(x), cy = hcell(y);
        int x0 = imax(cx - 1, 0), x1 = imin(cx + 1, PN - 1), y0 = imax(cy - 1, 0), y1 = imin(cy + 1, PN - 1);
        for (int a = x0; a <= x1; a++)
          for (int b = y0; b <= y1; b++) {
            int c = a * PN + b;
            for (int k = first[c], e = first[c + 1]; k < e; k++) {
              int j = ids[k];
              if (j == i) continue;
              q16 dx = px[j] - x, dy = py[j] - y;
              if (dx >= MD || dx <= -MD || dy >= MD || dy <= -MD) continue;
              q16 d2 = (q16)(((uint32_t)(dx * dx) + (uint32_t)(dy * dy)) >> 16);   // |dx|,|dy| < MD: fits 32 bits
              if (d2 >= md2 || d2 == 0) continue;
              int32_t f = pushTab[(d2 * pushK) >> 16];
              q16 sx = (dx * f) >> 12, sy = (dy * f) >> 12;
              x -= sx; y -= sy; px[j] += sx; py[j] += sy;
            }
          }
        px[i] = x; py[i] = y;
      }
    }
  }

  HOT void collide() {
    const int32_t rp8 = R_PART >> 8;               // Q8
    const int32_t r2max = rp8 * rp8;               // Q16
    for (int i = 0; i < np; i++) {
      int32_t dx = (px[i] - CEN) >> 8, dy = (py[i] - CEN) >> 8;   // Q8, |.| < 2^13
      int32_t r2 = dx * dx + dy * dy;
      if (r2 <= r2max) continue;
      int32_t r = (int32_t)isqrt32((uint32_t)r2);   // Q8
      if (r <= 0) continue;
      int32_t nx = (dx << 12) / r, ny = (dy << 12) / r;   // unit normal, Q12
      px[i] = CEN + ((rp8 * nx) >> 4);
      py[i] = CEN + ((rp8 * ny) >> 4);
      int32_t vn = (int32_t)(((int64_t)vx[i] * nx + (int64_t)vy[i] * ny) >> 12);
      if (vn > 0) { vx[i] -= (int32_t)(((int64_t)vn * nx) >> 12); vy[i] -= (int32_t)(((int64_t)vn * ny) >> 12); }
    }
  }

  // bilinear stencil for one particle and one velocity component
  struct Stencil { int n0, n1, n2, n3; q16 d0, d1, d2, d3; };
  inline void stencil(q16 x, q16 y, q16 ox, q16 oy, Stencil& st) const {
    x = qclamp(x, ONE, (G - 1) * ONE) - ox;
    y = qclamp(y, ONE, (G - 1) * ONE) - oy;
    int x0 = imin(x >> 16, G - 2), y0 = imin(y >> 16, G - 2);
    q16 tx = x - (x0 << 16), ty = y - (y0 << 16);
    int x1 = imin(x0 + 1, G - 2), y1 = imin(y0 + 1, G - 2);
    q16 sx = ONE - tx, sy = ONE - ty;
    st.d0 = qmul(sx, sy); st.d1 = qmul(tx, sy); st.d2 = qmul(tx, ty); st.d3 = qmul(sx, ty);
    st.n0 = x0 * G + y0; st.n1 = x1 * G + y0; st.n2 = x1 * G + y1; st.n3 = x0 * G + y1;
  }

  HOT void toGrid() {
    memcpy(pu, u, sizeof(u)); memcpy(pv, v, sizeof(v));
    memset(u, 0, sizeof(u)); memset(v, 0, sizeof(v)); memset(du, 0, sizeof(du)); memset(dv, 0, sizeof(dv));
    for (int c = 0; c < NC; c++) type[c] = s[c] ? AIR : SOLID;
    for (int i = 0; i < np; i++) {
      int xi = imin(imax(px[i] >> 16, 0), G - 1), yi = imin(imax(py[i] >> 16, 0), G - 1);
      int c = xi * G + yi;
      if (type[c] == AIR) type[c] = FLUID;
    }
    Stencil st;
    for (int comp = 0; comp < 2; comp++) {
      q16* f = comp ? v : u; q16* d = comp ? dv : du;
      q16 ox = comp ? HALF : 0, oy = comp ? 0 : HALF;
      for (int i = 0; i < np; i++) {
        stencil(px[i], py[i], ox, oy, st);
        q16 pvel = comp ? vy[i] : vx[i];
        f[st.n0] += qmul(pvel, st.d0); d[st.n0] += st.d0;
        f[st.n1] += qmul(pvel, st.d1); d[st.n1] += st.d1;
        f[st.n2] += qmul(pvel, st.d2); d[st.n2] += st.d2;
        f[st.n3] += qmul(pvel, st.d3); d[st.n3] += st.d3;
      }
      for (int c = 0; c < NC; c++)
        if (d[c] > 0) f[c] = (q16)(((int64_t)f[c] * recip(d[c])) >> 16);
    }
    for (int i = 0; i < G; i++)
      for (int j = 0; j < G; j++) {
        int c = i * G + j;
        bool solid = type[c] == SOLID;
        if (solid || (i > 0 && type[c - G] == SOLID)) u[c] = pu[c];
        if (solid || (j > 0 && type[c - 1] == SOLID)) v[c] = pv[c];
      }
  }

  HOT void density() {
    memset(dens, 0, sizeof(dens));
    for (int i = 0; i < np; i++) {
      q16 x = qclamp(px[i], ONE, (G - 1) * ONE) - HALF, y = qclamp(py[i], ONE, (G - 1) * ONE) - HALF;
      int x0 = x >> 16, y0 = y >> 16;
      q16 tx = x - (x0 << 16), ty = y - (y0 << 16);
      int x1 = imin(x0 + 1, G - 2), y1 = imin(y0 + 1, G - 2);
      q16 sx = ONE - tx, sy = ONE - ty;
      if (x0 < G && y0 < G) dens[x0 * G + y0] += qmul(sx, sy);
      if (x1 < G && y0 < G) dens[x1 * G + y0] += qmul(tx, sy);
      if (x1 < G && y1 < G) dens[x1 * G + y1] += qmul(tx, ty);
      if (x0 < G && y1 < G) dens[x0 * G + y1] += qmul(sx, ty);
    }
    if (rest == 0) {
      int64_t sum = 0; int n = 0;
      for (int c = 0; c < NC; c++) if (type[c] == FLUID) { sum += dens[c]; n++; }
      if (n > 0) rest = tune.restScale == 1.0 ? (q16)(sum / n) : (q16)(sum / n * tune.restScale);
    }
  }

  // Surface tension's force field for the next step (after toParticles, so du/dv and pu/pv are free until the next
  // toGrid): the skin's normals into du/dv (the gradient of the density clamped at rest, so the body's inside reads
  // flat, normalised, Q12, on fluid cells next to air, a wall counting as more of the cell itself; 0 elsewhere), then
  // curvature times normal (CSF: -div n, positive on a bump or a drop, negative in a dent) into pu/pv, cell-centred.
  HOT void skin() {
    if (rest <= 0 || tune.cohesion <= 0) return;   // (integrate() then ignores du/dv and pu/pv)
    memset(du, 0, sizeof(du)); memset(dv, 0, sizeof(dv));
    memset(pu, 0, sizeof(pu)); memset(pv, 0, sizeof(pv));
    const q16 r = rest, eps = rest >> 3;
    int i0 = G, i1 = 0, j0 = G, j1 = 0;
    for (int i = 1; i < G - 1; i++)
      for (int j = 1; j < G - 1; j++) {
        int c = i * G + j;
        if (type[c] != FLUID) continue;
        if (type[c - G] != AIR && type[c + G] != AIR && type[c - 1] != AIR && type[c + 1] != AIR) continue;
        q16 d = imin(dens[c], r);
        q16 gx = (s[c + G] ? imin(dens[c + G], r) : d) - (s[c - G] ? imin(dens[c - G], r) : d);
        q16 gy = (s[c + 1] ? imin(dens[c + 1], r) : d) - (s[c - 1] ? imin(dens[c - 1], r) : d);
        int32_t ax = gx < 0 ? -gx : gx, ay = gy < 0 ? -gy : gy;
        if (ax + ay < eps) continue;
        int32_t sx = gx >> 6, sy = gy >> 6;   // Q10: |g| < 2 rest, so the squares fit 32 bits
        uint32_t m = isqrt32((uint32_t)(sx * sx + sy * sy));
        if (!m) continue;
        du[c] = (sx << 12) / (int32_t)m; dv[c] = (sy << 12) / (int32_t)m;
        i0 = imin(i0, i); i1 = imax(i1, i); j0 = imin(j0, j); j1 = imax(j1, j);
      }
    for (int i = imax(i0, 1); i <= imin(i1, G - 2); i++)
      for (int j = imax(j0, 1); j <= imin(j1, G - 2); j++) {
        int c = i * G + j;
        if (!(du[c] | dv[c])) continue;
        int32_t kap = -((du[c + G] - du[c - G]) + (dv[c + 1] - dv[c - 1]));   // Q12, over two cells
        pu[c] = (kap * du[c]) >> 9; pv[c] = (kap * dv[c]) >> 9;              // Q16 (kap/2 x n)
      }
    // a 1-2-1 blur each way: a slanted skin is a staircase on the grid, whose curvature alternates cell by cell;
    // the blur removes exactly that, so a slope stays smooth
    if (i1 >= i0) {
      int a0 = imax(i0 - 1, 1), a1 = imin(i1 + 1, G - 2), b0 = imax(j0 - 1, 1), b1 = imin(j1 + 1, G - 2);
      for (int comp = 0; comp < 2; comp++) {
        q16* f = comp ? pv : pu;
        for (int i = a0; i <= a1; i++) {   // along j (y)
          q16* p = f + i * G;
          q16 prev = p[b0 - 1];
          for (int j = b0; j <= b1; j++) { q16 cur = p[j]; p[j] = (prev + 2 * cur + p[j + 1]) >> 2; prev = cur; }
        }
        for (int j = b0; j <= b1; j++) {   // along i (x)
          q16 prev = f[(a0 - 1) * G + j];
          for (int i = a0; i <= a1; i++) { q16 cur = f[i * G + j]; f[i * G + j] = (prev + 2 * cur + f[(i + 1) * G + j]) >> 2; prev = cur; }
        }
      }
    }
  }

  HOT void solve(int iters) {
    memcpy(pu, u, sizeof(u)); memcpy(pv, v, sizeof(v));
    nf = 0;
    // each fluid cell's drift (constant over the iterations, so worked out once, into du: free after toGrid): an
    // over-packed cell pushes out; with tune.pull, an under-packed cell inside the body (liquid all round: not the
    // skin, and not the glass, where cells are always part empty) draws in, so a stirred body keeps its volume
    const q16 kdrift = tune.kdrift, kpull = tune.pull;
    for (int i = 1; i < G - 1; i++)
      for (int j = 1; j < G - 1; j++) {
        int c = i * G + j;
        if (type[c] == FLUID && nbits[c]) {
          flist[nf++] = (uint16_t)c;
          q16 dr = 0;
          if (rest > 0) {
            q16 comp = dens[c] - rest;
            if (comp > 0) dr = qmul(comp, kdrift);
            else if (kpull && type[c - G] == FLUID && type[c + G] == FLUID && type[c - 1] == FLUID && type[c + 1] == FLUID)
              dr = qmul(comp, kpull);
          }
          du[c] = dr;
        }
      }
    for (int it = 0; it < iters; it++) {
      for (int k = 0; k < nf; k++) {
        int c = flist[k];
        uint8_t b = nbits[c];
        q16 div = u[c + G] - u[c] + v[c + 1] - v[c] - du[c];
        q16 p = -qmul(div, relaxBy[b]);
        if (b & 1) u[c] -= p;
        if (b & 2) u[c + G] += p;
        if (b & 4) v[c] -= p;
        if (b & 8) v[c + 1] += p;
      }
    }
  }

  HOT void toParticles() {
    Stencil st;
    const q16 flip = tune.flip;
    for (int comp = 0; comp < 2; comp++) {
      const q16* f = comp ? v : u; const q16* pf = comp ? pv : pu;
      int off = comp ? 1 : G;
      q16 ox = comp ? HALF : 0, oy = comp ? 0 : HALF;
      for (int i = 0; i < np; i++) {
        stencil(px[i], py[i], ox, oy, st);
        q16 w0 = (type[st.n0] != AIR || type[st.n0 - off] != AIR) ? st.d0 : 0;
        q16 w1 = (type[st.n1] != AIR || type[st.n1 - off] != AIR) ? st.d1 : 0;
        q16 w2 = (type[st.n2] != AIR || type[st.n2 - off] != AIR) ? st.d2 : 0;
        q16 w3 = (type[st.n3] != AIR || type[st.n3 - off] != AIR) ? st.d3 : 0;
        int64_t d = (int64_t)w0 + w1 + w2 + w3;
        if (d <= 0) continue;
        int64_t pic = (int64_t)w0 * f[st.n0] + (int64_t)w1 * f[st.n1] + (int64_t)w2 * f[st.n2] + (int64_t)w3 * f[st.n3];
        int64_t cor = (int64_t)w0 * (f[st.n0] - pf[st.n0]) + (int64_t)w1 * (f[st.n1] - pf[st.n1]) +
                      (int64_t)w2 * (f[st.n2] - pf[st.n2]) + (int64_t)w3 * (f[st.n3] - pf[st.n3]);
        q16 picV, corV;
        if (d >= ONE - 4 && d <= ONE + 4) { picV = (q16)(pic >> 16); corV = (q16)(cor >> 16); }  // all four valid
        else { uint32_t inv = recip((q16)d); picV = (q16)(((pic >> 16) * inv) >> 16); corV = (q16)(((cor >> 16) * inv) >> 16); }
        q16* vel = comp ? vy : vx;
        q16 flipV = vel[i] + corV;
        vel[i] = qmul(ONE - flip, picV) + qmul(flip, flipV);
      }
    }
  }

  // For a thick, granular liquid (the sand mode): the textbook order instead of step()'s, so particles move with the
  // projected (divergence-free) velocity: gravity and damping change the velocities, the grid projects them, and
  // only then do the particles move. A supported particle then doesn't drop and get pushed back each step (the
  // jitter that stirs step()'s liquid even at rest), and friction takes `stick` (cells/s, per axis) off each
  // particle's speed every step inside the body, so it holds still once it has settled and flows as one when it moves.
  void stepThick(q16 dt, q16 gx, q16 gy, q16 stick) {
    q16 ax = qmul(gx, dt), ay = qmul(gy, dt);
    const q16 damp = tune.damp;
    for (int i = 0; i < np; i++) { vx[i] = qmul(vx[i], damp) + ax; vy[i] = qmul(vy[i], damp) + ay; }
    toGrid();
    density();
    solve(tune.pressureIters);
    toParticles();
    const q16 half = rest >> 1;   // a loose grain (thinner than half the body) always falls
    for (int i = 0; i < np; i++) {
      q16 a = qclamp(vx[i], -VMAX, VMAX), b = qclamp(vy[i], -VMAX, VMAX);
      int xi = imin(imax(px[i] >> 16, 0), G - 1), yi = imin(imax(py[i] >> 16, 0), G - 1), c = xi * G + yi;
      if (type[c] == SOLID) { a += ax; b += ay; }   // in the wall's cells the grid holds it still: let it slide
      else if (dens[c] >= half) {   // friction, in the body only: each step the motion loses `stick`, so a steady
                                    // lean builds into a flow while the solver's small leftovers come to nothing
        a = a > stick ? a - stick : (a < -stick ? a + stick : 0);
        b = b > stick ? b - stick : (b < -stick ? b + stick : 0);
      }
      vx[i] = a; vy[i] = b;
      px[i] += qmul(a, dt); py[i] += qmul(b, dt);
    }
    pushApart(tune.pushIters);
    collide();
  }

  // one step; gravity in cells/s^2 along the screen's x (right) and y (down)
  void step(q16 dt, q16 gx, q16 gy) {
    uint32_t t[8];
    t[0] = clk ? clk() : 0;
    integrate(dt, gx, gy);   t[1] = clk ? clk() : 0;
    pushApart(tune.pushIters);   t[2] = clk ? clk() : 0;
    collide();               t[3] = clk ? clk() : 0;
    toGrid();                t[4] = clk ? clk() : 0;
    density();               t[5] = clk ? clk() : 0;
    solve(tune.pressureIters);   t[6] = clk ? clk() : 0;
    toParticles();
    skin();
    t[7] = clk ? clk() : 0;
    if (clk) for (int k = 0; k < 7; k++) prof[k] += t[k + 1] - t[k];
  }
};

}  // namespace fluid
