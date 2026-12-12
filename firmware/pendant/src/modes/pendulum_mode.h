// Mode "pendulum": Pendulum light, a light harmonograph driven by the wearer's sway (design notes, section 4;
// revised 2026-12-07 as light painting, "Revisions: Pendulum").
// A 2-D damped pendulum swings in the screen plane, x and y detuned ~5 % with a little rotary coupling, so its figure
// precesses into rosettes instead of retracing one ellipse. Its rest point follows the tilt (in.gx, in.gy), so a
// sway near its 2.2 s period builds a big figure by resonance; stillness lets it shrink to a small breathing rosette
// that an escapement keeps going, and a shake kicks it (while shaking, the rest point is low-passed so the shake
// itself doesn't draw zigzags).
// The look is light painting (Mili's photographs of Picasso drawing with light): the head is a white-hot point in a
// soft bloom (the star); the trail is a ribbon of light whose width and brightness follow the speed (fast: thin and
// bright, slow: wide and soft), cooling with age from white through the colourway's bright to its deep, then breaking
// into still grains of sand below ~15 % so the fade never shimmers. Where the line crosses itself the light adds up,
// so crossings glow toward white.
//
// Technique: two 8-bit buffers over the screen, and a half-resolution glow grid (the ribbon's halation, its own
// buffer so it fades smoothly instead of breaking into sand). The exposure holds log intensity (36 steps per halving), so its fade
// is a subtract of 1 per frame at 24 fps (a 1.5 s half-life); the heat holds how white-hot the light still is and
// fades in ~0.5 s. Both fade in draw()'s single pass, which also maps them through the colour ramp, the whitening
// and the dome. New light is splatted as Gaussian dots along the path (their width from the speed, through one table
// indexed by d^2 / sigma^2) into a small linear scratch, then added to the exposure in linear terms (one table each
// way); the same fresh light sets the heat. The physics is a handful of floats per substep (6 substeps per frame).
// Memory: ~86 KB while active, one block (two 25.6 KB buffers, the 6.4 KB glow grid, ~28 KB of tables and scratch).
#pragma once
#include <math.h>
#include <string.h>
#include <stdio.h>
#include "../mode.h"
#include "../gfx.h"

#define PD_INLINE inline __attribute__((always_inline))

class PendulumMode : public anim::Mode {
 public:
  PendulumMode() {
    memset(buf, 0, sizeof buf);
    memset(heat, 0, sizeof heat);
    memset(halo, 0, sizeof halo);
    for (int i = 0; i < NHK; i++)   // by d^2 in px^2, out to ~3 sigma
      hK[i] = (uint16_t)lroundf(4096.0f * expf(-(i + 0.5f) / (2.0f * HALO_SIG * HALO_SIG)));
    for (int i = 0; i < PK_N; i++) {   // gfx::pack's arithmetic, one channel at a time
      int c5 = i >> 3, c6 = i >> 2;
      if (c5 > 31) c5 = 31;
      if (c6 > 63) c6 = 63;
      pkR[i] = swap16((uint16_t)(c5 << 11)); pkG[i] = swap16((uint16_t)(c6 << 5)); pkB[i] = swap16((uint16_t)c5);
    }
    // log intensity <-> linear (65535 = full): v = 255 + 36 log2(I); 0 means no light
    lin[0] = 0;
    for (int v = 1; v < 256; v++) lin[v] = (uint16_t)lroundf(65535.0f * expf((v - 255) * (LN2F / STEPS)));
    for (int k = 0; k < 128; k++) logm[k] = (uint8_t)lroundf(STEPS * logf(1.0f + (k + 0.5f) / 128.0f) / LN2F);
    // the ribbon's kernel by u = d^2 / sigma^2 in 1/16 steps (out to 3 sigma), Q12
    for (int i = 0; i < NGK; i++) gK[i] = (uint16_t)lroundf(4096.0f * expf(-((i + 0.5f) / 16.0f) * 0.5f));
    // the head, by r^2 / 4 out to HR px: a white-hot core in a soft bloom (light in line units, and the whitening)
    for (int i = 0; i < NHEAD; i++) {
      float r = sqrtf((i + 0.5f) / 4.0f);
      float core = CORE_I * clamp01((CORE_R + 0.8f - r) / 1.6f);
      float bloom = (BLOOM_A * expf(-r / BLOOM_L) + GLOW_A * expf(-r / GLOW_L)) * clamp01((HR - 0.5f - r) / 4.0f);
      headT[i] = (uint16_t)lroundf(65535.0f * clamp01((core + bloom) * UNIT));
      headW[i] = (uint8_t)lroundf(255.0f * clamp01((CORE_R + 2.2f - r) / 3.0f));
    }
    // the whitening by heat: the freshest light is white-hot, then the colour shows through
    for (int h = 0; h < 256; h++) wT[h] = (uint8_t)lroundf(WHITE * powf(h / 255.0f, 1.4f));
    // the sand: a fixed white-noise threshold per pixel (64 px tile). A grain shows while the trail's log intensity
    // is above its threshold; a share of pixels never become grains, so a fading line breaks up as it crosses 15 %.
    uint32_t h = 0x2545F491u;
    for (int i = 0; i < 64 * 64; i++) {
      h ^= h << 13; h ^= h >> 17; h ^= h << 5;
      float u = (h >> 8) * (1.0f / 16777216.0f);
      thr[i] = (uint8_t)(u < GRAIN_OFF ? VS : VLO + (int)((u - GRAIN_OFF) / (1.0f - GRAIN_OFF) * (VS - VLO)));
    }
  }
  const char* name() const override { return "pendulum"; }

  void setup(const anim::Setup& s) override {
    dome.setup(s.upX, s.upY, s.rtX, s.rtY);
    restX = (float)-s.upX; restY = (float)-s.upY;   // hanging straight: down is the USB-C end
    buildColours(gfx::colorway(s.colorway));
    if (!started) {
      rng = 0x9E3779B9u ^ (uint32_t)(s.colorway * 7919 + 1);
      restPoint(s.downX, s.downY, cx, cy);
      lcx = cx; lcy = cy; fcx = cx; fcy = cy;
      // start on a small ellipse and let it run for 2 s, so the mode opens on a figure, not a lone dot
      px = cx + AMIN; py = cy; vx = 0; vy = AMIN * W0 * 0.7f;
      for (int f = 0; f < 48; f++) {
        advance(s.downX, s.downY, 0.0f, 1.0f / 24.0f);
        for (int i = 0; i < gfx::W * gfx::W; i++) {
          if (buf[i]) buf[i]--;
          heat[i] = heat[i] > HDEC ? (uint8_t)(heat[i] - HDEC) : 0;
        }
        for (int i = 0; i < HG * HG; i++) halo[i] = halo[i] > HALO_DEC ? (uint8_t)(halo[i] - HALO_DEC) : 0;
      }
      started = true;
    }
  }

  void step(const anim::Input& in) override {
    float dt = in.dt > 0.1f ? 0.1f : (in.dt < 0 ? 0 : in.dt);
    advance(in.gx, in.gy, in.shake, dt);
    decAcc += (int)(dt * 24.0f * 256.0f + 0.5f);   // the fade: one log step per 1/24 s, whatever the frame rate
    dec = decAcc >> 8; decAcc &= 255;
    if (dec > 8) dec = 8;
    hdecAcc += (int)(dt * 24.0f * HDEC * 256.0f + 0.5f);
    hdec = hdecAcc >> 8; hdecAcc &= 255;
    if (hdec > 255) hdec = 255;
    int hd2 = dec * HALO_DEC;
    if (hd2) for (int i = 0; i < HG * HG; i++) halo[i] = halo[i] > hd2 ? (uint8_t)(halo[i] - hd2) : 0;
  }

  MODE_HOT void draw(uint16_t* fb) override {
    const gfx::RoundMask& m = gfx::mask();
    const int dc = dec, hd = hdec;
    int hrow[HG + 2];
    for (int y = 0; y < gfx::W; y++) {
      uint16_t* o = fb + y * gfx::W;
      int L = m.L[y], R = m.R[y];
      if (L > R) { memset(o, 0, gfx::W * 2); continue; }
      for (int x = 0; x < L; x++) o[x] = 0;
      for (int x = R + 1; x < gfx::W; x++) o[x] = 0;
      uint8_t* bp = buf + y * gfx::W;
      uint8_t* hp = heat + y * gfx::W;
      const uint8_t* th = thr + ((y & 63) << 6);
      haloRow(y, hrow);
      int rx = 2 * L - 159, ry = 2 * y - 159, q2 = rx * rx + ry * ry, hy = dome.hly[y] * 26;
      const uint8_t* bay = gfx::BAYER[y & 3];
      for (int x = L; x <= R; x++, q2 += 4 * rx + 4, rx += 2) {
        int qv = q2 >> 4; if (qv > 1600) qv = 1600;
        int hl = (dome.hlx[x] * hy) >> 16;
        int r = bgR[qv] + hl, g = bgG[qv] + hl, b = bgB[qv] + hl;
        int i0 = (x - 1) >> 1, gw = hrow[i0 + 1] + (((hrow[i0 + 2] - hrow[i0 + 1]) * ((x & 1) ? 64 : 192)) >> 8);
        if (gw > 0) {   // the glow round the ribbon
          int sh = dome.vig[qv];
          r += (lR[gw] * sh) >> 8; g += (lG[gw] * sh) >> 8; b += (lB[gw] * sh) >> 8;
        }
        int v = bp[x], hv = hp[x];
        if (hv) { hv = hv > hd ? hv - hd : 0; hp[x] = (uint8_t)hv; }   // the heat cools
        if (v) {   // fade one step, then light: the ribbon itself, or a grain of sand below 15 %
          v = v > dc ? v - dc : 0;
          bp[x] = (uint8_t)v;
          if (v >= VS || v > th[x & 63]) {
            int sh = dome.vig[qv];
            r += (lR[v] * sh) >> 8; g += (lG[v] * sh) >> 8; b += (lB[v] * sh) >> 8;
            if (hv) { int w = (wT[hv] * sh) >> 8; r += w; g += w; b += w; }   // still white-hot
          }
        }
        if (r > CL) r = CL; if (g > CL) g = CL; if (b > CL) b = CL;
        int d = bay[x & 3], d1 = d >> 1;   // gfx::pack as three table lookups (already byte-swapped)
        o[x] = pkR[r + d1] | pkG[g + (d >> 2)] | pkB[b + d1];
      }
    }
    drawHead(fb);
  }

  int profile(char* out, int cap, uint32_t frames) override {
    (void)frames;
    float dx = px - cx, dy = py - cy;
    float a = sqrtf(dx * dx + dy * dy + (vx * vx + vy * vy) / (W0 * W0));
    return snprintf(out, cap, "pendulum: amplitude %.0f px, rest %+.0f %+.0f px, speed %.0f px/s", a, cx, cy,
                    sqrtf(vx * vx + vy * vy));
  }

 private:
  // ---- tokens ---------------------------------------------------------------------------------------------
  static constexpr float LN2F = 0.69314718f;
  static constexpr float STEPS = 36.0f;              // log steps per halving: a 1.5 s half-life at 24 fps
  // Brightness in "line units": a slow ribbon's core is ~1 unit; full scale (log 255) is 2.2 units, so crossings
  // and the head have room to go toward white.
  static constexpr float UNIT = 1.0f / 2.2f;
  static const int VS = 142;                          // 0.25 units (~15 % of a fresh line's light): below it, sand
  static const int VLO = 88;                          // 0.09 units: the last grains go out
  static constexpr float GRAIN_OFF = 0.40f;           // share of pixels that never hold a grain
  static constexpr float W0 = 6.2831853f / 2.2f;      // natural period 2.2 s
  static constexpr float DETUNE = 0.05f;              // x / y frequency split
  static constexpr float ROT = 0.25f;                 // rotary coupling, rad/s: the figure turns ~30 deg a loop
  static constexpr float DAMP = 2.0f * 0.11552453f;   // amplitude half-life 6 s
  static constexpr float DRIVE = 70.0f;               // px of rest-point offset per g of tilt
  static constexpr float CMAX = 36.0f;                // the rest point stays within ~this of the centre
  static constexpr float AMIN = 15.0f;                // the escapement's floor (the breathing rosette)
  static constexpr float KESC = 0.8f;                 // how firmly the escapement holds it
  static constexpr float RLIM = 60.0f;                // soft limit on rest offset + amplitude
  static constexpr float KLIM = 3.0f;
  static constexpr float RHARD = 66.0f, VHARD = 240.0f;
  static constexpr float KICK = 55.0f, KICK_T = 0.7f;   // a shake's push: px/s, over s (long, so it curves)
  static constexpr float SHAKE_TAU = 0.6f;            // s: the rest point's low-pass while shaking
  static constexpr float SPACING = 0.5f;              // dots along the line, px
  // the ribbon by speed: slow is wide and soft, fast is thin and bright (sigma px, core in line units)
  static constexpr float VSLOW = 30.0f, VFAST = 150.0f;
  static constexpr float SIG_SLOW = 1.9f, SIG_FAST = 0.6f;
  static constexpr float P_SLOW = 0.85f, P_FAST = 1.35f;
  static constexpr float HEAT_G = 1.25f;              // heat per unit of fresh light (255 = white-hot)
  static const int HDEC = 17;                         // heat lost per 1/24 s (white for ~0.6 s)
  // the glow round the ribbon (halation), on a half-resolution grid: sigma in px, peak in line units per unit of core
  static constexpr float HALO_SIG = 3.4f, HALO_P = 0.26f, HALO_SP = 1.5f;
  static const int HALO_DEC = 2;                      // log steps per 1/24 s: the glow fades twice as fast as the line
  static constexpr float WHITE = 215.0f;              // the whitening at full heat, 8-bit
  // the head: a white-hot core in a bloom (line units; r in px)
  static constexpr float CORE_R = 1.9f, CORE_I = 2.6f;
  static constexpr float BLOOM_A = 2.2f, BLOOM_L = 2.3f, GLOW_A = 0.22f, GLOW_L = 7.0f;
  static const int NSUB = 6;
  static const int NGK = 144;                         // kernel table: u < 9 (3 sigma) in 1/16
  static const int HR = 22;                           // the head's reach, px
  static const int NHEAD = HR * HR * 4;               // head tables by r^2 / 4
  static const int SW = 48;                           // scratch, px square
  static const int MARG = 6;
  static const int NDOT = 160;
  static const int HG = 80;                           // the glow grid (2 x 2 px cells)
  static const int NHK = 104;                         // glow kernel by d^2 in px^2 (out to ~3 sigma)
  static const int CL = 300;                          // channels are clamped here before packing
  static const int PK_N = CL + 8;

  struct Dot { int32_t x, y, w, is2, rad; };

  uint8_t buf[gfx::W * gfx::W];                       // the exposure: log intensity, 0 = dark
  uint8_t heat[gfx::W * gfx::W];                      // how white-hot the light still is
  uint8_t halo[HG * HG];                              // the glow: log intensity, like the exposure
  uint16_t hK[NHK];                                   // the glow's kernel, Q12
  uint8_t thr[64 * 64];                               // the sand's per-pixel thresholds
  uint16_t scr[SW * SW];                              // this frame's new light, linear
  Dot dots[NDOT];
  int nd = 0;
  uint8_t bgR[1601], bgG[1601], bgB[1601];            // the empty field under the dome, by r^2 / 4
  uint8_t lR[256], lG[256], lB[256];                  // light added over the field, by log intensity
  uint16_t lin[256];
  uint8_t logm[128];
  uint16_t gK[NGK];
  uint16_t headT[NHEAD];
  uint8_t headW[NHEAD];
  uint8_t wT[256];
  uint16_t pkR[PK_N], pkG[PK_N], pkB[PK_N];
  gfx::Dome dome;

  float px = 0, py = 0, vx = 0, vy = 0;               // the bob, px from the screen centre, px/s
  float cx = 0, cy = 0, lcx = 0, lcy = 0;             // its rest point now and last frame
  float fcx = 0, fcy = 0;                             // the rest point low-passed (used while shaking)
  float restX = 0, restY = 1;
  float tsec = 0, kickCool = 0, rem = 0, hrem = 0;
  float kax = 0, kay = 0, kickT = 1.0f;               // the current shake push
  int32_t ptX[NSUB + 1], ptY[NSUB + 1];               // this frame's path, Q8 screen px
  int32_t hX = 80 << 8, hY = 80 << 8;                 // the head, Q8 screen px
  int decAcc = 0, dec = 1, hdecAcc = 0, hdec = HDEC;
  uint32_t rng = 1;
  bool started = false;

  static uint16_t swap16(uint16_t c) { return (uint16_t)((c >> 8) | (c << 8)); }
  static float clamp01(float v) { return v < 0 ? 0 : (v > 1 ? 1 : v); }
  static float smooth(float e0, float e1, float x) { float t = clamp01((x - e0) / (e1 - e0)); return t * t * (3 - 2 * t); }
  float rnd() { rng ^= rng << 13; rng ^= rng >> 17; rng ^= rng << 5; return (rng >> 8) * (1.0f / 16777216.0f); }

  // linear (1..65535) -> log intensity
  PD_INLINE int toLog(uint32_t l) const {
    int msb = 31 - __builtin_clz(l);
    int k = msb >= 7 ? (int)((l >> (msb - 7)) & 127) : (int)((l << (7 - msb)) & 127);
    int v = 255 - 36 * (16 - msb) + logm[k];
    return v < 0 ? 0 : (v > 255 ? 255 : v);
  }

  // ---- physics --------------------------------------------------------------------------------------------
  // the rest point: DRIVE px x (gravity - rest gravity), held within ~CMAX; lying flat it eases back to the centre
  void restPoint(float gx, float gy, float& ox, float& oy) const {
    float m = sqrtf(gx * gx + gy * gy), s = smooth(0.25f, 0.6f, m);
    ox = DRIVE * (gx - restX) * s; oy = DRIVE * (gy - restY) * s;
    float q = (ox * ox + oy * oy) / (CMAX * CMAX), k = 1.0f / sqrtf(sqrtf(1.0f + q * q));
    ox *= k; oy *= k;
  }

  void advance(float gx, float gy, float shake, float dt) {
    tsec += dt;
    float tcx, tcy;
    restPoint(gx, gy, tcx, tcy);
    // while shaking, the rest point follows only slowly (else the shake itself draws zigzags); calm, it's direct
    float tau = SHAKE_TAU * smooth(0.08f, 0.35f, shake);
    float kf = tau > 1e-3f ? 1.0f - expf(-dt / tau) : 1.0f;
    fcx += (tcx - fcx) * kf; fcy += (tcy - fcy) * kf;
    cx = fcx; cy = fcy;
    kickCool -= dt;
    if (shake > 0.3f && kickCool <= 0) {   // a shake: a kick in a random direction, a smooth push (no corners)
      float a = rnd() * 6.2831853f, mag = KICK * (shake > 1.5f ? 1.5f : shake);
      float k = mag * (3.14159265f / 2.0f) / KICK_T;   // a half-sine force of this peak gives mag px/s in all
      kax = k * cosf(a); kay = k * sinf(a); kickT = 0;
      kickCool = 0.6f;
    }
    float amin = AMIN * (1.0f + 0.15f * sinf(tsec * (6.2831853f / 11.0f)));   // the rosette breathes
    const float wx2 = W0 * W0 * (1.0f + DETUNE) * (1.0f + DETUNE) / ((1.0f + DETUNE / 2) * (1.0f + DETUNE / 2));
    const float wy2 = W0 * W0 / ((1.0f + DETUNE / 2) * (1.0f + DETUNE / 2));
    const float invW2 = 1.0f / (W0 * W0);
    float h = dt / NSUB;
    ptX[0] = q8(px); ptY[0] = q8(py);
    for (int i = 1; i <= NSUB; i++) {
      float f = (float)i / NSUB, ccx = lcx + (cx - lcx) * f, ccy = lcy + (cy - lcy) * f;
      float dx = px - ccx, dy = py - ccy;
      float A = sqrtf(dx * dx + dy * dy + (vx * vx + vy * vy) * invW2);
      float damp = A < amin ? -KESC * (1.0f - A / amin) : DAMP;   // below the floor the escapement feeds it
      float cm = sqrtf(ccx * ccx + ccy * ccy), over = A + cm - RLIM;
      if (over > 0) damp += KLIM * over / 10.0f;
      if (A < 0.3f) { vx += 2.0f; }                               // never a dead dot
      float ax = -wx2 * dx + 2.0f * ROT * vy - damp * vx;
      float ay = -wy2 * dy - 2.0f * ROT * vx - damp * vy;
      if (kickT < KICK_T) {
        float e = sinf(kickT * (3.14159265f / KICK_T));
        ax += kax * e; ay += kay * e;
        kickT += h;
      }
      vx += ax * h; vy += ay * h;
      float sp2 = vx * vx + vy * vy;
      if (sp2 > VHARD * VHARD) { float k = VHARD / sqrtf(sp2); vx *= k; vy *= k; }
      px += vx * h; py += vy * h;
      float r2 = px * px + py * py;
      if (r2 > RHARD * RHARD) {   // safety: stay inside the glass, losing the outward speed
        float r = sqrtf(r2), nx = px / r, ny = py / r, vn = vx * nx + vy * ny;
        px = nx * RHARD; py = ny * RHARD;
        if (vn > 0) { vx -= vn * nx; vy -= vn * ny; }
      }
      ptX[i] = q8(px); ptY[i] = q8(py);
    }
    lcx = cx; lcy = cy;
    emitPath(h);
    flush();
    hX = ptX[NSUB]; hY = ptY[NSUB];
  }

  static int32_t q8(float v) { return (int32_t)lroundf((80.0f + v) * 256.0f); }

  // ---- light ----------------------------------------------------------------------------------------------
  // this frame's path as evenly spaced dots; each segment's speed sets the ribbon's width and brightness
  void emitPath(float h) {
    nd = 0;
    float len[NSUB], total = 0;
    for (int i = 0; i < NSUB; i++) {
      float dx = (ptX[i + 1] - ptX[i]) * (1.0f / 256.0f), dy = (ptY[i + 1] - ptY[i]) * (1.0f / 256.0f);
      len[i] = sqrtf(dx * dx + dy * dy); total += len[i];
    }
    float sp = SPACING;
    if (total > sp * (NDOT - NSUB)) sp = total / (NDOT - NSUB);
    for (int i = 0; i < NSUB; i++) {
      float L = len[i];
      if (L <= 1e-4f) continue;
      float fs = smooth(VSLOW, VFAST, L / h);                         // 0 slow .. 1 fast
      float sig = SIG_SLOW + (SIG_FAST - SIG_SLOW) * fs, pk = P_SLOW + (P_FAST - P_SLOW) * fs;
      // dots of peak w every sp px make a line of peak w sigma sqrt(2 pi) / sp
      int32_t w = (int32_t)(pk * UNIT * sp / (sig * 2.5066283f) * 65535.0f);
      int32_t is2 = (int32_t)(16.0f / (sig * sig) * 256.0f), rad = (int32_t)ceilf(3.0f * sig);
      // the glow: wide blobs every HALO_SP px, straight onto the half-resolution grid
      if (hrem < L) {
        int32_t hw = (int32_t)(HALO_P * pk * UNIT * HALO_SP / (HALO_SIG * 2.5066283f) * 65535.0f);
        float fx = (ptX[i + 1] - ptX[i]) / L, fy = (ptY[i + 1] - ptY[i]) / L;
        for (float t = hrem; t < L; t += HALO_SP) haloSplat(ptX[i] + (int32_t)(fx * t), ptY[i] + (int32_t)(fy * t), hw);
        hrem += HALO_SP * (int)((L - hrem) / HALO_SP + 1) - L;
      } else hrem -= L;
      if (rem < L) {
        int cnt = (int)((L - rem) / sp) + 1;
        float fx = (ptX[i + 1] - ptX[i]) / L, fy = (ptY[i + 1] - ptY[i]) / L;   // Q8 per px
        int32_t X = ptX[i] + (int32_t)(fx * rem), Y = ptY[i] + (int32_t)(fy * rem);
        int32_t sx = (int32_t)(fx * sp), sy = (int32_t)(fy * sp);
        for (int c = 0; c < cnt && nd < NDOT; c++, X += sx, Y += sy) dots[nd++] = {X, Y, w, is2, rad};
        rem += cnt * sp - L;
      } else rem -= L;
    }
  }

  // add the dots to the exposure, in groups that fit the scratch
  void flush() {
    int i = 0;
    while (i < nd) {
      int x0 = dots[i].x >> 8, x1 = x0, y0 = dots[i].y >> 8, y1 = y0, j = i + 1;
      for (; j < nd; j++) {
        int dx = dots[j].x >> 8, dy = dots[j].y >> 8;
        int nx0 = dx < x0 ? dx : x0, nx1 = dx > x1 ? dx : x1, ny0 = dy < y0 ? dy : y0, ny1 = dy > y1 ? dy : y1;
        if (nx1 - nx0 + 2 * MARG + 1 > SW || ny1 - ny0 + 2 * MARG + 1 > SW) break;
        x0 = nx0; x1 = nx1; y0 = ny0; y1 = ny1;
      }
      mergeGroup(i, j, x0 - MARG, y0 - MARG, x1 + MARG, y1 + MARG);
      i = j;
    }
  }

  void mergeGroup(int i0, int i1, int bx0, int by0, int bx1, int by1) {
    if (bx0 < 0) bx0 = 0;
    if (by0 < 0) by0 = 0;
    if (bx1 > 159) bx1 = 159;
    if (by1 > 159) by1 = 159;
    int w = bx1 - bx0 + 1, hh = by1 - by0 + 1;
    if (w <= 0 || hh <= 0) return;
    for (int r = 0; r < hh; r++) memset(scr + r * SW, 0, w * 2);
    for (int d = i0; d < i1; d++) splat(dots[d], bx0, by0, bx1, by1);
    const int hg = (int)(HEAT_G * 255.0f / UNIT);   // heat per full-scale light, x 1/65536
    for (int r = 0; r < hh; r++) {
      const uint16_t* s = scr + r * SW;
      uint8_t* b = buf + (by0 + r) * gfx::W + bx0;
      uint8_t* ht = heat + (by0 + r) * gfx::W + bx0;
      for (int c = 0; c < w; c++) {
        if (!s[c]) continue;
        uint32_t l = (uint32_t)lin[b[c]] + s[c];
        int nv = l >= 65535 ? 255 : toLog(l);
        if (nv > b[c]) b[c] = (uint8_t)nv;
        int hv = (int)(((uint32_t)s[c] * (uint32_t)hg) >> 16);   // the fresh light's heat
        if (hv > 255) hv = 255;
        if (hv > ht[c]) ht[c] = (uint8_t)hv;
      }
    }
  }

  // one Gaussian dot into the scratch (Q8 screen px); fixed point throughout
  void splat(const Dot& d, int bx0, int by0, int bx1, int by1) {
    int rad = d.rad;
    int x0 = (d.x - rad * 256 - 128 + 255) >> 8, x1 = (d.x + rad * 256 - 128) >> 8;
    int y0 = (d.y - rad * 256 - 128 + 255) >> 8, y1 = (d.y + rad * 256 - 128) >> 8;
    if (x0 < bx0) x0 = bx0;
    if (y0 < by0) y0 = by0;
    if (x1 > bx1) x1 = bx1;
    if (y1 > by1) y1 = by1;
    for (int y = y0; y <= y1; y++) {
      int dy = (y << 8) + 128 - d.y, dy2 = dy * dy;
      uint16_t* o = scr + (y - by0) * SW - bx0;
      for (int x = x0; x <= x1; x++) {
        int dx = (x << 8) + 128 - d.x;
        int idx = (((dx * dx + dy2) >> 8) * d.is2) >> 16;   // u = d^2 / sigma^2, in 1/16
        if (idx >= NGK) continue;
        int s = o[x] + ((d.w * gK[idx]) >> 12);
        o[x] = (uint16_t)(s > 65535 ? 65535 : s);
      }
    }
  }

  // the glow grid blended between its two cell rows for pixel row y; out[i + 1] is cell column i (edges repeated)
  PD_INLINE void haloRow(int y, int* out) const {
    int j0 = (y - 1) >> 1, wy = (y & 1) ? 64 : 192;   // weight of row j0 + 1
    if (j0 < 0) { j0 = 0; wy = 0; }
    if (j0 > HG - 2) { j0 = HG - 2; wy = 256; }
    const uint8_t* a = halo + j0 * HG;
    const uint8_t* b = a + HG;
    for (int i = 0; i < HG; i++) out[i + 1] = a[i] + (((b[i] - a[i]) * wy) >> 8);
    out[0] = out[1]; out[HG + 1] = out[HG];
  }

  // one glow blob (Q8 screen px, linear peak w) onto the half-resolution grid, added in linear terms
  void haloSplat(int32_t X, int32_t Y, int32_t w) {
    int ci = X >> 9, cj = Y >> 9;
    for (int j = cj - 5; j <= cj + 5; j++) {
      if (j < 0 || j >= HG) continue;
      int dy = ((2 * j + 1) << 8) - Y, dy2 = dy * dy;
      for (int i = ci - 5; i <= ci + 5; i++) {
        if (i < 0 || i >= HG) continue;
        int dx = ((2 * i + 1) << 8) - X, d2 = (dx * dx + dy2) >> 16;
        if (d2 >= NHK) continue;
        uint8_t& c = halo[j * HG + i];
        uint32_t l = (uint32_t)lin[c] + (uint32_t)((w * hK[d2]) >> 12);
        if (!l) continue;
        int nv = l >= 65535 ? 255 : toLog(l);
        if (nv > c) c = (uint8_t)nv;
      }
    }
  }

  // the head over the finished frame: its light joins the trail's (linear) and goes through the same ramp, unsanded,
  // and its core is white-hot
  void drawHead(uint16_t* fb) {
    const gfx::RoundMask& m = gfx::mask();
    int x0 = (hX - HR * 256 - 128 + 255) >> 8, x1 = (hX + HR * 256 - 128) >> 8;
    int y0 = (hY - HR * 256 - 128 + 255) >> 8, y1 = (hY + HR * 256 - 128) >> 8;
    if (y0 < 0) y0 = 0;
    if (y1 > 159) y1 = 159;
    int hrow[HG + 2];
    for (int y = y0; y <= y1; y++) {
      int L = m.L[y] > x0 ? m.L[y] : x0, R = m.R[y] < x1 ? m.R[y] : x1;
      if (L > R) continue;
      haloRow(y, hrow);
      int dy = (y << 8) + 128 - hY, dy2 = dy * dy, ry = 2 * y - 159, hy = dome.hly[y] * 26;
      const uint8_t* bp = buf + y * gfx::W;
      const uint8_t* hp = heat + y * gfx::W;
      const uint8_t* th = thr + ((y & 63) << 6);
      const uint8_t* bay = gfx::BAYER[y & 3];
      uint16_t* o = fb + y * gfx::W;
      for (int x = L; x <= R; x++) {
        int dx = (x << 8) + 128 - hX, idx = (dx * dx + dy2) >> 14;
        if (idx >= NHEAD) continue;
        int v = bp[x];
        bool vis = v >= VS || v > th[x & 63];
        uint32_t l = vis ? lin[v] : 0;
        l += headT[idx];
        if (!l) continue;
        int vt = l >= 65535 ? 255 : toLog(l);
        if (!vt) continue;
        int hv = vis ? hp[x] : 0;
        if (headW[idx] > hv) hv = headW[idx];
        int rx = 2 * x - 159, qv = (rx * rx + ry * ry) >> 4; if (qv > 1600) qv = 1600;
        int hl = (dome.hlx[x] * hy) >> 16, sh = dome.vig[qv], wv = (wT[hv] * sh) >> 8;
        int i0 = (x - 1) >> 1, gw = hrow[i0 + 1] + (((hrow[i0 + 2] - hrow[i0 + 1]) * ((x & 1) ? 64 : 192)) >> 8);
        int r = bgR[qv] + hl + ((lR[vt] * sh) >> 8) + wv, g = bgG[qv] + hl + ((lG[vt] * sh) >> 8) + wv;
        int b = bgB[qv] + hl + ((lB[vt] * sh) >> 8) + wv;
        if (gw > 0) { r += (lR[gw] * sh) >> 8; g += (lG[gw] * sh) >> 8; b += (lB[gw] * sh) >> 8; }
        if (r > CL) r = CL; if (g > CL) g = CL; if (b > CL) b = CL;
        int d = bay[x & 3], d1 = d >> 1;
        o[x] = pkR[r + d1] | pkG[g + (d >> 2)] | pkB[b + d1];
      }
    }
  }

  // ---- colour (setup only: float is fine here) -------------------------------------------------------------
  struct C3 { float r, g, b; };
  static C3 mixc(C3 a, C3 b, float t) { return {a.r + (b.r - a.r) * t, a.g + (b.g - a.g) * t, a.b + (b.b - a.b) * t}; }
  static int to8(float v) { int i = (int)(v * 255.0f + 0.5f); return i < 0 ? 0 : (i > 255 ? 255 : i); }

  void buildColours(const gfx::Colorway& cw) {
    const C3 F = {cw.field[0] * FIELD_K, cw.field[1] * FIELD_K, cw.field[2] * FIELD_K};
    const C3 D = {cw.deep[0], cw.deep[1], cw.deep[2]};
    const C3 B = {cw.bright[0], cw.bright[1], cw.bright[2]}, Wt = {1, 1, 1};
    // the field under the dome (gfx::Dome::background without its highlight, which draw() adds), by r^2 / 4; a
    // little darker than the family's field, so the light has the dark to itself
    for (int q = 0; q <= 1600; q++) {
      float r2 = q / 1600.0f, sh = 1.0f - 0.35f * r2, e = sqrtf(r2) - 0.72f;
      if (e < 0) e = 0;
      float v = 1.0f - 0.45f * fminf(e / 0.28f, 1.0f);
      bgR[q] = (uint8_t)to8((F.r * sh + 0.008f) * v);
      bgG[q] = (uint8_t)to8((F.g * sh + 0.008f) * v);
      bgB[q] = (uint8_t)to8((F.b * sh + 0.008f) * v);
    }
    // the ramp, by intensity: field -> deep -> a saturated deep-bright mix -> bright -> toward white where lines
    // cross. The middle stop is pushed away from grey, so ember's warm middle stays red-orange, never brown.
    C3 M = mixc(D, B, 0.5f);
    float lum = 0.30f * M.r + 0.59f * M.g + 0.11f * M.b;
    M = {lum + (M.r - lum) * 1.35f, lum + (M.g - lum) * 1.35f, lum + (M.b - lum) * 1.35f};
    M = {clamp01(M.r), clamp01(M.g), clamp01(M.b)};
    const float I[8] = {0.04f * UNIT, 0.09f * UNIT, 0.25f * UNIT, 0.40f * UNIT, 0.60f * UNIT, 0.95f * UNIT,
                        1.5f * UNIT, 1.0f};
    const C3 S[8] = {F, mixc(F, D, 0.55f), D, mixc(D, M, 0.5f), M, B, mixc(B, Wt, 0.35f), mixc(B, Wt, 0.75f)};
    const C3 F0 = {F.r + 0.008f, F.g + 0.008f, F.b + 0.008f};   // the field at the centre: light is what's added
    lR[0] = lG[0] = lB[0] = 0;
    for (int v = 1; v < 256; v++) {
      float li = logf(lin[v] / 65535.0f);
      C3 c = S[0];
      if (li >= logf(I[7])) c = S[7];
      else
        for (int k = 0; k < 7; k++)
          if (li < logf(I[k + 1])) {
            float t = clamp01((li - logf(I[k])) / (logf(I[k + 1]) - logf(I[k])));
            c = mixc(S[k], S[k + 1], t);
            break;
          }
      lR[v] = (uint8_t)to8(c.r - F0.r); lG[v] = (uint8_t)to8(c.g - F0.g); lB[v] = (uint8_t)to8(c.b - F0.b);
    }
  }
  static constexpr float FIELD_K = 0.75f;
};

#undef PD_INLINE
