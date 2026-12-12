// The calm feedback after a mode or colour switch, drawn over the frame (after draw(), before the send):
// the picture fades in from black (~0.5 s), then a row of small dots near the pendant's bottom rim (the USB-C end)
// shows which mode (one dot per playlist entry) or colour (three dots) is on, the current one brighter in the
// colorway's bright tint, and fades away (~2 s).
// Plain C++, shared by the firmware and the PC harness.
#pragma once
#include <math.h>
#include "gfx.h"

struct SwitchFx {
  static const int MAXD = 16;
  static constexpr float FADE = 0.5f;                        // fade in from black, s
  static constexpr float D0 = 0.35f, D1 = 0.65f, D2 = 2.0f, D3 = 2.8f;   // dots: rise D0-D1, hold, fall D2-D3

  float t = 1e9f;              // seconds since the switch
  bool dots = false;
  int n = 0, cur = 0;
  int dx[MAXD], dy[MAXD];      // dot centres, Q4 px
  int on[3], off[3];           // current and other dots' colours, 8-bit

  // idx/count: the new mode and how many there are. showDots false: just the fade (power-on, reset)
  void start(int idx, int count, bool showDots, int colorway, int upX, int upY, int rtX, int rtY) {
    t = 0; dots = showDots; cur = idx; n = count < MAXD ? count : MAXD;
    place(colorway, upX, upY, rtX, rtY);
  }

  // positions and colours; call again if the colour or orientation changes while it shows
  void place(int colorway, int upX, int upY, int rtX, int rtY) {
    const float R = 66.0f;                                   // px from the centre: just inside the rim
    float sp = n > 1 && 110.0f / (n - 1) < 9.0f ? 110.0f / (n - 1) : 9.0f;   // px between dots along the arc
    for (int i = 0; i < n; i++) {
      float a = (i - (n - 1) * 0.5f) * sp / R;               // left to right as the viewer sees it
      float c = cosf(a), s = sinf(a);
      float x = 80.0f + R * (c * -upX + s * rtX), y = 80.0f + R * (c * -upY + s * rtY);
      dx[i] = (int)(x * 16.0f + 0.5f); dy[i] = (int)(y * 16.0f + 0.5f);
    }
    gfx::Palette p = gfx::palette(colorway);
    const float shade = 0.83f;                               // the dome's darker rim at that radius
    for (int k = 0; k < 3; k++) { on[k] = (int)(p.bright[k] * shade); off[k] = (int)(p.bright[k] * shade * 0.36f); }
  }

  bool active() const { return t < (dots ? D3 : FADE); }

  void apply(uint16_t* fb, float dt) {
    if (!active()) return;
    if (t < FADE) { float u = t / FADE; gfx::scaleFrame(fb, (int)(u * u * (3.0f - 2.0f * u) * 256.0f)); }
    if (dots && t > D0) {
      float env = t < D1 ? (t - D0) / (D1 - D0) : (t < D2 ? 1.0f : 1.0f - (t - D2) / (D3 - D2));
      if (env > 0) drawDots((int)(env * env * (3.0f - 2.0f * env) * 256.0f), fb);
    }
    t += dt;
  }

 private:
  void drawDots(int env, uint16_t* fb) {
    for (int i = 0; i < n; i++) {
      bool me = i == cur;
      int rad = me ? 42 : 30;                                // Q4: 2.6 px and 1.9 px
      int reach = me ? 7 : 3;
      const int* c = me ? on : off;
      int bx = dx[i] >> 4, by = dy[i] >> 4;
      for (int y = by - reach; y <= by + reach; y++) {
        if (y < 0 || y > 159) continue;
        for (int x = bx - reach; x <= bx + reach; x++) {
          if (x < 0 || x > 159) continue;
          int ex = (x << 4) + 8 - dx[i], ey = (y << 4) + 8 - dy[i];
          int d = (int)gfx::isqrt((uint32_t)(ex * ex + ey * ey));   // Q4 px
          int a = (rad + 8 - d) * 16;                        // 1 px soft edge
          if (a > 256) a = 256;
          if (me && d < 96) { int h = ((96 - d) * (96 - d) * 60) / (96 * 96); if (h > a) a = h; }   // faint halo
          if (a <= 0) continue;
          a = (a * env) >> 8;
          uint16_t& o = fb[y * gfx::W + x];
          int r, g, b;
          gfx::unpack(o, r, g, b);
          o = gfx::pack(r + (((c[0] - r) * a) >> 8), g + (((c[1] - g) * a) >> 8), b + (((c[2] - b) * a) >> 8), x, y);
        }
      }
    }
  }
};
