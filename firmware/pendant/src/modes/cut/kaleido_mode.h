// Mode "kaleido": a rose window in oil (design notes, section 3).
// A kaleidoscope fixed on the screen (KALEIDO_SEGS segments: a wedge and its mirror images, one mirror line on the
// pendant's up-down axis) looking into a sealed cell of glass pieces lying in oil under true gravity (in.gx, in.gy:
// smoothed and tilt-boosted). The pieces glow from behind, lighter in the middle and darker at the edge, held in a
// dark matrix of lead lines (Chartres). A lean turns the pile in its cell and slides the pieces on top, so the whole
// rose re-forms over about a second; the cell's wall turns once in ~4 minutes and the pile rides with it until its
// slope passes the angle of repose and the top slips, so on a still wearer the rose keeps re-forming in rare, gentle
// steps; a shake lifts and swirls the pieces and they settle in a few seconds.
//
// The cell: a circle (radius RC) whose centre sits CV px out along the wedge's bisector, so the whole visible wedge is
// inside it. At rest gravity points from the wedge's outer end toward its apex, so the pile covers the medallion and
// its surface sits near the rim; upside down the pile still fills the wedge but for a small star at the centre.
// Physics: N discs (fixed point, Q8 px) with oil drag and a speed cap, position-based push-apart with a few passes and
// Coulomb friction (static and sliding) between pieces and at the wall, velocity from the corrected positions. On top
// of that the pile turns as one body about the cell's centre (rigidly, after the solve, so the solve never undoes it):
// with the wall, and after gravity's direction. A small backlash on gravity keeps hand tremor out.
//
// Technique: the screen's four quadrants are mirror images in any kaleidoscope with mirror lines on both axes, so
// only the top-left quadrant's 6,400 pixels are shaded, each at its own exact point folded into the wedge (a table
// built in setup()). So every copy is sampled at its own pixel centres: no resampling, no seams, no shimmer. In step()
// (which overlaps the SPI send) each sample finds the nearest two pieces through a coarse candidate grid, takes the
// glass, lead and field from analytic distances (anti-aliased over 1 px, a lead line on the bisector where two pieces
// press together), and is lit by the backlight and the dome's edge shade. draw() mirrors the quadrant to all 25,600
// pixels and adds the dome's highlight and the dither (gfx::pack as table lookups). No float per pixel or per piece.
// Memory: 67 KB while active, one block (32 KB sample table, 19 KB shaded quadrant, 5 KB light tables, the rest
// small). Host: physics ~0.03 ms, shading ~0.05 ms (in step), draw ~0.02 ms.
// Tuning: WALL_W sets the still churn's pace (the spec's once per 4 min re-forms the window every ~15-20 s), MU_S/MU_K
// how long the pile holds before it slips, FILL where its surface sits, K_ROT/ROT_MAX how fast a lean turns it.
// KALEIDO_SEGS=8 builds the 8-segment variant (tried; 12 kept: rounder rings, Chartres's twelve).
#pragma once
#include <math.h>
#include <string.h>
#include <stdlib.h>
#include "../mode.h"
#include "../gfx.h"

#ifndef KALEIDO_SEGS
#define KALEIDO_SEGS 12
#endif

#define KS_INLINE inline __attribute__((always_inline))

class KaleidoMode : public anim::Mode {
 public:
  KaleidoMode() {
    for (int i = 0; i < PK_N; i++) {   // gfx::pack's arithmetic, one channel at a time (inputs are never negative)
      int c5 = i >> 3, c6 = i >> 2;
      c5 = c5 > 31 ? 31 : c5; c6 = c6 > 63 ? 63 : c6;
      pkR[i] = swap16((uint16_t)(c5 << 11)); pkG[i] = swap16((uint16_t)(c6 << 5)); pkB[i] = swap16((uint16_t)c5);
    }
    memset(col, 0, sizeof col);
  }
  const char* name() const override { return "kaleido"; }

  void setup(const anim::Setup& s) override {
    dome.setup(s.upX, s.upY, s.rtX, s.rtY);
    restX = (float)-s.upX; restY = (float)-s.upY;
    buildSamples(s.upX, s.upY, s.rtX, s.rtY);
    buildLight(gfx::colorway(s.colorway));
    buildColours(gfx::colorway(s.colorway));
    if (!started) {
      rng = 0x6C8E9CF5u ^ (uint32_t)(s.colorway * 7919 + 29);
      float m = sqrtf(s.downX * s.downX + s.downY * s.downY);
      gHeld = m > 0.2f ? restAngle(s.downX, s.downY) : 0.0f;
      initPieces();
      started = true;
    }
    prepare();
    shade();
  }

  void step(const anim::Input& in) override {
    float dt = in.dt > 0.1f ? 0.1f : (in.dt < 0 ? 0 : in.dt);
    // gravity: its direction from rest, through a small backlash (tremor stays out); fades out lying flat
    float gm = sqrtf(in.gx * in.gx + in.gy * in.gy);
    if (gm > 0.25f) {
      float d = wrapPi(restAngle(in.gx, in.gy) - gHeld);
      if (d > BACKLASH) gHeld = wrapPi(gHeld + d - BACKLASH);
      else if (d < -BACKLASH) gHeld = wrapPi(gHeld + d + BACKLASH);
    }
    float gk = (gm - 0.2f) / 0.5f; gk = gk < 0 ? 0 : (gk > 1 ? 1 : gk);
    // a shake: a swirl about the cell's centre (one sense per shake), gravity lightens, small random kicks
    float sh = in.shake;
    if (sh > 0.3f && !shaking) { shaking = true; if (fabsf(swirl) < 0.15f) swirlDir = (rnd() & 1) ? 1.0f : -1.0f; }
    if (sh < 0.12f) shaking = false;
    float tgt = swirlDir * SWIRL * fminf(sh, 1.2f);
    if (fabsf(tgt) > fabsf(swirl)) swirl += (tgt - swirl) * (1.0f - expf(-dt / 0.25f));
    else swirl *= expf(-dt / 0.5f);
    float lift = (sh - 0.25f) * 1.6f; lift = lift < 0 ? 0 : (lift > 1 ? 1 : lift);
    float g = GRAV * gk * (1.0f - 0.85f * lift);
    Drive dv;
    float turn = (bodyTurn(dt, gk * (1.0f - lift)) + swirl) * dt;
    dv.rc = (int)lroundf(cosf(turn) * 16384.0f); dv.rs = (int)lroundf(sinf(turn) * 16384.0f);
    dv.ra = (int)lroundf(turn * 10430.38f);
    // the pieces feel gravity, but at most FLOW_LEAD ahead of the turning body: a quick tilt turns the pile rather
    // than turning it and pouring it as well
    float lead = wrapPi(gHeld + phiWall - phiBody);
    lead = lead > FLOW_LEAD ? FLOW_LEAD : (lead < -FLOW_LEAD ? -FLOW_LEAD : lead);
    float ga = phiBody - phiWall + lead;
    dv.gx = (int)(sinf(ga) * g * 256.0f);
    dv.gy = (int)(-cosf(ga) * g * 256.0f);
    dv.kick = (int)(lift * KICK * 256.0f);
    dv.cap = (int)(CAP_V * 256.0f);
    physics(dt, dv);
    follow();
    prepare();
    shade();
  }

  MODE_HOT void draw(uint16_t* fb) override {
    const gfx::RoundMask& m = gfx::mask();
    for (int y = 0; y < gfx::W; y++) {
      uint16_t* o = fb + y * gfx::W;
      int L = m.L[y], R = m.R[y];
      if (L > R) { memset(o, 0, gfx::W * 2); continue; }
      for (int x = 0; x < L; x++) o[x] = 0;
      for (int x = R + 1; x < gfx::W; x++) o[x] = 0;
      const uint8_t* crow = col + (y < 80 ? y : 159 - y) * 80 * 3;
      const int hy = dome.hly[y] * 26;
      const uint8_t* bay = gfx::BAYER[y & 3];
      int xe = R < 79 ? R : 79;
      for (int x = L; x <= xe; x++) {   // left half: the quadrant as it is
        const uint8_t* c = crow + x * 3;
        int hl = (dome.hlx[x] * hy) >> 16, d = bay[x & 3], d1 = d >> 1;
        o[x] = pkR[c[0] + hl + d1] | pkG[c[1] + hl + (d >> 2)] | pkB[c[2] + hl + d1];
      }
      for (int x = L > 80 ? L : 80; x <= R; x++) {   // right half: mirrored
        const uint8_t* c = crow + (159 - x) * 3;
        int hl = (dome.hlx[x] * hy) >> 16, d = bay[x & 3], d1 = d >> 1;
        o[x] = pkR[c[0] + hl + d1] | pkG[c[1] + hl + (d >> 2)] | pkB[c[2] + hl + d1];
      }
    }
  }

 private:
  static const int SEG = KALEIDO_SEGS;
  static const int N = 44;              // glass pieces
  static const int NIT = 8;             // push-apart passes per frame
  static const int GU = 8, GV = 10;     // candidate grid over the wedge: 8 px cells, u -32..32, v 0..80
  static const int CAP = 12;            // candidates per grid cell
  static const int NQ = 80 * 80;        // the shaded quadrant
  static const int PK_N = 320;          // pack tables: lit values + highlight + dither stay below 290
  static const int LH4 = 11;            // lead half width, Q4 px (lead lines ~1.4 px)
  static const int INFL4 = 11;          // a piece's drawn extent beyond its collision radius, Q4 px
  static const int NR = 64;             // glow ramp steps, centre to edge
  static const int NCATCH = 64;         // catchlight falloff steps
  static constexpr float RC = SEG == 8 ? 60.0f : 56.0f;   // the cell: radius, px
  static constexpr float CV = SEG == 8 ? 36.0f : 34.0f;   // its centre, px out from the apex along the bisector
  static constexpr float FILL = 0.71f;                     // pieces' disc area / cell area (the pile is ~85 %)
  static constexpr float R_BIG = 1.0f, R_SMALL = 0.42f;    // radius range, largest to smallest (scaled to FILL)
  static constexpr float GRAV = 320.0f;                    // px/s^2 at 1 g
  static constexpr float TAU = 0.40f;                      // oil drag time constant, s
  static constexpr float CAP_V = 40.0f;                    // speed cap, px/s
  static constexpr float BACKLASH = 0.045f;                // rad of play in the gravity direction
  static constexpr float K_ROT = 2.6f;                     // the pile turns after gravity at this rate, 1/s
  static constexpr float ROT_MAX = 0.85f;                  // rad/s (the visible wedge is within 46 px: <= 40 px/s)
  static constexpr float FLOW_LEAD = 0.2f;                 // rad: how far gravity may lead the turning pile
  static constexpr float SWIRL = 0.9f;                     // rad/s at shake 1
  static constexpr float KICK = 60.0f;                     // px/s per frame of random kick at shake 1
  static constexpr float WALL_W = 6.2831853f / 240.0f;     // the wall turns once in 4 minutes, rad/s
  static constexpr float SLEEP_V = 0.5f;                   // px/s: slower pieces stop
  static const int MU_S = 102, MU_K = 64;                  // friction, Q8 (0.40 static, 0.25 sliding)
  static constexpr float FOLLOW = 0.10f;                   // px of play between a piece and where it is drawn

  enum { T_DEEP, T_MID, T_BRIGHT, T_CRYSTAL, T_ACCENT, NT };
  struct Drive { int gx, gy, rc, rs, ra, kick, cap; };   // rc, rs: the body's turn this frame (Q14), ra: as an angle

  // the sample table: the top-left quadrant's pixels folded into the wedge (Q4 px; u across, v out from the apex)
  int16_t su[NQ], sv[NQ];
  uint8_t cellOf[NQ];                 // candidate grid cell, 255 outside the circle
  uint8_t col[NQ * 3];                // the shaded quadrant, lit (RGB 0-255)
  uint8_t light[3][1601];             // backlight x the dome's edge shade per channel (tinted), by r^2 / 4
  uint8_t ramp[NT][NR][3];            // glass colour by depth inside a piece, centre to edge
  uint8_t catchA[NCATCH];             // catchlight strength by distance^2 from its centre
  uint8_t hair[3], spec[3], fieldC[3], leadC[3];
  uint16_t pkR[PK_N], pkG[PK_N], pkB[PK_N];
  uint8_t cand[GU * GV][CAP], candN[GU * GV];
  // pieces: physics (Q8 px in the cell's frame, Q8 px/s), drawn position, shading constants
  int32_t x[N], y[N], vx[N], vy[N], px[N], py[N], r8[N];
  int32_t dx8[N], dy8[N];             // drawn position, Q8
  uint8_t share[N][N];                // how much of an overlap i takes from j, Q8 (by area)
  uint8_t tone[N], shard[N];
  uint16_t ang[N];                    // shards: orientation
  int32_t pr2[N], pinv[N], psm[N];    // extent^2 (Q8), 65536 / (32 extent), glow index scale
  int32_t pcm[N];                     // catchlight: 65536 * NCATCH / (its radius^2, Q8)
  int16_t poff[N], preach[N], pcat[N];// shard sub-disc offset, reach, catchlight offset (Q4)
  int16_t pu4[N], pv4[N], pox[N], poy[N];
  gfx::Dome dome;

  float restX = 0, restY = 1, gHeld = 0, swirl = 0, swirlDir = 1, phiBody = 0, phiWall = 0;
  bool shaking = false, started = false, grip = true;
  uint32_t rng = 1;

  // ---- physics ------------------------------------------------------------------------------------------------
  // how fast the whole pile turns as one body about the cell's centre: with the wall's slow turn (friction carries
  // it; what rises past the top rolls back down its surface), plus after gravity's direction (a lean turns the pile
  // in its cell, like turning a kaleidoscope's cell by hand). k: 0..1, how much gravity holds the pile (0 lying flat
  // or lifted by a shake: then it only rides with the wall)
  float bodyTurn(float dt, float k) {
    phiWall = wrapPi(phiWall + WALL_W * dt);
    float w = WALL_W + K_ROT * wrapPi(gHeld + phiWall - phiBody) * k;
    w = w > ROT_MAX ? ROT_MAX : (w < -ROT_MAX ? -ROT_MAX : w);
    phiBody = wrapPi(phiBody + w * dt);
    return w;
  }

  void physics(float dt, const Drive& dv) {
    const int dtQ = (int)(dt * 65536.0f);
    const int drag = (int)(expf(-dt / TAU) * 65536.0f);
    const int invDt = dt > 0 ? (int)(256.0f / dt) : 0;
    const int32_t CY = (int32_t)(CV * 256.0f);
    const int sleep = (int)(SLEEP_V * 256.0f);
    for (int i = 0; i < N; i++) {
      int ux = vx[i] + ((dv.gx * dtQ) >> 16), uy = vy[i] + ((dv.gy * dtQ) >> 16);
      if (dv.kick) { ux += rndS(dv.kick); uy += rndS(dv.kick); }
      ux = (int)(((int64_t)ux * drag) >> 16); uy = (int)(((int64_t)uy * drag) >> 16);
      int64_t s2 = (int64_t)ux * ux + (int64_t)uy * uy, c2 = (int64_t)dv.cap * dv.cap;
      if (s2 > c2) {   // the speed cap (s2 >> 4 keeps it in 32 bits; speeds stay far below 4000 px/s)
        int s = ((int)gfx::isqrt((uint32_t)(s2 >> 4)) << 2) | 1;
        ux = ux * dv.cap / s; uy = uy * dv.cap / s;   // < 2^29: 32-bit
      }
      px[i] = x[i]; py[i] = y[i];
      x[i] += (ux * dtQ) >> 16; y[i] += (uy * dtQ) >> 16;
    }
    solve();
    for (int i = 0; i < N; i++) {
      int mx = x[i] - px[i], my = y[i] - py[i];
      int ux = (int)(((int64_t)mx * invDt) >> 8), uy = (int)(((int64_t)my * invDt) >> 8);
      if (ux < sleep && ux > -sleep && uy < sleep && uy > -sleep) { ux = 0; uy = 0; }
      // the body's turn, applied rigidly after the solve: it keeps every constraint, so nothing undoes it
      int32_t rx = x[i], ry = y[i] - CY;
      x[i] = (int32_t)(((int64_t)rx * dv.rc - (int64_t)ry * dv.rs) >> 14);
      y[i] = CY + (int32_t)(((int64_t)rx * dv.rs + (int64_t)ry * dv.rc) >> 14);
      vx[i] = (ux * dv.rc - uy * dv.rs) >> 14; vy[i] = (ux * dv.rs + uy * dv.rc) >> 14;
      if (shard[i]) {   // a shard turns with the body, and rolls a little as it slides around the cell's centre
        int32_t qx = rx >> 4, qy = ry >> 4, mx4 = mx >> 4, my4 = my >> 4;   // Q4
        int32_t cr = qx * my4 - qy * mx4, r2 = qx * qx + qy * qy;
        if (r2 < 400 * 256) r2 = 400 * 256;
        ang[i] = (uint16_t)(ang[i] + dv.ra + cr * 10430 / r2);   // radians x 65536 / 2 pi
      }
    }
  }

  // Push overlapping pieces apart and keep them in the cell, a few Gauss-Seidel passes, with Coulomb friction
  // (position-based: a contact cancels the sliding it saw this frame up to MU_S times its overlap, else slides on
  // with MU_K). The pile holds its shape until a slope passes its angle of repose, then slips: stick-slip, so the
  // slow churn arrives as rare, gentle rearrangements rather than a constant creep.
  void solve() {
    const int32_t CY = (int32_t)(CV * 256.0f), RC8 = (int32_t)(RC * 256.0f);
    for (int it = 0; it < NIT; it++) {
      for (int i = 0; i < N; i++)
        for (int j = i + 1; j < N; j++) {
          int32_t ddx = x[j] - x[i], ddy = y[j] - y[i], rs = r8[i] + r8[j];
          if (ddx >= rs || ddx <= -rs || ddy >= rs || ddy <= -rs) continue;
          int32_t d2 = ddx * ddx + ddy * ddy;
          if (d2 >= rs * rs) continue;
          int32_t d = (int32_t)gfx::isqrt((uint32_t)d2);
          if (d < 1) { ddx = 1; ddy = 0; d = 1; }
          int32_t ov = rs - d, mx = ddx * ov / d, my = ddy * ov / d, si = share[i][j], sj = 256 - si;
          x[i] -= (mx * si) >> 8; y[i] -= (my * si) >> 8;
          x[j] += (mx * sj) >> 8; y[j] += (my * sj) >> 8;
          // friction: the pair's relative sliding this frame, across the normal
          int32_t rx = (x[j] - px[j]) - (x[i] - px[i]), ry = (y[j] - py[j]) - (y[i] - py[i]);
          int32_t rn = (rx * ddx + ry * ddy) / d, tx = rx - rn * ddx / d, ty = ry - rn * ddy / d;
          int32_t fx, fy;
          if (!grip || !friction(tx, ty, ov, fx, fy)) continue;
          x[i] += (fx * si) >> 8; y[i] += (fy * si) >> 8;
          x[j] -= (fx * sj) >> 8; y[j] -= (fy * sj) >> 8;
        }
      for (int i = 0; i < N; i++) {
        int32_t ddx = x[i], ddy = y[i] - CY, lim = RC8 - r8[i];
        int32_t d2 = ddx * ddx + ddy * ddy;
        if (d2 > lim * lim) {
          int32_t d = (int32_t)gfx::isqrt((uint32_t)d2);
          x[i] = ddx * lim / d; y[i] = CY + ddy * lim / d;   // both < 2^28: 32-bit maths
          // the wall's friction: its sliding along the wall this frame
          int32_t rx = x[i] - px[i], ry = y[i] - py[i], rn = (rx * ddx + ry * ddy) / d;
          int32_t tx = rx - rn * ddx / d, ty = ry - rn * ddy / d, fx, fy;
          if (grip && friction(tx, ty, d - lim, fx, fy)) { x[i] -= fx; y[i] -= fy; }
        }
      }
    }
  }

  // how much of a sliding (tx, ty) a contact pressed by ov cancels (all of it while it sticks); false if none
  static KS_INLINE bool friction(int32_t tx, int32_t ty, int32_t ov, int32_t& fx, int32_t& fy) {
    if (!tx && !ty) return false;
    int32_t t2 = tx * tx + ty * ty, hold = (ov * MU_S) >> 8;
    if (t2 <= hold * hold) { fx = tx; fy = ty; return true; }
    int32_t t = (int32_t)gfx::isqrt((uint32_t)t2), k = (ov * MU_K) >> 8;
    if (t < 1) return false;
    fx = tx * k / t; fy = ty * k / t;
    return true;
  }

  // drawn positions follow the physics with a little play, so sub-pixel settling never reaches the screen
  void follow() {
    const int E = (int)(FOLLOW * 256.0f);
    for (int i = 0; i < N; i++) {
      int d = x[i] - dx8[i];
      if (d > E) dx8[i] = x[i] - E; else if (d < -E) dx8[i] = x[i] + E;
      d = y[i] - dy8[i];
      if (d > E) dy8[i] = y[i] - E; else if (d < -E) dy8[i] = y[i] + E;
    }
  }

  // ---- shading --------------------------------------------------------------------------------------------------
  // per frame: pieces into Q4, shard sub-discs, the candidate grid
  void prepare() {
    memset(candN, 0, sizeof candN);
    for (int j = 0; j < N; j++) {
      int pu = dx8[j] >> 4, pv = dy8[j] >> 4;
      pu4[j] = (int16_t)pu; pv4[j] = (int16_t)pv;
      if (shard[j]) {   // the two discs whose overlap is the shard sit across its long axis
        uint16_t a = (uint16_t)(ang[j] + 16384);
        pox[j] = (int16_t)((poff[j] * gfx::icos(a)) >> 14); poy[j] = (int16_t)((poff[j] * gfx::isin(a)) >> 14);
      }
      int rc = preach[j];
      int c0 = (pu - rc + 512) >> 7, c1 = (pu + rc + 512) >> 7, r0 = (pv - rc) >> 7, r1 = (pv + rc) >> 7;
      if (c1 < 0 || c0 >= GU || r1 < 0 || r0 >= GV) continue;
      c0 = c0 < 0 ? 0 : c0; c1 = c1 >= GU ? GU - 1 : c1; r0 = r0 < 0 ? 0 : r0; r1 = r1 >= GV ? GV - 1 : r1;
      for (int rr = r0; rr <= r1; rr++)
        for (int cc = c0; cc <= c1; cc++) {
          int k = rr * GU + cc;
          if (candN[k] < CAP) cand[k][candN[k]++] = (uint8_t)j;
        }
    }
  }

  // distance inside a piece's extent (Q4 px, negative outside): (R^2 - d^2) / 2R, exact near the edge
  KS_INLINE int depth(int j, int du, int dv) const {
    if (!shard[j]) return ((pr2[j] - du * du - dv * dv) * pinv[j]) >> 16;
    int ax = du - pox[j], ay = dv - poy[j], bx = du + pox[j], by = dv + poy[j];
    int ea = ((pr2[j] - ax * ax - ay * ay) * pinv[j]) >> 16, eb = ((pr2[j] - bx * bx - by * by) * pinv[j]) >> 16;
    return ea < eb ? ea : eb;
  }

  MODE_HOT void shade() {
    const int fr = fieldC[0], fg = fieldC[1], fb = fieldC[2];
    const int lr = leadC[0] - fr, lg = leadC[1] - fg, lb = leadC[2] - fb;
    for (int k = 0; k < NQ; k++) {
      int cell = cellOf[k];
      if (cell == 255) continue;
      int u = su[k], v = sv[k];
      const uint8_t* lst = cand[cell];
      int n = candN[cell], e1 = -4096, e2 = -4096, id = 0;
      for (int c = 0; c < n; c++) {
        int j = lst[c], e = depth(j, u - pu4[j], v - pv4[j]);
        if (e > e1) { e2 = e1; e1 = e; id = j; } else if (e > e2) e2 = e;
      }
      int r = fr, g = fg, b = fb;
      if (e1 > -LH4 - 8) {
        int a = e1 + LH4 + 8; a = a > 16 ? 16 : a;                 // the lead ring over the field
        r += (lr * a) >> 4; g += (lg * a) >> 4; b += (lb * a) >> 4;
        int bb = (e1 - e2) >> 1; if (bb > e1) bb = e1;           // inside the glass: from its edge or the shared line
        int c = bb - LH4 + 8;
        if (c > 0) {
          c = c > 16 ? 16 : c;
          int si = NR - 1 - (((e1 - LH4) * psm[id]) >> 16);
          si = si < 0 ? 0 : (si > NR - 1 ? NR - 1 : si);
          const int t = tone[id];
          const uint8_t* gc = ramp[t][si];
          int gr = gc[0], gg = gc[1], gb = gc[2];
          if (t >= T_BRIGHT && !shard[id]) {                      // a jewel catches the light up and to one side
            int cu = u - pu4[id] + pcat[id], cv = v - pv4[id] - pcat[id];
            int ci = ((cu * cu + cv * cv) * pcm[id]) >> 16;
            if (ci < NCATCH) {
              int w = catchA[ci];
              gr += ((spec[0] - gr) * w) >> 8; gg += ((spec[1] - gg) * w) >> 8; gb += ((spec[2] - gb) * w) >> 8;
            }
          }
          if (t == T_CRYSTAL) {                                   // a hairline of pale light just inside its edge
            int h = bb - LH4 - 8; h = h < 0 ? -h : h;
            int w = 16 - h * 2;
            if (w > 0) { gr += ((hair[0] - gr) * w) >> 4; gg += ((hair[1] - gg) * w) >> 4; gb += ((hair[2] - gb) * w) >> 4; }
          }
          r += ((gr - r) * c) >> 4; g += ((gg - g) * c) >> 4; b += ((gb - b) * c) >> 4;
        }
      }
      int q = (u * u + v * v) >> 10;
      q = q > 1600 ? 1600 : q;
      uint8_t* o = col + k * 3;
      o[0] = (uint8_t)((r * light[0][q]) >> 8); o[1] = (uint8_t)((g * light[1][q]) >> 8); o[2] = (uint8_t)((b * light[2][q]) >> 8);
    }
  }

  // ---- setup ----------------------------------------------------------------------------------------------------
  float restAngle(float gx, float gy) const { return atan2f(restX * gy - restY * gx, restX * gx + restY * gy); }

  static float wrapPi(float a) {
    while (a > 3.14159265f) a -= 6.2831853f;
    while (a < -3.14159265f) a += 6.2831853f;
    return a;
  }

  // each top-left-quadrant pixel, folded into the wedge in the pendant's frame (up = the cord end)
  void buildSamples(int upX, int upY, int rtX, int rtY) {
    const float w = 6.2831853f / SEG;
    for (int qy = 0; qy < 80; qy++)
      for (int qx = 0; qx < 80; qx++) {
        int k = qy * 80 + qx;
        float fx = qx + 0.5f - 80.0f, fy = qy + 0.5f - 80.0f, r = sqrtf(fx * fx + fy * fy);
        if (r > 80.0f) { cellOf[k] = 255; su[k] = sv[k] = 0; continue; }
        float pr = fx * rtX + fy * rtY, pu = fx * upX + fy * upY;
        float t = fmodf(atan2f(pu, pr) - 1.5707963f, 2.0f * w);   // from up, turning left
        if (t < 0) t += 2.0f * w;
        if (t > w) t = 2.0f * w - t;
        float a = t - 0.5f * w, u = r * sinf(a), v = r * cosf(a);
        int u4 = (int)lroundf(u * 16.0f), v4 = (int)lroundf(v * 16.0f);
        su[k] = (int16_t)u4; sv[k] = (int16_t)v4;
        int cu = (u4 + 512) >> 7, cv = v4 >> 7;
        cu = cu < 0 ? 0 : (cu >= GU ? GU - 1 : cu); cv = cv < 0 ? 0 : (cv >= GV ? GV - 1 : cv);
        cellOf[k] = (uint8_t)(cv * GU + cu);
      }
  }

  // the backlight (1.0 at the centre, 0.7 at the rim) under the dome's edge shade, by r^2 / 4. Each channel falls by
  // its own power, so the rim darkens into the colourway's deep tone (pale ember glass dimmed evenly turns beige)
  void buildLight(const gfx::Colorway& cw) {
    float mx = fmaxf(cw.deep[0], fmaxf(cw.deep[1], cw.deep[2])), k[3];
    for (int c = 0; c < 3; c++) k[c] = 1.0f + 0.5f * (1.0f - cw.deep[c] / mx);
    for (int i = 0; i <= 1600; i++) {
      float r = sqrtf(i * 4.0f) / 80.0f;
      float L = (1.0f - 0.30f * r * r) * (dome.vig[i] / 255.0f);
      for (int c = 0; c < 3; c++) light[c][i] = (uint8_t)to8(powf(L, k[c]));
    }
  }

  // the pieces' sizes (largest first), tones (big ones deep and mid, small ones bright, crystal and accent: jewels)
  // and the few long shards; then scattered through the cell and settled under the current gravity
  void initPieces() {
    static const char TONES[N + 1] = "DMBMDMMBDMMBMDMBMABMDAMBMABMBACBACBCABCACBCA";
    static const uint8_t SHARDS[] = {3, 8, 13, 19, 26, 33};
    float base[N], s2 = 0;
    for (int i = 0; i < N; i++) { base[i] = R_BIG + (R_SMALL - R_BIG) * i / (N - 1.0f); s2 += base[i] * base[i]; }
    const float sc = sqrtf(FILL * RC * RC / s2);
    memset(shard, 0, sizeof shard);
    for (unsigned k = 0; k < sizeof SHARDS; k++) shard[SHARDS[k]] = 1;
    const float lh = LH4 / 16.0f;
    for (int i = 0; i < N; i++) {
      const char c = TONES[i];
      tone[i] = c == 'D' ? T_DEEP : c == 'M' ? T_MID : c == 'B' ? T_BRIGHT : c == 'C' ? T_CRYSTAL : T_ACCENT;
      float R = base[i] * sc;
      r8[i] = (int32_t)(R * 256.0f);
      float ext = R + INFL4 / 16.0f, emax;
      if (!shard[i]) {
        pr2[i] = (int32_t)(ext * 16.0f * ext * 16.0f);
        pinv[i] = (int32_t)(65536.0f / (32.0f * ext));
        poff[i] = 0;
        preach[i] = (int16_t)((ext + lh + 1.5f) * 16.0f);
        emax = ext * 0.5f;
      } else {   // a lens: long and pointed, its tips a little past the disc (neighbours cut them with lead)
        float L = 1.25f * R + lh, Wd = 0.56f * R + lh;
        float Rv = (L * L + Wd * Wd) / (2.0f * Wd), off = Rv - Wd;
        pr2[i] = (int32_t)(Rv * 16.0f * Rv * 16.0f);
        pinv[i] = (int32_t)(65536.0f / (32.0f * Rv));
        poff[i] = (int16_t)(off * 16.0f);
        preach[i] = (int16_t)((L + lh + 1.5f) * 16.0f);
        emax = (Rv * Rv - off * off) / (2.0f * Rv);
      }
      psm[i] = (int32_t)((NR - 1) * 65536.0f / ((emax - lh) * 16.0f));
      float cr = fmaxf(0.30f * R, 2.0f);                        // the catchlight: radius, offset
      pcm[i] = (int32_t)(NCATCH * 65536.0f / (cr * 16.0f * cr * 16.0f));
      pcat[i] = (int16_t)(0.30f * R * 16.0f);
      ang[i] = (uint16_t)(rnd() & 0xFFFF);
    }
    for (int i = 0; i < N; i++)
      for (int j = 0; j < N; j++) {
        float a = base[i] * base[i], b = base[j] * base[j];
        share[i][j] = (uint8_t)fminf(255.0f, 256.0f * b / (a + b));
      }
    for (int i = 0; i < N; i++) {
      float lim = RC - base[i] * sc, a = (rnd() & 0xFFFF) * (6.2831853f / 65536.0f), d = lim * sqrtf((rnd() & 0xFFFF) / 65536.0f);
      x[i] = (int32_t)(d * cosf(a) * 256.0f); y[i] = (int32_t)((CV + d * sinf(a)) * 256.0f);
      vx[i] = vy[i] = 0;
    }
    Drive dv;
    dv.gx = (int)(sinf(gHeld) * GRAV * 256.0f); dv.gy = (int)(-cosf(gHeld) * GRAV * 256.0f);
    dv.rc = 16384; dv.rs = 0; dv.ra = 0; dv.kick = 0; dv.cap = (int)(CAP_V * 256.0f);
    grip = false;   // settle frictionless (dense), then the pieces hold
    for (int s = 0; s < 240; s++) physics(1.0f / 24.0f, dv);
    grip = true;
    phiBody = gHeld; phiWall = 0;
    for (int i = 0; i < N; i++) { dx8[i] = x[i]; dy8[i] = y[i]; vx[i] = vy[i] = 0; }
  }

  struct C3 { float r, g, b; };
  static C3 mixc(C3 a, C3 b, float t) { return {a.r + (b.r - a.r) * t, a.g + (b.g - a.g) * t, a.b + (b.b - a.b) * t}; }
  static C3 scl(C3 a, float k) { return {a.r * k, a.g * k, a.b * k}; }
  static int to8(float v) { int i = (int)(v * 255.0f + 0.5f); return i < 0 ? 0 : (i > 255 ? 255 : i); }
  static void put(uint8_t* o, C3 c) { o[0] = (uint8_t)to8(c.r); o[1] = (uint8_t)to8(c.g); o[2] = (uint8_t)to8(c.b); }
  static float clamp01(float v) { return v < 0 ? 0 : (v > 1 ? 1 : v); }
  static float smooth(float e0, float e1, float x) { float t = clamp01((x - e0) / (e1 - e0)); return t * t * (3 - 2 * t); }

  // One hue family: deep, mid, bright, crystal (bright half way to white) and one analogous accent. Each piece glows
  // from a light core through its body to a darker, deeper edge. Ember keeps its dark tones crimson (dark orange
  // reads as brown), so its edges lean to crimson rather than darkening the orange.
  void buildColours(const gfx::Colorway& cw) {
    const C3 F = {cw.field[0], cw.field[1], cw.field[2]}, D = {cw.deep[0], cw.deep[1], cw.deep[2]};
    const C3 B = {cw.bright[0], cw.bright[1], cw.bright[2]}, Wt = {1, 1, 1};
    const bool ember = strcmp(cw.name, "ember") == 0, lagoon = strcmp(cw.name, "lagoon") == 0;
    const C3 E = scl(D, ember ? 1.7f : 1.4f);   // the deep, saturated tone edges lean toward
    const C3 Hc = mixc(B, Wt, 0.35f);
    C3 body[NT], core[NT], edge[NT];
    body[T_DEEP] = scl(D, 1.75f);
    core[T_DEEP] = mixc(body[T_DEEP], B, 0.50f);
    edge[T_DEEP] = scl(D, 0.75f);
    body[T_MID] = ember ? C3{0.84f, 0.17f, 0.15f} : mixc(D, B, 0.50f);
    core[T_MID] = mixc(body[T_MID], Hc, 0.50f);
    edge[T_MID] = mixc(body[T_MID], E, 0.62f);
    body[T_BRIGHT] = B;
    core[T_BRIGHT] = mixc(B, Wt, 0.32f);
    edge[T_BRIGHT] = mixc(B, E, 0.62f);
    body[T_CRYSTAL] = mixc(B, Wt, 0.50f);
    core[T_CRYSTAL] = mixc(B, Wt, 0.66f);
    edge[T_CRYSTAL] = mixc(B, E, 0.20f);
    body[T_ACCENT] = ember ? C3{1.0f, 0.78f, 0.30f} : (lagoon ? C3{0.30f, 0.90f, 0.52f} : C3{1.0f, 0.56f, 0.80f});
    core[T_ACCENT] = mixc(body[T_ACCENT], Wt, 0.32f);
    edge[T_ACCENT] = mixc(body[T_ACCENT], E, 0.60f);
    for (int t = 0; t < NT; t++)
      for (int i = 0; i < NR; i++) {
        float s = (i + 0.5f) / NR;   // 0 at the centre, 1 at the glass edge (about r^2)
        // flat glass: a soft glowing core, an even body, the darkening only in the outer band (not a lit sphere)
        C3 c = mixc(core[t], body[t], smooth(0.0f, 0.32f, s));
        c = mixc(c, edge[t], smooth(0.50f, 1.0f, s));
        put(ramp[t][i], c);
      }
    for (int i = 0; i < NCATCH; i++) catchA[i] = (uint8_t)to8(0.62f * expf(-3.0f * i / (float)NCATCH));
    put(spec, mixc(B, Wt, 0.88f));
    put(hair, mixc(B, Wt, 0.85f));
    put(fieldC, F);
    put(leadC, scl(F, 0.5f));
  }

  static uint16_t swap16(uint16_t c) { return (uint16_t)((c >> 8) | (c << 8)); }
  uint32_t rnd() { rng ^= rng << 13; rng ^= rng >> 17; rng ^= rng << 5; return rng; }
  int rndS(int a) { return (int)(((int64_t)(int32_t)(rnd() & 0xFFFF) - 32768) * a >> 15); }   // -a..a
};

#undef KS_INLINE
