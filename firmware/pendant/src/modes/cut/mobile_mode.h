// Mode "mobile": a tiny Calder mobile hangs in the stone; a sway sets it swinging and turning (design notes,
// batch 2, section 17). Three wire beams and a last drop carry five pieces: the big disc (the star), a petal, two
// small discs and a dark drop, in the colourway's bright, near-black and warm white (Calder's red, black and white).
// Each level hangs from the one above and swings toward down as a damped pendulum (lower levels kicked by the
// upper's motion), and each beam turns on its wire against a weak torsion spring with light damping. Swinging pumps
// the turn (air drag on the swing winds it one way), so a +-8 degree sway starts a slow turn that unwinds back and
// forth for 10-20 s; turning foreshortens discs to ellipses and to a sliver edge-on. Light from the upper left
// throws a soft shadow on the wall behind, offset by each piece's depth, so the shadow turns differently (the twist).
//
// Technique: a few hundred floats per frame for the pendulums, springs and projection; the shadow is rasterised into
// an 8-bit darkness buffer (soft ellipses and lines, max-merged) that draw()'s single pass applies to the lit wall;
// then the wires (antialiased lines) and the discs (antialiased ellipses, back to front) go on top in fixed point.
// Memory: ~33 KB (the 25.6 KB shadow buffer, tables).
#pragma once
#include <math.h>
#include <string.h>
#include <stdio.h>
#include "../mode.h"
#include "../gfx.h"

class MobileMode : public anim::Mode {
 public:
  MobileMode() {
    memset(shadow, 0, sizeof shadow);
    for (int i = 0; i < PK_N; i++) {
      int c5 = i >> 3, c6 = i >> 2;
      if (c5 > 31) c5 = 31;
      if (c6 > 63) c6 = 63;
      pkR[i] = swap16((uint16_t)(c5 << 11)); pkG[i] = swap16((uint16_t)(c6 << 5)); pkB[i] = swap16((uint16_t)c5);
    }
    for (int i = 0; i < 257; i++) sqT[i] = (uint8_t)lroundf(255.0f * sqrtf(fmaxf(0.0f, 1.0f - i / 256.0f)));
    for (int i = 0; i < 256; i++) dT[i] = (uint8_t)lroundf(255.0f * clamp01(WIRE_W + 0.5f - sqrtf(i / 64.0f)));
    for (int i = 0; i < 256; i++) dS[i] = (uint8_t)lroundf(255.0f * clamp01((1.9f - sqrtf(i / 64.0f)) / 1.6f));
  }
  const char* name() const override { return "mobile"; }

  void setup(const anim::Setup& s) override {
    dome.setup(s.upX, s.upY, s.rtX, s.rtY);
    d0x = -s.upX; d0y = -s.upY; r0x = s.rtX; r0y = s.rtY;
    restX = (float)-s.upX; restY = (float)-s.upY;
    buildColours(gfx::colorway(s.colorway));
    if (!started) {
      float t = target(s.downX, s.downY);
      for (int j = 0; j < NL; j++) { lv[j].a = t; lv[j].av = 0; lv[j].p = 0; lv[j].pv = 0; }
      float acc = 0;
      for (int j = 0; j < NL; j++) { acc = (j == 3 ? lv[2].p : acc) + def(j).p0; lv[j].p = acc; }
      started = true;
    }
  }

  void step(const anim::Input& in) override {
    float dt = in.dt > 0.1f ? 0.1f : (in.dt < 0.005f ? 0.005f : in.dt);
    tsec += dt;
    float at = target(in.gx, in.gy);
    // a shake: push the swings and the turns (once per jolt)
    kickCool -= dt;
    bool kick = in.shake > 0.30f && kickCool <= 0;
    if (kick) kickCool = 0.5f;
    float shk = in.shake > 1.2f ? 1.2f : in.shake;
    const int NSUB = 3;
    float h = dt / NSUB;
    for (int sub = 0; sub < NSUB; sub++) {
      float accPrev = 0;
      for (int j = 0; j < NL; j++) {
        const Def& d = def(j);
        Level& L = lv[j];
        // swing: a damped pendulum toward down, kicked by its parent's swing acceleration
        float w2 = d.w * d.w;
        float acc = -w2 * sinf(L.a - at) - (SWING_DAMP + 0.6f * fabsf(L.av)) * L.av - 0.35f * accPrev;
        L.av += acc * h; L.a += L.av * h;
        accPrev = acc;
        // turn: torsion spring to the parent's turn (plus this level's rest offset), light damping, and the
        // swing's wind-up (always the same way for a level), plus a faint slow drift of air
        float parent = j == 0 ? 0.0f : (j == 3 ? lv[2].p : lv[j - 1].p);
        float k = 6.2831853f / d.tp; k *= k;
        float s2 = lv[0].av * lv[0].av;   // the whole mobile's swing winds every level (each its own way)
        float wind = d.wind * (s2 > 0.8f ? 0.8f : s2);
        float drift = 0.010f * sinf(tsec * 0.21f + j * 1.7f);
        float pa = -k * (L.p - parent - d.p0) - TURN_DAMP * (1.0f + 0.6f * j) * L.pv + wind + drift;
        L.pv += pa * h; L.p += L.pv * h;
      }
    }
    if (kick)
      for (int j = 0; j < NL; j++) {
        lv[j].av += (rnd() - 0.5f) * 0.9f * shk;
        lv[j].pv += (rnd() - 0.5f) * 0.4f * shk;
      }
    layout();
    rasterShadow();
  }

  MODE_HOT void draw(uint16_t* fb) override {
    const gfx::RoundMask& msk = gfx::mask();
    for (int y = 0; y < gfx::W; y++) {
      uint16_t* o = fb + y * gfx::W;
      int L = msk.L[y], R = msk.R[y];
      if (L > R) { memset(o, 0, gfx::W * 2); continue; }
      for (int x = 0; x < L; x++) o[x] = 0;
      for (int x = R + 1; x < gfx::W; x++) o[x] = 0;
      const uint8_t* sp = shadow + y * gfx::W;
      int rx = 2 * L - 159, ry = 2 * y - 159, q2 = rx * rx + ry * ry, hy = dome.hly[y] * 26;
      int py = poolY[y];
      const uint8_t* bay = gfx::BAYER[y & 3];
      for (int x = L; x <= R; x++, q2 += 4 * rx + 4, rx += 2) {
        int qv = q2 >> 4; if (qv > 1600) qv = 1600;
        int hl = (dome.hlx[x] * hy) >> 16;
        int pool = (poolX[x] * py) >> 8;
        int r = bgR[qv] + ((plR * pool) >> 8), g = bgG[qv] + ((plG * pool) >> 8), b = bgB[qv] + ((plB * pool) >> 8);
        int s = sp[x];
        if (s) { int k = 256 - s; r = (r * k) >> 8; g = (g * k) >> 8; b = (b * k) >> 8; }
        r += hl; g += hl; b += hl;
        int d = bay[x & 3], d1 = d >> 1;
        o[x] = pkR[r + d1] | pkG[g + (d >> 2)] | pkB[b + d1];
      }
    }
    for (int i = 0; i < nw; i++) wire(fb, wires[i]);
    for (int i = 0; i < ND; i++) disc(fb, discs[order[i]]);
  }

  int profile(char* out, int cap, uint32_t frames) override {
    (void)frames;
    return snprintf(out, cap, "mobile: swing %+.0f deg, turns %+.0f %+.0f %+.0f %+.0f deg", lv[0].a * 57.3f,
                    lv[0].p * 57.3f, lv[1].p * 57.3f, lv[2].p * 57.3f, lv[3].p * 57.3f);
  }

 private:
  static const int NL = 4, ND = 5, MAXW = 40;
  static constexpr float SWING_DAMP = 0.85f;   // 1/s: a swing's amplitude halves in ~1.6 s
  static constexpr float TURN_DAMP = 0.14f;    // 1/s: a turn's amplitude halves in ~10 s
  static constexpr float WIRE_W = 0.42f;       // wire half-width, px
  static constexpr float LX = 0.30f, LY = 0.42f, Z0 = 20.0f;   // shadow offset per px of depth; the wall's distance
  static const int PK_N = 420;

  struct Def {
    float wire, armL, armR, sag;   // px: the wire to the pivot, the beam's arms, the arc's sag per px^2
    float w, tp, p0, wind;         // swing rad/s, turn period s, rest turn (rad, relative to the parent), wind-up
  };
  static const Def& def(int j) {
    static const Def D[NL] = {
      {15.0f, 46.0f, 30.0f, 0.0035f, 6.2831853f / 1.70f, 17.0f, 0.55f, 0.32f},
      {24.0f, 36.0f, 24.0f, 0.0040f, 6.2831853f / 1.35f, 13.0f, -1.00f, -0.36f},
      {25.0f, 27.0f, 25.0f, 0.0045f, 6.2831853f / 1.15f, 11.0f, 1.25f, 0.27f},
      {27.0f, 0.0f, 0.0f, 0.0f, 6.2831853f / 0.95f, 9.0f, 0.80f, -0.24f},
    };
    return D[j];
  }
  struct Level { float a, av, p, pv; };   // swing angle and rate; turn angle and rate
  struct DiscDef { int level; int end; float rw, rh, psi; int col; };   // end: -1 left, 1 right, 0 wire end
  static const DiscDef& ddef(int i) {
    static const DiscDef D[ND] = {
      {0, -1, 17.0f, 17.0f, 0.0f, 0},    // the big disc: bright
      {1, 1, 8.0f, 12.5f, 0.35f, 1},     // a petal: near-black
      {2, -1, 11.0f, 11.0f, -0.45f, 2},  // warm white
      {2, 1, 7.0f, 7.0f, 0.9f, 0},       // small bright
      {3, 0, 6.0f, 6.0f, 0.0f, 1},       // the last drop: near-black
    };
    return D[i];
  }
  struct DiscGeo {
    int32_t cx, cy;      // Q8 screen px
    int ux, uy, vx, vy;  // Q14 screen axis vectors (u across the beam, v along the hang)
    int32_t A, B;        // Q8 semi-axes
    float z;
    int r, g, b;
  };
  struct WireGeo { int32_t ax, ay, bx, by; };

  uint8_t shadow[gfx::W * gfx::W];   // wall darkness 0..255
  uint8_t sqT[257], dT[256], dS[256];
  uint8_t bgR[1601], bgG[1601], bgB[1601];
  uint8_t poolX[gfx::W], poolY[gfx::W];
  uint16_t pkR[PK_N], pkG[PK_N], pkB[PK_N];
  int plR = 0, plG = 0, plB = 0, wcR = 0, wcG = 0, wcB = 0;
  int colR[3], colG[3], colB[3];
  gfx::Dome dome;
  Level lv[NL];
  DiscGeo discs[ND];
  int order[ND];
  WireGeo wires[MAXW];
  int nw = 0;
  int sx0 = 0, sy0 = 0, sx1 = -1, sy1 = -1;   // last shadow box
  float restX = 0, restY = 1, tsec = 0, kickCool = 0;
  int d0x = 0, d0y = 1, r0x = 1, r0y = 0;
  uint32_t rng = 0x2F6B3C1Du;
  bool started = false;

  static uint16_t swap16(uint16_t c) { return (uint16_t)((c >> 8) | (c << 8)); }
  static float clamp01(float v) { return v < 0 ? 0 : (v > 1 ? 1 : v); }
  float rnd() { rng ^= rng << 13; rng ^= rng >> 17; rng ^= rng << 5; return (rng >> 8) * (1.0f / 16777216.0f); }

  // the swing angle that hangs straight down for this gravity (pendant frame: right, down)
  float target(float gx, float gy) const {
    float pa = gx * r0x + gy * r0y, pb = gx * d0x + gy * d0y;
    float m = sqrtf(pa * pa + pb * pb);
    if (m < 0.25f) return 0.0f;
    float a = -atan2f(pa, pb);
    return a > 0.95f ? 0.95f : (a < -0.95f ? -0.95f : a);
  }

  // pendant frame (a right, b down, px from the centre) -> Q8 screen px
  void toScreen(float a, float b, int32_t& x, int32_t& y) const {
    x = (int32_t)lroundf((80.0f + a * r0x + b * d0x) * 256.0f);
    y = (int32_t)lroundf((80.0f + a * r0y + b * d0y) * 256.0f);
  }
  void addWire(float a0, float b0, float a1, float b1) {
    if (nw >= MAXW) return;
    WireGeo& w = wires[nw++];
    toScreen(a0, b0, w.ax, w.ay); toScreen(a1, b1, w.bx, w.by);
  }

  // ---- geometry: every level from the hook down ------------------------------------------------------------
  void layout() {
    nw = 0;
    float ha[NL], hb[NL], hz[NL];   // hang points
    float pa[NL], pb[NL], pz[NL];   // pivots
    float ea[NL][2], eb[NL][2], ez[NL][2];   // beam ends (left, right)
    ha[0] = 0; hb[0] = -77.0f; hz[0] = 0;
    for (int j = 0; j < NL; j++) {
      const Def& d = def(j);
      if (j == 1) { ha[1] = ea[0][1]; hb[1] = eb[0][1]; hz[1] = ez[0][1]; }
      if (j == 2) { ha[2] = ea[1][0]; hb[2] = eb[1][0]; hz[2] = ez[1][0]; }
      if (j == 3) { ha[3] = pa[2]; hb[3] = pb[2]; hz[3] = pz[2]; }
      float ca = cosf(lv[j].a), sa = sinf(lv[j].a), cp = cosf(lv[j].p), spn = sinf(lv[j].p);
      // R(a) (x, y) = (x ca - y sa, x sa + y ca)
      pa[j] = ha[j] - d.wire * sa; pb[j] = hb[j] + d.wire * ca; pz[j] = hz[j];
      addWire(ha[j], hb[j], pa[j], pb[j]);
      if (d.armL > 0) {
        // the beam: an arc in its own vertical plane, turned by p about the wire
        const int NSEG = 6;
        float prevA = 0, prevB = 0;
        for (int k = 0; k <= NSEG; k++) {
          float sArc = -d.armL + (d.armL + d.armR) * k / NSEG;
          float x = sArc * cp, yv = d.sag * sArc * sArc;
          float A = pa[j] + x * ca - yv * sa, Bq = pb[j] + x * sa + yv * ca;
          if (k > 0) addWire(prevA, prevB, A, Bq);
          prevA = A; prevB = Bq;
        }
        for (int e = 0; e < 2; e++) {
          float sArc = e == 0 ? -d.armL : d.armR;
          float x = sArc * cp, yv = d.sag * sArc * sArc;
          ea[j][e] = pa[j] + x * ca - yv * sa; eb[j][e] = pb[j] + x * sa + yv * ca; ez[j][e] = pz[j] + sArc * spn;
        }
      } else {
        ea[j][0] = ea[j][1] = pa[j]; eb[j][0] = eb[j][1] = pb[j]; ez[j][0] = ez[j][1] = pz[j];
      }
    }
    // the hanging wires to the next levels are the next levels' own wires (added above). Now the pieces.
    for (int i = 0; i < ND; i++) {
      const DiscDef& dd = ddef(i);
      int j = dd.level;
      float ax = dd.end < 0 ? ea[j][0] : (dd.end > 0 ? ea[j][1] : pa[j]);
      float bx = dd.end < 0 ? eb[j][0] : (dd.end > 0 ? eb[j][1] : pb[j]);
      float zz = dd.end < 0 ? ez[j][0] : (dd.end > 0 ? ez[j][1] : pz[j]);
      float ca = cosf(lv[j].a), sa = sinf(lv[j].a);
      float off = dd.rh + 0.5f;
      float cA = ax - off * sa, cB = bx + off * ca;
      float th = lv[j].p + dd.psi;
      float ct = cosf(th), st = sinf(th);
      DiscGeo& g = discs[i];
      toScreen(cA, cB, g.cx, g.cy);
      // the axes in the screen
      float uxa = ca, uxb = sa, vxa = -sa, vxb = ca;   // pendant frame
      g.ux = (int)lroundf((uxa * r0x + uxb * d0x) * 16384.0f); g.uy = (int)lroundf((uxa * r0y + uxb * d0y) * 16384.0f);
      g.vx = (int)lroundf((vxa * r0x + vxb * d0x) * 16384.0f); g.vy = (int)lroundf((vxa * r0y + vxb * d0y) * 16384.0f);
      float A = dd.rw * fabsf(ct);
      g.A = (int32_t)lroundf((A < 0.55f ? 0.55f : A) * 256.0f);
      g.B = (int32_t)lroundf(dd.rh * 256.0f);
      g.z = zz;
      // lit by the light at the upper left in front: two-sided, a sliver edge-on catches the light
      float lit = fabsf(0.40f * st + 0.80f * ct);
      float edge = 1.0f - smoothf(0.0f, 0.25f, fabsf(ct));
      float f = 0.62f + 0.38f * lit + 0.25f * edge;
      g.r = (int)(colR[dd.col] * f); g.g = (int)(colG[dd.col] * f); g.b = (int)(colB[dd.col] * f);
      // its shadow, for rasterShadow(): depth extent maps along the light
      shA[i] = dd.rw * sqrtf(ct * ct + 0.35f * st * st);
      shB[i] = dd.rh;
      float zo = Z0 + zz + dd.rw * st * 0.0f;
      shCA[i] = cA + LX * zo; shCB[i] = cB + LY * zo;
      shCa[i] = ca; shSa[i] = sa;
    }
    // back to front
    for (int i = 0; i < ND; i++) order[i] = i;
    for (int i = 1; i < ND; i++)
      for (int k = i; k > 0 && discs[order[k]].z < discs[order[k - 1]].z; k--) { int t = order[k]; order[k] = order[k - 1]; order[k - 1] = t; }
    // wire shadows: the same lines shifted by the wall's distance (their depth is near the pivots')
    nws = 0;
    for (int i = 0; i < nw && nws < MAXW; i++) {
      WireGeo w = wires[i];
      int32_t ox, oy; toScreen(LX * Z0, LY * Z0, ox, oy);
      ox -= 80 << 8; oy -= 80 << 8;
      w.ax += ox; w.bx += ox; w.ay += oy; w.by += oy;
      wsh[nws++] = w;
    }
  }
  float shA[ND], shB[ND], shCA[ND], shCB[ND], shCa[ND], shSa[ND];
  WireGeo wsh[MAXW];
  int nws = 0;
  static float smoothf(float e0, float e1, float x) { float t = clamp01((x - e0) / (e1 - e0)); return t * t * (3 - 2 * t); }

  // ---- shadow ---------------------------------------------------------------------------------------------
  void rasterShadow() {
    if (sx1 >= sx0)
      for (int y = sy0; y <= sy1; y++) memset(shadow + y * gfx::W + sx0, 0, sx1 - sx0 + 1);
    sx0 = 160; sy0 = 160; sx1 = -1; sy1 = -1;
    for (int i = 0; i < ND; i++) {
      DiscGeo g;
      toScreen(shCA[i], shCB[i], g.cx, g.cy);
      float ca = shCa[i], sa = shSa[i];
      g.ux = (int)lroundf((ca * r0x + sa * d0x) * 16384.0f); g.uy = (int)lroundf((ca * r0y + sa * d0y) * 16384.0f);
      g.vx = (int)lroundf((-sa * r0x + ca * d0x) * 16384.0f); g.vy = (int)lroundf((-sa * r0y + ca * d0y) * 16384.0f);
      g.A = (int32_t)lroundf((shA[i] < 0.8f ? 0.8f : shA[i]) * 256.0f);
      g.B = (int32_t)lroundf(shB[i] * 256.0f);
      softEllipse(g, SHADOW_K);
    }
    for (int i = 0; i < nws; i++) softLine(wsh[i], SHADOW_W);
  }
  static const int SHADOW_K = 95, SHADOW_W = 50;   // darkness of a disc's and a wire's shadow (of 256)

  void grow(int x0, int y0, int x1, int y1) {
    if (x0 < sx0) sx0 = x0; if (y0 < sy0) sy0 = y0; if (x1 > sx1) sx1 = x1; if (y1 > sy1) sy1 = y1;
  }

  void softEllipse(const DiscGeo& g, int dark) {
    const int S = 640;   // the soft edge: 2.5 px each way (Q8)
    int rad = ((g.A > g.B ? g.A : g.B) + S) >> 8;
    int x0 = (g.cx >> 8) - rad - 1, x1 = (g.cx >> 8) + rad + 1, y0 = (g.cy >> 8) - rad - 1, y1 = (g.cy >> 8) + rad + 1;
    if (x0 < 0) x0 = 0; if (y0 < 0) y0 = 0; if (x1 > 159) x1 = 159; if (y1 > 159) y1 = 159;
    if (x0 > x1 || y0 > y1) return;
    grow(x0, y0, x1, y1);
    uint64_t invB2 = (1ull << 40) / (uint64_t)((int64_t)g.B * g.B);
    const int k = 65536 / (2 * S);
    for (int y = y0; y <= y1; y++) {
      int dy = (y << 8) + 128 - g.cy;
      uint8_t* row = shadow + y * gfx::W;
      for (int x = x0; x <= x1; x++) {
        int dx = (x << 8) + 128 - g.cx;
        int u = (dx * g.ux + dy * g.uy) >> 14, v = (dx * g.vx + dy * g.vy) >> 14;
        int au = u < 0 ? -u : u, av = v < 0 ? -v : v;
        int cv = ((g.B + S - av) * k) >> 8;
        if (cv <= 0) continue;
        uint32_t idx = (uint32_t)(((uint64_t)((int64_t)v * v) * invB2) >> 32);
        int hw = idx >= 256 ? 0 : (g.A * sqT[idx]) >> 8;
        int cu = ((hw + S - au) * k) >> 8;
        if (cu <= 0) continue;
        int c = cu < cv ? cu : cv; if (c > 256) c = 256;
        int dk = (c * dark) >> 8;
        if (dk > row[x]) row[x] = (uint8_t)dk;
      }
    }
  }

  // distance-to-segment helpers (Q8 px), squared distance in 1/64 px^2 for the tables
  static inline int segD2(int px, int py, const WireGeo& w, int64_t len2, uint64_t inv) {
    int abx = w.bx - w.ax, aby = w.by - w.ay, apx = px - w.ax, apy = py - w.ay;
    int64_t dot = (int64_t)apx * abx + (int64_t)apy * aby;
    int t = dot <= 0 || len2 == 0 ? 0 : (int)((dot * (int64_t)inv) >> 32);
    if (t > 256) t = 256;
    int ex = apx - ((abx * t) >> 8), ey = apy - ((aby * t) >> 8);
    return (int)(((int64_t)ex * ex + (int64_t)ey * ey) >> 10);
  }

  void softLine(const WireGeo& w, int dark) {
    int x0 = ((w.ax < w.bx ? w.ax : w.bx) >> 8) - 2, x1 = ((w.ax > w.bx ? w.ax : w.bx) >> 8) + 2;
    int y0 = ((w.ay < w.by ? w.ay : w.by) >> 8) - 2, y1 = ((w.ay > w.by ? w.ay : w.by) >> 8) + 2;
    if (x0 < 0) x0 = 0; if (y0 < 0) y0 = 0; if (x1 > 159) x1 = 159; if (y1 > 159) y1 = 159;
    if (x0 > x1 || y0 > y1) return;
    grow(x0, y0, x1, y1);
    int abx = w.bx - w.ax, aby = w.by - w.ay;
    int64_t len2 = (int64_t)abx * abx + (int64_t)aby * aby;
    uint64_t inv = len2 > 0 ? (1ull << 40) / (uint64_t)len2 : 0;
    for (int y = y0; y <= y1; y++) {
      uint8_t* row = shadow + y * gfx::W;
      for (int x = x0; x <= x1; x++) {
        int d2 = segD2((x << 8) + 128, (y << 8) + 128, w, len2, inv);
        if (d2 >= 256) continue;
        int dk = (dS[d2] * dark) >> 8;
        if (dk > row[x]) row[x] = (uint8_t)dk;
      }
    }
  }

  // ---- the pieces over the finished wall --------------------------------------------------------------------
  inline void blend(uint16_t* fb, int x, int y, int r, int g, int b, int cov) {
    uint16_t& px = fb[y * gfx::W + x];
    if (!px) return;   // outside the glass
    int sh = dome.shade(x, y), hl = dome.hl(x, y);
    r = ((r * sh) >> 8) + hl; g = ((g * sh) >> 8) + hl; b = ((b * sh) >> 8) + hl;
    int pr, pg, pb; gfx::unpack(px, pr, pg, pb);
    px = gfx::pack(pr + (((r - pr) * cov) >> 8), pg + (((g - pg) * cov) >> 8), pb + (((b - pb) * cov) >> 8), x, y);
  }

  void wire(uint16_t* fb, const WireGeo& w) {
    int x0 = ((w.ax < w.bx ? w.ax : w.bx) >> 8) - 1, x1 = ((w.ax > w.bx ? w.ax : w.bx) >> 8) + 1;
    int y0 = ((w.ay < w.by ? w.ay : w.by) >> 8) - 1, y1 = ((w.ay > w.by ? w.ay : w.by) >> 8) + 1;
    if (x0 < 0) x0 = 0; if (y0 < 0) y0 = 0; if (x1 > 159) x1 = 159; if (y1 > 159) y1 = 159;
    int abx = w.bx - w.ax, aby = w.by - w.ay;
    int64_t len2 = (int64_t)abx * abx + (int64_t)aby * aby;
    uint64_t inv = len2 > 0 ? (1ull << 40) / (uint64_t)len2 : 0;
    for (int y = y0; y <= y1; y++)
      for (int x = x0; x <= x1; x++) {
        int d2 = segD2((x << 8) + 128, (y << 8) + 128, w, len2, inv);
        if (d2 >= 256) continue;
        int c = dT[d2];
        if (c) blend(fb, x, y, wcR, wcG, wcB, (c * 230) >> 8);
      }
  }

  MODE_HOT void disc(uint16_t* fb, const DiscGeo& g) {
    int rad = ((g.A > g.B ? g.A : g.B) >> 8) + 2;
    int x0 = (g.cx >> 8) - rad, x1 = (g.cx >> 8) + rad, y0 = (g.cy >> 8) - rad, y1 = (g.cy >> 8) + rad;
    if (x0 < 0) x0 = 0; if (y0 < 0) y0 = 0; if (x1 > 159) x1 = 159; if (y1 > 159) y1 = 159;
    uint64_t invB2 = (1ull << 40) / (uint64_t)((int64_t)g.B * g.B);
    for (int y = y0; y <= y1; y++) {
      int dy = (y << 8) + 128 - g.cy;
      for (int x = x0; x <= x1; x++) {
        int dx = (x << 8) + 128 - g.cx;
        int u = (dx * g.ux + dy * g.uy) >> 14, v = (dx * g.vx + dy * g.vy) >> 14;
        int au = u < 0 ? -u : u, av = v < 0 ? -v : v;
        int cv = g.B + 128 - av;
        if (cv <= 0) continue;
        uint32_t idx = (uint32_t)(((uint64_t)((int64_t)v * v) * invB2) >> 32);
        int hw = idx >= 256 ? 0 : (g.A * sqT[idx]) >> 8;
        int cu = hw + 128 - au;
        if (cu <= 0) continue;
        int c = cu < cv ? cu : cv; if (c > 256) c = 256;
        blend(fb, x, y, g.r, g.g, g.b, c);
      }
    }
  }

  // ---- colour (setup only) ----------------------------------------------------------------------------------
  struct C3 { float r, g, b; };
  static C3 mixc(C3 a, C3 b, float t) { return {a.r + (b.r - a.r) * t, a.g + (b.g - a.g) * t, a.b + (b.b - a.b) * t}; }
  static int to8(float v) { int i = (int)(v * 255.0f + 0.5f); return i < 0 ? 0 : (i > 255 ? 255 : i); }

  void buildColours(const gfx::Colorway& cw) {
    const C3 F = {cw.field[0], cw.field[1], cw.field[2]}, D = {cw.deep[0], cw.deep[1], cw.deep[2]};
    const C3 B = {cw.bright[0], cw.bright[1], cw.bright[2]}, Wt = {1, 1, 1};
    // the wall: field lifted toward deep (so a shadow reads), darker toward the rim
    C3 wall = mixc(F, D, 0.45f);
    for (int q = 0; q <= 1600; q++) {
      float r2 = q / 1600.0f, sh = 1.0f - 0.40f * r2;
      bgR[q] = (uint8_t)to8(wall.r * sh * 0.85f); bgG[q] = (uint8_t)to8(wall.g * sh * 0.85f); bgB[q] = (uint8_t)to8(wall.b * sh * 0.85f);
    }
    // a soft pool of light on the wall from the upper left (pendant frame), separable in screen x and y
    float pa = -30.0f, pb = -34.0f;
    float cx = 80.0f + pa * r0x + pb * d0x, cy = 80.0f + pa * r0y + pb * d0y;
    for (int i = 0; i < gfx::W; i++) {
      float dx = (i + 0.5f - cx) / 62.0f, dy = (i + 0.5f - cy) / 62.0f;
      poolX[i] = (uint8_t)lroundf(255.0f * expf(-dx * dx)); poolY[i] = (uint8_t)lroundf(255.0f * expf(-dy * dy));
    }
    C3 pl = mixc(D, B, 0.30f);
    plR = to8(pl.r * 0.55f); plG = to8(pl.g * 0.55f); plB = to8(pl.b * 0.55f);
    // the pieces: bright, near-black, warm white
    C3 cols[3] = {mixc(B, D, 0.15f), mixc({0.02f, 0.02f, 0.025f}, F, 0.5f), mixc(Wt, B, 0.22f)};
    for (int i = 0; i < 3; i++) { colR[i] = to8(cols[i].r); colG[i] = to8(cols[i].g); colB[i] = to8(cols[i].b); }
    C3 wc = mixc(B, Wt, 0.35f);
    wcR = to8(wc.r); wcG = to8(wc.g); wcB = to8(wc.b);
  }
};
