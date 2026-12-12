// Mode "bubbles": the stone is a glass of something sparkling (design notes, batch 3, section 27). Strings
// of tiny bubbles rise from six nucleation sites fixed to the glass and swell as they climb. Each bubble's velocity
// relaxes toward the current up over ~0.7 s, so a stream bends into an S-curve that draws the last second of the
// wearer's sway. They gather in a thin raft under the surface (a slightly curved line kept level with the world near
// the up rim) and pop: a tiny ring, then gone. A shake fizzes every site (4x) for ~1.5 s and lifts a cloud of fine
// bubbles through the body.
//
// Technique: up to 250 bubbles in fixed point (Q8 px, Q8 px/s), drawn from precomputed sprites (8 radii x 4 x 4
// subpixel offsets, signed: a dark rim, a bright point toward the light at 10-11 o'clock, a faint crescent opposite)
// added into a signed 8-bit light buffer; draw() lays the liquid (a soft gradient toward the surface), the surface
// line and the air above it, then the light: positive adds the colourway's bright, negative darkens. Floats only per
// frame (the up vector, a few dozen) and in setup (the sprites). Memory: ~52 KB, one block.
#pragma once
#include <math.h>
#include <string.h>
#include "../mode.h"
#include "../gfx.h"

class BubblesMode : public anim::Mode {
 public:
  BubblesMode() {
    for (int i = 0; i < PK_N; i++) {
      int c5 = i >> 3, c6 = i >> 2;
      if (c5 > 31) c5 = 31;
      if (c6 > 63) c6 = 63;
      pkR[i] = sw((uint16_t)(c5 << 11)); pkG[i] = sw((uint16_t)(c6 << 5)); pkB[i] = sw((uint16_t)c5);
    }
    for (int r = 0; r < 64; r++) {   // radius (Q4 px) -> nearest sprite
      int best = 0; float bd = 1e9f;
      for (int k = 0; k < NR; k++) { float d = fabsf(radii(k) - r / 16.0f); if (d < bd) { bd = d; best = k; } }
      rIdx[r] = (uint8_t)best;
    }
    // the surface line by signed distance below it (Q4 px, +64 offset): a thin bright line, a faint glow beneath
    for (int i = 0; i < 128; i++) {
      float d = (i - 64) / 16.0f;   // > 0 above the surface
      float line = expf(-d * d / (2 * 0.55f * 0.55f));
      float glow = d < 0 ? 0.25f * expf(d / 5.0f) : 0.0f;
      lineT[i] = (uint8_t)(255.0f * fminf(1.0f, line + glow));
      airT[i] = (uint8_t)(255.0f * smooth(-0.6f, 0.9f, d));
    }
    memset(bub, 0, sizeof bub);
  }
  const char* name() const override { return "bubbles"; }

  void setup(const anim::Setup& s) override {
    dome.setup(s.upX, s.upY, s.rtX, s.rtY);
    restX = (float)-s.upX; restY = (float)-s.upY;
    buildColours(s.colorway);
    buildSprites(s);
    // the sites, fixed to the glass over its lower part: (across, toward down) in px, rate (s), size, gain
    static const float SITES[NSITE][5] = {
        {-34, 34, 0.95f, 0.85f, 150}, {4, 56, 0.29f, 1.25f, 256}, {32, 40, 0.80f, 0.92f, 165}, {-12, 20, 1.15f, 0.80f, 135}};
    for (int k = 0; k < NSITE; k++) {
      float a = SITES[k][0], b = SITES[k][1];
      siteX[k] = (int32_t)((a * s.rtX - b * s.upX) * 256); siteY[k] = (int32_t)((a * s.rtY - b * s.upY) * 256);
      siteRate[k] = SITES[k][2]; siteSize[k] = (int)(SITES[k][3] * 256); siteGain[k] = (int)SITES[k][4];
    }
    if (!started) {
      float m = sqrtf(s.downX * s.downX + s.downY * s.downY);
      ux = m > 0.3f ? -s.downX / m : -restX; uy = m > 0.3f ? -s.downY / m : -restY;
      for (int k = 0; k < NSITE; k++) siteT[k] = siteRate[k] * (0.2f + 0.13f * k);
      for (int f = 0; f < 168; f++) sim(1.0f / 24.0f, 0.0f);   // the streams already full at the first frame
      started = true;
    }
  }

  void step(const anim::Input& in) override {
    float dt = in.dt > 0.1f ? 0.1f : (in.dt < 0.005f ? 0.005f : in.dt);
    float m = sqrtf(in.gx * in.gx + in.gy * in.gy), wgt = smooth(0.25f, 0.6f, m);
    float dx = m > 1e-3f ? in.gx / m : restX, dy = m > 1e-3f ? in.gy / m : restY;
    dx = restX + (dx - restX) * wgt; dy = restY + (dy - restY) * wgt;
    float dm = sqrtf(dx * dx + dy * dy); if (dm < 1e-3f) { dx = restX; dy = restY; dm = 1; }
    ux = -dx / dm; uy = -dy / dm;
    sim(dt, in.shake);
    rasterise();
  }

  void draw(uint16_t* fb) override {
    const gfx::RoundMask& msk = gfx::mask();
    const int uxq = (int)(ux * 16384), uyq = (int)(uy * 16384);
    const int s0 = S0 * 16;
    for (int y = 0; y < gfx::W; y++) {
      uint16_t* o = fb + y * gfx::W;
      int L = msk.L[y], R = msk.R[y];
      if (L > R) { memset(o, 0, gfx::W * 2); continue; }
      for (int x = 0; x < L; x++) o[x] = 0;
      for (int x = R + 1; x < gfx::W; x++) o[x] = 0;
      const int8_t* lp = light + y * gfx::W;
      int rx = 2 * L - 159, ry = 2 * y - 159, hy = dome.hly[y] * 26;
      int32_t al = rx * uxq + ry * uyq, ac = rx * -uyq + ry * uxq;   // half px, Q14
      const uint8_t* bay = gfx::BAYER[y & 3];
      for (int x = L; x <= R; x++, rx += 2, al += 2 * uxq, ac += 2 * -uyq) {
        int alp = al >> 11, acp = ac >> 11;   // Q4 px toward up / across
        int sd = alp - s0 - men16(acp);   // Q4 px above the (curved) surface
        int ai = (alp >> 4) + 80; ai = ai < 0 ? 0 : (ai > 159 ? 159 : ai);
        int r = lR[ai], g = lG[ai], b = lB[ai];
        int si = sd + 64;
        if (si >= 0) {
          int a = si > 127 ? 255 : airT[si];
          r += ((aRr - r) * a) >> 8; g += ((aGg - g) * a) >> 8; b += ((aBb - b) * a) >> 8;
          if (si < 128) { int ln = lineT[si]; r += (sR * ln) >> 8; g += (sG * ln) >> 8; b += (sB * ln) >> 8; }
        }
        int l = lp[x];
        if (l > 0) { r += bR2[l]; g += bG2[l]; b += bB2[l]; }
        else if (l < 0) { int k = 256 + l * 2; r = (r * k) >> 8; g = (g * k) >> 8; b = (b * k) >> 8; }
        int q = (rx * rx + ry * ry) >> 4; if (q > 1600) q = 1600;
        int hl = (dome.hlx[x] * hy) >> 16, sh = dome.vig[q];
        r = ((r * sh) >> 8) + hl; g = ((g * sh) >> 8) + hl; b = ((b * sh) >> 8) + hl;
        int d = bay[x & 3], d1 = d >> 1;
        o[x] = pkR[r + d1] | pkG[g + (d >> 2)] | pkB[b + d1];
      }
    }
  }

 private:
  static const int NB = 250, NSITE = 4, NR = 8, SPR = 10, PK_N = 520;
  static const int S0 = 54;          // px from the centre to the surface, toward up
  static float radii(int k) { static const float R[NR] = {0.6f, 0.9f, 1.25f, 1.65f, 2.1f, 2.6f, 3.05f, 3.5f}; return R[k]; }
  static inline int men16(int ac16) { return (ac16 * ac16) >> 13; }   // the meniscus: Q4 px up at across (Q4 px)
  enum { FREE = 0, RISE = 1, RAFT = 2, POP = 3 };
  struct Bub { int32_t x, y; int32_t vx, vy; uint16_t dist; uint8_t st, site; uint8_t timer, ph; int16_t acr; };

  Bub bub[NB];
  int8_t light[gfx::W * gfx::W];
  int8_t spr[NR][4][4][SPR * SPR];
  int8_t ring[4][4][SPR * SPR];
  uint8_t rIdx[64], lineT[128], airT[128];
  int32_t siteX[NSITE], siteY[NSITE];
  float siteRate[NSITE], siteT[NSITE];
  int siteSize[NSITE], siteGain[NSITE];
  uint8_t lR[160], lG[160], lB[160];
  uint16_t bR2[128], bG2[128], bB2[128];
  int aRr = 0, aGg = 0, aBb = 0, sR = 0, sG = 0, sB = 0;
  uint16_t pkR[PK_N], pkG[PK_N], pkB[PK_N];
  gfx::Dome dome;

  float restX = 0, restY = 1, ux = 0, uy = -1, fizz = 0, cloud = 0;
  uint32_t rng = 0x2545F491u;
  bool started = false;

  static uint16_t sw(uint16_t c) { return (uint16_t)((c >> 8) | (c << 8)); }
  static float smooth(float e0, float e1, float x) { float t = (x - e0) / (e1 - e0); t = t < 0 ? 0 : (t > 1 ? 1 : t); return t * t * (3 - 2 * t); }
  uint32_t rnd() { rng ^= rng << 13; rng ^= rng >> 17; rng ^= rng << 5; return rng; }
  float rndf() { return (rnd() >> 8) * (1.0f / 16777216.0f); }

  // a bubble's radius (Q4 px) from the height it has risen (Q4 px) and its site's size
  static inline int radius16(int dist16, int size) {
    int t = dist16 > 1760 ? 1760 : dist16;   // full size after ~110 px
    int r = 10 + (t * 35) / 1760;             // 0.6 .. 2.8 px
    r = (r * size) >> 8;
    return r > 56 ? 56 : (r < 8 ? 8 : r);
  }

  Bub* spawn() {
    for (int i = 0; i < NB; i++) if (bub[i].st == FREE) return &bub[i];
    return nullptr;
  }

  void sim(float dt, float shake) {
    const int dtq = (int)(dt * 65536), kq = (int)(65536.0f * (1.0f - expf(-dt / 0.7f)));
    const int uxq = (int)(ux * 16384), uyq = (int)(uy * 16384);
    fizz *= expf(-dt / 1.2f);
    if (shake > 0.3f && shake > fizz) fizz = shake > 1.0f ? 1.0f : shake;
    // the cloud of fine bubbles through the body, once per shake
    cloud *= expf(-dt / 2.0f);
    if (fizz > 0.6f && cloud < 0.2f) {
      cloud = 1.0f;
      for (int n = 0; n < 36; n++) {   // mostly in the upper body, so they are gone within a few seconds
        Bub* b = spawn(); if (!b) break;
        float al = -12.0f + rndf() * (S0 - 18.0f), ac = (rndf() * 2.0f - 1.0f) * 52.0f;
        float px = ux * al - uy * ac, py = uy * al + ux * ac;
        b->x = (int32_t)(px * 256); b->y = (int32_t)(py * 256);
        b->vx = (int32_t)((rndf() - 0.5f) * 30 * 256); b->vy = (int32_t)((rndf() - 0.5f) * 30 * 256);
        b->dist = (uint16_t)(rnd() & 255); b->st = RISE; b->site = (uint8_t)(rnd() % NSITE); b->ph = (uint8_t)rnd();
      }
    }
    for (int k = 0; k < NSITE; k++) {
      siteT[k] -= dt * (1.0f + 3.0f * fizz);
      while (siteT[k] <= 0) {
        siteT[k] += siteRate[k] * (0.8f + 0.4f * rndf());
        Bub* b = spawn(); if (!b) break;
        b->x = siteX[k] + (int)(rnd() & 127) - 64; b->y = siteY[k] + (int)(rnd() & 127) - 64;
        b->vx = (12 * 256 * uxq) >> 14; b->vy = (12 * 256 * uyq) >> 14;
        b->dist = 0; b->st = RISE; b->site = (uint8_t)k; b->ph = (uint8_t)rnd();
      }
    }
    for (int i = 0; i < NB; i++) {
      Bub& b = bub[i];
      if (b.st == RISE) {
        int r16 = radius16(b.dist, siteSize[b.site]);
        int spd = 8 * 256 + r16 * 112;   // Q8 px/s: 12 px/s small .. ~28 px/s at full size
        int tx = (spd * uxq) >> 14, ty = (spd * uyq) >> 14;
        b.vx += (int)(((int64_t)(tx - b.vx) * kq) >> 16);
        b.vy += (int)(((int64_t)(ty - b.vy) * kq) >> 16);
        b.x += (int)(((int64_t)b.vx * dtq) >> 16); b.y += (int)(((int64_t)b.vy * dtq) >> 16);
        int nd = b.dist + ((spd * (dtq >> 4)) >> 16); b.dist = (uint16_t)(nd > 4000 ? 4000 : nd);   // Q4 px risen
        int px = b.x >> 8, py = b.y >> 8;
        if (px * px + py * py > 78 * 78) { b.st = FREE; continue; }
        int al = (b.x * (uxq >> 2) + b.y * (uyq >> 2)) >> 12, ac = (b.x * -(uyq >> 2) + b.y * (uxq >> 2)) >> 12;   // Q8 px
        int acp = ac >> 4;   // Q4
        int surf = S0 * 256 + (men16(acp) << 4) - r16 * 16;
        if (al >= surf) { b.st = RAFT; b.acr = (int16_t)(ac >> 4); b.timer = (uint8_t)(14 + (rnd() % 46)); }
      } else if (b.st == RAFT) {
        if (b.timer) b.timer--; else { b.st = POP; b.timer = 4; }
      } else if (b.st == POP) {
        if (b.timer) b.timer--; else b.st = FREE;
      }
    }
  }

  // a raft bubble sits under the surface at its across position, so it stays on the level line as up turns
  inline void raftPos(const Bub& b, int r16, int32_t& x, int32_t& y) const {
    int acp = b.acr;   // Q4 px
    int al = S0 * 256 + (men16(acp) << 4) - r16 * 16 - 64;   // Q8 px
    int uxq = (int)(ux * 16384), uyq = (int)(uy * 16384), ac = acp << 4;
    x = (al * uxq + ac * -uyq) >> 14; y = (al * uyq + ac * uxq) >> 14;
  }

  void blit(const int8_t* s, int32_t cx, int32_t cy, int gain) {
    int bx = ((cx + (80 << 8)) >> 8) - 4, by = ((cy + (80 << 8)) >> 8) - 4;
    for (int j = 0; j < SPR; j++) {
      int y = by + j; if (y < 0 || y > 159) continue;
      int8_t* row = light + y * gfx::W;
      for (int i = 0; i < SPR; i++) {
        int x = bx + i; if (x < 0 || x > 159) continue;
        int v = s[j * SPR + i]; if (!v) continue;
        int t = row[x] + ((v * gain) >> 8);
        row[x] = (int8_t)(t > 127 ? 127 : (t < -127 ? -127 : t));
      }
    }
  }

  void rasterise() {
    memset(light, 0, sizeof light);
    const int pxq = (int)(-uy * 16384), pyq = (int)(ux * 16384);   // across, for the wobble
    for (int i = 0; i < NB; i++) {
      Bub& b = bub[i];
      if (b.st == FREE) continue;
      int r16 = radius16(b.dist, siteSize[b.site]);
      int32_t cx = b.x, cy = b.y;
      if (b.st != RISE) raftPos(b, r16, cx, cy);
      else if (r16 > 28) {   // big bubbles wobble a little sideways
        b.ph += 6;
        int w = (gfx::isin((uint16_t)(b.ph << 8)) * (r16 - 28) * 5) >> 14;   // Q8 px
        cx += (w * pxq) >> 14; cy += (w * pyq) >> 14;
      }
      int fx = ((cx + (80 << 8)) >> 6) & 3, fy = ((cy + (80 << 8)) >> 6) & 3;
      int g = (siteGain[b.site] * (140 + r16 * 2)) >> 8;   // the small ones near the sites stay dim
      if (b.st == POP) blit(ring[fy][fx], cx, cy, 70 + b.timer * 40);
      else blit(spr[rIdx[r16]][fy][fx], cx, cy, b.st == RAFT ? (g * 5) >> 2 : g);
    }
  }

  // ---- setup-time builds -------------------------------------------------------------------------------------
  void buildSprites(const anim::Setup& s) {
    // the light at 10-11 o'clock in the pendant's frame
    float lx = -0.6f * s.rtX + 0.8f * s.upX, ly = -0.6f * s.rtY + 0.8f * s.upY;
    for (int k = 0; k <= NR; k++)
      for (int fy = 0; fy < 4; fy++)
        for (int fx = 0; fx < 4; fx++) {
          float cx = 4.0f + (fx + 0.5f) / 4.0f, cy = 4.0f + (fy + 0.5f) / 4.0f;
          float r = k < NR ? radii(k) : 1.7f;
          float wr = fminf(1.0f, (r - 0.4f) / 1.3f);   // small bubbles are mostly a glint
          for (int j = 0; j < SPR; j++)
            for (int i = 0; i < SPR; i++) {
              float acc = 0;
              for (int sy = 0; sy < 4; sy++)
                for (int sx = 0; sx < 4; sx++) {
                  float px = i + (sx + 0.5f) / 4.0f - cx, py = j + (sy + 0.5f) / 4.0f - cy;
                  float d = sqrtf(px * px + py * py), v = 0;
                  if (k == NR) {   // the pop: a thin bright ring
                    v = 70.0f * expf(-(d - r) * (d - r) / (2 * 0.3f * 0.3f));
                  } else {
                    float in = d < r ? 1.0f : 0.0f;
                    float rim = expf(-(d - r * 0.92f) * (d - r * 0.92f) / (2 * 0.32f * 0.32f));
                    float hx = px - lx * r * 0.42f, hy = py - ly * r * 0.42f;
                    float hs = 0.30f + 0.05f * r, hl = expf(-(hx * hx + hy * hy) / (2 * hs * hs));
                    float dirc = d > 1e-3f ? -(px * lx + py * ly) / d : 0;
                    float cres = in * expf(-(d - r * 0.68f) * (d - r * 0.68f) / (2 * 0.28f * 0.28f)) * fmaxf(0.0f, dirc);
                    v = in * 18.0f - 44.0f * rim * wr + 300.0f * hl * (0.6f + 0.4f * wr) + 95.0f * cres * wr;
                  }
                  acc += v;
                }
              float v = acc / 16.0f;
              int iv = (int)lroundf(v); iv = iv > 127 ? 127 : (iv < -127 ? -127 : iv);
              if (k < NR) spr[k][fy][fx][j * SPR + i] = (int8_t)iv;
              else ring[fy][fx][j * SPR + i] = (int8_t)iv;
            }
        }
  }

  static int to8(float v) { int i = (int)(v * 255.0f + 0.5f); return i < 0 ? 0 : (i > 255 ? 255 : i); }
  void buildColours(int cwi) {
    const gfx::Colorway& cw = gfx::colorway(cwi);
    const float* F = cw.field; const float* D = cw.deep; const float* B = cw.bright;
    for (int i = 0; i < 160; i++) {   // the liquid by height toward up: deep, warming toward the surface
      float t = smooth(-70.0f, 60.0f, (float)(i - 80));
      float c[3];
      for (int k = 0; k < 3; k++) c[k] = F[k] * 0.55f + (D[k] * 0.48f + B[k] * 0.11f) * (0.10f + 0.90f * t * t);   // a glow toward the light
      lR[i] = (uint8_t)to8(c[0]); lG[i] = (uint8_t)to8(c[1]); lB[i] = (uint8_t)to8(c[2]);
    }
    aRr = to8(F[0] * 0.55f); aGg = to8(F[1] * 0.55f); aBb = to8(F[2] * 0.55f);   // the air above: the glass, dark
    sR = to8(B[0] * 0.95f); sG = to8(B[1] * 0.95f); sB = to8(B[2] * 0.95f);       // the surface line
    for (int l = 0; l < 128; l++) {   // light -> bright, the hottest toward white
      float t = l / 127.0f, w = fmaxf(0.0f, t - 0.5f) * 0.9f, k = fminf(1.0f, t * 1.6f);
      bR2[l] = (uint16_t)to8(B[0] * k + w); bG2[l] = (uint16_t)to8(B[1] * k + w); bB2[l] = (uint16_t)to8(B[2] * k + w);
    }
  }
};
