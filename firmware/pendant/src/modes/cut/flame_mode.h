// Mode "flame": one candle flame lives in the stone (design notes, batch 2, section 21). The candle's top,
// its wax pool and the wick belong to the pendant and tilt with it; the flame always points up: its axis is a damped
// spring toward up (it lags a lean by ~0.3 s and its tip whips a little). It breathes with slow, small noise. A shake
// stretches it, splits its tip and gutters it (it dims), and it recovers over ~2 s while a curl of smoke rises.
// A warm halo on the field and the light on the wax follow the flame's brightness. Ember is a real candle, lagoon a
// pale spirit flame, violet an amethyst flame.
//
// Technique: the flame's heat is baked once into a table in flame coordinates (along its axis from the wick, and
// across), with its layers: a dim cooler base with a bright rim, the vapour's dark zone, the luminous body, a
// white-hot core and the outer glow. Per frame, a warp table (two slow travelling sines, more toward the tip, plus
// the bend of the spring's motion), the stretch and the tip split are set; per pixel inside the flame's box the
// pixel steps through flame coordinates (two adds), is warped and looked up. All of it lands in one light value per
// pixel (the baked candle and field, the halo, the flame) that maps to the colourway's ramp under the dome. Integer
// per pixel; a few dozen floats per frame for the spring and the box.
// Memory: ~43 KB (25.6 KB baked candle light, 10.5 KB flame table, tables), one block.
#pragma once
#include <math.h>
#include <string.h>
#include "../mode.h"
#include "../gfx.h"

class FlameMode : public anim::Mode {
 public:
  FlameMode() {
    for (int i = 0; i < PK_N; i++) {
      int c5 = i >> 3, c6 = i >> 2;
      if (c5 > 31) c5 = 31; if (c6 > 63) c6 = 63;
      pkR[i] = sw((uint16_t)(c5 << 11)); pkG[i] = sw((uint16_t)(c6 << 5)); pkB[i] = sw((uint16_t)c5);
    }
    for (int k = 0; k < NHALO; k++) {   // by d^2 / 16 (px)
      float d2 = k * 16.0f;
      halo[k] = (uint8_t)(255.0f * expf(-d2 / (2.0f * 40.0f * 40.0f)) + 0.5f);
    }
    buildFlame();
    for (int i = 0; i < NSMOKE; i++) smoke[i].life = 0;
  }
  const char* name() const override { return "flame"; }

  void setup(const anim::Setup& s) override {
    dome.setup(s.upX, s.upY, s.rtX, s.rtY);
    upX = s.upX; upY = s.upY; rtX = s.rtX; rtY = s.rtY;
    buildRamp(gfx::palette(s.colorway));
    buildCandle();
    // the wick's tip, where the flame stands: 29 px below the centre in the pendant's frame
    ancX = 80.0f - 29.0f * upX; ancY = 80.0f - 29.0f * upY;
    if (!started) {
      phi = atan2f(-s.downX, s.downY); phiV = 0;
      started = true;
    }
  }

  void step(const anim::Input& in) override {
    float dt = in.dt > 0.1f ? 0.1f : (in.dt < 0 ? 0 : in.dt);
    tsec += dt;
    // the axis: a damped spring toward up (period ~1.1 s, damping ~0.45: lags ~0.3 s, overshoots a little)
    float gm2 = in.gx * in.gx + in.gy * in.gy;
    if (gm2 > 0.06f) tgt = atan2f(-in.gx, in.gy);
    const float W0 = 6.2832f / 1.1f, Z = 0.45f;
    float err = tgt - phi;
    while (err > 3.14159f) err -= 6.28318f;
    while (err < -3.14159f) err += 6.28318f;
    phiV += (W0 * W0 * err - 2.0f * Z * W0 * phiV) * dt;
    phi += phiV * dt;
    // the gutter: up with a shake in ~0.1 s, back over ~2 s
    if (in.shake > gut) gut += (in.shake - gut) * fminf(1.0f, dt * 10.0f);
    else gut *= expf(-dt / 0.7f);
    if (gut > 1.2f) gut = 1.2f;
    float g = gut > 1.0f ? 1.0f : gut;
    // the breath: slow and small
    float br = 0.025f * sinf(6.2832f * 0.43f * tsec) + 0.015f * sinf(6.2832f * 0.71f * tsec + 1.3f);
    float dim = (1.0f - 0.62f * g) * (1.0f + br);
    dimQ = (int)(256.0f * dim);
    litQ = (int)(256.0f * (1.0f - 0.45f * g) * (1.0f + 0.6f * br));
    kA = (int)(256.0f / (1.0f + 0.35f * g + 1.2f * br));          // < 256: a taller flame
    kC = (int)(256.0f / (1.0f - 0.3f * g));                      // > 256: a narrower one
    float split = 3.6f * g;
    float amp = 1.4f * (1.0f + 1.0f * g);
    float bend = -phiV * 4.0f;                                   // px at the tip per rad/s: the tip lags the turn
    if (bend > 9.0f) bend = 9.0f; if (bend < -9.0f) bend = -9.0f;
    int ampQ = (int)(amp * 256.0f), bendQ = (int)(bend * 256.0f), splitQ = (int)(split * 256.0f);
    int sp1 = (int)(tsec * 0.9f * 65536.0f) & 0xFFFF, sp2 = (int)(tsec * 1.7f * 65536.0f) & 0xFFFF;
    int sp3 = (int)(tsec * 1.3f * 65536.0f) & 0xFFFF, gQ = (int)(g * 0.8f * 256.0f);
    for (int k = 0; k < NWARP; k++) {   // per px along the axis from 17 px below the wick
      int a = k - A0;                   // px from the wick
      int s = (a + 5) * 256 / 61; if (s < 0) s = 0; if (s > 300) s = 300;   // 0..256 over the flame
      int s15 = (s * isq(s)) >> 8;                                          // s^1.5, Q8
      int w = gfx::isin((uint16_t)(sp1 - a * 950)) + (gfx::isin((uint16_t)(sp2 - a * 1800)) >> 1) +
              ((gfx::isin((uint16_t)(sp3 - a * 2200)) * gQ) >> 8);    // Q14, about +-1.5
      warp[k] = (int16_t)((((w * (ampQ >> 4)) >> 10) * s15 >> 8) + ((bendQ * (s * s >> 8)) >> 8));
      int sm = s < 141 ? 0 : (s > 256 ? 256 : (s - 141) * 256 / 115);
      sm = (sm * sm * (768 - 2 * sm)) >> 16;                               // smoothstep from s = 0.55 to 1
      splitT[k] = (int16_t)((splitQ * sm) >> 8);
    }
    // the flame's box on screen: its rectangle in flame coordinates, turned
    float ux = sinf(phi), uy = -cosf(phi);                        // the flame's up
    sQ = (int)(ux * 256.0f); cQ = (int)(cosf(phi) * 256.0f);
    float aTop = (68.0f + 2.0f) * 256.0f / kA, aBot = -17.0f, cw = 30.0f * 256.0f / kC + amp * 2.5f + fabsf(bend) + split;
    float bx0 = 1e9f, bx1 = -1e9f, by0 = 1e9f, by1 = -1e9f;
    for (int k = 0; k < 4; k++) {
      float a = k < 2 ? aBot : aTop, c = (k & 1) ? cw : -cw;
      float x = ancX + a * ux + c * cosf(phi), y = ancY + a * uy + c * sinf(phi);
      bx0 = fminf(bx0, x); bx1 = fmaxf(bx1, x); by0 = fminf(by0, y); by1 = fmaxf(by1, y);
    }
    boxX0 = clampi((int)bx0, 0, 159); boxX1 = clampi((int)bx1 + 1, 0, 159);
    boxY0 = clampi((int)by0, 0, 159); boxY1 = clampi((int)by1 + 1, 0, 159);
    // the halo sits around the flame's lower third and breathes with it
    haloX = (int)((ancX + 22.0f * ux) * 16.0f); haloY = (int)((ancY + 22.0f * uy) * 16.0f);
    haloA = (int)(46.0f * dim);
    // smoke: a curl from the wick while it gutters
    smokeAcc += (g > 0.18f ? 30.0f * g : 0.0f) * dt;
    while (smokeAcc >= 1.0f) {
      smokeAcc -= 1.0f;
      for (int i = 0; i < NSMOKE; i++)
        if (smoke[i].life <= 0) {
          Smoke& p = smoke[i];
          float tip = 56.0f * 256.0f / kA; p.x = ancX + tip * ux; p.y = ancY + tip * uy; p.age = 0; p.life = 2.2f; p.ph = 2.6f * tsec;
          break;
        }
    }
    for (int i = 0; i < NSMOKE; i++) {
      Smoke& p = smoke[i];
      if (p.life <= 0) continue;
      p.age += dt; p.life -= dt;
      float wob = gfx::isin((uint16_t)(int)((p.ph + p.age * 1.8f) * 10430.0f)) * (1.0f / 16384.0f) * (3.0f + 6.0f * p.age);   // the curl widens
      float rise = 18.0f * dt;
      p.x += rise * ux - wob * dt * uy * 1.2f; p.y += rise * uy + wob * dt * ux * 1.2f;   // across = (cos, sin) = (-uy, ux)
    }
  }

  MODE_HOT void draw(uint16_t* fb) override {
    const gfx::RoundMask& m = gfx::mask();
    const int ax = (int)(ancX * 256.0f), ay = (int)(ancY * 256.0f), sn = sQ, cs = cQ;
    const int ka = kA, kc = kC, dq = dimQ, lq = litQ, hA = haloA;
    for (int y = 0; y < gfx::W; y++) {
      uint16_t* o = fb + y * gfx::W;
      int L = m.L[y], R = m.R[y];
      if (L > R) { memset(o, 0, gfx::W * 2); continue; }
      for (int x = 0; x < L; x++) o[x] = 0;
      for (int x = R + 1; x < gfx::W; x++) o[x] = 0;
      const uint8_t* bg = cand + y * gfx::W;
      int rx = 2 * L - 159, q2 = rx * rx + (2 * y - 159) * (2 * y - 159), hy = dome.hly[y] * 26;
      int hdy = y * 16 + 8 - haloY, hdx = L * 16 + 8 - haloX, hd2 = hdx * hdx + hdy * hdy;   // Q4 px
      bool rowIn = y >= boxY0 && y <= boxY1;
      int fx0 = rowIn ? boxX0 : 999, fx1 = rowIn ? boxX1 : -1;
      // flame coordinates of this row's first pixel, Q8 px
      int32_t px = (L << 8) + 128 - ax, py = (y << 8) + 128 - ay;
      int32_t fa = (px * sn - py * cs) >> 8, fc = (px * cs + py * sn) >> 8;
      const uint8_t* bay = gfx::BAYER[y & 3];
      for (int x = L; x <= R; x++, q2 += 4 * rx + 4, rx += 2, hd2 += 32 * hdx + 256, hdx += 16, fa += sn, fc += cs) {
        int b = bg[x];
        int I = BASE_I + (((b - BASE_I) * lq) >> 8);
        int hk = hd2 >> 12;   // d^2 / 16 px
        if (hk < NHALO) I += (halo[hk] * hA) >> 8;
        if (x >= fx0 && x <= fx1) {
          int ai = fa >> 8;
          if (ai >= -A0 && ai < NWARP - A0) {
            int k = ai + A0;
            int32_t c = fc + warp[k];
            if (c < 0) c = -c;
            c = (c * kc) >> 8;
            c -= splitT[k]; if (c < 0) c = -c;
            int32_t at = (fa * ka) >> 8;
            int ti = (at + A0 * 256) >> 7, ci = c >> 7;
            if (ti >= 0 && ti < NA && ci < NC) I += (heat[ti * NC + ci] * dq) >> 8;
          }
        }
        if (I > 255) I = 255;
        int qv = q2 >> 4, sh = dome.vig[qv > 1600 ? 1600 : qv], hl = (dome.hlx[x] * hy) >> 16;
        int d = bay[x & 3], d1 = d >> 1;
        o[x] = pkR[((rampR[I] * sh) >> 8) + hl + d1] | pkG[((rampG[I] * sh) >> 8) + hl + (d >> 2)] |
               pkB[((rampB[I] * sh) >> 8) + hl + d1];
      }
    }
    // the smoke: faint soft puffs, added over the frame
    for (int i = 0; i < NSMOKE; i++) {
      const Smoke& p = smoke[i];
      if (p.life <= 0) continue;
      float f = p.age < 0.3f ? p.age / 0.3f : p.life / 1.9f;
      if (f > 1) f = 1;
      int a = (int)(f * 16.0f), cx = (int)p.x, cy = (int)p.y;
      for (int yy = cy - 3; yy <= cy + 3; yy++) {
        if (yy < 0 || yy > 159) continue;
        for (int xx = cx - 3; xx <= cx + 3; xx++) {
          if (xx < m.L[yy] || xx > m.R[yy]) continue;
          int dd = (xx - cx) * (xx - cx) + (yy - cy) * (yy - cy);
          if (dd > 9) continue;
          int w = (a * (10 - dd)) / 10;
          int r, gg, bb; gfx::unpack(fb[yy * gfx::W + xx], r, gg, bb);
          fb[yy * gfx::W + xx] = gfx::pack(r + ((smokeC[0] * w) >> 8), gg + ((smokeC[1] * w) >> 8), bb + ((smokeC[2] * w) >> 8), xx, yy);
        }
      }
    }
  }

 private:
  static const int PK_N = 320;
  static const int NHALO = 1024;
  static const int A0 = 17;                 // the flame table and warp start 17 px below the wick
  static const int NA = 2 * (17 + 70);      // flame table rows, half px, from 17 px below the wick to 70 above
  static const int NC = 62;                 // columns, half px, 0..31 px across
  static const int NWARP = 17 + 96;         // warp rows, 1 px (room for a stretched flame)
  static const int NSMOKE = 40;
  static const int BASE_I = 20;             // the empty field's light

  struct Smoke { float x, y, age, life, ph; };

  uint8_t cand[gfx::W * gfx::W];            // the candle, pool, wick and field, lit by a full flame
  uint8_t heat[NA * NC];
  uint8_t halo[NHALO];
  uint16_t pkR[PK_N], pkG[PK_N], pkB[PK_N];
  uint8_t rampR[256], rampG[256], rampB[256];
  int16_t warp[NWARP], splitT[NWARP];
  int smokeC[3];
  Smoke smoke[NSMOKE];
  gfx::Dome dome;
  int upX = 0, upY = -1, rtX = 1, rtY = 0;
  float ancX = 80, ancY = 109, phi = 0, phiV = 0, tgt = 0, gut = 0, tsec = 0, smokeAcc = 0;
  int sQ = 0, cQ = 256, kA = 256, kC = 256, dimQ = 256, litQ = 256, haloA = 40, haloX = 0, haloY = 0;
  int boxX0 = 0, boxX1 = -1, boxY0 = 0, boxY1 = -1;
  bool started = false;

  static inline uint16_t sw(uint16_t v) { return (uint16_t)((v >> 8) | (v << 8)); }
  static inline int clampi(int v, int a, int b) { return v < a ? a : (v > b ? b : v); }
  static inline int isq(int s) { return (int)gfx::isqrt((uint32_t)(s << 8)); }   // sqrt of Q8, Q8 (0..~277)

  static float smooth(float e0, float e1, float x) {
    float t = (x - e0) / (e1 - e0); t = t < 0 ? 0 : (t > 1 ? 1 : t);
    return t * t * (3 - 2 * t);
  }

  // the flame's heat in its own coordinates: wick tip at a = 0, base at -5, tip at +56 (px); c across
  void buildFlame() {
    float fmax = 0;
    for (int i = 1; i < 100; i++) { float s = i / 100.0f, f = sqrtf(s) * powf(1 - s, 1.15f); if (f > fmax) fmax = f; }
    const float WM = 10.0f;
    uint8_t glowT[320];   // the outer glow by distance outside the outline, 1/8 px (a table: no expf per cell)
    for (int k = 0; k < 320; k++) { float dd = k / 8.0f; glowT[k] = (uint8_t)(55.0f * expf(-(dd / 4.5f) * (dd / 4.5f)) + 22.0f * expf(-(dd / 11.0f) * (dd / 11.0f))); }
    for (int ti = 0; ti < NA; ti++) {
      float a = ti * 0.5f - A0, s = (a + 5.0f) / 61.0f, sc = s < 0 ? 0 : (s > 1 ? 1 : s);
      float w = WM * sqrtf(sc) * powf(1 - sc, 1.15f) / fmax;   // once per row
      for (int ci = 0; ci < NC; ci++) {
        float c = ci * 0.5f;
        float h = 0;
        float d;   // distance outside the outline, px (negative inside)
        if (s < 0) d = sqrtf(c * c + (a + 5) * (a + 5));
        else if (s > 1) d = sqrtf(c * c + (a - 56) * (a - 56));
        else d = c - w;
        if (s >= 0 && s <= 1 && d < 1.5f) {
          float q = w > 0.01f ? c / w : 2.0f;
          float edge = (w - c) / 2.2f + 0.5f; edge = edge < 0 ? 0 : (edge > 1 ? 1 : edge);
          float lum = smooth(0.04f, 0.40f, s);
          float B = 78.0f + 84.0f * lum;
          B *= 1.0f - 0.35f * smooth(0.68f, 1.0f, s);
          float dz = expf(-((s - 0.13f) / 0.12f) * ((s - 0.13f) / 0.12f) - (q / 0.6f) * (q / 0.6f));
          B *= 1.0f - 0.38f * dz;                                                          // the vapour's dark zone
          float rimB = 70.0f * expf(-((q - 0.86f) / 0.2f) * ((q - 0.86f) / 0.2f)) * (1.0f - lum);   // the base's rim
          float core = 80.0f * expf(-((s - 0.45f) / 0.24f) * ((s - 0.42f) / 0.2f)) * expf(-(q / 0.5f) * (q / 0.5f));
          h = (B + rimB + core) * edge;
        }
        int gk = d > 0 ? (int)(d * 8.0f) : 0;
        float glow = (gk < 320 ? glowT[gk] : 0) * (0.45f + 0.55f * sc);
        h += glow * (d > 0 ? 1.0f : 0.35f);
        heat[ti * NC + ci] = (uint8_t)(h > 255 ? 255 : h);
      }
    }
  }

  void buildRamp(const gfx::Palette& p) {
    const int K = 6;
    const int at[K] = {0, BASE_I, 70, 150, 205, 255};
    float c[K][3];
    for (int ch = 0; ch < 3; ch++) {
      float f = p.field[ch], dp = p.deep[ch], b = p.bright[ch];
      c[0][ch] = f * 0.4f; c[1][ch] = f; c[2][ch] = dp; c[3][ch] = dp + (b - dp) * 0.72f; c[4][ch] = b;
      c[5][ch] = b + (255.0f - b) * 0.78f;
    }
    for (int i = 0; i < 256; i++) {
      int k = 0;
      while (k < K - 2 && i > at[k + 1]) k++;
      float t = (i - at[k]) / (float)(at[k + 1] - at[k]);
      rampR[i] = (uint8_t)(c[k][0] + (c[k + 1][0] - c[k][0]) * t + 0.5f);
      rampG[i] = (uint8_t)(c[k][1] + (c[k + 1][1] - c[k][1]) * t + 0.5f);
      rampB[i] = (uint8_t)(c[k][2] + (c[k + 1][2] - c[k][2]) * t + 0.5f);
    }
    for (int ch = 0; ch < 3; ch++) smokeC[ch] = (int)(p.deep[ch] * 0.5f + p.bright[ch] * 0.3f + 40);
  }

  // the candle in the pendant's frame (u right, v up, px from the centre): the wax's top 36 px below the centre, a
  // pool with a lip, the wick standing from it with a glowing tip, all lit from the flame above
  void buildCandle() {
    const float R = 37.0f, TOP = -37.0f, PRY = 8.0f;
    uint8_t hazeT[232];   // the warm haze by distance^2 / 64 from the flame (a table: no expf per pixel)
    for (int k = 0; k < 232; k++) hazeT[k] = (uint8_t)(6.0f * 16.0f * expf(-(k * 64.0f) / (2 * 50.0f * 50.0f)));
    for (int y = 0; y < gfx::W; y++)
      for (int x = 0; x < gfx::W; x++) {
        float sx = x + 0.5f - 80.0f, sy = y + 0.5f - 80.0f;
        float u = sx * rtX + sy * rtY, v = sx * upX + sy * upY;
        float I = BASE_I;
        // a faint warm haze around the flame
        int fk = (int)((u * u + (v + 8.0f) * (v + 8.0f)) * (1.0f / 64.0f));
        I += (fk < 232 ? hazeT[fk] : 0) * (1.0f / 16.0f);
        // the wax body below the pool: cylinder shading, a translucent glow under the lip, darker going down
        float e = (u / R) * (u / R);
        float poolV = fabsf(u) < R + 0.5f ? TOP - PRY * sqrtf(e < 1 ? 1 - e : 0) : -1e9f;   // the top's front edge
        if (fabsf(u) < R + 0.5f && v < poolV + 0.5f) {
          float cyl = sqrtf(e < 1 ? 1 - e : 0);
          float depth = poolV - v;
          float wax = 26.0f + 52.0f * expf(-depth / 7.0f) + 16.0f * expf(-depth / 30.0f);
          wax *= 0.45f + 0.55f * cyl;
          float cov = fminf(1.0f, (R + 0.5f - fabsf(u))) * fminf(1.0f, poolV + 0.5f - v);
          I = I + (wax + BASE_I * 0.3f - I) * (cov < 0 ? 0 : cov);
        }
        // the top: an ellipse; the lip a lighter ring, the pool inside it darker and glossy
        float pe = (u / R) * (u / R) + ((v - TOP) / PRY) * ((v - TOP) / PRY);
        if (pe < 1.04f) {
          float lip = expf(-((pe - 0.86f) / 0.07f) * ((pe - 0.86f) / 0.07f));
          float back = v > TOP ? 1.0f : 0.75f;                       // the far lip catches more light
          float pool = 34.0f + 12.0f * (v > TOP ? 1.0f : 0.6f);
          float rr = (u / 7.0f) * (u / 7.0f) + ((v - TOP + 1.5f) / 2.6f) * ((v - TOP + 1.5f) / 2.6f);
          pool += 70.0f * expf(-rr);                                // the flame's reflection in the pool
          float val = pool + 60.0f * lip * back;
          float cov = fminf(1.0f, (1.04f - pe) * 12.0f);
          I = I + (val - I) * cov;
        }
        // the wick: a dark curved thread from the pool to its glowing tip at v = -29
        if (v > TOP - 1.0f && v < -28.0f) {
          float t = (v - TOP) / 8.0f;
          float wc = 0.9f * t * t;                                  // it curls a little at the top
          float dx = fabsf(u - wc);
          if (dx < 1.6f) {
            float cov = fminf(1.0f, 1.6f - dx);
            float val = v > -30.5f ? 150.0f : 8.0f;
            I = I + (val - I) * cov;
          }
        }
        cand[y * gfx::W + x] = (uint8_t)(I < 0 ? 0 : (I > 255 ? 255 : I));
      }
  }
};
