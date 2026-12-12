// Mode "sapphire": the stone becomes a star sapphire cabochon (design notes, batch 3, section 30). Three
// sets of fine needles inside (at 0, 60 and 120 degrees) catch a light above you, and a six-ray star floats on the
// dome. Its centre is the reflection of a world-fixed light, so it glides opposite the lean and magnified (a +-8
// degree sway moves it ~25 px); a big lean slides it toward the rim, its rays bending round the dome as great
// circles. Concentric hexagonal growth zones inside the stone brighten where the rays cross them (the twist), and a
// faint silk sheen runs along the needles. A shake scatters the needles' light into a shimmer that settles in ~2 s.
//
// Technique: the cabochon is a sphere cap (radius RS px), so a pixel's normal is (x, y)/RS plus nz from a table by
// r^2. Per frame (float): the star centre c and, per needle set k, the unit normal P_k of the great circle through c
// across those needles. Per pixel (integer, incremental along the row): d_k = n.P_k for the three bands (a band
// profile table by |d|), n.c for the rays' fade and the centre glow (tables), plus the baked velvet body and the
// zone lines, through a 512-step colour ramp and the dome.
// Memory: ~58 KB, one block (two 25.6 KB per-pixel bakes, tables).
#pragma once
#include <math.h>
#include <string.h>
#include "../mode.h"
#include "../gfx.h"

class SapphireMode : public anim::Mode {
 public:
  SapphireMode() {
    for (int i = 0; i < PK_N; i++) {
      int c5 = i >> 3, c6 = i >> 2;
      if (c5 > 31) c5 = 31;
      if (c6 > 63) c6 = 63;
      pkR[i] = sw16((uint16_t)(c5 << 11)); pkG[i] = sw16((uint16_t)(c6 << 5)); pkB[i] = sw16((uint16_t)c5);
    }
    for (int q = 0; q <= 1600; q++) {
      float r2 = 4.0f * q / (RS * RS);
      nzT[q] = (int16_t)lroundf(4096.0f * sqrtf(r2 < 1 ? 1 - r2 : 0));
    }
    // the band across a needle set: a sharp core and a soft skirt, by |d| in 1/1024
    for (int i = 0; i < 256; i++) {
      float d = i / 1024.0f, a = d / 0.023f, b = d / 0.080f;
      float v = 215.0f * expf(-a * a) + 65.0f * expf(-b * b);
      bandT[i] = (uint8_t)(v > 255 ? 255 : v);
    }
    // by n.c (cos of the angle from the star centre), Q8 + 256: the rays' fade and the glows
    for (int i = 0; i <= 512; i++) {
      float dc = (i - 256) / 256.0f; dc = dc > 1 ? 1 : (dc < -1 ? -1 : dc);
      float th = acosf(dc), f = th / 0.95f, g = th / 0.075f, h = th / 0.50f;
      fadeT[i] = (uint8_t)lroundf(255.0f * (0.12f + 0.88f * expf(-f * f)));
      glowT[i] = (int16_t)lroundf(300.0f * expf(-g * g) + 95.0f * expf(-h * h));
    }
    uint32_t r = 0x9E3779B9u;
    for (int i = 0; i < 4096; i++) { r ^= r << 13; r ^= r >> 17; r ^= r << 5; noise[i] = (uint8_t)(r >> 24); }
  }
  const char* name() const override { return "sapphire"; }

  void setup(const anim::Setup& s) override {
    dome.setup(s.upX, s.upY, s.rtX, s.rtY);
    bool reorient = !baked || s.upX != upX || s.upY != upY || s.rtX != rtX || s.rtY != rtY;
    upX = s.upX; upY = s.upY; rtX = s.rtX; rtY = s.rtY;
    if (reorient) { bake(); baked = true; }
    buildRamp(s.colorway);
    if (!started) {
      target(s.downX, s.downY, hx, hy);
      sx = hx; sy = hy;
      started = true;
    }
    frame();
  }

  void step(const anim::Input& in) override {
    float dt = in.dt > 0.1f ? 0.1f : (in.dt < 0 ? 0 : in.dt);
    float tx, ty;
    target(in.gx, in.gy, tx, ty);
    // a little play, so the hand's tremor doesn't stir the star
    float dx = tx - hx, dy = ty - hy, m = sqrtf(dx * dx + dy * dy);
    if (m > PLAY) { float k = (m - PLAY) / m; hx += dx * k; hy += dy * k; }
    float a = 1.0f - expf(-dt / 0.28f);
    sx += (hx - sx) * a; sy += (hy - sy) * a;
    float sk = in.shake * 1.4f - 0.40f; sk = sk > 1 ? 1 : sk;
    shim *= expf(-dt / 0.45f);
    if (sk > shim) shim = sk;
    if (shim < 0.02f) shim = 0;
    seed = seed * 1664525u + 1013904223u;
    frame();
  }

  MODE_HOT void draw(uint16_t* fb) override {
    const gfx::RoundMask& msk = gfx::mask();
    const int sh = (int)(shim * 256.0f);
    const int nox = (seed >> 8) & 63, noy = (seed >> 16) & 63;
    for (int y = 0; y < gfx::W; y++) {
      uint16_t* o = fb + y * gfx::W;
      int L = msk.L[y], R = msk.R[y];
      if (L > R) { memset(o, 0, gfx::W * 2); continue; }
      for (int x = 0; x < L; x++) o[x] = 0;
      for (int x = R + 1; x < gfx::W; x++) o[x] = 0;
      int px = 2 * L - 159, py = 2 * y - 159, q2 = px * px + py * py;
      int32_t a0 = px * KX[0] + py * KY[0], a1 = px * KX[1] + py * KY[1], a2 = px * KX[2] + py * KY[2];
      int32_t ac = px * KX[3] + py * KY[3];
      const int32_t s0 = 2 * KX[0], s1 = 2 * KX[1], s2 = 2 * KX[2], sc = 2 * KX[3];
      const int32_t z0 = KZ[0], z1 = KZ[1], z2 = KZ[2], zc = KZ[3];
      const uint8_t* bs = base + y * gfx::W;
      const uint8_t* zl = zone + y * gfx::W;
      const uint8_t* nrow = noise + (((y + noy) & 63) << 6);
      const uint8_t* bay = gfx::BAYER[y & 3];
      int hyr = dome.hly[y] * 26;
      for (int x = L; x <= R; x++, q2 += 4 * px + 4, px += 2, a0 += s0, a1 += s1, a2 += s2, ac += sc) {
        int qv = q2 >> 4; if (qv > 1600) qv = 1600;
        int nz = nzT[qv];
        int d0 = a0 + nz * z0, d1 = a1 + nz * z1, d2 = a2 + nz * z2;
        d0 = (d0 < 0 ? -d0 : d0) >> 14; d1 = (d1 < 0 ? -d1 : d1) >> 14; d2 = (d2 < 0 ? -d2 : d2) >> 14;
        int b = (d0 < 256 ? bandT[d0] : 0) + (d1 < 256 ? bandT[d1] : 0) + (d2 < 256 ? bandT[d2] : 0);
        int ci = ((ac + nz * zc) >> 16) + 256; ci = ci < 0 ? 0 : (ci > 512 ? 512 : ci);
        int rays = (b * fadeT[ci]) >> 8;
        if (sh) rays += (rays * (nrow[(x + nox) & 63] - 128) * sh) >> 15;
        int v = bs[x] + rays + glowT[ci] + ((b * zl[x]) >> 10);
        v = v < 0 ? 0 : (v > 511 ? 511 : v);
        const uint8_t* c = ramp[v];
        int s = dome.vig[qv], hl = (dome.hlx[x] * hyr) >> 16;
        int dd = bay[x & 3], dh = dd >> 1;
        o[x] = pkR[((c[0] * s) >> 8) + hl + dh] | pkG[((c[1] * s) >> 8) + hl + (dd >> 2)] | pkB[((c[2] * s) >> 8) + hl + dh];
      }
    }
  }

 private:
  static const int N = gfx::W * gfx::W, PK_N = 300;
  static constexpr float RS = 90.0f;     // the cabochon's sphere radius, px (rim normal ~ 60 degrees from the view)
  static constexpr float GAIN = 88.0f;   // star travel, px per g of (boosted) lean
  static constexpr float LIM = 64.0f;    // soft limit of the star's travel from the centre, px
  static constexpr float PLAY = 0.5f;    // px

  uint8_t base[N];        // the velvet body: depth zoning, silk sheen (0..~110 on the ramp)
  uint8_t zone[N];        // the growth-zone lines (0..255): they light up where a ray crosses
  uint8_t ramp[512][3];
  uint8_t bandT[256], fadeT[513];
  int16_t glowT[513];
  int16_t nzT[1601];
  uint8_t noise[4096];
  uint16_t pkR[PK_N], pkG[PK_N], pkB[PK_N];
  int32_t KX[4], KY[4], KZ[4];   // per band (and [3] for the centre): n.P in Q24 from px, py (half pixels) and nz Q12
  gfx::Dome dome;
  float sx = 0, sy = 0, hx = 0, hy = 0, shim = 0;
  uint32_t seed = 1;
  int upX = 0, upY = -1, rtX = 1, rtY = 0;
  bool baked = false, started = false;

  static uint16_t sw16(uint16_t c) { return (uint16_t)((c >> 8) | (c << 8)); }
  static uint8_t to8(float v) { int i = (int)(v * 255.0f + 0.5f); return (uint8_t)(i < 0 ? 0 : (i > 255 ? 255 : i)); }

  // where the star sits for this gravity, screen px from the centre: opposite the lean, magnified, a soft limit
  void target(float gx, float gy, float& tx, float& ty) const {
    float lx = gx + upX, ly = gy + upY;            // the lean: gravity minus hanging straight
    float ox = -GAIN * lx + 9.0f * upX, oy = -GAIN * ly + 9.0f * upY;   // at rest, a touch above the centre
    float m = sqrtf(ox * ox + oy * oy);
    if (m > 1e-3f) { float k = LIM * tanhf(m / LIM) / m; ox *= k; oy *= k; }
    tx = ox; ty = oy;
  }

  // per frame (float): the star centre's normal, each needle set's great circle, as integer coefficients
  void frame() {
    float cx = sx / RS, cy = sy / RS, cz = sqrtf(fmaxf(0.02f, 1.0f - cx * cx - cy * cy));
    float cm = sqrtf(cx * cx + cy * cy + cz * cz); cx /= cm; cy /= cm; cz /= cm;
    const float S = 16777216.0f / (2.0f * RS);
    for (int k = 0; k < 3; k++) {
      // needles along t_k in the pendant's plane (0, 60, 120 degrees from its right)
      float an = k * 1.0471976f, ca = cosf(an), sa = sinf(an);
      float tx = ca * rtX + sa * upX, ty = ca * rtY + sa * upY;
      float d = tx * cx + ty * cy;
      float px = tx - d * cx, py = ty - d * cy, pz = -d * cz, pm = sqrtf(px * px + py * py + pz * pz);
      px /= pm; py /= pm; pz /= pm;
      KX[k] = (int32_t)lroundf(px * S); KY[k] = (int32_t)lroundf(py * S); KZ[k] = (int32_t)lroundf(pz * 4096.0f);
    }
    KX[3] = (int32_t)lroundf(cx * S); KY[3] = (int32_t)lroundf(cy * S); KZ[3] = (int32_t)lroundf(cz * 4096.0f);
  }

  void buildRamp(int cwi) {
    const gfx::Colorway& cw = gfx::colorway(cwi);
    for (int i = 0; i < 512; i++)
      for (int ch = 0; ch < 3; ch++) {
        float F = cw.field[ch], D = cw.deep[ch], B = cw.bright[ch], v;
        if (i < 90) { float t = i / 90.0f; v = F * 0.8f + (D - F * 0.8f) * t; }
        else if (i < 260) { float t = (i - 90) / 170.0f; v = D + (B - D) * powf(t, 1.15f); }
        else if (i < 420) { float t = (i - 260) / 160.0f; v = B + (1.0f - B) * 0.70f * t; }
        else { float t = (i - 420) / 91.0f; v = B + (1.0f - B) * (0.70f + 0.30f * t); }
        ramp[i][ch] = to8(v);
      }
  }

  // the stone's body (setup, float): velvet, hexagonal growth zones, the silk sheen along the needles
  void bake() {
    static const float ZB[10] = {7.5f, 13.0f, 19.5f, 25.0f, 32.5f, 38.5f, 46.0f, 53.0f, 61.5f, 69.0f};
    static const float ZS[10] = {0.9f, 0.6f, 1.0f, 0.5f, 0.8f, 1.0f, 0.55f, 0.9f, 0.7f, 0.85f};
    float nxk[3], nyk[3];
    for (int k = 0; k < 3; k++) { float a = 0.5236f + k * 1.0471976f; nxk[k] = cosf(a); nyk[k] = sinf(a); }
    uint32_t r = 0x51ED270Bu;
    for (int y = 0; y < gfx::W; y++)
      for (int x = 0; x < gfx::W; x++) {
        float dx = x + 0.5f - 80.0f, dy = y + 0.5f - 80.0f;
        float u = dx * rtX + dy * rtY, v = dx * upX + dy * upY, r2 = (u * u + v * v) / 6400.0f;
        float h = 0;
        for (int k = 0; k < 3; k++) { float p = fabsf(u * nxk[k] + v * nyk[k]); h = p > h ? p : h; }
        h *= 1.08f;
        int zi = 0; while (zi < 10 && h > ZB[zi]) zi++;
        float line = 0;
        for (int k = 0; k < 10; k++) { float e = (h - ZB[k]) / 1.3f; line += ZS[k] * expf(-e * e); }
        float tone = (zi & 1) ? 7.0f : -6.0f;
        float sheen = 0;
        for (int k = 0; k < 3; k++) {
          float a = k * 1.0471976f, ta = u * cosf(a) + v * sinf(a), tp = -u * sinf(a) + v * cosf(a);
          sheen += sinf(tp * 6.2832f / 2.6f + 1.6f * sinf(ta * 0.09f + 2.1f * k));
        }
        r ^= r << 13; r ^= r >> 17; r ^= r << 5;
        float b = 40.0f + 26.0f * (1.0f - r2) + tone + 7.0f * line + 2.2f * sheen + ((int)(r >> 24) - 128) / 96.0f;
        base[y * gfx::W + x] = (uint8_t)(b < 0 ? 0 : (b > 255 ? 255 : b));
        zone[y * gfx::W + x] = (uint8_t)fminf(255.0f, 255.0f * line);
      }
  }
};
