// Mode "ferro": a pool of ferrofluid over a hidden magnet that slowly breathes (design notes, batch 3, section
// 28). The black liquid rises into a hexagonal crown of spikes and sinks back on a ~12 s cycle; a lean rolls the pool
// downhill in its shallow bowl, and every glint slides over its spike, because the light stays fixed in the world while
// the liquid moves.
//
// Technique: the pool is a height field shaded per pixel, seen from above: a flat black top and a soft meniscus down
// to the plate (radius 44 px); its centre is a damped mass in a bowl, rolled sideways by the lean (~20 px for +-8 deg).
// Spikes sit on a hex lattice (12.5 px) anchored to the pool: 37 springs whose height follows the magnet's strength x
// the field at the base (strongest at the screen centre, where the magnet is) x the pool's depth there, so the crown
// is tallest at the centre and the far spikes shrink when the pool slides off-centre. Each spike is drawn back to
// front as a straight cone in three-quarter view (a base half-ellipse and flanks tapering to the tip, leaning toward
// the magnet): black, a thin highlight line up the flank facing a low light fixed in the world (up and to the left),
// and a glint at the tip; the meniscus shows only a soft reflection on its lit side. A shake sets the springs
// wobbling. Floats: the pool, the magnet and the 37 springs per frame (~600 ops); per pixel, integers and tables.
// Memory: ~17 KB, one block.
#pragma once
#include <math.h>
#include <string.h>
#include "../mode.h"
#include "../gfx.h"

class FerroMode : public anim::Mode {
 public:
  FerroMode() {
    for (int i = 0; i < PK_N; i++) {
      int c5 = i >> 3, c6 = i >> 2;
      if (c5 > 31) c5 = 31;
      if (c6 > 63) c6 = 63;
      pkR[i] = sw((uint16_t)(c5 << 11)); pkG[i] = sw((uint16_t)(c6 << 5)); pkB[i] = sw((uint16_t)c5);
    }
    // the pool by u^2 = (d / R)^2 in Q10: a flat top, then a soft meniscus down to the plate over the last 14 px
    for (int u = 0; u < 1100; u++) {
      float d = sqrtf(u / 1024.0f) * PR, e0 = PR - 14.0f, t = (d - e0) / 14.0f;
      float h = PH * (1.0f - smooth(e0, (float)PR, d));
      float dhdd = (t > 0 && t < 1) ? PH * 6.0f * t * (1.0f - t) / 14.0f : 0.0f;   // -dh/dd
      poolG[u] = (int16_t)(d > 0.5f ? -dhdd / d * 4096.0f : 0.0f);   // uphill: inward
      poolA[u] = (uint8_t)(255.0f * smooth(0.0f, 0.45f, h / PH));      // the liquid thins into the plate
      float sh = expf(-(d - PR + 3.0f) * (d - PR + 3.0f) / 18.0f);      // a faint contact shadow
      plateS[u] = (uint8_t)(255.0f * (1.0f - 0.35f * sh));
    }
    // a spike: a straight cone (slope SL) with a rounded tip; by d^2 (Q4 px^2): d (Q4 px) and 1 / sqrt(d^2 + e^2) (Q12)
    for (int q = 0; q < NSD; q++) {
      float d = sqrtf(q / 16.0f);
      sqrtT[q] = (uint8_t)(d * 16.0f > 255 ? 255 : d * 16.0f);
      invdT[q] = (uint16_t)(4096.0f / sqrtf(d * d + 0.45f * 0.45f));
    }
    for (int g = 0; g < 1024; g++) {   // 1 / sqrt(1 + G^2) by G^2 in Q4 (G up to 8), Q12
      float G2 = g / 16.0f;
      invL[g] = (uint16_t)(4096.0f / sqrtf(1.0f + G2));
    }
    for (int c = 0; c < 257; c++) {
      float x = c / 256.0f;
      glintT[c] = (uint8_t)(255.0f * smooth(0.972f, 1.0f, x));              // the tip's glint
      float mn = smooth(0.86f, 1.0f, x); menT[c] = (uint8_t)(220.0f * mn * mn);
    }
    for (int e = 0; e < 257; e++) { float x = e / 256.0f; envT[e] = (uint8_t)(255.0f * smooth(0.30f, 1.0f, x)); }
    // a spike seen in three-quarter view: the highlight line by (t - t_light) in Q8 (+256), 1 / half-width (Q4 px)
    for (int i = 0; i < 512; i++) { float d = (i - 256) / 256.0f / 0.23f; lineT[i] = (uint8_t)(255.0f * expf(-d * d)); }
    for (int w = 1; w < 128; w++) rcpT[w] = (uint16_t)(65535 / w);
    rcpT[0] = 65535;
    // the lattice: axial (i, j) within 3 rings
    nsp = 0;
    for (int k = 0; k < 49; k++) sidx[k] = -1;
    for (int j = -3; j <= 3; j++)
      for (int i = -3; i <= 3; i++) {
        int s = -i - j;
        if (i < -3 || i > 3 || s < -3 || s > 3) continue;
        float ox = SPC * (i + 0.5f * j), oy = SPC * 0.8660254f * j;
        spOX[nsp] = ox; spOY[nsp] = oy;
        float d = sqrtf(ox * ox + oy * oy) / PR;
        spThick[nsp] = 1.0f - smooth(0.50f, 0.92f, d);
        spH[nsp] = 0; spV[nsp] = 0;
        sidx[(j + 3) * 7 + (i + 3)] = (int8_t)nsp;
        nsp++;
      }
  }
  const char* name() const override { return "ferro"; }

  void setup(const anim::Setup& s) override {
    dome.setup(s.upX, s.upY, s.rtX, s.rtY);
    restX = (float)-s.upX; restY = (float)-s.upY; upX = s.upX; upY = s.upY;
    buildColours(s.colorway);
    if (!started) {
      float m = sqrtf(s.downX * s.downX + s.downY * s.downY);
      gdx = m > 0.3f ? s.downX / m : restX; gdy = m > 0.3f ? s.downY / m : restY;
      ldx = gdx; ldy = gdy;
      poolEq(gdx, gdy, cx, cy);
      tm = 3.0f;   // the start of the hold: the crown is up at the first frame
      float st = strength(tm);
      for (int k = 0; k < nsp; k++) spH[k] = target(k, st);
      started = true;
    }
    perFrame();
  }

  void step(const anim::Input& in) override {
    float dt = in.dt > 0.1f ? 0.1f : (in.dt < 0.005f ? 0.005f : in.dt);
    float m = sqrtf(in.gx * in.gx + in.gy * in.gy), wgt = smooth(0.25f, 0.6f, m);
    float dx = m > 1e-3f ? in.gx / m : restX, dy = m > 1e-3f ? in.gy / m : restY;
    dx = restX + (dx - restX) * wgt; dy = restY + (dy - restY) * wgt;
    float dm = sqrtf(dx * dx + dy * dy); if (dm < 1e-3f) { dx = restX; dy = restY; dm = 1; }
    gdx = dx / dm; gdy = dy / dm;
    float kl = 1.0f - expf(-dt / 0.45f);   // the light and the bowl follow a calmer down: the hand's tremor doesn't shimmer
    ldx += (gdx - ldx) * kl; ldy += (gdy - ldy) * kl;
    tm += dt;
    // the pool: a damped mass in a shallow bowl
    float ex, ey; poolEq(ldx, ldy, ex, ey);
    const float w = 6.2831853f / 1.7f, z = 0.55f;
    vx += (w * w * (ex - cx) - 2 * z * w * vx) * dt; vy += (w * w * (ey - cy) - 2 * z * w * vy) * dt;
    cx += vx * dt; cy += vy * dt;
    // the spikes: damped springs toward the field; a shake knocks them
    float st = strength(tm);
    const float ws = 6.2831853f / 1.1f, zs = 0.28f;
    float kick = in.shake > 0.2f ? (in.shake - 0.2f) * 60.0f : 0.0f;
    for (int k = 0; k < nsp; k++) {
      float tgt = target(k, st);
      spV[k] += (ws * ws * (tgt - spH[k]) - 2 * zs * ws * spV[k]) * dt;
      if (kick > 0) { rng = rng * 1664525u + 1013904223u; spV[k] += kick * (((rng >> 16) & 255) / 128.0f - 1.0f) * dt * 24.0f * 0.1f; }
      spH[k] += spV[k] * dt;
      if (spH[k] < 0) { spH[k] = 0; spV[k] = 0; }
    }
    perFrame();
  }

  void draw(uint16_t* fb) override {
    const gfx::RoundMask& msk = gfx::mask();
    const int32_t pcx = cxq, pcy = cyq;
    const int x0 = (pcx >> 8) + 80 - PR - 6, x1 = (pcx >> 8) + 80 + PR + 6;
    const int y0 = (pcy >> 8) + 80 - PR - 6, y1 = (pcy >> 8) + 80 + PR + 6;
    for (int y = 0; y < gfx::W; y++) {
      uint16_t* o = fb + y * gfx::W;
      int L = msk.L[y], R = msk.R[y];
      if (L > R) { memset(o, 0, gfx::W * 2); continue; }
      for (int x = 0; x < L; x++) o[x] = 0;
      for (int x = R + 1; x < gfx::W; x++) o[x] = 0;
      int ry = 2 * y - 159, hy = dome.hly[y] * 26;
      const uint8_t* bay = gfx::BAYER[y & 3];
      bool inBox = y >= y0 && y <= y1;
      int qy = ((y - 80) << 8) + 128 - pcy;
      for (int x = L; x <= R; x++) {
        int rx = 2 * x - 159;
        int r = plR, g = plG, b = plB;
        if (inBox && x >= x0 && x <= x1) {
          int qx = ((x - 80) << 8) + 128 - pcx;
          int d2 = (qx * qx + qy * qy) >> 8;   // Q8 px^2
          int u2 = (d2 * iR2) >> 16;          // Q10 of R^2
          if (u2 < 1100) {
            int ps = plateS[u2];
            r = (r * ps) >> 8; g = (g * ps) >> 8; b = (b * ps) >> 8;
            int a = poolA[u2];
            if (a) {
              int pg = poolG[u2];
              int Gx = (qx * pg) >> 12, Gy = (qy * pg) >> 12;   // Q8 slope
              int g2 = (Gx * Gx + Gy * Gy) >> 12; if (g2 > 1023) g2 = 1023;   // Q4 of G^2
              int il = invL[g2];                                              // Q12
              int nh = ((-Gx * Hx - Gy * Hy) >> 8) + Hz;                      // Q14 x |n|
              nh = (nh * il) >> 12; nh = nh < 0 ? 0 : (nh >> 6); if (nh > 256) nh = 256;
              int il2 = (il * il) >> 12;
              int ru = ((-(Gx * Ux + Gy * Uy)) >> 13) * il2 >> 12;            // R . up = -2 (G . up) / |n|^2, Q8
              int ev = ru < 0 ? 0 : (ru > 256 ? 256 : ru), evd = ru > 0 ? 0 : (-ru > 256 ? 256 : -ru);
              (void)evd;
              int gl = 0, sn = menT[nh], en = envT[ev];   // the meniscus: a soft reflection on its lit side
              int fr = bdR + ((enR * en + shR * sn) >> 8) + ((glR * gl) >> 8);
              int fg = bdG + ((enG * en + shG * sn) >> 8) + ((glG * gl) >> 8);
              int fbb = bdB + ((enB * en + shB * sn) >> 8) + ((glB * gl) >> 8);
              r += ((fr - r) * a) >> 8; g += ((fg - g) * a) >> 8; b += ((fbb - b) * a) >> 8;
            }
          }
        }
        int q = (rx * rx + ry * ry) >> 4; if (q > 1600) q = 1600;
        int hl = (dome.hlx[x] * hy) >> 16, sh = dome.vig[q];
        r = ((r * sh) >> 8) + hl; g = ((g * sh) >> 8) + hl; b = ((b * sh) >> 8) + hl;
        if (r > 470) r = 470; if (g > 470) g = 470; if (b > 470) b = 470;
        int d = bay[x & 3], d1 = d >> 1;
        o[x] = pkR[r + d1] | pkG[g + (d >> 2)] | pkB[b + d1];
      }
    }
    spikes(fb);
  }

 private:
  static const int PK_N = 520, NSP = 37, NSD = 640;
  static const int PR = 44;                        // pool radius (where the meniscus meets the plate), px
  static constexpr float PH = 7.0f;                // pool depth on its flat top, px
  static constexpr float SPC = 12.5f;              // spike spacing, px
  static constexpr float SL = 2.14f;               // a spike's flank slope (65 degrees)
  static const int SLQ = 548;                      // SL in Q8
  static constexpr float HMAX = 13.6f;             // a spike's height at full field, px (base radius 6.4 px)
  static constexpr float FSIG = 20.0f;
  static constexpr float KH = 1.6f;               // three-quarter view: a spike's height shows as this many px per px             // the magnet's field: gaussian sigma, px
  static const int iR2 = 65536 * 4 / (PR * PR);    // d^2 (Q8) -> u^2 (Q10)
  static const int IJ = (int)(65536.0 * 256.0 / (SPC * 0.8660254 * 256.0) * 1.0);   // qy (Q8 px) -> j (Q8)
  static const int II = (int)(65536.0 / SPC);                                          // qx (Q8 px) -> i (Q8)

  int16_t poolG[1100]; uint8_t poolA[1100], plateS[1100];
  uint8_t sqrtT[NSD]; uint16_t invdT[NSD];
  uint16_t invL[1024];
  uint8_t glintT[257], menT[257], envT[257], lineT[512]; uint16_t rcpT[128];
  int8_t sidx[49];
  int nsp = 0;
  float spOX[NSP], spOY[NSP], spThick[NSP], spH[NSP], spV[NSP];
  int32_t sx[NSP], sy[NSP]; int rb16[NSP], rbq[NSP];
  int32_t kBx[NSP], kBy[NSP]; int kAx[NSP], kAy[NSP], kL[NSP], kS[NSP], kB[NSP], kDepth[NSP]; uint8_t kOrd[NSP];
  int tlx = 0, tly = 0;   // the light's direction in the screen plane, Q14
  int upX = 0, upY = -1;   // this frame: cone centres (Q8 px from the pool), base radii (Q4 px, Q4 px^2)
  int32_t cxq = 0, cyq = 0;
  int Hx = 0, Hy = 0, Hz = 16384, Ux = 0, Uy = -16384;
  int flR, flG, flB, plR, plG, plB, bdR, bdG, bdB, enR, enG, enB, shR, shG, shB, glR, glG, glB;
  uint16_t pkR[PK_N], pkG[PK_N], pkB[PK_N];
  gfx::Dome dome;

  float restX = 0, restY = 1, gdx = 0, gdy = 1, ldx = 0, ldy = 1, cx = 0, cy = 0, vx = 0, vy = 0, tm = 0;
  uint32_t rng = 12345;
  bool started = false;

  static uint16_t sw(uint16_t c) { return (uint16_t)((c >> 8) | (c << 8)); }
  static float smooth(float e0, float e1, float x) { float t = (x - e0) / (e1 - e0); t = t < 0 ? 0 : (t > 1 ? 1 : t); return t * t * (3 - 2 * t); }

  // where the pool rests for a given down: rolled sideways, downhill, by the lean away from hanging straight
  void poolEq(float dx, float dy, float& ex, float& ey) const {
    float ax = -restY, ay = restX, a = dx * ax + dy * ay;   // across the rest's down
    ex = 88.0f * a * ax; ey = 88.0f * a * ay;
    float m = sqrtf(ex * ex + ey * ey);
    if (m > 1e-3f) { float lim = 30.0f * tanhf(m / 30.0f); ex *= lim / m; ey *= lim / m; }
  }
  // the magnet's breath, 12 s: rise 3 s, hold 4 s, sink 5 s, a low ebb never quite flat
  static float strength(float t) {
    float p = fmodf(t, 12.0f), s;
    if (p < 3.0f) s = smooth(0.0f, 3.0f, p);
    else if (p < 7.0f) s = 1.0f;
    else s = 1.0f - smooth(7.0f, 12.0f, p);
    return 0.22f + 0.78f * s;
  }
  float target(int k, float st) const {
    float bx = cx + spOX[k], by = cy + spOY[k];
    float f = expf(-(bx * bx + by * by) / (2 * FSIG * FSIG));
    return HMAX * st * f * spThick[k];
  }

  void perFrame() {
    cxq = (int32_t)(cx * 256); cyq = (int32_t)(cy * 256);
    for (int k = 0; k < nsp; k++) {   // each tip leans toward the magnet
      float bx = cx + spOX[k], by = cy + spOY[k], hn = spH[k] / HMAX;
      float lx = -bx * 0.07f * hn, ly = -by * 0.07f * hn, lm = sqrtf(lx * lx + ly * ly);
      if (lm > 3.0f) { lx *= 3.0f / lm; ly *= 3.0f / lm; }
      sx[k] = (int32_t)((spOX[k] + lx) * 256); sy[k] = (int32_t)((spOY[k] + ly) * 256);
      float rb = spH[k] / SL; rb16[k] = (int)(rb * 16); rbq[k] = (int)(rb * rb * 16); if (rbq[k] > NSD) rbq[k] = NSD;
      // in three-quarter view the cone stands toward the pendant's up, its tip leaning toward the magnet
      float tx = upX * spH[k] * KH + lx * 1.6f, ty = upY * spH[k] * KH + ly * 1.6f, tl = sqrtf(tx * tx + ty * ty);
      if (tl < 0.2f) { tx = upX * 0.2f; ty = upY * 0.2f; tl = 0.2f; }
      kAx[k] = (int)(tx / tl * 16384); kAy[k] = (int)(ty / tl * 16384); kL[k] = (int)(tl * 256);
      kS[k] = (int)(rb / tl * 65536); kB[k] = (int)(rb * 256);
      kBx[k] = (int32_t)((cx + spOX[k]) * 256); kBy[k] = (int32_t)((cy + spOY[k]) * 256);
      kDepth[k] = (int)(-(spOX[k] * upX + spOY[k] * upY) * 16);
    }
    // the light, fixed in the world: up and a little toward the dome's 10-11 o'clock, 40 degrees up
    float lm = sqrtf(ldx * ldx + ldy * ldy); if (lm < 1e-3f) lm = 1;
    float ux = -ldx / lm, uy = -ldy / lm;
    float lx = ux * 0.766f + uy * 0.643f, ly = uy * 0.766f - ux * 0.643f;   // up turned 40 deg toward the left
    float el = 0.26f, cl = sqrtf(1 - el * el);   // a low light: lines up the lit flanks, a glint at each tip
    float Lx = lx * cl, Ly = ly * cl, Lz = el;
    float hx = Lx, hy = Ly, hz = Lz + 1.0f, hm = sqrtf(hx * hx + hy * hy + hz * hz);
    Hx = (int)(hx / hm * 16384); Hy = (int)(hy / hm * 16384); Hz = (int)(hz / hm * 16384);
    Ux = (int)(ux * 16384); Uy = (int)(uy * 16384);
    float ll = sqrtf(lx * lx + ly * ly); if (ll < 1e-3f) ll = 1;
    tlx = (int)(lx / ll * 16384); tly = (int)(ly / ll * 16384);
    for (int k = 0; k < nsp; k++) kOrd[k] = (uint8_t)k;   // back (toward up) to front
    for (int a = 1; a < nsp; a++) {
      uint8_t t = kOrd[a]; int b = a - 1;
      while (b >= 0 && kDepth[kOrd[b]] < kDepth[t]) { kOrd[b + 1] = kOrd[b]; b--; }
      kOrd[b + 1] = t;
    }
  }

  // the spikes over the pool, back to front: a cone in three-quarter view (a base half-ellipse and flanks tapering to
  // the tip), black, with a thin highlight line up the flank facing the world-fixed light and a glint at the tip
  void spikes(uint16_t* fb) {
    const gfx::RoundMask& msk = gfx::mask();
    for (int n = 0; n < nsp; n++) {
      int k = kOrd[n];
      if (kB[k] < 128) continue;   // under half a pixel: no spike
      const int ax = kAx[k], ay = kAy[k], nx = -ay, ny = ax, L = kL[k], rb = kB[k], ks = kS[k];
      // the light across this cone (which flank is lit), Q8
      const int tl = -(((tlx * nx + tly * ny) >> 14) * 200) >> 14;
      const int32_t bx = kBx[k], by = kBy[k];
      const int32_t tx = bx + ((ax * L) >> 14), ty = by + ((ay * L) >> 14);
      int x0 = (imin(bx, tx) - rb) >> 8, x1 = (imax(bx, tx) + rb) >> 8, y0 = (imin(by, ty) - rb) >> 8, y1 = (imax(by, ty) + rb) >> 8;
      x0 += 79; x1 += 81; y0 += 79; y1 += 81;
      if (y0 < 0) y0 = 0; if (y1 > 159) y1 = 159;
      for (int y = y0; y <= y1; y++) {
        int Lm = msk.L[y], Rm = msk.R[y];
        int xa = x0 < Lm ? Lm : x0, xb = x1 > Rm ? Rm : x1;
        int ey = ((y - 80) << 8) + 128 - by;
        int ry = 2 * y - 159, hy = dome.hly[y] * 26;
        for (int x = xa; x <= xb; x++) {
          int ex = ((x - 80) << 8) + 128 - bx;
          int v = (ex * ax + ey * ay) >> 14, u = (ex * nx + ey * ny) >> 14;   // Q8 px: along the cone, across
          int w;
          if (v >= 0) { if (v > L + 256) continue; w = rb - (int)(((int64_t)v * ks) >> 16); }
          else { int vv = (-v * 9) >> 2; if (vv >= rb) continue; w = rb - ((vv * vv) / (2 * rb)); }   // the base's near rim
          int au = u < 0 ? -u : u;
          int cov = w - au + 128; if (cov <= 0) continue; if (cov > 256) cov = 256;
          int w16 = w >> 4; if (w16 < 1) w16 = 1; if (w16 > 127) w16 = 127;
          int t = (u * rcpT[w16]) >> 12; if (t > 256) t = 256; if (t < -256) t = -256;   // across the flank, Q8
          int along = v < 0 ? 0 : (v > L ? 256 : (int)(((int64_t)v << 8) / (L + 1)));
          int lk = t - tl + 256; if (lk < 0) lk = 0; if (lk > 511) lk = 511;   // tl reaches +-200: clamp (both ends ~0)
          int li = (lineT[lk] * (130 + ((along * 126) >> 8))) >> 8;
          int ddx = ((x - 80) << 8) + 128 - tx, ddy = ey + by - ty, g2 = (ddx * ddx + ddy * ddy) >> 12;   // Q4 px^2 to the tip
          int gl = g2 < 40 ? 255 - g2 * 6 : 0;
          int rim = t > 0 ? (t * t) >> 10 : 0;   // a faint edge on the shadow flank, so the cone keeps its shape
          int r = bdR + ((shR * li + enR * rim) >> 8) + ((glR * gl) >> 8);
          int g = bdG + ((shG * li + enG * rim) >> 8) + ((glG * gl) >> 8);
          int b = bdB + ((shB * li + enB * rim) >> 8) + ((glB * gl) >> 8);
          int rx = 2 * x - 159, q = (rx * rx + ry * ry) >> 4; if (q > 1600) q = 1600;
          int hl = (dome.hlx[x] * hy) >> 16, sd = dome.vig[q];
          r = ((r * sd) >> 8) + hl; g = ((g * sd) >> 8) + hl; b = ((b * sd) >> 8) + hl;
          uint16_t& px = fb[y * gfx::W + x];
          if (cov < 256) { int pr, pg, pb; gfx::unpack(px, pr, pg, pb); r = pr + (((r - pr) * cov) >> 8); g = pg + (((g - pg) * cov) >> 8); b = pb + (((b - pb) * cov) >> 8); }
          if (r > 470) r = 470; if (g > 470) g = 470; if (b > 470) b = 470;
          if (r < 0) r = 0; if (g < 0) g = 0; if (b < 0) b = 0;
          int d = gfx::BAYER[y & 3][x & 3], d1 = d >> 1;
          px = pkR[r + d1] | pkG[g + (d >> 2)] | pkB[b + d1];
        }
      }
    }
  }
  static inline int imin(int a, int b) { return a < b ? a : b; }
  static inline int imax(int a, int b) { return a > b ? a : b; }

  static int to8(float v) { int i = (int)(v * 255.0f + 0.5f); return i < 0 ? 0 : (i > 255 ? 255 : i); }
  void buildColours(int cwi) {
    const gfx::Colorway& cw = gfx::colorway(cwi);
    const float* F = cw.field; const float* D = cw.deep; const float* B = cw.bright;
    plR = to8(F[0] * 1.0f + D[0] * 0.42f); plG = to8(F[1] * 1.0f + D[1] * 0.42f); plB = to8(F[2] * 1.0f + D[2] * 0.42f);
    bdR = to8(F[0] * 0.10f); bdG = to8(F[1] * 0.10f); bdB = to8(F[2] * 0.10f);                  // the body: black
    enR = to8(B[0] * 0.22f + D[0] * 0.25f); enG = to8(B[1] * 0.22f + D[1] * 0.25f); enB = to8(B[2] * 0.22f + D[2] * 0.25f);
    flR = to8(D[0] * 0.45f + B[0] * 0.03f); flG = to8(D[1] * 0.45f + B[1] * 0.03f); flB = to8(D[2] * 0.45f + B[2] * 0.03f);
    shR = to8(B[0] * 0.80f + 0.06f); shG = to8(B[1] * 0.80f + 0.06f); shB = to8(B[2] * 0.80f + 0.06f);   // the flank lines
    glR = to8(B[0] * 0.5f + 0.55f); glG = to8(B[1] * 0.5f + 0.55f); glB = to8(B[2] * 0.5f + 0.55f);   // glints: toward white
  }
};
