// Mode "film": a soap film stretched across the stone (design notes, batch 2, section 14). Its interference
// colours lie in bands across "down" and drain and swirl slowly; the film thins to black at the top, and the black
// slowly grows. A lean moves down, so the bands flow round to the new level (thick film sinks, thin film rises); a
// shake swirls them. Now and then (or after a good shake) the film is re-dipped and a thick wave flows up over it.
//
// Technique: a thickness field on an 80 x 80 grid (2 px cells, uint16 in nm x 64), double-buffered. Each step:
// semi-Lagrangian advection (bilinear, Q8 cells) by a slow curl-noise swirl (three travelling stream-function waves)
// plus a buoyant drift along down in proportion to how far the film is from its band's thickness; then a slow pull
// toward that band profile (black above a creeping line, thickening downward), fed thick at the down rim. Thickness
// -> colour through a 512-entry table baked at setup from thin-film reflectance (n = 1.33, CIE fit), its hue squeezed
// to within +-50 degrees of the colourway's bright and pulled half way toward the colourway's ramp. Bilinear 2x
// upsample in draw(). Integer only per cell and per pixel.
// Memory: ~35 KB (two 12.8 KB grids, colour and pack tables).
#pragma once
#include <math.h>
#include <string.h>
#include "../mode.h"
#include "../gfx.h"

class FilmMode : public anim::Mode {
 public:
  FilmMode() {
    for (int i = 0; i < PK_N; i++) {
      int v = i - PK_OFF, c5 = v >> 3, c6 = v >> 2;
      c5 = c5 < 0 ? 0 : (c5 > 31 ? 31 : c5); c6 = c6 < 0 ? 0 : (c6 > 63 ? 63 : c6);
      pkR[i] = sw16((uint16_t)(c5 << 11)); pkG[i] = sw16((uint16_t)(c6 << 5)); pkB[i] = sw16((uint16_t)c5);
    }
    for (int i = 0; i < 256; i++) {   // the band profile's shape: thickness (nm) by depth below the black line
      float u = i / 255.0f;
      prof[i] = (uint16_t)lroundf((70.0f + 880.0f * powf(u, 1.35f)) * 64.0f);
    }
    // the swirl: three travelling stream-function waves (wavelength in cells, direction, peak speed, period)
    const float LAM[3] = {72.0f, 46.0f, 27.0f}, DIR[3] = {0.35f, 1.95f, 3.6f}, VEL[3] = {2.85f, 2.20f, 1.25f}, PER[3] = {41.0f, 29.0f, 17.0f};
    for (int k = 0; k < 3; k++) {
      float kx = cosf(DIR[k]), ky = sinf(DIR[k]);
      wkx[k] = (int32_t)lroundf(kx * 65536.0f / LAM[k]); wky[k] = (int32_t)lroundf(ky * 65536.0f / LAM[k]);   // turns per cell, Q16
      wux[k] = (int32_t)lroundf(ky * 16384.0f); wuy[k] = (int32_t)lroundf(-kx * 16384.0f);                       // flow direction
      wv[k] = VEL[k]; wper[k] = PER[k];
    }
  }
  const char* name() const override { return "film"; }

  void setup(const anim::Setup& s) override {
    dome.setup(s.upX, s.upY, s.rtX, s.rtY);
    buildColors(s.colorway);
    if (!started) {
      float m = sqrtf(s.downX * s.downX + s.downY * s.downY);
      if (m > 0.2f) { dnx = s.downX / m; dny = s.downY / m; } else { dnx = (float)-s.upX; dny = (float)-s.upY; }
      sBlack = -0.80f;
      frameTables(1.0f / 24.0f);
      for (int j = 0; j < G; j++)
        for (int i = 0; i < G; i++) { int si = sIndex(i, j); h0[j * G + i] = heqT[si]; }
      cur = h0; nxt = h1;
      started = true;
    }
  }

  void step(const anim::Input& in) override {
    float dt = in.dt > 0.1f ? 0.1f : (in.dt < 0 ? 0 : in.dt);
    tsec += dt;
    // down, smoothed a little more (the bands are a level)
    float m = sqrtf(in.gx * in.gx + in.gy * in.gy);
    if (m > 0.25f) {
      float k = 1.0f - expf(-dt / 0.35f);
      dnx += (in.gx / m - dnx) * k; dny += (in.gy / m - dny) * k;
      float n = sqrtf(dnx * dnx + dny * dny); dnx /= n; dny /= n;
    }
    // the shake: swirl boost, and a re-dip after a good one (or every ~2 minutes)
    if (in.shake > stir) stir += (in.shake - stir) * fminf(1.0f, dt * 6.0f); else stir *= expf(-dt / 0.8f);
    sinceDip += dt;
    if (dipFront < -2.0f && ((in.shake > 0.55f && sinceDip > 12.0f) || sinceDip > 115.0f)) { dipFront = 1.35f; sinceDip = 0; }
    if (dipFront >= -2.0f) {
      dipFront -= dt * 0.60f;
      if (dipFront < -1.6f) { dipFront = -9.0f; sBlack = -0.85f; }
    } else {
      sBlack += dt * (0.50f / 150.0f);   // the black film creeps down over ~2.5 minutes
      if (sBlack > -0.30f) sBlack = -0.30f;
    }
    frameTables(dt);
    simulate();
  }

  MODE_HOT void draw(uint16_t* fb) override {
    const gfx::RoundMask& m = gfx::mask();
    const uint16_t *pr = pkR + PK_OFF, *pg = pkG + PK_OFF, *pb = pkB + PK_OFF;
    uint32_t row[G];
    for (int y = 0; y < gfx::W; y++) {
      uint16_t* o = fb + y * gfx::W;
      int L = m.L[y], R = m.R[y];
      if (L > R) { memset(o, 0, gfx::W * 2); continue; }
      for (int x = 0; x < L; x++) o[x] = 0;
      for (int x = R + 1; x < gfx::W; x++) o[x] = 0;
      // rows of cells either side of this pixel row (cell centres sit between pixel pairs): weights 3:1 or 1:3
      int j0 = (y - 1) >> 1, w1 = (y & 1) ? 1 : 3;   // weight of row j0 + 1, in quarters
      int ja = j0 < 0 ? 0 : j0, jb = j0 + 1 > G - 1 ? G - 1 : j0 + 1;
      const uint16_t* ra = cur + ja * G; const uint16_t* rb = cur + jb * G;
      int i0 = (L - 1) >> 1, i1 = (R + 1) >> 1;
      if (i0 < 0) i0 = 0;
      if (i1 > G - 1) i1 = G - 1;
      for (int i = i0; i <= i1; i++) row[i] = (uint32_t)(ra[i] * (4 - w1) + rb[i] * w1);   // x4
      int rx = 2 * L - 159, q2 = rx * rx + (2 * y - 159) * (2 * y - 159), hyr = dome.hly[y] * 26;
      const uint8_t* bay = gfx::BAYER[y & 3];
      for (int x = L; x <= R; x++, q2 += 4 * rx + 4, rx += 2) {
        int ic = (x - 1) >> 1, wx = (x & 1) ? 1 : 3;
        int ia = ic < 0 ? 0 : ic, ib = ic + 1 > G - 1 ? G - 1 : ic + 1;
        uint32_t v = (row[ia] * (4 - wx) + row[ib] * wx) >> 4;   // nm x 64
        const uint8_t* c = col[v >> 7];
        int qv = q2 >> 4, sh = dome.vig[qv > 1600 ? 1600 : qv], hl = (dome.hlx[x] * hyr) >> 16;
        int d = bay[x & 3], d1 = d >> 1;
        o[x] = pr[((c[0] * sh) >> 8) + hl + d1] | pg[((c[1] * sh) >> 8) + hl + (d >> 2)] | pb[((c[2] * sh) >> 8) + hl + d1];
      }
    }
  }

 private:
  static const int G = 80;                 // grid cells per side (2 px each)
  static const int PK_OFF = 256, PK_N = 768;
  static const int NCOL = 512;             // colour table: 2 nm per entry, 0..1022 nm

  uint16_t h0[G * G], h1[G * G];
  uint16_t* cur = h0;
  uint16_t* nxt = h1;
  uint16_t pkR[PK_N], pkG[PK_N], pkB[PK_N];
  uint8_t col[NCOL][3];
  uint16_t prof[256];                      // band thickness by depth below the black line (nm x 64)
  uint16_t heqT[256];                      // this frame's band thickness by s index (s from -1.25 to 1.25)
  int32_t wkx[3], wky[3], wux[3], wuy[3];
  float wv[3], wper[3];
  int32_t sw_ax[3], sw_ay[3];              // this frame's swirl velocity per wave, Q8 cells per frame
  uint16_t sw_ph[3];                       // this frame's wave phase
  int32_t gXq = 0, gYq = 16384;            // down, Q14
  int32_t sgx = 0, sgy = 0, s00 = 0;       // s index stepping (Q8): per cell in x, in y, and at cell (0,0)
  int32_t buoyQ = 0, relaxQ = 0, feedQ = 0;
  gfx::Dome dome;
  float dnx = 0, dny = 1, tsec = 0, stir = 0, sBlack = -0.93f, dipFront = -9.0f, sinceDip = 0;
  bool started = false;

  static uint16_t sw16(uint16_t c) { return (uint16_t)((c >> 8) | (c << 8)); }
  static uint8_t to8(float v) { int i = (int)(v * 255.0f + 0.5f); return (uint8_t)(i < 0 ? 0 : (i > 255 ? 255 : i)); }

  int sIndex(int i, int j) const { int s = (s00 + i * sgx + j * sgy) >> 8; return s < 0 ? 0 : (s > 255 ? 255 : s); }

  // per frame: down, the band profile by s, the swirl waves, rates (a few hundred float ops)
  void frameTables(float dt) {
    gXq = (int32_t)lroundf(dnx * 16384.0f); gYq = (int32_t)lroundf(dny * 16384.0f);
    // s = (cell centre . down) / 40 cells; index = 128 + s * 102.4 (so -1.25..1.25 spans the table), Q8
    const float SC = 102.4f / 40.0f;
    sgx = (int32_t)lroundf(dnx * SC * 256.0f); sgy = (int32_t)lroundf(dny * SC * 256.0f);
    s00 = (int32_t)lroundf((128.0f + (-39.5f * dnx - 39.5f * dny) * SC) * 256.0f);
    // the band table in integers: index k is s = (k - 128) / 102.4; black above the line, the profile below it
    int32_t kb = (int32_t)lroundf((128.0f + sBlack * 102.4f) * 256.0f);                  // the black line, Q8 index
    int32_t inv = (int32_t)lroundf(255.0f * 65536.0f / ((1.05f - sBlack) * 102.4f));      // profile steps per index, Q16
    bool dip = dipFront > -2.0f;
    int32_t kf = (int32_t)lroundf((128.0f + (dipFront - 0.25f) * 102.4f) * 256.0f);       // the dip's feather start, Q8
    for (int k = 0; k < 256; k++) {
      int32_t kq = k << 8, v;
      if (kq < kb) v = 6 * 64;   // black film, ~6 nm
      else { int32_t ui = (int32_t)(((int64_t)(kq - kb) * inv) >> 24); v = prof[ui > 255 ? 255 : ui]; }
      if (dip && kq > kf) {   // a re-dip: thick film behind the rising front (feathered over 0.25 in s)
        int32_t w = (kq - kf) / 26; w = w > 256 ? 256 : w; w = (w * w * (768 - 2 * w)) >> 16;   // smoothstep, Q8
        int32_t dv = 720 * 64 + ((120 * 64 * gfx::isin((uint16_t)(k * 917 - 117376))) >> 14);  // 120 sin(9 s)
        if (dv > v) v += ((dv - v) * w) >> 8;
      }
      heqT[k] = (uint16_t)v;
    }
    float boost = 1.0f + 3.5f * (stir > 1.0f ? 1.0f : stir);
    for (int k = 0; k < 3; k++) {
      float vq = wv[k] * boost * dt * 256.0f;   // Q8 cells per frame
      sw_ax[k] = (int32_t)lroundf(vq * wux[k] / 16384.0f); sw_ay[k] = (int32_t)lroundf(vq * wuy[k] / 16384.0f);
      sw_ph[k] = (uint16_t)(int32_t)lroundf(fmodf(tsec / wper[k], 1.0f) * 65536.0f);
    }
    // buoyancy: 0.022 cells/s per nm off the band; the pull to the band ~8 s (faster during a re-dip); rim feed
    buoyQ = (int32_t)lroundf(0.022f * dt * 256.0f / 64.0f * 65536.0f);
    relaxQ = (int32_t)lroundf((1.0f - expf(-dt / (dipFront > -2.0f ? 0.9f : 8.0f))) * 65536.0f);
    feedQ = (int32_t)lroundf((1.0f - expf(-dt / 0.8f)) * 65536.0f);
  }

  MODE_HOT void simulate() {
    const uint16_t* hs = cur;
    uint16_t* hd = nxt;
    for (int j = 0; j < G; j++) {
      int cy2 = 2 * j + 1 - G;   // half cells from the centre
      // wave phases at (0, j): turns Q16 -> uint16 angle
      uint16_t ph[3], dph[3];
      for (int k = 0; k < 3; k++) { ph[k] = (uint16_t)(sw_ph[k] + ((wky[k] * j) & 0xFFFF)); dph[k] = (uint16_t)wkx[k]; }
      int32_t sq = s00 + j * sgy;
      for (int i = 0; i < G; i++, sq += sgx) {
        int cx2 = 2 * i + 1 - G, r2 = cx2 * cx2 + cy2 * cy2;   // (half cells)^2
        int si = sq >> 8; si = si < 0 ? 0 : (si > 255 ? 255 : si);
        int heq = heqT[si];
        int idx = j * G + i;
        if (r2 > 82 * 82) { hd[idx] = (uint16_t)heq; for (int k = 0; k < 3; k++) ph[k] += dph[k]; continue; }
        int32_t vx = 0, vy = 0;
        for (int k = 0; k < 3; k++) {
          int c = gfx::icos(ph[k]);
          vx += (sw_ax[k] * c) >> 14; vy += (sw_ay[k] * c) >> 14;
          ph[k] += dph[k];
        }
        int dev = (int)hs[idx] - heq;                 // thicker than its band sinks, thinner rises
        int32_t vb = (int32_t)(((int64_t)dev * buoyQ) >> 16);
        vb = vb > 90 ? 90 : (vb < -90 ? -90 : vb);
        vx += (vb * gXq) >> 14; vy += (vb * gYq) >> 14;
        // back-trace and sample (bilinear, Q8 cells)
        int32_t sx = (i << 8) - vx, sy = (j << 8) - vy;
        if (sx < 0) sx = 0; if (sy < 0) sy = 0;
        if (sx > (G - 1) << 8) sx = (G - 1) << 8;
        if (sy > (G - 1) << 8) sy = (G - 1) << 8;
        int x0 = sx >> 8, y0 = sy >> 8, fx = sx & 255, fy = sy & 255;
        int x1 = x0 < G - 1 ? x0 + 1 : x0, y1 = y0 < G - 1 ? y0 + 1 : y0;
        int a = hs[y0 * G + x0], b = hs[y0 * G + x1], c = hs[y1 * G + x0], d = hs[y1 * G + x1];
        int top = a + (((b - a) * fx) >> 8), bot = c + (((d - c) * fx) >> 8);
        int v = top + (((bot - top) * fy) >> 8);
        v += (int)(((int64_t)(heq - v) * relaxQ) >> 16);
        if (r2 > 68 * 68 && si > 150) {   // fed at the down rim, feathered in over the last few cells
          int32_t fq = (int32_t)(((int64_t)feedQ * (r2 - 68 * 68)) / (82 * 82 - 68 * 68));
          v += (int)(((int64_t)(heq + 160 * 64 - v) * fq) >> 16);
        }
        hd[idx] = (uint16_t)(v < 0 ? 0 : (v > 65535 ? 65535 : v));
      }
    }
    uint16_t* t = cur; cur = nxt; nxt = t;
  }

  // ---- colours: thin-film interference (setup: float) -----------------------------------------------------
  static float lobe(float l, float mu, float s1, float s2) { float t = (l - mu) / (l < mu ? s1 : s2); return expf(-0.5f * t * t); }
  static void rgb2hsv(const float* c, float& h, float& s, float& v) {
    float mx = fmaxf(c[0], fmaxf(c[1], c[2])), mn = fminf(c[0], fminf(c[1], c[2])), d = mx - mn;
    v = mx; s = mx > 0 ? d / mx : 0;
    if (d <= 1e-6f) { h = 0; return; }
    if (mx == c[0]) h = 60.0f * fmodf((c[1] - c[2]) / d + 6.0f, 6.0f);
    else if (mx == c[1]) h = 60.0f * ((c[2] - c[0]) / d + 2.0f);
    else h = 60.0f * ((c[0] - c[1]) / d + 4.0f);
  }
  static void hsv2rgb(float h, float s, float v, float* o) {
    h = fmodf(h + 720.0f, 360.0f) / 60.0f;
    int i = (int)h; float f = h - i, p = v * (1 - s), q = v * (1 - s * f), t = v * (1 - s * (1 - f));
    switch (i) { case 0: o[0] = v; o[1] = t; o[2] = p; break; case 1: o[0] = q; o[1] = v; o[2] = p; break;
      case 2: o[0] = p; o[1] = v; o[2] = t; break; case 3: o[0] = p; o[1] = q; o[2] = v; break;
      case 4: o[0] = t; o[1] = p; o[2] = v; break; default: o[0] = v; o[1] = p; o[2] = q; }
  }

  void buildColors(int cwi) {
    const gfx::Colorway& cw = gfx::colorway(cwi);
    float hb, sb, vb; rgb2hsv(cw.bright, hb, sb, vb);
    // colour matching (Wyman, Sloan & Shirley's fit), 400-700 nm in 10 nm steps
    const int NL = 31;
    float X[NL], Y[NL], Z[NL], yw = 0;
    for (int k = 0; k < NL; k++) {
      float l = 400.0f + 10.0f * k;
      X[k] = 1.056f * lobe(l, 599.8f, 37.9f, 31.0f) + 0.362f * lobe(l, 442.0f, 16.0f, 26.7f) - 0.065f * lobe(l, 501.1f, 20.4f, 26.2f);
      Y[k] = 0.821f * lobe(l, 568.8f, 46.9f, 40.5f) + 0.286f * lobe(l, 530.9f, 16.3f, 31.1f);
      Z[k] = 1.217f * lobe(l, 437.0f, 11.8f, 36.0f) + 0.681f * lobe(l, 459.0f, 26.0f, 13.8f);
      yw += Y[k];
    }
    const float n = 1.33f, r = (n - 1) / (n + 1), r2 = r * r, GAINR = 1.0f / (4.0f * r2) * 0.52f;
    for (int i = 0; i < NCOL; i++) {
      float dnm = i * 2.0f, xs = 0, ys = 0, zs = 0;
      for (int k = 0; k < NL; k++) {
        float l = 400.0f + 10.0f * k, del = 4.0f * 3.14159265f * n * dnm / l, cd = cosf(del);
        float R = 2.0f * r2 * (1.0f - cd) / (1.0f + r2 * r2 - 2.0f * r2 * cd);
        xs += R * X[k]; ys += R * Y[k]; zs += R * Z[k];
      }
      xs = xs / yw * GAINR; ys = ys / yw * GAINR; zs = zs / yw * GAINR;
      float c[3] = {3.2406f * xs - 1.5372f * ys - 0.4986f * zs, -0.9689f * xs + 1.8758f * ys + 0.0415f * zs,
                    0.0557f * xs - 0.2040f * ys + 1.0570f * zs};
      for (int ch = 0; ch < 3; ch++) { float v = c[ch] < 0 ? 0 : c[ch]; c[ch] = v > 1 ? 1 : powf(v, 1.0f / 2.2f); }
      // squeeze the hue toward the colourway's bright (continuous: opposite hues go pale)
      float h, s, v; rgb2hsv(c, h, s, v);
      float dh = fmodf(h - hb + 540.0f, 360.0f) - 180.0f, rad = dh * 3.14159265f / 180.0f;
      float h2 = hb + 50.0f * sinf(rad), s2 = 1.35f * s * (0.30f + 0.70f * 0.5f * (1.0f + cosf(rad)));
      float q[3]; hsv2rgb(h2, s2 > 1 ? 1 : s2, v, q);
      // half way toward the colourway's ramp by brightness: field -> deep -> bright -> near white
      float lum = 0.30f * c[0] + 0.59f * c[1] + 0.11f * c[2], rp[3];
      for (int ch = 0; ch < 3; ch++) {
        float F = cw.field[ch], D = cw.deep[ch], B = cw.bright[ch];
        rp[ch] = lum < 0.35f ? F + (D - F) * (lum / 0.35f) : (lum < 0.75f ? D + (B - D) * ((lum - 0.35f) / 0.40f) : B + (1 - B) * 0.3f * ((lum - 0.75f) / 0.25f));
      }
      for (int ch = 0; ch < 3; ch++) {
        float o = 0.5f * q[ch] + 0.5f * rp[ch];
        o = cw.field[ch] * 0.9f + o * 0.74f;   // a thin film over the dark field
        col[i][ch] = to8(o);
      }
    }
  }
};
