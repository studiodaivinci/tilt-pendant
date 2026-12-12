// Mode "level": a soft glowing bubble that floats against gravity like the bubble of a spirit level. Hanging, it
// rides the top of the rim and slides as the wearer leans; lying face up it drifts to the centre. A small demo of
// the mode interface: a precomputed background (gfx::Dome::background) plus one lit sprite drawn over it.
// Memory: ~56 KB while active (mostly the 51 KB background). Draw: a memcpy plus a ~72x72 px box.
#pragma once
#include <math.h>
#include <string.h>
#include "../mode.h"
#include "../gfx.h"

class LevelMode : public anim::Mode {
 public:
  const char* name() const override { return "level"; }

  void setup(const anim::Setup& s) override {
    pal = gfx::palette(s.colorway);
    dome.setup(s.upX, s.upY, s.rtX, s.rtY);
    dome.background(s.colorway, bg);
    // the specular glint sits up and to the left inside the bubble, toward the dome's highlight
    float hx = -0.75f * s.rtX + 1.0f * s.upX, hy = -0.75f * s.rtY + 1.0f * s.upY, hl = sqrtf(hx * hx + hy * hy);
    specDx = (int)(hx / hl * 0.42f * RB * 16.0f); specDy = (int)(hy / hl * 0.42f * RB * 16.0f);
    for (int q = 0; q <= REACH * REACH; q++) {
      float r = sqrtf((float)q);
      float ring = expf(-((r - RB) / 1.4f) * ((r - RB) / 1.4f));
      float body = r < RB ? 0.26f + 0.22f * powf(r / RB, 4.0f) : 0.0f;
      float glow = r < RB ? 0.30f : 0.30f * expf(-((r - RB) / 8.0f) * ((r - RB) / 8.0f));
      float c = fminf(body + glow + 0.70f * ring, 1.0f);
      tint[q] = (uint8_t)(c * 255.0f + 0.5f);
      white[q] = (uint8_t)(70.0f * ring * ring + 0.5f);
    }
    for (int q = 0; q < SPEC_N; q++) spec[q] = (uint8_t)(150.0f * expf(-q / 7.0f) + 0.5f);
    if (!started) { target(s.downX, s.downY, px, py); vx = vy = 0; started = true; }
  }

  void step(const anim::Input& in) override {
    float tx, ty;
    target(in.gx, in.gy, tx, ty);
    float dt = in.dt > 0.1f ? 0.1f : in.dt;
    // a soft spring: the bubble glides after its target and settles without bouncing
    const float W0 = 9.0f, Z = 0.9f;
    vx += (W0 * W0 * (tx - px) - 2.0f * Z * W0 * vx) * dt;
    vy += (W0 * W0 * (ty - py) - 2.0f * Z * W0 * vy) * dt;
    px += vx * dt; py += vy * dt;
  }

  void draw(uint16_t* fb) override {
    memcpy(fb, bg, sizeof bg);
    const gfx::RoundMask& m = gfx::mask();
    int cx = (int)((80.0f + px) * 16.0f + 0.5f), cy = (int)((80.0f + py) * 16.0f + 0.5f);   // Q4 px
    int sx = cx + specDx, sy = cy + specDy;
    int x0 = (cx >> 4) - REACH, x1 = (cx >> 4) + REACH, y0 = (cy >> 4) - REACH, y1 = (cy >> 4) + REACH;
    if (y0 < 0) y0 = 0; if (y1 > 159) y1 = 159;
    for (int y = y0; y <= y1; y++) {
      int L = m.L[y] > x0 ? m.L[y] : x0, R = m.R[y] < x1 ? m.R[y] : x1;
      int dy = (y << 4) + 8 - cy, dy2 = dy * dy, ey = (y << 4) + 8 - sy, ey2 = ey * ey;
      uint16_t* o = fb + y * gfx::W;
      for (int x = L; x <= R; x++) {
        int dx = (x << 4) + 8 - cx;
        int q = (dx * dx + dy2) >> 8;                       // squared distance, px^2
        if (q > REACH * REACH) continue;
        int ex = (x << 4) + 8 - sx, e = (ex * ex + ey2) >> 8;
        int sh = dome.shade(x, y);
        int a = (tint[q] * sh) >> 8;
        int w = ((white[q] + (e < SPEC_N ? spec[e] : 0)) * sh) >> 8;
        int r, g, b;
        gfx::unpack(o[x], r, g, b);
        o[x] = gfx::pack(r + ((pal.bright[0] * a) >> 8) + w, g + ((pal.bright[1] * a) >> 8) + w,
                         b + ((pal.bright[2] * a) >> 8) + w, x, y);
      }
    }
  }

 private:
  static const int RB = 14;       // bubble radius, px
  static const int REACH = 36;    // its glow reaches this far from its centre, px
  static const int SPEC_N = 64;   // the glint's extent, px^2
  static constexpr float RMAX = 50.0f;   // furthest the bubble's centre goes from the screen's centre, px

  uint16_t bg[gfx::W * gfx::W];
  uint8_t tint[REACH * REACH + 1], white[REACH * REACH + 1], spec[SPEC_N];
  gfx::Dome dome;
  gfx::Palette pal;
  int specDx = 0, specDy = 0;
  float px = 0, py = 0, vx = 0, vy = 0;   // bubble centre relative to the screen centre (px), and its velocity
  bool started = false;

  // where the bubble wants to be: against gravity, at the rim while hanging, toward the centre as it lies flat
  static void target(float gx, float gy, float& tx, float& ty) {
    float m = sqrtf(gx * gx + gy * gy);
    if (m < 1e-4f) { tx = ty = 0; return; }
    float r = RMAX * fminf(1.0f, m * 1.4f);
    tx = -gx / m * r; ty = -gy / m * r;
  }
};
