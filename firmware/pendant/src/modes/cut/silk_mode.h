// Mode "silk": hundreds of silk threads drift through a slow current; leaning combs them downhill
// (design notes, batch 2, section 19). 360 particles ride a smooth flow, the curl of a slowly evolving noise
// (so it never bunches up) plus a drift toward down that a lean bends; each draws its path into a long-exposure
// buffer that fades with a ~1.4 s half-life, so the paths read as threads. Their light depends on their direction
// against the light at the upper left (anisotropic, like real silk): threads lying across the light shine, threads
// along it go dim, so when the flow bends, the sheen moves through the threads together (the star). A shake adds a
// short-lived turbulence. Threads are born and die softly (a fade at both ends), and respawn when old or outside.
//
// Technique: the stream function sums six travelling plane waves on a 35 x 35 grid (fixed point, table sines); its
// curl by central differences gives a 33 x 33 velocity grid, sampled bilinearly per particle. The exposure is an 8-bit
// log intensity (pendulum's trick: the fade is a subtract of 1 per frame, done in draw()'s single pass, which also maps
// it through the colour ramp and the dome); deposits are bilinear dots added in linear terms. All integer per particle
// and per pixel. Memory: ~45 KB (the 25.6 KB exposure, grids, particles, tables).
#pragma once
#include <math.h>
#include <string.h>
#include <stdio.h>
#include "../mode.h"
#include "../gfx.h"

class SilkMode : public anim::Mode {
 public:
  SilkMode() {
    memset(buf, 0, sizeof buf);
    for (int i = 0; i < PK_N; i++) {
      int c5 = i >> 3, c6 = i >> 2;
      if (c5 > 31) c5 = 31;
      if (c6 > 63) c6 = 63;
      pkR[i] = swap16((uint16_t)(c5 << 11)); pkG[i] = swap16((uint16_t)(c6 << 5)); pkB[i] = swap16((uint16_t)c5);
    }
    lin[0] = 0;
    for (int v = 1; v < 256; v++) lin[v] = (uint16_t)lroundf(65535.0f * expf((v - 255) * (0.69314718f / STEPS)));
    for (int k = 0; k < 128; k++) logm[k] = (uint8_t)lroundf(STEPS * logf(1.0f + (k + 0.5f) / 128.0f) / 0.69314718f);
    // sheen by (T.L)^2 (Q8): across the light shines, along it dims
    for (int i = 0; i < 257; i++) {
      float c2 = i / 256.0f, s = 1.0f - c2;
      sheenT[i] = (uint8_t)lroundf(255.0f * (0.28f + 0.72f * s * s * s));
    }
    // the waves of the stream function: wavelength (px), direction, speed (cycles/s), amplitude (px^2/s)
    uint32_t h = 0x7F4A7C15u;
    auto r01 = [&h]() { h ^= h << 13; h ^= h >> 17; h ^= h << 5; return (h >> 8) * (1.0f / 16777216.0f); };
    for (int k = 0; k < NWAVE; k++) {
      bool turbW = k >= NCALM;
      float lam = turbW ? 26.0f + 14.0f * r01() : 100.0f + 80.0f * r01();
      float a = r01() * 6.2831853f;
      float kx = cosf(a) / lam, ky = sinf(a) / lam;   // cycles per px
      wIncI[k] = (uint16_t)(int)lroundf(kx * CELL * 65536.0f);
      wIncJ[k] = (uint16_t)(int)lroundf(ky * CELL * 65536.0f);
      wX0[k] = (uint16_t)(int)lroundf(kx * (-GHALF - CELL) * 65536.0f);
      wY0[k] = (uint16_t)(int)lroundf(ky * (-GHALF - CELL) * 65536.0f);
      wSpeed[k] = (turbW ? 0.25f : 0.035f) * (0.6f + 0.8f * r01()) * (r01() < 0.5f ? -1.0f : 1.0f);
      float vmax = turbW ? 26.0f : 7.5f;    // px/s at the wave's crest
      wAmp[k] = vmax * lam / 6.2831853f * (turbW ? 1.0f : (0.7f + 0.6f * r01()));
      wPh[k] = r01();
    }
  }
  const char* name() const override { return "silk"; }

  void setup(const anim::Setup& s) override {
    dome.setup(s.upX, s.upY, s.rtX, s.rtY);
    d0x = -s.upX; d0y = -s.upY; r0x = s.rtX; r0y = s.rtY;
    restX = (float)-s.upX; restY = (float)-s.upY;
    // the light at the upper left of the pendant's frame, in screen axes (Q14)
    float la = -0.6f, lb = -0.8f;
    lX = (int)lroundf((la * r0x + lb * d0x) * 16384.0f); lY = (int)lroundf((la * r0y + lb * d0y) * 16384.0f);
    buildColours(gfx::colorway(s.colorway));
    if (!started) {
      rng = 0x3C6EF372u;
      for (int i = 0; i < NP; i++) { spawn(p[i]); p[i].age = (uint16_t)(rnd() * p[i].life); }
      // run 2 s so the mode opens on threads, not dots
      anim::Input in = {};
      in.gx = s.downX; in.gy = s.downY; in.dt = 1.0f / 24.0f;
      for (int f = 0; f < 48; f++) {
        step(in);
        for (int i = 0; i < gfx::W * gfx::W; i++) if (buf[i]) buf[i]--;
      }
      started = true;
    }
  }

  void step(const anim::Input& in) override {
    float dt = in.dt > 0.1f ? 0.1f : (in.dt < 0.005f ? 0.005f : in.dt);
    int dtq = (int)(dt * 65536.0f);
    // turbulence from a shake, fading over ~3 s
    turb *= expf(-dt / 0.9f);
    if (in.shake > 0.25f) { float s = (in.shake - 0.25f) * 1.5f; if (s > turb) turb = s > 1.0f ? 1.0f : s; }
    for (int k = 0; k < NWAVE; k++) { wPh[k] += wSpeed[k] * dt; wPh[k] -= floorf(wPh[k]); }
    buildField();
    // the drift toward down, bent further by a lean (px/s, Q8)
    float m = sqrtf(in.gx * in.gx + in.gy * in.gy), w = m < 0.25f ? 0.0f : (m > 0.6f ? 1.0f : (m - 0.25f) / 0.35f);
    float dx = m > 1e-3f ? in.gx / m : restX, dy = m > 1e-3f ? in.gy / m : restY;
    float bx = (DRIFT * dx + LEAN * (in.gx - restX)) * w, by = (DRIFT * dy + LEAN * (in.gy - restY)) * w;
    int dvx = (int)lroundf(bx * 256.0f), dvy = (int)lroundf(by * 256.0f);
    decAcc += (int)(dt * 24.0f * 256.0f + 0.5f);
    dec = decAcc >> 8; decAcc &= 255;
    if (dec > 8) dec = 8;
    for (int i = 0; i < NP; i++) advance(p[i], dvx, dvy, dtq);
  }

  MODE_HOT void draw(uint16_t* fb) override {
    const gfx::RoundMask& msk = gfx::mask();
    const int dc = dec;
    for (int y = 0; y < gfx::W; y++) {
      uint16_t* o = fb + y * gfx::W;
      int L = msk.L[y], R = msk.R[y];
      if (L > R) { memset(o, 0, gfx::W * 2); continue; }
      for (int x = 0; x < L; x++) o[x] = 0;
      for (int x = R + 1; x < gfx::W; x++) o[x] = 0;
      uint8_t* bp = buf + y * gfx::W;
      int rx = 2 * L - 159, ry = 2 * y - 159, q2 = rx * rx + ry * ry, hy = dome.hly[y] * 26;
      const uint8_t* bay = gfx::BAYER[y & 3];
      for (int x = L; x <= R; x++, q2 += 4 * rx + 4, rx += 2) {
        int qv = q2 >> 4; if (qv > 1600) qv = 1600;
        int hl = (dome.hlx[x] * hy) >> 16;
        int r = bgR[qv] + hl, g = bgG[qv] + hl, b = bgB[qv] + hl;
        int v = bp[x];
        if (v) {
          v = v > dc ? v - dc : 0;
          bp[x] = (uint8_t)v;
          int sh = dome.vig[qv];
          r += (lR[v] * sh) >> 8; g += (lG[v] * sh) >> 8; b += (lB[v] * sh) >> 8;
        }
        int d = bay[x & 3], d1 = d >> 1;
        o[x] = pkR[r + d1] | pkG[g + (d >> 2)] | pkB[b + d1];
      }
    }
  }

  int profile(char* out, int cap, uint32_t frames) override {
    (void)frames;
    return snprintf(out, cap, "silk: turbulence %.2f", turb);
  }

 private:
  static const int NP = 360;
  static const int NWAVE = 8, NCALM = 6;         // six calm waves, two for a shake's turbulence
  static const int GN = 33;                      // velocity grid nodes per side (32 cells)
  static constexpr float CELL = 6.0f;            // px per cell
  static constexpr float GHALF = 96.0f;          // the grid spans -96..96 px
  static constexpr float STEPS = 34.0f;          // log steps per halving: a 1.4 s half-life at 24 fps
  static constexpr float DRIFT = 11.0f;          // px/s toward down
  static constexpr float LEAN = 26.0f;           // px/s of extra comb per g of lean
  static constexpr float DEPOSIT = 30000.0f;     // a thread's light per frame (of 65535), before sheen and fades
  static const int PK_N = 420;

  struct P { int32_t x, y; uint16_t age, life; uint8_t w; };

  uint8_t buf[gfx::W * gfx::W];                  // the exposure: log intensity, 0 = dark
  int32_t psi[(GN + 2) * (GN + 2)];              // stream function, Q4 px^2/s
  int16_t vgx[GN * GN], vgy[GN * GN];            // velocity, Q8 px/s
  P p[NP];
  uint16_t lin[256];
  uint8_t logm[128];
  uint8_t sheenT[257];
  uint8_t bgR[1601], bgG[1601], bgB[1601];
  uint8_t lR[256], lG[256], lB[256];
  uint16_t pkR[PK_N], pkG[PK_N], pkB[PK_N];
  uint16_t wIncI[NWAVE], wIncJ[NWAVE], wX0[NWAVE], wY0[NWAVE];
  float wSpeed[NWAVE], wAmp[NWAVE], wPh[NWAVE];
  gfx::Dome dome;

  float restX = 0, restY = 1, turb = 0;
  int lX = 0, lY = 0, decAcc = 0, dec = 1;
  int d0x = 0, d0y = 1, r0x = 1, r0y = 0;
  uint32_t rng = 1;
  bool started = false;

  static uint16_t swap16(uint16_t c) { return (uint16_t)((c >> 8) | (c << 8)); }
  static float clamp01(float v) { return v < 0 ? 0 : (v > 1 ? 1 : v); }
  float rnd() { rng ^= rng << 13; rng ^= rng >> 17; rng ^= rng << 5; return (rng >> 8) * (1.0f / 16777216.0f); }

  void spawn(P& q) {
    for (;;) {
      float x = rnd() * 2.0f - 1.0f, y = rnd() * 2.0f - 1.0f;
      if (x * x + y * y < 1.0f) { q.x = (int32_t)(x * 76.0f * 256.0f); q.y = (int32_t)(y * 76.0f * 256.0f); break; }
    }
    q.age = 0;
    q.life = (uint16_t)(60 + rnd() * 90);   // 2.5-6 s at 24 fps
    q.w = (uint8_t)(150 + rnd() * 105);
  }

  // linear (1..65535) -> log intensity
  inline int toLog(uint32_t l) const {
    int msb = 31 - __builtin_clz(l);
    int k = msb >= 7 ? (int)((l >> (msb - 7)) & 127) : (int)((l << (7 - msb)) & 127);
    int v = 255 - (int)STEPS * (16 - msb) + logm[k];
    return v < 0 ? 0 : (v > 255 ? 255 : v);
  }

  // the stream function on the grid (with a one-node border), then its curl
  void buildField() {
    int amp[NWAVE];
    uint16_t ph[NWAVE];
    float tk = turb;
    for (int k = 0; k < NWAVE; k++) {
      float a = wAmp[k] * (k >= NCALM ? tk : 1.0f + 0.6f * tk);
      amp[k] = (int)lroundf(a * 16.0f);   // Q4
      ph[k] = (uint16_t)(int)(wPh[k] * 65536.0f);
    }
    int nk = tk > 0.02f ? NWAVE : NCALM;
    const int GP = GN + 2;
    for (int j = 0; j < GP; j++)
      for (int i = 0; i < GP; i++) {
        int32_t s = 0;
        for (int k = 0; k < nk; k++)
          s += (amp[k] * gfx::isin((uint16_t)(ph[k] + wX0[k] + wY0[k] + i * wIncI[k] + j * wIncJ[k]))) >> 14;
        psi[j * GP + i] = s;
      }
    // v = (dpsi/dy, -dpsi/dx): central differences over 2 cells (12 px); Q4 px^2/s -> Q8 px/s: * 256 / (16 * 12)
    for (int j = 0; j < GN; j++)
      for (int i = 0; i < GN; i++) {
        const int32_t* c = psi + (j + 1) * GP + (i + 1);
        int32_t ddy = c[GP] - c[-GP], ddx = c[1] - c[-1];
        int vx = (ddy * 4) / 3, vy = -(ddx * 4) / 3;
        vgx[j * GN + i] = (int16_t)(vx > 32767 ? 32767 : (vx < -32768 ? -32768 : vx));
        vgy[j * GN + i] = (int16_t)(vy > 32767 ? 32767 : (vy < -32768 ? -32768 : vy));
      }
  }

  MODE_HOT void advance(P& q, int dvx, int dvy, int dtq) {
    // bilinear velocity (Q8 px/s) at the particle
    int gq = (int)(((int64_t)(q.x + (int32_t)(GHALF * 256)) * 10923) >> 16);   // Q8 cells
    int hq = (int)(((int64_t)(q.y + (int32_t)(GHALF * 256)) * 10923) >> 16);
    int i = gq >> 8, j = hq >> 8, fx = gq & 255, fy = hq & 255;
    if (i < 0) { i = 0; fx = 0; } if (i > GN - 2) { i = GN - 2; fx = 255; }
    if (j < 0) { j = 0; fy = 0; } if (j > GN - 2) { j = GN - 2; fy = 255; }
    const int16_t* ax = vgx + j * GN + i; const int16_t* ay = vgy + j * GN + i;
    int vx0 = ax[0] + (((ax[1] - ax[0]) * fx) >> 8), vx1 = ax[GN] + (((ax[GN + 1] - ax[GN]) * fx) >> 8);
    int vy0 = ay[0] + (((ay[1] - ay[0]) * fx) >> 8), vy1 = ay[GN] + (((ay[GN + 1] - ay[GN]) * fx) >> 8);
    int vx = vx0 + (((vx1 - vx0) * fy) >> 8) + dvx, vy = vy0 + (((vy1 - vy0) * fy) >> 8) + dvy;
    int32_t mx = (int32_t)(((int64_t)vx * dtq) >> 16), my = (int32_t)(((int64_t)vy * dtq) >> 16);
    q.x += mx; q.y += my;
    q.age++;
    int px = q.x >> 8, py = q.y >> 8;
    if (q.age >= q.life || px * px + py * py > 78 * 78) { spawn(q); return; }
    // light: soft birth and death, the per-thread weight, the sheen by direction against the light
    int a = q.age, rem = q.life - q.age;
    int env = a < 10 ? a * 25 : 256;
    if (rem < 16) env = (env * rem) >> 4;
    // (T.L)^2 in 32-bit: the velocity in Q4 px/s keeps the squares in range (|v| < ~250 px/s)
    int v4x = vx >> 4, v4y = vy >> 4;
    uint32_t v2 = (uint32_t)(v4x * v4x + v4y * v4y);
    int sh = 180;
    if (v2 > 16) {
      int dl = (v4x * lX + v4y * lY) >> 14;
      uint32_t c2 = ((uint32_t)(dl * dl) << 8) / v2;
      sh = sheenT[c2 > 256 ? 256 : c2];
    }
    uint32_t I = (uint32_t)(((uint64_t)(uint32_t)(DEPOSIT) * (uint32_t)(env * q.w >> 8) * (uint32_t)sh) >> 16);
    // fast threads (a shake) lay several dots along the frame's step, so they stay lines
    int am = (mx < 0 ? -mx : mx) + (my < 0 ? -my : my);
    int n = am < 180 ? 1 : (am < 360 ? 2 : (am < 540 ? 3 : 4));
    // light per length, not per frame: a thread that stalls (where the drift and the swirl cancel) stays a line
    // instead of piling up into a bright bead
    if (am < 150) I = (I * (uint32_t)(am < 22 ? 22 : am)) / 150;
    if (n == 1) deposit(q.x + (80 << 8), q.y + (80 << 8), I);
    else {
      uint32_t In = I / n;
      for (int k = 0; k < n; k++)
        deposit(q.x - (mx * k) / n + (80 << 8), q.y - (my * k) / n + (80 << 8), In);
    }
  }

  // a bilinear dot of linear light I (of 65535) at Q8 screen px, merged into the log exposure
  inline void deposit(int32_t X, int32_t Y, uint32_t I) {
    int x0 = (X - 128) >> 8, y0 = (Y - 128) >> 8, fx = (X - 128) & 255, fy = (Y - 128) & 255;
    if (x0 < 0 || y0 < 0 || x0 > gfx::W - 2 || y0 > gfx::W - 2) return;
    uint32_t w[4] = {(uint32_t)((256 - fx) * (256 - fy)), (uint32_t)(fx * (256 - fy)), (uint32_t)((256 - fx) * fy), (uint32_t)(fx * fy)};
    uint8_t* b0 = buf + y0 * gfx::W + x0;
    uint8_t* cell[4] = {b0, b0 + 1, b0 + gfx::W, b0 + gfx::W + 1};
    for (int k = 0; k < 4; k++) {
      uint32_t add = (I * w[k]) >> 16;
      if (!add) continue;
      uint32_t l = (uint32_t)lin[*cell[k]] + add;
      *cell[k] = (uint8_t)(l >= 65535 ? 255 : toLog(l));
    }
  }

  // ---- colour (setup only) ----------------------------------------------------------------------------------
  struct C3 { float r, g, b; };
  static C3 mixc(C3 a, C3 b, float t) { return {a.r + (b.r - a.r) * t, a.g + (b.g - a.g) * t, a.b + (b.b - a.b) * t}; }
  static int to8(float v) { int i = (int)(v * 255.0f + 0.5f); return i < 0 ? 0 : (i > 255 ? 255 : i); }

  void buildColours(const gfx::Colorway& cw) {
    const C3 F = {cw.field[0], cw.field[1], cw.field[2]}, D = {cw.deep[0], cw.deep[1], cw.deep[2]};
    const C3 B = {cw.bright[0], cw.bright[1], cw.bright[2]}, Wt = {1, 1, 1};
    for (int q = 0; q <= 1600; q++) {
      float r2 = q / 1600.0f, sh = 1.0f - 0.35f * r2, e = sqrtf(r2) - 0.72f;
      if (e < 0) e = 0;
      float v = 1.0f - 0.45f * fminf(e / 0.28f, 1.0f);
      bgR[q] = (uint8_t)to8((F.r * sh * 0.9f + 0.008f) * v);
      bgG[q] = (uint8_t)to8((F.g * sh * 0.9f + 0.008f) * v);
      bgB[q] = (uint8_t)to8((F.b * sh * 0.9f + 0.008f) * v);
    }
    // the ramp by linear light: field -> deep -> a saturated deep-bright -> bright -> a silver-white sheen
    C3 M = mixc(D, B, 0.5f);
    float lum = 0.30f * M.r + 0.59f * M.g + 0.11f * M.b;
    M = {clamp01(lum + (M.r - lum) * 1.3f), clamp01(lum + (M.g - lum) * 1.3f), clamp01(lum + (M.b - lum) * 1.3f)};
    const float I[6] = {0.02f, 0.07f, 0.18f, 0.38f, 0.65f, 1.0f};
    const C3 S[6] = {F, mixc(F, D, 0.7f), D, M, B, mixc(B, Wt, 0.6f)};
    lR[0] = lG[0] = lB[0] = 0;
    for (int v = 1; v < 256; v++) {
      float li = lin[v] / 65535.0f;
      C3 c = S[0];
      if (li >= I[5]) c = S[5];
      else
        for (int k = 0; k < 5; k++)
          if (li < I[k + 1]) {
            float t = li <= I[k] ? 0.0f : (logf(li) - logf(I[k])) / (logf(I[k + 1]) - logf(I[k]));
            c = mixc(S[k], S[k + 1], clamp01(t));
            break;
          }
      lR[v] = (uint8_t)to8(c.r - F.r); lG[v] = (uint8_t)to8(c.g - F.g); lB[v] = (uint8_t)to8(c.b - F.b);
    }
  }
};
