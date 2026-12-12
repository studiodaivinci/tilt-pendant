// Mode "moire": two fine veils of rings laid over each other (design notes, batch 2, section 13). One veil is
// fixed; the other is slid by the lean, and where they overlap giant soft fringes bloom: their angle follows the
// direction of the lean and their number its size, so the smallest lean turns and multiplies them (a lever). At rest
// a small offset keeps three or four fringes showing; it turns very slowly (once in ~4 minutes) and breathes, so the
// picture drifts when perfectly still. A shake jiggles the veil on a spring and it settles.
//
// Technique: two Fresnel zone plates, phase = k r^2 in turns as uint32 (wrapping is free), stepped per pixel with
// first and second differences (no squares, no roots). The fringes are the phase difference through a colour ramp
// (strong); each plate's own rings are a faint cosine on top. Plate 2's scale differs by 4%, which curves the
// fringes gently. The offset has ~0.6 px of play and ~0.5 s of smoothing, so hand tremor doesn't move the rings.
// Memory: ~7 KB (pack tables, ramp, the dome).
#pragma once
#include <math.h>
#include <string.h>
#include "../mode.h"
#include "../gfx.h"

class MoireMode : public anim::Mode {
 public:
  MoireMode() {
    for (int i = 0; i < PK_N; i++) {
      int v = i - PK_OFF, c5 = v >> 3, c6 = v >> 2;
      c5 = c5 < 0 ? 0 : (c5 > 31 ? 31 : c5); c6 = c6 < 0 ? 0 : (c6 > 63 ? 63 : c6);
      pkR[i] = sw16((uint16_t)(c5 << 11)); pkG[i] = sw16((uint16_t)(c6 << 5)); pkB[i] = sw16((uint16_t)c5);
    }
    for (int i = 0; i < 256; i++) cosT[i] = (int8_t)lroundf(127.0f * cosf(i * 6.2831853f / 256.0f));
  }
  const char* name() const override { return "moire"; }

  void setup(const anim::Setup& s) override {
    dome.setup(s.upX, s.upY, s.rtX, s.rtY);
    upX = s.upX; upY = s.upY; rtX = s.rtX; rtY = s.rtY;
    buildColors(s.colorway);
    if (!started) {
      leanTarget(s.downX, s.downY, hx, hy);
      ox = hx; oy = hy; vx = vy = 0;
      started = true;
    }
    place();
  }

  void step(const anim::Input& in) override {
    float dt = in.dt > 0.1f ? 0.1f : (in.dt < 0 ? 0 : in.dt);
    tsec += dt;
    float tx, ty;
    leanTarget(in.gx, in.gy, tx, ty);
    // play: the held offset moves only once the target is more than PLAY px away
    float dx = tx - hx, dy = ty - hy, dm = sqrtf(dx * dx + dy * dy);
    const float PLAY = 0.6f;
    if (dm > PLAY) { float k = (dm - PLAY) / dm; hx += dx * k; hy += dy * k; }
    // a soft follower (~0.5 s, critically damped) plus a shake that kicks it
    const float W0 = 1.0f / 0.25f;
    float ax = W0 * W0 * (hx - ox) - 2.0f * W0 * vx, ay = W0 * W0 * (hy - oy) - 2.0f * W0 * vy;
    if (in.shake > 0.30f) {
      float sk = ((in.shake > 1.2f ? 1.2f : in.shake) - 0.30f) * 380.0f;
      ax += (rnd() - 0.5f) * sk; ay += (rnd() - 0.5f) * sk;
    }
    vx += ax * dt; vy += ay * dt;
    ox += vx * dt; oy += vy * dt;
    place();
  }

  MODE_HOT void draw(uint16_t* fb) override {
    const gfx::RoundMask& m = gfx::mask();
    const uint16_t *pr = pkR + PK_OFF, *pg = pkG + PK_OFF, *pb = pkB + PK_OFF;
    const uint32_t K1 = KA, K2 = KB, D1 = 2 * KA, D2 = 2 * KB;
    for (int y = 0; y < gfx::W; y++) {
      uint16_t* o = fb + y * gfx::W;
      int L = m.L[y], R = m.R[y];
      if (L > R) { memset(o, 0, gfx::W * 2); continue; }
      for (int x = 0; x < L; x++) o[x] = 0;
      for (int x = R + 1; x < gfx::W; x++) o[x] = 0;
      // each plate's phase at the row's first pixel and its first difference (Q8 px offsets, 64-bit once per row)
      int32_t ax1 = L * 256 + 128 - c1x, ay1 = y * 256 + 128 - c1y;
      int32_t ax2 = L * 256 + 128 - c2x, ay2 = y * 256 + 128 - c2y;
      uint32_t p1 = (uint32_t)(((int64_t)K1 * ((int64_t)ax1 * ax1 + (int64_t)ay1 * ay1)) >> 16);
      uint32_t p2 = (uint32_t)(((int64_t)K2 * ((int64_t)ax2 * ax2 + (int64_t)ay2 * ay2)) >> 16);
      uint32_t s1 = (uint32_t)(((int64_t)K1 * (2 * ax1 + 256)) >> 8);
      uint32_t s2 = (uint32_t)(((int64_t)K2 * (2 * ax2 + 256)) >> 8);
      int rx = 2 * L - 159, q2 = rx * rx + (2 * y - 159) * (2 * y - 159), hyr = dome.hly[y] * 26;
      const uint8_t* bay = gfx::BAYER[y & 3];
      for (int x = L; x <= R; x++, q2 += 4 * rx + 4, rx += 2) {
        const uint8_t* c = ramp[(p1 - p2) >> 24];
        int f1 = cosT[p1 >> 24], f2 = cosT[p2 >> 24];
        int r = c[0] + ((f1 * ring1[0] + f2 * ring2[0]) >> 7);
        int g = c[1] + ((f1 * ring1[1] + f2 * ring2[1]) >> 7);
        int b = c[2] + ((f1 * ring1[2] + f2 * ring2[2]) >> 7);
        p1 += s1; s1 += D1; p2 += s2; s2 += D2;
        int qv = q2 >> 4, sh = dome.vig[qv > 1600 ? 1600 : qv], hl = (dome.hlx[x] * hyr) >> 16;
        int d = bay[x & 3], d1 = d >> 1;
        o[x] = pr[((r * sh) >> 8) + hl + d1] | pg[((g * sh) >> 8) + hl + (d >> 2)] | pb[((b * sh) >> 8) + hl + d1];
      }
    }
  }

 private:
  static const int PK_OFF = 256, PK_N = 768;
  // ring scale: turns per px^2 (Q32). 0.0016 -> a ring period of ~3.9 px at the rim
  static const uint32_t KA = 6871948u;              // 0.0016 * 2^32
  static const uint32_t KB = 7146826u;              // 4% finer: curves the fringes a little
  static constexpr float GAIN = 30.0f;              // px of offset per g of (boosted) lean
  static constexpr float REST = 6.5f;               // the resting offset, px

  uint16_t pkR[PK_N], pkG[PK_N], pkB[PK_N];
  int8_t cosT[256];
  uint8_t ramp[256][3];
  int ring1[3], ring2[3];
  gfx::Dome dome;
  float hx = 0, hy = 0, ox = 0, oy = 0, vx = 0, vy = 0, tsec = 0;
  int32_t c1x = 80 << 8, c1y = 80 << 8, c2x = 80 << 8, c2y = 80 << 8;   // plate centres, Q8 px
  int upX = 0, upY = -1, rtX = 1, rtY = 0;
  uint32_t rng = 0x6C8E9CF5u;
  bool started = false;

  static uint16_t sw16(uint16_t c) { return (uint16_t)((c >> 8) | (c << 8)); }
  static uint8_t to8(float v) { int i = (int)(v * 255.0f + 0.5f); return (uint8_t)(i < 0 ? 0 : (i > 255 ? 255 : i)); }
  float rnd() { rng ^= rng << 13; rng ^= rng >> 17; rng ^= rng << 5; return (rng >> 8) * (1.0f / 16777216.0f); }

  // the lean's part of the offset (screen px): how far down has swung from hanging straight, soft-limited
  void leanTarget(float gx, float gy, float& tx, float& ty) const {
    float ex = gx + upX, ey = gy + upY;            // g minus the rest direction (-up)
    float em = sqrtf(ex * ex + ey * ey), lim = 18.0f;
    float k = em > 1e-5f ? lim * tanhf(em * GAIN / lim) / em : GAIN;
    tx = ex * k; ty = ey * k;
  }

  void place() {
    // the resting offset turns once in ~4 minutes and breathes between ~5.5 and ~7.5 px
    float a = tsec * 6.2831853f / 220.0f, rr = REST + 1.1f * sinf(tsec * 6.2831853f / 61.0f);
    float rxv = rr * cosf(a), ryv = rr * sinf(a);
    float px = rxv + ox, py = ryv + oy;
    // plate 1 fixed at the centre, plate 2 offset
    c1x = 80 << 8; c1y = 80 << 8;
    c2x = (80 << 8) + (int32_t)lroundf(px * 256.0f); c2y = (80 << 8) + (int32_t)lroundf(py * 256.0f);
  }

  void buildColors(int cwi) {
    const gfx::Colorway& cw = gfx::colorway(cwi);
    for (int i = 0; i < 256; i++) {
      float v = 0.5f + 0.5f * cosf(i * 6.2831853f / 256.0f);     // 1 where the veils agree
      float t = v * v * (3 - 2 * v);
      for (int ch = 0; ch < 3; ch++) {
        float F = cw.field[ch] * 1.1f + 0.008f, D = cw.deep[ch], B = cw.bright[ch];
        float c = t < 0.55f ? F + (D - F) * (t / 0.55f) : D + (B - D) * ((t - 0.55f) / 0.45f);
        c += (1.0f - B) * 0.18f * (t > 0.85f ? (t - 0.85f) / 0.15f : 0);   // a soft hot core
        ramp[i][ch] = to8(c);
      }
    }
    for (int ch = 0; ch < 3; ch++) {   // the fine rings: faint, the moving veil a touch brighter
      ring1[ch] = (int)lroundf(255.0f * (cw.deep[ch] * 0.05f + 0.005f));
      ring2[ch] = (int)lroundf(255.0f * (cw.bright[ch] * 0.035f + 0.002f));
    }
  }
};
