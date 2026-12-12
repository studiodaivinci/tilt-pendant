// Mode "watch": the stone is a window into a skeleton watch movement (design notes, batch 3, section 34).
// Its automatic rotor, a half-moon weight on the centre, always hangs toward down and swings when you move (a damped
// pendulum with bearing friction; a shake spins it round once or twice before it settles). Every swing clicks the
// ratchet wheel on the barrel a notch: the winding shows, the machine visibly fed by how you move (the twist). The
// balance wheel beats once a second (slowed from a real 3-4 Hz) with its hairspring breathing, the pallet fork
// flicks, and the train steps in small eased steps on each beat whatever you do.
//
// Technique: the plate (perlage), the skeleton openings, the bridges (Geneva stripes, polished bevels), screws and
// jewels are baked once (float) into a background buffer with the dome, plus a 1-bit bridge mask. Per frame: a
// memcpy of the background, then only the moving parts' boxes: the wheels per pixel from a polar description (one
// shared atan table and an r table: tooth and spoke profiles by angle, a sunburst sheen fixed to the world, bevelled
// edges, antialiased), the balance and its spiral hairspring, the pallet fork (capsules), and the rotor over all
// (rotated half-disc, rim, hub, arms; Geneva stripes whose highlight moves as it turns; edges by r^2 differences).
// Memory: ~62 KB, one block (the 51 KB background).
#pragma once
#include <math.h>
#include <string.h>
#include "../mode.h"
#include "../gfx.h"

class WatchMode : public anim::Mode {
 public:
  WatchMode() {
    for (int dy = -RM; dy <= RM; dy++)
      for (int dx = -RM; dx <= RM; dx++)
        atanT[(dy + RM) * AW + dx + RM] = (uint16_t)((int32_t)lroundf(atan2f((float)dy, (float)dx) * 65536.0f / 6.2831853f) & 65535);
    for (int i = 0; i < NQ; i++) sqT[i] = (uint16_t)lroundf(sqrtf((float)i) * 16.0f);
    for (int i = 0; i < 256; i++) {
      float f = i / 256.0f;
      // a gear tooth (rise, tip, fall, gap) and a ratchet / escape tooth (a long ramp and a sheer drop)
      float g = f < 0.18f ? f / 0.18f : (f < 0.42f ? 1.0f : (f < 0.60f ? 1.0f - (f - 0.42f) / 0.18f : 0.0f));
      toothT[0][i] = (uint8_t)lroundf(255.0f * g);
      float h = f < 0.80f ? f / 0.80f : 1.0f - (f - 0.80f) / 0.06f; h = h < 0 ? 0 : h;
      toothT[1][i] = (uint8_t)lroundf(255.0f * h);
      float b = cosf((f - 0.5f) * 6.2831853f * 2.2f); b = (f > 0.27f && f < 0.73f) ? b : 0;   // timing screws
      toothT[2][i] = (uint8_t)lroundf(255.0f * (b > 0 ? sqrtf(b) : 0));
      float c2 = cosf(f * 2 * 6.2831853f);   // cos 2 theta: a sunburst finish's highlight, fixed to the world
      sheenT[i] = (int8_t)lroundf(26.0f * c2);
      // a Geneva stripe across: its tilt and how much it faces up
      float st = sinf(f * 6.2831853f) * 0.55f;
      tiltT[i] = (int16_t)lroundf(st * 16384.0f); nzT[i] = (int16_t)lroundf(sqrtf(1.0f - st * st) * 16384.0f);
    }
    for (int i = 0; i < 256; i++) { float c = i / 255.0f; specT[i] = (uint8_t)lroundf(255.0f * powf(c, 18.0f)); }
    for (int i = 0; i < 256; i++) { int c = (int)((1.7f - sqrtf(i / 64.0f)) * 16.0f + 8.0f); capT[i] = (uint8_t)(c < 0 ? 0 : (c > 16 ? 16 : c)); }
    for (int i = 0; i < PK_N; i++) {
      int c5 = i >> 3, c6 = i >> 2;
      if (c5 > 31) c5 = 31;
      if (c6 > 63) c6 = 63;
      pkR[i] = sw16((uint16_t)(c5 << 11)); pkG[i] = sw16((uint16_t)(c6 << 5)); pkB[i] = sw16((uint16_t)c5);
    }
  }
  const char* name() const override { return "watch"; }

  void setup(const anim::Setup& s) override {
    dome.setup(s.upX, s.upY, s.rtX, s.rtY);
    upX = s.upX; upY = s.upY; rtX = s.rtX; rtY = s.rtY;
    buildColours(s.colorway);
    bake();
    if (!started) { rot = atan2f(s.downY, s.downX); rotV = 0; started = true; }
  }

  void step(const anim::Input& in) override {
    float dt = in.dt > 0.1f ? 0.1f : (in.dt < 0 ? 0 : in.dt);
    tsec += dt;
    // the rotor: a pendulum toward down, bearing friction (it stops dead), light damping
    float gm = sqrtf(in.gx * in.gx + in.gy * in.gy);
    float gam = gm > 0.2f ? atan2f(in.gy, in.gx) : rot;
    float sk = in.shake > 1.5f ? 1.5f : in.shake;
    if (sk < 0.2f) armed = true;   // one spin per shake
    if (armed && sk > 0.45f) { armed = false; rotV += (rotV >= 0 ? 1.0f : -1.0f) * (13.0f + 6.0f * sk); }
    const int NS = 3;
    float h = dt / NS, prev = rot;
    for (int k = 0; k < NS; k++) {
      float tq = -W2 * sinf(rot - gam) - DAMPR * rotV - 0.06f * fabsf(rotV) * rotV;
      if (fabsf(rotV) < 0.05f && fabsf(tq) < STICK) { rotV = 0; continue; }
      tq -= (rotV > 0 ? 1.0f : -1.0f) * FRICT;
      rotV += tq * h; rot += rotV * h;
    }
    if (rot > 3.1415927f && prev > 3.1415927f) { rot -= 6.2831853f; prev -= 6.2831853f; }
    if (rot < -3.1415927f && prev < -3.1415927f) { rot += 6.2831853f; prev += 6.2831853f; }
    // winding: every bit of swing (either way, through the reverser) clicks the ratchet on a notch
    wind += fabsf(rot - prev);
    while (wind > CLICK) { wind -= CLICK; ratchetT += 65536 / 28; }
    ratchetA += (int)((ratchetT - ratchetA) * (1.0f - expf(-dt / 0.06f)));
    // the balance: one beat a second (a 2 s swing), +-220 degrees; each beat steps the train and flicks the fork
    float ph = tsec * 3.1415927f;
    bal = (int32_t)lroundf(sinf(ph) * BAL_AMP * 65536.0f / 6.2831853f);
    int beat = (int)floorf(tsec);
    if (beat != lastBeat) { lastBeat = beat; beats++; }
    float since = tsec - floorf(tsec), e = since > 0.14f ? 1.0f : since / 0.14f;
    e = e * e * (3 - 2 * e);
    float stepF = beats - 1 + e;   // eased beat count
    escA = (int32_t)lroundf(stepF * 65536.0f / 30.0f);                // half a tooth (12 degrees) per beat
    fourthA = (int32_t)lroundf(-stepF * 65536.0f / 60.0f);            // the seconds wheel: 6 degrees a beat
    thirdA = (int32_t)lroundf(stepF * 65536.0f / 480.0f);
    centreA = (int32_t)lroundf(-stepF * 65536.0f / 3600.0f);
    float fk = (beats & 1) ? e : 1.0f - e;
    forkA = (fk * 2.0f - 1.0f) * 0.17f;
  }

  MODE_HOT void draw(uint16_t* fb) override {
    memcpy(fb, bg, sizeof bg);
    for (int i = 0; i < NWHL; i++) {
      const WheelDef& d = wdef(i);
      int32_t a = i == 0 ? centreA : i == 1 ? thirdA : i == 2 ? fourthA : i == 3 ? escA : ratchetA;
      wheel(fb, d, (uint16_t)a, d.kind != 4);
    }
    fork(fb);
    WheelDef b = {BAL_U, BAL_V, 19.5f, 18.0f, 14.5f, 3.0f, 10, 3, 2};
    wheel(fb, b, (uint16_t)bal, true);
    hairspring(fb);
    rotor(fb);
  }

 private:
  static const int RM = 22, AW = 2 * RM + 1, NQ = 2 * RM * RM + 1, NWHL = 5, PK_N = 340;
  static constexpr float W2 = 26.0f, DAMPR = 2.2f, FRICT = 1.0f, STICK = 1.2f;   // rotor: ~1.25 s period, swings die in ~2 s
  static constexpr float CLICK = 0.30f;      // rad of rotor travel per ratchet click
  static constexpr float BAL_AMP = 3.84f;    // +-220 degrees
  static constexpr float BAL_U = -36.0f, BAL_V = 30.0f, FORK_U = -23.0f, FORK_V = 41.0f;
  static constexpr float RR = 70.0f;         // rotor radius

  struct WheelDef { float u, v, tip, root, rimIn, hub; int teeth, spokes, kind; };   // kind: 0 gear, 1 escape, 2 balance, 4 ratchet
  static const WheelDef& wdef(int i) {
    static const WheelDef D[NWHL] = {
      {0.0f, 0.0f, 18.0f, 16.6f, 13.6f, 4.0f, 48, 4, 0},     // centre wheel
      {24.0f, 14.0f, 10.5f, 9.4f, 7.4f, 2.6f, 30, 4, 0},     // third wheel
      {8.0f, 36.0f, 11.0f, 9.9f, 7.8f, 2.6f, 32, 5, 0},      // fourth (seconds) wheel
      {-12.0f, 47.0f, 8.6f, 6.9f, 5.0f, 2.0f, 15, 3, 1},     // escape wheel
      {46.0f, 31.0f, 16.0f, 14.6f, 0.0f, 16.0f, 28, 0, 4},   // ratchet wheel on the barrel (solid)
    };
    return D[i];
  }

  uint16_t bg[gfx::W * gfx::W];
  uint8_t bmask[gfx::W * gfx::W / 8];
  uint16_t atanT[AW * AW];
  uint16_t sqT[NQ];
  uint8_t toothT[3][256], specT[256], capT[256];
  int8_t sheenT[256];
  int16_t tiltT[256], nzT[256];
  uint16_t pkR[PK_N], pkG[PK_N], pkB[PK_N];
  uint8_t metal[256][3];     // metal colour by level
  uint8_t jewelC[3], screwC[3];
  gfx::Dome dome;
  float rot = 1.5707963f, rotV = 0, wind = 0, tsec = 0, forkA = 0;
  int32_t ratchetT = 0, ratchetA = 0, bal = 0, escA = 0, fourthA = 0, thirdA = 0, centreA = 0;
  int lastBeat = 0, beats = 1;
  uint16_t lightA = 0;
  int upX = 0, upY = -1, rtX = 1, rtY = 0;
  bool started = false, armed = true;

  static uint16_t sw16(uint16_t c) { return (uint16_t)((c >> 8) | (c << 8)); }
  static int to8(float v) { int i = (int)(v * 255.0f + 0.5f); return i < 0 ? 0 : (i > 255 ? 255 : i); }
  void toScreen(float u, float v, float& x, float& y) const { x = 80.0f + u * rtX + v * upX; y = 80.0f + u * rtY + v * upY; }
  inline bool masked(int x, int y) const { int i = y * gfx::W + x; return (bmask[i >> 3] >> (i & 7)) & 1; }

  // a lit metal level (0..255) at a pixel, under the dome, over what's there with coverage cov (0..16)
  inline void put(uint16_t* fb, int x, int y, int r, int g, int b, int cov) {
    int s = dome.shade(x, y), hl = dome.hl(x, y);
    r = ((r * s) >> 8) + hl; g = ((g * s) >> 8) + hl; b = ((b * s) >> 8) + hl;
    uint16_t& p = fb[y * gfx::W + x];
    if (cov < 16) {
      int pr, pg, pb; gfx::unpack(p, pr, pg, pb);
      r = pr + (((r - pr) * cov) >> 4); g = pg + (((g - pg) * cov) >> 4); b = pb + (((b - pb) * cov) >> 4);
    }
    if (r < 0) r = 0; if (g < 0) g = 0; if (b < 0) b = 0;
    if (r > 330) r = 330; if (g > 330) g = 330; if (b > 330) b = 330;
    int d = gfx::BAYER[y & 3][x & 3], dh = d >> 1;
    p = pkR[r + dh] | pkG[g + (d >> 2)] | pkB[b + dh];
  }

  // ---- a wheel, per pixel from its polar description -----------------------------------------------------------
  MODE_HOT void wheel(uint16_t* fb, const WheelDef& d, uint16_t phase, bool useMask) {
    float fx, fy; toScreen(d.u, d.v, fx, fy);
    int cx = (int)lroundf(fx - 0.5f), cy = (int)lroundf(fy - 0.5f);
    const int tipq = (int)(d.tip * 16), rootq = (int)(d.root * 16), rimq = (int)(d.rimIn * 16), hubq = (int)(d.hub * 16);
    const int rmax = (int)d.tip + 1;
    const uint8_t* tt = toothT[d.kind == 0 ? 0 : (d.kind == 2 ? 2 : 1)];
    const int th = tipq - rootq, sw = d.kind == 2 ? 22 : 14;   // spoke half-width, Q4
    const int sk = d.spokes ? (int)(6.2831853f * 4096.0f / d.spokes) : 0;   // a spoke period's arc per px, Q12
    for (int dy = -rmax; dy <= rmax; dy++) {
      int y = cy + dy;
      if (y < 0 || y >= gfx::W) continue;
      for (int dx = -rmax; dx <= rmax; dx++) {
        int x = cx + dx;
        if (x < 0 || x >= gfx::W) continue;
        int r2 = dx * dx + dy * dy;
        if (r2 >= NQ) continue;
        if (useMask && masked(x, y)) continue;
        int rq = sqT[r2];
        if (rq > tipq + 8) continue;
        uint16_t a = atanT[(dy + RM) * AW + dx + RM];
        uint16_t la = (uint16_t)(a - phase);
        int edge = rootq + ((tt[((la * d.teeth) >> 8) & 255] * th) >> 8);
        int cov = edge - rq + 8;
        if (cov <= 0) continue;
        if (cov > 16) cov = 16;
        int ci = 16;   // the inner structure: rim, hub, spokes (the windows between show what's behind)
        if (d.kind != 4 && rq < rimq + 8) {
          int cr = rq - rimq + 8, ch = hubq - rq + 8, cs = 0;
          if (d.spokes) {
            int g = ((la * d.spokes) >> 8) & 255, gd = g < 128 ? g : 256 - g;
            cs = sw - ((gd * rq * sk) >> 20) + 8;
          }
          ci = cr > ch ? cr : ch; ci = ci > cs ? ci : cs;
          if (ci <= 0) continue;
          if (ci > 16) ci = 16;
        }
        int c = cov < ci ? cov : ci;
        int lv = 150 + sheenT[(uint16_t)(a - lightA) >> 8];
        if (edge - rq < 18 || (ci < 16 && ci > 0)) lv += 50;   // polished bevels
        if (rq < 20) lv = 230;                                   // the pivot
        if (d.kind == 4 && rq < 70) {                            // the ratchet's big screw
          lv = rq < 56 ? 110 + sheenT[(uint16_t)(a - lightA) >> 8] : 200;
          int sd = ((dx * gfx::icos(phase) + dy * gfx::isin(phase)) >> 10);   // Q4 across the slot, turning with it
          if (sd > -12 && sd < 12 && rq < 52) lv = 40;
          const uint8_t* m = screwC;
          put(fb, x, y, (m[0] * lv) >> 7, (m[1] * lv) >> 7, (m[2] * lv) >> 7, c);
          continue;
        }
        if (lv > 255) lv = 255;
        const uint8_t* m = metal[lv];
        put(fb, x, y, m[0], m[1], m[2], c);
      }
    }
  }

  // the hairspring: an Archimedean spiral whose inner end turns with the balance, the outer end held
  void hairspring(uint16_t* fb) {
    float fx, fy; toScreen(BAL_U, BAL_V, fx, fy);
    int cx = (int)lroundf(fx - 0.5f), cy = (int)lroundf(fy - 0.5f);
    const int r0 = 3 * 16, r1 = 12 * 16, pitch = 27;   // Q4; ~1.7 px per coil
    for (int dy = -12; dy <= 12; dy++)
      for (int dx = -12; dx <= 12; dx++) {
        int r2 = dx * dx + dy * dy, rq = sqT[r2];
        if (rq < r0 || rq > r1) continue;
        int x = cx + dx, y = cy + dy;
        if (masked(x, y)) continue;
        uint16_t a = atanT[(dy + RM) * AW + dx + RM];
        int tw = ((bal >> 4) * (r1 - rq) * (65536 / (r1 - r0))) >> 12;   // the twist: all at the inner end, none outside
        int s = (((rq - r0) * (65536 / pitch)) >> 8) - ((uint16_t)(a - tw) >> 8);
        int f = s & 255, dist = f < 128 ? f : 256 - f;   // 1/256 coil
        int cov = 14 - ((((dist * pitch) >> 8) * 3) >> 1);
        if (cov <= 0) continue;
        const uint8_t* m = metal[200];
        put(fb, x, y, m[0], m[1], m[2], cov > 16 ? 16 : cov);
      }
  }

  // the pallet fork: a lever toward the balance and two arms with jewelled pallets toward the escape wheel
  void fork(uint16_t* fb) {
    float px, py; toScreen(FORK_U, FORK_V, px, py);
    float bu = BAL_U - FORK_U, bv = BAL_V - FORK_V, bm = sqrtf(bu * bu + bv * bv);
    bu /= bm; bv /= bm;
    float c = cosf(forkA), s = sinf(forkA), du = bu * c - bv * s, dv = bu * s + bv * c;   // toward the balance
    float pu = -dv, pv = du;                                                                   // across
    float sg[3][4] = {{0, 0, du * 10.0f, dv * 10.0f}, {-du * 3 + pu * 7, -dv * 3 + pv * 7, -du * 3 - pu * 7, -dv * 3 - pv * 7}, {0, 0, -du * 3, -dv * 3}};
    int32_t ax[3], ay[3], ex[3], ey[3]; int64_t l2[3]; uint64_t inv[3];
    for (int k = 0; k < 3; k++) {
      float x0, y0, x1, y1;
      x0 = px + sg[k][0] * rtX + sg[k][1] * upX; y0 = py + sg[k][0] * rtY + sg[k][1] * upY;
      x1 = px + sg[k][2] * rtX + sg[k][3] * upX; y1 = py + sg[k][2] * rtY + sg[k][3] * upY;
      ax[k] = (int32_t)(x0 * 256); ay[k] = (int32_t)(y0 * 256); ex[k] = (int32_t)((x1 - x0) * 256); ey[k] = (int32_t)((y1 - y0) * 256);
      l2[k] = (int64_t)ex[k] * ex[k] + (int64_t)ey[k] * ey[k];
      inv[k] = l2[k] > 0 ? (1ull << 40) / (uint64_t)l2[k] : 0;
    }
    int bx0 = (int)px - 13, by0 = (int)py - 13;
    for (int y = by0; y < by0 + 27; y++)
      for (int x = bx0; x < bx0 + 27; x++) {
        if (x < 0 || y < 0 || x >= gfx::W || y >= gfx::W) continue;
        int best = 255;
        for (int k = 0; k < 3; k++) {
          int apx = (x << 8) + 128 - ax[k], apy = (y << 8) + 128 - ay[k];
          int64_t dot = (int64_t)apx * ex[k] + (int64_t)apy * ey[k];
          int t = dot <= 0 ? 0 : (int)((dot * (int64_t)inv[k]) >> 32);
          if (t > 256) t = 256;
          int qx = apx - ((ex[k] * t) >> 8), qy = apy - ((ey[k] * t) >> 8);
          int d2 = (int)(((int64_t)qx * qx + (int64_t)qy * qy) >> 10);   // 1/64 px^2
          if (d2 < best) best = d2;
        }
        int cov = capT[best];
        if (!cov) continue;
        const uint8_t* m = metal[175];
        put(fb, x, y, m[0], m[1], m[2], cov);
      }
    for (int k = -1; k <= 1; k += 2) {   // the pallet stones
      float ju = -du * 3 + pu * 7 * k, jv = -dv * 3 + pv * 7 * k, jx, jy;
      jx = px + ju * rtX + jv * upX; jy = py + ju * rtY + jv * upY;
      jewel(fb, jx, jy, 1.5f);
    }
  }

  void jewel(uint16_t* fb, float cx, float cy, float rad) {
    for (int y = (int)(cy - rad - 1); y <= (int)(cy + rad + 1); y++)
      for (int x = (int)(cx - rad - 1); x <= (int)(cx + rad + 1); x++) {
        if (x < 0 || y < 0 || x >= gfx::W || y >= gfx::W) continue;
        float dx = x + 0.5f - cx, dy = y + 0.5f - cy, d = sqrtf(dx * dx + dy * dy);
        int cov = (int)((rad - d) * 16.0f + 8.0f); if (cov <= 0) continue; cov = cov > 16 ? 16 : cov;
        int hl = d < rad * 0.45f ? 90 : 0;
        put(fb, x, y, jewelC[0] + hl, jewelC[1] + hl, jewelC[2] + hl, cov);
      }
  }

  // ---- the rotor, over everything -------------------------------------------------------------------------------
  MODE_HOT void rotor(uint16_t* fb) {
    const int wx = (int)lroundf(cosf(rot) * 16384.0f), wy = (int)lroundf(sinf(rot) * 16384.0f);   // toward its weight
    const int tx = -wy, ty = wx;
    static const int NA = 3;
    int ax[NA], ay[NA];
    for (int k = 0; k < NA; k++) {
      float an = rot + (k - 1) * 0.96f;
      ax[k] = (int)lroundf(cosf(an) * 16384.0f); ay[k] = (int)lroundf(sinf(an) * 16384.0f);
    }
    // the light's half vector on screen, against the stripes' tilt direction
    float lxf = -0.45f * rtX + 0.55f * upX, lyf = -0.45f * rtY + 0.55f * upY, lzf = 0.70f;
    float hx = lxf, hy = lyf, hz = lzf + 1.0f, hm = sqrtf(hx * hx + hy * hy + hz * hz);
    const int Ht = (int)lroundf((hx * (-sinf(rot)) + hy * cosf(rot)) / hm * 16384.0f), Hz = (int)lroundf(hz / hm * 16384.0f);
    const int R2 = (int)(RR * RR * 4), RI2 = (int)(58.0f * 58.0f * 4), RH2 = (int)(9.5f * 9.5f * 4);   // half-px^2
    const int kO = (int)(8.0f * 65536.0f / (RR * 4)), kI = (int)(8.0f * 65536.0f / (58.0f * 4)), kH = (int)(8.0f * 65536.0f / (9.5f * 4));
    // the box: the half-disc's extent
    float c = cosf(rot), s = sinf(rot);
    float xs[4] = {-s * RR, s * RR, -s * RR + c * RR, s * RR + c * RR}, ys[4] = {c * RR, -c * RR, c * RR + s * RR, -c * RR + s * RR};
    float bx0 = 0, bx1 = 0, by0 = 0, by1 = 0;
    for (int k = 0; k < 4; k++) { bx0 = fminf(bx0, xs[k]); bx1 = fmaxf(bx1, xs[k]); by0 = fminf(by0, ys[k]); by1 = fmaxf(by1, ys[k]); }
    if (c > 0.0f) bx1 = fmaxf(bx1, RR); else bx0 = fminf(bx0, -RR);
    if (s > 0.0f) by1 = fmaxf(by1, RR); else by0 = fminf(by0, -RR);
    int x0 = (int)(80 + bx0) - 5, x1 = (int)(80 + bx1) + 5, y0 = (int)(80 + by0) - 5, y1 = (int)(80 + by1) + 5;
    if (x0 < 0) x0 = 0; if (y0 < 0) y0 = 0; if (x1 > 159) x1 = 159; if (y1 > 159) y1 = 159;
    const gfx::RoundMask& msk = gfx::mask();
    for (int y = y0; y <= y1; y++) {
      int L = msk.L[y] > x0 ? msk.L[y] : x0, R = msk.R[y] < x1 ? msk.R[y] : x1;
      int py = 2 * y - 159;
      for (int x = L; x <= R; x++) {
        int px = 2 * x - 159, r2 = px * px + py * py;
        if (r2 > R2 + 1200) continue;
        int lw = (px * wx + py * wy) >> 11, lt = (px * tx + py * ty) >> 11;   // Q4 px along the weight / across
        int cf = lw + 48 + 8;                                   // the flat edge, 3 px past the centre
        if (cf <= 0) continue;
        int co = (int)(((int64_t)(R2 - r2) * kO) >> 16) + 8;    // the outer edge
        if (co <= 0) continue;
        int crim = (int)(((int64_t)(r2 - RI2) * kI) >> 16) + 8;
        int chub = (int)(((int64_t)(RH2 - r2) * kH) >> 16) + 8;
        int cbar = 48 + 8 - (lw < 0 ? -lw : lw);                 // the bar along the flat edge
        int cin = crim > chub ? crim : chub; cin = cin > cbar ? cin : cbar;
        for (int k = 0; k < NA; k++) {
          int al = (px * ax[k] + py * ay[k]) >> 11, ac = (px * ay[k] - py * ax[k]) >> 11;
          if (al < 0) continue;
          int ca = 56 + 8 - (ac < 0 ? -ac : ac);                // arms 3.5 px each side
          cin = cin > ca ? cin : ca;
        }
        if (cin <= 0) continue;
        int cov = co < cf ? co : cf; cov = cov < cin ? cov : cin; if (cov > 16) cov = 16;
        // Geneva stripes across, catching the light as the rotor turns
        int ph = (lt * 43 >> 8) & 255;                           // ~6 px stripes
        int nh = (Ht * tiltT[ph] + Hz * nzT[ph]) >> 20;          // N.H, Q8
        int sp = nh > 0 ? specT[nh > 255 ? 255 : nh] : 0;
        int lv = 132 + ((sp * 150) >> 8) + (tiltT[ph] >> 10) + (crim > 8 ? 22 : 0);   // stripes; the heavy rim a touch brighter
        int edge = co < cf ? co : cf; edge = edge < cin ? edge : cin;
        if (edge < 30) lv += 55;                                 // polished bevels
        if (r2 < 4 * 4 * 4) lv = r2 < 2 * 2 * 4 ? 250 : 70;      // the centre screw and its jewel
        if (lv > 255) lv = 255;
        const uint8_t* m = metal[lv];
        put(fb, x, y, m[0], m[1], m[2], cov);
      }
    }
  }

  // ---- colours and the baked movement (setup, float) -------------------------------------------------------------
  void buildColours(int cwi) {
    const gfx::Colorway& cw = gfx::colorway(cwi);
    for (int i = 0; i < 256; i++)
      for (int ch = 0; ch < 3; ch++) {
        float F = cw.field[ch], D = cw.deep[ch], B = cw.bright[ch], t = i / 255.0f, v;
        if (t < 0.35f) v = F * 0.7f + (D - F * 0.7f) * (t / 0.35f);
        else if (t < 0.75f) v = D + (B * 0.85f - D) * ((t - 0.35f) / 0.40f);
        else v = B * 0.85f + (B + (1.0f - B) * 0.6f - B * 0.85f) * ((t - 0.75f) / 0.25f);
        metal[i][ch] = (uint8_t)to8(v);
      }
    for (int ch = 0; ch < 3; ch++) {
      jewelC[ch] = (uint8_t)to8(cw.bright[ch] * 0.85f + 0.08f);
      screwC[ch] = (uint8_t)to8(cw.deep[ch] * 0.7f + cw.bright[ch] * 0.3f);
    }
  }

  static float sstep(float a, float b, float x) { float t = (x - a) / (b - a); t = t < 0 ? 0 : (t > 1 ? 1 : t); return t * t * (3 - 2 * t); }
  static float capsule(float u, float v, float au, float av, float bu, float bv) {   // distance to a segment
    float eu = bu - au, ev = bv - av, t = ((u - au) * eu + (v - av) * ev) / (eu * eu + ev * ev);
    t = t < 0 ? 0 : (t > 1 ? 1 : t);
    float du = u - au - eu * t, dv = v - av - ev * t;
    return sqrtf(du * du + dv * dv);
  }

  void bake() {
    float lx = -0.6f, lv = 0.8f;   // light from the upper left, pendant frame
    float la = atan2f(lx * rtY + lv * upY, lx * rtX + lv * upX);   // its screen angle
    lightA = (uint16_t)(((int32_t)lroundf(la * 65536.0f / 6.2831853f)) & 65535);
    memset(bmask, 0, sizeof bmask);
    // bridges: segments (u0, v0, u1, v1, half-width); jewels; screws
    static const float BR[][5] = {
      {-70, 40, -36, 30, 4.5f},                                       // the balance cock
      {40, 0, 24, 14, 3.4f}, {24, 14, 8, 36, 3.4f}, {8, 36, -12, 47, 3.4f}, {-12, 47, -9, 70, 3.4f},   // train bridge
      {46, 31, 66, 46, 7.0f},                                         // the barrel bridge's arm
      {-48, -34, 48, -34, 11.0f}, {-48, -34, -62, -10, 8.0f}, {48, -34, 62, -10, 8.0f},   // the lower bridge
    };
    static const float JW[][3] = {{-36, 30, 2.4f}, {24, 14, 1.9f}, {8, 36, 1.9f}, {-12, 47, 1.8f}, {0, -34, 2.6f}, {-28, -34, 2.0f}, {28, -34, 2.0f}};
    static const float SC[][3] = {{-62, 37.5f, 2.8f}, {38, 1.5f, 2.4f}, {-9.5f, 64, 2.4f}, {62, 43, 3.0f}, {-44, -34, 3.2f}, {44, -34, 3.2f}};
    const int NBR = sizeof BR / sizeof BR[0], NJW = sizeof JW / sizeof JW[0], NSC = sizeof SC / sizeof SC[0];
    for (int y = 0; y < gfx::W; y++)
      for (int x = 0; x < gfx::W; x++) {
        float dx = x + 0.5f - 80.0f, dy = y + 0.5f - 80.0f, rr = sqrtf(dx * dx + dy * dy);
        if (rr > 80.5f) { bg[y * gfx::W + x] = 0; continue; }
        float u = dx * rtX + dy * rtY, v = dx * upX + dy * upY;
        // the plate, with perlage: overlapping circular grain spots, the later on top
        float L;
        {
          const float SP = 6.0f, RSP = 4.4f;
          int gi = (int)floorf(u / SP), gj = (int)floorf(v / SP);
          float best = -1, ang = 0, rs = 0;
          for (int j = gj - 1; j <= gj + 1; j++)
            for (int i = gi - 1; i <= gi + 1; i++) {
              float cu = (i + 0.5f + 0.25f * (j & 1)) * SP, cv = (j + 0.5f) * SP;
              float du = u - cu, dv = v - cv, d = sqrtf(du * du + dv * dv);
              float order = j * 1000.0f + i;
              if (d < RSP && order > best) { best = order; ang = atan2f(dv, du); rs = d / RSP; }
            }
          L = 0.17f + 0.025f * cosf(2.0f * (ang - atan2f(lv, lx))) * sstep(0.1f, 0.6f, rs) - 0.01f * sstep(0.85f, 1.0f, rs);   // a dark, quiet plate
        }
        // skeleton openings around the wheels and the balance, and two cut-outs in the lower plate
        float open = 0;
        for (int i = 0; i < NWHL; i++) {
          const WheelDef& d = wdef(i);
          float du = u - d.u, dv = v - d.v, dd = sqrtf(du * du + dv * dv) - (d.tip + 2.2f);
          open = fmaxf(open, 1.0f - sstep(-0.6f, 0.6f, dd));
        }
        {
          float du = u - BAL_U, dv = v - BAL_V, dd = sqrtf(du * du + dv * dv) - 22.0f;
          open = fmaxf(open, 1.0f - sstep(-0.6f, 0.6f, dd));
          float df = capsule(u, v, FORK_U, FORK_V, -12, 47) - 6.0f;
          open = fmaxf(open, 1.0f - sstep(-0.6f, 0.6f, df));
          float k1 = capsule(u, v, -40, -56, -14, -60) - 7.0f, k2 = capsule(u, v, 14, -60, 40, -56) - 7.0f;
          open = fmaxf(open, 1.0f - sstep(-0.6f, 0.6f, fminf(k1, k2)));
        }
        float depth = 0.02f + 0.02f * (1.0f - rr / 80.0f);
        L = L * (1.0f - open) + depth * open;
        // bridges over: Geneva stripes, a polished bevel, a soft shadow on the plate below
        float bd = 99, sh = 99;
        for (int i = 0; i < NBR; i++) {
          float d = capsule(u, v, BR[i][0], BR[i][1], BR[i][2], BR[i][3]) - BR[i][4];
          float ds = capsule(u + 1.6f, v - 1.6f, BR[i][0], BR[i][1], BR[i][2], BR[i][3]) - BR[i][4];
          bd = fminf(bd, d); sh = fminf(sh, ds);
        }
        {
          float du = u - 46.0f, dv = v - 31.0f, d = sqrtf(du * du + dv * dv) - 18.5f;   // the barrel bridge's disc
          bd = fminf(bd, d);
        }
        if (sh < 0 && bd > 0) L *= 0.62f + 0.38f * sstep(-2.0f, 0.0f, sh);
        if (bd < 0.6f) {
          float sw = (u * 0.5f + v * 0.866f) / 6.5f, f = sw - floorf(sw);
          float stripe = 0.50f + 0.10f * sinf(f * 6.2831853f) + 0.12f * powf(fmaxf(0.0f, sinf(f * 6.2831853f + 0.9f)), 6.0f);
          float bev = 1.0f - sstep(0.0f, 1.4f, -bd);
          float Lb = stripe * 0.95f + 0.30f * bev;
          float cov = 1.0f - sstep(-0.5f, 0.5f, bd);
          L = L * (1.0f - cov) + Lb * cov;
          if (bd < -0.2f) { int i = y * gfx::W + x; bmask[i >> 3] |= (uint8_t)(1 << (i & 7)); }
        }
        float rgb[3];
        int li = (int)fminf(255.0f, fmaxf(0.0f, L * 255.0f));
        for (int ch = 0; ch < 3; ch++) rgb[ch] = metal[li][ch];
        // screws (blued, a slot) and jewels on top
        for (int i = 0; i < NSC; i++) {
          float du = u - SC[i][0], dv = v - SC[i][1], d = sqrtf(du * du + dv * dv);
          if (d < SC[i][2] + 0.5f) {
            float cov = 1.0f - sstep(SC[i][2] - 0.5f, SC[i][2] + 0.5f, d);
            float slot = fabsf(du * 0.6f - dv * 0.8f) < 0.55f ? 0.35f : 1.0f;
            float k = (0.75f + 0.5f * (-(du * lx + dv * lv) / SC[i][2] * 0.4f + 0.3f)) * slot;
            for (int ch = 0; ch < 3; ch++) rgb[ch] = rgb[ch] * (1 - cov) + fminf(255.0f, screwC[ch] * k * 1.4f) * cov;
          }
        }
        for (int i = 0; i < NJW; i++) {
          float du = u - JW[i][0], dv = v - JW[i][1], d = sqrtf(du * du + dv * dv);
          float ring = JW[i][2] + 1.2f;   // a polished chaton round the jewel
          if (d < ring + 0.5f) {
            float cov = 1.0f - sstep(ring - 0.5f, ring + 0.5f, d);
            bool stone = d < JW[i][2];
            float hl = stone && (du * lx + dv * lv) > 0.3f * JW[i][2] ? 80.0f : 0.0f;
            for (int ch = 0; ch < 3; ch++) {
              float c = stone ? jewelC[ch] * (0.7f + 0.3f * (1 - d / JW[i][2])) + hl : metal[235][ch];
              rgb[ch] = rgb[ch] * (1 - cov) + fminf(255.0f, c) * cov;
            }
          }
        }
        int r = (int)rgb[0], g = (int)rgb[1], b = (int)rgb[2];
        dome.apply(r, g, b, x, y);
        bg[y * gfx::W + x] = gfx::pack(r, g, b, x, y);
      }
  }
};
