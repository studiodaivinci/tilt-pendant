// Mode "rain": rain on a night window (design notes, batch 2, section 20). Behind the glass a city at night,
// out of focus: soft discs of light on a dark gradient. The city stays level with the world (it turns against a
// lean, eased), while the drops sit on the glass, which is the pendant. Small drops gather as the rain lands and merge;
// every few seconds one drop swells past its limit and runs toward down with a slight wobble, picking up the drops in
// its path and leaving a line of tiny ones behind. A shake shakes several loose at once. Each drop is a lens: inside
// it the city shows shrunk and upside down, with a dark edge, a bright glint toward the light and a faint caustic.
//
// Technique: the city is a 200 x 200 8-bit light map baked once (colour free); every frame step() samples it through
// the eased rotation into an 8-bit light buffer (two adds and a load per pixel), then draws each drop into that
// buffer as a lens (fixed point, tables for the edge, glint and rim). draw() maps light to the colourway's ramp,
// puts it under the dome and packs it (three table lookups). All per-pixel and per-drop maths is integer; the drops'
// own motion (a handful running at once) uses a few floats.
// Memory: ~72 KB (40 KB light map, 25.6 KB light buffer, the drops and tables), one block.
#pragma once
#include <math.h>
#include <string.h>
#include "../mode.h"
#include "../gfx.h"

class RainMode : public anim::Mode {
 public:
  RainMode() {
    for (int i = 0; i < PK_N; i++) {   // gfx::pack's arithmetic, one channel at a time (dither added by the caller)
      int c5 = i >> 3, c6 = i >> 2;
      if (c5 > 31) c5 = 31; if (c6 > 63) c6 = 63;
      pkR[i] = sw((uint16_t)(c5 << 11)); pkG[i] = sw((uint16_t)(c6 << 5)); pkB[i] = sw((uint16_t)c5);
    }
    for (int k = 0; k < 512; k++) {   // lens tables by rho^2 (Q8, 256 = the drop's edge)
      float rho = sqrtf(k / 256.0f);
      float e = rho < 0.55f ? 1.0f : (rho > 1.0f ? 0.0f : (rho - 0.55f) / 0.45f);
      e = e * e * (3 - 2 * e);
      edgeT[k] = (uint8_t)(255.0f * (1.0f - 0.88f * e));
      rimT[k] = (uint8_t)(130.0f * expf(-((rho - 0.84f) / 0.11f) * ((rho - 0.84f) / 0.11f)));
    }
    for (int k = 0; k < 256; k++) specT[k] = (uint8_t)(230.0f * expf(-(k / 256.0f) / 0.035f));
    buildCity();
  }
  const char* name() const override { return "rain"; }

  void setup(const anim::Setup& s) override {
    dome.setup(s.upX, s.upY, s.rtX, s.rtY);
    buildRamp(gfx::palette(s.colorway));
    float lx = -0.38f * s.rtX + 0.50f * s.upX, ly = -0.38f * s.rtY + 0.50f * s.upY, ln = sqrtf(lx * lx + ly * ly);
    lightX = (int)(256.0f * lx / ln); lightY = (int)(256.0f * ly / ln);
    if (!started) {
      ang = atan2f(s.downX, s.downY);
      float gm = sqrtf(s.downX * s.downX + s.downY * s.downY);
      if (gm > 0.2f) { gdx = s.downX / gm; gdy = s.downY / gm; }
      rng = 0x2545F491u ^ (uint32_t)(s.colorway * 7919 + 3);
      seedDrops();
      runTimer = 2.5f;
      started = true;
    }
  }

  void step(const anim::Input& in) override {
    float dt = in.dt > 0.1f ? 0.1f : (in.dt < 0 ? 0 : in.dt);
    float gm = sqrtf(in.gx * in.gx + in.gy * in.gy);
    if (gm > 0.2f) { gdx = in.gx / gm; gdy = in.gy / gm; }
    gmag = gm;
    // the city stays level with the world: its angle eases after gravity (~0.35 s); lying flat it holds
    if (gm > 0.25f) ang = wrapPi(ang + wrapPi(atan2f(in.gx, in.gy) - ang) * (1.0f - expf(-dt / 0.35f)));
    cQ = (int)(cosf(ang) * 16384.0f); sQ = (int)(sinf(ang) * 16384.0f);

    // rain lands: small drops, merging with what they touch
    arrive += dt * ARRIVALS;
    while (arrive >= 1.0f) {
      arrive -= 1.0f;
      float a = rnd() * 6.2832f, rr = 77.0f * sqrtf(rnd()), u = rnd();
      int i = add(80.0f + rr * cosf(a), 80.0f + rr * sinf(a), 0.8f + 1.5f * u * u);
      if (i >= 0) settle(i);
    }
    // every few seconds one drop is fed until it lets go (the grown drop swells over ~1 s)
    runTimer -= dt;
    if (runTimer <= 0) {
      runTimer = 2.5f + 2.5f * rnd();
      if (running() < 3 && gm > 0.35f) {
        int b = pickFeed();
        if (b >= 0) feed[b] = 1;
      }
    }
    int32_t vRun = (int32_t)(V_RUN / (gm < 0.35f ? 0.35f : gm));   // integer: compared per drop
    for (int i = 0; i < NMAX; i++) {
      Drop& d = drop[i];
      if (!d.alive) continue;
      if (d.fresh) d.fresh--;
      if (feed[i] && !d.run) {   // swelling: another drop's worth every half second until it goes
        d.vol += (int32_t)(dt * 0.8f * V_RUN);
        setR(d);
        if (touchMerge(i)) continue;
      }
      if (!d.run && gm > 0.35f && d.vol > vRun) { d.run = 1; feed[i] = 0; d.stopVol = (int32_t)(0.42f * V_RUN); d.ph = rnd() * 6.2832f; }
    }
    // a shake shakes several loose at once (shorter runs)
    if (shakeCool > 0) shakeCool -= dt;
    if (in.shake > 0.3f && shakeCool <= 0 && gm > 0.35f) {
      shakeCool = 1.2f;
      for (int k = 0; k < 5; k++) {
        int best = -1; int32_t bv = (int32_t)(V_RUN * 0.11f);   // r > ~2.4 px
        for (int i = 0; i < NMAX; i++) if (drop[i].alive && !drop[i].run && drop[i].vol > bv) { bv = drop[i].vol; best = i; }
        if (best < 0) break;
        Drop& d = drop[best];
        d.run = 1; d.stopVol = d.vol / 2; d.ph = rnd() * 6.2832f; feed[best] = 0;
      }
    }
    // the runners: along gravity with a wobble and a stick-slip pace; they gather what they touch, leave a trail
    for (int i = 0; i < NMAX; i++) {
      Drop& d = drop[i];
      if (!d.alive || !d.run) continue;
      d.ph += dt * 2.3f;
      float wob = 0.20f * sinf(d.ph) + 0.09f * sinf(2.3f * d.ph + 1.0f);
      float slip = 0.62f + 0.38f * sinf(0.55f * d.ph + 2.0f);
      float big = d.vol / (float)V_RUN; if (big > 2.0f) big = 2.0f;
      float sp = RUN_SPEED * (0.55f + 0.45f * big) * slip * (gm > 1.0f ? 1.0f : gm);
      float cw = cosf(wob), sw2 = sinf(wob);
      float vx = (gdx * cw - gdy * sw2) * sp, vy = (gdx * sw2 + gdy * cw) * sp;
      int mx = (int)(vx * dt * 256.0f), my = (int)(vy * dt * 256.0f);
      float vn = sqrtf(vx * vx + vy * vy);
      if (vn > 0.01f) { d.ux = (int16_t)(16384.0f * vx / vn); d.uy = (int16_t)(16384.0f * vy / vn); }
      d.x += mx; d.y += my;
      d.trail += (int32_t)(sqrtf((float)(mx * mx + my * my)));
      touchMerge(i);
      if (!d.alive) continue;
      if (d.trail > d.gap) {   // a tiny drop left behind at the tail
        d.trail = 0; d.gap = (int32_t)((3.0f + 3.0f * rnd()) * 256.0f);
        float rt = 0.7f + 0.45f * rnd();
        int32_t tv = (int32_t)(64.0f * rt * rt * rt);
        if (d.vol - tv > 0) {
          float back = d.r8 / 256.0f * 0.7f, side = (rnd() - 0.5f) * d.r8 / 256.0f * 0.8f;
          int k = add(d.x / 256.0f - gdx * back - gdy * side, d.y / 256.0f - gdy * back + gdx * side, rt);
          if (k >= 0) { drop[k].fresh = 40; d.vol -= tv; setR(d); }
        }
      }
      if (d.vol < d.stopVol) { d.run = 0; d.fresh = 0; }
      int32_t ex = d.x - 80 * 256, ey = d.y - 80 * 256, lim = 80 * 256 + d.r8;
      if (ex > lim || ex < -lim || ey > lim || ey < -lim || (int64_t)ex * ex + (int64_t)ey * ey > (int64_t)lim * lim) {
        d.alive = 0; d.run = 0; feed[i] = 0;
      }
    }
    renderCity();
    for (int pass = 0; pass < 2; pass++)
      for (int i = 0; i < NMAX; i++)
        if (drop[i].alive && (int)drop[i].run == pass) renderDrop(drop[i]);
  }

  MODE_HOT void draw(uint16_t* fb) override {
    const gfx::RoundMask& m = gfx::mask();
    for (int y = 0; y < gfx::W; y++) {
      uint16_t* o = fb + y * gfx::W;
      int L = m.L[y], R = m.R[y];
      if (L > R) { memset(o, 0, gfx::W * 2); continue; }
      for (int x = 0; x < L; x++) o[x] = 0;
      for (int x = R + 1; x < gfx::W; x++) o[x] = 0;
      const uint8_t* li = light + y * gfx::W;
      int rx = 2 * L - 159, q2 = rx * rx + (2 * y - 159) * (2 * y - 159), hy = dome.hly[y] * 26;
      const uint8_t* bay = gfx::BAYER[y & 3];
      for (int x = L; x <= R; x++, q2 += 4 * rx + 4, rx += 2) {
        int I = li[x];
        int qv = q2 >> 4, sh = dome.vig[qv > 1600 ? 1600 : qv], hl = (dome.hlx[x] * hy) >> 16;
        int d = bay[x & 3], d1 = d >> 1;
        o[x] = pkR[((rampR[I] * sh) >> 8) + hl + d1] | pkG[((rampG[I] * sh) >> 8) + hl + (d >> 2)] |
               pkB[((rampB[I] * sh) >> 8) + hl + d1];
      }
    }
  }

 private:
  static const int MW = 200;           // the city light map, world px, centred on the screen's centre
  static const int NMAX = 150;         // drops
  static const int PK_N = 320;
  static const int V_RUN = 10648;      // volume (4 r)^3 at which a drop runs on upright glass: r = 5.5 px
  static constexpr float ARRIVALS = 5.0f;    // drops landing per second
  static constexpr float RUN_SPEED = 24.0f;  // px/s for a drop just past the limit, at full pace

  struct Drop {
    int32_t x, y;        // centre, Q8 screen px
    int32_t vol;         // (4 r)^3, r in px
    int32_t stopVol;     // a runner stops below this
    int32_t trail, gap;  // Q8 px run since the last trail drop, and the next gap
    int16_t r8;          // radius, Q8 px
    int16_t ux, uy;      // a runner's heading, Q14
    uint8_t run, alive;
    uint8_t fresh;       // frames a trail drop is ignored by runners
    float ph;            // wobble phase
  };

  uint8_t city[MW * MW];
  uint8_t light[gfx::W * gfx::W];
  uint16_t pkR[PK_N], pkG[PK_N], pkB[PK_N];
  uint8_t rampR[256], rampG[256], rampB[256];
  uint8_t edgeT[512], rimT[512], specT[256];
  Drop drop[NMAX];
  uint8_t feed[NMAX];
  gfx::Dome dome;
  float ang = 0, gdx = 0, gdy = 1, gmag = 1, arrive = 0, runTimer = 0, shakeCool = 0;
  int cQ = 16384, sQ = 0, lightX = -150, lightY = -200;
  uint32_t rng = 1;
  bool started = false;

  static inline uint16_t sw(uint16_t v) { return (uint16_t)((v >> 8) | (v << 8)); }
  static inline float wrapPi(float a) {
    while (a > 3.14159265f) a -= 6.2831853f;
    while (a < -3.14159265f) a += 6.2831853f;
    return a;
  }
  float rnd() { rng ^= rng << 13; rng ^= rng >> 17; rng ^= rng << 5; return (rng >> 8) * (1.0f / 16777216.0f); }

  static void setR(Drop& d) { d.r8 = (int16_t)(64.0f * cbrtf((float)(d.vol > 1 ? d.vol : 1))); }

  int running() const { int n = 0; for (int i = 0; i < NMAX; i++) n += drop[i].alive && drop[i].run; return n; }

  // a new static drop at screen px (x, y), radius r px; -1 if full
  int add(float x, float y, float r) {
    for (int i = 0; i < NMAX; i++)
      if (!drop[i].alive) {
        Drop& d = drop[i];
        d.x = (int32_t)(x * 256.0f); d.y = (int32_t)(y * 256.0f);
        d.vol = (int32_t)(64.0f * r * r * r); setR(d);
        d.run = 0; d.alive = 1; d.fresh = 0; d.ux = 0; d.uy = 16384; d.trail = 0; d.gap = 4 * 256; d.ph = 0; d.stopVol = 0;
        feed[i] = 0;
        return i;
      }
    return -1;
  }
  static bool touching(const Drop& a, const Drop& b, int slack) {
    int32_t lim = a.r8 + b.r8 - slack, dx = a.x - b.x, dy = a.y - b.y;
    if (dx > lim || dx < -lim || dy > lim || dy < -lim) return false;
    return dx * dx + dy * dy < lim * lim;
  }
  // a absorbs b: volumes add, a moves toward b by b's share
  void absorb(int ia, int ib) {
    Drop& a = drop[ia]; Drop& b = drop[ib];
    int32_t v = a.vol + b.vol;
    a.x += (int32_t)((int64_t)(b.x - a.x) * b.vol / v);
    a.y += (int32_t)((int64_t)(b.y - a.y) * b.vol / v);
    a.vol = v; setR(a);
    if (feed[ib]) feed[ia] = 1;
    b.alive = 0; b.run = 0; feed[ib] = 0;
  }
  // a newly landed drop merges with what it touches (the bigger one keeps its place), a few times over
  void settle(int i) {
    for (int pass = 0; pass < 4 && i >= 0; pass++) {
      int hit = -1;
      for (int j = 0; j < NMAX; j++)
        if (j != i && drop[j].alive && touching(drop[i], drop[j], 64)) { hit = j; break; }
      if (hit < 0) return;
      if (drop[hit].run || drop[hit].vol >= drop[i].vol) { absorb(hit, i); i = hit; }
      else absorb(i, hit);
    }
  }
  // drop i takes in every drop it touches (fresh trail drops excepted); false if it was itself taken
  bool touchMerge(int i) {
    for (int j = 0; j < NMAX; j++) {
      if (j == i || !drop[j].alive || drop[j].fresh) continue;
      if (!touching(drop[i], drop[j], 32)) continue;
      if (drop[j].run && drop[j].vol > drop[i].vol) { absorb(j, i); return true; }
      bool wasRun = drop[i].run;
      absorb(i, j);
      drop[i].run = wasRun;
    }
    return false;
  }
  // the drop to feed: a fair-sized one with a long way to run
  int pickFeed() {
    int best = -1; float bs = -1e9f;
    for (int i = 0; i < NMAX; i++) {
      const Drop& d = drop[i];
      if (!d.alive || d.run || d.r8 < 400) continue;
      float px = d.x / 256.0f - 80.0f, py = d.y / 256.0f - 80.0f;
      float up = -(px * gdx + py * gdy), side = fabsf(px * gdy - py * gdx);
      float s = d.r8 / 256.0f * 6.0f + up * 0.5f - side * 0.25f + 10.0f * rnd();
      if (s > bs) { bs = s; best = i; }
    }
    return best;
  }

  void seedDrops() {
    for (int i = 0; i < NMAX; i++) { drop[i].alive = 0; feed[i] = 0; }
    for (int n = 0; n < 110; n++) {
      float a = rnd() * 6.2832f, rr = 76.0f * sqrtf(rnd()), u = rnd();
      float r = n < 6 ? 3.0f + 1.5f * rnd() : 0.8f + 2.2f * u * u;
      int i = add(80.0f + rr * cosf(a), 80.0f + rr * sinf(a), r);
      if (i < 0) break;
      for (int j = 0; j < NMAX; j++)   // keep the seeds apart
        if (j != i && drop[j].alive && touching(drop[i], drop[j], -128)) { drop[i].alive = 0; break; }
    }
  }

  void buildRamp(const gfx::Palette& p) {
    // light 0..255 -> colour: below the field, the field, deep, deep-to-bright, bright, bright toward white
    const int K = 6;
    const int at[K] = {0, 22, 70, 150, 210, 255};
    float c[K][3];
    for (int ch = 0; ch < 3; ch++) {
      float f = p.field[ch], dp = p.deep[ch], b = p.bright[ch];
      c[0][ch] = f * 0.55f; c[1][ch] = f; c[2][ch] = dp; c[3][ch] = dp + (b - dp) * 0.72f; c[4][ch] = b;
      c[5][ch] = b + (255.0f - b) * 0.55f;
    }
    for (int i = 0; i < 256; i++) {
      int k = 0;
      while (k < K - 2 && i > at[k + 1]) k++;
      float t = (i - at[k]) / (float)(at[k + 1] - at[k]);
      rampR[i] = (uint8_t)(c[k][0] + (c[k + 1][0] - c[k][0]) * t + 0.5f);
      rampG[i] = (uint8_t)(c[k][1] + (c[k + 1][1] - c[k][1]) * t + 0.5f);
      rampB[i] = (uint8_t)(c[k][2] + (c[k + 1][2] - c[k][2]) * t + 0.5f);
    }
  }

  // the out-of-focus city (world px, y down; the screen's centre at (100, 100)): a glow low in the sky over a darker
  // street, discs of light (bigger ones fainter), and small sharp lights along the street
  void buildCity() {
    uint32_t s = 0x9E3779B9u;
    auto r01 = [&s]() { s ^= s << 13; s ^= s >> 17; s ^= s << 5; return (s >> 8) * (1.0f / 16777216.0f); };
    for (int y = 0; y < MW; y++) {
      float v = (y - 100) / 80.0f;
      float g = 9.0f + 22.0f * expf(-((v - 0.18f) / 0.42f) * ((v - 0.18f) / 0.42f));
      if (v > 0.55f) g -= 9.0f * fminf((v - 0.55f) / 0.3f, 1.0f);
      memset(city + y * MW, (int)g, MW);
    }
    const int ND = 20, NP = 44;
    for (int n = 0; n < ND + NP; n++) {
      bool pt = n >= ND;
      float cx = -98.0f + 196.0f * ((n % ND) + r01()) / ND;   // spread along the street
      if (pt) cx = -98.0f + 196.0f * r01();
      float cy = pt ? (r01() < 0.7f ? 0.0f + 50.0f * r01() : -60.0f + 55.0f * r01()) : -18.0f + 66.0f * r01();
      float R = pt ? 0.9f + 0.7f * r01() : 6.5f + 9.5f * r01();
      float pk = pt ? 25.0f + 45.0f * r01() : (30.0f + 55.0f * (1.0f - (R - 6.5f) / 9.5f)) * (0.6f + 0.4f * r01());
      if (!pt && (n == 6 || n == 13)) pk = 78.0f;
      int x0 = (int)(cx + 100 - R - 2), x1 = (int)(cx + 100 + R + 2), y0 = (int)(cy + 100 - R - 2), y1 = (int)(cy + 100 + R + 2);
      for (int y = y0; y <= y1; y++) {
        if (y < 0 || y >= MW) continue;
        for (int x = x0; x <= x1; x++) {
          if (x < 0 || x >= MW) continue;
          float dx = x - 100 - cx, dy = y - 100 - cy, d = sqrtf(dx * dx + dy * dy);
          float cov = (R - d) / (pt ? 1.0f : 3.2f) + 0.5f;
          if (cov <= 0) continue;
          if (cov > 1) cov = 1;
          float q = d / R, prof = pt ? 1.0f : 0.75f + 0.25f * q * q * q * q;
          int v = city[y * MW + x] + (int)(pk * prof * cov);
          city[y * MW + x] = (uint8_t)(v > 255 ? 255 : v);
        }
      }
    }
  }

  // the city through the eased rotation into the light buffer
  MODE_HOT void renderCity() {
    const gfx::RoundMask& m = gfx::mask();
    const int c = cQ, s = sQ;
    for (int y = 0; y < gfx::W; y++) {
      int L = m.L[y], R = m.R[y];
      if (L > R) continue;
      int32_t px = (2 * L + 1 - 160) * 128, py = (2 * y + 1 - 160) * 128;   // Q8 px from the centre
      int32_t wx = ((px * c - py * s) >> 14) + 100 * 256 + 128, wy = ((px * s + py * c) >> 14) + 100 * 256 + 128;
      int32_t ddx = c >> 6, ddy = s >> 6;
      uint8_t* o = light + y * gfx::W;
      for (int x = L; x <= R; x++, wx += ddx, wy += ddy) o[x] = city[(wy >> 8) * MW + (wx >> 8)];
    }
  }

  // one drop as a lens into the light buffer
  MODE_HOT void renderDrop(const Drop& d) {
    int r8 = d.r8 < 100 ? 100 : d.r8;
    int ro = r8 + 150, box = d.run ? ro + (ro >> 2) + 64 : ro;   // a runner is drawn 1.28x long, its head forward
    int x0 = (d.x - box) >> 8, x1 = (d.x + box) >> 8, y0 = (d.y - box) >> 8, y1 = (d.y + box) >> 8;
    const int ux = d.ux, uy = d.uy, run = d.run;
    if (y0 < 0) y0 = 0; if (y1 > 159) y1 = 159; if (x0 < 0) x0 = 0; if (x1 > 159) x1 = 159;
    int32_t rr = r8 * r8, ro2 = ro * ro;
    int32_t invR = 65536 / r8, inv2r = (1 << 24) / (2 * r8);
    int32_t pcx = d.x - 80 * 256, pcy = d.y - 80 * 256;
    int32_t cwx = ((pcx * cQ - pcy * sQ) >> 14) + 100 * 256 + 128, cwy = ((pcx * sQ + pcy * cQ) >> 14) + 100 * 256 + 128;
    int hx = (lightX * 108) >> 8, hy = (lightY * 108) >> 8;   // the glint sits 0.42 of the way toward the light
    for (int y = y0; y <= y1; y++) {
      int32_t dy = (y << 8) + 128 - d.y, dy2;
      uint8_t* row = light + y * gfx::W;
      for (int x = x0; x <= x1; x++) {
        int32_t dx = (x << 8) + 128 - d.x;
        if (run) {   // squeeze along the heading (a 1.28x longer drop), shifted back so the head leads
          int32_t a = (dx * ux + dy * uy) >> 14, q = (dy * ux - dx * uy) >> 14;
          a = ((a + (r8 >> 3)) * 200) >> 8;
          if (a < 0) a = (a * 220) >> 8;   // the tail tapers a little more
          dx = (a * ux - q * uy) >> 14; dy2 = (a * uy + q * ux) >> 14;
        } else dy2 = dy;
        int32_t d2 = dx * dx + dy2 * dy2;
        if (d2 >= ro2) continue;
        int cov = 128 + (int)(((int64_t)(rr - d2) * inv2r) >> 24);
        if (cov <= 0) continue;
        if (cov > 256) cov = 256;
        int nx = (dx * invR) >> 8, ny = (dy2 * invR) >> 8;
        int rn2 = (nx * nx + ny * ny) >> 8; if (rn2 > 511) rn2 = 511;
        int M = 563 + ((410 * (rn2 > 256 ? 256 : rn2)) >> 8);                // 2.2x .. 3.8x wider view, upside down
        int32_t ox = -((dx * M) >> 8), oy = -((dy2 * M) >> 8);
        int32_t wx = cwx + ((ox * cQ - oy * sQ) >> 14), wy = cwy + ((ox * sQ + oy * cQ) >> 14);
        int mx = wx >> 8, my = wy >> 8;
        mx = mx < 0 ? 0 : (mx > MW - 1 ? MW - 1 : mx); my = my < 0 ? 0 : (my > MW - 1 ? MW - 1 : my);
        int I = ((city[my * MW + mx] * 420) >> 8) + 12;
        I = (I * edgeT[rn2]) >> 8;
        int ndl = (nx * lightX + ny * lightY) >> 8;
        int sx = nx - hx, sy = ny - hy, s2 = (sx * sx + sy * sy) >> 8;
        I += specT[s2 > 255 ? 255 : s2];
        if (ndl > 0) I += (rimT[rn2] * ndl) >> 9; else I += (rimT[rn2] * -ndl) >> 8;   // caustic opposite the light
        if (I > 255) I = 255;
        int o = row[x];
        row[x] = (uint8_t)(o + (((I - o) * cov) >> 8));
      }
    }
  }
};
