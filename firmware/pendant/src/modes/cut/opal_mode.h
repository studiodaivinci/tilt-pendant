// Mode "opal": a polished black opal (design notes, batch 2, section 11). Patches of colour flash and change
// as the stone is tilted: each patch has its own diffraction direction and angle, so every lean ignites some and dims
// others, and the flash rolls across a patch as the lean continues. Hues stay within about +-50 degrees of the
// colourway's bright (ember: red, orange, gold and a rare green fleck). A very slow internal drift keeps a quiet
// shimmer when perfectly still; the cabochon's window reflection slides against the tilt.
//
// Technique: 48 Voronoi cells baked at setup (a cell id per pixel, and a texture of fine pin-fire and soft seams).
// Per frame each cell gets one number, how close the tilt is to its flash angle (integer, from Q14 directions); per
// pixel a linear term across the cell rolls the flash, and a per-class table (512 steps) gives both the smooth,
// flat-topped brightness peak and a small hue drift across it (fading tails slide toward crimson, never brown). Integer only per pixel.
// Memory: ~76 KB: the mode ~25 KB (tables) plus two 25.6 KB buffers (cell id, texture), allocated separately.
#pragma once
#include <math.h>
#include <string.h>
#include "../mode.h"
#include "../gfx.h"

class OpalMode : public anim::Mode {
 public:
  OpalMode() {
    ids = new (std::nothrow) uint8_t[N];
    tex = new (std::nothrow) uint8_t[N];
    for (int i = 0; i < PK_N; i++) {
      int v = i - PK_OFF, c5 = v >> 3, c6 = v >> 2;
      c5 = c5 < 0 ? 0 : (c5 > 31 ? 31 : c5); c6 = c6 < 0 ? 0 : (c6 > 63 ? 63 : c6);
      pkR[i] = sw16((uint16_t)(c5 << 11)); pkG[i] = sw16((uint16_t)(c6 << 5)); pkB[i] = sw16((uint16_t)c5);
    }
  }
  ~OpalMode() override { delete[] ids; delete[] tex; }
  bool ok() const override { return ids && tex; }
  const char* name() const override { return "opal"; }

  void setup(const anim::Setup& s) override {
    dome.setup(s.upX, s.upY, s.rtX, s.rtY);
    upX = s.upX; upY = s.upY; rtX = s.rtX; rtY = s.rtY;
    if (!baked) { bake(); baked = true; }
    buildColors(s.colorway);
    if (!started) {
      float lat = s.downX * rtX + s.downY * rtY, along = -(s.downX * upX + s.downY * upY);
      float a = (lat * lat + along * along > 0.04f) ? atan2f(lat, along) : 0.0f;
      tlat = flat = clampT(a * GAIN); tfwd = 0;
      started = true;
    }
    frame(0);
  }

  void step(const anim::Input& in) override {
    float dt = in.dt > 0.1f ? 0.1f : (in.dt < 0 ? 0 : in.dt);
    float lat = in.gx * rtX + in.gy * rtY, along = -(in.gx * upX + in.gy * upY);
    float a = (lat * lat + along * along > 0.04f) ? atan2f(lat, along) : flat / GAIN;
    // smoothing (~0.35 s) and a little play, so hand tremor doesn't shimmer the flashes
    float tgt = clampT(a * GAIN);
    float d = tgt - flat;
    const float PLAY = 0.006f;
    if (d > PLAY) flat += (d - PLAY); else if (d < -PLAY) flat += (d + PLAY);
    float k = 1.0f - expf(-dt / 0.35f);
    tlat += (flat - tlat) * k;
    zlp += (in.rawZ - zlp) * fminf(1.0f, dt / 0.5f);
    tfwd += (clampT(zlp * 0.8f) - tfwd) * k;
    // a shake stirs the fire: the drift speeds up for a moment
    if (in.shake > stir) stir += (in.shake - stir) * fminf(1.0f, dt * 6.0f); else stir *= expf(-dt / 0.9f);
    tsec += dt * (1.0f + 5.0f * (stir > 1.0f ? 1.0f : stir));
    frame(tsec);
  }

  MODE_HOT void draw(uint16_t* fb) override {
    const gfx::RoundMask& m = gfx::mask();
    const uint16_t *pr = pkR + PK_OFF, *pg = pkG + PK_OFF, *pb = pkB + PK_OFF;
    for (int y = 0; y < gfx::W; y++) {
      uint16_t* o = fb + y * gfx::W;
      int L = m.L[y], R = m.R[y];
      if (L > R) { memset(o, 0, gfx::W * 2); continue; }
      for (int x = 0; x < L; x++) o[x] = 0;
      for (int x = R + 1; x < gfx::W; x++) o[x] = 0;
      const uint8_t* id = ids + y * gfx::W;
      const uint8_t* tx = tex + y * gfx::W;
      int rx = 2 * L - 159, q2 = rx * rx + (2 * y - 159) * (2 * y - 159), hy = dome.hly[y] * 26;
      int wy = winY[y - wyc + 160];
      const uint8_t* bay = gfx::BAYER[y & 3];
      for (int x = L; x <= R; x++, q2 += 4 * rx + 4, rx += 2) {
        int c = id[x];
        int u = K[c] + ((A[c] * x + B[c] * y) >> 8);
        int ix = (u >> 2) + 256; ix = ix < 0 ? 0 : (ix > 511 ? 511 : ix);
        const uint8_t* col = colT[cls[c]][ix];
        int t = tx[x];
        int qv = q2 >> 4; qv = qv > 1600 ? 1600 : qv;
        const uint8_t* bo = body[qv >> 3];
        int w = (winX[x - wxc + 160] * wy) >> 8;    // the window reflection, 0..~64
        int r = bo[0] + ((col[0] * t) >> 8) + w, g = bo[1] + ((col[1] * t) >> 8) + w, b = bo[2] + ((col[2] * t) >> 8) + w;
        int sh = dome.vig[qv], hl = (dome.hlx[x] * hy) >> 16;
        int d = bay[x & 3], d1 = d >> 1;
        r = (r * sh) >> 8; g = (g * sh) >> 8; b = (b * sh) >> 8;
        r = r > 300 ? 300 : r; g = g > 300 ? 300 : g; b = b > 300 ? 300 : b;
        o[x] = pr[r + hl + d1] | pg[g + hl + (d >> 2)] | pb[b + hl + d1];
      }
    }
  }

 private:
  static const int N = gfx::W * gfx::W;
  static const int PK_OFF = 256, PK_N = 768;
  static const int NC = 48;          // cells
  static const int NCLS = 8;         // hue classes
  static constexpr float GAIN = 1.25f;   // tilt units per radian of (boosted) lean

  uint8_t* ids = nullptr;
  uint8_t* tex = nullptr;
  uint16_t pkR[PK_N], pkG[PK_N], pkB[PK_N];
  uint8_t colT[NCLS][512][3];        // per hue class: colour by flash offset (peak, hue drift, hot core)
  uint8_t body[201][3];              // the body colour by r^2 / 32
  uint8_t winX[320], winY[320];      // the window reflection, separable
  int16_t dX[NC], dY[NC];            // each cell's diffraction direction in tilt space, Q14
  int16_t aC[NC];                    // its flash angle, units of 1/1024 tilt
  int16_t A[NC], B[NC];              // the roll across the cell, units*256 per px
  int32_t C0[NC], K[NC];             // the roll's constant; K = this frame's offset + C0
  uint8_t cls[NC];
  gfx::Dome dome;
  float tlat = 0, flat = 0, tfwd = 0, zlp = 0, stir = 0, tsec = 0;
  int wxc = 0, wyc = 0;
  int upX = 0, upY = -1, rtX = 1, rtY = 0;
  bool baked = false, started = false;

  static uint16_t sw16(uint16_t c) { return (uint16_t)((c >> 8) | (c << 8)); }
  static float clampT(float v) { const float M = 0.62f; return M * tanhf(v / M); }
  static uint32_t hash(uint32_t a) { a ^= a >> 16; a *= 0x7feb352du; a ^= a >> 15; a *= 0x846ca68bu; a ^= a >> 16; return a; }
  static float hf(uint32_t a) { return (hash(a) >> 8) * (1.0f / 16777216.0f); }
  static uint8_t to8(float v) { int i = (int)(v * 255.0f + 0.5f); return (uint8_t)(i < 0 ? 0 : (i > 255 ? 255 : i)); }

  // ---- setup-time bake (float is fine) ----------------------------------------------------------------------
  void bake() {
    float sxp[NC], syp[NC], wgt[NC];
    // a jittered hex grid of sites over the disc and a little past it (spacing ~23 px)
    int n = 0;
    const float SP = 23.0f;
    for (int j = -5; j <= 5 && n < NC; j++)
      for (int i = -5; i <= 5 && n < NC; i++) {
        float x = (i + 0.5f * (j & 1)) * SP, y = j * SP * 0.866f;
        uint32_t h = (uint32_t)((j + 8) * 37 + i + 8);
        x += (hf(h * 3 + 1) - 0.5f) * 0.6f * SP; y += (hf(h * 3 + 2) - 0.5f) * 0.6f * SP;
        if (x * x + y * y > 84.0f * 84.0f) continue;
        sxp[n] = 80.0f + x; syp[n] = 80.0f + y; n++;
      }
    for (; n < NC; n++) { sxp[n] = 80.0f + 200.0f; syp[n] = 80.0f; }   // spare (off screen)
    for (int c = 0; c < NC; c++) wgt[c] = hf(c * 7 + 106) * hf(c * 7 + 107) * 260.0f;   // a few big patches
    for (int c = 0; c < NC; c++) {
      float th = hf(c * 7 + 101) * 6.2832f;
      float dx = cosf(th), dy = sinf(th);
      dX[c] = (int16_t)lroundf(dx * 16384.0f); dY[c] = (int16_t)lroundf(dy * 16384.0f);
      float g = c * 0.6180340f + 0.37f * hf(c * 7 + 102); g -= floorf(g);   // evenly spread angles, a little jitter
      aC[c] = (int16_t)lroundf((g - 0.5f) * 0.78f * 1024.0f);
      // the roll: ~0.13 tilt units per 11 px along the cell's direction (pixel units: 1/1024 tilt * 256)
      const float KR = 6.0f;
      A[c] = (int16_t)lroundf(KR * dx * 256.0f); B[c] = (int16_t)lroundf(KR * dy * 256.0f);
      C0[c] = -(int32_t)lroundf(KR * (dx * sxp[c] + dy * syp[c]));
      cls[c] = (uint8_t)((c == 14 || c == 33) ? 7 : (int)(hf(c * 7 + 104) * 7.0f));   // two cells are the rare fleck
    }
    // per pixel: nearest site, and the distance to the border with the second nearest (the search in integers:
    // Q4 px, so the C3's setup stays quick)
    int32_t sxq[NC], syq[NC], wq[NC];
    for (int c = 0; c < NC; c++) { sxq[c] = (int32_t)lroundf(sxp[c] * 16.0f); syq[c] = (int32_t)lroundf(syp[c] * 16.0f); wq[c] = (int32_t)lroundf(wgt[c] * 256.0f); }
    for (int y = 0; y < gfx::W; y++)
      for (int x = 0; x < gfx::W; x++) {
        float px = x + 0.5f, py = y + 0.5f;
        auto H = [](int a, int b) { return hf((uint32_t)(a * 73856093) ^ (uint32_t)(b * 19349663) ^ 0x51ed27u); };
        auto vn = [&](float u, float v, int salt) {   // smooth value noise, 0..1
          int iu = (int)floorf(u), iv = (int)floorf(v); float fu = u - iu, fv = v - iv;
          fu = fu * fu * (3 - 2 * fu); fv = fv * fv * (3 - 2 * fv);
          float a = H(iu + salt, iv), b = H(iu + 1 + salt, iv), c = H(iu + salt, iv + 1), d = H(iu + 1 + salt, iv + 1);
          return (a + (b - a) * fu) + ((c + (d - c) * fu) - (a + (b - a) * fu)) * fv;
        };
        float qx = px + 9.0f * (vn(px / 17.0f, py / 17.0f, 11) - 0.5f), qy = py + 9.0f * (vn(px / 17.0f, py / 17.0f, 57) - 0.5f);
        int b1 = 0, b2 = 1; int32_t d1 = 0x7FFFFFFF, d2 = 0x7FFFFFFF;
        int32_t qxi = (int32_t)lroundf(qx * 16.0f), qyi = (int32_t)lroundf(qy * 16.0f);
        for (int c = 0; c < NC; c++) {
          int32_t dx = qxi - sxq[c], dy = qyi - syq[c], d = dx * dx + dy * dy - wq[c];
          if (d < d1) { d2 = d1; b2 = b1; d1 = d; b1 = c; } else if (d < d2) { d2 = d; b2 = c; }
        }
        float ex = sxp[b2] - sxp[b1], ey = syp[b2] - syp[b1];
        float edge = (float)(d2 - d1) / 256.0f / (2.0f * sqrtf(ex * ex + ey * ey) + 1e-3f);   // px to the bisector
        float seam = edge / 2.5f; seam = seam > 1 ? 1 : seam; seam = seam * seam * (3 - 2 * seam);
        // pin-fire: fine value noise (3 px cells) and faint striations across the cell's direction
        float nx = px / 3.0f, ny = py / 3.0f; int ix = (int)nx, iy = (int)ny; float fx = nx - ix, fy = ny - iy;
        fx = fx * fx * (3 - 2 * fx); fy = fy * fy * (3 - 2 * fy);
        float v = H(ix, iy) + (H(ix + 1, iy) - H(ix, iy)) * fx;
        float w = H(ix, iy + 1) + (H(ix + 1, iy + 1) - H(ix, iy + 1)) * fx;
        float nz = v + (w - v) * fy;
        float st = 0.5f + 0.5f * sinf((-(px * dY[b1] - py * dX[b1]) / 16384.0f) * 6.2832f / 5.0f + b1);
        float pin = 0.50f + 0.42f * nz + 0.08f * st;
        float cellI = 0.80f + 0.20f * hf(b1 * 7 + 105);
        tex[y * gfx::W + x] = to8(pin * cellI * (0.50f + 0.50f * seam));
        ids[y * gfx::W + x] = (uint8_t)b1;
      }
  }

  static void rgb2hsv(const float* c, float& h, float& s, float& v) {
    float mx = fmaxf(c[0], fmaxf(c[1], c[2])), mn = fminf(c[0], fminf(c[1], c[2])), d = mx - mn;
    v = mx; s = mx > 0 ? d / mx : 0;
    if (d <= 0) { h = 0; return; }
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
    float h0, s0, v0; rgb2hsv(cw.bright, h0, s0, v0);
    bool ember = strcmp(cw.name, "ember") == 0;
    // hue offsets per class: spread within +-45; class 7 is the rare fleck (ember: green)
    const float OFF[NCLS] = {-42.0f, -28.0f, -14.0f, 0.0f, 12.0f, 26.0f, 40.0f, 0.0f};
    for (int k = 0; k < NCLS; k++) {
      float hc = h0 + (k == 7 ? (ember ? 95.0f : -50.0f) : OFF[k]);
      if (ember && k < 7) hc = h0 + 4.0f + OFF[k] * 0.55f;   // ember: crimson to gold-orange, never pink or olive
      for (int i = 0; i < 512; i++) {
        float u = (i - 256) * 4.0f / 1024.0f;              // tilt units from the flash angle
        // a smooth flat-topped peak (super-Gaussian): patches are clearly lit or nearly dark, few half-lit
        const float WD = 0.092f;
        float q = (u / WD) * (u / WD), p = expf(-q * q);
        float drift = u / WD; drift = drift > 1.2f ? 1.2f : (drift < -1.2f ? -1.2f : drift);
        // as a flash fades its hue slides toward crimson (ember) or stays put, and it stays saturated, so the dim
        // tail reads as a deep glow, not brown
        float h = hc + 8.0f * drift;
        if (ember && k < 7) { h -= 24.0f * (1.0f - p); if (h < h0 - 18.0f) h = h0 - 18.0f; }
        float c1[3];
        hsv2rgb(h, 0.92f, 1.0f, c1);
        float pv = powf(p, 1.25f);
        for (int ch = 0; ch < 3; ch++) {
          float v = cw.bright[ch] * 0.022f + c1[ch] * pv * 1.15f;
          float hot = p > 0.82f ? (p - 0.82f) / 0.18f : 0;   // the igniting core goes toward white
          v = v > 1 ? 1 : v;
          v = v + (1.0f - v) * 0.32f * hot * hot;
          colT[k][i][ch] = to8(v > 1 ? 1 : v);
        }
      }
    }
    for (int i = 0; i <= 200; i++) {   // the body: near black (the field), a breath of deep at the dome's centre
      float r2 = i * 32.0f / 6400.0f, t = 0.07f * (1.0f - r2);
      for (int ch = 0; ch < 3; ch++) body[i][ch] = to8(cw.field[ch] * (0.80f - 0.25f * r2) + cw.deep[ch] * t);
    }
    for (int i = 0; i < 320; i++) {   // the window reflection: a soft oval, wider than tall in the pendant frame
      float d = (i - 160) + 0.5f;
      bool rightIsX = rtX != 0;
      float sx = rightIsX ? 15.0f : 9.0f, sy = rightIsX ? 9.0f : 15.0f;
      winX[i] = to8(expf(-(d / sx) * (d / sx)));
      winY[i] = to8(0.25f * expf(-(d / sy) * (d / sy)));
    }
  }

  // ---- per frame --------------------------------------------------------------------------------------------
  void frame(float t) {
    // the tilt in the pendant's frame, plus the slow internal drift (two incommensurate circles)
    float px = tlat + 0.075f * cosf(t * 6.2832f / 47.0f) + 0.035f * cosf(t * 6.2832f / 19.0f + 1.0f);
    float py = tfwd + 0.060f * sinf(t * 6.2832f / 31.0f) + 0.030f * sinf(t * 6.2832f / 13.0f + 2.0f);
    int Tx = (int)lroundf(px * 1024.0f), Ty = (int)lroundf(py * 1024.0f);
    // cell directions are in screen axes; map the pendant's (lateral, forward) tilt onto them
    int sxT = Tx * rtX - Ty * upX, syT = Tx * rtY - Ty * upY;
    for (int c = 0; c < NC; c++) K[c] = ((sxT * dX[c] + syT * dY[c]) >> 14) - aC[c] + C0[c];
    // the window reflection slides against the tilt (screen px)
    float bx = -0.32f * rtX + 0.36f * upX, by = -0.32f * rtY + 0.36f * upY;
    wxc = 80 + (int)lroundf(bx * 80.0f - 44.0f * (tlat * rtX - tfwd * upX));
    wyc = 80 + (int)lroundf(by * 80.0f - 44.0f * (tlat * rtY - tfwd * upY));
    wxc = wxc < 1 ? 1 : (wxc > 158 ? 158 : wxc); wyc = wyc < 1 ? 1 : (wyc > 158 ? 158 : wyc);
  }
};
