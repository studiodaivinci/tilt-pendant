// Mode "lava": Lava (lava lamp), wax that heats at the bottom (down), rises, cools at the top and sinks
// (design notes, batch 2, section 6).
//
// Technique: 7 metaballs, each with a temperature: heated by the down rim, cooled by the up rim, and in transit it
// keeps its heat; buoyancy = (temperature - 0.5) x "up", drag, a speed cap, a soft push between very close balls
// (so blobs pass through each other, stretching and pinching off), and hot wax swells a little. The physics is a few
// hundred floats a frame. The field uses a compact kernel (1 - d^2/R^2)^3 with R = 2 r from a table, summed at full
// resolution a row at a time in draw(): each ball adds its kernel, its heat-weighted kernel and its slope toward up
// over its span of the row (integer maths). Per pixel the field gives the halo (outside), a ~1 px anti-aliased
// edge, and the wax from its deep rim inward; the heat field adds the bright, near-white glow of hot wax; the slope
// adds a rim light where the surface faces "up"; outside, the heater glows faintly at the down rim.
//
// Motion: a lean moves "up" (and the heater, at the down rim) so the column bends and the blobs drift to the new
// up; turn it over and the lamp slowly turns over too; a shake wobbles and splits the blobs.
// Memory: ~16 KB (row accumulators and tables).
#pragma once
#include <math.h>
#include <string.h>
#include "../mode.h"
#include "../gfx.h"

class LavaMode : public anim::Mode {
 public:
  LavaMode() {
    for (int i = 0; i < PK_N; i++) {
      int c5 = i >> 3, c6 = i >> 2;
      if (c5 > 31) c5 = 31;
      if (c6 > 63) c6 = 63;
      pkR[i] = swap16((uint16_t)(c5 << 11)); pkG[i] = swap16((uint16_t)(c6 << 5)); pkB[i] = swap16((uint16_t)c5);
    }
    for (int i = 0; i < 256; i++) {   // kernel (1 - u)^3 and its slope's (1 - u)^2, u = d^2 / R^2 in 1/256
      float u = 1.0f - i / 256.0f;
      ker[i] = (uint16_t)(1024.0f * u * u * u + 0.5f);
      kd2[i] = (uint16_t)(4096.0f * u * u + 0.5f);
    }
    // display value from the field (by F / 8): continuous, steep across the surface (a ~1 px anti-aliased edge)
    for (int i = 0; i < NV; i++) {
      float F = (i + 0.5f) * 8.0f, v;
      if (F < 0.9f * THR) { float a = F / (0.9f * THR); v = 47.0f * a * a; }   // the halo
      else if (F < THR) v = 47.0f + 16.0f * (F - 0.9f * THR) / (0.1f * THR);    // the edge band
      else { float e = (F - THR) / (1.5f * THR); v = 64.0f + 191.0f * 0.34f * sqrtf(e > 1 ? 1 : e); }   // cool wax
      vF[i] = (uint8_t)(v + 0.5f);
      float hh = (F - 0.6f * THR) / (1.6f * THR);                                // the heat field's glow
      vH[i] = (uint8_t)(hh <= 0 ? 0 : 191.0f * 0.62f * (hh > 1 ? 1 : hh * (2 - hh)) + 0.5f);
      float e = (F - THR) / (0.9f * THR);                                         // the rim light, just inside
      rimW[i] = (uint8_t)(F < THR ? 0 : 255.0f * (e > 1 ? 0 : (1 - e) * (1 - e)));
    }
  }
  const char* name() const override { return "lava"; }

  void setup(const anim::Setup& s) override {
    dome.setup(s.upX, s.upY, s.rtX, s.rtY);
    buildColours(s.colorway);
    if (!started) {
      seed(s.downX, s.downY);
      started = true;
    }
  }

  void step(const anim::Input& in) override {
    float dt = in.dt > 0.1f ? 0.1f : (in.dt < 0 ? 0 : in.dt);
    physics(in.gx, in.gy, in.shake, dt);
    prepare();
  }

  // the field at full resolution, a row at a time: each ball adds its kernel (and its heat and slope) over its span
  MODE_HOT void draw(uint16_t* fb) override {
    const gfx::RoundMask& m = gfx::mask();
    const int sStep = -iux;   // the heater's coordinate (px x 256 toward down) per pixel
    for (int y = 0; y < gfx::W; y++) {
      uint16_t* o = fb + y * gfx::W;
      int L = m.L[y], R = m.R[y];
      if (L > R) { memset(o, 0, gfx::W * 2); continue; }
      for (int x = 0; x < L; x++) o[x] = 0;
      for (int x = R + 1; x < gfx::W; x++) o[x] = 0;
      for (int x = L; x <= R; x++) { aF[x] = 0; aH[x] = 0; aG[x] = 0; }
      const int py4 = 4 * y + 2;
      for (int k = 0; k < NB; k++) {
        const Pre& c = pre[k];
        int dy = py4 - c.by4;
        if (dy <= -c.R4 || dy >= c.R4) continue;
        int dy2 = dy * dy, hw = (int)gfx::isqrt((uint32_t)(c.R4 * c.R4 - dy2));
        int x0 = (c.bx4 - hw + 1) >> 2, x1 = (c.bx4 + hw - 2) >> 2;   // pixel centres inside the reach
        if (x0 < L) x0 = L;
        if (x1 > R) x1 = R;
        if (x0 > x1) continue;
        int dx = 4 * x0 + 2 - c.bx4;
        int D = ((dx * iux + dy * iuy) >> 2) * c.gs >> 8, Ds = (iux * c.gs) >> 8;   // the slope toward up, Q8
        for (int x = x0; x <= x1; x++, dx += 4, D += Ds) {
          uint32_t idx = ((uint32_t)(dx * dx + dy2) * c.inv) >> 16;
          if (idx > 255) idx = 255;
          int kv = ker[idx];
          aF[x] += kv; aH[x] += (kv * c.heat) >> 8; aG[x] += (kd2[idx] * D) >> 12;
        }
      }
      int rx = 2 * L - 159, ry = 2 * y - 159, q2 = rx * rx + ry * ry, hy = dome.hly[y] * 26;
      int sq = -(((2 * L - 159) * iux + (2 * y - 159) * iuy) >> 1);   // px x 256 toward down
      const uint8_t* bay = gfx::BAYER[y & 3];
      for (int x = L; x <= R; x++, q2 += 4 * rx + 4, rx += 2, sq += sStep) {
        int qv = q2 >> 4; if (qv > 1600) qv = 1600;
        int fi = aF[x] >> 3; if (fi >= NV) fi = NV - 1;
        int v = vF[fi];
        if (v >= 64) {
          int hi = aH[x] >> 3; if (hi >= NV) hi = NV - 1;
          v += vH[hi];
          int gg = aG[x];
          if (gg > 0) { int add = (gg * rimW[fi]) >> 16; v += add > 70 ? 70 : add; }
          if (v > 255) v = 255;
        } else {
          int hg = (sq - 50 * 256) >> 9;   // the heater: a glow over the last ~30 px of the down rim
          if (hg > 0) { v += hg > 22 ? 22 : hg; if (v > 47) v = 47; }
        }
        int sh = dome.vig[qv], hl = (dome.hlx[x] * hy) >> 16;
        int r = bgR[qv] + ((tR[v] * sh) >> 8) + hl, g = bgG[qv] + ((tG[v] * sh) >> 8) + hl, b = bgB[qv] + ((tB[v] * sh) >> 8) + hl;
        int d = bay[x & 3], d1 = d >> 1;
        o[x] = pkR[r + d1] | pkG[g + (d >> 2)] | pkB[b + d1];
      }
    }
  }

 private:
  // ---- tokens ---------------------------------------------------------------------------------------------
  static constexpr int NB = 7;
  static constexpr int NV = 1024;               // display tables, by field / 8
  static constexpr float THR = 512.0f;          // the wax's surface in field units (a lone ball's centre is 1024)
  static constexpr float RK = 2.0f;             // kernel reach / radius
  static constexpr float BUOY = 14.0f;          // px/s^2 per unit of (temperature - 0.5)
  static constexpr float DRAG = 0.9f;           // 1/s
  static constexpr float VMAX = 10.0f;          // px/s
  static constexpr float HEAT = 0.55f, COOL = 0.55f;   // 1/s, at the rims
  static constexpr float RWALL = 76.0f;
  static constexpr int PK_N = 420;

  struct Ball { float x, y, vx, vy, r, t; };
  Ball b[NB];
  struct Pre { int bx4, by4, R4, gs, heat; uint32_t inv; };   // per ball, this frame: quarter px, reach, slope scale
  Pre pre[NB];
  int32_t aF[gfx::W], aH[gfx::W], aG[gfx::W];   // this row's field, heat-weighted field, slope toward up
  uint16_t ker[256], kd2[256];
  uint8_t vF[NV], vH[NV], rimW[NV];
  int iux = 0, iuy = -256;                       // up, Q8
  int16_t tR[256], tG[256], tB[256];            // display value -> light added over the field
  uint8_t bgR[1601], bgG[1601], bgB[1601];
  uint16_t pkR[PK_N], pkG[PK_N], pkB[PK_N];
  gfx::Dome dome;
  float ux = 0, uy = -1;                         // up (smoothed), unit
  uint32_t rng = 0x1234567u;
  bool started = false;

  static uint16_t swap16(uint16_t c) { return (uint16_t)((c >> 8) | (c << 8)); }
  float rnd() { rng ^= rng << 13; rng ^= rng >> 17; rng ^= rng << 5; return (rng >> 8) * (1.0f / 16777216.0f); }
  static float sstep(float e0, float e1, float x) { float t = (x - e0) / (e1 - e0); t = t < 0 ? 0 : (t > 1 ? 1 : t); return t * t * (3 - 2 * t); }

  void seed(float dx, float dy) {
    float m = sqrtf(dx * dx + dy * dy);
    if (m < 0.3f) { dx = 0; dy = 1; m = 1; }
    ux = -dx / m; uy = -dy / m;
    // along "up" (-1 = the bottom rim) and across, radius, temperature: a hot pool, two in transit, one cooling on top
    static const float S[NB][4] = {{-0.80f, -0.25f, 16, 0.62f}, {-0.78f, 0.30f, 14, 0.40f}, {-0.35f, 0.05f, 11, 0.85f},
                                   {0.10f, -0.35f, 10, 0.80f}, {0.35f, 0.35f, 9, 0.22f}, {0.75f, -0.05f, 12, 0.30f},
                                   {-0.05f, 0.50f, 8, 0.20f}};
    for (int i = 0; i < NB; i++) {
      float al = S[i][0] * 60.0f, ac = S[i][1] * 60.0f;
      b[i].x = ux * al - uy * ac; b[i].y = uy * al + ux * ac;
      b[i].vx = b[i].vy = 0; b[i].r = S[i][2]; b[i].t = S[i][3];
    }
    for (int f = 0; f < 24; f++) physics(dx, dy, 0, 1.0f / 24.0f);
    prepare();
  }

  void physics(float gx, float gy, float shake, float dt) {
    float m = sqrtf(gx * gx + gy * gy);
    if (m > 0.3f) { ux = -gx / m; uy = -gy / m; }   // up (the input is already smoothed); lying flat, the last one
    for (int i = 0; i < NB; i++) {
      Ball& p = b[i];
      float s = -(p.x * ux + p.y * uy) / RWALL;          // +1 at the down rim, -1 at the up rim
      p.t += (1.0f - p.t) * HEAT * dt * sstep(0.40f, 0.85f, s);   // the heater; in transit the wax keeps its heat
      p.t -= p.t * COOL * dt * sstep(0.40f, 0.85f, -s);
      float a = (p.t - 0.5f) * BUOY;
      float ax = a * ux - DRAG * p.vx, ay = a * uy - DRAG * p.vy;
      for (int j = 0; j < NB; j++) {                       // a soft push between close balls, so the wax keeps shape
        if (j == i) continue;
        float dx = p.x - b[j].x, dy = p.y - b[j].y, d2 = dx * dx + dy * dy, rr = 0.50f * (p.r + b[j].r);
        if (d2 < rr * rr && d2 > 1e-3f) { float d = sqrtf(d2), f = 4.0f * (rr - d) / rr; ax += f * dx / d; ay += f * dy / d; }
      }
      if (shake > 0.2f) { ax += (rnd() - 0.5f) * 90.0f * shake; ay += (rnd() - 0.5f) * 90.0f * shake; }
      p.vx += ax * dt; p.vy += ay * dt;
      float vm = shake > 0.2f ? VMAX * 3.0f : VMAX, v2 = p.vx * p.vx + p.vy * p.vy;
      if (v2 > vm * vm) { float k = vm / sqrtf(v2); p.vx *= k; p.vy *= k; }
      p.x += p.vx * dt; p.y += p.vy * dt;
      float rw = RWALL - 0.55f * p.r, d2 = p.x * p.x + p.y * p.y;
      if (d2 > rw * rw) {
        float d = sqrtf(d2), nx = p.x / d, ny = p.y / d, vn = p.vx * nx + p.vy * ny;
        p.x = nx * rw; p.y = ny * rw;
        if (vn > 0) { p.vx -= vn * nx; p.vy -= vn * ny; }
      }
    }
  }

  // per ball, this frame: its centre in quarter px, kernel reach, 1 / R^2 for the table index, heat, slope scale
  void prepare() {
    iux = (int)(ux * 256.0f); iuy = (int)(uy * 256.0f);
    for (int k = 0; k < NB; k++) {
      const Ball& p = b[k];
      float r = p.r * (0.90f + 0.22f * p.t), R = RK * r;
      Pre& c = pre[k];
      c.bx4 = (int)((p.x + 80.0f) * 4.0f); c.by4 = (int)((p.y + 80.0f) * 4.0f);
      c.R4 = (int)(R * 4.0f);
      c.inv = (uint32_t)(65536.0f * 256.0f / (R * R * 16.0f));
      c.heat = (int)(p.t * 256.0f);
      c.gs = (int)(6144.0f / (R * R) * 256.0f);   // -dF/d(up) = 6144 (1 - u)^2 (d . up) / R^2, Q8
    }
  }

  static int to8(float v) { int i = (int)(v * 255.0f + 0.5f); return i < 0 ? 0 : (i > 255 ? 255 : i); }

  void buildColours(int cw) {
    const gfx::Colorway& c = gfx::colorway(cw);
    for (int q = 0; q <= 1600; q++) {
      float r2 = q / 1600.0f, sh = 1.0f - 0.35f * r2, e = sqrtf(r2) - 0.72f;
      if (e < 0) e = 0;
      float v = 1.0f - 0.45f * fminf(e / 0.28f, 1.0f);
      bgR[q] = (uint8_t)to8((c.field[0] * sh + 0.012f) * v);
      bgG[q] = (uint8_t)to8((c.field[1] * sh + 0.012f) * v);
      bgB[q] = (uint8_t)to8((c.field[2] * sh + 0.012f) * v);
    }
    // a saturated middle between deep and bright (kept away from grey, so ember stays red-orange)
    float M[3], lum = 0;
    for (int k = 0; k < 3; k++) M[k] = 0.5f * (c.deep[k] + c.bright[k]);
    lum = 0.30f * M[0] + 0.59f * M[1] + 0.11f * M[2];
    for (int k = 0; k < 3; k++) { float v = lum + (M[k] - lum) * 1.35f; M[k] = v < 0 ? 0 : (v > 1 ? 1 : v); }
    for (int v = 0; v < 256; v++) {
      float col[3];
      for (int k = 0; k < 3; k++) {
        float F = c.field[k], D = c.deep[k], B = c.bright[k], x;
        if (v < 48) { float a = v / 47.0f; x = (D - F) * 0.80f * a; }   // halo: a deep tint over the field
        else if (v < 64) { float a = (v - 47) / 17.0f; x = ((D - F) * 0.80f) * (1 - a) + (D * 0.85f - F) * a; }
        else {
          float a = (v - 64) / 191.0f;
          if (a < 0.35f) { float t = a / 0.35f; x = D * 0.85f + (M[k] - D * 0.85f) * t; }
          else if (a < 0.75f) { float t = (a - 0.35f) / 0.40f; x = M[k] + (B - M[k]) * t; }
          else { float t = (a - 0.75f) / 0.25f; x = B + (1.0f - B) * 0.55f * t; }
          x -= F;   // light added over the field
        }
        col[k] = x;
      }
      tR[v] = (int16_t)to8(col[0]); tG[v] = (int16_t)to8(col[1]); tB[v] = (int16_t)to8(col[2]);
    }
  }
};
