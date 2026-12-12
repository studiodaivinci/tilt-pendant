// Mode "enso": an unseen brush paints an ensō in luminous ink on black lacquer, and never stops (design notes,
// batch 3, section 29; revised 2026-12-07, "Revisions: Enso": the brush never stops). It goes round and round in one
// endless ensō, a lap every ~7.5 s: each lap is one stroke, pressed down heavy, swelling, running dry at the edges and
// thinning to a flick, then the brush lifts for a breath (~1.1 s) and presses down again a little further round, so
// the gap travels round the circle. Fresh ink lies over old; old ink fades over about two laps (a 6 s half-life),
// so the circle is always being made. The lean steers the brush: the path's centre is pushed toward the low side, so
// a sway paints visibly offset laps (rings within rings), and the wet ink behind the brush runs downhill.
//
// Technique: a 160 x 160 ink buffer (16-bit, the pigment that has settled; it fades in draw()'s pass) and an 80 x 80
// wet layer (water and the pigment still suspended in it). A brush of 16 bristles, each with its own ink load that
// runs out over a stroke (dry-brush streaks, the edges first) and reloads during the lift. The path: a circle of
// radius 44-50 px (a new one each lap, eased) with a human wobble, round a centre that follows the lean (eased 0.4 s,
// soft-limited so the circle stays in the glass; barely moving while shaking). Each frame, two passes of the wet layer move water and its pigment
// toward down into wet neighbours (beads gather on the stroke's low edge; a bead heavy enough spills into the dry
// lacquer as a short drip), with a little capillary spreading; the water evaporates over ~4 s and the pigment settles
// as it dries, most at the wet edge. draw() lays black lacquer with a faint static grain and a soft sheen band that
// slides with the lean, the ink (thin: deep, dense: bright), and on wet ink a small gloss from a light fixed in the
// world. Integers per pixel and per cell; floats only for the brush (16 bristles) and the frame's vectors.
// Memory: ~109 KB, one block.
#pragma once
#include <math.h>
#include <string.h>
#include "../mode.h"
#include "../gfx.h"

class EnsoMode : public anim::Mode {
 public:
  EnsoMode() {
    for (int i = 0; i < PK_N; i++) {
      int c5 = i >> 3, c6 = i >> 2;
      if (c5 > 31) c5 = 31;
      if (c6 > 63) c6 = 63;
      pkR[i] = sw((uint16_t)(c5 << 11)); pkG[i] = sw((uint16_t)(c6 << 5)); pkB[i] = sw((uint16_t)c5);
    }
    memset(ink, 0, sizeof ink); memset(W, 0, sizeof W); memset(S, 0, sizeof S); memset(gloss, 0, sizeof gloss);
    // the lacquer's grain: faint long fibres across, static
    uint32_t r = 0x1234567u;
    for (int y = 0; y < GT; y++) {
      float ph = 0;
      for (int x = 0; x < GT; x++) {
        r ^= r << 13; r ^= r >> 17; r ^= r << 5;
        ph += ((r >> 24) / 255.0f - 0.5f) * 0.25f;
        float v = 0.5f + 0.35f * sinf(y * 0.9f + ph * 3.0f + sinf(x * 0.11f) * 1.5f) + 0.15f * ((r >> 16 & 255) / 255.0f - 0.5f);
        grain[y * GT + x] = (uint8_t)(v < 0 ? 0 : (v > 1 ? 255 : v * 255));
      }
    }
    for (int w = 1; w < 256; w++) recip[w] = (uint16_t)(65535 / w);
    recip[0] = 0;
    for (int c = 0; c < 257; c++) { float x = c / 256.0f; glossT[c] = (uint8_t)(255.0f * powf(x, 24.0f)); }
    for (int g = 0; g < 256; g++) nrm[g] = (uint16_t)(256.0f / sqrtf(1.0f + g * 4.0f / 65536.0f * 256.0f));   // g: G^2 in Q6
    for (int i = 0; i < 256; i++) {   // the sheen band by signed distance (px, +128)
      float d = (i - 128) / 18.0f;
      sheenT[i] = (uint8_t)(255.0f * expf(-d * d));
    }
  }
  const char* name() const override { return "enso"; }

  void setup(const anim::Setup& s) override {
    dome.setup(s.upX, s.upY, s.rtX, s.rtY);
    restX = (float)-s.upX; restY = (float)-s.upY;
    buildColours(s.colorway);
    // the sheen band: a soft window reflection, its normal from the dome's 10-11 o'clock
    float bx = -0.55f * s.rtX + 0.83f * s.upX, by = -0.55f * s.rtY + 0.83f * s.upY;
    nbx = (int)(bx * 16384); nby = (int)(by * 16384);
    acx = (float)s.rtX; acy = (float)s.rtY;
    if (!started) {
      float m = sqrtf(s.downX * s.downX + s.downY * s.downY);
      dx = m > 0.3f ? s.downX / m : restX; dy = m > 0.3f ? s.downY / m : restY;
      ldx = dx; ldy = dy;
      leanTarget(s.downX, s.downY);
      ccx = tcx; ccy = tcy;
      ang = atan2f(-restY, -restX) + 0.3f;   // the first stroke starts just past the top
      radT = rad = 47.0f;
      startStroke();
      // open with the circle part-painted and a stroke under way, so the first still shows the brush at work
      int k = decayK(4.0f / 24.0f);   // the fade, four frames at a time (setup time on the C3)
      for (int f = 0; f < PRE_RUN; f++) {
        advance(1.0f / 24.0f);
        if ((f & 3) == 3) for (int i = 0; i < gfx::W * gfx::W; i++) ink[i] = (uint16_t)fade(ink[i], k);
      }
      started = true;
    }
  }

  void step(const anim::Input& in) override {
    float dt = in.dt > 0.1f ? 0.1f : (in.dt < 0.005f ? 0.005f : in.dt);
    float m = sqrtf(in.gx * in.gx + in.gy * in.gy), wgt = smooth(0.25f, 0.6f, m);
    float ndx = m > 1e-3f ? in.gx / m : restX, ndy = m > 1e-3f ? in.gy / m : restY;
    ndx = restX + (ndx - restX) * wgt; ndy = restY + (ndy - restY) * wgt;
    float nm = sqrtf(ndx * ndx + ndy * ndy); if (nm < 1e-3f) { ndx = restX; ndy = restY; nm = 1; }
    dx = ndx / nm; dy = ndy / nm;
    leanTarget(in.gx, in.gy);
    shk = in.shake;
    advance(dt);
    fadeK = decayK(dt);
  }

  MODE_HOT void draw(uint16_t* fb) override {
    const gfx::RoundMask& msk = gfx::mask();
    // the sheen slides across with the lean (fixed in the world, the lacquer moves under it)
    float lean = (ldx * acx + ldy * acy) * 120.0f;   // px
    int boff = (int)(lean * 16384);
    int sus[81], glo[81];
    for (int y = 0; y < gfx::W; y++) {
      uint16_t* o = fb + y * gfx::W;
      int L = msk.L[y], R = msk.R[y];
      if (L > R) { memset(o, 0, gfx::W * 2); continue; }
      for (int x = 0; x < L; x++) o[x] = 0;
      for (int x = R + 1; x < gfx::W; x++) o[x] = 0;
      // the wet layer, blended between its two rows for this pixel row (bilinear at half resolution)
      int j0 = (y - 1) >> 1, wy = (y & 1) ? 192 : 64;   // weight of row j0 + 1
      if (j0 < 0) { j0 = 0; wy = 0; }
      if (j0 > 78) { j0 = 78; wy = 256; }
      const uint8_t* s0 = S + j0 * G; const uint8_t* s1 = s0 + G;
      const uint8_t* g0 = gloss + j0 * G; const uint8_t* g1 = g0 + G;
      for (int i = 0; i < G; i++) { sus[i] = s0[i] + (((s1[i] - s0[i]) * wy) >> 8); glo[i] = g0[i] + (((g1[i] - g0[i]) * wy) >> 8); }
      sus[G] = sus[G - 1]; glo[G] = glo[G - 1];
      uint16_t* ip = ink + y * gfx::W;
      const int fk = fadeK;
      const uint8_t* gr = grain + (y & (GT - 1)) * GT;
      int rx = 2 * L - 159, ry = 2 * y - 159, hy = dome.hly[y] * 26;
      int32_t bc = rx * nbx + ry * nby - boff * 2;
      const uint8_t* bay = gfx::BAYER[y & 3];
      for (int x = L; x <= R; x++, rx += 2, bc += 2 * nbx) {
        int i0 = (x - 1) >> 1, wx = (x & 1) ? 192 : 64;
        if (i0 < 0) { i0 = 0; wx = 0; }
        int sv = sus[i0] + (((sus[i0 + 1] - sus[i0]) * wx) >> 8);
        int gv = glo[i0] + (((glo[i0 + 1] - glo[i0]) * wx) >> 8);
        int bi = (bc >> 15) + 128; bi = bi < 0 ? 0 : (bi > 255 ? 255 : bi);
        int sh = sheenT[bi], gn = gr[x & (GT - 1)];
        int r = lqR + ((shR * sh) >> 8) + ((gnR * gn) >> 8);
        int g = lqG + ((shG * sh) >> 8) + ((gnG * gn) >> 8);
        int b = lqB + ((shB * sh) >> 8) + ((gnB * gn) >> 8);
        int iv = ip[x];
        if (iv) { iv = fade(iv, fk); ip[x] = (uint16_t)iv; }   // old ink fades
        int I = (iv >> 8) + ((sv * 140) >> 8); if (I > 255) I = 255;
        if (I) {
          int a = inkA[I];
          r += ((inkR[I] - r) * a) >> 8; g += ((inkG[I] - g) * a) >> 8; b += ((inkB[I] - b) * a) >> 8;
          // wet ink catches the sheen more strongly
          int ws = (sh * gv) >> 8;
          r += (shR * ws) >> 7; g += (shG * ws) >> 7; b += (shB * ws) >> 7;
        }
        if (gv > 8) { r += (glR * gv) >> 8; g += (glG * gv) >> 8; b += (glB * gv) >> 8; }
        int q = (rx * rx + ry * ry) >> 4; if (q > 1600) q = 1600;
        int hl = (dome.hlx[x] * hy) >> 16, sd = dome.vig[q];
        r = ((r * sd) >> 8) + hl; g = ((g * sd) >> 8) + hl; b = ((b * sd) >> 8) + hl;
        if (r > 470) r = 470; if (g > 470) g = 470; if (b > 470) b = 470;
        int d = bay[x & 3], d1 = d >> 1;
        o[x] = pkR[r + d1] | pkG[g + (d >> 2)] | pkB[b + d1];
      }
    }
  }

 private:
  static const int G = 80, NBR = 16, GT = 64, PK_N = 480;
  static constexpr float REV = 7.0f;                  // s for the brush to go once round
  static constexpr float STROKE = 6.2831853f * 0.93f; // a stroke's sweep (rad); then the lift
  static constexpr float LIFT = 1.1f;                 // s the brush is up (it slows a little: a breath), so each
  static constexpr float LIFT_SLOW = 0.85f;           // lap is ~385 degrees and the gap travels ~25 degrees a lap
  static constexpr float HALF_LIFE = 6.0f;            // s: old ink fades over about two laps
  static constexpr float DRIVE = 46.0f;               // px the circle's centre moves per g of lean
  static constexpr float CMAX = 19.0f;                // ... soft-limited near this
  static constexpr float CEN_TAU = 0.4f;              // s: the centre eases toward the lean
  static constexpr float SHAKE_TAU = 1.5f;            // s: ... and this much slower while shaking
  static constexpr float RIM = 67.0f;                 // px: the stroke's middle stays inside this radius
  static const int PRE_RUN = 84;                      // frames run at setup (the circle opens part-painted)

  uint16_t ink[gfx::W * gfx::W];                // settled pigment, Q8 (65535 = 255.99)
  uint8_t W[G * G], S[G * G], gloss[G * G];
  int16_t dW[G * G], dS[G * G];
  uint8_t grain[GT * GT];
  uint16_t recip[256];
  uint8_t glossT[257], sheenT[256]; uint16_t nrm[256];
  uint16_t inkR[256], inkG[256], inkB[256]; uint8_t inkA[256];
  int lqR, lqG, lqB, shR, shG, shB, gnR, gnG, gnB, glR, glG, glB;
  uint16_t pkR[PK_N], pkG[PK_N], pkB[PK_N];
  gfx::Dome dome;
  int nbx = 0, nby = 16384;
  float acx = 1, acy = 0;

  // the brush
  float bo[NBR], load[NBR], rate[NBR], bpx[NBR], bpy[NBR];
  float ccx = 0, ccy = 0, tcx = 0, tcy = 0, rad = 47, radT = 47, ang = 0, travelled = 0, dir = 1, wob = 0;
  float prevX = 0, prevY = 0, liftT = 0, tsec = 0;
  bool lifting = false;
  int fadeK = 0;
  float shk = 0;
  float restX = 0, restY = 1, dx = 0, dy = 1, ldx = 0, ldy = 1;
  uint32_t rng = 0xC0FFEE11u;

  bool started = false;

  static uint16_t sw(uint16_t c) { return (uint16_t)((c >> 8) | (c << 8)); }
  static float smooth(float e0, float e1, float x) { float t = (x - e0) / (e1 - e0); t = t < 0 ? 0 : (t > 1 ? 1 : t); return t * t * (3 - 2 * t); }
  uint32_t rnd() { rng ^= rng << 13; rng ^= rng >> 17; rng ^= rng << 5; return rng; }
  float rndf() { return (rnd() >> 8) * (1.0f / 16777216.0f); }

  // the fade per frame: ink -= ink * k / 65536 (and a little more, so it reaches 0)
  static int decayK(float dt) { return (int)((1.0f - exp2f(-dt / HALF_LIFE)) * 65536.0f + 0.5f); }
  static inline int fade(int v, int k) { v -= ((v * k) >> 16) + 1; return v < 0 ? 0 : v; }

  // where the lean puts the circle's centre: toward the low side, soft-limited near CMAX; lying flat, the middle
  void leanTarget(float gx, float gy) {
    float m = sqrtf(gx * gx + gy * gy), w = smooth(0.25f, 0.6f, m);
    float ox = DRIVE * (gx - restX) * w, oy = DRIVE * (gy - restY) * w;
    float q = (ox * ox + oy * oy) / (CMAX * CMAX), k = 1.0f / sqrtf(sqrtf(1.0f + q * q));
    tcx = ox * k; tcy = oy * k;
  }

  // a new stroke: the bristles reloaded and pressed down where the brush is now (a rounded, heavy start)
  void startStroke() {
    travelled = 0; lifting = false; liftT = 0;
    wob = rndf() * 6.28f;
    for (int k = 0; k < NBR; k++) {
      float o = (k + 0.5f) / NBR * 2.0f - 1.0f;
      bo[k] = o + (rndf() - 0.5f) * 0.08f;
      load[k] = 215.0f + rndf() * 40.0f;
      rate[k] = (0.36f + rndf() * 0.36f) * (1.0f + 0.6f * o * o);   // the edges run dry first, in the last third
    }
    pathPoint(0, prevX, prevY);
    float tx = -sinf(ang) * dir, ty = cosf(ang) * dir, nx = -ty, ny = tx;
    for (int k = 0; k < NBR; k++) {
      bpx[k] = prevX + nx * bo[k] * 8.0f; bpy[k] = prevY + ny * bo[k] * 8.0f;
      for (int a = 0; a < 12; a++) {   // a rounded cap behind each bristle's start
        float back = 6.0f * sqrtf(fmaxf(0.0f, 1.0f - bo[k] * bo[k])) * a / 11.0f;
        splat(bpx[k] - tx * back, bpy[k] - ty * back, 20);
      }
    }
  }

  // the brush's centre for the current angle: round the leaning centre, with a human wobble in the radius; the
  // circle shrinks if the lean would push it out of the glass
  void pathPoint(float f, float& x, float& y) const {
    float cm = sqrtf(ccx * ccx + ccy * ccy), rr = rad;
    if (rr + cm > RIM) rr = RIM - cm;
    float r = rr * (1.0f + 0.035f * sinf(f * 8.2f + wob) + 0.018f * sinf(f * 19.0f + wob * 2.0f));
    x = ccx + r * cosf(ang); y = ccy + r * sinf(ang);
  }

  void advance(float dt) {
    tsec += dt;
    float kl = 1.0f - expf(-dt / 0.45f);
    ldx += (dx - ldx) * kl; ldy += (dy - ldy) * kl;
    // the centre eases toward the lean; while shaking it barely follows (else the brush scribbles in place)
    float kc = 1.0f - expf(-dt / (CEN_TAU + SHAKE_TAU * smooth(0.08f, 0.35f, shk)));
    ccx += (tcx - ccx) * kc; ccy += (tcy - ccy) * kc;
    rad += (radT - rad) * (1.0f - expf(-dt / 2.5f));
    if (lifting) {   // a breath: the brush is up, still travelling (a little slower), its bristles following
      ang += dir * (6.2831853f / REV) * LIFT_SLOW * dt;
      liftT += dt;
      if (liftT >= LIFT) { radT = 44.0f + 6.0f * rndf(); startStroke(); }
    } else paint(dt);
    bleed(); bleed();
    buildGloss();
  }

  void paint(float dt) {
    float f = travelled / STROKE;
    float w = 6.2831853f / REV;
    if (f < 0.04f) w *= 0.5f + 0.5f * f / 0.04f;   // a slow, pressed start
    float da = w * dt;
    ang += dir * da; travelled += da; f = travelled / STROKE;
    if (f >= 1.0f) { lifting = true; liftT = 0; return; }
    // pressure: heavy at the start, swelling, thinning to a flick
    float p = 0.95f + 0.25f * (1.0f - smooth(0.0f, 0.10f, f)) + 0.18f * sinf(3.14159f * f * 1.4f + 0.3f);
    p *= 0.22f + 0.78f * (1.0f - smooth(0.86f, 1.0f, f));
    float hx, hy; pathPoint(f, hx, hy);
    float tx = hx - prevX, ty = hy - prevY, tl = sqrtf(tx * tx + ty * ty);
    if (tl < 1e-4f) return;
    float nx = -ty / tl, ny = tx / tl;
    float half = 6.8f * p;
    // each bristle drags from its last point to its new one, depositing while it has ink
    for (int k = 0; k < NBR; k++) {
      float ex = hx + nx * bo[k] * half, ey = hy + ny * bo[k] * half;
      float sx = bpx[k], sy = bpy[k], lx = ex - sx, ly = ey - sy, ll = sqrtf(lx * lx + ly * ly);
      int n = (int)(ll / 0.6f) + 1;
      for (int i = 1; i <= n; i++) {
        float t = (float)i / n;
        float ld = load[k];
        if (ld < 4) break;
        int dep = (int)((150.0f + 0.4f * ld) * (0.13f + 0.09f * p));   // steady until nearly dry
        if (ld < 95 && (int)(rnd() & 255) > (int)(ld * 2.6f)) dep = 0;   // drying: the bristle skips
        if (dep) splat(sx + lx * t, sy + ly * t, dep);
      }
      load[k] -= rate[k] * ll * (0.75f + 0.25f * p);
      if (load[k] < 0) load[k] = 0;
      bpx[k] = ex; bpy[k] = ey;
    }
    // water and suspended pigment under the brush
    int cx = (int)((hx + 80) * 0.5f), cy = (int)((hy + 80) * 0.5f), rr = (int)(half * 0.5f) + 1;
    int wl = (int)(150 + 60 * p); if (wl > 240) wl = 240;
    float ldm = 0; for (int k = 0; k < NBR; k += 4) ldm += load[k];   // the brush's wetness follows its load
    int wv = (int)(wl * fminf(1.0f, ldm / 4.0f / 160.0f));
    for (int j = cy - rr; j <= cy + rr; j++)
      for (int i = cx - rr; i <= cx + rr; i++) {
        if (i < 1 || j < 1 || i > G - 2 || j > G - 2) continue;
        float ddx = (i + 0.5f) * 2 - 80 - hx, ddy = (j + 0.5f) * 2 - 80 - hy, q = (ddx * ddx + ddy * ddy) / (half * half);
        if (q > 1.0f) continue;
        int c = j * G + i;
        int wq = (int)(wv * (1.0f - 0.5f * q * q));
        if (W[c] < wq) W[c] = (uint8_t)wq;
        int sv = S[c] + (int)(8.0f * (1.0f - q)); S[c] = (uint8_t)(sv > 64 ? 64 : sv);
      }
    prevX = hx; prevY = hy;
  }

  void splat(float x, float y, int v) {
    float px = x + 80.0f - 0.5f, py = y + 80.0f - 0.5f;
    int ix = (int)floorf(px), iy = (int)floorf(py);
    if (ix < 0 || iy < 0 || ix > 158 || iy > 158) return;
    int fx = (int)((px - ix) * 256), fy = (int)((py - iy) * 256);
    uint16_t* p = ink + iy * gfx::W + ix;
    add(p[0], ((256 - fx) * (256 - fy) * v) >> 8); add(p[1], (fx * (256 - fy) * v) >> 8);
    add(p[gfx::W], ((256 - fx) * fy * v) >> 8); add(p[gfx::W + 1], (fx * fy * v) >> 8);
  }
  static inline void add(uint16_t& p, int v) { int s = p + v; p = (uint16_t)(s > 65535 ? 65535 : s); }   // Q8

  // one pass of the wet layer: water runs toward down into wet neighbours, carrying its pigment; a heavy bead spills
  // into the dry; a little capillary spreading; evaporation; the pigment settles as the water goes
  void bleed() {
    memset(dW, 0, sizeof dW); memset(dS, 0, sizeof dS);
    const int ax = (int)(fabsf(ldx) * 256), ay = (int)(fabsf(ldy) * 256);
    const int sxn = ldx >= 0 ? 1 : -1, syn = ldy >= 0 ? G : -G;
    const int wsum = ax + ay > 0 ? ax + ay : 1;
    const int kx = (ax * 256) / wsum, ky = 256 - kx;
    bool any = false;
    for (int j = 1; j < G - 1; j++)
      for (int i = 1; i < G - 1; i++) {
        int c = j * G + i, w = W[c];
        if (w < 6) continue;
        any = true;
        int out = (w * 7) >> 8;   // ~3% a pass toward down
        int targets[2] = {c + sxn, c + syn}, share[2] = {(out * kx) >> 8, (out * ky) >> 8};
        for (int t = 0; t < 2; t++) {
          int n = targets[t], f = share[t];
          if (f <= 0) continue;
          if (!W[n] && w < 222) continue;          // dry lacquer: only a heavy bead spills
          if (W[n] >= 250) continue;
          int sp = (S[c] * f * recip[w]) >> 16;
          dW[c] -= f; dW[n] += f; dS[c] -= sp; dS[n] += sp;
        }
        // capillary: toward wetter-poorer wet neighbours, all four ways
        const int nb[4] = {c - 1, c + 1, c - G, c + G};
        for (int t = 0; t < 4; t++) {
          int n = nb[t], wn = W[n];
          if (wn == 0 || wn >= w) continue;
          int f = ((w - wn) * 10) >> 8;
          if (f <= 0) continue;
          int sp = (S[c] * f * recip[w]) >> 16;
          dW[c] -= f; dW[n] += f; dS[c] -= sp; dS[n] += sp;
        }
      }
    if (!any) return;

    for (int c = 0; c < G * G; c++) {
      int w = W[c] + dW[c], s = S[c] + dS[c];
      if (w > 0) w -= 1;   // evaporation: ~4 s behind the brush (two passes a frame)
      if (w < 0) w = 0;
      if (s < 0) s = 0;
      if (s > 0 && w < 48) {   // the pigment settles as the water goes, most at the drying edge
        int dep = w < 10 ? s : (s * (48 - w)) >> 6;
        if (dep > 0) {
          int i = c % G, j = c / G;
          static const uint8_t TW[4] = {1, 3, 3, 1};   // a tent over 4 x 4 px, so the settled ink stays smooth
          for (int b2 = 0; b2 < 4; b2++) {
            int yy = j * 2 - 1 + b2; if (yy < 0 || yy > 159) continue;
            for (int a2 = 0; a2 < 4; a2++) {
              int xx = i * 2 - 1 + a2; if (xx < 0 || xx > 159) continue;
              add(ink[yy * gfx::W + xx], (dep * TW[a2] * TW[b2] * 3) << 3);
            }
          }
          s -= dep;
        }
      }
      W[c] = (uint8_t)(w > 255 ? 255 : w); S[c] = (uint8_t)(s > 255 ? 255 : s);
    }
  }

  // the wet ink's gloss: its surface (the water's depth) lit by a light fixed in the world, up and to the left
  void buildGloss() {
    float ux = -ldx, uy = -ldy;
    float lx = ux * 0.80f + uy * 0.60f, ly = uy * 0.80f - ux * 0.60f;
    float Lx = lx * 0.6f, Ly = ly * 0.6f, Lz = 0.8f, hx = Lx, hy = Ly, hz = Lz + 1, hm = sqrtf(hx * hx + hy * hy + hz * hz);
    int Hx = (int)(hx / hm * 256), Hy = (int)(hy / hm * 256), Hz = (int)(hz / hm * 256);
    memset(gloss, 0, sizeof gloss);
    for (int j = 1; j < G - 1; j++)
      for (int i = 1; i < G - 1; i++) {
        int c = j * G + i, w = W[c];
        if (w < 20) continue;
        int gx = (W[c + 1] - W[c - 1]) * 3, gy = (W[c + G] - W[c - G]) * 3;   // Q8 slope of the wet surface
        int nh = ((-gx * Hx - gy * Hy) >> 8) + Hz;                           // Q8, unnormalised
        int g2 = (gx * gx + gy * gy) >> 10; if (g2 > 255) g2 = 255;
        nh = (nh * nrm[g2]) >> 8;   // / |n|
        nh = nh < 0 ? 0 : (nh > 256 ? 256 : nh);
        int wv = w > 120 ? 256 : (w * 546) >> 8;
        gloss[c] = (uint8_t)((glossT[nh] * wv + 14 * wv) >> 8);
      }
  }

  static int to8(float v) { int i = (int)(v * 255.0f + 0.5f); return i < 0 ? 0 : (i > 255 ? 255 : i); }
  void buildColours(int cwi) {
    const gfx::Colorway& cw = gfx::colorway(cwi);
    const float* F = cw.field; const float* D = cw.deep; const float* B = cw.bright;
    lqR = to8(F[0] * 0.30f); lqG = to8(F[1] * 0.30f); lqB = to8(F[2] * 0.30f);            // black lacquer
    shR = to8(D[0] * 0.50f + B[0] * 0.10f); shG = to8(D[1] * 0.50f + B[1] * 0.10f); shB = to8(D[2] * 0.50f + B[2] * 0.10f);
    gnR = to8(F[0] * 0.35f); gnG = to8(F[1] * 0.35f); gnB = to8(F[2] * 0.35f);
    glR = to8(B[0] * 0.30f + 0.30f); glG = to8(B[1] * 0.30f + 0.30f); glB = to8(B[2] * 0.30f + 0.30f);
    for (int i = 0; i < 256; i++) {   // ink by density: thin is deep, dense is the bright
      float t = i / 255.0f, c = smooth(0.05f, 0.80f, t), wh = smooth(0.80f, 1.0f, t) * 0.18f;
      inkR[i] = (uint16_t)to8(D[0] * 0.9f + (B[0] * 0.92f - D[0] * 0.9f) * c + wh);
      inkG[i] = (uint16_t)to8(D[1] * 0.9f + (B[1] * 0.92f - D[1] * 0.9f) * c + wh);
      inkB[i] = (uint16_t)to8(D[2] * 0.9f + (B[2] * 0.92f - D[2] * 0.9f) * c + wh);
      inkA[i] = (uint8_t)(255.0f * smooth(0.0f, 0.35f, t));
    }
  }
};
