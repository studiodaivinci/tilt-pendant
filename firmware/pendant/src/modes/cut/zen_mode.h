// Mode "zen": a dry garden in the stone (design notes, batch 2, section 23). Raked sand: rings around two
// mossy rocks, straight lines elsewhere. A smooth pebble rolls where the wearer leans (rolling friction holds it when
// still; a +-8 degree sway rolls it slowly to and fro) and presses a groove with small berms at its sides; a shake
// tosses it. The garden slowly forgets: the sand relaxes back to the rake pattern over ~2-3 minutes. The low sun
// stays put in the world (exaggerated 2x, as the boosted lean is), so a lean also turns the light across the raked lines.
//
// Technique: a 162 x 162 8-bit height map (a 1-pixel border) and the baked rake pattern it heals toward (two rows a
// frame). The pebble is one float body; it stamps its groove into the height map every pixel it travels (min for the
// groove, max for the berms outside grooves). Per pixel: the height's gradient against the light (two subtracts, a
// dot product) plus a little of the height, into the colourway's sand ramp; the rocks are baked boxes of normals
// and moss, lit by the same light; the pebble a lit sphere with its soft shadow. Integer per pixel.
// Memory: ~62 KB (26 KB height map, 25.6 KB rake pattern, rock boxes, tables), one block.
#pragma once
#include <math.h>
#include <string.h>
#include "../mode.h"
#include "../gfx.h"

class ZenMode : public anim::Mode {
 public:
  ZenMode() {
    for (int i = 0; i < PK_N; i++) {
      int c5 = i >> 3, c6 = i >> 2;
      if (c5 > 31) c5 = 31; if (c6 > 63) c6 = 63;
      pkR[i] = sw((uint16_t)(c5 << 11)); pkG[i] = sw((uint16_t)(c6 << 5)); pkB[i] = sw((uint16_t)c5);
    }
    for (int k = 0; k < 257; k++) nzT[k] = (uint8_t)(255.0f * sqrtf(1.0f - k / 256.0f));
    for (int k = 0; k < NSH; k++) {   // the pebble's soft shadow by d^2 (px)
      float d = sqrtf((float)k), e = (d - (RP - 1.0f)) / 3.0f;
      float v = e <= 0 ? 1.0f : (e >= 1 ? 0.0f : 1.0f - e * e * (3 - 2 * e));
      shT[k] = (uint8_t)(120.0f * v);
    }
  }
  const char* name() const override { return "zen"; }

  void setup(const anim::Setup& s) override {
    dome.setup(s.upX, s.upY, s.rtX, s.rtY);
    upX = s.upX; upY = s.upY; rtX = s.rtX; rtY = s.rtY;
    buildRamps(gfx::palette(s.colorway));
    if (s.upX != gUpX || s.upY != gUpY || s.rtX != gRtX || s.rtY != gRtY) {   // only when the orientation changes
      buildGarden();   // the rake pattern and rocks sit in the pendant's frame
      gUpX = s.upX; gUpY = s.upY; gRtX = s.rtX; gRtY = s.rtY;
    }
    float lx = -0.38f * s.rtX + 0.50f * s.upX, ly = -0.38f * s.rtY + 0.50f * s.upY, ln = sqrtf(lx * lx + ly * ly);
    baseLx = lx / ln; baseLy = ly / ln;
    if (!started) {
      memset(hmap, 128, sizeof hmap);
      for (int y = 0; y < gfx::W; y++) memcpy(hmap + (y + 1) * HW + 1, rake + y * gfx::W, gfx::W);
      // the pebble starts low and to the right of the middle, with the line it drew getting there (half healed)
      for (int k = 0; k <= 60; k++) {
        float t = k / 60.0f;
        float u = -50.0f + 60.0f * t, v = -20.0f - 28.0f * t + 10.0f * sinf(t * 3.1416f);
        stamp(80.0f + u * rtX + v * upX, 80.0f + u * rtY + v * upY, 0.55f);
      }
      px = 80.0f + 10.0f * rtX - 48.0f * upX; py = 80.0f + 10.0f * rtY - 48.0f * upY;
      lastX = px; lastY = py; vx = vy = 0;
      leanS = 0;
      started = true;
    }
  }

  void step(const anim::Input& in) override {
    float dt = in.dt > 0.1f ? 0.1f : (in.dt < 0 ? 0 : in.dt);
    // the lean in the pendant's frame (0 hanging straight); its push, relative to hanging straight
    float gu = in.gx * rtX + in.gy * rtY, gd = -(in.gx * upX + in.gy * upY);
    float gm = sqrtf(gu * gu + gd * gd);
    float th = gm > 0.25f ? atan2f(gu, gd) : leanS;
    leanS += (th - leanS) * (1.0f - expf(-dt / 0.3f));
    float fu = PUSH * gm * sinf(th), fd = PUSH * gm * (cosf(th) - 1.0f);
    float fx = fu * rtX - fd * upX, fy = fu * rtY - fd * upY;   // screen px/s^2
    // rolling: push, a little drag, rolling resistance (it holds still under a small push)
    vx += fx * dt; vy += fy * dt;
    float sp = sqrtf(vx * vx + vy * vy);
    float dec = (ROLL + DRAG * sp) * dt;
    if (sp <= dec) { vx = vy = 0; }
    else { vx -= vx / sp * dec; vy -= vy / sp * dec; }
    // a shake tosses it
    if (tossCool > 0) tossCool -= dt;
    if (in.shake > 0.35f && tossCool <= 0) {
      tossCool = 1.0f;
      rng ^= rng << 13; rng ^= rng >> 17; rng ^= rng << 5;
      float a = (rng >> 8) * (6.2832f / 16777216.0f);
      vx += 70.0f * in.shake * cosf(a); vy += 70.0f * in.shake * sinf(a);
    }
    px += vx * dt; py += vy * dt;
    // the garden's rim and the rocks: push out, bounce softly
    collide(80.0f, 80.0f, RIM - RP, true);
    for (int k = 0; k < 2; k++) collide(rock[k].cx, rock[k].cy, rock[k].cr + RP, false);
    // the groove: a stamp every pixel travelled
    float ddx = px - lastX, ddy = py - lastY, dist = sqrtf(ddx * ddx + ddy * ddy);
    if (dist >= 1.0f) {
      int n = (int)dist;
      for (int k = 1; k <= n; k++) stamp(lastX + ddx * k / dist, lastY + ddy * k / dist, 1.0f);
      lastX += ddx * n / dist; lastY += ddy * n / dist;
    }
    // the garden forgets: two rows a frame relax toward the rake pattern (about 1/16 of the way per sweep)
    for (int k = 0; k < 2; k++) {
      uint8_t* h = hmap + (healRow + 1) * HW + 1;
      const uint8_t* t = rake + healRow * gfx::W;
      for (int x = 0; x < gfx::W; x++) {
        int d = t[x] - h[x];
        if (d > 0) h[x] = (uint8_t)(h[x] + ((d + 15) >> 4));
        else if (d < 0) h[x] = (uint8_t)(h[x] - ((-d + 15) >> 4));
      }
      healRow = healRow + 1 >= gfx::W ? 0 : healRow + 1;
    }
    // the sun stays put in the world: the light turns with the lean
    float lr = 2.0f * leanS; lr = lr > 0.8f ? 0.8f : (lr < -0.8f ? -0.8f : lr);   // at most ~45 degrees
    float cl = cosf(lr), sl = sinf(lr);
    float lx = baseLx * cl - baseLy * sl, ly = baseLx * sl + baseLy * cl;
    Lx = (int)(lx * 154.0f); Ly = (int)(ly * 154.0f); Lz = 205;   // ~37 degrees up
    pebX = (int)(px * 256.0f); pebY = (int)(py * 256.0f);
    shX = (int)((px - lx * 3.2f) * 256.0f); shY = (int)((py - ly * 3.2f) * 256.0f);
  }

  MODE_HOT void draw(uint16_t* fb) override {
    const gfx::RoundMask& m = gfx::mask();
    const int lx = Lx, ly = Ly, lz = Lz;
    const int pbx0 = (pebX >> 8) - RP - 1, pbx1 = (pebX >> 8) + RP + 1, pby0 = (pebY >> 8) - RP - 1, pby1 = (pebY >> 8) + RP + 1;
    const int sbx0 = (shX >> 8) - RP - 4, sbx1 = (shX >> 8) + RP + 4, sby0 = (shY >> 8) - RP - 4, sby1 = (shY >> 8) + RP + 4;
    for (int y = 0; y < gfx::W; y++) {
      uint16_t* o = fb + y * gfx::W;
      int L = m.L[y], R = m.R[y];
      if (L > R) { memset(o, 0, gfx::W * 2); continue; }
      for (int x = 0; x < L; x++) o[x] = 0;
      for (int x = R + 1; x < gfx::W; x++) o[x] = 0;
      const uint8_t* h = hmap + (y + 1) * HW + 1;
      int rx = 2 * L - 159, q2 = rx * rx + (2 * y - 159) * (2 * y - 159), hy = dome.hly[y] * 26;
      const uint8_t* bay = gfx::BAYER[y & 3];
      bool shRow = y >= sby0 && y <= sby1, pbRow = y >= pby0 && y <= pby1;
      int rk0 = -1, rk1 = -1;   // rocks on this row
      for (int k = 0; k < 2; k++)
        if (y >= rock[k].y0 && y < rock[k].y0 + RB) { if (rk0 < 0) rk0 = k; else rk1 = k; }
      for (int x = L; x <= R; x++, q2 += 4 * rx + 4, rx += 2) {
        int gx = h[x + 1] - h[x - 1], gy = h[x + HW] - h[x - HW];
        int I = SAND_I + ((-(gx * lx) - gy * ly) >> 6) + ((h[x] - 128) >> 2);
        I = I < 0 ? 0 : (I > 255 ? 255 : I);
        int r = sandR[I], g = sandG[I], b = sandB[I];
        if (shRow && x >= sbx0 && x <= sbx1) {   // the pebble's shadow on the sand
          int dx = (x << 8) + 128 - shX, dy = (y << 8) + 128 - shY, d2 = (dx * dx + dy * dy) >> 16;
          if (d2 < NSH) { int s = 256 - shT[d2]; r = (r * s) >> 8; g = (g * s) >> 8; b = (b * s) >> 8; }
        }
        if (rk0 >= 0) { rockPx(rk0, x, y, lx, ly, lz, r, g, b); if (rk1 >= 0) rockPx(rk1, x, y, lx, ly, lz, r, g, b); }
        if (pbRow && x >= pbx0 && x <= pbx1) pebblePx(x, y, lx, ly, lz, r, g, b);
        int qv = q2 >> 4, sh = dome.vig[qv > 1600 ? 1600 : qv], hl = (dome.hlx[x] * hy) >> 16;
        int d = bay[x & 3], d1 = d >> 1;
        o[x] = pkR[((r * sh) >> 8) + hl + d1] | pkG[((g * sh) >> 8) + hl + (d >> 2)] | pkB[((b * sh) >> 8) + hl + d1];
      }
    }
  }

 private:
  static const int PK_N = 320;
  static const int HW = gfx::W + 2;     // the height map's row, with a border
  static const int RP = 9;              // the pebble's radius, px
  static const int RB = 36;             // rock box size
  static const int NSH = 220;
  static const int SAND_I = 122;
  static constexpr float RIM = 76.0f;   // the garden's edge, px from the centre
  static constexpr float PUSH = 260.0f; // px/s^2 per g of lean
  static constexpr float ROLL = 8.0f;   // rolling resistance, px/s^2
  static constexpr float DRAG = 0.6f;   // per s

  struct Rock {
    float cx, cy, cr;                   // screen centre and collision radius
    int x0, y0;                         // box corner
    uint8_t a[RB * RB];                 // coverage
    int8_t nx[RB * RB], ny[RB * RB];    // surface normal, Q7 (screen)
    uint8_t moss[RB * RB];
  };

  uint8_t hmap[HW * HW];
  uint8_t rake[gfx::W * gfx::W];
  Rock rock[2];
  uint16_t pkR[PK_N], pkG[PK_N], pkB[PK_N];
  uint8_t sandR[256], sandG[256], sandB[256];
  uint8_t rockC[2][256][3];            // bare rock and moss, by light
  uint8_t pebC[256][3];
  uint8_t nzT[257], shT[NSH];
  gfx::Dome dome;
  int upX = 0, upY = -1, rtX = 1, rtY = 0, gUpX = 99, gUpY = 99, gRtX = 99, gRtY = 99;
  float px = 100, py = 100, vx = 0, vy = 0, lastX = 100, lastY = 100, leanS = 0, tossCool = 0, baseLx = -0.6f, baseLy = -0.8f;
  int Lx = -92, Ly = -123, Lz = 205, pebX = 0, pebY = 0, shX = 0, shY = 0, healRow = 0;
  uint32_t rng = 0x51ED270Bu;
  bool started = false;

  static inline uint16_t sw(uint16_t v) { return (uint16_t)((v >> 8) | (v << 8)); }

  // keep the pebble inside a circle (rim) or outside one (a rock), bouncing softly
  void collide(float cx, float cy, float r, bool inside) {
    float dx = px - cx, dy = py - cy, d = sqrtf(dx * dx + dy * dy);
    if (d < 0.001f) return;
    float nx = dx / d, ny = dy / d;
    bool hit = inside ? d > r : d < r;
    if (!hit) return;
    px = cx + nx * r; py = cy + ny * r;
    float vn = vx * nx + vy * ny;
    if ((inside && vn > 0) || (!inside && vn < 0)) { vx -= 1.35f * vn * nx; vy -= 1.35f * vn * ny; }
  }

  // press the pebble's groove at screen (x, y): the groove (min) inside, berms (max, only on unpressed sand) outside.
  // depth 0..1 (a half-healed line for the start)
  void stamp(float x, float y, float depth) {
    int cx = (int)(x * 16.0f), cy = (int)(y * 16.0f);   // Q4
    int x0 = (int)x - 11, x1 = (int)x + 11, y0 = (int)y - 11, y1 = (int)y + 11;
    int gd = (int)(30.0f * depth), bh = (int)(10.0f * depth);
    for (int yy = y0; yy <= y1; yy++) {
      if (yy < 0 || yy >= gfx::W) continue;
      uint8_t* row = hmap + (yy + 1) * HW + 1;
      for (int xx = x0; xx <= x1; xx++) {
        if (xx < 0 || xx >= gfx::W) continue;
        int dx = xx * 16 + 8 - cx, dy = yy * 16 + 8 - cy, d2 = dx * dx + dy * dy;   // Q8 px^2
        if (d2 < 49 * 256) {          // r < 7 px: the groove, rounded
          int G = 128 - gd + ((gd * 3 / 4) * d2) / (49 * 256);
          if (row[xx] > G) row[xx] = (uint8_t)G;
        } else if (d2 < 110 * 256 && row[xx] >= 118) {   // 7-10.5 px: the berm
          int e = d2 - 76 * 256; if (e < 0) e = -e;
          int B = 136 + bh - (bh * e) / (34 * 256);
          if (row[xx] < B) row[xx] = (uint8_t)B;
        }
      }
    }
  }

  inline void rockPx(int k, int x, int y, int lx, int ly, int lz, int& r, int& g, int& b) const {
    const Rock& rk = rock[k];
    int bx = x - rk.x0;
    if ((unsigned)bx >= (unsigned)RB) return;
    int i = (y - rk.y0) * RB + bx, a = rk.a[i];
    if (!a) return;
    int nx = rk.nx[i], ny = rk.ny[i], nz = nzT[(nx * nx + ny * ny) >> 6];   // Q7, Q7, Q8
    int dl = (nx * lx + ny * ly) * 2 + nz * lz;   // Q16
    int I = 10 + (dl > 0 ? (dl * 300) >> 16 : 0);
    if (I > 255) I = 255;
    int mo = rk.moss[i];
    int cr = rockC[0][I][0] + (((rockC[1][I][0] - rockC[0][I][0]) * mo) >> 8);
    int cg = rockC[0][I][1] + (((rockC[1][I][1] - rockC[0][I][1]) * mo) >> 8);
    int cb = rockC[0][I][2] + (((rockC[1][I][2] - rockC[0][I][2]) * mo) >> 8);
    r += ((cr - r) * a) >> 8; g += ((cg - g) * a) >> 8; b += ((cb - b) * a) >> 8;
  }

  inline void pebblePx(int x, int y, int lx, int ly, int lz, int& r, int& g, int& b) const {
    int dx = (x << 8) + 128 - pebX, dy = (y << 8) + 128 - pebY;   // Q8 px
    int d2 = (dx * dx + dy * dy) >> 8;                              // Q8 px^2
    const int R2 = RP * RP * 256, RO = (RP + 1) * (RP + 1) * 256;
    if (d2 >= RO) return;
    int cov = d2 <= R2 ? 256 : 256 - (d2 - R2) * 256 / (RO - R2);
    int nx = dx / RP, ny = dy / RP;                                 // Q8 unit
    int k = (nx * nx + ny * ny) >> 8; if (k > 256) k = 256;
    int nz = nzT[k];
    int dl = nx * lx + ny * ly + nz * lz;                           // Q16
    int I = 30 + (dl > 0 ? (dl * 190) >> 16 : 0);
    int hx = nx - ((lx * 150) >> 8), hy = ny - ((ly * 150) >> 8);  // the glint, toward the light
    int s2 = (hx * hx + hy * hy) >> 8;
    if (s2 < 40) I += (40 - s2) * 3;
    if (I > 255) I = 255;
    r += ((pebC[I][0] - r) * cov) >> 8; g += ((pebC[I][1] - g) * cov) >> 8; b += ((pebC[I][2] - b) * cov) >> 8;
  }

  static void ramp5(const float c[5][3], const int at[5], uint8_t* R, uint8_t* G, uint8_t* B, int stride) {
    for (int i = 0; i < 256; i++) {
      int k = 0;
      while (k < 3 && i > at[k + 1]) k++;
      float t = (i - at[k]) / (float)(at[k + 1] - at[k]);
      R[i * stride] = (uint8_t)(c[k][0] + (c[k + 1][0] - c[k][0]) * t + 0.5f);
      G[i * stride] = (uint8_t)(c[k][1] + (c[k + 1][1] - c[k][1]) * t + 0.5f);
      B[i * stride] = (uint8_t)(c[k][2] + (c[k + 1][2] - c[k][2]) * t + 0.5f);
    }
  }

  void buildRamps(const gfx::Palette& p) {
    float c[5][3];
    const int at[5] = {0, 80, 150, 215, 255};
    for (int ch = 0; ch < 3; ch++) {   // sand: shadowed deep to sunlit bright
      float f = p.field[ch], dp = p.deep[ch], b = p.bright[ch];
      c[0][ch] = f + (dp - f) * 0.35f; c[1][ch] = dp * 0.95f; c[2][ch] = dp + (b - dp) * 0.42f; c[3][ch] = b * 0.88f;
      c[4][ch] = b + (255.0f - b) * 0.3f;
    }
    ramp5(c, at, sandR, sandG, sandB, 1);
    const int atr[5] = {0, 40, 120, 200, 255};
    for (int ch = 0; ch < 3; ch++) {   // bare rock: dark and grey-ish
      float f = p.field[ch], dp = p.deep[ch], b = p.bright[ch], gr = (p.field[0] + p.field[1] + p.field[2]) / 3.0f;
      c[0][ch] = f * 0.5f; c[1][ch] = (f + gr) * 0.6f; c[2][ch] = f * 0.8f + dp * 0.35f + 10; c[3][ch] = dp * 0.5f + b * 0.42f + 14;
      c[4][ch] = b * 0.78f + 34;
    }
    ramp5(c, atr, &rockC[0][0][0], &rockC[0][0][1], &rockC[0][0][2], 3);
    for (int ch = 0; ch < 3; ch++) {   // moss: the deep tint, richer
      float f = p.field[ch], dp = p.deep[ch], b = p.bright[ch];
      c[0][ch] = f * 0.6f; c[1][ch] = dp * 0.45f; c[2][ch] = dp * 0.8f; c[3][ch] = dp + (b - dp) * 0.32f; c[4][ch] = dp + (b - dp) * 0.6f;
    }
    ramp5(c, atr, &rockC[1][0][0], &rockC[1][0][1], &rockC[1][0][2], 3);
    const int atp[5] = {0, 40, 110, 190, 255};
    for (int ch = 0; ch < 3; ch++) {   // the pebble: dark, polished
      float f = p.field[ch], dp = p.deep[ch], b = p.bright[ch];
      c[0][ch] = f * 0.4f; c[1][ch] = f * 0.9f + dp * 0.15f; c[2][ch] = f + dp * 0.45f; c[3][ch] = dp * 0.8f + b * 0.3f;
      c[4][ch] = b + (255.0f - b) * 0.6f;
    }
    ramp5(c, atp, &pebC[0][0], &pebC[0][1], &pebC[0][2], 3);
  }

  // the rake pattern and the rocks, in the pendant's frame (u right, v up, px from the centre)
  void buildGarden() {
    const float RU[2] = {-24.0f, 33.0f}, RV[2] = {16.0f, -4.0f}, RA[2] = {15.0f, 10.5f}, RBb[2] = {11.5f, 8.5f};
    const int RINGS[2] = {4, 3};
    const float P = 5.5f, A = 10.0f;
    const float cosk[2] = {1.0f, 0.5403f}, sink[2] = {0.0f, 0.8415f}, cos2k[2] = {1.0f, -0.4161f}, sin2k[2] = {0.0f, 0.9093f};   // k, 2k rad
    for (int k = 0; k < 2; k++) {
      Rock& rk = rock[k];
      rk.cx = 80.0f + RU[k] * rtX + RV[k] * upX; rk.cy = 80.0f + RU[k] * rtY + RV[k] * upY;
      rk.cr = (RA[k] + RBb[k]) * 0.5f;
      rk.x0 = (int)rk.cx - RB / 2; rk.y0 = (int)rk.cy - RB / 2;
      for (int j = 0; j < RB; j++)
        for (int i = 0; i < RB; i++) {
          float sx = rk.x0 + i + 0.5f - rk.cx, sy = rk.y0 + j + 0.5f - rk.cy;
          float u = sx * rtX + sy * rtY, v = sx * upX + sy * upY;
          float rr = sqrtf(u * u + v * v) + 1e-4f, sn = v / rr, cs = u / rr;   // sin/cos of the angle, no atan2
          float s3 = 3 * sn - 4 * sn * sn * sn, c3 = 4 * cs * cs * cs - 3 * cs;
          float c2 = cs * cs, s5 = sn * (16 * c2 * c2 - 12 * c2 + 1), c5 = cs * (16 * c2 * c2 - 20 * c2 + 5);
          float wob = 1.0f + 0.07f * (s3 * cosk[k] + c3 * sink[k]) + 0.05f * (s5 * cos2k[k] + c5 * sin2k[k]);
          float eu = u / (RA[k] * wob), ev = v / (RBb[k] * wob);
          float q = eu * eu + ev * ev;
          int idx = j * RB + i;
          float cov = (1.0f - sqrtf(q)) * RBb[k] / 1.2f + 0.5f;
          cov = cov < 0 ? 0 : (cov > 1 ? 1 : cov);
          rk.a[idx] = (uint8_t)(255.0f * cov);
          if (cov <= 0) { rk.nx[idx] = rk.ny[idx] = 0; rk.moss[idx] = 0; continue; }
          // a rounded boulder: height sqrt(1 - q) with facets; its normal in the pendant frame, then the screen
          float qq = q < 0.97f ? q : 0.97f, hz = sqrtf(1.0f - qq);
          float facet = 0.18f * sinf(7.0f * u / RA[k] + 2.0f * v / RBb[k] + k) ;
          float nu = eu / (RA[k] * wob) * 9.0f / hz + facet, nv = ev / (RBb[k] * wob) * 9.0f / hz;
          float nl = sqrtf(nu * nu + nv * nv + 1.0f);
          nu /= nl; nv /= nl;
          float nsx = nu * rtX + nv * upX, nsy = nu * rtY + nv * upY;
          rk.nx[idx] = (int8_t)(nsx * 120.0f); rk.ny[idx] = (int8_t)(nsy * 120.0f);
          float mz = nv * 0.9f + 0.2f + 0.3f * sinf(0.8f * u + 0.5f * v + k) * sinf(0.6f * v - 0.35f * u + 2.0f * k);   // moss on the tops
          rk.moss[idx] = (uint8_t)(255.0f * (mz < 0 ? 0 : (mz > 1 ? 1 : mz)));
        }
    }
    // the rake, integer (isqrt and the sine table): distances in Q4 px, from half-px offsets
    int ru2[2], rv2[2], mr4[2], lim4[2];
    for (int k = 0; k < 2; k++) {
      ru2[k] = (int)(RU[k] * 2); rv2[k] = (int)(RV[k] * 2); mr4[k] = (int)((RA[k] + RBb[k]) * 0.5f * 16.0f);
      lim4[k] = (int)((RINGS[k] + 0.5f) * P * 16.0f);
    }
    const int PH = (int)(65536.0f / (P * 16.0f)), AI = (int)A;   // phase per Q4 px; amplitude
    for (int y = 0; y < gfx::W; y++)
      for (int x = 0; x < gfx::W; x++) {
        int sx2 = 2 * x + 1 - 160, sy2 = 2 * y + 1 - 160;
        int u2 = sx2 * rtX + sy2 * rtY, v2 = sx2 * upX + sy2 * upY;
        int best = 1 << 30, bk = -1;
        for (int k = 0; k < 2; k++) {
          int du = u2 - ru2[k], dv = v2 - rv2[k];
          int d4 = (int)gfx::isqrt((uint32_t)(du * du + dv * dv) * 64u) - mr4[k];
          if (d4 < lim4[k] && d4 < best) { best = d4; bk = k; }
        }
        int h;
        if (bk >= 0) {
          int d = best < 0 ? 0 : best;
          h = 128 + ((AI * gfx::icos((uint16_t)(d * PH))) >> 14);
          if (d < 40) h += (8 * (40 - d)) / 40;   // sand banked against the rock
        } else h = 128 + ((AI * gfx::icos((uint16_t)((v2 * 8 + 21) * PH))) >> 14);
        rake[y * gfx::W + x] = (uint8_t)(h < 0 ? 0 : (h > 255 ? 255 : h));
      }
  }
};
