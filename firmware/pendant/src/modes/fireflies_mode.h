// Mode "fireflies": fireflies over a summer meadow that slowly fall into step and flash together
// (design notes, batch 2, section 15). 48 fireflies wander (each its own sum of slow sines around a home in
// the swarm) and carry a phase oscillator; the oscillators are coupled through the mean field (Kuramoto: one order
// parameter per frame), so the flashes drift into unison over ~20-30 s. A flash is a soft glow near phase 0, eased.
// Revised 2026-12-07 ("the frame is the pendant's; the star is gravity's"): the meadow's grass is a silhouette fixed
// along the pendant's bottom edge (Setup's up and right) and never moves (no breeze, no lean), and so is the mist
// above it. A lean carries the swarm sideways toward the low side (in.gx, in.gy across the pendant, soft-saturated so
// a +-8 degree sway shifts it ~25 px and a big lean presses it against the glass), each firefly at once, with its own
// short lag (0.15-0.35 s) and reach (0.8-1.2x), wandering on around the carried home, always above the grass. The
// light of their flashes pools on the mist under the swarm, so it travels with them. A shake kicks them and scrambles
// their phases, and they find each other again.
//
// Technique: fixed point throughout the per-firefly and per-pixel work (Q8 positions, Q14 sines, Q32 phases); the
// glow is splatted into an 8-bit buffer in step() from two kernel tables, and draw() is one pass: the field under the
// dome, the glow through a colour ramp, and the grass from a precomputed coverage mask in the pendant's frame.
// Memory: ~46 KB (the 25.6 KB glow buffer, a 4.8 KB grass mask, ~16 KB of tables and fireflies).
#pragma once
#include <math.h>
#include <string.h>
#include <stdio.h>
#include "../mode.h"
#include "../gfx.h"

class FirefliesMode : public anim::Mode {
 public:
  FirefliesMode() {
    memset(glow, 0, sizeof glow);
    for (int i = 0; i < PK_N; i++) {
      int c5 = i >> 3, c6 = i >> 2;
      if (c5 > 31) c5 = 31;
      if (c6 > 63) c6 = 63;
      pkR[i] = swap16((uint16_t)(c5 << 11)); pkG[i] = swap16((uint16_t)(c6 << 5)); pkB[i] = swap16((uint16_t)c5);
    }
    // glow kernels by squared distance in 1/16 px^2: a tiny body, and a flash = hot core + wide soft halo
    for (int i = 0; i < NK; i++) {
      float d2 = (i + 0.5f) / 16.0f;
      kBody[i] = (uint8_t)lroundf(255.0f * clamp01(0.85f * expf(-d2 / (2.0f * 0.8f * 0.8f)) + 0.22f * expf(-d2 / (2.0f * 2.0f * 2.0f))));
      float f = 0.80f * expf(-d2 / (2.0f * 1.1f * 1.1f)) + 0.30f * expf(-d2 / (2.0f * 3.0f * 3.0f));
      f *= clamp01((64.0f - d2) / 14.0f);
      kFlash[i] = (uint8_t)lroundf(255.0f * clamp01(f));
    }
    // the flash by phase (256 steps a cycle): a quick eased rise, a slower fall, ~0.35 s at a 2.4 s period
    for (int i = 0; i < 256; i++) {
      float p = i / 256.0f; if (p > 0.5f) p -= 1.0f;   // -0.5..0.5, flash centred on 0
      float t = p * PERIOD;                            // seconds from the peak
      float v = t < 0 ? smooth(-0.11f, 0.0f, t) : 1.0f - smooth(0.0f, 0.24f, t);
      flashT[i] = (uint8_t)lroundf(255.0f * v);
    }
    buildGrass();
    for (int i = 0; i < 160; i++) poolU[i] = (uint8_t)lroundf(255.0f * (0.22f + 0.78f * expf(-(i / 44.0f) * (i / 44.0f))));
  }
  const char* name() const override { return "fireflies"; }

  void setup(const anim::Setup& s) override {
    dome.setup(s.upX, s.upY, s.rtX, s.rtY);
    rtX = s.rtX; rtY = s.rtY; pdX = -s.upX; pdY = -s.upY;   // the pendant's frame: the grass and the mist live in it
    buildColours(gfx::colorway(s.colorway));
    if (!started) {
      rng = 0x6C8E9CF5u;
      scx = -14.0f * pdX; scy = -14.0f * pdY;   // the swarm's home: a little above the centre, away from the grass
      int side0 = (int)(leanSide(s.downX, s.downY) * 256.0f);
      for (int i = 0; i < N; i++) {
        Fly& f = fl[i];
        // homes: a loose oval cloud, a little wider than tall
        float a = rnd() * 6.2831853f, r = sqrtf(rnd());
        f.hx = (int16_t)lroundf(cosf(a) * r * 36.0f);
        f.hy = (int16_t)lroundf(sinf(a) * r * 26.0f);
        for (int k = 0; k < 4; k++) {
          f.a[k] = (uint16_t)(rng >> 16); rnd();
          f.f[k] = (uint16_t)lroundf(65536.0f * (0.035f + 0.075f * rnd()));   // 9-28 s per wander cycle
          f.amp[k] = (uint8_t)lroundf(k < 2 ? 8.0f + 14.0f * rnd() : 3.0f + 6.0f * rnd());
        }
        f.near_ = rnd() < 0.35f ? 1 : 0;
        f.k = (uint16_t)lroundf(65536.0f / (0.35f + 0.9f * rnd()) / 24.0f);   // follow rate, per 1/24 s
        f.kl = (uint16_t)lroundf(65536.0f / (0.15f + 0.20f * rnd()) / 24.0f); // the lean's: 0.15-0.35 s
        f.lg = (uint8_t)lroundf(200.0f + 112.0f * rnd());                     // and how far it goes: 0.8-1.2x
        f.lo = (side0 * f.lg) >> 8;
        f.w = (int32_t)lroundf(65536.0f / PERIOD * (1.0f + DETUNE * (2.0f * rnd() - 1.0f)));
        // the power-on swarm is half in step (phases within +-0.4 turn), so the locking-in shows within ~15 s
        f.ph = (uint32_t)(int32_t)lroundf((rnd() - 0.5f) * 0.8f * 4294967296.0f);
        int tx, ty; wanderTarget(f, (int)(scx * 256.0f) + f.lo * rtX, (int)(scy * 256.0f) + f.lo * rtY, tx, ty);
        f.x = tx; f.y = ty; f.vx = f.vy = 0;
      }
      started = true;
    }
  }

  void step(const anim::Input& in) override {
    float dt = in.dt > 0.1f ? 0.1f : (in.dt < 0 ? 0 : in.dt);
    int dtq = (int)(dt * 65536.0f);
    tsec += dt;
    // Kuramoto order parameter (one per frame)
    int32_t C = 0, S = 0;
    for (int i = 0; i < N; i++) { uint16_t a = (uint16_t)(fl[i].ph >> 16); C += gfx::icos(a); S += gfx::isin(a); }
    float cf = C / (16384.0f * N), sf = S / (16384.0f * N);
    R = sqrtf(cf * cf + sf * sf);
    float psi = atan2f(sf, cf);
    int sinP = (int)lroundf(sinf(psi) * 16384.0f), cosP = (int)lroundf(cosf(psi) * 16384.0f);
    int KR = (int)lroundf(KCOUP * R * 65536.0f / 6.2831853f);   // angle units per second at sin = 1
    // a shake: kick them about and scramble the phases
    kickCool -= dt;
    bool kick = in.shake > 0.30f && kickCool <= 0;
    float shk = in.shake > 1.2f ? 1.2f : in.shake;
    if (kick) kickCool = 0.35f;
    // decay of kick velocity: half-life ~0.45 s
    int vdec = (int)lroundf(65536.0f * (1.0f - expf(-dt / 0.65f)));
    int frames256 = (int)(dt * 24.0f * 256.0f);
    int32_t lim2 = (int32_t)(RMAX * RMAX);
    const int scxq = (int)(scx * 256.0f), scyq = (int)(scy * 256.0f);
    const int sideQ = (int)(leanSide(in.gx, in.gy) * 256.0f);   // Q8 px across, toward the low side
    for (int i = 0; i < N; i++) {
      Fly& f = fl[i];
      // phase
      uint16_t a = (uint16_t)(f.ph >> 16);
      int s = (sinP * gfx::icos(a) - cosP * gfx::isin(a)) >> 14;   // sin(psi - theta), Q14
      int32_t rate = f.w + ((KR * s) >> 14);
      f.ph += (uint32_t)(rate * dtq);
      // wander toward its target
      for (int k = 0; k < 4; k++) f.a[k] = (uint16_t)(f.a[k] + ((f.f[k] * dtq) >> 16));
      // the lean carries it sideways at once (its own short lag and reach), wandering on around the carried home
      int kl = (f.kl * frames256) >> 8; if (kl > 65536) kl = 65536;
      int32_t lo = f.lo + (int32_t)(((int64_t)(((sideQ * f.lg) >> 8) - f.lo) * kl) >> 16), dlo = lo - f.lo;
      f.lo = lo; f.x += dlo * rtX; f.y += dlo * rtY;
      int txi, tyi; wanderTarget(f, scxq + lo * rtX, scyq + lo * rtY, txi, tyi);
      int kk = (f.k * frames256) >> 8;
      f.x += (int32_t)(((int64_t)(txi - f.x) * kk) >> 16) + (int32_t)(((int64_t)f.vx * dtq) >> 16);
      f.y += (int32_t)(((int64_t)(tyi - f.y) * kk) >> 16) + (int32_t)(((int64_t)f.vy * dtq) >> 16);
      if (kick) {
        f.vx += (int32_t)((rnd() - 0.5f) * KICK * shk * 256.0f);
        f.vy += (int32_t)((rnd() - 0.5f) * KICK * shk * 256.0f);
        f.ph += (uint32_t)((rnd() - 0.5f) * shk * 4294967296.0f);
      }
      f.vx -= (int32_t)(((int64_t)f.vx * vdec) >> 16);
      f.vy -= (int32_t)(((int64_t)f.vy * vdec) >> 16);
      // stay in the glass and above the grass
      int px = f.x >> 8, py = f.y >> 8;
      int32_t r2 = px * px + py * py;
      if (r2 > lim2) { f.x -= f.x >> 4; f.y -= f.y >> 4; }
      int along = px * pdX + py * pdY;          // px toward the pendant's bottom (the grass)
      if (along > FLOOR) { int p = (along - FLOOR) << 6; f.x -= p * pdX; f.y -= p * pdY; }
    }
    // the glow buffer: clear, then splat every firefly
    memset(glow, 0, sizeof glow);
    int sum = 0;
    int32_t across = 0;
    for (int i = 0; i < N; i++) { splatFly(fl[i]); sum += flashT[fl[i].ph >> 24]; across += fl[i].x * rtX + fl[i].y * rtY; }
    pulse = sum / N;   // 0..255: the meadow's mist brightens when they flash together
    swarmU = (across / N >> 8) + 80;   // and the light pools under the swarm, wherever the lean has carried it
  }

  MODE_HOT void draw(uint16_t* fb) override {
    const gfx::RoundMask& msk = gfx::mask();
    // the pendant's frame, Q15 px from the centre: u across (its right), v toward its bottom
    const int ux = rtX << 14, uy = rtY << 14, vx = pdX << 14, vy = pdY << 14;   // per half pixel (Q14): Q15 per pixel
    const int pl = pulse + 48, su = swarmU < 0 ? 0 : (swarmU > 159 ? 159 : swarmU);
    for (int y = 0; y < gfx::W; y++) {
      uint16_t* o = fb + y * gfx::W;
      int L = msk.L[y], R_ = msk.R[y];
      if (L > R_) { memset(o, 0, gfx::W * 2); continue; }
      for (int x = 0; x < L; x++) o[x] = 0;
      for (int x = R_ + 1; x < gfx::W; x++) o[x] = 0;
      const uint8_t* gp = glow + y * gfx::W;
      int rx = 2 * L - 159, ry = 2 * y - 159, q2 = rx * rx + ry * ry, hy = dome.hly[y] * 26;
      int32_t u = rx * ux + ry * uy, v = rx * vx + ry * vy;
      const uint8_t* bay = gfx::BAYER[y & 3];
      for (int x = L; x <= R_; x++, q2 += 4 * rx + 4, rx += 2, u += 2 * ux, v += 2 * vx) {
        int qv = q2 >> 4; if (qv > 1600) qv = 1600;
        int hl = (dome.hlx[x] * hy) >> 16, sh = dome.vig[qv];
        int vi = (v >> 15) + 80, ui = (u >> 15) + 80;
        vi = vi < 0 ? 0 : (vi > 159 ? 159 : vi);
        ui = ui < 0 ? 0 : (ui > 159 ? 159 : ui);
        int du = ui - su; du = du < 0 ? -du : du;
        int lp = (pl * poolU[du]) >> 8;   // the swarm's light on the mist: its flashes and a steady glow, pooled under it
        int r = bgR[qv] + (((skR[vi] + ((spR[vi] * lp) >> 8)) * sh) >> 8);
        int g = bgG[qv] + (((skG[vi] + ((spG[vi] * lp) >> 8)) * sh) >> 8);
        int b = bgB[qv] + (((skB[vi] + ((spB[vi] * lp) >> 8)) * sh) >> 8);
        int gv = gp[x];
        if (gv) { r += (lR[gv] * sh) >> 8; g += (lG[gv] * sh) >> 8; b += (lB[gv] * sh) >> 8; }
        // grass: depth above the ground line along "up", then the mask
        int dd = ground[ui] - (v >> 15);
        if (dd < GH) {
          int cov;
          if (dd <= 0) cov = 255;
          else cov = gmask[dd * 160 + ui];
          if (cov) {
            int gr = (grR * sh) >> 8, gg = (grG * sh) >> 8, gb = (grB * sh) >> 8;
            r += ((gr - r) * cov) >> 8; g += ((gg - g) * cov) >> 8; b += ((gb - b) * cov) >> 8;
          }
        }
        r += hl; g += hl; b += hl;
        int d = bay[x & 3], d1 = d >> 1;
        o[x] = pkR[r + d1] | pkG[g + (d >> 2)] | pkB[b + d1];
      }
    }
  }

  int profile(char* out, int cap, uint32_t frames) override {
    (void)frames;
    return snprintf(out, cap, "fireflies: in step %.2f (0 scattered, 1 in unison)", R);
  }

 private:
  static const int N = 48;
  static constexpr float PERIOD = 2.4f;    // s per flash cycle
  static constexpr float DETUNE = 0.04f;   // natural frequencies spread +-4 %
  static constexpr float KCOUP = 0.36f;    // coupling, rad/s: locks from scattered in ~20-30 s
  static constexpr float KICK = 90.0f;     // px/s of a shake's push
  static constexpr float LEAN = 50.0f;     // px: the swarm's sideways drift toward the low side, at most
  static constexpr float LEAN_K = 0.38f;   // in g of sideways lean: tanh knee (a +-8 degree sway drifts ~25 px)
  static constexpr float RMAX = 66.0f;
  static const int FLOOR = 40;             // fireflies stay above this, px toward down from the centre
  static const int GH = 30;                // grass mask rows
  static const int NK = 1024;              // kernels: d^2 < 64 px^2 in 1/16 px^2
  static const int SR = 8;                 // sprite radius
  static const int PK_N = 420;

  struct Fly {
    int32_t x, y, vx, vy;   // Q8 px from the centre; Q8 px/s
    int32_t w;              // natural rate, angle units (65536 a turn) per s
    uint32_t ph;            // flash phase, Q32 turns
    uint16_t a[4], f[4];    // wander phases and rates (angle units, per s)
    uint16_t k, kl;         // follow rates per 1/24 s, Q16: the wander's, and the lean's
    int32_t lo;             // how far the lean has carried it across, Q8 px
    uint8_t lg;             // its share of the swarm's drift, Q8
    int16_t hx, hy;         // home in the swarm, px
    uint8_t amp[4];
    uint8_t near_;
  };

  uint8_t glow[gfx::W * gfx::W];
  uint8_t gmask[GH * 160];       // grass coverage by (depth above the ground line, across)
  int16_t ground[160];           // the ground line, px toward down, by across + 80
  uint8_t kBody[NK], kFlash[NK], flashT[256];
  uint8_t bgR[1601], bgG[1601], bgB[1601];
  uint8_t lR[256], lG[256], lB[256];
  uint8_t skR[160], skG[160], skB[160], spR[160], spG[160], spB[160];   // the sky's mist and its flash, by v + 80
  uint8_t poolU[160];                                                   // the swarm's light, by px across from it
  uint16_t pkR[PK_N], pkG[PK_N], pkB[PK_N];
  int grR = 0, grG = 0, grB = 0;
  gfx::Dome dome;
  Fly fl[N];

  float scx = 0, scy = 0, tsec = 0, kickCool = 0, R = 0;
  int rtX = 1, rtY = 0, pdX = 0, pdY = 1, pulse = 0, swarmU = 80;
  uint32_t rng = 1;
  bool started = false;

  static uint16_t swap16(uint16_t c) { return (uint16_t)((c >> 8) | (c << 8)); }
  static float clamp01(float v) { return v < 0 ? 0 : (v > 1 ? 1 : v); }
  static float smooth(float e0, float e1, float x) { float t = clamp01((x - e0) / (e1 - e0)); return t * t * (3 - 2 * t); }
  float rnd() { rng ^= rng << 13; rng ^= rng >> 17; rng ^= rng << 5; return (rng >> 8) * (1.0f / 16777216.0f); }

  // how far a lean carries the swarm across the pendant, toward the low side, px
  float leanSide(float gx, float gy) const { return LEAN * tanhf((gx * rtX + gy * rtY) / LEAN_K); }

  void wanderTarget(const Fly& f, int cxq, int cyq, int& tx, int& ty) const {   // centre in Q8 px
    int ox = f.hx * 256 + f.amp[0] * gfx::isin(f.a[0]) / 64 + f.amp[2] * gfx::isin(f.a[2]) / 64;
    int oy = f.hy * 256 + f.amp[1] * gfx::isin(f.a[1]) / 64 + f.amp[3] * gfx::isin(f.a[3]) / 64;
    tx = cxq + ox;
    ty = cyq + oy;
  }

  MODE_HOT void splatFly(const Fly& f) {
    int fv = flashT[f.ph >> 24];
    int body = f.near_ ? 120 : 70, flash = f.near_ ? fv : (fv * 170) >> 8;
    int scale = f.near_ ? 16 : 26;   // far ones: smaller kernels
    int cx = f.x + (80 << 8), cy = f.y + (80 << 8);
    int x0 = (cx >> 8) - SR, x1 = (cx >> 8) + SR, y0 = (cy >> 8) - SR, y1 = (cy >> 8) + SR;
    if (x0 < 0) x0 = 0; if (y0 < 0) y0 = 0; if (x1 > 159) x1 = 159; if (y1 > 159) y1 = 159;
    for (int y = y0; y <= y1; y++) {
      int dy = (y << 8) + 128 - cy, dy2 = (dy * dy) >> 12;   // 1/16 px^2
      uint8_t* o = glow + y * gfx::W;
      for (int x = x0; x <= x1; x++) {
        int dx = (x << 8) + 128 - cx, idx = (((dx * dx) >> 12) + dy2) * scale >> 4;
        if (idx >= NK) continue;
        int add = (body * kBody[idx] + flash * kFlash[idx]) >> 8;
        if (!add) continue;
        int s = o[x] + add;
        o[x] = (uint8_t)(s > 255 ? 255 : s);
      }
    }
  }

  // ---- setup-time builds (float is fine) ----------------------------------------------------------------
  void buildGrass() {
    for (int i = 0; i < 160; i++) {
      float u = i - 80.0f;
      ground[i] = (int16_t)lroundf(51.0f + 2.5f * sinf(u * 0.045f + 1.3f) + 1.5f * sinf(u * 0.11f + 0.4f) - 3.0f * expf(-(u + 30) * (u + 30) / 500.0f));
    }
    // blades: tapered, curved; a few taller seed stalks with a head
    struct Blade { float u, h, w, lean, curve; int head; };
    Blade bl[90];
    int nb = 0;
    uint32_t h = 0x1234567u;
    auto r01 = [&h]() { h ^= h << 13; h ^= h >> 17; h ^= h << 5; return (h >> 8) * (1.0f / 16777216.0f); };
    for (float u = -78; u < 78 && nb < 90; u += 1.6f + 1.8f * r01()) {
      Blade b;
      b.u = u; b.h = 7.0f + 13.0f * r01() * r01() + 5.0f * r01();
      b.w = 0.9f + 0.7f * r01(); b.lean = (r01() - 0.5f) * 0.5f; b.curve = (r01() - 0.4f) * 0.8f;
      b.head = 0;
      if (r01() < 0.08f) { b.h = 21.0f + 6.0f * r01(); b.w = 0.75f; b.head = 1; b.curve *= 0.4f; }
      bl[nb++] = b;
    }
    // 4x4 samples a pixel. Per sample row, each blade's span (and seed head) is worked out once and only the samples
    // near it are tested, with the same float tests as a test of every sample against every blade (which took ~24 s
    // on the C3's software float; this is the same mask in a few ms).
    uint8_t hits[160];
    for (int d = 0; d < GH; d++) {
      memset(hits, 0, sizeof hits);
      for (int sy = 0; sy < 4; sy++) {
        float hgt = d - 0.5f + (sy + 0.5f) / 4.0f;   // px above the ground line
        uint8_t in[640];                            // sample j = 4 * i + sx
        memset(in, hgt <= 0.0f ? 1 : 0, sizeof in);
        if (hgt > 0.0f)
          for (int k = 0; k < nb; k++) {
            const Blade& b = bl[k];
            if (hgt > b.h + 2.5f) continue;
            float t = hgt / b.h;
            if (t <= 1.0f) {
              float cu = b.u + b.lean * hgt + b.curve * b.h * t * t;
              float half = b.w * (1.0f - t);
              markSpan(in, cu, half, [&](float u) { return fabsf(u - cu) < half; });
            }
            if (b.head) {   // a small oval seed head at the top
              float hx = b.u + b.lean * b.h + b.curve * b.h, ey = (hgt - b.h - 0.6f) / 2.0f;
              if (ey * ey < 1.0f)
                markSpan(in, hx, 1.1f, [&](float u) { float ex = (u - hx) / 1.1f; return ex * ex + ey * ey < 1.0f; });
            }
          }
        for (int j = 0; j < 640; j++) hits[j >> 2] += in[j];
      }
      for (int i = 0; i < 160; i++) {
        float cov = 0;
        for (int n = 0; n < hits[i]; n++) cov += 1.0f / 16.0f;   // summed as before, so the rounding is the same
        gmask[d * 160 + i] = (uint8_t)lroundf(255.0f * cov);
      }
    }
  }
  // marks the samples within c +- r (plus a sample of slack each side) that pass test(u); u as the sample's offset
  template <class F> static void markSpan(uint8_t* in, float c, float r, F test) {
    int j0 = (int)floorf((c - r + 80.375f) * 4.0f) - 2, j1 = (int)ceilf((c + r + 80.375f) * 4.0f) + 2;
    if (j0 < 0) j0 = 0;
    if (j1 > 639) j1 = 639;
    for (int j = j0; j <= j1; j++) {
      float u = (j >> 2) - 80.0f + ((j & 3) + 0.5f) / 4.0f - 0.5f;
      if (!in[j] && test(u)) in[j] = 1;
    }
  }

  struct C3 { float r, g, b; };
  static C3 mixc(C3 a, C3 b, float t) { return {a.r + (b.r - a.r) * t, a.g + (b.g - a.g) * t, a.b + (b.b - a.b) * t}; }
  static int to8(float v) { int i = (int)(v * 255.0f + 0.5f); return i < 0 ? 0 : (i > 255 ? 255 : i); }

  void buildColours(const gfx::Colorway& cw) {
    const C3 F = {cw.field[0], cw.field[1], cw.field[2]}, D = {cw.deep[0], cw.deep[1], cw.deep[2]};
    const C3 B = {cw.bright[0], cw.bright[1], cw.bright[2]}, Wt = {1, 1, 1};
    // the night sky: the field, a touch of deep low down near the meadow is left to the glow
    for (int q = 0; q <= 1600; q++) {
      float r2 = q / 1600.0f, sh = 1.0f - 0.35f * r2, e = sqrtf(r2) - 0.72f;
      if (e < 0) e = 0;
      float v = 1.0f - 0.45f * fminf(e / 0.28f, 1.0f);
      bgR[q] = (uint8_t)to8((F.r * sh * 0.85f + 0.010f) * v);
      bgG[q] = (uint8_t)to8((F.g * sh * 0.85f + 0.010f) * v);
      bgB[q] = (uint8_t)to8((F.b * sh * 0.85f + 0.010f) * v);
    }
    // glow ramp over the sky: deep halo -> warm mix -> bright -> toward white
    C3 M = mixc(D, B, 0.55f);
    float lum = 0.30f * M.r + 0.59f * M.g + 0.11f * M.b;
    M = {clamp01(lum + (M.r - lum) * 1.3f), clamp01(lum + (M.g - lum) * 1.3f), clamp01(lum + (M.b - lum) * 1.3f)};
    const float I[6] = {0.0f, 0.10f, 0.28f, 0.55f, 0.80f, 1.0f};
    const C3 S[6] = {F, mixc(F, D, 0.8f), M, B, mixc(B, Wt, 0.45f), mixc(B, Wt, 0.8f)};
    for (int v = 0; v < 256; v++) {
      float x = v / 255.0f;
      C3 c = S[5];
      for (int k = 0; k < 5; k++)
        if (x <= I[k + 1]) { c = mixc(S[k], S[k + 1], (x - I[k]) / (I[k + 1] - I[k])); break; }
      lR[v] = (uint8_t)to8(c.r - F.r); lG[v] = (uint8_t)to8(c.g - F.g); lB[v] = (uint8_t)to8(c.b - F.b);
    }
    lR[0] = lG[0] = lB[0] = 0;
    // the sky: a dusky mist that rises toward the meadow (by v, px toward down), and the light it takes from a flash
    for (int i = 0; i < 160; i++) {
      float v = i - 80.0f, m = smooth(-30.0f, 54.0f, v), mm = m * m;
      C3 mist = mixc(D, B, 0.12f);
      skR[i] = (uint8_t)to8(mist.r * 0.50f * mm); skG[i] = (uint8_t)to8(mist.g * 0.50f * mm); skB[i] = (uint8_t)to8(mist.b * 0.50f * mm);
      float pw = 1.4f * (0.035f + 0.10f * m);   // x1.4: pooled under the swarm (poolU), so the mean is as before
      spR[i] = (uint8_t)to8(B.r * pw); spG[i] = (uint8_t)to8(B.g * pw); spB[i] = (uint8_t)to8(B.b * pw);
    }
    // the grass: a near-black silhouette with a breath of the colourway
    C3 G = mixc({0.004f, 0.004f, 0.006f}, D, 0.10f);
    grR = to8(G.r); grG = to8(G.g); grB = to8(G.b);
  }
};
