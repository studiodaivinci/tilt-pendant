// Mode "pixels": the fluid as loose pixels (design notes, 2026-12-10; the maker: "you can see each individual
// pixel and you can see how that pixel moves within the fluid").
//
// Technique: the fluid's own FLIP solver (fluid.h, a second instance), with none of the smoothing on top: every
// particle is one hard 3 x 3 px square, drawn where it is, so nothing is merged and each can be followed. Each has
// its own shade for life, and ~5 % are white markers for the eye to ride along with. Light follows the motion (sea
// sparkle): still water rests deep and dim, a pixel that moves lights up to the colourway's bright and fades over
// ~a third of a second, and a drop that has broken loose is white.
//
// Seen one by one, the particles must really come to rest, which the fluid's step() never does (its boil is hidden by
// the smoothing: ~1.9 px a frame, held still). So this uses the sand's order (stepThick: particles move with the
// projected velocity) with the wall sealed, lively (mostly FLIP) and nearly free of friction while the lean is
// changing or a shake is on; held still, it thickens over ~2 s until every pixel rests. Measured on the harness's script:
// drift at rest 0.14 px a frame, the same 34 degree swing as the fluid on a +-8 degree sway. A square also only moves
// once its particle is 5/8 px from where it was drawn, so nothing shivers between two pixels.
// Memory: the Sim ~67 KB and the mode ~58 KB, two blocks.
#pragma once
#include <math.h>
#include <stdio.h>
#include <string.h>
#include "../mode.h"
#include "../gfx.h"
#include "../fluid.h"

class PixelsMode : public anim::Mode {
 public:
  PixelsMode() { sim = new (std::nothrow) fluid::Sim(); }
  ~PixelsMode() override { delete sim; }
  bool ok() const override { return sim != nullptr; }
  const char* name() const override { return "pixels"; }

  void setup(const anim::Setup& s) override {
    dome.setup(s.upX, s.upY, s.rtX, s.rtY);
    dome.background(s.colorway, bg);
    const gfx::Colorway& c = gfx::colorway(s.colorway);
    for (int i = 0; i < 64; i++) {   // light -> colour: deep, the bright hue (at BRIGHT), then white
      float t = (float)i / BRIGHT, m = t > 1 ? 1 : t;
      float h = i <= BRIGHT ? 0 : (float)(i - BRIGHT) / (63 - BRIGHT); h = h * h * (3 - 2 * h);
      for (int k = 0; k < 3; k++) {
        float v = c.deep[k] * 1.1f * (1 - m) + c.bright[k] * m;
        v += (1 - v) * 0.92f * h;
        ramp[i][k] = (uint8_t)(255.0f * (v > 1 ? 1 : v) + 0.5f);
      }
    }
    if (!started) {
      fluid::Tune& u = sim->tune;
      u.flip = fluid::qf(0.75); u.damp = fluid::qf(0.997); u.cohesion = 0; u.wallR = 14.3f;
      sim->init(N, fluid::qf(s.downX), fluid::qf(s.downY));
      uint32_t r = 0x2545F491u;
      for (int i = 0; i < sim->np; i++) {
        r ^= r << 13; r ^= r >> 17; r ^= r << 5;
        tint[i] = (uint8_t)((r & 63) < 3 ? MARK : 1 + ((r >> 8) % 22));
        lit[i] = 0;
      }
      scale = (int)(75.0f / (fluid::R_PART / 65536.0f) * 256.0f + 0.5f);
      for (int i = 0; i < sim->np; i++) place(i, true);
      started = true;
    }
  }

  void step(const anim::Input& in) override {
    float dt = in.dt > 0.1f ? 0.1f : (in.dt < 0.005f ? 0.005f : in.dt);
    // awake (0..1): the lean turning faster than a hand's tremor, or a shake, keeps the water free; held still, it
    // fades over ~1.4 s and friction brings every pixel to rest
    float m = sqrtf(in.gx * in.gx + in.gy * in.gy);
    float turn = m > 0.1f && pm > 0.1f ? fabsf(in.gx * pgy - in.gy * pgx) / (m * pm) / dt : 0;   // rad/s
    pgx = in.gx; pgy = in.gy; pm = m;
    float q = (turn - 0.25f) / 0.28f;
    if (in.shake > 0.15f) q = 1;
    q = q < 0 ? 0 : (q > 1 ? 1 : q);
    awake += (q - awake) * (q > awake ? 0.35f : 1 - expf(-dt / 1.4f));
    float f = awake > 0.5f ? 1 : awake * 2;
    const fluid::q16 stick = fluid::qf(2.5f + (0.1f - 2.5f) * f);
    sim->tune.flip = fluid::qf(0.62f + (0.93f - 0.62f) * f);   // livelier in motion (crests break up), calmer at rest
    const fluid::q16 gx = fluid::qf(in.gx * GRAV), gy = fluid::qf(in.gy * GRAV), sdt = fluid::qf(1.0 / 48.0);
    for (int k = 0; k < 2; k++) sim->stepThick(sdt, gx, gy, stick);
    const fluid::q16 loose = sim->rest * 3 / 10, slow = 5 * fluid::ONE;
    const bool rest = awake < 0.5f;
    int64_t sum = 0;
    for (int i = 0; i < sim->np; i++) {
      fluid::q16 a = sim->vx[i], b = sim->vy[i]; if (a < 0) a = -a; if (b < 0) b = -b;
      int32_t s = a > b ? a + (b >> 1) : b + (a >> 1);   // about the speed, Q16 cells/s
      sum += s;
      if (rest && s < slow) { sim->vx[i] = sim->vx[i] * 5 >> 3; sim->vy[i] = sim->vy[i] * 5 >> 3; }
      int l = ((s >> 14) - 14) * 3; l = l < 0 ? 0 : (l > 220 ? 220 : l);
      int c = (sim->px[i] >> 16) * fluid::G + (sim->py[i] >> 16);
      if (s > slow && sim->dens[c] < loose && sim->nbits[c] == 15) l = 255;
      int o = lit[i];
      lit[i] = (uint8_t)(l > o ? o + ((l - o + 1) >> 1) : o - ((o - l + 7) >> 3));
      place(i, false);
    }
    pSpeed += sum / sim->np; pAwake += f;
  }

  MODE_HOT void draw(uint16_t* fb) override {
    memcpy(fb, bg, sizeof(bg));
    const gfx::RoundMask& m = gfx::mask();
    for (int i = 0; i < sim->np; i++) {
      int t = tint[i], li = lit[i], l;
      if (t == MARK) l = 63;
      else {
        l = t + ((li * LIFT) >> 8);                 // its own shade stays visible at any speed
        if (li > 225) l += li - 225;                // a loose drop: white
        if (l > 63) l = 63;
      }
      const int x = sx[i], y = sy[i], cx = x < 0 ? 0 : (x > 159 ? 159 : x), cy = y < 0 ? 0 : (y > 159 ? 159 : y);
      const int sh = dome.shade(cx, cy), hl = dome.hl(cx, cy);
      const uint16_t c = gfx::pack(((ramp[l][0] * sh) >> 8) + hl, ((ramp[l][1] * sh) >> 8) + hl, ((ramp[l][2] * sh) >> 8) + hl, 1, 1);
      for (int yy = y - 1; yy <= y + 1; yy++) {
        if ((unsigned)yy >= 160u) continue;
        uint16_t* o = fb + yy * 160;
        const int L = m.L[yy], R = m.R[yy];
        for (int xx = x - 1; xx <= x + 1; xx++) if (xx >= L && xx <= R) o[xx] = c;
      }
    }
  }

  int profile(char* out, int cap, uint32_t frames) override {
    if (!frames) return 0;
    int n = snprintf(out, cap, "  pixels: awake %.2f, mean speed %.2f cells/s\n", pAwake / frames, pSpeed / 65536.0 / frames);
    pAwake = 0; pSpeed = 0;
    return n < cap ? n : cap - 1;
  }

 private:
  static constexpr int N = 620;           // a little under half the circle: room above the water to splash in
  static constexpr float GRAV = 300.0f;   // 1 g in cells/s^2 (the fluid: 400): a little slower, easier to follow
  static constexpr int BRIGHT = 40;       // where the ramp reaches the bright hue
  static constexpr int LIFT = 25;         // how far motion lifts a pixel: to the bright hue, not to white
  static constexpr uint8_t MARK = 255;
  fluid::Sim* sim = nullptr;
  gfx::Dome dome;
  uint16_t bg[160 * 160];
  uint8_t ramp[64][3], tint[N], lit[N];
  int16_t sx[N], sy[N];                   // where each square is drawn, px
  int scale = 0;                          // px per sim cell, Q8
  float pgx = 0, pgy = 0, pm = 0, awake = 0, pAwake = 0;
  int64_t pSpeed = 0;
  bool started = false;

  inline void place(int i, bool snap) {
    int x = 80 * 256 + ((((sim->px[i] - fluid::CEN) >> 8) * scale) >> 8);   // Q8 px
    int y = 80 * 256 + ((((sim->py[i] - fluid::CEN) >> 8) * scale) >> 8);
    int dx = x - (sx[i] * 256 + 128), dy = y - (sy[i] * 256 + 128);
    if (snap || dx > 160 || dx < -160) sx[i] = (int16_t)(x >> 8);
    if (snap || dy > 160 || dy < -160) sy[i] = (int16_t)(y >> 8);
  }
};
