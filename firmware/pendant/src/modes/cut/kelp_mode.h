// Mode "kelp": a kelp forest, and the wearer is the current (design notes, batch 2, section 16).
// Six strands rooted in the seabed at the pendant's bottom rim float toward up (buoyancy along -in.g), so a lean tips
// them over. The water lags the pendant: when the pendant turns, the water turns the other way relative to the glass
// for a moment (a high-passed turn of down, as a slow swirl about the centre), so strands bend against a motion and
// recover. A slow ambient surge travels through the forest, and a shake stirs a short-lived turbulence. Depth: two far
// strands (thin, faint, behind the seabed's ridge), two mid, and two near ones in front, the nearest crossing the
// stone (the star). Sun rays come down from up; ~20 motes drift with the water.
//
// Technique: Verlet chains in fixed point (Q8 px), buoyancy and drag toward the water's velocity, two constraint
// passes with Jakobsen's square-root-free correction (one integer divide per segment), a little smoothing for
// stiffness. Stipes, leaf-shaped blades (three tapered segments, curving back up the stipe) and gas bladders are
// rasterised into an 8-bit buffer that keeps, per pixel, the nearest layer, the kind and the relative depth from the
// edge to the centre line (a max-merge, so draw order doesn't matter); draw() maps that through per-layer colour and
// translucency tables (a brighter edge, a faint midrib) over the water. A few dozen floats per frame for the current and the down frame.
// Memory: ~33 KB (the 25.6 KB layer buffer, tables, the chains).
#pragma once
#include <math.h>
#include <string.h>
#include <stdio.h>
#include "../mode.h"
#include "../gfx.h"

class KelpMode : public anim::Mode {
 public:
  KelpMode() {
    memset(pix, 0, sizeof pix);
    for (int i = 0; i < PK_N; i++) {
      int c5 = i >> 3, c6 = i >> 2;
      if (c5 > 31) c5 = 31;
      if (c6 > 63) c6 = 63;
      pkR[i] = swap16((uint16_t)(c5 << 11)); pkG[i] = swap16((uint16_t)(c6 << 5)); pkB[i] = swap16((uint16_t)c5);
    }
    for (int q = 0; q < 256; q++) oms[q] = (uint8_t)lroundf(255.0f * (1.0f - sqrtf(q / 256.0f)));
    for (int r = 1; r < 128; r++) invR2[r] = (uint16_t)(65536 / (r * r));
    invR2[0] = 65535;
    // per strand: ribbon half-widths by node (Q4 px), blade length (Q8 px) and half-width (Q4), 1 / segment length
    for (int k = 0; k < NS; k++) {
      const Def& d = def(k);
      invLen[k] = (int)(65536.0f / (d.len * 256.0f) * 256.0f);   // per Q8 px -> Q16 unit
      for (int i = 0; i < NN; i++) {
        float f = d.n > 1 ? (float)i / (d.n - 1) : 0.0f;
        rad[k][i] = (int16_t)((d.r0 + (d.r1 - d.r0) * f) * 16.0f);
        float sc = (1.0f - 0.35f * (float)i / d.n) * (0.85f + 0.3f * (float)((i * 7 + k * 3) % 5) / 4.0f);
        bLen[k][i] = (int16_t)(d.blade * 256.0f * sc); bWid[k][i] = (int16_t)(d.bw * 16.0f * sc);
      }
    }
    for (int i = 0; i < NN; i++) { bRate[i] = (int)((0.9f + 0.13f * i) * 10430.378f); bph[i] = 0; }
    // sun rays across "u": a few soft beams of different widths, 256 px around
    for (int i = 0; i < 256; i++) {
      float v = 0;
      const float c[5] = {18, 70, 112, 168, 214}, w[5] = {5, 9, 4, 12, 6}, a[5] = {0.8f, 1.0f, 0.6f, 0.9f, 0.7f};
      for (int k = 0; k < 5; k++) {
        float d = fabsf(i - c[k]); if (d > 128) d = 256 - d;
        v += a[k] * expf(-d * d / (2 * w[k] * w[k]));
      }
      rayT[i] = (uint8_t)lroundf(255.0f * clamp01(v));
    }
  }
  const char* name() const override { return "kelp"; }

  void setup(const anim::Setup& s) override {
    dome.setup(s.upX, s.upY, s.rtX, s.rtY);
    restX = (float)-s.upX; restY = (float)-s.upY;
    d0x = -s.upX; d0y = -s.upY; r0x = s.rtX; r0y = s.rtY;
    buildColours(gfx::colorway(s.colorway));
    buildBed();
    if (!started) {
      rng = 0x51ED27A3u;
      float m = sqrtf(s.downX * s.downX + s.downY * s.downY);
      float ux = m > 0.3f ? -s.downX / m : -restX, uy = m > 0.3f ? -s.downY / m : -restY;   // "up" now
      prevAng = atan2f(-uy, -ux);
      bdx = -ux; bdy = -uy; bX = (int)lroundf(bdx * 16384.0f); bY = (int)lroundf(bdy * 16384.0f);
      for (int k = 0; k < NS; k++) {
        const Def& d = def(k);
        // the root in the pendant's frame (across, toward down) -> screen px from the centre
        float rx = d.a * r0x + d.b * d0x, ry = d.a * r0y + d.b * d0y;
        for (int i = 0; i < d.n; i++) {
          float px = rx + ux * d.len * i, py = ry + uy * d.len * i;
          X[k][i] = OX[k][i] = (int32_t)lroundf(px * 256.0f);
          Y[k][i] = OY[k][i] = (int32_t)lroundf(py * 256.0f);
        }
      }
      for (int i = 0; i < NM; i++) {
        float a = rnd() * 6.2831853f, r = 70.0f * sqrtf(rnd());
        mote[i].x = (int32_t)(cosf(a) * r * 256.0f); mote[i].y = (int32_t)(sinf(a) * r * 256.0f);
        mote[i].b = (uint8_t)(90 + rnd() * 120);
      }
      started = true;
    }
  }

  void step(const anim::Input& in) override {
    float dt = in.dt > 0.1f ? 0.1f : (in.dt < 0.005f ? 0.005f : in.dt);
    tsec += dt;
    // down, softened when the pendant lies flat
    float m = sqrtf(in.gx * in.gx + in.gy * in.gy), wgt = smooth(0.25f, 0.6f, m);
    float dx = m > 1e-3f ? in.gx / m : restX, dy = m > 1e-3f ? in.gy / m : restY;
    dx = restX + (dx - restX) * wgt; dy = restY + (dy - restY) * wgt;
    float dm = sqrtf(dx * dx + dy * dy); if (dm < 1e-3f) { dx = restX; dy = restY; dm = 1; }
    dx /= dm; dy /= dm;
    dX = (int)lroundf(dx * 16384.0f); dY = (int)lroundf(dy * 16384.0f);
    float kb = 1.0f - expf(-dt / 0.40f);
    bdx += (dx - bdx) * kb; bdy += (dy - bdy) * kb;
    float bm = sqrtf(bdx * bdx + bdy * bdy); if (bm < 1e-3f) bm = 1;
    bX = (int)lroundf(bdx / bm * 16384.0f); bY = (int)lroundf(bdy / bm * 16384.0f);
    // the water's lag: phi = the high-passed turn of down; the water swirls relative to the glass at phi'
    float ang = atan2f(dy, dx), da = ang - prevAng;
    if (da > 3.14159265f) da -= 6.2831853f; if (da < -3.14159265f) da += 6.2831853f;
    prevAng = ang;
    // the turn per frame, low-passed twice (~0.5 Hz) so the hand's tremor doesn't stir the water
    float kf = 1.0f - expf(-dt / 0.30f);
    dAng1 += (da - dAng1) * kf; dAng += (dAng1 - dAng) * kf;
    phi += dAng - phi * dt / LAGT;
    float omega = dAng / dt - phi / LAGT;          // rad/s
    omega = omega > 0.06f ? omega - 0.06f : (omega < -0.06f ? omega + 0.06f : 0.0f);   // a soft dead zone
    omega = omega > 0.9f ? 0.9f : (omega < -0.9f ? -0.9f : omega);   // a quick turn swirls, never flings
    // shake: turbulence that fades over ~3 s
    turb = turb * expf(-dt / 0.9f);
    if (in.shake > 0.25f) { float s = (in.shake - 0.25f) * 1.4f; if (s > turb) turb = s > 1.2f ? 1.2f : s; }
    // per-frame fixed-point factors
    int omq = (int)lroundf(omega * SWIRL * dt * 65536.0f);            // swirl: px/frame per px of radius, Q16
    int ampA = (int)lroundf(SURGE * dt * 256.0f);                        // ambient, Q8 px/frame at full
    int ampT = (int)lroundf(TURB * turb * dt * 256.0f);
    uint16_t phT = (uint16_t)(int)(tsec * 6.2831853f / 9.0f * 10430.378f);
    uint16_t phT2 = (uint16_t)(int)(tsec * 6.2831853f / 5.3f * 10430.378f + 17736);
    uint16_t phU = (uint16_t)(int)(tsec * 2.3f * 10430.378f);
    int kd = (int)lroundf(65536.0f * (1.0f - expf(-dt / DRAGT)));
    { int dtq = (int)(dt * 65536.0f); for (int i = 0; i < NN; i++) bph[i] = (uint16_t)(bph[i] + ((bRate[i] * dtq) >> 16)); }
    float dt2 = dt * dt * 256.0f;
    for (int k = 0; k < NS; k++) {
      const Def& d = def(k);
      int bq = (int)lroundf(d.buoy * dt2);   // Q8 px per frame^2
      int bx = -(bq * bX) >> 14, by = -(bq * bY) >> 14;
      int32_t* x = X[k]; int32_t* y = Y[k]; int32_t* ox = OX[k]; int32_t* oy = OY[k];
      for (int i = 1; i < d.n; i++) {
        int wx, wy; water(x[i], y[i], omq, ampA, ampT, phT, phT2, phU, wx, wy);
        int vx = x[i] - ox[i], vy = y[i] - oy[i];
        vx += (int)(((int64_t)(wx - vx) * kd) >> 16);
        vy += (int)(((int64_t)(wy - vy) * kd) >> 16);
        int tipb = i * 2 >= d.n ? 2 : 1;   // the floats sit on the upper half
        ox[i] = x[i]; oy[i] = y[i];
        x[i] += vx + bx * tipb; y[i] += vy + by * tipb;
        relX[k][i] = (int16_t)(wx - vx); relY[k][i] = (int16_t)(wy - vy);
      }
      int32_t L = (int32_t)(d.len * 256.0f);
      uint32_t L2q = (uint32_t)(L * L) >> 8;
      for (int it = 0; it < 2; it++) {
        for (int i = 0; i + 1 < d.n; i++) {
          int ddx = x[i + 1] - x[i], ddy = y[i + 1] - y[i];
          uint32_t ax = (uint32_t)(ddx < 0 ? -ddx : ddx), ay = (uint32_t)(ddy < 0 ? -ddy : ddy);
          uint32_t d2 = ((ax * ax) >> 8) + ((ay * ay) >> 8);   // Q8 px^2
          // Jakobsen: diff = L^2 / (d^2 + L^2) - 0.5, Q16 (32-bit divide: L2q << 16 stays under 2^31 for L <= 11 px)
          int f = (int)((L2q << 16) / (d2 + L2q)) - 32768;
          int cx = (int)(((int64_t)ddx * f) >> 16), cy = (int)(((int64_t)ddy * f) >> 16);
          if (i == 0) { x[1] += 2 * cx; y[1] += 2 * cy; }
          else { x[i] -= cx; y[i] -= cy; x[i + 1] += cx; y[i + 1] += cy; }
        }
      }
      // a touch of stiffness: pull interior nodes toward their neighbours' midpoint
      for (int i = 1; i + 1 < d.n; i++) {
        int mx = (x[i - 1] + x[i + 1]) >> 1, my = (y[i - 1] + y[i + 1]) >> 1;
        x[i] += (mx - x[i]) >> 4; y[i] += (my - y[i]) >> 4;
      }
    }
    // motes ride the water and sink a little
    for (int i = 0; i < NM; i++) {
      Mote& mo = mote[i];
      int wx, wy; water(mo.x, mo.y, omq, ampA, ampT, phT, phT2, phU, wx, wy);
      mo.x += wx + (int)((3.0f * dt * 256.0f) * dx); mo.y += wy + (int)((3.0f * dt * 256.0f) * dy);
      int px = mo.x >> 8, py = mo.y >> 8;
      if (px * px + py * py > 74 * 74) {   // gone: come back in on the far side, upstream
        mo.x = -mo.x * 15 / 16; mo.y = -mo.y * 15 / 16;
      }
    }
    // rays drift slowly
    rayOff = (int)(16.0f * sinf(tsec * 0.11f) + 6.0f * sinf(tsec * 0.23f + 2.0f));
    rasterise();
  }

  MODE_HOT void draw(uint16_t* fb) override {
    const gfx::RoundMask& msk = gfx::mask();
    const int ux = -dY, uy = dX, vx = dX, vy = dY;
    const int ro = rayOff;
    for (int y = 0; y < gfx::W; y++) {
      uint16_t* o = fb + y * gfx::W;
      int L = msk.L[y], R = msk.R[y];
      if (L > R) { memset(o, 0, gfx::W * 2); continue; }
      for (int x = 0; x < L; x++) o[x] = 0;
      for (int x = R + 1; x < gfx::W; x++) o[x] = 0;
      const uint8_t* pp = pix + y * gfx::W;
      int rx = 2 * L - 159, ry = 2 * y - 159, q2 = rx * rx + ry * ry, hy = dome.hly[y] * 26;
      int32_t u = rx * ux + ry * uy, v = rx * vx + ry * vy;
      // the seabed in the pendant's frame (screen-fixed): across a, toward down b, in half pixels
      int a2 = rx * r0x + ry * r0y, b2 = rx * d0x + ry * d0y;
      const uint8_t* bay = gfx::BAYER[y & 3];
      for (int x = L; x <= R; x++, q2 += 4 * rx + 4, rx += 2, u += 2 * ux, v += 2 * vx, a2 += 2 * r0x, b2 += 2 * d0x) {
        int qv = q2 >> 4; if (qv > 1600) qv = 1600;
        int hl = (dome.hlx[x] * hy) >> 16, sh = dome.vig[qv];
        int vi = (v >> 15) + 80; vi = vi < 0 ? 0 : (vi > 159 ? 159 : vi);
        int ray = (rayT[((u >> 15) + ro) & 255] * rayF[vi]) >> 8;
        int r = wR[vi] + ((rbR * ray) >> 8), g = wG[vi] + ((rbG * ray) >> 8), b = wB[vi] + ((rbB * ray) >> 8);
        int p = pp[x];
        int ai = (a2 >> 1) + 80; ai = ai < 0 ? 0 : (ai > 159 ? 159 : ai);
        int bd = bed[ai] - (b2 >> 1);   // > 0 above the seabed
        if (p < NEARB && bd <= 1) {
          int c = bd <= 0 ? 256 : 128;
          int er = bd >= -1 ? sbR2 : sbR, eg = bd >= -1 ? sbG2 : sbG, eb = bd >= -1 ? sbB2 : sbB;
          r += ((er - r) * c) >> 8; g += ((eg - g) * c) >> 8; b += ((eb - b) * c) >> 8;
        } else if (p) {
          int idx = p - 1, al = kA[idx];
          r += ((kR[idx] - r) * al) >> 8; g += ((kG[idx] - g) * al) >> 8; b += ((kB[idx] - b) * al) >> 8;
        }
        r = ((r * sh) >> 8) + hl; g = ((g * sh) >> 8) + hl; b = ((b * sh) >> 8) + hl;
        int d = bay[x & 3], d1 = d >> 1;
        o[x] = pkR[r + d1] | pkG[g + (d >> 2)] | pkB[b + d1];
      }
    }
    drawMotes(fb);
  }

  int profile(char* out, int cap, uint32_t frames) override {
    (void)frames;
    return snprintf(out, cap, "kelp: swirl %+.2f rad, turbulence %.2f", phi, turb);
  }

 private:
  static const int NS = 6, NN = 14, NM = 20;
  // pixel codes: 1 + layer * 84 + kind * 28 + depth (0 at the edge .. 27 at the centre line); kinds: 0 blade,
  // 1 stipe, 2 gas bladder. The max-merge keeps the nearest layer, then stipe over blade, bladder over both.
  static const int LAYC = 84, KINDC = 28;
  static const int NEARB = 1 + 2 * LAYC;   // pixel values from here are the near layer
  static constexpr float LAGT = 1.1f;      // s: how long the water takes to catch up with a turn
  static constexpr float SWIRL = 1.6f;     // the swirl's strength
  static constexpr float SURGE = 7.0f;     // px/s of the ambient surge
  static constexpr float TURB = 22.0f;     // px/s of a shake's turbulence at full
  static constexpr float DRAGT = 0.55f;    // s: water drag time
  static const int PK_N = 420;

  struct Def {
    float a, b;        // root in the pendant's frame: across, toward down (px from the centre)
    int n; float len;  // nodes, segment length px
    int layer;         // 0 far, 1 mid, 2 near
    float r0, r1;      // ribbon half-width at the root and tip, px
    float blade, bw;   // blade length and half-width, px (0 = none)
    float buoy;        // px/s^2 per node
    int side;          // first blade's side
  };
  static const Def& def(int k) {
    static const Def D[NS] = {
    {-4.0f, 52.0f, 10, 6.0f, 0, 1.2f, 0.6f, 14.0f, 2.4f, 55.0f, 1},
    {40.0f, 47.0f, 9, 6.0f, 0, 1.1f, 0.6f, 13.0f, 2.2f, 60.0f, -1},
    {18.0f, 60.0f, 11, 7.5f, 1, 1.8f, 0.8f, 21.0f, 3.4f, 50.0f, 1},
    {-50.0f, 55.0f, 10, 7.0f, 1, 1.7f, 0.8f, 19.0f, 3.2f, 52.0f, -1},
    {-20.0f, 80.0f, 14, 9.0f, 2, 3.0f, 1.2f, 32.0f, 5.2f, 42.0f, 1},
    {55.0f, 64.0f, 11, 8.5f, 2, 2.6f, 1.1f, 27.0f, 4.6f, 46.0f, -1},
    };
    return D[k];
  }

  struct Mote { int32_t x, y; uint8_t b; };

  uint8_t pix[gfx::W * gfx::W];       // 0 water; else 1 + layer * 64 + edge distance (1/16 px, max 63)
  int32_t X[NS][NN], Y[NS][NN], OX[NS][NN], OY[NS][NN];
  int16_t relX[NS][NN], relY[NS][NN];
  int16_t rad[NS][NN], bLen[NS][NN], bWid[NS][NN];
  int invLen[NS];
  int bRate[NN];              // blade flutter, angle units per s, by node
  uint16_t bph[NN];
  Mote mote[NM];
  uint8_t oms[256];                   // 1 - sqrt(q / 256), Q8
  uint16_t invR2[128];
  uint8_t rayT[256], rayF[160];
  uint8_t wR[160], wG[160], wB[160];  // the water by v + 80 (toward down)
  int16_t bed[160];                   // the seabed's top, px toward down (pendant frame), by across + 80
  uint8_t kR[1 + 3 * LAYC], kG[1 + 3 * LAYC], kB[1 + 3 * LAYC], kA[1 + 3 * LAYC];
  uint16_t pkR[PK_N], pkG[PK_N], pkB[PK_N];
  int rbR = 0, rbG = 0, rbB = 0, sbR = 0, sbG = 0, sbB = 0, sbR2 = 0, sbG2 = 0, sbB2 = 0, mR = 0, mG = 0, mB = 0;
  gfx::Dome dome;

  float restX = 0, restY = 1, tsec = 0, prevAng = 0, dAng = 0, dAng1 = 0, phi = 0, turb = 0;
  int dX = 0, dY = 16384, bX = 0, bY = 16384, rayOff = 0;
  float bdx = 0, bdy = 1;
  int d0x = 0, d0y = 1, r0x = 1, r0y = 0;
  uint32_t rng = 1;
  bool started = false;

  static uint16_t swap16(uint16_t c) { return (uint16_t)((c >> 8) | (c << 8)); }
  static float clamp01(float v) { return v < 0 ? 0 : (v > 1 ? 1 : v); }
  static float smooth(float e0, float e1, float x) { float t = clamp01((x - e0) / (e1 - e0)); return t * t * (3 - 2 * t); }
  float rnd() { rng ^= rng << 13; rng ^= rng >> 17; rng ^= rng << 5; return (rng >> 8) * (1.0f / 16777216.0f); }

  // the water's velocity at a point (Q8 px per frame): the lag swirl, the ambient surge across down, turbulence
  inline void water(int32_t x, int32_t y, int omq, int ampA, int ampT, uint16_t phT, uint16_t phT2, uint16_t phU,
                    int& wx, int& wy) const {
    wx = (int)(((int64_t)-y * omq) >> 16); wy = (int)(((int64_t)x * omq) >> 16);
    int along = (x * dX + y * dY) >> 14, across = (x * -dY + y * dX) >> 14;   // Q8 px
    int s = (gfx::isin((uint16_t)(phT + along * 3)) + (gfx::isin((uint16_t)(phT2 + across * 2)) >> 1)) >> 1;   // Q14
    int sa = (s * ampA) >> 14;
    wx += (sa * -dY) >> 14; wy += (sa * dX) >> 14;
    if (ampT) {
      wx += (gfx::isin((uint16_t)(phU + y * 9)) * ampT) >> 14;
      wy += (gfx::icos((uint16_t)(phU * 2 - x * 7)) * ampT) >> 14;
    }
  }

  // ---- raster ----------------------------------------------------------------------------------------------
  // one tapered segment, A to B (Q8 px from the centre), half-widths ra, rb (Q4 px), into pix with a max-merge
  MODE_HOT void seg(int ax, int ay, int bx, int by, int ra, int rb, int base) {
    ra += 8; rb += 8;   // half a pixel of coverage ramp outside the edge
    int rm = (ra > rb ? ra : rb) << 4;   // Q8
    int x0 = ((ax < bx ? ax : bx) - rm) >> 8, x1 = ((ax > bx ? ax : bx) + rm) >> 8;
    int y0 = ((ay < by ? ay : by) - rm) >> 8, y1 = ((ay > by ? ay : by) + rm) >> 8;
    x0 += 80; x1 += 80; y0 += 80; y1 += 80;
    if (x0 < 0) x0 = 0; if (y0 < 0) y0 = 0; if (x1 > 159) x1 = 159; if (y1 > 159) y1 = 159;
    int abx = bx - ax, aby = by - ay;
    int64_t len2 = (int64_t)abx * abx + (int64_t)aby * aby;
    uint32_t inv = len2 > 256 ? (uint32_t)((1ull << 40) / (uint64_t)len2) : 0;   // t (Q8) = dot * inv >> 32
    int dr = rb - ra;
    for (int y = y0; y <= y1; y++) {
      int py = ((y - 80) << 8) + 128, apy = py - ay;
      uint8_t* row = pix + y * gfx::W;
      for (int x = x0; x <= x1; x++) {
        int px = ((x - 80) << 8) + 128, apx = px - ax;
        int64_t dot = (int64_t)apx * abx + (int64_t)apy * aby;
        int t = dot <= 0 ? 0 : (int)((dot * inv) >> 32);
        if (t > 256) t = 256;
        int cx = ax + ((abx * t) >> 8), cy = ay + ((aby * t) >> 8);
        int ex = px - cx, ey = py - cy;
        uint32_t d2 = (uint32_t)(ex * ex) + (uint32_t)(ey * ey);
        int r = ra + ((dr * t) >> 8);
        uint32_t r2 = (uint32_t)(r * r);
        if (d2 >= (r2 << 8)) continue;
        int q = (int)((d2 * invR2[r]) >> 16);
        if (q > 255) q = 255;
        int dq = (oms[q] * KINDC) >> 8;   // relative depth: 0 at the (expanded) edge, 27 on the centre line
        int val = base + (dq > KINDC - 1 ? KINDC - 1 : dq);
        if (val > row[x]) row[x] = (uint8_t)val;
      }
    }
  }

  void rasterise() {
    memset(pix, 0, sizeof pix);
    for (int k = 0; k < NS; k++) {
      const Def& d = def(k);
      const int lb = 1 + d.layer * LAYC;
      const int32_t* x = X[k]; const int32_t* y = Y[k];
      const int invL = invLen[k];
      for (int i = 0; i + 1 < d.n; i++) seg(x[i], y[i], x[i + 1], y[i + 1], rad[k][i], rad[k][i + 1], lb + KINDC);
      // blades: a leaf at every node from the first, alternate sides, curving back to stream up the stipe, trailing
      // the water a little and fluttering; a gas bladder at each blade's base
      if (d.blade > 0) {
        int side = d.side;
        const int bulb = d.layer == 2 ? 25 : (d.layer == 1 ? 19 : 14);   // Q4 px
        for (int i = 1; i < d.n; i++, side = -side) {
          int j = i < d.n - 1 ? i + 1 : i, jp = j - 1;
          int tx = (int)(((int64_t)(x[j] - x[jp]) * invL) >> 16), ty = (int)(((int64_t)(y[j] - y[jp]) * invL) >> 16);   // Q8 unit
          uint16_t fl = (uint16_t)(bph[i] + i * 9000 + k * 5000);
          int a0 = side * (4300 + (gfx::isin(fl) >> 7));   // ~24 deg out, +- 0.7 flutter
          int len = bLen[k][i], w = bWid[k][i];
          // the base sits on the stipe's edge
          int nx = -ty * side, ny = tx * side;
          int bx = x[i] + ((nx * rad[k][i]) >> 4), by = y[i] + ((ny * rad[k][i]) >> 4);
          int px[4], py[4];
          px[0] = bx; py[0] = by;
          const int frac[3] = {77, 90, 90};           // of 256: the leaf's three lengths
          const int bend[3] = {256, 120, 30};         // of 256: the angle eases back toward the stipe
          for (int sgi = 0; sgi < 3; sgi++) {
            int a = (a0 * bend[sgi]) >> 8;
            int c = gfx::icos((uint16_t)a), sn = gfx::isin((uint16_t)a);
            int dxv = (tx * c - ty * sn) >> 14, dyv = (tx * sn + ty * c) >> 14;
            int l = (len * frac[sgi]) >> 8;
            px[sgi + 1] = px[sgi] + ((dxv * l) >> 8) + relX[k][i] * (sgi + 1);
            py[sgi + 1] = py[sgi] + ((dyv * l) >> 8) + relY[k][i] * (sgi + 1);
          }
          seg(px[0], py[0], px[1], py[1], (w * 90) >> 8, (w * 218) >> 8, lb);
          seg(px[1], py[1], px[2], py[2], (w * 218) >> 8, w, lb);
          seg(px[2], py[2], px[3], py[3], w, (w * 30) >> 8, lb);
          seg(bx, by, bx, by, bulb, bulb, lb + 2 * KINDC);
        }
      }
    }
  }

  void drawMotes(uint16_t* fb) {
    for (int i = 0; i < NM; i++) {
      const Mote& mo = mote[i];
      int cx = mo.x + (80 << 8), cy = mo.y + (80 << 8);
      int x0 = (cx - 128) >> 8, y0 = (cy - 128) >> 8, fx = (cx - 128) & 255, fy = (cy - 128) & 255;
      int w[4] = {(256 - fx) * (256 - fy) >> 8, fx * (256 - fy) >> 8, (256 - fx) * fy >> 8, fx * fy >> 8};
      for (int k = 0; k < 4; k++) {
        int x = x0 + (k & 1), y = y0 + (k >> 1);
        if (x < 0 || y < 0 || x > 159 || y > 159) continue;
        uint16_t& px = fb[y * gfx::W + x];
        if (!px) continue;
        int a = (w[k] * mo.b) >> 8;
        int r, g, b; gfx::unpack(px, r, g, b);
        px = gfx::pack(r + ((mR * a) >> 8), g + ((mG * a) >> 8), b + ((mB * a) >> 8), x, y);
      }
    }
  }

  // ---- setup-time builds (float is fine) ----------------------------------------------------------------
  void buildBed() {
    for (int i = 0; i < 160; i++) {
      float a = i - 80.0f;
      float h = 60.0f - 7.0f * expf(-(a + 38) * (a + 38) / 260.0f) - 9.0f * expf(-(a - 30) * (a - 30) / 180.0f)
                - 4.0f * expf(-(a - 2) * (a - 2) / 90.0f)
                - 1.5f * sinf(a * 0.21f) - 1.0f * sinf(a * 0.53f + 1.0f);
      bed[i] = (int16_t)lroundf(h);
    }
  }

  struct C3 { float r, g, b; };
  static C3 mixc(C3 a, C3 b, float t) { return {a.r + (b.r - a.r) * t, a.g + (b.g - a.g) * t, a.b + (b.b - a.b) * t}; }
  static int to8(float v) { int i = (int)(v * 255.0f + 0.5f); return i < 0 ? 0 : (i > 255 ? 255 : i); }

  void buildColours(const gfx::Colorway& cw) {
    const C3 F = {cw.field[0], cw.field[1], cw.field[2]}, D = {cw.deep[0], cw.deep[1], cw.deep[2]};
    const C3 B = {cw.bright[0], cw.bright[1], cw.bright[2]};
    // water: lit from up (deep with a little bright) down to the dark field
    for (int i = 0; i < 160; i++) {
      float v = (i - 80.0f) / 80.0f, t = smooth(-1.0f, 1.0f, v);
      // lit from up, sinking to near black at the seabed so the kelp glows against it
      C3 top = mixc(D, B, 0.12f), mid = mixc(F, D, 0.45f), bot = mixc(F, {0, 0, 0}, 0.70f);
      C3 c = t < 0.45f ? mixc(top, mid, t / 0.45f) : mixc(mid, bot, smooth(0.45f, 0.95f, t));
      wR[i] = (uint8_t)to8(c.r); wG[i] = (uint8_t)to8(c.g); wB[i] = (uint8_t)to8(c.b);
      rayF[i] = (uint8_t)to8(1.0f - smooth(-0.95f, 0.45f, v));
    }
    C3 ray = mixc(D, B, 0.65f);
    rbR = to8(ray.r * 0.34f); rbG = to8(ray.g * 0.34f); rbB = to8(ray.b * 0.34f);
    // the seabed: a dark silhouette, its top edge catching a little light
    C3 sb = mixc({0, 0, 0}, F, 0.22f), sb2 = mixc(sb, D, 0.45f);
    sbR = to8(sb.r); sbG = to8(sb.g); sbB = to8(sb.b); sbR2 = to8(sb2.r); sbG2 = to8(sb2.g); sbB2 = to8(sb2.b);
    // kelp, per layer and kind, by relative depth q (0 edge .. 1 centre line). Blades: translucent sunlit leaves, a
    // brighter edge, a faint midrib. Stipes: a denser filled ribbon. Bladders: small bright bulbs. Far layers are soft
    // dim silhouettes near the water's colour; the near layer is the largest and brightest.
    const float lit[3] = {0.22f, 0.58f, 1.0f}, aS[3] = {0.40f, 0.62f, 0.82f};
    C3 waterMid = mixc(F, D, 0.45f);
    kR[0] = kG[0] = kB[0] = kA[0] = 0;
    for (int l = 0; l < 3; l++) {
      float L = lit[l];
      C3 fill = mixc(mixc(waterMid, D, 0.6f), mixc(D, B, 0.40f), L);
      C3 rimC = mixc(fill, mixc(D, B, 0.90f), 0.35f + 0.65f * L);
      C3 midC = mixc(fill, mixc(D, B, 0.70f), 0.25f + 0.55f * L);
      C3 stipe = mixc(mixc(waterMid, F, 0.4f), mixc(D, B, 0.22f), L);
      C3 stRim = mixc(stipe, mixc(D, B, 0.75f), 0.2f + 0.6f * L);
      C3 bulbC = mixc(mixc(D, B, 0.45f), mixc(B, {1, 1, 1}, 0.25f), L), bulbRim = mixc(fill, mixc(D, B, 0.8f), L);
      for (int kind = 0; kind < 3; kind++)
        for (int q = 0; q < KINDC; q++) {
          float qq = q / (float)(KINDC - 1);
          float cov = clamp01(qq / 0.14f);
          float rimw = 1.0f - smooth(0.10f, 0.34f, qq), midw = smooth(0.80f, 0.97f, qq);
          C3 c; float a;
          if (kind == 0) {
            c = mixc(mixc(fill, rimC, rimw), midC, midw * 0.6f);
            a = aS[l] * (0.72f + 0.28f * rimw + 0.12f * midw);
          } else if (kind == 1) {
            c = mixc(stipe, stRim, rimw * 0.8f + midw * 0.25f);
            a = fminf(1.0f, aS[l] + 0.18f);
          } else {
            float core = smooth(0.35f, 0.9f, qq);
            c = mixc(bulbRim, bulbC, core);
            a = 0.55f + 0.40f * L;
          }
          int idx = l * LAYC + kind * KINDC + q;
          kR[idx] = (uint8_t)to8(c.r); kG[idx] = (uint8_t)to8(c.g); kB[idx] = (uint8_t)to8(c.b);
          kA[idx] = (uint8_t)lroundf(255.0f * clamp01(cov * a));
        }
    }
    C3 mo = mixc(D, B, 0.7f);
    mR = to8(mo.r * 0.45f); mG = to8(mo.g * 0.45f); mB = to8(mo.b * 0.45f);
  }
};
