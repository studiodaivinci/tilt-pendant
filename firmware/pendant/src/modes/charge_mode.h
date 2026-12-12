// The charging screen: a water clock (design notes, "The charging screen"). 2026-12-10: a calm screen in
// place of the animation while it's plugged in.
// The whole circle is a vessel filling with the pendant's own light, which comes in at the USB-C end and rises. The
// surface stays level with the world, whichever way the pendant leans. The number is cut into the glass: light where
// there's no water behind it, dark where there is. The scale and the words belong to the pendant and never turn.
// It isn't in the registry: the firmware makes it when the charger goes in and deletes it when it comes out. It also
// shows the moment a flat battery is put to bed ("low"). Integer per pixel; float only a few times a frame.
#pragma once
#include <math.h>
#include <string.h>
#include "../mode.h"
#include "../gfx.h"
#include "charge_type.h"

namespace anim {

struct ChargeState {
  enum Kind : uint8_t { FILLING, FULL, LOW_BATTERY, SWITCH_OFF } kind = FILLING;   // SWITCH_OFF: plugged in with the pendant's own switch off
  int pct = 0;             // 0-99 while filling
  int minutes = -1;        // to full; -1: not known yet
};

class ChargeMode : public Mode {
 public:
  const char* name() const override { return "charge"; }
  ChargeState state;       // the firmware writes it, about once a second

  void setup(const Setup& s) override {
    su = s; pal = gfx::palette(s.colorway);
    dome.setup(s.upX, s.upY, s.rtX, s.rtY);
    dome.background(s.colorway, bg);
    for (int i = 0; i < 160; i++) {            // the light coming in at the USB-C end: a soft round glow
      float u = (i + 0.5f - 80.0f) / 80.0f;
      float a = s.upX ? (u + s.upX) / 0.62f : u / 0.62f, b = s.upY ? (u + s.upY) / 0.62f : u / 0.62f;
      glx[i] = (uint8_t)(255.0f * expf(-a * a) + 0.5f); gly[i] = (uint8_t)(255.0f * expf(-b * b) + 0.5f);
    }
    if (!started) { started = true; sx = (float)-s.upX; sy = (float)-s.upY; ang = angT(); }
    shownKey = -1;                             // redraw the lettering
  }

  void step(const Input& in) override {
    float dt = in.dt;
    t += dt;
    // which way is down: the true reading, not the boosted one, so the surface is level with the world. Lying flat
    // there is no down on the screen: it goes back to the pendant's own
    float m = sqrtf(in.rawX * in.rawX + in.rawY * in.rawY), w = m < 0.12f ? 0.0f : m > 0.35f ? 1.0f : (m - 0.12f) / 0.23f;
    float k = 1.0f - expf(-dt / 0.12f);
    sx += (in.rawX * w - su.upX * (1.0f - w) - sx) * k;
    sy += (in.rawY * w - su.upY * (1.0f - w) - sy) * k;
    // the surface swings to level like water in a glass: ~1 Hz, gone in a couple of seconds
    float e = angT() - ang;
    while (e > 3.14159f) e -= 6.28319f;
    while (e < -3.14159f) e += 6.28319f;
    const float W0 = 6.3f, Z = 0.28f;
    for (int i = 0; i < 2; i++) { float h = dt * 0.5f; angV += (W0 * W0 * e - 2.0f * Z * W0 * angV) * h; ang += angV * h; e -= angV * h; }
    float stir = fabsf(angV) * 1.6f + in.shake * 3.0f;
    swell += ((stir > 4.0f ? 4.0f : stir) - swell) * (1.0f - expf(-dt / (stir > swell ? 0.2f : 1.6f)));
    // the level, as a height in px along the pendant's up (-80 the USB-C end, +80 the cord end)
    float target = state.kind == ChargeState::FULL ? 88.0f : state.kind == ChargeState::LOW_BATTERY || state.kind == ChargeState::SWITCH_OFF ? -71.0f
                 : -72.0f + 1.44f * (state.pct < 2 ? 2 : state.pct);
    if (t < 0.45f) target = -86.0f;                       // plugged in: an empty vessel first, then it rises to where it is
    level += (target - level) * (1.0f - expf(-dt / 0.55f));
    // untouched for a minute it dims to a night light; a touch wakes it
    quiet = in.shake > 0.03f || fabsf(angV) > 0.15f ? 0.0f : quiet + dt;
    float wantGain = quiet > 60.0f ? 0.42f : 1.0f;
    gain += (wantGain - gain) * (1.0f - expf(-dt / (wantGain > gain ? 0.35f : 2.5f)));
    // the glint when it's full: once when it fills, and once when it's woken
    if (state.kind == ChargeState::FULL && level > 78.0f) {
      if (!wasFull || (quiet == 0.0f && lastQuiet > 60.0f)) glint = 0.0f;
      wasFull = true;
    } else if (state.kind != ChargeState::FULL) wasFull = false;
    lastQuiet = quiet;
    if (glint < 3.0f) glint += dt;
    letter();
    tables();
  }

  void draw(uint16_t* fb) override {
    const gfx::RoundMask& mk = gfx::mask();
    int dx = (int)(cosf(ang) * 16384.0f), dy = (int)(sinf(ang) * 16384.0f);   // down, Q14
    int lvl = (int)(level * 16.0f);                       // Q4: pixels are under water when (down . p) > -level
    int g = (int)(gain * 256.0f);
    int gl = glint < 2.4f ? (int)((glint / 2.4f) * 420.0f) - 210 : 9999;      // the glint's place along the diagonal
    const int upStep = su.upY * 160 + su.upX;             // one pixel toward the pendant's up
    for (int y = 0; y < 160; y++) {
      uint16_t* o = fb + y * 160;
      int L = mk.L[y], R = mk.R[y];
      if (L > R) { memset(o, 0, 320); continue; }
      memset(o, 0, 2 * L); if (R < 159) memset(o + R + 1, 0, 2 * (159 - R));
      int py = 2 * y - 159;                               // half px
      int32_t s = (2 * L - 159) * dx + py * dy;           // Q15 px: along down
      int32_t q = -(2 * L - 159) * dy + py * dx;          // across
      const uint8_t* tx = text + y * 160;
      const uint8_t* ab = y + su.upY < 0 || y + su.upY > 159 ? text : tx + upStep;   // the text's outermost rows are always empty
      int gy = gly[y];
      for (int x = L; x <= R; x++, s += 2 * dx, q -= 2 * dy) {
        int d = (s >> 11) + lvl + wave[(uint32_t)(q >> 17) & 127];            // Q4: depth under the surface
        int a = tx[x], above = ab[x];            // the row toward the cord end, for the engraved edge
        if (d <= -24 && !a && above == 0) {               // dry glass
          o[x] = g >= 250 ? bg[y * 160 + x] : dimmed(bg[y * 160 + x], g, x, y);
          continue;
        }
        int r, gg, b;
        int cov = d + 8;  cov = cov < 0 ? 0 : cov > 16 ? 16 : cov;            // the surface's edge, one pixel soft
        gfx::unpack(bg[y * 160 + x], r, gg, b);
        if (d > -24) {
          int i = (d + 24) >> 3; if (i > 383) i = 383;
          const uint8_t* c = lut[i];
          int gw = (glx[x] * gy) >> 9;                    // 0-127, strongest at the USB-C end
          int wr = c[0] + ((pal.bright[0] * gw) >> 8), wg = c[1] + ((pal.bright[1] * gw) >> 8), wb = c[2] + ((pal.bright[2] * gw) >> 8);
          if (gl != 9999) {
            int dd = x - y - gl; if (dd < 0) dd = -dd;
            if (dd < 64) { int k = 4096 - dd * dd; k = (k * k) >> 18; wr += k; wg += k; wb += k; }   // soft, 64 at its middle
          }
          dome.apply(wr, wg, wb, x, y);
          if (d < 8) {                                    // a breath of light in the glass just above the line
            int k = (d + 24) * 3; if (k > 72) k = 72;
            if (!cov) { r += (pal.bright[0] * k) >> 9; gg += (pal.bright[1] * k) >> 9; b += (pal.bright[2] * k) >> 9; }
          }
          r += ((wr - r) * cov) >> 4; gg += ((wg - gg) * cov) >> 4; b += ((wb - b) * cov) >> 4;
        }
        if (a) {                                          // cut into the glass: light over dark, dark over light
          int ir = lite[0] + (((ink[0] - lite[0]) * cov) >> 4), ig = lite[1] + (((ink[1] - lite[1]) * cov) >> 4), ib = lite[2] + (((ink[2] - lite[2]) * cov) >> 4);
          r += ((ir - r) * a) >> 8; gg += ((ig - gg) * a) >> 8; b += ((ib - b) * a) >> 8;
        }
        if (above > a && cov) { int k = ((above - a) * cov) >> 6; r += k; gg += k; b += k; }   // its lower edge catches light
        if (g < 250) { r = (r * g) >> 8; gg = (gg * g) >> 8; b = (b * g) >> 8; }
        o[x] = gfx::pack(r, gg, b, x, y);
      }
    }
  }

  float brightness() const { return gain; }

 private:
  Setup su; gfx::Palette pal; gfx::Dome dome;
  bool started = false, wasFull = false;
  float t = 0, sx = 0, sy = 1, ang = 0, angV = 0, swell = 0, level = -86.0f, gain = 1.0f, quiet = 0, lastQuiet = 0, glint = 9.0f;
  int shownKey = -1;
  uint8_t glx[160], gly[160];
  int16_t wave[128];               // the swell across the surface, Q4 px, one entry per 4 px
  uint8_t lut[384][3];             // water by depth, half a pixel an entry, from 1.5 px above the surface
  int lite[3], ink[3];
  uint8_t text[160 * 160];         // the lettering and the scale, alpha
  uint16_t bg[160 * 160];

  float angT() const { return atan2f(sy, sx); }
  static inline uint16_t dimmed(uint16_t v, int g, int x, int y) { int r, gg, b; gfx::unpack(v, r, gg, b); return gfx::pack((r * g) >> 8, (gg * g) >> 8, (b * g) >> 8, x, y); }

  // this frame's colours by depth, with the slow band of light that climbs from the USB-C end to the surface
  void tables() {
    uint16_t p1 = (uint16_t)(int)(fmodf(t, 9.0f) * 7281.78f), p2 = (uint16_t)(65535 - (int)(fmodf(t, 13.0f) * 5041.2f));
    int a1 = (int)((0.9f + swell * 0.6f) * 16.0f), a2 = (int)((0.5f + swell * 0.4f) * 16.0f);
    for (int i = 0; i < 128; i++)              // whole waves in the 512 px the table spans, so it wraps unseen
      wave[i] = (int16_t)((gfx::isin((uint16_t)(p1 + i * 512 * 4)) * a1 + gfx::isin((uint16_t)(p2 + i * 512 * 7)) * a2) >> 14);
    bool rising = state.kind == ChargeState::FILLING;
    float depth = level + 80.0f;               // how deep the water is now, px
    float u = fmodf(t, 6.0f) / 4.2f;           // the band: 4.2 s up, then a rest
    float at = rising && u < 1.0f ? (1.0f - u) * (depth + 24.0f) - 12.0f : -999.0f, amp = rising && u < 1.0f ? 64.0f * 4.0f * u * (1.0f - u) : 0.0f;
    int fall = (int)(130.0f - 1.15f * (depth > 80.0f ? depth - 80.0f : 0.0f)); if (fall < 22) fall = 22;   // the fuller, the more light in it
    for (int i = 0; i < 384; i++) {
      int px2 = i - 3;                         // depth in half px
      int k = 226 - (px2 < 0 ? 0 : (px2 * fall) >> 8); if (k < 84) k = 84;    // bright at the surface, deeper below
      if (amp > 1.0f) { float z = (px2 * 0.5f - at) / 13.0f; if (z > -2.5f && z < 2.5f) k += (int)(amp * expf(-z * z)); }
      int hot = px2 < 5 ? (px2 < 0 ? 150 : 150 - px2 * 26) : 0; if (hot < 0) hot = 0;   // the line itself, nearly white
      for (int c = 0; c < 3; c++) {
        int v = pal.deep[c] + (((pal.bright[c] - pal.deep[c]) * k) >> 8);
        v += ((255 - v) * hot) >> 8;
        lut[i][c] = (uint8_t)(v < 0 ? 0 : v > 255 ? 255 : v);
      }
    }
    for (int c = 0; c < 3; c++) {
      lite[c] = pal.bright[c] + (((250 - pal.bright[c]) * 150) >> 8);
      ink[c] = (pal.field[c] * 3 + pal.deep[c]) >> 2;
    }
  }

  // ---- the lettering: redrawn only when a word or number changes. (u, v): px right and down from the centre, as the wearer sees it
  void put(int u, int v, int a) {
    int x = 80 + u * su.rtX - v * su.upX - (su.rtX < 0 || su.upX > 0 ? 1 : 0), y = 80 + u * su.rtY - v * su.upY - (su.rtY < 0 || su.upY > 0 ? 1 : 0);
    if (x < 1 || x > 158 || y < 1 || y > 158) return;
    uint8_t& t8 = text[y * 160 + x]; if (a > t8) t8 = (uint8_t)a;
  }
  int glyph(int g, int u, int v) {             // v: the baseline; returns the advance
    const ctype::Glyph& G = ctype::GLYPH[g];
    const uint8_t* p = ctype::ALPHA + G.at;
    for (int j = 0; j < G.h; j++) for (int i = 0; i < G.w; i++) { int a = p[j * G.w + i]; if (a) put(u + G.left + i, v - G.top + j, a); }
    return G.adv;
  }
  static int number(int base, int n, int* out) { int k = 0; if (n >= 100) out[k++] = base + n / 100; if (n >= 10) out[k++] = base + (n / 10) % 10; out[k++] = base + n % 10; return k; }
  void line(const int* g, const int* gapAfter, int n, int v) {
    int w = 0;
    for (int i = 0; i < n; i++) w += ctype::GLYPH[g[i]].adv + (i + 1 < n ? gapAfter[i] : 0);
    int u = -(w + 1) / 2;
    for (int i = 0; i < n; i++) u += glyph(g[i], u, v) + gapAfter[i];
  }
  void letter() {
    using namespace ctype;
    int pct = state.kind == ChargeState::FILLING ? (int)((level + 72.0f) / 1.44f + 0.5f) : 0;      // it counts up as the water rises
    if (pct > state.pct || pct > 99) pct = state.pct > 99 ? 99 : state.pct;
    if (level > -72.0f + 1.44f * state.pct - 0.8f && state.kind == ChargeState::FILLING) pct = state.pct > 99 ? 99 : state.pct;
    if (pct < 0) pct = 0;
    int mins = state.minutes;
    if (mins > 20) mins = (mins + 2) / 5 * 5;             // no finer than it's known
    int key = state.kind * 1000000 + (pct + 1) * 1000 + (mins + 1);
    if (key == shownKey) return;
    shownKey = key;
    memset(text, 0, sizeof text);
    // the scale: a short mark every tenth at the wearer's right, longer at half, following the rim
    for (int i = 1; i < 10; i++) {
      int v = -(int)(-72.0f + 14.4f * i + (i >= 5 ? 0.5f : -0.5f));
      int rim = (int)sqrtf(76.0f * 76.0f - (float)(v * v)), len = i == 5 ? 11 : 6;
      for (int u = rim - len; u < rim; u++) put(u, v, i == 5 ? 190 : 130);
    }
    static const int NOGAP[8] = {0, 0, 0, 0, 0, 0, 0, 0};
    if (state.kind == ChargeState::FULL) { int g[1] = {G_FULL}; line(g, NOGAP, 1, 17); return; }
    if (state.kind == ChargeState::LOW_BATTERY) { int g[1] = {G_LOW}; line(g, NOGAP, 1, 10); int h[1] = {G_CHARGE_ME}; line(h, NOGAP, 1, 37); return; }
    if (state.kind == ChargeState::SWITCH_OFF) { int g[1] = {G_OFF}; line(g, NOGAP, 1, 10); int h[1] = {G_SWITCH_ON}; line(h, NOGAP, 1, 37); return; }
    int g[8], n = number(G_B0, pct, g);                   // the figures are centred; the % hangs outside, as a superscript
    line(g, NOGAP, n, 10);
    int w = 0; for (int i = 0; i < n; i++) w += GLYPH[g[i]].adv;
    glyph(G_PCT, (w + 1) / 2 + 1, 10 - 38 + 14);
    int s[8], gap[8] = {0, 0, 0, 0, 0, 0, 0, 0}; n = 0;
    if (mins < 0) s[n++] = G_CHARGING;
    else if (mins < 4) s[n++] = G_ALMOST;
    else {
      s[n] = G_FULL_IN; gap[n++] = 5;
      if (mins >= 60) { n += number(G_S0, mins / 60, s + n); gap[n - 1] = 3; s[n] = G_H; gap[n++] = 5; mins %= 60; if (mins) n += number(G_S0, mins, s + n); }
      else { n += number(G_S0, mins, s + n); gap[n - 1] = 4; s[n++] = G_MIN; }
    }
    line(s, gap, n, 37);
  }
};

}  // namespace anim
