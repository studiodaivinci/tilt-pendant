// Mode "ink": Ink (ink in water), drops of glowing ink fall into still water inside the stone and bloom into curls
// (design notes, batch 2, section 7).
//
// Technique: Stam's stable fluids on a 40 x 40 grid (4 x 4 px cells) inside the circle, all integer (Q16):
// buoyancy (the ink is heavier than the water: force along gravity x density), vorticity confinement so the plume
// rolls into curls, damping and a touch of viscosity (a light blur that also kills the grid's odd-even ripple), a
// pressure projection (8 Gauss-Seidel sweeps, warm-started, the circle's wall holding zero-gradient pressure), then a
// semi-Lagrangian back-trace for the velocity and a MacCormack one for the ink (forward, back, half the error,
// clamped), which keeps the plumes' edges and curls on a coarse grid. A new drop every 6-10 s near the up rim; the
// ink fades with a ~32 s e-fold. The ink is drawn as light (field -> deep -> bright, dense cores toward white),
// softened 1-2-1 and upsampled 4x bilinear, under the dome.
//
// Motion: a lean changes the sinking direction and bends the plumes; a shake stirs (a few swirls), then the water
// calms.
// Memory: ~70 KB, one block (eight 7 KB grids, flags, display grid, tables).
#pragma once
#include <math.h>
#include <string.h>
#include <stdlib.h>
#include "../mode.h"
#include "../gfx.h"

class InkMode : public anim::Mode {
 public:
  InkMode() {
    for (int i = 0; i < PK_N; i++) {
      int c5 = i >> 3, c6 = i >> 2;
      if (c5 > 31) c5 = 31;
      if (c6 > 63) c6 = 63;
      pkR[i] = swap16((uint16_t)(c5 << 11)); pkG[i] = swap16((uint16_t)(c6 << 5)); pkB[i] = swap16((uint16_t)c5);
    }
    memset(u, 0, sizeof u); memset(v, 0, sizeof v); memset(d, 0, sizeof d); memset(p, 0, sizeof p);
    for (int j = 0; j < S; j++)
      for (int i = 0; i < S; i++) {
        float x = i - 0.5f - N / 2.0f, y = j - 0.5f - N / 2.0f;   // cell i's centre, cells from the screen centre
        fl[j * S + i] = (i > 0 && i <= N && j > 0 && j <= N && x * x + y * y < RADC * RADC) ? 1 : 0;
      }
    for (int c = S; c < S * S - S; c++)
      if (fl[c]) fl[c] |= (uint8_t)(((fl[c - 1] & 1) << 1) | ((fl[c + 1] & 1) << 2) | ((fl[c - S] & 1) << 3) | ((fl[c + S] & 1) << 4));
    for (int i = 0; i < 256; i++) {   // ink density (Q16 >> 9) -> glow, soft saturation
      float x = i / 64.0f;
      glow[i] = (uint8_t)(255.0f * (1.0f - expf(-x * 1.9f)) + 0.5f);
    }
    for (int i = 0; i < 37; i++) swirlW[i] = (uint8_t)(255.0f * expf(-i / 12.0f) + 0.5f);
  }
  const char* name() const override { return "ink"; }

  void setup(const anim::Setup& s) override {
    dome.setup(s.upX, s.upY, s.rtX, s.rtY);
    buildColours(s.colorway);
    if (!started) {
      started = true;
      float gx = s.downX, gy = s.downY, m = sqrtf(gx * gx + gy * gy);
      if (m < 0.3f) { gx = 0; gy = 1; } else { gx /= m; gy /= m; }
      // an older cloud low down, and a drop that fell ~3 s ago, so the mode opens on a plume
      drop(gx, gy, 0.0f, 0.75f, 1.0f);   // (~54 steps: a short pause on the C3 when the mode starts)
      for (int f = 0; f < 30; f++) sim(gx, gy, 0, 1.0f / 24.0f);
      drop(gx, gy, (rnd() - 0.5f) * 0.6f, 1.0f, 1.0f);
      for (int f = 0; f < 24; f++) sim(gx, gy, 0, 1.0f / 24.0f);
      nextDrop = 5.0f + 3.0f * rnd();
      display();
    }
  }

  void step(const anim::Input& in) override {
    float dt = in.dt > 0.1f ? 0.1f : (in.dt < 0 ? 0 : in.dt);
    nextDrop -= dt;
    if (nextDrop <= 0) {
      drop(in.gx, in.gy, (rnd() - 0.5f) * 1.2f, 1.0f, 0.8f + 0.3f * rnd());
      nextDrop = 6.0f + 4.0f * rnd();
    }
    sim(in.gx, in.gy, in.shake, dt);
    display();
  }

  MODE_HOT void draw(uint16_t* fb) override {
    const gfx::RoundMask& m = gfx::mask();
    uint16_t rb[S];
    for (int y = 0; y < gfx::W; y++) {
      uint16_t* o = fb + y * gfx::W;
      int L = m.L[y], R = m.R[y];
      if (L > R) { memset(o, 0, gfx::W * 2); continue; }
      for (int x = 0; x < L; x++) o[x] = 0;
      for (int x = R + 1; x < gfx::W; x++) o[x] = 0;
      int yq = 2 * y - 3, j0 = (yq >> 3) + 1, fy = yq & 7;   // cell centres sit at pixel 4i + 1.5
      const uint8_t* ia = disp + j0 * S;
      const uint8_t* ib = ia + S;
      for (int k = 0; k < S; k++) rb[k] = (uint16_t)(ia[k] * (8 - fy) + ib[k] * fy);
      int rx = 2 * L - 159, ry = 2 * y - 159, q2 = rx * rx + ry * ry, hy = dome.hly[y] * 26;
      const uint8_t* bay = gfx::BAYER[y & 3];
      for (int x = L; x <= R; x++, q2 += 4 * rx + 4, rx += 2) {
        int qv = q2 >> 4; if (qv > 1600) qv = 1600;
        int xq = 2 * x - 3, i0 = (xq >> 3) + 1, fx = xq & 7;
        int val = (rb[i0] * (8 - fx) + rb[i0 + 1] * fx) >> 6;
        int sh = dome.vig[qv], hl = (dome.hlx[x] * hy) >> 16;
        int r = bgR[qv] + ((tR[val] * sh) >> 8) + hl, g = bgG[qv] + ((tG[val] * sh) >> 8) + hl, b = bgB[qv] + ((tB[val] * sh) >> 8) + hl;
        int dd = bay[x & 3], d1 = dd >> 1;
        o[x] = pkR[r + d1] | pkG[g + (dd >> 2)] | pkB[b + d1];
      }
    }
  }

 private:
  // ---- tokens ---------------------------------------------------------------------------------------------
  static constexpr int N = 40;                  // cells per side (4 x 4 px each)
  static constexpr int S = N + 2;               // with a border
  static constexpr float RADC = 19.6f;          // the water's circle, cells
  static constexpr int ONE = 65536;             // Q16
  static constexpr float BUOY = 0.06f;         // cells/step^2 at full ink, per g
  static constexpr float DAMP = 0.03f;         // velocity lost per step
  static constexpr float VORT = 0.25f;          // vorticity confinement
  static constexpr float FADE_S = 32.0f;        // the ink's fade, s (e-fold)
  static constexpr int ITER = 8;
  static constexpr int PK_N = 420;

  int32_t u[S * S], v[S * S], d[S * S];         // velocity (cells/step) and ink, Q16
  int32_t u1[S * S], v1[S * S], d1[S * S];      // advection targets
  int32_t p[S * S], dv[S * S];                  // pressure, divergence (and scratch for the curl)
  uint8_t fl[S * S];                            // bit 0 water; bits 1-4: left, right, up, down neighbours are water
  uint8_t disp[S * S];                          // glow per cell for draw()
  uint8_t glow[256];
  uint8_t swirlW[37];
  int16_t tR[256], tG[256], tB[256];
  uint8_t bgR[1601], bgG[1601], bgB[1601];
  uint16_t pkR[PK_N], pkG[PK_N], pkB[PK_N];
  gfx::Dome dome;
  float nextDrop = 6.0f;
  uint32_t rng = 0xA5A5F00Du;
  bool started = false;

  static uint16_t swap16(uint16_t c) { return (uint16_t)((c >> 8) | (c << 8)); }
  float rnd() { rng ^= rng << 13; rng ^= rng >> 17; rng ^= rng << 5; return (rng >> 8) * (1.0f / 16777216.0f); }

  // a drop near the up rim (across: -1..1 of the half-width; along: 1 = at the rim), falling toward down
  void drop(float gx, float gy, float across, float along, float amount) {
    float m = sqrtf(gx * gx + gy * gy);
    if (m < 0.3f) { gx = 0; gy = 1; } else { gx /= m; gy /= m; }
    float cx = N / 2.0f + 0.5f - gx * along * (RADC - 4.5f) - gy * across * 8.0f;
    float cy = N / 2.0f + 0.5f - gy * along * (RADC - 4.5f) + gx * across * 8.0f;
    int i0 = (int)cx - 4, j0 = (int)cy - 4;
    for (int j = j0 < 1 ? 1 : j0; j <= j0 + 9 && j <= N; j++)
      for (int i = i0 < 1 ? 1 : i0; i <= i0 + 9 && i <= N; i++) {
        int c = j * S + i;
        if (!(fl[c] & 1)) continue;
        float dx = i - cx, dy = j - cy, r2 = dx * dx + dy * dy;
        if (r2 > 16.0f) continue;
        float w = expf(-r2 / 3.2f);
        d[c] += (int32_t)(ONE * amount * 1.4f * w);
        u[c] += (int32_t)(ONE * 0.18f * gx * w); v[c] += (int32_t)(ONE * 0.18f * gy * w);
      }
  }

  void sim(float gx, float gy, float shake, float dt) {
    const float k = dt * 24.0f;   // per-step amounts are tuned at 24 fps
    // forces: the ink sinks along gravity; vorticity confinement keeps the curls; damping calms the water
    const int bx = (int)(BUOY * gx * k * ONE), by = (int)(BUOY * gy * k * ONE);
    const int keep = (int)((1.0f - DAMP * k) * 256.0f);
    for (int c = S; c < S * S - S; c++) {
      if (!(fl[c] & 1)) { dv[c] = 0; continue; }
      int dd = d[c] > 2 * ONE ? 2 * ONE : d[c];
      u[c] = ((u[c] * keep) >> 8) + (int)(((int64_t)dd * bx) >> 16);
      v[c] = ((v[c] * keep) >> 8) + (int)(((int64_t)dd * by) >> 16);
      dv[c] = (v[c + 1] - v[c - 1] - u[c + S] + u[c - S]) >> 1;   // the curl, for now
    }
    const int vk = (int)(VORT * k * 256.0f);
    for (int j = 2; j < N; j++)
      for (int i = 2; i < N; i++) {
        int c = j * S + i;
        if ((fl[c] & 31) != 31) continue;
        int nx = abs(dv[c + 1]) - abs(dv[c - 1]), ny = abs(dv[c + S]) - abs(dv[c - S]);
        int ax = abs(nx), ay = abs(ny), mag = (ax > ay ? ax + (ay >> 1) : ay + (ax >> 1)) + 64;
        int w = dv[c], nxn = (nx << 8) / mag, nyn = (ny << 8) / mag;   // N / |N|, Q8 (32-bit divides)
        // force = VORT * (N x w): (ny w, -nx w) / |N|
        u[c] += (((nyn * (w >> 4)) >> 8) * vk) >> 4;
        v[c] -= (((nxn * (w >> 4)) >> 8) * vk) >> 4;
      }
    if (shake > 0.25f) swirl(shake);
    smooth(u); smooth(v);   // a touch of viscosity: kills the grid's odd-even ripple
    project();
    advect();
    const int fade = (int)(ONE * (1.0f - dt / FADE_S));
    for (int c = S; c < S * S - S; c++) d[c] = (int32_t)(((int64_t)d[c] * fade) >> 16);
  }

  // a few swirls at random places
  void swirl(float shake) {
    const int st = (int)(0.05f * (shake > 1.5f ? 1.5f : shake) * ONE);   // integer: no float per cell
    for (int n = 0; n < 2; n++) {
      int cx = 6 + (int)(rnd() * (N - 12)), cy = 6 + (int)(rnd() * (N - 12)), sg = rnd() < 0.5f ? -st : st;
      for (int j = cy - 6 < 1 ? 1 : cy - 6; j <= cy + 6 && j <= N; j++)
        for (int i = cx - 6 < 1 ? 1 : cx - 6; i <= cx + 6 && i <= N; i++) {
          int c = j * S + i;
          if (!(fl[c] & 1)) continue;
          int dx = i - cx, dy = j - cy, r2 = dx * dx + dy * dy;
          if (r2 > 36) continue;
          int w = (sg * swirlW[r2]) >> 8;   // swirlW: 256 exp(-r^2 / 12)
          u[c] += -dy * w; v[c] += dx * w;
        }
    }
  }

  // make the velocity divergence-free: the walls hold zero-gradient pressure
  void project() {
    for (int c = S; c < S * S - S; c++) {
      if (!(fl[c] & 1)) { u[c] = v[c] = 0; continue; }
    }
    for (int c = S; c < S * S - S; c++)
      dv[c] = (fl[c] & 1) ? -((u[c + 1] - u[c - 1] + v[c + S] - v[c - S]) >> 1) : 0;
    for (int it = 0; it < ITER; it++)
      for (int c = S; c < S * S - S; c++) {
        int f = fl[c];
        if (!(f & 1)) continue;
        int pc = p[c];
        int s = dv[c] + ((f & 2) ? p[c - 1] : pc) + ((f & 4) ? p[c + 1] : pc) + ((f & 8) ? p[c - S] : pc) + ((f & 16) ? p[c + S] : pc);
        p[c] = s >> 2;
      }
    for (int c = S; c < S * S - S; c++) {
      int f = fl[c];
      if (!(f & 1)) continue;
      int pc = p[c];
      u[c] -= (((f & 4) ? p[c + 1] : pc) - ((f & 2) ? p[c - 1] : pc)) >> 1;
      v[c] -= (((f & 16) ? p[c + S] : pc) - ((f & 8) ? p[c - S] : pc)) >> 1;
    }
  }

  // one back-trace per cell carries velocity; the ink goes MacCormack (forward, back, half the error, clamped to its
  // source cells), so plumes keep their edges on a coarse grid
  void advect() {
    const int LO = ONE / 2, HI = N * ONE + ONE / 2, VM = ONE * 3 / 2;
    for (int pass = 0; pass < 3; pass++) {
      int32_t* dst = pass == 0 ? d1 : (pass == 1 ? dv : p);   // pass 2's target is unused: velocity goes to u1/v1
      const int32_t* src = pass == 1 ? d1 : d;
      const int sg = pass == 1 ? -1 : 1;                       // pass 1 traces forward (undoes the step)
      for (int j = 1; j <= N; j++)
        for (int i = 1; i <= N; i++) {
          int c = j * S + i;
          if (!(fl[c] & 1)) { if (pass == 2) { u1[c] = v1[c] = 0; } else dst[c] = 0; continue; }
          int uc = u[c], vc = v[c];
          if (uc > VM) uc = VM; if (uc < -VM) uc = -VM;
          if (vc > VM) vc = VM; if (vc < -VM) vc = -VM;
          int x = i * ONE - sg * uc, y = j * ONE - sg * vc;
          if (x < LO) x = LO; if (x > HI) x = HI;
          if (y < LO) y = LO; if (y > HI) y = HI;
          int i0 = x >> 16, j0 = y >> 16, fx = (x >> 8) & 255, fy = (y >> 8) & 255;
          int c0 = j0 * S + i0;
          if (pass == 2) {
            u1[c] = bil(u, c0, fx, fy); v1[c] = bil(v, c0, fx, fy);
            int32_t a0 = d[c0], a1 = d[c0 + 1], a2 = d[c0 + S], a3 = d[c0 + S + 1];
            int32_t lo = a0 < a1 ? a0 : a1, hi = a0 > a1 ? a0 : a1;
            if (a2 < lo) lo = a2; if (a2 > hi) hi = a2; if (a3 < lo) lo = a3; if (a3 > hi) hi = a3;
            int32_t e = d1[c] + ((d[c] - dv[c]) >> 1);
            d1[c] = e < lo ? lo : (e > hi ? hi : e);
          } else dst[c] = bil(src, c0, fx, fy);
        }
    }
    memcpy(u, u1, sizeof u); memcpy(v, v1, sizeof v); memcpy(d, d1, sizeof d);
  }
  static inline int32_t bil(const int32_t* a, int c0, int fx, int fy) {
    int32_t t = (a[c0] * (256 - fx) + a[c0 + 1] * fx) >> 8;
    int32_t b = (a[c0 + S] * (256 - fx) + a[c0 + S + 1] * fx) >> 8;
    return (t * (256 - fy) + b * fy) >> 8;
  }

  // a 1-2-1 blur of a field over the water (the walls hold their neighbours' value): u1 is the scratch
  void smooth(int32_t* a) {
    for (int c = S; c < S * S - S; c++) {
      int f = fl[c];
      if (!(f & 1)) { u1[c] = 0; continue; }
      int ac = a[c];
      u1[c] = (12 * ac + ((f & 2) ? a[c - 1] : ac) + ((f & 4) ? a[c + 1] : ac) + ((f & 8) ? a[c - S] : ac) + ((f & 16) ? a[c + S] : ac)) >> 4;
    }
    for (int c = S; c < S * S - S; c++) a[c] = u1[c];
  }

  // ink -> glow per cell, softened 1-2-1 so the 4x upsample has no blocks
  void display() {
    for (int c = 0; c < S * S; c++) {
      int x = d[c] >> 9;
      v1[c] = (fl[c] & 1) ? glow[x < 0 ? 0 : (x > 255 ? 255 : x)] : 0;
    }
    for (int j = 0; j < S; j++)
      for (int i = 0; i < S; i++) {
        int c = j * S + i;
        if (i == 0 || j == 0 || i == S - 1 || j == S - 1) { disp[c] = 0; continue; }
        int sum = 4 * v1[c] + 2 * (v1[c - 1] + v1[c + 1] + v1[c - S] + v1[c + S]) + v1[c - S - 1] + v1[c - S + 1] + v1[c + S - 1] + v1[c + S + 1];
        disp[c] = (uint8_t)(sum >> 4);
      }
  }

  static int to8(float v) { int i = (int)(v * 255.0f + 0.5f); return i < 0 ? 0 : (i > 255 ? 255 : i); }

  void buildColours(int cw) {
    const gfx::Colorway& c = gfx::colorway(cw);
    for (int q = 0; q <= 1600; q++) {
      float r2 = q / 1600.0f, sh = 1.0f - 0.35f * r2, e = sqrtf(r2) - 0.72f;
      if (e < 0) e = 0;
      float vv = 1.0f - 0.45f * fminf(e / 0.28f, 1.0f);
      bgR[q] = (uint8_t)to8((c.field[0] * sh + 0.012f) * vv);
      bgG[q] = (uint8_t)to8((c.field[1] * sh + 0.012f) * vv);
      bgB[q] = (uint8_t)to8((c.field[2] * sh + 0.012f) * vv);
    }
    float M[3];
    for (int k = 0; k < 3; k++) M[k] = 0.5f * (c.deep[k] + c.bright[k]);
    float lum = 0.30f * M[0] + 0.59f * M[1] + 0.11f * M[2];
    for (int k = 0; k < 3; k++) { float x = lum + (M[k] - lum) * 1.35f; M[k] = x < 0 ? 0 : (x > 1 ? 1 : x); }
    for (int i = 0; i < 256; i++) {   // glow -> light over the field: deep, the saturated middle, bright, toward white
      float a = i / 255.0f, col[3];
      for (int k = 0; k < 3; k++) {
        float D = c.deep[k] * 1.25f, B = c.bright[k], x;
        if (a < 0.30f) x = D * (a / 0.30f);
        else if (a < 0.60f) { float t = (a - 0.30f) / 0.30f; x = D + (M[k] - D) * t; }
        else if (a < 0.88f) { float t = (a - 0.60f) / 0.28f; x = M[k] + (B - M[k]) * t; }
        else { float t = (a - 0.88f) / 0.12f; x = B + (1.0f - B) * 0.6f * t; }
        col[k] = x;
      }
      tR[i] = (int16_t)to8(col[0]); tG[i] = (int16_t)to8(col[1]); tB[i] = (int16_t)to8(col[2]);
    }
  }
};
