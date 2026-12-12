// Mode "aurora": northern lights hang from the top of the stone and sway like silk when you lean
// (design notes, batch 2, section 18). Three curtains, each a curve folded by slow travelling waves; where a
// curtain folds back on itself the eye looks through more of it, so the folds glow (the star: a fold travelling
// along a curtain). Each curtain's brightness = its fold density along the curve x a vertical profile (a bright lower
// hem, a deep curtain fading upward) x a ray texture that drifts slowly; additive over the night sky. The curtains
// hang from a point above the top rim through a lagging spring, and their hems trail the top a little more (a shear),
// so a lean swings them like fabric and they settle. A shake sends a brightening ripple along the curtains. Snowy hills
// at the down rim stay level (in.gx/gy) and catch the aurora's light; faint stars stay put.
//
// Technique: per frame, each curtain's curve is sampled (fixed point, table sines) and splatted into columns
// (density and hem height per column, so folds come out bright by themselves); draw() is one pass per pixel: the
// hang frame by incremental adds, three column lookups and two profile tables per curtain, the hills' level frame,
// colour ramps, the dome. Memory: ~14 KB (columns, profiles, ramps).
#pragma once
#include <math.h>
#include <string.h>
#include <stdio.h>
#include "../mode.h"
#include "../gfx.h"

class AuroraMode : public anim::Mode {
 public:
  AuroraMode() {
    for (int i = 0; i < PK_N; i++) {
      int c5 = i >> 3, c6 = i >> 2;
      if (c5 > 31) c5 = 31;
      if (c6 > 63) c6 = 63;
      pkR[i] = swap16((uint16_t)(c5 << 11)); pkG[i] = swap16((uint16_t)(c6 << 5)); pkB[i] = swap16((uint16_t)c5);
    }
    // vertical profiles by dv = v - hem (px, + below the hem), index dv + POFF
    for (int i = 0; i < 256; i++) {
      float dv = (float)(i - POFF);
      float b, d;
      if (dv >= 0) { b = expf(-dv / 1.8f) + 0.10f * expf(-dv / 7.0f); d = 0.55f * expf(-dv / 1.6f); }
      else {
        b = expf(dv / 6.5f);
        d = smoothf(0.0f, 5.0f, -dv) * expf(dv / 42.0f) + (1.0f - smoothf(0.0f, 5.0f, -dv)) * 0.55f;
        d *= 1.0f - smoothf(100.0f, 140.0f, -dv);
      }
      profB[i] = (uint8_t)lroundf(255.0f * clamp01(b));
      profD[i] = (uint8_t)lroundf(255.0f * clamp01(d));
    }
    // fold density -> intensity: soft saturation (a straight curtain sits near 0.42)
    for (int i = 0; i < 256; i++) satT[i] = (uint8_t)lroundf(255.0f * (1.0f - expf(-i / 72.0f)));
    for (int i = 0; i < 64; i++) { float x = (i - 32) / 7.0f; rippT[i] = (uint8_t)lroundf(255.0f * expf(-x * x)); }
    // faint stars, fixed to the glass
    uint32_t h = 0xA511E9B3u;
    for (int i = 0; i < NSTAR; i++) {
      for (;;) {
        h ^= h << 13; h ^= h >> 17; h ^= h << 5;
        int x = (h >> 4) % 150 + 5, y = (h >> 16) % 150 + 5;
        int dx = 2 * x - 159, dy = 2 * y - 159;
        if (dx * dx + dy * dy < 140 * 140) { stX[i] = (uint8_t)x; stY[i] = (uint8_t)y; break; }
      }
      h ^= h << 13; h ^= h >> 17; h ^= h << 5;
      stB[i] = (uint8_t)(18 + (h >> 8) % 40);
    }
  }
  const char* name() const override { return "aurora"; }

  void setup(const anim::Setup& s) override {
    dome.setup(s.upX, s.upY, s.rtX, s.rtY);
    d0x = -s.upX; d0y = -s.upY; r0x = s.rtX; r0y = s.rtY;
    restX = (float)-s.upX; restY = (float)-s.upY;
    buildColours(gfx::colorway(s.colorway));
    buildHills();
    if (!started) {
      float t = target(s.downX, s.downY);
      thTop = thHem = t; vTop = vHem = 0;
      started = true;
      float m = sqrtf(s.downX * s.downX + s.downY * s.downY);
      gdx = m > 0.3f ? s.downX / m : restX; gdy = m > 0.3f ? s.downY / m : restY;
      buildCurtains(0.0f);
    }
  }

  void step(const anim::Input& in) override {
    float dt = in.dt > 0.1f ? 0.1f : (in.dt < 0.005f ? 0.005f : in.dt);
    tsec += dt;
    // the hang: the top on a lagging spring toward down, the hem on a slower, looser one (fabric, not a picture)
    float t = target(in.gx, in.gy);
    float wt = 6.2831853f / 2.0f, wh = 6.2831853f / 2.7f;
    float at = -wt * wt * (thTop - t) - 2.0f * 0.60f * wt * vTop;
    float ah = -wh * wh * (thHem - thTop) - 2.0f * 0.50f * wh * vHem;
    vTop += at * dt; thTop += vTop * dt;
    vHem += ah * dt; thHem += vHem * dt;
    // the hills stay level with the world
    float m = sqrtf(in.gx * in.gx + in.gy * in.gy), w = smoothf(0.25f, 0.6f, m);
    float dx = m > 1e-3f ? in.gx / m : restX, dy = m > 1e-3f ? in.gy / m : restY;
    dx = restX + (dx - restX) * w; dy = restY + (dy - restY) * w;
    float dm = sqrtf(dx * dx + dy * dy); if (dm < 1e-3f) { dx = restX; dy = restY; dm = 1; }
    gdx = dx / dm; gdy = dy / dm;
    // a shake: a ripple of light runs along the curtains
    rippleCool -= dt;
    if (in.shake > 0.30f && rippleCool <= 0) {
      ripplePos = -0.1f; rippleAmp = clamp01(in.shake * 1.1f); rippleCool = 1.2f;
    }
    ripplePos += dt / 1.5f;
    rippleAmp *= expf(-dt / 1.1f);
    buildCurtains(dt);
  }

  MODE_HOT void draw(uint16_t* fb) override {
    const gfx::RoundMask& msk = gfx::mask();
    // hang frame (Q15 px): origin at the pivot, u across, v down along the hang
    const int ux = cU, uy = sU, vx = vXs, vy = vYs;   // Q14 per half pixel
    const int32_t shq = shear;                         // Q15 px of u per px of v
    // level frame for the hills, Q15 px from the centre
    const int hux = -gY, huy = gX, hvx = gX, hvy = gY;
    for (int y = 0; y < gfx::W; y++) {
      uint16_t* o = fb + y * gfx::W;
      int L = msk.L[y], R = msk.R[y];
      if (L > R) { memset(o, 0, gfx::W * 2); continue; }
      for (int x = 0; x < L; x++) o[x] = 0;
      for (int x = R + 1; x < gfx::W; x++) o[x] = 0;
      int rx = 2 * L - 159, ry = 2 * y - 159, q2 = rx * rx + ry * ry, hyv = dome.hly[y] * 26;
      int32_t u = (rx - pvx2) * ux + (ry - pvy2) * uy, v = (rx - pvx2) * vx + (ry - pvy2) * vy;
      int32_t hu = rx * hux + ry * huy, hv = rx * hvx + ry * hvy;
      const uint8_t* bay = gfx::BAYER[y & 3];
      for (int x = L; x <= R; x++, q2 += 4 * rx + 4, rx += 2, u += 2 * ux, v += 2 * vx, hu += 2 * hux, hv += 2 * hvx) {
        int qv = q2 >> 4; if (qv > 1600) qv = 1600;
        int hl = (dome.hlx[x] * hyv) >> 16, sh = dome.vig[qv];
        int vp = v >> 15;
        int ui = ((u + vp * shq) >> 15) + UOFF;
        ui = ui < 0 ? 0 : (ui > NCOL - 1 ? NCOL - 1 : ui);
        int ab = 0, ad = 0;
        for (int c = 0; c < NC; c++) {
          int I = colI[c][ui];
          if (!I) continue;
          int di = vp - colH[c][ui] + POFF;
          di = di < 0 ? 0 : (di > 255 ? 255 : di);
          ab += I * profB[di]; ad += I * profD[di];
        }
        ab >>= 7; ad >>= 7;   // 0..~1500
        if (ab > NR - 1) ab = NR - 1;
        if (ad > NR - 1) ad = NR - 1;
        int r = bgR[qv] + aBr[ab] + aDr[ad], g = bgG[qv] + aBg[ab] + aDg[ad], b = bgB[qv] + aBb[ab] + aDb[ad];
        // hills: near range in front of a far range, both level; their snowy tops catch the aurora
        int hi = (hu >> 15) + 80; hi = hi < 0 ? 0 : (hi > 159 ? 159 : hi);
        int hq = hv >> 7;   // Q8 px toward down
        int dn = hq - hillN[hi], df = hq - hillF[hi];
        if (df > -128) {
          int cf = df + 128 > 256 ? 256 : df + 128;
          int rr = hfR + ((snowR * glowT[df >> 8 < 0 ? 0 : (df >> 8 > 15 ? 15 : df >> 8)]) >> 8);
          int gg = hfG + ((snowG * glowT[df >> 8 < 0 ? 0 : (df >> 8 > 15 ? 15 : df >> 8)]) >> 8);
          int bb = hfB + ((snowB * glowT[df >> 8 < 0 ? 0 : (df >> 8 > 15 ? 15 : df >> 8)]) >> 8);
          r += ((rr - r) * cf) >> 8; g += ((gg - g) * cf) >> 8; b += ((bb - b) * cf) >> 8;
        }
        if (dn > -128) {
          int cn = dn + 128 > 256 ? 256 : dn + 128;
          int k = dn >> 8 < 0 ? 0 : (dn >> 8 > 15 ? 15 : dn >> 8);
          int rr = hnR + ((snowR * glowT[k]) >> 7), gg = hnG + ((snowG * glowT[k]) >> 7), bb = hnB + ((snowB * glowT[k]) >> 7);
          r += ((rr - r) * cn) >> 8; g += ((gg - g) * cn) >> 8; b += ((bb - b) * cn) >> 8;
        }
        r = ((r * sh) >> 8) + hl; g = ((g * sh) >> 8) + hl; b = ((b * sh) >> 8) + hl;
        int d = bay[x & 3], d1 = d >> 1;
        o[x] = pkR[r + d1] | pkG[g + (d >> 2)] | pkB[b + d1];
      }
    }
    drawStars(fb);
  }

  int profile(char* out, int cap, uint32_t frames) override {
    (void)frames;
    return snprintf(out, cap, "aurora: hang %+.0f deg, hem %+.0f deg, ripple %.2f", thTop * 57.3f, thHem * 57.3f, rippleAmp);
  }

 private:
  static const int NC = 3, NCOL = 320, UOFF = 160, NSMP = 480, POFF = 150, NR = 1024, NSTAR = 44;
  static const int PK_N = 420;
  static constexpr float PIVOT = -96.0f;   // the hang point, px toward down (pendant frame): above the top rim

  struct Curtain {
    float hem;          // hem height, px below the pivot
    float gain;         // brightness
    float amp[3];       // fold waves: px of sideways swing
    float freq[3];      // cycles along the curtain
    float speed[3];     // cycles per second (travelling)
    float hamp[2], hfreq[2], hspeed[2];   // hem height waves
    float rayf[3], rays[3];               // ray texture: cycles along, cycles per second
  };
  static const Curtain& cdef(int c) {
    static const Curtain C[NC] = {
      {106.0f, 0.42f, {26.0f, 10.0f, 4.0f}, {1.6f, 4.3f, 9.0f}, {0.016f, -0.026f, 0.035f}, {8.0f, 3.0f}, {1.3f, 3.1f},
       {0.010f, -0.02f}, {61.0f, 97.0f, 143.0f}, {0.005f, -0.008f, 0.011f}},
      {121.0f, 0.62f, {30.0f, 12.0f, 4.0f}, {1.3f, 3.7f, 8.0f}, {-0.013f, 0.022f, -0.03f}, {9.0f, 4.0f}, {1.1f, 2.6f},
       {-0.009f, 0.017f}, {53.0f, 89.0f, 131.0f}, {-0.005f, 0.007f, -0.010f}},
      {136.0f, 0.82f, {34.0f, 13.0f, 5.0f}, {1.1f, 3.2f, 7.0f}, {0.011f, -0.019f, 0.025f}, {10.0f, 4.0f}, {0.9f, 2.3f},
       {0.008f, -0.015f}, {47.0f, 83.0f, 127.0f}, {0.004f, -0.006f, 0.009f}},
    };
    return C[c];
  }

  uint8_t colI[NC][NCOL];        // per column: intensity
  int16_t colH[NC][NCOL];        // per column: hem height (px below the pivot)
  int32_t accW[NCOL + 2];        // splat scratch
  int32_t accV[NCOL + 2];
  uint8_t profB[256], profD[256], satT[256], rippT[64];
  uint8_t bgR[1601], bgG[1601], bgB[1601];
  uint8_t aBr[NR], aBg[NR], aBb[NR], aDr[NR], aDg[NR], aDb[NR];   // hem light and curtain light ramps
  int16_t hillN[160], hillF[160];   // Q8 px toward down from the centre, by across + 80
  uint8_t glowT[16];
  uint8_t stX[NSTAR], stY[NSTAR], stB[NSTAR];
  uint16_t pkR[PK_N], pkG[PK_N], pkB[PK_N];
  int hnR = 0, hnG = 0, hnB = 0, hfR = 0, hfG = 0, hfB = 0, snowR = 0, snowG = 0, snowB = 0, stR = 0, stG = 0, stBl = 0;
  gfx::Dome dome;

  float restX = 0, restY = 1, tsec = 0;
  float thTop = 0, thHem = 0, vTop = 0, vHem = 0;
  float gdx = 0, gdy = 1;
  float ripplePos = 2.0f, rippleAmp = 0, rippleCool = 0;
  float phase[NC][8];   // wave phases (cycles), integrated from their speeds
  int cU = 16384, sU = 0, vXs = 0, vYs = 16384, shear = 0, pvx2 = 0, pvy2 = -192, gX = 0, gY = 16384;
  int d0x = 0, d0y = 1, r0x = 1, r0y = 0;
  bool started = false;

  static uint16_t swap16(uint16_t c) { return (uint16_t)((c >> 8) | (c << 8)); }
  static float clamp01(float v) { return v < 0 ? 0 : (v > 1 ? 1 : v); }
  static float smoothf(float e0, float e1, float x) { float t = clamp01((x - e0) / (e1 - e0)); return t * t * (3 - 2 * t); }

  // the hang angle (pendant frame) toward down; held within +-0.5 rad
  float target(float gx, float gy) const {
    float pa = gx * r0x + gy * r0y, pb = gx * d0x + gy * d0y;
    if (pa * pa + pb * pb < 0.06f) return 0.0f;
    float a = -0.75f * atan2f(pa, pb);   // the curtains lean three quarters of the way: light, not a pendulum
    return a > 0.5f ? 0.5f : (a < -0.5f ? -0.5f : a);
  }

  // ---- the curtains: sample, splat into columns ------------------------------------------------------------
  void buildCurtains(float dt) {
    // the hang frame for draw(): rotation by thTop about the pivot, the hem's extra lag as a shear
    float c = cosf(thTop), s = sinf(thTop);
    // pendant-frame axes u = R(a)(1,0), v = R(a)(0,1) mapped to the screen; draw() needs u.x, u.y (as ux, uy)
    float uxs = c * r0x + s * d0x, uys = c * r0y + s * d0y;
    cU = (int)lroundf(uxs * 16384.0f); sU = (int)lroundf(uys * 16384.0f);
    vXs = (int)lroundf((-s * r0x + c * d0x) * 16384.0f); vYs = (int)lroundf((-s * r0y + c * d0y) * 16384.0f);
    shear = (int)lroundf((thHem - thTop) * 32768.0f);   // the hem's frame: u' = u + (its extra angle) * v
    float pvs = PIVOT;   // pivot in screen half pixels relative to the centre
    pvx2 = (int)lroundf(2.0f * pvs * d0x); pvy2 = (int)lroundf(2.0f * pvs * d0y);
    gX = (int)lroundf(gdx * 16384.0f); gY = (int)lroundf(gdy * 16384.0f);
    for (int k = 0; k < NC; k++) {
      const Curtain& C = cdef(k);
      for (int i = 0; i < 3; i++) phase[k][i] += C.speed[i] * dt;
      for (int i = 0; i < 2; i++) phase[k][3 + i] += C.hspeed[i] * dt;
      for (int i = 0; i < 3; i++) phase[k][5 + i] += C.rays[i] * dt;
      for (int i = 0; i < 8; i++) phase[k][i] -= floorf(phase[k][i]);
      splatCurtain(k, C);
    }
  }

  void splatCurtain(int k, const Curtain& C) {
    memset(accW, 0, sizeof accW);
    memset(accV, 0, sizeof accV);
    // per-wave fixed-point steps: angle per sample (65536 a cycle) and phase
    uint16_t st[8], ph[8];
    int ampU[3], ampH[2];
    for (int i = 0; i < 3; i++) { st[i] = (uint16_t)lroundf(C.freq[i] * 65536.0f / NSMP); ph[i] = (uint16_t)(phase[k][i] * 65536.0f); ampU[i] = (int)(C.amp[i] * 256.0f); }
    for (int i = 0; i < 2; i++) { st[3 + i] = (uint16_t)lroundf(C.hfreq[i] * 65536.0f / NSMP); ph[3 + i] = (uint16_t)(phase[k][3 + i] * 65536.0f); ampH[i] = (int)(C.hamp[i] * 256.0f); }
    for (int i = 0; i < 3; i++) { st[5 + i] = (uint16_t)lroundf(C.rayf[i] * 65536.0f / NSMP); ph[5 + i] = (uint16_t)(phase[k][5 + i] * 65536.0f); }
    const int32_t u0 = -170 * 256, du = (340 * 256) / NSMP;
    const int hem0 = (int)(C.hem * 256.0f);
    // the ripple: a bump of light at ripplePos along the curtain
    int rAmp = (int)(rippleAmp * 255.0f), rPos = (int)(ripplePos * NSMP);
    int rScale = NSMP / 10;   // the bump's half-width in samples (table spans +-32 / 7 of it)
    for (int i = 0; i < NSMP; i++) {
      int32_t u = u0 + du * i;
      for (int w = 0; w < 3; w++) u += (ampU[w] * gfx::isin((uint16_t)(ph[w] + st[w] * i))) >> 14;
      int32_t hv = hem0;
      for (int w = 0; w < 2; w++) hv += (ampH[w] * gfx::isin((uint16_t)(ph[3 + w] + st[3 + w] * i))) >> 14;
      int ray = 150 + ((gfx::isin((uint16_t)(ph[5] + st[5] * i)) * 50 + gfx::isin((uint16_t)(ph[6] + st[6] * i)) * 35 +
                        gfx::isin((uint16_t)(ph[7] + st[7] * i)) * 20) >> 14);
      // ends fade so the curtain has no hard cut
      int e = i < 40 ? i * 6 : (i > NSMP - 41 ? (NSMP - 1 - i) * 6 : 240);
      ray = (ray * e) / 240;
      if (rAmp) {
        int dIdx = ((i - rPos) * 32) / rScale + 32;
        if (dIdx >= 0 && dIdx < 64) ray += (ray * ((rAmp * rippT[dIdx]) >> 8)) >> 7;
      }
      int col = (u >> 8) + UOFF, f = u & 255;
      if (col < 0 || col >= NCOL - 1) continue;
      int w0 = ray * (256 - f), w1 = ray * f;
      accW[col] += w0; accW[col + 1] += w1;
      int hp = hv >> 8;
      accV[col] += (w0 >> 6) * hp; accV[col + 1] += (w1 >> 6) * hp;
    }
    // columns: density -> intensity (smoothed 1-2-1), weighted hem height
    const int gain = (int)(C.gain * 256.0f);
    int prev = 0;
    // the hem per column, weighted (a thin column leans on the curtain's own height), then smoothed 1-4-6-4-1
    const int32_t wsm = 40;
    for (int c = 0; c < NCOL; c++) {
      int32_t a6 = accW[c] >> 6;
      accV[c] = (accV[c] + (hem0 >> 8) * wsm) * 16 / (a6 + wsm);   // Q4 px (32-bit: accV stays under ~1.5 M)
    }
    for (int c = 0; c < NCOL; c++) {
      int cm2 = c > 1 ? c - 2 : 0, cm1 = c > 0 ? c - 1 : 0, cp1 = c < NCOL - 1 ? c + 1 : NCOL - 1, cp2 = c < NCOL - 2 ? c + 2 : NCOL - 1;
      int hq = (accV[cm2] + 4 * accV[cm1] + 6 * accV[c] + 4 * accV[cp1] + accV[cp2]) >> 4;
      colH[k][c] = (int16_t)((hq + 8) >> 4);
    }
    for (int c = 0; c < NCOL; c++) {
      int32_t a = accW[c];
      int dIdx = (int)(a >> 10);   // a straight curtain: ~150 * 256 * 1.41 / 1024 = ~53
      if (dIdx > 255) dIdx = 255;
      int I = (satT[dIdx] * gain) >> 8;
      int nxt = c + 1 < NCOL ? (int)(accW[c + 1] >> 10) : 0;
      if (nxt > 255) nxt = 255;
      int In = (satT[nxt] * gain) >> 8;
      int sm = (prev + 2 * I + In) >> 2;
      prev = I;
      colI[k][c] = (uint8_t)(sm > 255 ? 255 : sm);
    }
  }

  void drawStars(uint16_t* fb) {
    for (int i = 0; i < NSTAR; i++) {
      int x = stX[i], y = stY[i];
      // not behind the hills (level frame)
      int rx = 2 * x - 159, ry = 2 * y - 159;
      int hu = (rx * -gY + ry * gX) >> 15, hv = (rx * gX + ry * gY) >> 7;   // px, Q8 px
      int hi = hu + 80; hi = hi < 0 ? 0 : (hi > 159 ? 159 : hi);
      if (hv > hillF[hi] - 256) continue;
      uint16_t& p = fb[y * gfx::W + x];
      int r, g, b; gfx::unpack(p, r, g, b);
      int a = stB[i];
      p = gfx::pack(r + ((stR * a) >> 8), g + ((stG * a) >> 8), b + ((stBl * a) >> 8), x, y);
    }
  }

  // ---- setup-time builds ------------------------------------------------------------------------------------
  void buildHills() {
    for (int i = 0; i < 160; i++) {
      float u = i - 80.0f;
      float n = 58.0f + 4.0f * sinf(u * 0.035f + 0.6f) + 2.0f * sinf(u * 0.09f + 2.0f) - 5.0f * expf(-(u - 34) * (u - 34) / 300.0f);
      float f = 49.0f + 4.5f * sinf(u * 0.05f + 2.4f) + 1.5f * sinf(u * 0.13f) - 6.0f * expf(-(u + 30) * (u + 30) / 420.0f);
      hillN[i] = (int16_t)lroundf(n * 256.0f); hillF[i] = (int16_t)lroundf(f * 256.0f);
    }
    for (int i = 0; i < 16; i++) glowT[i] = (uint8_t)lroundf(255.0f * expf(-i / 2.2f));
  }

  struct C3 { float r, g, b; };
  static C3 mixc(C3 a, C3 b, float t) { return {a.r + (b.r - a.r) * t, a.g + (b.g - a.g) * t, a.b + (b.b - a.b) * t}; }
  static int to8(float v) { int i = (int)(v * 255.0f + 0.5f); return i < 0 ? 0 : (i > 255 ? 255 : i); }

  void buildColours(const gfx::Colorway& cw) {
    const C3 F = {cw.field[0], cw.field[1], cw.field[2]}, D = {cw.deep[0], cw.deep[1], cw.deep[2]};
    const C3 B = {cw.bright[0], cw.bright[1], cw.bright[2]}, Wt = {1, 1, 1};
    for (int q = 0; q <= 1600; q++) {
      float r2 = q / 1600.0f, sh = 1.0f - 0.30f * r2;
      bgR[q] = (uint8_t)to8(F.r * sh * 0.75f + 0.006f); bgG[q] = (uint8_t)to8(F.g * sh * 0.75f + 0.006f);
      bgB[q] = (uint8_t)to8(F.b * sh * 0.75f + 0.006f);
    }
    // ramps by light amount (0..NR-1, ~384 = one curtain at full): hem light -> bright -> white-hot; curtain light -> deep
    for (int i = 0; i < NR; i++) {
      float x = i / 384.0f;
      C3 hb = x < 0.7f ? mixc({0, 0, 0}, B, x / 0.7f * 0.9f) : mixc(mixc({0, 0, 0}, B, 0.9f), mixc(B, Wt, 0.55f), clamp01((x - 0.7f) / 1.4f));
      aBr[i] = (uint8_t)to8(hb.r); aBg[i] = (uint8_t)to8(hb.g); aBb[i] = (uint8_t)to8(hb.b);
      C3 dc = mixc(D, B, 0.18f);
      float k = 1.0f - expf(-x * 1.3f);
      aDr[i] = (uint8_t)to8(dc.r * k * 0.95f); aDg[i] = (uint8_t)to8(dc.g * k * 0.95f); aDb[i] = (uint8_t)to8(dc.b * k * 0.95f);
    }
    // hills: near nearly black, far a little lifted; snow catches a little of the aurora
    C3 hn = mixc({0.005f, 0.005f, 0.008f}, F, 0.35f), hf = mixc(F, D, 0.30f);
    hnR = to8(hn.r); hnG = to8(hn.g); hnB = to8(hn.b);
    hfR = to8(hf.r * 0.75f); hfG = to8(hf.g * 0.75f); hfB = to8(hf.b * 0.75f);
    C3 sn = mixc(D, B, 0.45f);
    snowR = to8(sn.r * 0.30f); snowG = to8(sn.g * 0.30f); snowB = to8(sn.b * 0.30f);
    C3 st = mixc(B, Wt, 0.6f);
    stR = to8(st.r); stG = to8(st.g); stBl = to8(st.b);
  }
};
