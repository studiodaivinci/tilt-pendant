// Mode "snow": a snow globe at night inside the stone (design notes, section 2, and "Revisions (2026-12-07)":
// the frame is the pendant's; the star is gravity's).
// The ground is fixed along the pendant's bottom edge and the moon glow sits toward the pendant's up: they never turn.
// Three depth layers of flakes fall down the screen along a slow curl-noise flow, each swaying on its own phase, and
// drift sideways toward the low side (in.gx, in.gy: smoothed and tilt-boosted; the sideways share is doubled so a
// small lean plainly slants the snowfall). Snow falls forever: flakes are born just outside the circle upwind and land
// on the drift. The drift is a height profile across the pendant (40 columns of 4 px) that builds where flakes land.
// Revised 2026-12-09 (the maker: "the snow shouldn't move once settled. instead it should accumulate toward the tilt ...
// snow always moves toward the edge, the oldest moving out of frame"): settled snow never slides with a lean. Flakes
// that meet the glass above the drift slide down it and settle where the glass meets the snow on their side, so a lean
// banks fresh snow against the low side (only a fresh heap steeper than ~35 degrees spills, in the pendant's frame).
// The whole bed creeps slowly down through the glass's bottom edge (~0.3 px/s, a little faster when it's grown): its
// oldest, lowest snow leaves the frame and comes back as the snowfall, and where no snow lands (the high side after a
// lean) the drift slowly thins away. The glints ride down with the bed. Its crest carries a thin rim of light (Journey's night dune), its
// body darkens below it, and a few glints fade in and out. Flakes in front of the moon glow brighten. A shake lofts
// part of the drift back into the air and stirs a slow swirl that settles over about ten seconds. Every 25-45 s one
// large six-armed jewel flake (Bentley) drifts slowly through the front layer, turning.
//
// Technique: flakes are fixed-point particles (Q8 px, Q6 px/s); each frame they are splatted as light into an 8-bit
// buffer with separable, pixel-integrated Gaussian kernels (32 sub-pixel phases), so they glide without shimmer. The
// drift's 40 columns (Q16 px of snow) relax 40 times a frame and are interpolated to 160 one-pixel columns. The
// pendant's frame is axis aligned on the screen, so a pixel's column and its height along down step by +-1 per pixel.
// draw() shades all 25,600 pixels: the sky and glow from a table by squared distance to the glow (stepped along the
// row), the drift by a shading ramp of the normal distance below its surface, the flakes through a colour ramp, then
// the dome and gfx::pack as table lookups. No float per pixel or per particle.
// Memory: ~50 KB while active (the 25.6 KB flake buffer, ~6 KB of flakes, ~18 KB of tables).
// Flicker is mostly the snow itself (moving light): near flakes cost the most, far specks almost nothing, the jewel
// ~0.2 while it is on screen. Trim count x speed x brightness of the near layer first if it must come down.
#pragma once
#include <math.h>
#include <string.h>
#include <stdlib.h>
#include "../mode.h"
#include "../gfx.h"

#define SN_INLINE inline __attribute__((always_inline))

class SnowMode : public anim::Mode {
 public:
  SnowMode() {
    memset(fl, 0, sizeof fl);
    memset(flake, 0, sizeof flake);
    memset(glint, 0, sizeof glint);
    memset(H, 0, sizeof H);
    buildGeometry();
    buildKernels();
    buildSprite();
    buildFlowTerms();
    for (int i = 0; i < PK_N; i++) {   // gfx::pack's arithmetic, one channel at a time (inputs are never negative)
      int c5 = i >> 3, c6 = i >> 2;
      c5 = c5 > 31 ? 31 : c5; c6 = c6 > 63 ? 63 : c6;
      pkR[i] = swap16((uint16_t)(c5 << 11)); pkG[i] = swap16((uint16_t)(c6 << 5)); pkB[i] = swap16((uint16_t)c5);
    }
  }
  const char* name() const override { return "snow"; }

  void setup(const anim::Setup& s) override {
    dome.setup(s.upX, s.upY, s.rtX, s.rtY);
    buildColours(gfx::colorway(s.colorway));
    // the pendant's frame on the screen: across (its right as seen) and down (away from the cord), axis aligned
    rtX = s.rtX; rtY = s.rtY; pdX = -s.upX; pdY = -s.upY;
    cA = (rtX < 0 ? 159 : 0) + (rtY < 0 ? 159 : 0);
    bA = (pdX < 0 ? 159 : 0) + (pdY < 0 ? 159 : 0);
    gxQ4 = (int)lroundf(-pdX * GLOW_D * 16.0f); gyQ4 = (int)lroundf(-pdY * GLOW_D * 16.0f);   // the moon glow: up
    if (!started) {
      rng = 0x2545F491u ^ (uint32_t)(s.colorway * 7919 + 17);
      float m = sqrtf(s.downX * s.downX + s.downY * s.downY);
      if (m > 0.2f) { dnx = s.downX / m; dny = s.downY / m; } else { dnx = (float)pdX; dny = (float)pdY; }
      frameDown(1.0f);
      initDrift();
      buildFine();
      for (int i = 0; i < NFLAKE; i++) spawnFlake(flake[i], i, true);
      for (int i = 0; i < NGLINT; i++) { spawnGlint(glint[i]); glint[i].ph = (uint16_t)rnd(); }
      jNext = JEWEL_FIRST;
      started = true;
      splatAll();
    }
  }

  void step(const anim::Input& in) override {
    float dt = in.dt > 0.1f ? 0.1f : (in.dt < 0 ? 0 : in.dt);
    tsec += dt;
    dtQ = (int)(dt * 65536.0f);
    // which way is down; lying flat (no in-plane gravity) keeps the last direction and lets the snow hover
    float g2 = in.gx * in.gx + in.gy * in.gy;
    if (g2 > 0.06f) { float gm = sqrtf(g2); dnx = in.gx / gm; dny = in.gy / gm; }
    float gm = sqrtf(g2), fall = (gm - 0.15f) / 0.6f;
    frameDown(fall < 0 ? 0 : (fall > 1 ? 1 : fall));
    // a shake: stir a slow swirl (one sense per shake) that decays with a ~3 s time constant
    if (in.shake > 0.3f && !shaking) { shaking = true; if (fabsf(omega) < 0.15f) swirlDir = (rnd() & 1) ? 1.0f : -1.0f; }
    if (in.shake < 0.12f) shaking = false;
    float tgt = swirlDir * SWIRL_MAX * fminf(in.shake, 1.2f);
    if (fabsf(tgt) > fabsf(omega)) omega += (tgt - omega) * (1.0f - expf(-dt / 0.35f));
    else omega *= expf(-dt / 3.0f);
    float stir = fabsf(omega) / SWIRL_MAX;
    omQ = (int)(omega * 65536.0f);
    kNorm = (int)((1.0f - expf(-dt / 0.30f)) * 4096.0f);
    kLoft = (int)((1.0f - expf(-dt / 1.0f)) * 4096.0f);
    kPend = (int)((1.0f - expf(-dt / 0.30f)) * 4096.0f);
    kDiff = (int)(DIFF * dt * 65536.0f);
    updateFlow(dt, 1.0f + 3.5f * stir);

    // the flakes: fall, sway, flow, swirl; land on the drift, or meet the glass and slide down it to the drift
    for (int i = 0; i < NP; i++) {
      Flake& p = flake[i];
      if (!(p.flags & F_ON)) continue;
      moveFlake(p);
      int xs = p.x >> 4, ys = p.y >> 4, r2 = xs * xs + ys * ys;   // Q4 px from the centre, squared
      if (p.flags & F_ENTER) {   // born outside the circle: in once it's past the rim, gone if it drifted away
        if (r2 < IN2) p.flags &= ~F_ENTER;
        else if (r2 > FAR2) retire(p, i);
        continue;
      }
      int c, b;
      toPendant(p.x, p.y, c, b);
      if (r2 > OUT2) {          // met the glass: it slides down the glass to the snow on its side
        slideDown(c, (p.flags & F_LOFT) ? loftDep : DEP);
#ifdef SNOW_STATS
        nRim++;
#endif
        retire(p, i);
        continue;
      }
      if (p.flags & F_RISE) {   // just lofted: free of the drift once it clears the surface (or after a second)
        if (b < sB[c] - 512 || ++p.age > 24) p.flags &= ~F_RISE;
        continue;
      }
      if (b >= sB[c]) {         // landed
        deposit(c, (p.flags & F_LOFT) ? loftDep : DEP);
#ifdef SNOW_STATS
        nLand++;
#endif
        retire(p, i);
      }
    }
    // fresh snow joins its columns over ~0.3 s, so a landing never jumps the surface
    for (int i = 0; i < NB; i++) {
      int32_t a = (int32_t)(((int64_t)pend[i] * kPend) >> 12);
      if (a <= 0) continue;
      pend[i] -= a; H[i] += a;
      if (H[i] > capC[i]) H[i] = capC[i];
    }

    // a shake lofts part of the drift back into the air
    if (in.shake > 0.3f) loftAcc += in.shake * LOFT_RATE * dt;
    while (loftAcc >= 1.0f) { loftAcc -= 1.0f; loftOne(); }

    relax();
    sink(dt);
    buildFine();
    stepGlints();
    stepJewel(dt);
    splatAll();
  }

  MODE_HOT void draw(uint16_t* fb) override {
    const gfx::RoundMask& m = gfx::mask();
    const int gate = gateB;              // Q8 along down: pixels past this may touch the drift
    const int cs = rtX, bs = pdX << 8;   // a step right on the screen: the column and the height change by these
    for (int y = 0; y < gfx::W; y++) {
      uint16_t* o = fb + y * gfx::W;
      int L = m.L[y], R = m.R[y];
      if (L > R) { memset(o, 0, gfx::W * 2); continue; }
      for (int x = 0; x < L; x++) o[x] = 0;
      for (int x = R + 1; x < gfx::W; x++) o[x] = 0;
      int c = cA + rtX * L + rtY * y;                              // the pixel's column across the pendant
      int bq = ((bA + pdX * L + pdY * y) << 8) + 128 - (80 << 8);  // and its height along down, Q8 px from the centre
      const uint8_t* f = fl + y * gfx::W;
      int32_t dyq = (2 * y + 1 - 160) * 8 - gyQ4, dxq = (2 * L + 1 - 160) * 8 - gxQ4;   // Q4 px from the glow
      int32_t d2 = dxq * dxq + dyq * dyq;                                               // Q8 px^2
      int rx = 2 * L - 159, q2 = rx * rx + (2 * y - 159) * (2 * y - 159), hy = dome.hly[y] * 26;
      const uint8_t* bay = gfx::BAYER[y & 3];
      for (int x = L; x <= R; x++, c += cs, bq += bs, d2 += 32 * dxq + 256, dxq += 16, q2 += 4 * rx + 4, rx += 2) {
        int gi = d2 >> 11; if (gi > NG - 1) gi = NG - 1;
        const uint8_t* sk = sky[gi];
        int r = sk[0], g = sk[1], b = sk[2];
        if (bq >= gate) {   // the drift: shading by the normal distance below its surface
          int hf = dF[c], dist = bq - sB[c];
          if (hf > 64 && dist > -768) {
            int idx = (((dist * nsc[c]) >> 8) + 768) >> 5;
            if (idx >= 0) {
              if (idx > NDR - 1) idx = NDR - 1;
              int al = dA[idx]; al += al >> 7;
              if (hf < 768) al = (al * (hf - 64) * 93) >> 16;   // thin snow (the drift's ends) fades in
              const uint8_t* cc = dC[idx];
              r += ((cc[0] - r) * al) >> 8; g += ((cc[1] - g) * al) >> 8; b += ((cc[2] - b) * al) >> 8;
            }
          }
        }
        int fv = f[x];
        if (fv) {   // flakes, glints and the jewel: light, brighter in front of the glow
          fv += (fv * blit[gi]) >> 8; if (fv > 255) fv = 255;
          const uint8_t* s = snowAdd[fv];
          r += s[0]; g += s[1]; b += s[2];
        }
        int qv = q2 >> 4, sh = dome.vig[qv > 1600 ? 1600 : qv], hl = (dome.hlx[x] * hy) >> 16;
        int d = bay[x & 3], d1 = d >> 1;   // gfx::pack as three table lookups
        o[x] = pkR[((r * sh) >> 8) + hl + d1] | pkG[((g * sh) >> 8) + hl + (d >> 2)] | pkB[((b * sh) >> 8) + hl + d1];
      }
    }
  }

 private:
  static const int NB = 40;           // drift columns across the pendant, 4 px each
  static const int NFINE = 160;       // the surface interpolated to one-pixel columns
  static const int NG = 1024;         // sky + glow by (distance to the glow centre)^2 / 8, px
  static const int NDR = 384;         // drift shading by normal distance below the surface: 1/8 px steps from -3 px
  static const int NFAR = 80, NMID = 70, NNEAR = 40, NFLAKE = NFAR + NMID + NNEAR;
  static const int NLOFT = 120, NP = NFLAKE + NLOFT;   // flakes lofted by a shake live in their own pool
  static const int NGLINT = 6;
  static const int GN = 11;           // flow grid: 11 x 11 nodes, 16 px apart, over the screen
  static const int NTERM = 4;         // plane waves in the flow's stream function
  static const int SPR = 64;          // the jewel sprite: 64 x 64 samples, 2 per px (+-16 px)
  static const int PK_N = 576;        // pack tables: shaded values stay below ~545
  static const int32_t R8 = 80 << 8;  // the circle's radius, Q8 px
  static const int IN2 = (79 * 16) * (79 * 16), OUT2 = (81 * 16) * (81 * 16), FAR2 = (104 * 16) * (104 * 16);   // Q4^2
  static const int NSUB = 8;          // drift relaxation passes per frame (it only spills fresh heaps)
  static const int REPOSE = 717;      // surface step between columns (4 px apart) that snow holds, Q8 px (~35 degrees)
  static const int KFLOW = 100;       // share of the excess step that flows per pass, Q8 (0.39)
  static const int32_t DEP = 46000;   // a settled flake adds this to the drift, Q16 px of one column's depth (0.7 px)
  static constexpr float DIFF = 0.05f;         // the surface's bump-settling diffusion, per s (column units)
  static constexpr float SINK = 0.3f;          // the bed's creep down through the glass, px/s, at its size at rest
  static constexpr float AREA = 0.14f;         // the drift's share of the circle at rest
  static constexpr float LOFT_FRAC = 0.42f;    // a full loft takes this share of the drift into the air
  static constexpr float LOFT_RATE = 130.0f;   // flakes lofted per second at shake 1
  static constexpr float SWIRL_MAX = 0.3f;     // rad/s at shake 1 (the rim moves ~24 px/s)
  static constexpr float GLOW_D = 36.0f;       // the glow's centre, px toward the pendant's up (0.45 R)
  static constexpr float SIDE_K = 2.0f;        // the flakes' sideways drift, x the lean's sideways share
  static constexpr float JEWEL_FIRST = 9.5f;   // s after the mode starts
  static const int JFALL = 352;                // the jewel's fall, Q6 px/s (5.5)
  static constexpr uint8_t TAPS[3] = {4, 4, 6};
  static constexpr int SPD_Q3[3] = {44, 76, 112};       // fall speed: 5.5, 9.5, 14 px/s
  static constexpr int SWAY_Q3[3] = {14, 22, 34};       // sway: ~1.8, 2.8, 4.3 px/s
  static constexpr int PEAK_LO[3] = {28, 92, 145}, PEAK_SPAN[3] = {28, 48, 82};   // linear light, 0..255
  static constexpr int DEPTH_K[3] = {128, 192, 256};    // parallax: the flow and swirl move far flakes less, Q8

  enum { F_ON = 1, F_ENTER = 2, F_LOFT = 4, F_RISE = 8 };
  struct Flake {
    int32_t x, y;           // Q8 px from the screen centre
    int16_t vx, vy;         // Q6 px/s
    uint16_t ph, rate;      // sway phase (65536 = a turn) and turns per second x 65536
    uint8_t layer, peak;    // 0 far, 1 mid, 2 near; brightness (linear light)
    uint8_t spd, sway;      // fall speed and sway amplitude, Q3 px/s
    uint8_t flags, age;
  };
  struct Glint { uint16_t ph, rate; int16_t up; uint8_t col, peak; };   // col: one-pixel column; up: Q8 px above the
                                                                         // glass's bottom edge (it sinks with the bed)

  uint8_t fl[gfx::W * gfx::W];               // flakes, glints and the jewel this frame, linear light 0..255
  int16_t floorF[NFINE];                     // the glass's bottom edge per one-pixel column, Q8 px along down
  int16_t sB[NFINE];                         // the drift's surface per one-pixel column, Q8 px along down
  int16_t dF[NFINE];                         // the drift's depth per one-pixel column, Q8 px
  uint8_t nsc[NFINE];                        // vertical -> normal distance below the surface, Q8
  uint8_t sky[NG][3], blit[NG];              // sky + glow colour; how much the glow brightens a flake
  uint8_t snowAdd[256][3];                   // flake light -> the colour it adds
  uint8_t dC[NDR][3], dA[NDR];               // drift colour and coverage by distance below the surface
  uint8_t kw[3][32][6];                      // splat kernels: per layer, per sub-pixel phase, per tap
  uint8_t spr[SPR * SPR];                    // the jewel flake (with its faint glow)
  uint16_t pkR[PK_N], pkG[PK_N], pkB[PK_N];  // RGB565 channel bits, clamped and byte-swapped (gfx::pack)
  int16_t gvx[GN * GN], gvy[GN * GN];        // the flow at the grid nodes, Q6 px/s
  uint16_t sph[NTERM][GN * GN];              // each wave's spatial phase at each node
  int16_t tdx[NTERM], tdy[NTERM];            // each wave's velocity direction, Q14
  uint16_t tph[NTERM];
  int32_t H[NB];                             // the drift's depth per column, Q16 px
  int32_t floorC[NB], capC[NB], colA[NB];    // per column: the glass's bottom edge and the column's height (Q8 px
                                             // along down), its capacity (Q16), its centre across (Q8 px)
  int32_t el[NB], flux[NB];                  // relaxation scratch
  int32_t pend[NB];                          // fresh snow on its way into each column, Q16 px
  Flake flake[NP];
  Glint glint[NGLINT];
  gfx::Dome dome;

  // the pendant's frame (axis aligned screen vectors) and per frame
  int rtX = 1, rtY = 0, pdX = 0, pdY = 1, cA = 0, bA = 0;
  float dnx = 0, dny = 1, tsec = 0, omega = 0, swirlDir = 1, loftAcc = 0, jNext = 0;
  int dxQ = 0, dyQ = 16384, fxQ = 0, fyQ = 16384, lowC = 80;   // lowC: the glass's lowest point, one-pixel column
  int gxQ4 = 0, gyQ4 = -576, omQ = 0, dtQ = 0, kNorm = 0, kLoft = 0, kPend = 0, kDiff = 0, sinkQ8 = 0;
  int gateB = 0;
  int64_t M0 = 1;
  int32_t loftDep = 0;
  int loftNext = 0;
  bool shaking = false, started = false;
  // the jewel: 0 away, 1 drifting, 2 settling into the drift (fading)
  int jState = 0, jFade = 0;
  bool jIn = false;       // has come inside the circle (it may land only then)
  int32_t jx = 0, jy = 0;
  int16_t jvx = 0, jvy = 0;
  uint16_t jang = 0, jph = 0;
  uint32_t rng = 1;
#ifdef SNOW_STATS
  uint32_t nLand = 0, nRim = 0;   // the PC test's counters
#endif

  // ---- per frame ------------------------------------------------------------------------------------------
  // gravity (dnx, dny, screen) -> the flakes' fall (down the pendant, sideways toward the low side) and the glass's
  // lowest point, where snow sliding down the glass ends up if no snow is in its way
  void frameDown(float fall) {
    float ga = dnx * rtX + dny * rtY, gb = dnx * pdX + dny * pdY;   // across and along the pendant's down
    float side = ga * SIDE_K; side = side > 1.0f ? 1.0f : (side < -1.0f ? -1.0f : side);
    float dn = gb < 0.5f ? 0.5f : gb;
    float vx = side * rtX + dn * pdX, vy = side * rtY + dn * pdY, vm = sqrtf(vx * vx + vy * vy);
    fxQ = (int)lroundf(vx * fall * 16384.0f); fyQ = (int)lroundf(vy * fall * 16384.0f);
    dxQ = (int)lroundf(vx / vm * 16384.0f); dyQ = (int)lroundf(vy / vm * 16384.0f);
    float gm = sqrtf(ga * ga + gb * gb), a = gm > 0.05f ? ga / gm : 0.0f;
    if (gb < 0) a = a < 0 ? -1.0f : 1.0f;   // upside down: the glass's lowest point is out at the side
    lowC = 80 + (int)lroundf(79.0f * a);
  }

  // the curl-noise flow at the grid nodes: a sum of slowly travelling plane waves of a stream function
  void updateFlow(float dt, float gain) {
    static const float RATE[NTERM] = {0.21f, -0.16f, 0.12f, 0.27f};   // rad/s
    static const float AMP[NTERM] = {1.3f, 1.0f, 1.0f, 0.7f};         // px/s
    int amp[NTERM];
    for (int k = 0; k < NTERM; k++) {
      tph[k] += (uint16_t)(int)(RATE[k] * dt * (65536.0f / 6.2831853f));
      amp[k] = (int)(AMP[k] * gain * 64.0f);
    }
    for (int n = 0; n < GN * GN; n++) {
      int vx = 0, vy = 0;
      for (int k = 0; k < NTERM; k++) {
        int c = (gfx::icos((uint16_t)(sph[k][n] + tph[k])) * amp[k]) >> 14;   // Q6
        vx += (c * tdx[k]) >> 14; vy += (c * tdy[k]) >> 14;
      }
      gvx[n] = (int16_t)vx; gvy[n] = (int16_t)vy;
    }
  }

  SN_INLINE void flowAt(int32_t x, int32_t y, int& vx, int& vy) const {
    int gx = x + R8, gy = y + R8;
    gx = gx < 0 ? 0 : (gx > 40959 ? 40959 : gx); gy = gy < 0 ? 0 : (gy > 40959 ? 40959 : gy);
    int n = (gy >> 12) * GN + (gx >> 12), fx = (gx >> 4) & 255, fy = (gy >> 4) & 255;
    int a = gvx[n] + (((gvx[n + 1] - gvx[n]) * fx) >> 8), b = gvx[n + GN] + (((gvx[n + GN + 1] - gvx[n + GN]) * fx) >> 8);
    vx = a + (((b - a) * fy) >> 8);
    a = gvy[n] + (((gvy[n + 1] - gvy[n]) * fx) >> 8); b = gvy[n + GN] + (((gvy[n + GN + 1] - gvy[n + GN]) * fx) >> 8);
    vy = a + (((b - a) * fy) >> 8);
  }

  SN_INLINE void moveFlake(Flake& p) {
    int sw = (gfx::isin(p.ph) * p.sway) >> 11;                        // Q6 px/s, across the fall
    int tvx = ((p.spd * fxQ) >> 11) + ((sw * -dyQ) >> 14);
    int tvy = ((p.spd * fyQ) >> 11) + ((sw * dxQ) >> 14);
    int fvx, fvy;
    flowAt(p.x, p.y, fvx, fvy);
    int32_t cx = p.x < -26000 ? -26000 : (p.x > 26000 ? 26000 : p.x), cy = p.y < -26000 ? -26000 : (p.y > 26000 ? 26000 : p.y);
    fvx += (int)((-cy * omQ) >> 18); fvy += (int)((cx * omQ) >> 18);   // the swirl: a slow solid-body turn
    int k = DEPTH_K[p.layer];
    tvx += (fvx * k) >> 8; tvy += (fvy * k) >> 8;
    int kv = (p.flags & F_LOFT) ? kLoft : kNorm;
    p.vx = (int16_t)(p.vx + (((tvx - p.vx) * kv) >> 12));
    p.vy = (int16_t)(p.vy + (((tvy - p.vy) * kv) >> 12));
    p.x += (p.vx * dtQ) >> 14; p.y += (p.vy * dtQ) >> 14;
    p.ph = (uint16_t)(p.ph + ((p.rate * dtQ) >> 16));
  }

  // a point (Q8 px from the screen centre) in the pendant's frame: its one-pixel column (0..159, clamped) and its
  // height along down (Q8 px from the centre)
  SN_INLINE void toPendant(int32_t x, int32_t y, int& c, int& b) const {
    int a = x * rtX + y * rtY;
    b = x * pdX + y * pdY;
    c = (a >> 8) + 80;
    c = c < 0 ? 0 : (c > NFINE - 1 ? NFINE - 1 : c);
  }
  // and back: column centre + height -> screen, Q8 px from the centre
  SN_INLINE void toScreen(int32_t a, int32_t b, int32_t& x, int32_t& y) const {
    x = a * rtX + b * pdX; y = a * rtY + b * pdY;
  }

  void retire(Flake& p, int i) {
    if (i < NFLAKE) spawnFlake(p, i, false);
    else p.flags = 0;
  }

  // fresh heaps spill: snow flows from a column to its neighbour when its surface stands higher (up the pendant: the
  // lean plays no part, so settled snow stays put) by more than the angle of repose. Each pass moves at most half a
  // column's snow out each way, and at most half the room a column has left in, so nothing goes negative or overflows.
  void relax() {
    for (int s = 0; s < NSUB; s++) {
      for (int i = 0; i < NB; i++)
        el[i] = (H[i] >> 8) - floorC[i];   // Q8 px: the surface's height up the pendant
      for (int i = 0; i < NB - 1; i++) {
        int j = i + 1, d = el[i] - el[j];
        if (d > REPOSE) {
          int32_t a = (d - REPOSE) * KFLOW, lim = H[i] >> 1, room = (capC[j] - H[j]) >> 1;
          if (room < lim) lim = room;
          flux[i] = a < lim ? a : (lim > 0 ? lim : 0);
        } else if (d < -REPOSE) {
          int32_t a = (-d - REPOSE) * KFLOW, lim = H[j] >> 1, room = (capC[i] - H[i]) >> 1;
          if (room < lim) lim = room;
          flux[i] = -(a < lim ? a : (lim > 0 ? lim : 0));
        } else flux[i] = 0;
      }
      flux[NB - 1] = 0;
      H[0] -= flux[0];
      for (int i = 1; i < NB; i++) H[i] += flux[i - 1] - flux[i];
    }
    // and fresh snow's small bumps settle: a slight diffusion of the surface (a 2-column bump fades in ~5 s; a bank,
    // being wide, would take over 20 minutes, longer than the bed takes to carry it out of the frame)
    for (int i = 0; i < NB; i++) el[i] = (H[i] >> 8) - floorC[i];
    for (int i = 0; i < NB - 1; i++) {
      int32_t f = (int32_t)(((int64_t)(el[i] - el[i + 1]) * kDiff) >> 8);   // Q16 px
      if (f > 0 && f > H[i] >> 2) f = H[i] >> 2;
      if (f < 0 && -f > H[i + 1] >> 2) f = -(H[i + 1] >> 2);
      flux[i] = f;
    }
    H[0] -= flux[0];
    for (int i = 1; i < NB; i++) H[i] += flux[i - 1] - (i < NB - 1 ? flux[i] : 0);
  }

  // the bed creeps down through the glass's bottom edge, the same speed in every column, so its shape is kept while
  // its oldest (lowest) snow leaves the frame. A little faster when the drift has grown, slower when it's thin, so it
  // holds about its size at rest on average (it balances the snowfall, DEP).
  void sink(float dt) {
    int64_t M = 0;
    for (int i = 0; i < NB; i++) M += H[i] + pend[i];
    float k = (float)M / (float)M0;
    k = k < 0.5f ? 0.5f : (k > 2.0f ? 2.0f : k);
    float px = SINK * k * dt;
    sinkQ8 = (int)(px * 256.0f + 0.5f);
    int32_t dq = (int32_t)(px * 65536.0f);
    for (int i = 0; i < NB; i++) { H[i] -= dq; if (H[i] < 0) H[i] = 0; }
  }

  // a flake joins the drift around one-pixel column c, spread 1-4-6-4-1 over five columns (via pend), so the surface
  // stays smooth; a share that would fall outside the glass goes to the nearest column inside
  void deposit(int c, int32_t amt) {
    static const uint8_t W[5] = {1, 4, 6, 4, 1};
    int i = c >> 2;
    int32_t q = amt >> 4, left = amt;
    for (int k = -2; k <= 2; k++) {
      int j = i + k; j = j < 0 ? 0 : (j > NB - 1 ? NB - 1 : j);
      int32_t a = k == 2 ? left : q * W[k + 2];
      pend[j] += a; left -= a;
    }
  }

  // a flake that met the glass at one-pixel column c slides down it toward the glass's lowest point and settles at the
  // first column that holds snow (where the glass meets the drift on that side), or at the lowest point if none does
  void slideDown(int c, int32_t amt) {
    int s = lowC > c ? 1 : -1, k = c;
    while (k != lowC && dF[k] <= 64) k += s;
    deposit(k, amt);
  }

  // the surface per one-pixel column: depth interpolated between the columns' centres, the glass's edge below it
  void buildFine() {
    int top = 1 << 30;
    for (int c = 0; c < NFINE; c++) {
      int t = (c << 6) - 96, i0 = t >> 8, f = t & 255;   // column units, Q8 (centres at 1.5 + 4 i)
      if (i0 < 0) { i0 = 0; f = 0; } else if (i0 >= NB - 1) { i0 = NB - 2; f = 256; }
      int v = ((H[i0] >> 8) * (256 - f) + (H[i0 + 1] >> 8) * f) >> 8;   // Q8 px
      int room = 2 * floorF[c]; if (v > room) v = room;
      if (v < 0) v = 0;
      dF[c] = (int16_t)v;
      sB[c] = (int16_t)(floorF[c] - v);
      if (v > 64 && sB[c] < top) top = sB[c];
    }
    for (int c = 0; c < NFINE; c++) {   // the normal: 1 / sqrt(1 + slope^2) from the neighbours' surface
      int s = (sB[c < NFINE - 1 ? c + 1 : c] - sB[c > 0 ? c - 1 : c]) >> 1;   // Q8 per px
      uint32_t q = (uint32_t)(65536 + s * s);
      int n = (int)(16777216u / gfx::isqrt(q));                             // Q8
      nsc[c] = (uint8_t)(n < 80 ? 80 : (n > 255 ? 255 : n));
    }
    gateB = top - 3 * 256;
  }

  void loftOne() {
    int slot = -1;
    for (int t = 0; t < NLOFT; t++) {
      int i = NFLAKE + (loftNext + t) % NLOFT;
      if (!(flake[i].flags & F_ON)) { slot = i; loftNext = (loftNext + t + 1) % NLOFT; break; }
    }
    if (slot < 0) return;
    for (int tries = 0; tries < 8; tries++) {
      int j = rndi(NFINE);
      if (dF[j] < 3 * 256) continue;
      int b = j >> 2;
      int32_t got = 0;
      for (int k = -3; k <= 3; k++) {   // taken from the surface around it (1-2-3-4-3-2-1), so it stays smooth
        int bb = b + k;
        if (bb < 0 || bb >= NB) continue;
        int32_t want = (loftDep >> 4) * (4 - (k < 0 ? -k : k)), avail = H[bb] - (1 << 16);
        if (avail <= 0) continue;
        int32_t t = want < avail ? want : avail;
        H[bb] -= t; got += t;
      }
      if (got <= 0) continue;
      Flake& p = flake[slot];
      int32_t a = ((j - 80) << 8) + rndi(256), bq = sB[j] - 128;
      toScreen(a, bq, p.x, p.y);
      int up = (70 + rndi(100)) * 64, side = (rndi(120) - 60) * 64;   // Q6 px/s
      p.vx = (int16_t)((-up * dxQ - side * dyQ) >> 14); p.vy = (int16_t)((-up * dyQ + side * dxQ) >> 14);
      int lr = rndi(100);
      p.layer = (uint8_t)(lr < 15 ? 0 : (lr < 62 ? 1 : 2));
      flakeLooks(p);
      p.flags = F_ON | F_LOFT | F_RISE; p.age = 0;
      return;
    }
  }

  void flakeLooks(Flake& p) {
    int L = p.layer;
    p.spd = (uint8_t)((SPD_Q3[L] * (218 + rndi(76))) >> 8);
    p.sway = (uint8_t)((SWAY_Q3[L] * (180 + rndi(152))) >> 8);
    p.peak = (uint8_t)(PEAK_LO[L] + rndi(PEAK_SPAN[L]));
    p.ph = (uint16_t)rnd();
    p.rate = (uint16_t)(7800 + rndi(15000));   // 0.12-0.35 sways per second
  }

  // a flake of the endless snowfall: anywhere above the drift at the start, else just outside the circle, upwind
  void spawnFlake(Flake& p, int idx, bool initial) {
    p.layer = (uint8_t)(idx < NFAR ? 0 : (idx < NFAR + NMID ? 1 : 2));
    flakeLooks(p);
    p.flags = F_ON; p.age = 0;
    if (initial) {
      for (int t = 0; t < 30; t++) {
        p.x = rndi(156 * 256) - 78 * 256; p.y = rndi(156 * 256) - 78 * 256;
        int xs = p.x >> 4, ys = p.y >> 4;
        if (xs * xs + ys * ys > (77 * 16) * (77 * 16)) continue;
        int c, b;
        toPendant(p.x, p.y, c, b);
        if (b < sB[c] - 512) break;
      }
    } else {
      int32_t u = rndi(150 * 256) - 75 * 256;
      int32_t s = (int32_t)gfx::isqrt((uint32_t)(R8 * R8) - (uint32_t)(u * u)) + (3 + p.layer) * 256;
      p.x = (u * -dyQ - s * dxQ) >> 14; p.y = (u * dxQ - s * dyQ) >> 14;
      p.flags |= F_ENTER;
    }
    p.vx = (int16_t)((p.spd * fxQ) >> 11); p.vy = (int16_t)((p.spd * fyQ) >> 11);
  }

  // the drift at rest: a level surface across the pendant holding AREA of the circle, with a slight mound
  void initDrift() {
    float lo = 0, hi = 80.0f;
    for (int it = 0; it < 40; it++) {
      float d = 0.5f * (lo + hi);
      float seg = 6400.0f * acosf(d / 80.0f) - d * sqrtf(6400.0f - d * d);
      if (seg / (3.14159265f * 6400.0f) > AREA) lo = d; else hi = d;
    }
    float d = 0.5f * (lo + hi), half = sqrtf(6400.0f - d * d);
    M0 = 0;
    for (int i = 0; i < NB; i++) {
      float a = colA[i] / 256.0f, fb = floorC[i] / 256.0f;
      float hv = fb > d ? fb - d : 0.0f;
      if (hv > 0) hv += 2.0f * (1.0f - (a / half) * (a / half));
      H[i] = (int32_t)(hv * 65536.0f);
      if (H[i] > capC[i]) H[i] = capC[i];
      M0 += H[i];
    }
    loftDep = (int32_t)(LOFT_FRAC * (float)M0 / NLOFT);
  }

  // glints: tiny lights in the drift just under its surface, fading in and out over 2.5-4.5 s; they sit in the snow,
  // so they sink with the bed
  void spawnGlint(Glint& g) {
    g.peak = 0; g.ph = 0;
    g.rate = (uint16_t)(14500 + rndi(11700));
    for (int t = 0; t < 10; t++) {
      int j = rndi(NFINE);
      int hv = dF[j];
      if (hv < 7 * 256) continue;
      int room = (hv >> 6) - 12; if (room > 36) room = 36;   // Q2 px
      g.col = (uint8_t)j;
      g.up = (int16_t)(hv - ((6 + rndi(room > 1 ? room : 1)) << 6));
      g.peak = (uint8_t)(150 + rndi(90));
      return;
    }
  }

  void stepGlints() {
    for (int i = 0; i < NGLINT; i++) {
      Glint& g = glint[i];
      g.up = (int16_t)(g.up - sinkQ8);
      uint32_t ph = g.ph + (uint32_t)((g.rate * dtQ) >> 16);
      if (ph >= 65536 || (g.peak && g.up < 256)) { spawnGlint(g); continue; }   // out through the glass: a new one
      g.ph = (uint16_t)ph;
    }
  }

  // ---- the jewel flake -------------------------------------------------------------------------------------
  void stepJewel(float dt) {
    if (jState == 0) {
      if (tsec < jNext) return;
      int32_t u = rndi(60 * 256) - 30 * 256, s = R8 + 14 * 256;   // through the middle, from just past the rim
      jx = (u * -dyQ - s * dxQ) >> 14; jy = (u * dxQ - s * dyQ) >> 14;
      jvx = (int16_t)((JFALL * fxQ) >> 14); jvy = (int16_t)((JFALL * fyQ) >> 14);
      jang = (uint16_t)rnd(); jph = (uint16_t)rnd();
      jState = 1; jFade = 256; jIn = false;
      jNext = tsec + 25.0f + 20.0f * (float)(rnd() & 1023) / 1023.0f;
      return;
    }
    int tvx = 0, tvy = 0;
    if (jState == 1) {
      int sw = (gfx::isin(jph) * 3 * 64) >> 14;
      tvx = ((JFALL * fxQ) >> 14) + ((sw * -dyQ) >> 14);
      tvy = ((JFALL * fyQ) >> 14) + ((sw * dxQ) >> 14);
      int fvx, fvy;
      flowAt(jx, jy, fvx, fvy);
      int32_t cx = jx < -26000 ? -26000 : (jx > 26000 ? 26000 : jx), cy = jy < -26000 ? -26000 : (jy > 26000 ? 26000 : jy);
      tvx += fvx + (int)((-cy * omQ) >> 18); tvy += fvy + (int)((cx * omQ) >> 18);
    }
    jvx = (int16_t)(jvx + (((tvx - jvx) * kNorm) >> 13));   // heavier than a flake: half the response
    jvy = (int16_t)(jvy + (((tvy - jvy) * kNorm) >> 13));
    jx += (jvx * dtQ) >> 14; jy += (jvy * dtQ) >> 14;
    jph = (uint16_t)(jph + ((7000 * dtQ) >> 16));                        // ~0.1 sways per second
    jang = (uint16_t)(jang + (((jState == 1 ? 1100 : 400) * dtQ) >> 16));   // ~6 degrees a second
    int xs = jx >> 4, ys = jy >> 4, r2 = xs * xs + ys * ys;
    int c, b;
    toPendant(jx, jy, c, b);
    if (jState == 1) {
      if (r2 > OUT2) { if (r2 > (110 * 16) * (110 * 16)) jState = 0; return; }
      if (r2 < (68 * 16) * (68 * 16)) jIn = true;
      if (jIn && b - sB[c] > -5 * 256) jState = 2;
    } else {
      jFade -= (int)(256.0f * dt / 1.8f);
      if (jFade <= 0) { jFade = 0; jState = 0; if (r2 < OUT2) deposit(c, 4 * DEP); }
    }
  }

  void splatJewel() {
    int amp = (255 * jFade) >> 8;
    if (amp <= 0) return;
    int cs = gfx::icos(jang), sn = gfx::isin(jang);
    int32_t cx = jx + R8, cy = jy + R8;
    int x0 = (cx >> 8) - 15, x1 = (cx >> 8) + 15, y0 = (cy >> 8) - 15, y1 = (cy >> 8) + 15;
    x0 = x0 < 0 ? 0 : x0; y0 = y0 < 0 ? 0 : y0; x1 = x1 > 159 ? 159 : x1; y1 = y1 > 159 ? 159 : y1;
    for (int y = y0; y <= y1; y++) {
      int dy = (y << 8) + 128 - cy;
      uint8_t* o = fl + y * gfx::W;
      for (int x = x0; x <= x1; x++) {
        int dx = (x << 8) + 128 - cx;
        int u = (dx * cs + dy * sn) >> 14, v = (dy * cs - dx * sn) >> 14;   // Q8 px in the flake's frame
        int su = (u << 1) + (SPR / 2) * 256 - 128, sv = (v << 1) + (SPR / 2) * 256 - 128;
        int i = su >> 8, k = sv >> 8;
        if ((unsigned)i >= (unsigned)(SPR - 1) || (unsigned)k >= (unsigned)(SPR - 1)) continue;
        int fu = su & 255, fv = sv & 255;
        const uint8_t* s0 = spr + k * SPR + i;
        const uint8_t* s1 = s0 + SPR;
        int top = (s0[0] << 8) + (s0[1] - s0[0]) * fu, bot = (s1[0] << 8) + (s1[1] - s1[0]) * fu;
        int val = ((((top << 8) + (bot - top) * fv) >> 16) * amp) >> 8;
        if (val <= 0) continue;
        int s = o[x] + val;
        o[x] = (uint8_t)(s > 255 ? 255 : s);
      }
    }
  }

  // ---- splatting ---------------------------------------------------------------------------------------------
  // a flake at screen (cx, cy), Q8 px, as linear light: separable pixel-integrated kernel, so its total light is the
  // same at every sub-pixel position
  SN_INLINE void splat(int32_t cx, int32_t cy, int layer, int peak) {
    const int n = TAPS[layer], hn = n / 2 - 1;
    int32_t ux = cx - 128, uy = cy - 128;
    int x0 = (ux >> 8) - hn, y0 = (uy >> 8) - hn;
    const uint8_t* wx = kw[layer][(ux & 255) >> 3];
    const uint8_t* wy = kw[layer][(uy & 255) >> 3];
    for (int j = 0; j < n; j++) {
      int yy = y0 + j;
      if ((unsigned)yy > 159u) continue;
      int pw = peak * wy[j];
      if (!pw) continue;
      uint8_t* row = fl + yy * gfx::W;
      for (int i = 0; i < n; i++) {
        int xx = x0 + i;
        if ((unsigned)xx > 159u) continue;
        int v = (pw * wx[i]) >> 16;
        if (!v) continue;
        int s = row[xx] + v;
        row[xx] = (uint8_t)(s > 255 ? 255 : s);
      }
    }
  }

  void splatAll() {
    memset(fl, 0, sizeof fl);
    for (int i = 0; i < NP; i++) {
      const Flake& p = flake[i];
      if (p.flags & F_ON) splat(p.x + R8, p.y + R8, p.layer, p.peak);
    }
    for (int i = 0; i < NGLINT; i++) {
      const Glint& g = glint[i];
      if (!g.peak) continue;
      int below = dF[g.col] - g.up;            // Q8 px under the surface (snow spilled off it: hidden)
      if (below < 384 || g.up < 256) continue;
      int s = gfx::isin((uint16_t)(g.ph >> 1));
      int b = (g.peak * ((s * s) >> 20)) >> 8;   // sin^2 over the life
      if (b < 2) continue;
      int32_t x, y;
      toScreen(((g.col - 80) << 8) + 128, sB[g.col] + below, x, y);
      splat(R8 + x, R8 + y, 0, b);
    }
    if (jState) splatJewel();
  }

  // ---- tables (constructor and setup: float is fine here) -------------------------------------------------
  void buildGeometry() {
    for (int c = 0; c < NFINE; c++) {   // the glass's bottom edge under each one-pixel column, along down
      float a = c + 0.5f - 80.0f, h = 6400.0f - a * a;
      floorF[c] = (int16_t)lroundf(sqrtf(h > 0 ? h : 0) * 256.0f);
    }
    for (int i = 0; i < NB; i++) {      // each 4 px column at its centre
      float a = i * 4.0f + 2.0f - 80.0f, h = 6400.0f - a * a, fb = sqrtf(h > 0 ? h : 0);
      colA[i] = (int32_t)lroundf(a * 256.0f);
      floorC[i] = (int32_t)lroundf(fb * 256.0f);
      capC[i] = (int32_t)lroundf(2.0f * fb * 65536.0f * 0.92f);   // a column can fill almost to the glass's top
    }
  }

  void buildKernels() {
    static const float SIG[3] = {0.45f, 0.5f, 0.95f};   // far ~1 px, mid ~2 px, near ~3 px soft
    for (int L = 0; L < 3; L++) {
      int n = TAPS[L], hn = n / 2 - 1;
      float s = SIG[L] * 1.41421356f, norm = erff(0.5f / s);   // the centred tap's weight
      for (int ph = 0; ph < 32; ph++) {
        float f = (ph + 0.5f) / 32.0f;
        for (int k = 0; k < 6; k++) {
          float w = 0;
          if (k < n) {
            float o = (float)(k - hn) - f;   // tap centre minus the flake's centre, px
            w = 0.5f * (erff((o + 0.5f) / s) - erff((o - 0.5f) / s)) / norm;
          }
          int v = (int)(w * 255.0f + 0.5f);
          kw[L][ph][k] = (uint8_t)(v > 255 ? 255 : v);
        }
      }
    }
  }

  // one Bentley-style stellar dendrite, ~19 px across: six arms with three pairs of side branches, a small hexagonal
  // plate at the heart, a faint glow. Lines are anti-aliased over 1 px; the sprite holds 2 samples per px.
  void buildSprite() {
    memset(spr, 0, sizeof spr);
    const float kPi = 3.14159265f;
    for (int k = 0; k < 6; k++) {
      float a = -kPi / 2 + k * kPi / 3, ux = cosf(a), uy = sinf(a);
      seg(1.0f * ux, 1.0f * uy, 9.4f * ux, 9.4f * uy, 1.15f);
      static const float S[3] = {3.6f, 5.8f, 7.8f}, LEN[3] = {2.8f, 2.2f, 1.3f};
      for (int b = 0; b < 3; b++)
        for (int sd = -1; sd <= 1; sd += 2) {
          float ba = a + sd * kPi / 3, bx = S[b] * ux, by = S[b] * uy;
          seg(bx, by, bx + LEN[b] * cosf(ba), by + LEN[b] * sinf(ba), 0.80f);
        }
      float a2 = a + kPi / 3;
      seg(2.2f * ux, 2.2f * uy, 2.2f * cosf(a2), 2.2f * sinf(a2), 0.65f);   // the plate
    }
    for (int sy = 0; sy < SPR; sy++)
      for (int sx = 0; sx < SPR; sx++) {
        float px = (sx + 0.5f - SPR / 2) * 0.5f, py = (sy + 0.5f - SPR / 2) * 0.5f, r2 = px * px + py * py;
        float line = spr[sy * SPR + sx] / 255.0f;
        float glow = 0.11f * expf(-r2 / 20.0f) + 0.05f * expf(-r2 / 100.0f);
        float v = line + glow * (1.0f - line);
        spr[sy * SPR + sx] = (uint8_t)(v * 255.0f + 0.5f);
      }
  }

  void seg(float x0, float y0, float x1, float y1, float w) {   // flake px from its centre
    float ex = x1 - x0, ey = y1 - y0, len2 = ex * ex + ey * ey;
    float pad = w * 0.5f + 1.0f;
    int sx0 = (int)floorf((fminf(x0, x1) - pad) * 2 + SPR / 2), sx1 = (int)ceilf((fmaxf(x0, x1) + pad) * 2 + SPR / 2);
    int sy0 = (int)floorf((fminf(y0, y1) - pad) * 2 + SPR / 2), sy1 = (int)ceilf((fmaxf(y0, y1) + pad) * 2 + SPR / 2);
    for (int sy = sy0 < 0 ? 0 : sy0; sy <= sy1 && sy < SPR; sy++)
      for (int sx = sx0 < 0 ? 0 : sx0; sx <= sx1 && sx < SPR; sx++) {
        float px = (sx + 0.5f - SPR / 2) * 0.5f, py = (sy + 0.5f - SPR / 2) * 0.5f;
        float t = len2 > 0 ? ((px - x0) * ex + (py - y0) * ey) / len2 : 0;
        t = t < 0 ? 0 : (t > 1 ? 1 : t);
        float dx = px - (x0 + t * ex), dy = py - (y0 + t * ey), dist = sqrtf(dx * dx + dy * dy);
        float c = w * 0.5f + 0.5f - dist;
        c = c < 0 ? 0 : (c > 1 ? 1 : c);
        int v = (int)(c * 255.0f + 0.5f);
        if (v > spr[sy * SPR + sx]) spr[sy * SPR + sx] = (uint8_t)v;
      }
  }

  void buildFlowTerms() {
    static const float LAMBDA[NTERM] = {112.0f, 86.0f, 140.0f, 72.0f};   // px
    static const float DIR[NTERM] = {0.35f, 1.83f, 3.49f, 5.06f};         // radians
    static const float PH0[NTERM] = {0.0f, 2.1f, 4.4f, 1.3f};
    for (int k = 0; k < NTERM; k++) {
      float kk = 6.2831853f / LAMBDA[k], kx = kk * cosf(DIR[k]), ky = kk * sinf(DIR[k]);
      tdx[k] = (int16_t)lroundf(sinf(DIR[k]) * 16384.0f); tdy[k] = (int16_t)lroundf(-cosf(DIR[k]) * 16384.0f);
      tph[k] = 0;
      for (int n = 0; n < GN * GN; n++) {
        float px = (n % GN) * 16.0f - 80.0f, py = (n / GN) * 16.0f - 80.0f;
        float p = kx * px + ky * py + PH0[k];
        p = p - 6.2831853f * floorf(p / 6.2831853f);
        sph[k][n] = (uint16_t)(int32_t)(p * (65536.0f / 6.2831853f));
      }
    }
  }

  struct C3 { float r, g, b; };
  static C3 mixc(C3 a, C3 b, float t) { return {a.r + (b.r - a.r) * t, a.g + (b.g - a.g) * t, a.b + (b.b - a.b) * t}; }
  static C3 scl(C3 a, float k) { return {a.r * k, a.g * k, a.b * k}; }
  static int to8(float v) { int i = (int)(v * 255.0f + 0.5f); return i < 0 ? 0 : (i > 255 ? 255 : i); }
  static void put(uint8_t* o, C3 c) { o[0] = (uint8_t)to8(c.r); o[1] = (uint8_t)to8(c.g); o[2] = (uint8_t)to8(c.b); }
  static float clamp01(float v) { return v < 0 ? 0 : (v > 1 ? 1 : v); }
  static float smooth(float e0, float e1, float x) { float t = clamp01((x - e0) / (e1 - e0)); return t * t * (3 - 2 * t); }

  void buildColours(const gfx::Colorway& cw) {
    const C3 F = {cw.field[0], cw.field[1], cw.field[2]}, D = {cw.deep[0], cw.deep[1], cw.deep[2]};
    const C3 B = {cw.bright[0], cw.bright[1], cw.bright[2]}, Wt = {1, 1, 1};
    const C3 S = mixc(B, Wt, 0.60f);                 // the snow
    // the sky: the field, lit by one soft moon glow. Additive: a deep halo and a small pale heart, so ember's
    // halo stays crimson (a deep-bright mix there would read as brown)
    const C3 Hc = scl(D, 0.80f), Cc = scl(mixc(B, Wt, 0.35f), 0.34f);
    for (int i = 0; i < NG; i++) {
      float d = sqrtf(i * 8.0f + 4.0f);
      float halo = 0.72f * expf(-(d / 30.0f) * (d / 30.0f)) + 0.28f * expf(-d / 24.0f), core = expf(-(d / 11.0f) * (d / 11.0f));
      put(sky[i], {F.r + Hc.r * halo + Cc.r * core, F.g + Hc.g * halo + Cc.g * core, F.b + Hc.b * halo + Cc.b * core});
      blit[i] = (uint8_t)to8(0.9f * clamp01(halo));
    }
    // flake light -> colour: dim light (the far layer, soft edges) leans to the deep tint, full light is the snow
    const C3 Cfar = mixc(D, S, 0.40f);
    for (int a = 0; a < 256; a++) {
      float t = a / 255.0f, e = powf(t, 0.85f);   // light to display value (a little of the panel's gamma: crisp flakes)
      put(snowAdd[a], scl(mixc(Cfar, S, smooth(0.12f, 0.70f, t)), e));
    }
    // the drift: a lit crest (1-2 px), a body that darkens with depth below it, a faint bloom just above it
    // Below the lit snow the body sinks into the deep tone, not a greyed snow colour (that reads as brown in ember),
    // with faint strata parallel to the surface (the layered snow of Hasui's prints).
    const C3 Cr = mixc(S, Wt, 0.30f), Bt = mixc(D, S, 0.42f), Bb = mixc(F, D, 0.35f);
    for (int i = 0; i < NDR; i++) {
      float nd = (i + 0.5f) / 8.0f - 3.0f;   // px below the surface (negative: above it)
      float cov = clamp01(0.5f + nd), bloom = nd < 0 ? 0.13f * expf(nd / 0.9f) : 0.0f;
      dA[i] = (uint8_t)to8(cov + (1.0f - cov) * bloom);
      C3 c = nd < 1.1f ? Cr : mixc(Cr, Bt, smooth(1.1f, 2.4f, nd));
      c = mixc(c, scl(D, 0.80f), smooth(2.0f, 11.0f, nd));
      c = mixc(c, Bb, smooth(10.0f, 36.0f, nd));
      c = scl(c, 1.0f + 0.07f * sinf(nd * 6.2831853f / 6.5f) * smooth(3.0f, 8.0f, nd));
      put(dC[i], c);
    }
  }

  static uint16_t swap16(uint16_t c) { return (uint16_t)((c >> 8) | (c << 8)); }
  uint32_t rnd() { rng ^= rng << 13; rng ^= rng >> 17; rng ^= rng << 5; return rng; }
  int rndi(int n) { return (int)((rnd() >> 8) % (uint32_t)n); }
};

#undef SN_INLINE
