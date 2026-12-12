// Mode "galaxy": a spiral galaxy in the stone, seen from a viewpoint the wearer's lean controls (design notes,
// batch 2, section 22). Hanging straight it is seen at ~40 degrees; a lean one way tips it toward edge-on, the other
// way toward face-on, at once and softly, and the disc turns a little to stay nearer level. The core and two arms turn slowly (the pattern once in ~2.5 minutes, the
// stars streaming through it faster inside, slower outside); stars brighten as they pass through an arm. The core is
// a spheroid glow that flattens less than the disc; the far half of the disc is dimmer and a dust lane crosses in
// front of the core as it tips. A shake spins it a little faster for a few seconds.
//
// Technique: the density-wave picture: every star rides an ellipse whose orientation turns with its size, so the
// ellipses crowd into two arms. 1500 stars in fixed-point 3-D (Q4 px, Q14 rotations): per frame each advances its
// orbit angle, goes through one 3x3 projection (pattern turn, inclination, the pendant's orientation) and is splatted
// bilinearly into an 8-bit buffer, brighter near its apocentre (the arm). Under them, the diffuse light of the disc
// (the same orbits, 40,000 virtual stars, blurred, baked once in the disc's plane) is sampled per pixel through the
// inverse projection (two adds per pixel), plus the core's elliptical glow (a table by r^2) and the dust lane (a
// table by height). One light value per pixel maps to the colourway's ramp under the dome. No float per star or
// per pixel; a few dozen floats per frame for the angles.
// Memory: ~72 KB (25.6 KB star buffer, 12.5 KB disc texture, 1500 stars x 20 B, tables), one block.
#pragma once
#include <math.h>
#include <string.h>
#include "../mode.h"
#include "../gfx.h"

class GalaxyMode : public anim::Mode {
 public:
  GalaxyMode() {
    for (int i = 0; i < PK_N; i++) {
      int c5 = i >> 3, c6 = i >> 2;
      if (c5 > 31) c5 = 31; if (c6 > 63) c6 = 63;
      pkR[i] = sw((uint16_t)(c5 << 11)); pkG[i] = sw((uint16_t)(c6 << 5)); pkB[i] = sw((uint16_t)c5);
    }
    for (int k = 0; k < NBULGE; k++) {   // the core's glow by r^2 / 4 (px)
      float r2 = k * 4.0f, r = sqrtf(r2);
      float v = 120.0f * expf(-r2 / (2.0f * 4.2f * 4.2f)) + 38.0f * expf(-r / 9.0f);
      bulgeT[k] = (uint8_t)(v > 255 ? 255 : v);
    }
    for (int i = 0; i < 256; i++) gaussT[i] = (uint8_t)(255.0f * expf(-i / 32.0f));   // exp(-e^2), e^2 = i / 32
    rng = 0x6C8E9CF5u;
    buildStars();
    buildTexture();
  }
  const char* name() const override { return "galaxy"; }

  void setup(const anim::Setup& s) override {
    dome.setup(s.upX, s.upY, s.rtX, s.rtY);
    upX = s.upX; upY = s.upY; rtX = s.rtX; rtY = s.rtY;
    buildRamp(gfx::palette(s.colorway));
    if (!started) {
      leanS = leanTgt = leanOf(s.downX, s.downY);
      started = true;
    }
  }

  void step(const anim::Input& in) override {
    float dt = in.dt > 0.1f ? 0.1f : (in.dt < 0 ? 0 : in.dt);
    if (in.gx * in.gx + in.gy * in.gy > 0.06f) leanTgt = leanOf(in.gx, in.gy);
    leanS += (leanTgt - leanS) * (1.0f - expf(-dt / 0.10f));   // gx is already smoothed
    // the view: ~40 degrees hanging straight, tipping 2x the (boosted) lean; the disc also half follows the level
    incl = 0.70f + 2.0f * leanS;
    incl = incl > 1.35f ? 1.35f : (incl < -1.0f ? -1.0f : incl);
    float beta = -0.6f * (leanS > 0.8f ? 0.8f : (leanS < -0.8f ? -0.8f : leanS));
    float cb = cosf(beta), sb = sinf(beta);
    // a shake spins the pattern up a little; it calms over ~2 s
    if (in.shake > 0.25f) spinV += (in.shake - 0.25f) * 1.6f * dt;
    if (spinV > 0.5f) spinV = 0.5f;
    spinV *= expf(-dt / 0.9f);
    pat += (OMEGA_P + spinV) * dt;
    if (pat > 6.2832f) pat -= 6.2832f;
    // projection: disc (x, y, z) -> pattern turn -> inclination about the pendant's horizontal -> pendant frame
    // (u right, d down) -> screen.  u = x', d = y' cos i + z sin i, depth = -y' sin i - z cos i
    float cp = cosf(pat), sp = sinf(pat), ci = cosf(incl), si = sinf(incl);
    float m[3][3] = {{cp, -sp, 0}, {sp * ci, cp * ci, si}, {-sp * si, -cp * si, -ci}};
    // turned by beta in the pendant's plane, then screen = centre + u' * right + d' * (-up)
    for (int k = 0; k < 3; k++) {
      float u2 = cb * m[0][k] - sb * m[1][k], d2 = sb * m[0][k] + cb * m[1][k];
      mx[k] = (int)(16384.0f * ZOOM * (u2 * rtX - d2 * upX));
      my[k] = (int)(16384.0f * ZOOM * (u2 * rtY - d2 * upY));
      md[k] = (int)(16384.0f * m[2][k]);
    }
    // inverse, per pixel: (u, d) -> disc texel (x' = u, y' = d / cos i, unturned), and the core's ellipse
    float cic = fabsf(ci) < 0.22f ? (ci < 0 ? -0.22f : 0.22f) : ci;
    float tsc = TX / 160.0f * 4096.0f / ZOOM;   // texels per px, Q12
    // u, d (unturned by beta) from the pixel's offset; then x = u cp + (d/cic) sp, y = -u sp + (d/cic) cp
    float uX = cb * rtX - sb * upX, uY = cb * rtY - sb * upY, dX = -sb * rtX - cb * upX, dY = -sb * rtY - cb * upY;
    float ax = uX * cp + dX * sp / cic, ay = uY * cp + dY * sp / cic;
    float bx = -uX * sp + dX * cp / cic, by = -uY * sp + dY * cp / cic;
    txX = (int)(ax * tsc); txY = (int)(ay * tsc); tyX = (int)(bx * tsc); tyY = (int)(by * tsc);
    float qb = 0.62f + 0.38f * fabsf(ci);   // the core flattens less than the disc
    e1X = (int)(uX * 64.0f / ZOOM); e1Y = (int)(uY * 64.0f / ZOOM);
    e2X = (int)(dX * 64.0f / (qb * ZOOM)); e2Y = (int)(dY * 64.0f / (qb * ZOOM));
    pdX = (int)(dX * 256.0f); pdY = (int)(dY * 256.0f);
    // the dust lane: in front of the core on the near side, deeper as it tips
    int depthQ = (int)(256.0f * 0.62f * fabsf(si)), offQ = (int)(2.2f * si * 256.0f), invW = (int)(256.0f / (1.6f + 1.4f * fabsf(ci)));
    for (int k = 0; k < NLANE; k++) {   // integer: a table of exp(-e^2)
      int e = (((k - 80) * 256 + 128 - offQ) * invW) >> 8, e2 = (e * e) >> 11;
      lane[k] = (uint8_t)(e2 < 256 ? (depthQ * gaussT[e2]) >> 8 : 0);
    }
    // the stars: advance, project, splat
    memset(sbuf, 0, sizeof sbuf);
    int dtQ = (int)(dt * 65536.0f);
    for (int i = 0; i < NBG; i++) splat(bgx[i], bgy[i], bgb[i]);
    for (int i = 0; i < NSTAR; i++) moveStar(star[i], dtQ);
  }

  MODE_HOT void draw(uint16_t* fb) override {
    const gfx::RoundMask& m = gfx::mask();
    for (int y = 0; y < gfx::W; y++) {
      uint16_t* o = fb + y * gfx::W;
      int L = m.L[y], R = m.R[y];
      if (L > R) { memset(o, 0, gfx::W * 2); continue; }
      for (int x = 0; x < L; x++) o[x] = 0;
      for (int x = R + 1; x < gfx::W; x++) o[x] = 0;
      int dx = 2 * L + 1 - 160, dy = 2 * y + 1 - 160;   // half px from the centre
      int32_t tx = ((dx * txX + dy * txY) >> 1) + (TX / 2) * 4096, ty = ((dx * tyX + dy * tyY) >> 1) + (TX / 2) * 4096;
      int32_t e1 = (dx * e1X + dy * e1Y) >> 1, e2 = (dx * e2X + dy * e2Y) >> 1;   // Q6 px
      int32_t pd = ((dx * pdX + dy * pdY) >> 1) + 80 * 256;
      const uint8_t* sb = sbuf + y * gfx::W;
      int rx = 2 * L - 159, q2 = rx * rx + (2 * y - 159) * (2 * y - 159), hy = dome.hly[y] * 26;
      const uint8_t* bay = gfx::BAYER[y & 3];
      for (int x = L; x <= R; x++, tx += txX, ty += tyX, e1 += e1X, e2 += e2X, pd += pdX, q2 += 4 * rx + 4, rx += 2) {
        int glow = 0;
        uint32_t ix = (uint32_t)tx >> 12, iy = (uint32_t)ty >> 12;   // bilinear: the texels are 1.4 px and stretch
        if (ix < (uint32_t)(TX - 1) && iy < (uint32_t)(TX - 1)) {
          const uint8_t* t = tex + iy * TX + ix;
          int fx = (tx >> 4) & 255, fy = (ty >> 4) & 255;
          int t0 = (t[0] << 8) + (t[1] - t[0]) * fx, t1 = (t[TX] << 8) + (t[TX + 1] - t[TX]) * fx;
          glow = ((t0 << 8) + (t1 - t0) * fy) >> 16;
        }
        int r2 = (e1 * e1 + e2 * e2) >> 14;   // px^2 / 4
        if (r2 < NBULGE) glow += bulgeT[r2];
        int li = pd >> 8;
        if ((unsigned)li < (unsigned)NLANE) glow = (glow * (256 - lane[li])) >> 8;
        int I = BASE_I + glow + sb[x];
        if (I > 255) I = 255;
        int qv = q2 >> 4, sh = dome.vig[qv > 1600 ? 1600 : qv], hl = (dome.hlx[x] * hy) >> 16;
        int d = bay[x & 3], d1 = d >> 1;
        o[x] = pkR[((rampR[I] * sh) >> 8) + hl + d1] | pkG[((rampG[I] * sh) >> 8) + hl + (d >> 2)] |
               pkB[((rampB[I] * sh) >> 8) + hl + d1];
      }
    }
  }

 private:
  static const int PK_N = 320;
  static const int NSTAR = 1500, NBULGE_STARS = 200;
  static const int NBG = 48;
  static const int TX = 112;           // disc texture, texels across the disc's 160 px
  static const int NBULGE = 1024;
  static const int NLANE = 160;
  static const int BASE_I = 14;
  static const int RMAX = 74;          // the disc's radius, px
  static constexpr float OMEGA_P = 6.2832f / 150.0f;   // the pattern turns once in 150 s
  static constexpr float ZOOM = 1.2f;                  // the galaxy a little bigger than the stone: arms run off the rim

  struct Star {
    uint32_t M;          // orbit angle, Q8 of a uint16 turn
    uint32_t rate;       // per second, same units
    int16_t ca, sa;      // the orbit's orientation, Q14
    int16_t a4, b4;      // semi-axes, Q4 px
    int16_t z4;          // height off the disc, Q4 px
    uint8_t br;          // brightness
    uint8_t pad;
  };

  alignas(4) uint8_t sbuf[gfx::W * gfx::W];
  alignas(4) uint8_t tex[TX * TX];
  Star star[NSTAR];
  int32_t bgx[NBG], bgy[NBG];
  uint8_t bgb[NBG];
  uint16_t pkR[PK_N], pkG[PK_N], pkB[PK_N];
  uint8_t rampR[256], rampG[256], rampB[256];
  uint8_t bulgeT[NBULGE], lane[NLANE], gaussT[256];
  gfx::Dome dome;
  int upX = 0, upY = -1, rtX = 1, rtY = 0;
  int mx[3] = {16384, 0, 0}, my[3] = {0, 16384, 0}, md[3] = {0, 0, -16384};
  int txX = 0, txY = 0, tyX = 0, tyY = 0, e1X = 64, e1Y = 0, e2X = 0, e2Y = 64, pdX = 0, pdY = 256;
  float incl = 0.7f, leanS = 0, leanTgt = 0, pat = 0, spinV = 0;
  uint32_t rng = 1;
  bool started = false;

  static inline uint16_t sw(uint16_t v) { return (uint16_t)((v >> 8) | (v << 8)); }
  float rnd() { rng ^= rng << 13; rng ^= rng >> 17; rng ^= rng << 5; return (rng >> 8) * (1.0f / 16777216.0f); }

  // the lean (rad) in the pendant's frame for a gravity direction: 0 hanging straight, + toward its right
  float leanOf(float gxs, float gys) const {
    float gu = gxs * rtX + gys * rtY, gd = -(gxs * upX + gys * upY);
    return atan2f(gu, gd);
  }

  // an orbit of semi-major axis a (px): its eccentricity (b/a) and orientation
  static float axisRatio(float a) {
    const float RC = 12.0f;
    if (a < RC) return 1.0f - 0.40f * (a / RC);
    return 0.60f + 0.14f * ((a - RC) / (RMAX - RC));
  }
  static float twist(float a) { return a / RMAX * 6.2832f * 0.78f; }

  float drawA(bool bulge) {
    if (bulge) { float u = rnd(); return 1.0f + 13.0f * u * sqrtf(u); }
    float a;
    a = 6.0f - 22.0f * logf(1.0f - 0.95f * rnd());
    return a;
  }

  void buildStars() {
    for (int i = 0; i < NSTAR; i++) {
      Star& s = star[i];
      bool bulge = i < NBULGE_STARS;
      float a = drawA(bulge), q = bulge ? 0.75f + 0.25f * rnd() : axisRatio(a), th = bulge ? rnd() * 6.2832f : twist(a);
      s.a4 = (int16_t)(a * 16.0f); s.b4 = (int16_t)(a * q * 16.0f);
      s.ca = (int16_t)(16384.0f * cosf(th)); s.sa = (int16_t)(16384.0f * sinf(th));
      float zs = bulge ? (rnd() - 0.5f) * 1.3f * a : (rnd() + rnd() - 1.0f) * 1.6f;
      s.z4 = (int16_t)(zs * 16.0f);
      s.M = (uint32_t)(rnd() * 65536.0f) << 8;
      float period = 40.0f * (a + 15.0f) / 20.0f;   // the core quicker, the rim slower (flat rotation)
      s.rate = (uint32_t)(65536.0f * 256.0f / period);
      float u = rnd();
      float br = bulge ? 18.0f + 40.0f * u * u : 12.0f + 34.0f * u * u * u + (u > 0.95f ? 60.0f : 0.0f);
      s.br = (uint8_t)br;
    }
    for (int i = 0; i < NBG; i++) {
      float a = rnd() * 6.2832f, r = 79.0f * sqrtf(rnd());
      bgx[i] = (int32_t)((80.0f + r * cosf(a)) * 256.0f); bgy[i] = (int32_t)((80.0f + r * sinf(a)) * 256.0f);
      bgb[i] = (uint8_t)(14 + (int)(26.0f * rnd()));
    }
  }

  // the disc's diffuse light in its own plane: 40,000 virtual stars on the same orbits, counted in the star buffer
  // (as 16-bit counts: it is free until the first step), blurred, mapped to 0..~86. Integer, with per-size tables
  // kept in the texture until it is written.
  void buildTexture() {
    uint16_t* acc = (uint16_t*)(void*)sbuf;   // TX*TX*2 = 25,088 bytes <= 25,600
    memset(acc, 0, TX * TX * 2);
    const int NQ = RMAX * 4 + 1;               // by semi-major axis, 1/4 px
    int16_t* tq = (int16_t*)(void*)tex;
    int16_t *tc = tq + NQ, *ts = tc + NQ, *quant = ts + NQ;
    for (int k = 0; k < NQ; k++) {
      float a = k * 0.25f, th = twist(a);
      tq[k] = (int16_t)(16384.0f * axisRatio(a)); tc[k] = (int16_t)(16384.0f * cosf(th)); ts[k] = (int16_t)(16384.0f * sinf(th));
    }
    for (int k = 0; k < 256; k++) quant[k] = (int16_t)(16.0f * (6.0f - 22.0f * logf(1.0f - 0.95f * (k + 0.5f) / 256.0f)));
    uint32_t r = 0x1234567u;
    for (int n = 0; n < 40000; n++) {
      r ^= r << 13; r ^= r >> 17; r ^= r << 5;
      int a4 = quant[r & 255] + (int)((r >> 8) & 15) - 8;
      if (a4 < 16) a4 = 16;
      int k = a4 >> 2; if (k > NQ - 1) k = NQ - 1;
      uint16_t ang = (uint16_t)(r >> 16);
      int32_t cm = gfx::icos(ang), sm = gfx::isin(ang);
      int32_t ex = (a4 * cm) >> 14, ey = (((a4 * tq[k]) >> 14) * sm) >> 14;
      int32_t x = (ex * tc[k] - ey * ts[k]) >> 14, y = (ex * ts[k] + ey * tc[k]) >> 14;   // Q4 px
      int ix = ((x * 717) >> 14) + TX / 2, iy = ((y * 717) >> 14) + TX / 2;            // 0.7 texel per px
      if ((unsigned)ix < (unsigned)TX && (unsigned)iy < (unsigned)TX && acc[iy * TX + ix] < 60000) acc[iy * TX + ix]++;
    }
    // two separable 3-tap box blurs
    uint16_t tmp[TX];
    for (int pass = 0; pass < 2; pass++) {
      for (int y = 0; y < TX; y++) {
        uint16_t* row = acc + y * TX;
        memcpy(tmp, row, sizeof tmp);
        for (int x = 0; x < TX; x++) {
          int s = tmp[x] * 2 + (x > 0 ? tmp[x - 1] : tmp[x]) + (x < TX - 1 ? tmp[x + 1] : tmp[x]);
          row[x] = (uint16_t)(s >> 2);
        }
      }
      for (int x = 0; x < TX; x++) {
        for (int y = 0; y < TX; y++) tmp[y] = acc[y * TX + x];
        for (int y = 0; y < TX; y++) {
          int s = tmp[y] * 2 + (y > 0 ? tmp[y - 1] : tmp[y]) + (y < TX - 1 ? tmp[y + 1] : tmp[y]);
          acc[y * TX + x] = (uint16_t)(s >> 2);
        }
      }
    }
    int mxv = 1;
    for (int i = 0; i < TX * TX; i++) if (acc[i] > mxv) mxv = acc[i];
    for (int i = 0; i < TX * TX; i++) tex[i] = (uint8_t)(128.0f * powf(acc[i] / (float)mxv, 0.6f));
  }

  void buildRamp(const gfx::Palette& p) {
    const int K = 6;
    const int at[K] = {0, BASE_I, 60, 140, 200, 255};
    float c[K][3];
    for (int ch = 0; ch < 3; ch++) {
      float f = p.field[ch], dp = p.deep[ch], b = p.bright[ch];
      c[0][ch] = f * 0.5f; c[1][ch] = f * 0.9f; c[2][ch] = dp; c[3][ch] = dp + (b - dp) * 0.72f; c[4][ch] = b;
      c[5][ch] = b + (255.0f - b) * 0.7f;
    }
    for (int i = 0; i < 256; i++) {
      int k = 0;
      while (k < K - 2 && i > at[k + 1]) k++;
      float t = (i - at[k]) / (float)(at[k + 1] - at[k]);
      rampR[i] = (uint8_t)(c[k][0] + (c[k + 1][0] - c[k][0]) * t + 0.5f);
      rampG[i] = (uint8_t)(c[k][1] + (c[k + 1][1] - c[k][1]) * t + 0.5f);
      rampB[i] = (uint8_t)(c[k][2] + (c[k + 1][2] - c[k][2]) * t + 0.5f);
    }
  }

  // a light point at Q8 screen px, bilinear, saturating
  inline void splat(int32_t sx, int32_t sy, int b) {
    int x = sx >> 8, y = sy >> 8;
    if ((unsigned)x >= 159u || (unsigned)y >= 159u) return;
    int fx = sx & 255, fy = sy & 255;
    uint8_t* p = sbuf + y * gfx::W + x;
    int w11 = (fx * fy) >> 8, w10 = fx - w11, w01 = fy - w11, w00 = 256 - fx - fy + w11;
    int v;
    v = p[0] + ((b * w00) >> 8); p[0] = (uint8_t)(v > 255 ? 255 : v);
    v = p[1] + ((b * w10) >> 8); p[1] = (uint8_t)(v > 255 ? 255 : v);
    v = p[gfx::W] + ((b * w01) >> 8); p[gfx::W] = (uint8_t)(v > 255 ? 255 : v);
    v = p[gfx::W + 1] + ((b * w11) >> 8); p[gfx::W + 1] = (uint8_t)(v > 255 ? 255 : v);
  }

  MODE_HOT void moveStar(Star& s, int dtQ) {
    s.M += (uint32_t)(((uint64_t)s.rate * (uint32_t)dtQ) >> 16);
    uint16_t ang = (uint16_t)(s.M >> 8);
    int cm = gfx::icos(ang), sm = gfx::isin(ang);
    int32_t ex = (s.a4 * cm) >> 14, ey = (s.b4 * sm) >> 14;
    int32_t x = (ex * s.ca - ey * s.sa) >> 14, y = (ex * s.sa + ey * s.ca) >> 14, z = s.z4;   // Q4 px
    int32_t sx = ((x * mx[0] + y * mx[1] + z * mx[2]) >> 10) + 80 * 256;   // Q8 px
    int32_t sy = ((x * my[0] + y * my[1] + z * my[2]) >> 10) + 80 * 256;
    int32_t dep = (x * md[0] + y * md[1] + z * md[2]) >> 14;                 // Q4 px, + is far
    // brighter near the apocentre, where the orbits crowd into the arms
    int c2 = (cm * cm) >> 14, c4 = (c2 * c2) >> 14, c8 = (c4 * c4) >> 14;
    int b = (s.br * (256 + ((c8 * 640) >> 14))) >> 8;
    if (dep > 0) { int k = dep >> 2; b = (b * (256 - (k > 120 ? 120 : k))) >> 8; }   // the far side, dimmer
    splat(sx, sy, b);
  }
};
