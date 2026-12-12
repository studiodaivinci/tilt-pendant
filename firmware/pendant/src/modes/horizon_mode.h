// Mode "horizon": a level sea at the last minute of dusk inside the stone (design notes, section 1, and
// "Revisions (2026-12-07)": the frame is the pendant's; the star is gravity's).
// The horizon, the sky and the sun are fixed to the pendant, square to its own up (Setup's upX, upY): they never tilt.
// The lean drives the sea: rows of small broken wave caps (arcs, woodblock-style) cover the water and travel across it
// toward the low side (in.gx, in.gy along the horizon), faster the more the wearer leans (soft-saturated, so a +-8 degree
// sway already runs it and a big lean doesn't race), through the water's own inertia (~0.35 s to get going and to
// stop). Running caps lean their light forward and stretch a little; in the sun's path they flare as they pass, so the
// reflection stays put while the water runs through it. A long slanted swell runs with them; a short one keeps rolling
// in toward the viewer, and so do the cap rows, so it's never dead upright. A half-set sun sits on the horizon; below
// it, its reflection completes the circle as a broken column of short glitter dashes (Monet's Impression, Sunrise) that
// ride the current and shimmer faster while the sea runs. Lagoon and violet read as a moonlit night (a pale moon, a few
// faint stars); ember is dusk. A shake is a gust: the glitter widens and brightens, the swells deepen, the caps catch
// more light, then calm returns.
//
// Technique: every pixel is shaded procedurally in world coordinates (u along the horizon from under the sun, v below
// the horizon). Both step linearly in x, so a pixel costs a few fixed-point adds and table lookups (no float, no
// division). The caps are procedural too: rows in perspective (by depth, a table), each row cut into one cap per
// period by a hash of its cell along the water, so a cap is a few multiplies per sea pixel; the current only shifts
// the cells' phase (Q16, wrapping cleanly). The glitter dashes and stars are anti-aliased sprites splatted into an
// 8-bit buffer in step() (which overlaps the SPI send); draw() shades all 25,600 pixels and folds them in.
// Memory: ~54 KB while active (the 25.6 KB glitter buffer, ~29 KB of colour, wave, pack and dome tables).
#pragma once
#include <math.h>
#include <string.h>
#include <stdlib.h>
#include "../mode.h"
#include "../gfx.h"

#define HZ_INLINE inline __attribute__((always_inline))   // the per-pixel helpers, so -O2 doesn't leave calls

class HorizonMode : public anim::Mode {
 public:
  HorizonMode() {
    memset(glit, 0, sizeof glit);
    for (int i = 0; i < PK_N; i++) {   // gfx::pack's arithmetic, one channel at a time
      int v = i - PK_OFF, c5 = v >> 3, c6 = v >> 2;
      c5 = c5 < 0 ? 0 : (c5 > 31 ? 31 : c5); c6 = c6 < 0 ? 0 : (c6 > 63 ? 63 : c6);
      pkR[i] = swap16((uint16_t)(c5 << 11)); pkG[i] = swap16((uint16_t)(c6 << 5)); pkB[i] = swap16((uint16_t)c5);
    }
  }
  const char* name() const override { return "horizon"; }

  void setup(const anim::Setup& s) override {
    dome.setup(s.upX, s.upY, s.rtX, s.rtY);
    const gfx::Colorway& cw = gfx::colorway(s.colorway);
    night = strcmp(cw.name, "ember") != 0;   // lagoon and violet: moonlit night; ember: dusk
    buildTables(cw);
    // the sea is square to the pendant: its "down" is the pendant's own down (away from the cord), not gravity's
    ang = atan2f((float)-s.upX, (float)-s.upY);
    if (!started) {
      rng = 0x9E3779B9u ^ (uint32_t)(s.colorway * 7919 + 1);
      for (int i = 0; i < NDASH; i++) spawn(dash[i], true);
      for (int i = 0; i < NSTAR; i++) {
        Star& st = star[i];
        float a = (i + 0.5f) / NSTAR;
        st.u = (int16_t)((-74.0f + 148.0f * a + 9.0f * (rnd() - 0.5f)) * 16.0f);
        st.h = (int16_t)((34.0f + 54.0f * rnd()) * 16.0f);
        st.b = (uint8_t)(85 + (int)(rnd() * 70.0f) + (i % 4 == 1 ? 80 : 0));
        st.ph = (uint16_t)(rnd() * 65535.0f);
        st.rate = (uint16_t)(65536.0f / 6.2832f * (0.35f + 0.6f * rnd()));   // 0.35-0.95 rad/s
      }
      cloudU[0] = -18 * 256; cloudU[1] = 40 * 256;
      started = true;
    }
    frameGeometry();
  }

  void step(const anim::Input& in) override {
    float dt = in.dt > 0.1f ? 0.1f : (in.dt < 0 ? 0 : in.dt);
    // the current: the lean along the horizon (toward the low side on the screen), soft-saturated so a small lean
    // already runs the sea and a big one doesn't race, through the water's inertia
    float lat = in.gx * uXf + in.gy * uYf;
    float tc = CUR_MAX * tanhf(lat / CUR_SAT);
    cur += (tc - cur) * (1.0f - expf(-dt / CUR_TAU));
    // the gust: rises with the shake in ~0.15 s, calms over ~2.5 s
    if (in.shake > gust) gust += (in.shake - gust) * fminf(1.0f, dt * 7.0f);
    else gust *= expf(-dt / 1.1f);
    if (gust > 1.5f) gust = 1.5f;
    tsec += dt;
    shiftQ += (int32_t)lroundf(cur * dt * 65536.0f);     // cap cells, Q16 periods along the water
    rowQ += (int32_t)lroundf(ROLL * dt * 65536.0f);      // cap rows roll in, Q16 rows
    float run = fabsf(cur) / CUR_MAX;                    // 0..1: how hard the sea is running

    int dtQ = (int)(dt * 65536.0f);
    for (int k = 0; k < 2; k++) {   // the cloud streaks drift along the horizon, wrapping every 256 px
      cloudU[k] += (CLOUD_V[k] * dtQ) >> 16;
      if (cloudU[k] >= 128 * 256) cloudU[k] -= 256 * 256;
    }
    // the long swell runs with the current (its bands slant, so a sideways run plainly shows); the short one rolls
    // in toward the viewer, upright or not
    swP1 = (uint16_t)(swP1 - (int)lroundf(SW_RIDE * cur * dt * 65536.0f));
    swP2 += (uint16_t)((int)(0.14f * 65536.0f) * dtQ >> 16);
    swGain = 256 + (int)(gust * 300.0f);
    crGain = 256 + (int)(gust * 200.0f);
    float sdir = cur / 0.6f; sdir = sdir > 1 ? 1 : (sdir < -1 ? -1 : sdir);
    crDir = (int)(sdir * 0.6f * 256.0f);                 // the caps lean their light toward where they run
    crStreak = 256 + (int)(fabsf(sdir) * 128.0f);        // and they stretch a little, up to 1.5x

    memset(glit, 0, sizeof glit);
    // glitter dashes: they drift toward the viewer and fade in and out (sin^2 over a 2-4 s life)
    int wmul = 256 + (int)(gust * 150.0f), bmul = 256 + (int)(gust * 120.0f), rmul = (int)(gust * 256.0f);
    if (rmul > 256) rmul = 256;
    int lifeK = 256 + (int)(run * 300.0f);                   // the column shimmers faster while the sea runs
    int curQ = (int)(cur * GLIT_RIDE * 4096.0f);             // glints ride the water: Q12 periods/s
    for (int i = 0; i < NDASH; i++) {
      Dash& d = dash[i];
      d.ph += (uint32_t)((((d.rate * lifeK) >> 8) * dtQ) >> 16);
      if (d.ph >= 65536) spawn(d, false);
      d.v += ((1300 + ((d.v * 100) >> 12)) * dtQ) >> 16;   // ~0.32 px/s near the horizon, ~2 px/s near the rim
      int dvi = d.v >> 10; dvi = dvi < 0 ? 0 : (dvi > NV - 1 ? NV - 1 : dvi);
      d.u += (int32_t)(((int64_t)curQ * xpp[dvi] * dtQ) >> 24);   // Q12 px: periods/s x px per period x s
      int s = gfx::isin((uint16_t)(d.ph >> 1));             // 0..16384 over the life
      int env = (s * s) >> 20;                               // sin^2, 0..256
      int pk = (((d.peak * env) >> 8) * bmul) >> 8;
      if (i >= NCALM) pk = (pk * rmul) >> 8;                 // the reserve shows only in a gust
      if (pk < 2) continue;
      splatDash(((d.u >> 4) * wmul) >> 8, d.v >> 4, d.hl, d.ht, pk > 255 ? 255 : pk);
    }
    if (night)   // stars: faint, high up, twinkling slowly
      for (int i = 0; i < NSTAR; i++) {
        Star& st = star[i];
        st.ph += (uint16_t)((st.rate * dtQ) >> 16);
        int b = (st.b * (11 * 16384 + 5 * gfx::isin(st.ph)) / 16) >> 14;   // 0.375..1.0 of its brightness
        splatStar(st.u << 4, -(st.h << 4), b);
      }
  }

  MODE_HOT void draw(uint16_t* fb) override {
    const gfx::RoundMask& m = gfx::mask();
    const int32_t nx = nxQ, ny = nyQ, H = HQ;
    for (int y = 0; y < gfx::W; y++) {
      uint16_t* o = fb + y * gfx::W;
      int L = m.L[y], R = m.R[y];
      if (L > R) { memset(o, 0, gfx::W * 2); continue; }
      for (int x = 0; x < L; x++) o[x] = 0;
      for (int x = R + 1; x < gfx::W; x++) o[x] = 0;
      int32_t qx = 2 * L + 1 - 160, qy = 2 * y + 1 - 160;   // the first pixel's centre from the screen's, half px
      int32_t v = ((qx * nx + qy * ny) >> 1) - H;            // Q16 px below the horizon
      int32_t u = (qx * ny - qy * nx) >> 1;                  // Q16 px along it
      const uint8_t* gl = glit + y * gfx::W;
      // the dome (gfx::Dome::apply), stepped along the row: edge shade by r^2, the highlight's row factor
      int rx = 2 * L - 159, q2 = rx * rx + (2 * y - 159) * (2 * y - 159), hy = dome.hly[y] * 26;
      const uint8_t* bay = gfx::BAYER[y & 3];
      const uint16_t *pr = pkR + PK_OFF, *pg = pkG + PK_OFF, *pb = pkB + PK_OFF;
      for (int x = L; x <= R; x++, v += nx, u += ny, q2 += 4 * rx + 4, rx += 2) {
        int vq = v >> 8, uq = u >> 8;                        // Q8 px
        int r, g, b;
        if (vq < -128) skyPx(uq, -vq, gl[x], r, g, b);
        else if (vq > 128) seaPx(uq, vq, gl[x], r, g, b);
        else {   // the horizon crosses this pixel: blend sky and sea by coverage
          int r2, g2, b2, cov = 128 - vq;                    // sky share, 0..256
          skyPx(uq, vq < 0 ? -vq : 0, 0, r, g, b);
          seaPx(uq, vq > 0 ? vq : 0, gl[x], r2, g2, b2);
          r = r2 + (((r - r2) * cov) >> 8); g = g2 + (((g - g2) * cov) >> 8); b = b2 + (((b - b2) * cov) >> 8);
        }
        int qv = q2 >> 4, sh = dome.vig[qv > 1600 ? 1600 : qv], hl = (dome.hlx[x] * hy) >> 16;
        int d = bay[x & 3], d1 = d >> 1;   // gfx::pack, as three table lookups (same result, already byte-swapped)
        o[x] = pr[((r * sh) >> 8) + hl + d1] | pg[((g * sh) >> 8) + hl + (d >> 2)] | pb[((b * sh) >> 8) + hl + d1];
      }
    }
  }

 private:
  static const int NV = 400;      // depth tables: 1/4 px steps, 0-100 px from the horizon
  static const int NH = 1024;     // halo table: by r^2 / 4 (px), out to r = 64 px
  static const int ND = 900;      // sun disc table: by 4 r^2 (px), out to r = 15 px
  static const int NDASH = 96, NCALM = 72;   // glitter dashes; those past NCALM show only in a gust
  static const int NSTAR = 9;
  // gfx::pack's channels as tables, indexed by value + dither from -PK_OFF: the shaded values stay within about
  // -80..370 (lerps keep 0..255; the swells add at most +-72, the dome's highlight 26, the dither 7)
  static const int PK_OFF = 256, PK_N = 768;
  static const int CLOUD_H0 = 3 * 256, CLOUD_H1 = 22 * 256;   // the cloud band, Q8 px above the horizon
  static constexpr float H0 = 12.0f;    // the horizon, px below the centre (fixed to the pendant)
  // the current, in caps per second along the water (px/s = this x the cap period at that depth, 7-23 px)
  static constexpr float CUR_MAX = 1.25f;  // the ceiling a big lean approaches
  static constexpr float CUR_SAT = 0.18f;  // in g of boosted lean: tanh knee (a +-8 degree sway reaches ~7/8)
  static constexpr float CUR_TAU = 0.35f;   // s: the water's inertia
  static constexpr float ROLL = 0.14f;     // crest rows rolling in toward the viewer, rows per second
  static constexpr float GLIT_RIDE = 0.9f; // glitter dashes drift with this share of the current
  static constexpr float SW_RIDE = 0.31f;  // the long swell's phase per crest period of current (matches its px speed)
  static constexpr float SUN_R = 13.0f;
  static constexpr int CLOUD_V[2] = {256, 190};   // cloud drift, Q8 px/s
  static constexpr int CLOUD_HQ[2] = {(int)(8.5f * 256), 16 * 256};

  struct Dash {
    int32_t u, v;           // centre in world px, Q12: along the horizon from under the sun, and below it
    uint32_t ph;            // life, 0..65536 (born..gone)
    uint16_t rate;          // life per second
    uint16_t hl, ht;        // half length and half thickness, Q8 px
    uint8_t peak;           // brightness 0..255
  };
  struct Star { int16_t u, h; uint8_t b; uint16_t ph, rate; };   // u, h: Q4 px
  struct CloudTab { int8_t c[256]; uint8_t t[256]; };            // centre offset, half thickness, Q4 px

  uint8_t glit[gfx::W * gfx::W];                 // glitter + stars this frame, 0..255
  uint16_t pkR[PK_N], pkG[PK_N], pkB[PK_N];      // RGB565 channel bits, clamped and byte-swapped (gfx::pack)
  uint8_t sky[NV][3], sea[NV][3];                // gradients by height / depth
  uint8_t halo[NH];
  uint8_t discA[ND], discC[ND][3];
  uint8_t washA[NV], swAmp[NV];
  uint16_t invW[NV], swZ1[NV], swZ2[NV];
  int16_t swLat[NV], swLat1[NV];
  uint8_t gauss[128], neckA[24], neckU[128], lineA[12], lineU[128];
  int8_t sinT[256];
  uint8_t glitRGB[256][3];
  int32_t crRow[NV];                             // crest row coordinate by depth, Q16 rows (perspective)
  uint16_t crSp[NV], xsc[NV], xpp[NV];           // px per row (Q8); crest period: Q16 per px, and px (Q8)
  uint8_t crTh[NV], crAmp[NV], crLat[128];       // crest half thickness (Q8 px), strength by depth, across
  int crestC[3], capHot[3];
  uint8_t hotA[NV];                              // how hot the sun's path makes a cap, by depth
  uint8_t moonTex[16][33];                       // the moon's maria, by world px (h, u + 16)
  CloudTab cloud[2];
  int haloC[3], lineC[3], cloudC[3], washC[3], neckC[3], starC[3], swC[3], mariaC[3], cloudOp = 0;
  Dash dash[NDASH];
  Star star[NSTAR];
  gfx::Dome dome;

  float ang = 0, gust = 0, tsec = 0, cur = 0, uXf = 1, uYf = 0;
  int32_t nxQ = 0, nyQ = 65536, HQ = 12 << 16, HQ8 = 12 << 8;   // the sea's down (the pendant's) Q16; horizon offset
  int32_t shiftQ = 0, rowQ = 0;                                 // crest cells and rows, Q16 (they wrap cleanly)
  int crGain = 256, crDir = 0, crStreak = 256;
  int32_t cloudU[2] = {0, 0};                                   // cloud centres, Q8 px along the horizon
  uint16_t swP1 = 0, swP2 = 0;
  int swGain = 256;
  uint32_t rng = 1;
  bool night = false, started = false;

  // ---- per pixel ------------------------------------------------------------------------------------------
  // the sky at (uq, h): Q8 px along the horizon and above it. st: star buffer value
  HZ_INLINE void skyPx(int uq, int h, int st, int& r, int& g, int& b) const {
    int hi = h >> 6; if (hi >= NV) hi = NV - 1;
    r = sky[hi][0]; g = sky[hi][1]; b = sky[hi][2];
    uint32_t uu = (uint32_t)(uq * uq), hh = (uint32_t)(h * h);   // Q16 px^2
    uint32_t qi = ((uu >> 1) + hh) >> 18;                        // the halo is sqrt(2) wider along the horizon
    if (qi < (uint32_t)NH) { int a = halo[qi]; lerp(r, g, b, haloC, a); }
    if (h < 3 * 256) {   // the last light: a 2 px line along the horizon, strongest under the sun
      int au = (uq < 0 ? -uq : uq) >> 8;
      int a = (lineA[h >> 6] * lineU[au > 127 ? 127 : au]) >> 8;
      lerp(r, g, b, lineC, a);
    }
    uint32_t qt = uu + hh;
    if (qt < ((uint32_t)ND << 14)) {
      int di = (int)(qt >> 14), a = discA[di];
      lerp(r, g, b, discC[di], a);
      if (night && a) {   // the moon's maria, bilinear in world px
        int fx = uq + 16 * 256, x0 = fx >> 8, ax = fx & 255, y0 = h >> 8, ay = h & 255;
        if (x0 >= 0 && x0 < 32 && y0 < 15) {
          const uint8_t* t0 = moonTex[y0] + x0;
          const uint8_t* t1 = moonTex[y0 + 1] + x0;
          int top = (t0[0] << 8) + (t0[1] - t0[0]) * ax, bot = (t1[0] << 8) + (t1[1] - t1[0]) * ax;
          int m = ((top << 8) + (bot - top) * ay) >> 16;
          lerp(r, g, b, mariaC, (m * a) >> 8);
        }
      }
    }
    if (h >= CLOUD_H0 && h < CLOUD_H1) clouds(uq, h, r, g, b);
    if (st) lerp(r, g, b, starC, st);
  }

  // the sea at (uq, d): Q8 px along the horizon and below it. gl: glitter buffer value
  HZ_INLINE void seaPx(int uq, int d, int gl, int& r, int& g, int& b) const {
    int di = d >> 6; if (di >= NV) di = NV - 1;
    r = sea[di][0]; g = sea[di][1]; b = sea[di][2];
    int au = uq < 0 ? -uq : uq;
    int wi = (au * invW[di]) >> 16;                     // the sun's soft wash under the column
    if (wi < 128) { int a = (washA[di] * gauss[wi]) >> 8; lerp(r, g, b, washC, a); }
    if (di < 24) {                                      // the bright neck where the sun touches the water
      int ui = au >> 8;
      if (ui < 128) { int a = (neckA[di] * neckU[ui]) >> 8; lerp(r, g, b, neckC, a); }
    }
    int am = swAmp[di], sv = 0;
    if (am) {   // two swell trains: a long one slanting across (it runs with the current), a short one rolling in
      uint16_t p1 = (uint16_t)(swZ1[di] + ((uq * swLat1[di]) >> 8) + swP1);
      uint16_t p2 = (uint16_t)(swZ2[di] - ((uq * swLat[di]) >> 8) + swP2);
      sv = ((sinT[p1 >> 8] * 3 + sinT[p2 >> 8] * 2) * am * swGain) >> 17;   // about +-190 (more in a gust)
      r += (swC[0] * sv) >> 8; g += (swC[1] * sv) >> 8; b += (swC[2] * sv) >> 8;
    }
    int ca = crAmp[di];
    if (ca) {   // the wave caps: rows in perspective, each a train of small arcs that ride the current
      int32_t ph = ((uq * (int32_t)xsc[di]) >> 8) - shiftQ;   // Q16 periods along the water (one cap per period)
      int32_t rc = crRow[di] - rowQ;                           // Q16 rows (they roll in as rowQ grows)
      int fr = (int)(rc & 65535) - 32768;                     // from the row's centre
      int dus = (int)(ph & 65535) - 32768;                    // from the cap's top, mid-cell
      int cs = sinT[((dus >> 8) + 64) & 255];                 // cos of the way along the cap, +-127
      int dv0 = fr - (127 - cs) * 77 + 9800, adv = dv0 < 0 ? -dv0 : dv0;   // the arc: its ends sag 0.3 row
      if ((((adv - 3400) * (int)crSp[di]) >> 16) < crTh[di] + 128) {        // near the arc (each cap shifts +-0.05)
        uint32_t hs = ((uint32_t)((ph >> 16) & 1023) * 0x9E3779B1u) ^ ((uint32_t)((rc >> 16) & 63) * 0x85EBCA77u);
        hs ^= hs >> 15; hs *= 0x2C1B3C6Du; hs ^= hs >> 12;
        int cb = (int)(hs & 255);
        int dv = dv0 - (((int)(hs >> 24) - 128) * 26); dv = dv < 0 ? -dv : dv;
        int cv = crTh[di] + 128 - ((dv * (int)crSp[di]) >> 16);           // across: soft over 1 px (Q8)
        if (cb >= 50 && cv > 0) {                       // ~a fifth of the cells are calm water
          int hl = ((18400 + (int)((hs >> 16) & 255) * 36) * crStreak) >> 8;   // half length 0.28-0.42 period
          int du = dus < 0 ? -dus : dus;
          int cu = (((hl - du) * (int)xpp[di]) >> 16) + 128;             // along: soft over 1 px (Q8)
          if (cu > 0) {
            if (cv > 256) cv = 256;
            if (cu > 256) cu = 256;
            int a = (cv * cu) >> 8;
            a = (a * (150 + ((cs + 127) * 106 >> 8))) >> 8;              // brightest at the top: 0.6-1.0
            int lead = 256 + ((dus * crDir) >> 14);                     // running: a brighter leading side
            a = (a * (lead < 0 ? 0 : lead)) >> 8;
            a = (a * (160 + (((cb - 50) * 96) >> 8))) >> 8;              // each cap its own brightness, 0.6-1.0
            a = (a * ca) >> 8;
            a = (a * crLat[au >> 8 > 127 ? 127 : au >> 8]) >> 8;       // dimmer away from the sun's side of the sky
            a = (a * (crGain + (sv >> 1))) >> 8;                       // brighter on the swells' tops and in a gust
            if (a > 0) {   // in the sun's path a cap catches the sun itself: it flares as it runs through
              int hot = wi < 128 ? (gauss[wi] * hotA[di]) >> 8 : 0;
              a += (a * hot) >> 9;
              if (a > 256) a = 256;
              int cc[3] = {crestC[0] + (((capHot[0] - crestC[0]) * hot) >> 8), crestC[1] + (((capHot[1] - crestC[1]) * hot) >> 8),
                           crestC[2] + (((capHot[2] - crestC[2]) * hot) >> 8)};
              lerp(r, g, b, cc, a);
            }
          }
        }
      }
    }
    if (gl) lerp(r, g, b, glitRGB[gl], gl);
  }

  HZ_INLINE void clouds(int uq, int h, int& r, int& g, int& b) const {
    for (int k = 0; k < 2; k++) {
      int rel = uq - cloudU[k];                         // Q8 px from the streak's centre
      int i = ((rel >> 8) + 128) & 255, j = (i + 1) & 255, f = rel & 255;
      const CloudTab& T = cloud[k];
      int th = T.t[i] + (((T.t[j] - T.t[i]) * f) >> 8);  // half thickness, Q4 px
      if (th <= 0) continue;
      int c = T.c[i] + (((T.c[j] - T.c[i]) * f) >> 8);  // centre offset, Q4 px
      int dist = h - CLOUD_HQ[k] - (c << 4); if (dist < 0) dist = -dist;
      int a = ((th << 4) + 256 - dist) >> 1;            // soft over 2 px
      if (a <= 0) continue;
      if (a > 256) a = 256;
      if (th < 16) a = (a * th) >> 4;                   // the thin ends fade out
      lerp(r, g, b, cloudC, (a * cloudOp) >> 8);
    }
  }

  template <class C> static HZ_INLINE void lerp(int& r, int& g, int& b, const C& c, int a) {
    r += ((c[0] - r) * a) >> 8; g += ((c[1] - g) * a) >> 8; b += ((c[2] - b) * a) >> 8;
  }

  // ---- sprites --------------------------------------------------------------------------------------------
  // one glitter dash at world (uc, vc), Q8 px, half length hl and half thickness ht (Q8): anti-aliased across,
  // soft over 2 px at the ends, added into glit
  void splatDash(int32_t uc, int32_t vc, int hl, int ht, int peak) {
    const int32_t nx = nxQ, ny = nyQ;
    int32_t sx = 80 * 256 + (int32_t)(((int64_t)uc * ny + (int64_t)(vc + HQ8) * nx) >> 16);
    int32_t sy = 80 * 256 + (int32_t)(((int64_t)(vc + HQ8) * ny - (int64_t)uc * nx) >> 16);
    int A = hl + 256, B = ht + 256, anx = nx < 0 ? -nx : nx, any = ny < 0 ? -ny : ny;
    int ex = (int)(((int64_t)A * any + (int64_t)B * anx) >> 16), ey = (int)(((int64_t)A * anx + (int64_t)B * any) >> 16);
    int x0 = (sx - ex) >> 8, x1 = (sx + ex) >> 8, y0 = (sy - ey) >> 8, y1 = (sy + ey) >> 8;
    x0 = x0 < 0 ? 0 : x0; y0 = y0 < 0 ? 0 : y0; x1 = x1 > 159 ? 159 : x1; y1 = y1 > 159 ? 159 : y1;
    int nx8 = nx >> 8, ny8 = ny >> 8;
    for (int y = y0; y <= y1; y++) {
      int dx = (x0 << 8) + 128 - sx, dy = (y << 8) + 128 - sy;
      int du = (dx * ny8 - dy * nx8) >> 8, dv = (dx * nx8 + dy * ny8) >> 8;
      uint8_t* o = glit + y * gfx::W;
      for (int x = x0; x <= x1; x++, du += ny8, dv += nx8) {
        int ca = (hl + 256 - (du < 0 ? -du : du)) >> 1;
        if (ca <= 0) continue;
        int cb = ht + 128 - (dv < 0 ? -dv : dv);
        if (cb <= 0) continue;
        ca = ca > 256 ? 256 : ca;
        cb = cb > 256 ? 256 : cb;
        int s = o[x] + ((peak * ca * cb) >> 16);
        o[x] = (uint8_t)(s > 255 ? 255 : s);
      }
    }
  }

  // a star at world (uc, vc), Q8 px: one pixel, bilinear (sub-pixel)
  void splatStar(int32_t uc, int32_t vc, int bright) {
    int32_t sx = 80 * 256 + (int32_t)(((int64_t)uc * nyQ + (int64_t)(vc + HQ8) * nxQ) >> 16) - 128;
    int32_t sy = 80 * 256 + (int32_t)(((int64_t)(vc + HQ8) * nyQ - (int64_t)uc * nxQ) >> 16) - 128;
    int x0 = sx >> 8, y0 = sy >> 8, fx = sx & 255, fy = sy & 255;
    if (x0 < 0 || y0 < 0 || x0 > 158 || y0 > 158) return;
    int w[4] = {(256 - fx) * (256 - fy), fx * (256 - fy), (256 - fx) * fy, fx * fy};
    int idx[4] = {y0 * gfx::W + x0, y0 * gfx::W + x0 + 1, (y0 + 1) * gfx::W + x0, (y0 + 1) * gfx::W + x0 + 1};
    for (int k = 0; k < 4; k++) { int s = glit[idx[k]] + ((bright * w[k]) >> 16); glit[idx[k]] = (uint8_t)(s > 255 ? 255 : s); }
  }

  // ---- per frame ------------------------------------------------------------------------------------------
  void frameGeometry() {
    nxQ = (int32_t)lroundf(sinf(ang) * 65536.0f);
    nyQ = (int32_t)lroundf(cosf(ang) * 65536.0f);
    uXf = cosf(ang); uYf = -sinf(ang);   // along the horizon on the screen (u grows this way)
    HQ = (int32_t)lroundf(H0 * 65536.0f);
    HQ8 = HQ >> 8;
  }

  static uint16_t swap16(uint16_t c) { return (uint16_t)((c >> 8) | (c << 8)); }

  float rnd() { rng ^= rng << 13; rng ^= rng >> 17; rng ^= rng << 5; return (rng >> 8) * (1.0f / 16777216.0f); }

  // a new glitter dash somewhere in the column (initial: anywhere in its life, so they don't start in step)
  void spawn(Dash& d, bool initial) {
    float f = rnd();
    float v = 1.8f + 64.0f * f * f;                           // denser near the horizon
    float hw = 15.6f + 0.30f * v;                             // half width: 1.2 x the sun at the horizon, widening
    float w = rnd() + rnd() - 1.0f;                           // triangular: sparse at the edges
    float k = v / 66.0f;
    d.v = (int32_t)(v * 4096.0f);
    d.u = (int32_t)(w * hw * 4096.0f);
    d.hl = (uint16_t)((1.5f + 3.5f * k) * (0.7f + 0.6f * rnd()) * 256.0f);   // 3-10 px long, growing toward the viewer
    d.ht = (uint16_t)((0.5f + 0.5f * k) * 256.0f);                           // 1-2 px tall
    d.peak = (uint8_t)fminf(255.0f, (175.0f + 80.0f * rnd()) * (1.0f - 0.6f * w * w) * (1.15f - 0.3f * k));
    d.rate = (uint16_t)(65536.0f / (1.9f + 1.8f * rnd()));
    d.ph = initial ? (uint32_t)(rnd() * 65535.0f) : 0;
  }

  // ---- colour tables (setup only: float is fine here) ----------------------------------------------------
  struct C3 { float r, g, b; };
  static C3 mixc(C3 a, C3 b, float t) { return {a.r + (b.r - a.r) * t, a.g + (b.g - a.g) * t, a.b + (b.b - a.b) * t}; }
  static int to8(float v) { int i = (int)(v * 255.0f + 0.5f); return i < 0 ? 0 : (i > 255 ? 255 : i); }
  static void put(uint8_t* o, C3 c) { o[0] = (uint8_t)to8(c.r); o[1] = (uint8_t)to8(c.g); o[2] = (uint8_t)to8(c.b); }
  static void put(int* o, C3 c) { o[0] = to8(c.r); o[1] = to8(c.g); o[2] = to8(c.b); }
  static float clamp01(float v) { return v < 0 ? 0 : (v > 1 ? 1 : v); }
  static float smooth(float e0, float e1, float x) { float t = clamp01((x - e0) / (e1 - e0)); return t * t * (3 - 2 * t); }

  void buildTables(const gfx::Colorway& cw) {
    const C3 F = {cw.field[0], cw.field[1], cw.field[2]}, D = {cw.deep[0], cw.deep[1], cw.deep[2]};
    const C3 B = {cw.bright[0], cw.bright[1], cw.bright[2]}, Wt = {1, 1, 1};
    const bool n = night;
    // the sky: the field at the top, a deep band, the glow hugging the horizon. Ember keeps its mid tones crimson
    // (dark orange reads as brown) and lets the orange in only near the horizon.
    C3 G = n ? mixc(D, B, 0.30f) : mixc(D, B, 0.72f);
    C3 Dm = n ? mixc(F, D, 0.80f) : mixc(D, B, 0.10f);
    float L1 = n ? 34.0f : 36.0f, L2 = n ? 8.0f : 6.5f;
    for (int i = 0; i < NV; i++) {
      float h = (i + 0.5f) * 0.25f, e1 = expf(-h / L1), e2 = expf(-h / L2);
      put(sky[i], {F.r + (Dm.r - F.r) * e1 + (G.r - Dm.r) * e2, F.g + (Dm.g - F.g) * e1 + (G.g - Dm.g) * e2,
                   F.b + (Dm.b - F.b) * e1 + (G.b - Dm.b) * e2});
    }
    // the sea: darker than the sky, catching the sky's deep band near the horizon (the warm light is the wash's)
    C3 S = n ? mixc(F, D, 0.42f) : mixc(F, D, 0.36f), Sh = n ? mixc(S, G, 0.40f) : mixc(S, mixc(D, G, 0.25f), 0.65f);
    for (int i = 0; i < NV; i++) put(sea[i], mixc(S, Sh, expf(-(i + 0.5f) * 0.25f / 8.0f)));
    // the halo, sky only, by r^2 / 4: tight, so the disc keeps its edge
    put(haloC, n ? mixc(B, Wt, 0.25f) : mixc(B, Wt, 0.10f));
    float A1 = n ? 0.26f : 0.30f, R1 = 11.0f, A2 = n ? 0.16f : 0.26f, R2 = n ? 17.0f : 28.0f;
    for (int i = 0; i < NH; i++) {
      float r = 2.0f * sqrtf(i + 0.5f);
      float a = (A1 * expf(-(r / R1) * (r / R1)) + A2 * expf(-r / R2)) * smooth(64.0f, 44.0f, r);
      halo[i] = (uint8_t)to8(a);
    }
    // the sun (or moon) disc, by 4 r^2: anti-aliased edge; the sun is saturated at its rim and hot at its heart
    C3 core = n ? mixc(B, Wt, 0.80f) : mixc(B, Wt, 0.50f), edge = n ? mixc(B, Wt, 0.66f) : mixc(B, Wt, 0.04f);
    for (int i = 0; i < ND; i++) {
      float r = sqrtf((i + 0.5f) * 0.25f), w = clamp01(1.0f - (r / SUN_R) * (r / SUN_R));
      discA[i] = (uint8_t)to8(clamp01(SUN_R + 0.5f - r));
      put(discC[i], mixc(edge, core, n ? sqrtf(w) : powf(w, 1.3f)));
    }
    // the moon's maria: a few soft grey patches, in world px (u + 16, h)
    for (int y = 0; y < 16; y++)
      for (int x = 0; x < 33; x++) {
        float u = x - 16.0f, h = (float)y, a = 0;
        const float M[5][4] = {{-5.0f, 6.5f, 4.2f, 0.30f}, {3.5f, 9.0f, 3.4f, 0.24f}, {6.5f, 3.5f, 2.8f, 0.20f},
                               {-1.0f, 2.5f, 2.6f, 0.14f}, {-8.5f, 2.0f, 2.0f, 0.12f}};
        for (auto& p : M) a += p[3] * expf(-((u - p[0]) * (u - p[0]) + (h - p[1]) * (h - p[1])) / (p[2] * p[2]));
        moonTex[y][x] = (uint8_t)to8(n ? fminf(a, 0.4f) : 0.0f);
      }
    C3 mc = mixc(B, Wt, 0.55f);
    put(mariaC, {mc.r * 0.70f, mc.g * 0.70f, mc.b * 0.70f});
    // the last light along the horizon: 2 px, anti-aliased, strongest under the sun
    put(lineC, n ? mixc(B, Wt, 0.45f) : mixc(B, Wt, 0.30f));
    for (int i = 0; i < 12; i++) lineA[i] = (uint8_t)to8(clamp01(2.5f - (i + 0.5f) * 0.25f) * (n ? 0.55f : 0.80f));
    for (int i = 0; i < 128; i++) lineU[i] = (uint8_t)to8(0.22f + 0.78f * expf(-(i / 40.0f) * (i / 40.0f)));
    // two long thin cloud streaks in the glow
    put(cloudC, n ? mixc(F, D, 0.30f) : mixc(F, D, 0.62f));
    cloudOp = n ? 140 : 180;
    for (int k = 0; k < 2; k++) {   // long spindles, thickest a little off centre, with a slow sag
      float halfLen = k ? 52.0f : 72.0f, tmax = k ? 0.75f : 1.05f;
      for (int i = 0; i < 256; i++) {
        float x = i - 128.0f, xs = x / halfLen + (k ? 0.15f : -0.2f) * (1.0f - (x / halfLen) * (x / halfLen));
        float e = 1.0f - xs * xs;
        e = e > 0 ? e * e * (1.6f - 0.6f * e) : 0;
        float wisp = 0.88f + 0.12f * sinf(x * 6.2832f / 41.0f + 1.7f * k);
        cloud[k].t[i] = (uint8_t)(tmax * e * wisp * 16.0f + 0.5f);
        cloud[k].c[i] = (int8_t)lroundf((0.45f * sinf(x * 6.2832f / 95.0f + 2.1f * k) + 0.30f * x / halfLen) * 16.0f);
      }
    }
    // the sea's wash under the sun, the neck, the swells
    put(washC, n ? mixc(D, B, 0.50f) : mixc(D, B, 0.65f));
    put(neckC, n ? mixc(B, Wt, 0.55f) : mixc(B, Wt, 0.35f));
    put(swC, mixc({0, 0, 0}, G, 0.18f));
    float aw = n ? 0.28f : 0.36f;
    for (int i = 0; i < NV; i++) {
      float d = (i + 0.5f) * 0.25f, w = 13.0f + 0.30f * d;
      invW[i] = (uint16_t)(8192.0f / w);
      washA[i] = (uint8_t)to8(aw * expf(-d / 30.0f) * (1.0f - expf(-d / 2.0f)));
      const float K1 = 220.0f, K2 = 290.0f, V0 = 3.0f, KA = 0.45f, KA1 = 1.2f;   // KA1: slants the long swell ~20 deg
      float z1 = K1 / (d + V0), z2 = K2 / (d + V0);
      swZ1[i] = (uint16_t)((z1 - floorf(z1)) * 65535.0f);
      swZ2[i] = (uint16_t)((z2 - floorf(z2)) * 65535.0f);
      swLat[i] = (int16_t)(KA / (d + V0) * 65536.0f);
      swLat1[i] = (int16_t)(KA1 / (d + V0) * 65536.0f);
      float spacing = (d + V0) * (d + V0) / K2;            // px per cycle of the denser train
      swAmp[i] = (uint8_t)to8(0.45f * smooth(2.5f, 7.0f, spacing));
    }
    for (int i = 0; i < 128; i++) gauss[i] = (uint8_t)to8(expf(-(i / 32.0f) * (i / 32.0f) * 1.3f));
    for (int i = 0; i < 24; i++) neckA[i] = (uint8_t)to8(0.85f * expf(-(i + 0.5f) * 0.25f / 1.3f));
    for (int i = 0; i < 128; i++) { float x = i / 14.0f; neckU[i] = (uint8_t)to8(expf(-x * x * x * x)); }
    for (int i = 0; i < 256; i++) sinT[i] = (int8_t)lroundf(127.0f * sinf(i * 6.2832f / 256.0f));
    for (int i = 0; i < 256; i++) {
      float k = i / 255.0f;
      put(glitRGB[i], n ? mixc(B, Wt, 0.45f + 0.30f * k * k) : mixc(B, Wt, 0.12f + 0.30f * k * k));
    }
    put(starC, mixc(B, Wt, 0.70f));
    // the wave caps: rows in perspective (spacing 2.4 px at the horizon to ~11 px at the rim), one small arc per
    // period of 7-23 px along a row; faded in near the horizon, thin far away, ~2 px near; they catch the glow
    C3 Cc = n ? mixc(mixc(F, D, 0.5f), mixc(G, B, 0.3f), 0.75f) : mixc(mixc(F, D, 0.4f), G, 0.75f);
    float cg = 0.85f;
    put(crestC, Cc);
    put(capHot, n ? mixc(B, Wt, 0.40f) : mixc(B, Wt, 0.15f));
    for (int i = 0; i < NV; i++) {
      float d = (i + 0.5f) * 0.25f, sp = 2.4f + 0.13f * d, P = 7.0f + 0.24f * d;
      crRow[i] = (int32_t)lroundf(logf(sp / 2.4f) / 0.13f * 65536.0f);
      crSp[i] = (uint16_t)lroundf(sp * 256.0f);
      xsc[i] = (uint16_t)lroundf(65536.0f / P);
      xpp[i] = (uint16_t)lroundf(P * 256.0f);
      crTh[i] = (uint8_t)lroundf((0.45f + 0.011f * d) * 256.0f);
      crAmp[i] = (uint8_t)to8(cg * smooth(1.5f, 11.0f, d) * (0.70f + 0.30f * smooth(10.0f, 50.0f, d)));
      hotA[i] = (uint8_t)to8((n ? 0.75f : 0.85f) * (0.55f + 0.45f * expf(-d / 40.0f)));
    }
    for (int i = 0; i < 128; i++) crLat[i] = (uint8_t)to8(0.70f + 0.30f * expf(-(i / 50.0f) * (i / 50.0f)));
  }
};

#undef HZ_INLINE
