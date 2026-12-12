// Mode "diorama": a paper-cut night landscape in layers, like a shadow box (design notes, batch 2,
// section 24). Far mountains, rolling hills, a lake, two stands of pines and a few near reeds, under a moon, faint
// stars and slow cloud wisps. A lean slides the layers past each other, the nearest the farthest (about +-40 px for a
// +-8 degree sway), each on its own spring, so the near ones lag and wobble a little more; the moon, far away, stays
// put and slides behind the pines. The lake mirrors the hills and the sky, with the moon's glitter path shimmering
// on it; a shake ruffles the water for a few seconds. Paper, not paint: flat colours from the colourway (far layers
// paler, near ones darkest), a lighter cut edge on each layer, a soft shadow on the layer behind, a faint fibre.
//
// Technique: each layer but the pines is a baked 1-D height profile that wraps (256 px); the pines are a 1-bit
// bitmap (trunks, 3-5 stacked tiers, sky between the trees), mirrored in the lake below their bank. Per frame each
// layer's spring gives its offset and the top of every profile layer at every column is interpolated (sub-pixel). Per pixel: walk the layers from
// near to far until one covers it (a compare each), keeping the distance to the nearest edge above for the shadow.
// The sky (gradient, moon, glow, stars) is baked once as an 8-bit light buffer through a ramp; clouds are a profile
// times a vertical band; the lake samples the mirrored row with a per-row ripple. Integer per pixel; a few dozen
// floats per frame for the springs and ripples.
// Memory: ~41 KB (25.6 KB sky, the pine bitmap, profiles and tables), one block.
#pragma once
#include <math.h>
#include <string.h>
#include "../mode.h"
#include "../gfx.h"

class DioramaMode : public anim::Mode {
 public:
  DioramaMode() {
    for (int i = 0; i < PK_N; i++) {
      int c5 = i >> 3, c6 = i >> 2;
      if (c5 > 31) c5 = 31; if (c6 > 63) c6 = 63;
      pkR[i] = sw((uint16_t)(c5 << 11)); pkG[i] = sw((uint16_t)(c6 << 5)); pkB[i] = sw((uint16_t)c5);
    }
    buildProfiles();
    buildPines();
    buildSky();
    for (int k = 0; k < 64; k++) aoT[k] = (uint8_t)(92.0f * expf(-k / 14.0f));   // by Q4 px above a nearer edge, /4
    uint32_t r = 0xA341316Cu;
    for (int i = 0; i < 32 * 32; i++) {   // paper fibre: soft noise, stretched along x
      r ^= r << 13; r ^= r >> 17; r ^= r << 5;
      fibre[i] = (int8_t)((int)(r & 7) - 3);
    }
    for (int y = 0; y < 32; y++)
      for (int x = 0; x < 32; x++) fibre[y * 32 + x] = (int8_t)((fibre[y * 32 + x] + fibre[y * 32 + ((x + 1) & 31)] + fibre[y * 32 + ((x + 2) & 31)]) / 2);
  }
  const char* name() const override { return "diorama"; }

  void setup(const anim::Setup& s) override {
    dome.setup(s.upX, s.upY, s.rtX, s.rtY);
    upX = s.upX; upY = s.upY; rtX = s.rtX; rtY = s.rtY;
    buildColours(gfx::palette(s.colorway));
    if (!started) {
      float gu = s.downX * rtX + s.downY * rtY, gd = -(s.downX * upX + s.downY * upY), gm = sqrtf(gu * gu + gd * gd);
      float sn = gm > 0.2f ? gu / gm : 0;
      for (int i = 0; i < NL; i++) { pos[i] = DEPTH[i] * PAR * sn; vel[i] = 0; }
      started = true;
    }
  }

  void step(const anim::Input& in) override {
    float dt = in.dt > 0.1f ? 0.1f : (in.dt < 0 ? 0 : in.dt);
    tsec += dt;
    float gu = in.gx * rtX + in.gy * rtY, gd = -(in.gx * upX + in.gy * upY), gm = sqrtf(gu * gu + gd * gd);
    if (gm > 0.2f) lean += (gu / gm - lean) * (1.0f - expf(-dt / 0.16f));   // a little extra smoothing: a hand's tremor
                                                                         // shouldn't jitter the near, dark layers
    // each layer on its own spring toward depth x lean: the near ones slower and looser
    for (int i = 0; i < NL; i++) {
      if (i == LAKE) continue;
      float w = 6.2832f * FREQ[i], tg = DEPTH[i] * PAR * lean;
      vel[i] += (w * w * (tg - pos[i]) - 2.0f * ZETA[i] * w * vel[i]) * dt;
      pos[i] += vel[i] * dt;
      int off = (int)(pos[i] * 256.0f);
      offPx[i] = off >> 8;
      for (int c = 0; c < gfx::W; c++) {
        int idx = (c << 8) - off, i0 = (idx >> 8) & 255, f = idx & 255;
        int a = prof[i][i0], b = prof[i][(i0 + 1) & 255];
        top[i][c] = (int16_t)(a + (((b - a) * f) >> 8));
      }
    }
    for (int c = 0; c < gfx::W; c++) top[LAKE][c] = LAKE_ROW * 16;
    for (int i = 0; i < NL; i++)   // the shadow's edge: the layer's top, 2 px to the left (light from the upper left)
      for (int c = 0; c < gfx::W; c++) shTop[i][c] = top[i][c < 2 ? 0 : c - 2];
    // clouds drift
    cloudOff[0] += (int)(1.1f * dt * 256.0f); cloudOff[1] += (int)(0.7f * dt * 256.0f);
    // the lake: per row a small sideways ripple and the glitter path's shimmer; a shake ruffles it
    if (in.shake > ruffle) ruffle += (in.shake - ruffle) * fminf(1.0f, dt * 8.0f);
    else ruffle *= expf(-dt / 0.9f);
    float rf = ruffle > 1 ? 1 : ruffle;
    int ampQ = (int)((0.4f + 2.6f * rf) * 256.0f), ruffQ = (int)(256.0f + 102.0f * rf);
    uint16_t b1 = (uint16_t)(int)(0.7f * tsec * 10430.4f), b2 = (uint16_t)(int)(0.8f * tsec * 10430.4f);
    for (int k = 0; k < NLR; k++) {   // integer: per-row phases from the constructor
      int dq = 90 + (k * 256) / 48;                                    // nearer rows ripple more (Q8)
      int v = ((((ampQ * dq) >> 8) * gfx::isin((uint16_t)(b1 + ripPh[k]))) >> 14) + 128;   // Q8 px, rounded
      ripple[k] = (int8_t)(v >> 8);
      int sh = 141 + ((115 * gfx::isin((uint16_t)(b2 + glitPh[k]))) >> 14);           // 0.55..1.0, Q8
      int gv = (((glitBase[k] * sh) >> 8) * ruffQ) >> 8;
      glitRow[k] = (uint8_t)(gv > 255 ? 255 : gv);
    }
  }

  MODE_HOT void draw(uint16_t* fb) override {
    const gfx::RoundMask& m = gfx::mask();
    const int dcx = rtX, drx = -upX;   // scene column / row change per screen x
    for (int y = 0; y < gfx::W; y++) {
      uint16_t* o = fb + y * gfx::W;
      int L = m.L[y], R = m.R[y];
      if (L > R) { memset(o, 0, gfx::W * 2); continue; }
      for (int x = 0; x < L; x++) o[x] = 0;
      for (int x = R + 1; x < gfx::W; x++) o[x] = 0;
      int col = sceneCol(L, y), row = sceneRow(L, y);
      int rx = 2 * L - 159, q2 = rx * rx + (2 * y - 159) * (2 * y - 159), hy = dome.hly[y] * 26;
      const uint8_t* bay = gfx::BAYER[y & 3];
      for (int x = L; x <= R; x++, col += dcx, row += drx, q2 += 4 * rx + 4, rx += 2) {
        int r, g, b;
        scenePx(col, row, r, g, b);
        r = r < 0 ? 0 : (r > 255 ? 255 : r); g = g < 0 ? 0 : (g > 255 ? 255 : g); b = b < 0 ? 0 : (b > 255 ? 255 : b);   // the pack tables' range
        int qv = q2 >> 4, sh = dome.vig[qv > 1600 ? 1600 : qv], hl = (dome.hlx[x] * hy) >> 16;
        int d = bay[x & 3], d1 = d >> 1;
        o[x] = pkR[((r * sh) >> 8) + hl + d1] | pkG[((g * sh) >> 8) + hl + (d >> 2)] | pkB[((b * sh) >> 8) + hl + d1];
      }
    }
  }

 private:
  static const int PK_N = 320;
  static const int NL = 5;                     // mountains, hills, lake, pines, reeds (far to near)
  static const int LAKE = 2, PINES = 3;
  static const int PR0 = 58, PNR = 70;         // the pine bitmap's scene rows, 58..127
  static const int BANK = 127;                 // the stands' shore: their reflections fold here
  static const int LAKE_ROW = 112;             // the water line, scene row
  static const int NLR = gfx::W - LAKE_ROW;
  static const int MOON_C = 104, MOON_R = 58;  // the moon's centre, scene px
  static constexpr float PAR = 160.0f;   // nearest ~+-40 px at the boosted sway's peaks (after the lags)
  const uint8_t VPROF[11] = {20, 70, 140, 205, 245, 256 - 1, 245, 205, 140, 70, 20};   // a wisp's soft section         // px of offset per unit of lean (sine) at depth 1
  const float DEPTH[NL] = {0.2f, 0.42f, 0.0f, 0.7f, 1.0f};   // parallax, nearest 1
  const float FREQ[NL] = {1.1f, 0.95f, 1.0f, 0.7f, 0.55f};     // spring, Hz
  const float ZETA[NL] = {0.75f, 0.65f, 1.0f, 0.6f, 0.55f};    // damping

  int16_t prof[NL][256];                       // each layer's top (Q4 scene row) along its 256-px loop
  int16_t top[NL][gfx::W], shTop[NL][gfx::W];  // this frame, per scene column
  uint8_t sky[gfx::W * gfx::W];                // the sky's light, scene px
  uint32_t pmask[PNR * 8];                     // the pines, 1 bit a px, 256 px around
  uint8_t mist0[gfx::W][3], mist1[gfx::W][3];  // mountains and hills by row, misty toward their feet
  uint8_t cloudT[2][256];                      // the wisps' thickness along x
  uint8_t aoT[64];
  int8_t fibre[32 * 32];
  int8_t ripple[NLR];
  uint8_t glitRow[NLR], glitBase[NLR];
  uint16_t ripPh[NLR], glitPh[NLR];
  uint16_t pkR[PK_N], pkG[PK_N], pkB[PK_N];
  uint8_t skyR[256], skyG[256], skyB[256];
  int layC[NL][3], edgeC[NL][3], cloudC[3], glitC[3];
  gfx::Dome dome;
  int upX = 0, upY = -1, rtX = 1, rtY = 0;
  float pos[NL] = {0, 0, 0, 0, 0}, vel[NL] = {0, 0, 0, 0, 0}, lean = 0, tsec = 0, ruffle = 0;
  int offPx[NL] = {0, 0, 0, 0, 0};
  int cloudOff[2] = {0, 90 * 256};
  bool started = false;

  static inline uint16_t sw(uint16_t v) { return (uint16_t)((v >> 8) | (v << 8)); }
  // the scene's column and row (the pendant's frame: column to its right, row toward its bottom) of a screen pixel
  int sceneCol(int x, int y) const {
    return rtX > 0 ? x : (rtX < 0 ? 159 - x : (rtY > 0 ? y : 159 - y));
  }
  int sceneRow(int x, int y) const {
    return upY < 0 ? y : (upY > 0 ? 159 - y : (upX < 0 ? x : 159 - x));
  }

  inline void skyPx(int col, int row, int& r, int& g, int& b) const {
    int I = sky[row * gfx::W + col];
    r = skyR[I]; g = skyG[I]; b = skyB[I];
    for (int k = 0; k < 2; k++) {   // the wisps, lit by the moon
      int cy = k ? 76 : 40, dy = row - cy;
      if (dy < -5 || dy > 5) continue;
      int a = cloudT[k][((col << 8) + cloudOff[k]) >> 8 & 255];
      a = (a * VPROF[dy + 5]) >> 8;
      r += ((cloudC[0] - r) * a) >> 8; g += ((cloudC[1] - g) * a) >> 8; b += ((cloudC[2] - b) * a) >> 8;
    }
  }

  inline void layerPx(int i, int col, int row, int below, int& r, int& g, int& b) const {
    if (below < 20) { r = edgeC[i][0]; g = edgeC[i][1]; b = edgeC[i][2]; }   // the cut edge catches the light
    else if (i <= 1) { const uint8_t* c = i ? mist1[row] : mist0[row]; r = c[0]; g = c[1]; b = c[2]; }
    else { r = layC[i][0]; g = layC[i][1]; b = layC[i][2]; }
    int f = fibre[(row & 31) * 32 + ((col - offPx[i]) & 31)];
    r += f; g += f; b += f;
  }

  MODE_HOT void scenePx(int col, int row, int& r, int& g, int& b) const {
    int ry = row * 16 + 8, layer = -1, dmin = 1 << 20;
    if (ry >= top[4][col]) { layerPx(4, col, row, ry - top[4][col], r, g, b); return; }   // the reeds, nearest
    { int d = shTop[4][col] - ry; if (d >= 0) dmin = d; }
    int pc = col - offPx[PINES];   // the pines: a bitmap of trunks and tiers, with sky between them
    if (pine(pc, row)) {
      layerPx(PINES, col, row, pine(pc, row - 1) ? 99 : 0, r, g, b);
      shadeAO(dmin, r, g, b);
      return;
    }
    if (pine(pc - 2, row + 2)) { if (dmin > 24) dmin = 24; }   // their soft shadow on what is behind
    else if (pine(pc - 2, row + 5)) { if (dmin > 72) dmin = 72; }
    for (int i = LAKE; i >= 0; i--) {
      if (ry >= top[i][col]) { layer = i; break; }
      int d = shTop[i][col] - ry;
      if (d >= 0 && d < dmin) dmin = d;
    }
    if (layer < 0) { skyPx(col, row, r, g, b); return; }
    if (layer == LAKE) {
      int k = row - LAKE_ROW;
      int c2 = col + ripple[k]; c2 = c2 < 0 ? 0 : (c2 > 159 ? 159 : c2);
      int r2 = 2 * LAKE_ROW - row, ry2 = r2 * 16 + 8;
      if (row > BANK && pine(c2 - offPx[PINES], 2 * BANK - row)) {   // the stands mirrored below their bank
        r = layC[PINES][0] + 6; g = layC[PINES][1] + 6; b = layC[PINES][2] + 8;
      } else if (ry2 >= top[1][c2]) layerPx(1, c2, r2, ry2 - top[1][c2], r, g, b);
      else if (ry2 >= top[0][c2]) layerPx(0, c2, r2, ry2 - top[0][c2], r, g, b);
      else skyPx(c2, r2, r, g, b);
      r = (r * 150) >> 8; g = (g * 150) >> 8; b = (b * 165) >> 8;   // water darkens what it mirrors
      int dx = col - MOON_C; if (dx < 0) dx = -dx;
      int wid = 3 + (k >> 2);                                          // the glitter path widens toward us
      if (dx < wid * 2) {
        int a = (glitRow[k] * (wid * 2 - dx)) / (wid * 2);
        if ((col + ripple[k] + k * 11 + 70) % 7 < 5) {                 // broken into dashes that ride the ripple
          r += (glitC[0] * a) >> 8; g += (glitC[1] * a) >> 8; b += (glitC[2] * a) >> 8;
        }
      }
    } else layerPx(layer, col, row, ry - top[layer][col], r, g, b);
    shadeAO(dmin, r, g, b);
  }
  inline void shadeAO(int dmin, int& r, int& g, int& b) const {
    if (dmin < 256) { int s = 256 - aoT[dmin >> 2]; r = (r * s) >> 8; g = (g * s) >> 8; b = (b * s) >> 8; }
  }
  inline bool pine(int x, int row) const {
    unsigned k = (unsigned)(row - PR0);
    if (k >= (unsigned)PNR) return false;
    x &= 255;
    return (pmask[k * 8 + (x >> 5)] >> (x & 31)) & 1u;
  }

  void buildColours(const gfx::Palette& p) {
    // atmospheric perspective: far pale and misty, each nearer layer clearly darker, the nearest nearly black
    const float LAM[NL] = {0.64f, 0.30f, 0.0f, 0.015f, 0.0f}, DK[NL] = {0.75f, 0.6f, 0.5f, 0.34f, 0.2f};
    const float EK[NL] = {0.15f, 0.2f, 0.0f, 0.5f, 0.5f};   // the cut edge's light: a hair line on the dark ones
    for (int i = 0; i < NL; i++)
      for (int ch = 0; ch < 3; ch++) {
        float f = p.field[ch], tint = p.deep[ch] * 0.55f + p.bright[ch] * 0.45f;
        float c = f * DK[i] * (1 - LAM[i]) + tint * LAM[i];
        layC[i][ch] = (int)c;
        edgeC[i][ch] = (int)(c + (p.bright[ch] - c) * EK[i]);
      }
    for (int row = 0; row < gfx::W; row++) {   // mist at the mountains' feet; the hills' feet fade toward them
      float t0 = (row - 84) / 28.0f, t1 = (row - 100) / 16.0f;
      t0 = t0 < 0 ? 0 : (t0 > 1 ? 1 : t0); t1 = t1 < 0 ? 0 : (t1 > 1 ? 1 : t1);
      float m0 = 0.55f * t0 * t0 * (3 - 2 * t0), m1 = 0.3f * t1 * t1 * (3 - 2 * t1);
      for (int ch = 0; ch < 3; ch++) {
        float c0 = layC[0][ch], mc = c0 * 0.6f + p.bright[ch] * 0.4f + 10.0f;
        float v0 = c0 + (mc - c0) * m0, v1 = layC[1][ch] + (c0 - layC[1][ch]) * m1;
        mist0[row][ch] = (uint8_t)(v0 > 255 ? 255 : v0); mist1[row][ch] = (uint8_t)v1;
      }
    }
    for (int ch = 0; ch < 3; ch++) {
      cloudC[ch] = (int)(p.field[ch] * 0.6f + p.deep[ch] * 0.3f + p.bright[ch] * 0.3f);
      glitC[ch] = (int)(p.bright[ch] + (255 - p.bright[ch]) * 0.5f);
    }
    // the sky's ramp: below the field, the field, a deep glow, bright, the moon's near white
    const int K = 6;
    const int at[K] = {0, 24, 70, 150, 215, 255};
    float c[K][3];
    for (int ch = 0; ch < 3; ch++) {
      float f = p.field[ch], dp = p.deep[ch], b = p.bright[ch];
      c[0][ch] = f * 0.6f; c[1][ch] = f; c[2][ch] = f * 0.4f + dp * 0.6f; c[3][ch] = dp * 0.3f + b * 0.7f; c[4][ch] = b + (255 - b) * 0.45f;
      c[5][ch] = b + (255 - b) * 0.8f;
    }
    for (int i = 0; i < 256; i++) {
      int k = 0;
      while (k < K - 2 && i > at[k + 1]) k++;
      float t = (i - at[k]) / (float)(at[k + 1] - at[k]);
      skyR[i] = (uint8_t)(c[k][0] + (c[k + 1][0] - c[k][0]) * t + 0.5f);
      skyG[i] = (uint8_t)(c[k][1] + (c[k + 1][1] - c[k][1]) * t + 0.5f);
      skyB[i] = (uint8_t)(c[k][2] + (c[k + 1][2] - c[k][2]) * t + 0.5f);
    }
  }

  static float fr(float v) { return v - floorf(v); }
  static float wrapD(float a, float b) { float d = fabsf(a - b); return d > 128 ? 256 - d : d; }

  void buildProfiles() {
    for (int x = 0; x < 256; x++) {
      // far mountains: a few soft peaks
      const float PX[5] = {18, 74, 128, 176, 226}, PH[5] = {20, 30, 15, 33, 22}, PS[5] = {0.62f, 0.55f, 0.7f, 0.5f, 0.6f};
      float mt = 0;
      for (int k = 0; k < 5; k++) { float h = PH[k] - wrapD((float)x, PX[k]) * PS[k]; if (h > mt) mt = h; }
      mt += 1.2f * sinf(x * 0.31f) + 0.8f * sinf(x * 0.77f + 1.0f);
      prof[0][x] = (int16_t)((101.0f - mt) * 16.0f);
      // hills: rolling
      float hl = 6.0f * sinf(6.2832f * x / 128.0f + 1.0f) + 3.0f * sinf(6.2832f * x / 51.2f + 0.3f);
      prof[1][x] = (int16_t)((104.0f - hl) * 16.0f);
      prof[PINES][x] = 176 * 16;   // (the pines are the bitmap)
      // near reeds: a few clumps of thin blades
      float rd = 176.0f;
      const float RC[3] = {58, 100, 210};
      for (int c = 0; c < 3; c++)
        for (int k = 0; k < 9; k++) {
          float bx = RC[c] + (k - 4) * 2.2f + 1.2f * sinf(k * 3.1f + c), d = wrapD((float)x, bx);
          float y = 160.0f - (20.0f + 20.0f * fr(sinf(k * 12.9f + c * 7.1f) * 43.7f)) + d * 11.0f;
          if (y < rd) rd = y;
        }
      float bank = 150.0f + 2.0f * sinf(x * 0.21f);
      if (bank < rd) rd = bank;
      prof[4][x] = (int16_t)(rd * 16.0f);
      prof[LAKE][x] = LAKE_ROW * 16;
    }
    for (int k = 0; k < 2; k++)   // cloud wisps: long, soft stretches from two slow waves
      for (int x = 0; x < 256; x++) {
        float t = x * 6.2832f / 256.0f;
        float a = 0.65f * sinf(2.0f * t + 1.3f + 2.1f * k) + 0.45f * sinf(5.0f * t + 0.4f + k) + 0.2f * sinf(11.0f * t + 2.0f * k) - 0.25f;
        a = a < 0 ? 0 : (a > 1 ? 1 : a);
        cloudT[k][x] = (uint8_t)(a * (k ? 60.0f : 80.0f));
      }
    for (int k = 0; k < NLR; k++) {
      glitBase[k] = (uint8_t)(150.0f * expf(-k / 30.0f) + 40.0f);
      ripPh[k] = (uint16_t)(int)((k * 1.7f + 0.6f * sinf(k * 0.53f)) * 10430.4f);
      glitPh[k] = (uint16_t)(int)(k * 2.3f * 10430.4f);
    }
  }

  // the pines, paper-cut: two stands of narrow trees at the water's edge, each a trunk and 3-5 stacked tiers with
  // drooping tips, gaps of sky and water between them, on a low bank
  void buildPines() {
    memset(pmask, 0, sizeof pmask);
    const float TC[9] = {241, 253, 10, 23, 112, 125, 138, 151, 164}, TH[9] = {34, 47, 39, 29, 61, 43, 54, 36, 28};
    const float YG = 124.0f;
    for (int t = 0; t < 9; t++) {
      float cx = TC[t], H = TH[t], wm = 0.16f * H + 1.5f, trunkH = 5.0f + 0.06f * H;
      float yC = YG - trunkH, yT = YG - H;
      int n = H < 36 ? 3 : (H < 50 ? 4 : 5);
      float th = (yC - yT + 2.0f) / (0.7f * (n - 1) + 1.0f), tw = H > 45 ? 1.5f : 1.0f;
      for (int y = (int)yT; y <= BANK; y++)
        for (int x = (int)(cx - wm - 2); x <= (int)(cx + wm + 2); x++) {
          float px = x + 0.5f, py = y + 0.5f, d = fabsf(px - cx);
          bool in = py >= yC - 2.0f && py <= YG + 1.0f && d <= tw;   // the trunk
          for (int j = 0; j < n && !in; j++) {
            float ap = yT + j * 0.7f * th, w = wm * (0.42f + 0.58f * (j + 1) / n), dy = py - ap;
            if (dy < 0 || dy > th) continue;
            if (d <= w * dy / th && py <= ap + th - 0.35f * (w - d)) in = true;   // the tier, its tips drooping
          }
          if (in) setPine(x, y);
        }
    }
    const float B0[2] = {232, 103}, B1[2] = {286, 172};   // the banks, wrapping
    for (int k = 0; k < 2; k++)
      for (int x = (int)B0[k]; x <= (int)B1[k]; x++) {
        float e = fminf(x - B0[k], B1[k] - x), yb = 123.0f + (e < 6 ? (6 - e) * 0.7f : 0) + 0.8f * sinf(x * 0.5f);
        for (int y = (int)ceilf(yb); y <= BANK; y++) setPine(x, y);
      }
  }
  void setPine(int x, int y) {
    unsigned k = (unsigned)(y - PR0);
    if (k >= (unsigned)PNR) return;
    x &= 255;
    pmask[k * 8 + (x >> 5)] |= 1u << (x & 31);
  }

  // the sky in scene px: a gradient brighter toward the horizon, the moon's glow, the moon, a few stars
  void buildSky() {
    uint8_t glowT[256];   // the moon's glow by distance^2 / 16, out to 64 px (a table: no expf per pixel)
    for (int k = 0; k < 256; k++) { float d2 = k * 16.0f + 8.0f; glowT[k] = (uint8_t)(44.0f * expf(-d2 / (2.0f * 17.0f * 17.0f)) + 14.0f * expf(-sqrtf(d2) / 30.0f)); }
    for (int y = 0; y < gfx::W; y++)
      for (int x = 0; x < gfx::W; x++) {
        float v = 16.0f + 18.0f * (y / 110.0f) * (y / 110.0f);
        float dx = x + 0.5f - MOON_C, dy = y + 0.5f - MOON_R, d2 = dx * dx + dy * dy;
        int gk = (int)(d2 * (1.0f / 16.0f));
        v += gk < 256 ? glowT[gk] : 0;
        const float MR = 10.5f;
        if (d2 < (MR + 0.7f) * (MR + 0.7f)) {
          float d = sqrtf(d2);
          float cov = MR + 0.5f - d; cov = cov < 0 ? 0 : (cov > 1 ? 1 : cov);
          float mo = 238.0f;
          float m1 = (dx + 3.0f) * (dx + 3.0f) + (dy + 2.5f) * (dy + 2.5f), m2 = (dx - 3.5f) * (dx - 3.5f) + (dy - 3.0f) * (dy - 3.0f);
          mo -= 22.0f * expf(-m1 / 9.0f) + 16.0f * expf(-m2 / 6.0f) + 10.0f * (d / MR) * (d / MR);   // maria, limb
          v += (mo - v) * cov;
        }
        sky[y * gfx::W + x] = (uint8_t)(v > 255 ? 255 : v);
      }
    uint32_t r = 0x7F4A7C15u;
    for (int k = 0; k < 16; k++) {
      r ^= r << 13; r ^= r >> 17; r ^= r << 5;
      int x = 10 + (int)((r >> 8) % 140), y = 6 + (int)((r >> 20) % 70);
      float dx = x - MOON_C, dy = y - MOON_R;
      if (dx * dx + dy * dy < 30 * 30) continue;
      int b = 60 + (int)(r % 70);
      sky[y * gfx::W + x] = (uint8_t)(sky[y * gfx::W + x] + b > 255 ? 255 : sky[y * gfx::W + x] + b);
      if (k % 4 == 0 && x + 1 < gfx::W) sky[y * gfx::W + x + 1] = (uint8_t)(sky[y * gfx::W + x + 1] + b / 3);
    }
  }
};
