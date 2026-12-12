// Mode "stars": Star flight, falling through a star field at light speed (design notes, 2026-12-10; the maker:
// "flying through the universe at light speed").
//
// Technique: STARS points in a tunnel ahead, each with a fixed offset from the line of flight and a depth z that runs
// from 1 (far) toward 0. On screen a star sits at heading + offset / z, so it creeps away from the centre, then
// rushes. It is drawn as a long exposure: a line from where it was a moment ago (z + the exposure's travel) to where
// it is, white-hot at the head and cooling to nothing through the colourway along the tail. One byte of light per
// pixel, added up, then a 256-entry ramp (deep -> bright -> white) laid over the dark field.
// The flight: it opens on near-still points, then the jump (~2 s: the points stretch into lines and the far end
// starts to glow), then light speed; every ~half minute it eases down to points for a breath and jumps again.
// The lean steers: the point everything comes from slides toward the low side (and up or down as the pendant tips
// forward or back) and the field banks a little with it. A shake is a push: longer, faster, brighter, easing back.
// Integer per star and per pixel; a few dozen float operations a frame. Memory: ~82 KB, one block.
#pragma once
#include <math.h>
#include <stdio.h>
#include <string.h>
#include "../mode.h"
#include "../gfx.h"

class StarsMode : public anim::Mode {
 public:
  const char* name() const override { return "stars"; }

  void setup(const anim::Setup& s) override {
    gfx::Dome dome;
    dome.setup(s.upX, s.upY, s.rtX, s.rtY);
    dome.background(s.colorway, bg);
    memcpy(vig, dome.vig, sizeof(vig));
    upx = s.upX; upy = s.upY; rtx = s.rtX; rty = s.rtY;
    const gfx::Colorway& c = gfx::colorway(s.colorway);
    for (int i = 0; i < 256; i++) {   // light -> colour, added over the field: deep, then bright, then white-hot
      float t = i / 255.0f;
      float a = t * 1.35f; if (a > 1) a = 1;
      float m = t < 0.30f ? t / 0.30f : 1.0f;                 // how far the hue has come from deep to bright
      float h = t < 0.62f ? 0 : (t - 0.62f) / 0.38f; h = h * h * (3 - 2 * h);
      for (int k = 0; k < 3; k++) {
        float hue = c.deep[k] * 1.5f * (1 - m) + c.bright[k] * m;
        float v = hue * a; v += (1.0f - v) * 0.88f * h;
        ramp[i][k] = (uint8_t)(255.0f * (v > 1 ? 1 : v) + 0.5f);
      }
    }
    for (int i = 0; i <= GR; i++) { float t = (float)i / GR, w = 1 - t * t; glow[i] = (uint8_t)(255.0f * w * w * w + 0.5f); }
    if (!started) {
      for (int i = 0; i < STARS; i++) spawn(st[i], true);
      started = true;
    }
  }

  void step(const anim::Input& in) override {
    float dt = in.dt > 0.1f ? 0.1f : (in.dt < 0 ? 0 : in.dt);
    // the flight plan: points, jump, light speed, ease down, points, ...
    clock += dt;
    if (!warp && clock > REST_S) { warp = true; clock = 0; }
    else if (warp && clock > WARP_S) { warp = false; clock = 0; }
    w += warp ? dt / JUMP_S : -dt / DROP_S;
    w = w < 0 ? 0 : (w > 1 ? 1 : w);
    float k = in.shake > push ? 1 - expf(-dt / 0.10f) : 1 - expf(-dt / 1.3f);
    push += ((in.shake > 1 ? 1 : in.shake) - push) * k;
    float e = w * w * (3 - 2 * w), e2 = e * e;
    float v = V_REST + (V_WARP - V_REST) * e2 + 0.22f * push;
    float ex = 0.02f + (EXPOSE - 0.02f) * e2 + 0.22f * push;
    // steering: the lean away from hanging straight, sideways, and the tip forward or back
    float side = in.gx * rtx + in.gy * rty, tip = in.rawZ;
    if (tip > 0.6f) tip = 0.6f; if (tip < -0.6f) tip = -0.6f;
    float a = 1 - expf(-dt / 0.22f);
    sx += (side - sx) * a; sy += (tip - sy) * a;
    float ox = sx * STEER, oy = sy * 55.0f, m = sqrtf(ox * ox + oy * oy);
    if (m > OFFMAX) { ox *= OFFMAX / m; oy *= OFFMAX / m; }
    cx = (int)((79.5f + ox * rtx + oy * upx) * 256); cy = (int)((79.5f + ox * rty + oy * upy) * 256);
    roll += dt * 0.010f;
    if (roll > 1) roll -= 1;
    uint16_t ang = (uint16_t)(int)((roll + sx * BANK) * 65536.0f);
    cs = gfx::icos(ang); sn = gfx::isin(ang);
    int dz = (int)(v * dt * 65536), len = (int)(v * ex * 65536) + 1;
    tail = len;
    base = (int)(130 + 190 * (1 - e2));   // points need more light than lines to read as stars
    gl = (int)(4 + 26 * e2 + 26 * push);
    for (int i = 0; i < STARS; i++) { st[i].z -= dz; if (st[i].z < ZMIN) spawn(st[i], false); }
  }

  MODE_HOT void draw(uint16_t* fb) override {
    memset(lum, 0, sizeof(lum));
    // the far light everything comes out of
    {
      int x0 = cx >> 8, y0 = cy >> 8;
      for (int y = y0 - GR; y <= y0 + GR; y++) {
        if ((unsigned)y >= 160u) continue;
        uint8_t* o = lum + y * 160;
        int gy = (glow[y < y0 ? y0 - y : y - y0] * gl) >> 8;
        if (!gy) continue;
        for (int x = x0 - GR; x <= x0 + GR; x++)
          if ((unsigned)x < 160u) o[x] = (uint8_t)((glow[x < x0 ? x0 - x : x - x0] * gy) >> 8);
      }
    }
    for (int i = 0; i < STARS; i++) {
      Star& s = st[i];
      if (s.z >= FAR) continue;
      int rx = (s.x * cs - s.y * sn) >> 14, ry = (s.x * sn + s.y * cs) >> 14;   // Q4 px at the far plane
      int q = s.z, kh = (1 << 28) / q, kt = (1 << 28) / (q + tail);             // 4096 / z
      int hx = cx + ((rx * kh) >> 8), hy = cy + ((ry * kh) >> 8);              // Q8 px
      int tx = cx + ((rx * kt) >> 8), ty = cy + ((ry * kt) >> 8);
      if (tx < 0 || ty < 0 || tx >= 159 * 256 || ty >= 159 * 256 || out(tx, ty)) { spawn(s, false); continue; }
      int in = FAR - q; in = in > (FAR >> 2) ? 256 : (in << 8) / (FAR >> 2);   // fade in at the far end
      int near = base + ((FAR - q) * 126 >> 16);                               // a little brighter as it nears
      int pk = (((s.mag * in) >> 8) * near) >> 8;
      if (pk > 255) pk = 255;
      streak(tx, ty, hx, hy, pk);
      if (s.big) {   // the few near stars: a thicker line
        int ax = hx - tx, ay = hy - ty; if (ax < 0) ax = -ax; if (ay < 0) ay = -ay;
        int ox = ax >= ay ? 0 : 200, oy = ax >= ay ? 200 : 0;
        streak(tx + ox, ty + oy, hx + ox, hy + oy, (pk * 150) >> 8);
        streak(tx - ox, ty - oy, hx - ox, hy - oy, (pk * 150) >> 8);
      }
    }
    const gfx::RoundMask& m = gfx::mask();
    for (int y = 0; y < 160; y++) {
      uint16_t* o = fb + y * 160;
      const uint16_t* b = bg + y * 160;
      const uint8_t* l = lum + y * 160;
      memcpy(o, b, 320);
      int ry = 2 * y - 159;
      for (int x = m.L[y]; x <= m.R[y]; x++) {
        int i = l[x];
        if (!i) continue;
        int rx = 2 * x - 159, qv = (rx * rx + ry * ry) >> 4;
        int sh = vig[qv > 1600 ? 1600 : qv], r, g, bl;
        gfx::unpack(b[x], r, g, bl);
        o[x] = gfx::pack(r + ((ramp[i][0] * sh) >> 8), g + ((ramp[i][1] * sh) >> 8), bl + ((ramp[i][2] * sh) >> 8), x, y);
      }
    }
  }

 private:
  static const int STARS = 270;
  static const int FAR = 65536;            // depth 1.0
  static const int ZMIN = 2200;
  static const int GR = 62;                // radius of the far light, px
  static constexpr float REST_S = 1.3f;    // points
  static constexpr float JUMP_S = 2.2f;    // points -> light speed
  static constexpr float WARP_S = 30.0f;   // from the jump's start to easing down again
  static constexpr float DROP_S = 2.6f;    // light speed -> points
  static constexpr float V_REST = 0.035f, V_WARP = 0.30f;   // depths per second
  static constexpr float EXPOSE = 0.80f;   // how long each line's exposure is at light speed (s)
  static constexpr float STEER = 115.0f;   // px per g of lean
  static constexpr float OFFMAX = 46.0f;
  static constexpr float BANK = 0.10f;     // turns per g of lean

  struct Star { int16_t x, y; int32_t z; uint8_t mag, big; };   // offset from the flight line at the far plane, Q4 px
  uint16_t bg[160 * 160];
  uint8_t lum[160 * 160];
  uint8_t ramp[256][3], vig[1601], glow[GR + 1];
  Star st[STARS];
  float upx = 0, upy = -1, rtx = 1, rty = 0;
  float clock = 0, w = 0, push = 0, sx = 0, sy = 0, roll = 0;
  bool warp = false, started = false;
  int cx = 79 * 256, cy = 79 * 256, cs = 16384, sn = 0, tail = 1, gl = 0, base = 256;
  uint32_t rng = 0x9E3779B9u;

  inline uint32_t rnd() { rng ^= rng << 13; rng ^= rng >> 17; rng ^= rng << 5; return rng; }
  static inline bool out(int x, int y) { int a = (x >> 8) - 80, b = (y >> 8) - 80; return a * a + b * b > 81 * 81; }

  void spawn(Star& s, bool any) {
    uint16_t a = (uint16_t)rnd();
    int u = (int)(rnd() & 1023);
    int r = 7 * 16 + ((u * (512 + (u >> 1))) >> 10) * 64 * 16 / 1024;      // 7..71 px, more of them near the line
    s.x = (int16_t)((r * gfx::icos(a)) >> 14); s.y = (int16_t)((r * gfx::isin(a)) >> 14);
    s.z = any ? 9000 + (int)(rnd() % 60000) : FAR + (int)(rnd() & 16383);
    int k = (int)(rnd() & 127);
    s.big = k < 9;
    s.mag = (uint8_t)(k < 9 ? 255 : (k < 56 ? 210 + (k & 31) : 120 + (k & 63)));
  }

  inline void add(int x, int y, int v) {
    uint8_t& p = lum[y * 160 + x];
    int t = p + v; p = (uint8_t)(t > 255 ? 255 : t);
  }
  // a soft dot that moves smoothly between pixels
  inline void dot(int x, int y, int v) {
    int xi = x >> 8, yi = y >> 8, fx = x & 255, fy = y & 255;
    if ((unsigned)xi >= 159u || (unsigned)yi >= 159u) return;
    int a = (v * fx) >> 8, b = v - a;
    add(xi, yi, (b * (256 - fy)) >> 8); add(xi + 1, yi, (a * (256 - fy)) >> 8);
    add(xi, yi + 1, (b * fy) >> 8); add(xi + 1, yi + 1, (a * fy) >> 8);
  }
  // an antialiased line from the tail (dark) to the head (pk), then the head itself
  MODE_HOT void streak(int x0, int y0, int x1, int y1, int pk) {
    int dx = x1 - x0, dy = y1 - y0, ax = dx < 0 ? -dx : dx, ay = dy < 0 ? -dy : dy;
    int n = (ax > ay ? ax : ay) >> 8;
    if (n > 0) {
      if (n > 200) n = 200;
      int sxx = ax >= ay ? (dx < 0 ? -256 : 256) : dx / (n + 1), syy = ax >= ay ? dy / (n + 1) : (dy < 0 ? -256 : 256);
      if (ax >= ay) syy = (int)(((int64_t)dy << 8) / ax); else sxx = (int)(((int64_t)dx << 8) / ay);
      int x = x0, y = y0, t = 0, dt = 65536 / n;
      const bool steep = ay > ax;
      for (int i = 0; i < n; i++, x += sxx, y += syy, t += dt) {
        int xi = x >> 8, yi = y >> 8;
        if ((unsigned)xi >= 159u || (unsigned)yi >= 159u) return;
        int q = t >> 8, v = (pk * ((q * (q + 512)) / 768)) >> 8;
        if (v < 2) continue;
        uint8_t* p = lum + yi * 160 + xi;
        int f = steep ? (x & 255) : (y & 255), b = (v * f) >> 8;
        int c = *p + v - b; *p = (uint8_t)(c > 255 ? 255 : c);
        p += steep ? 1 : 160;
        c = *p + b; *p = (uint8_t)(c > 255 ? 255 : c);
      }
    }
    dot(x1, y1, pk);
  }
};
