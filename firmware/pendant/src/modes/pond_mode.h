// Mode "pond": Pond (floating lanterns), a little pond at night with three paper lanterns; a lean makes them glide,
// and each leaves rings (design notes, batch 2, section 8; revised 2026-12-07, "Revisions: Pond": the petals
// became lanterns, after tōrō nagashi and Monet's lilies sitting on the water).
//
// Technique: a damped 2-D wave equation on 80 x 80 int16 cells (2 x 2 px; two buffers, the circle's rim held at
// rest). The lanterns are floating bodies (a few floats each) that glide with the tilt away from hanging straight,
// ride the water's slope a little, brake by friction and bounce softly off the rim; a moving lantern presses a
// dimple into the water in proportion to its speed, so it trails rings. A drip every 8-15 s rings out once. The
// water is deep and nearly black with the field's clear tint; the floor baked at setup (stones and sand) sits low
// and soft underneath, offset per pixel by the water's slope. Thin rings of light where the slope turns toward the
// dome's light keep the glass and the water one surface.
// The lanterns carry the picture: three small square paper lanterns (one the lead, larger and brighter), glowing in
// the colourway's bright with a warm white-hot core and a thin dark frame. Each lights a pool of the pond floor
// around it, lays a long reflection down the water toward the pendant's bottom (broken into bars, and bent by the
// ripples passing through it), and the rings near it catch its light on the side that faces it. The glow breathes
// slowly (3.7-4.9 s, each its own), never flickers. Per cell (in draw, two rows at a time): the floor offset, the
// rings' dome light, the lanterns' pool on the floor and their reflected light; per pixel: those blended, then the
// lanterns' bodies on top. Integer maths per pixel and per cell.
//
// Motion: a +-8 degree sway glides the lanterns to and fro, each trailing rings and its reflection; a shake chops the
// water with many rings, then it stills.
// Memory: ~76 KB, one block (the padded 29 KB floor, two 13 KB water buffers, the wet mask, tables).
#pragma once
#include <math.h>
#include <string.h>
#include "../mode.h"
#include "../gfx.h"

class PondMode : public anim::Mode {
 public:
  PondMode() {
    for (int i = 0; i < PK_N; i++) {
      int c5 = i >> 3, c6 = i >> 2;
      if (c5 > 31) c5 = 31;
      if (c6 > 63) c6 = 63;
      pkR[i] = swap16((uint16_t)(c5 << 11)); pkG[i] = swap16((uint16_t)(c6 << 5)); pkB[i] = swap16((uint16_t)c5);
    }
    memset(h0, 0, sizeof h0); memset(h1, 0, sizeof h1);
    for (int j = 0; j < G; j++)
      for (int i = 0; i < G; i++) {
        float x = i + 0.5f - G / 2, y = j + 0.5f - G / 2;
        wet[j * G + i] = (i > 0 && j > 0 && i < G - 1 && j < G - 1 && x * x + y * y < 38.5f * 38.5f) ? 1 : 0;
      }
    for (int i = 0; i < 256; i++) { float t = i / 255.0f; spec[i] = (uint8_t)(255.0f * powf(t, 1.6f) + 0.5f); }
    for (int i = 0; i < 256; i++) { float v = i * 4.0f - GT; ringC[i] = (uint8_t)(v <= 0 ? 0 : 255.0f * (1.0f - expf(-v / RS)) + 0.5f); }
    // the lanterns' light by d^2 / 4 (px), for the reference size: the pool on the floor, and how far rings catch it
    for (int i = 0; i < NPOOL; i++) {
      float d2 = i * 4.0f + 2.0f, d = sqrtf(d2);
      poolT[i] = (uint8_t)(255.0f * expf(-d2 / (2.0f * POOL_SIG * POOL_SIG)) + 0.5f);
      haloT[i] = (uint8_t)(HALO_A * expf(-d2 / (2.0f * HALO_SIG * HALO_SIG)) + 0.5f);
      catchT[i] = (uint8_t)(255.0f * fminf(1.0f, CATCH_A * expf(-d / CATCH_L)) * fminf(1.0f, fmaxf(0.0f, (REACH - 2.0f - d) / 6.0f)) + 0.5f);
      invD[i] = (uint16_t)(4096.0f / d);
    }
    // the reflection: brighter near the lantern, dying away down the water; and the bars it breaks into
    for (int i = 0; i < 257; i++) {
      float t = i / 256.0f;
      streakT[i] = (uint8_t)(255.0f * powf(1.0f - t, 1.4f) + 0.5f);
    }
    for (int i = 0; i < 256; i++) {
      float c = 0.5f + 0.5f * cosf(i * (6.2831853f / 256.0f));
      dashT[i] = (uint8_t)(255.0f * powf(c, 1.3f) + 0.5f);
    }
  }
  const char* name() const override { return "pond"; }

  void setup(const anim::Setup& s) override {
    dome.setup(s.upX, s.upY, s.rtX, s.rtY);
    float hx = -0.38f * s.rtX + 0.50f * s.upX, hy = -0.38f * s.rtY + 0.50f * s.upY, m = sqrtf(hx * hx + hy * hy);
    lx = hx / m; ly = hy / m;   // toward the dome's light, on the screen
    restX = (float)-s.upX; restY = (float)-s.upY;
    dnx = -s.upX; dny = -s.upY; rtx = s.rtX; rty = s.rtY;   // the pendant's down and right: reflections run down
    buildFloor();
    buildColours(s.colorway);
    if (!started) {
      started = true;
      // the lead a little left of centre, the two others to the right (pendant frame: right, down)
      static const float P0[NL][2] = {{-16, 2}, {24, 20}, {20, -26}};
      static const float HS[NL] = {9.0f, 6.6f, 6.0f};       // half-size, px
      static const float BP[NL] = {4.3f, 3.7f, 4.9f};       // breathing period, s
      for (int k = 0; k < NL; k++) {
        Lantern& p = lan[k];
        float rx = P0[k][0], ry = P0[k][1];
        p.x = rx * rtx + ry * dnx; p.y = rx * rty + ry * dny; p.vx = p.vy = 0;
        p.ang = (rnd() - 0.5f) * 0.6f; p.spin = (rnd() - 0.5f) * 0.06f;
        p.hs = HS[k]; p.per = BP[k]; p.ph = rnd() * 6.2831853f;
        p.lead = k == 0 ? 1.0f : 0.78f;
      }
      nextDrip = 5.0f + 4.0f * rnd();
      prepare();
    }
  }

  void step(const anim::Input& in) override {
    float dt = in.dt > 0.1f ? 0.1f : (in.dt < 0 ? 0 : in.dt);
    tsec += dt;
    if (in.shake > 0.25f) rough = 1.0f;   // the water calms faster after a shake (or a rush, in lanterns())
    else if (rough > 0) rough -= dt;
    lanterns(in.gx, in.gy, in.shake, dt);
    nextDrip -= dt;
    if (nextDrip <= 0) {
      float a = rnd() * 6.2831853f, r = 30.0f * sqrtf(rnd());
      poke(r * cosf(a), r * sinf(a), DRIP);
      nextDrip = 8.0f + 7.0f * rnd();
    }
    if (in.shake > 0.25f && rnd() < 0.4f) {   // a shake chops the water
      float a = rnd() * 6.2831853f, r = 34.0f * sqrtf(rnd());
      poke(r * cosf(a), r * sinf(a), DRIP * 0.15f * (in.shake > 1.0f ? 1.0f : in.shake));
    }
    waves(rough > 0 ? DAMPSH - 1 : DAMPSH);
    dashPh += DASH_DRIFT * dt;
    if (dashPh > 256.0f) dashPh -= 256.0f;
    prepare();
  }

  MODE_HOT void draw(uint16_t* fb) override {
    const gfx::RoundMask& m = gfx::mask();
    int rowOx[G + 1], rowOy[G + 1], rowGl[G + 1], rowPo[G + 1], rowRf[G + 1];
    Cells ca, cb;
    Cells* A = &ca;
    Cells* Bn = &cb;
    cellRow(0, *A);
    cellRow(1, *Bn);
    for (int y = 0; y < gfx::W; y++) {
      if (y >= 2 && !(y & 1)) {   // a new cell row: the next one becomes this one
        Cells* t = A; A = Bn; Bn = t;
        int jn = (y >> 1) + 1;
        cellRow(jn < G ? jn : G - 1, *Bn);
      }
      uint16_t* o = fb + y * gfx::W;
      int L = m.L[y], R = m.R[y];
      if (L > R) { memset(o, 0, gfx::W * 2); continue; }
      for (int x = 0; x < L; x++) o[x] = 0;
      for (int x = R + 1; x < gfx::W; x++) o[x] = 0;
      // this row's values at the cell columns (cell j at pixel row 2j; odd rows average two)
      const Cells& ra = *A;
      const Cells& rb = (y & 1) ? *Bn : *A;
      for (int i = L >> 1; i <= (R >> 1); i++) {
        rowOx[i] = ra.ox[i] + rb.ox[i]; rowOy[i] = ra.oy[i] + rb.oy[i]; rowGl[i] = ra.gl[i] + rb.gl[i];
        rowPo[i] = ra.po[i] + rb.po[i]; rowRf[i] = ra.rf[i] + rb.rf[i];
      }
      { int e = R >> 1; rowOx[e + 1] = rowOx[e]; rowOy[e + 1] = rowOy[e]; rowGl[e + 1] = rowGl[e]; rowPo[e + 1] = rowPo[e]; rowRf[e + 1] = rowRf[e]; }
      // the lanterns on this row
      int nl = 0, list[NL];
      for (int k = 0; k < NL; k++) { const Lp& c = lp[k]; if (y >= c.y0 && y <= c.y1) list[nl++] = k; }
      int rx = 2 * L - 159, ry = 2 * y - 159, q2 = rx * rx + ry * ry, hy = dome.hly[y] * 26;
      const uint8_t* bay = gfx::BAYER[y & 3];
      const uint8_t* fl = floorI + (y + FM) * FW + FM;
      for (int x = L; x <= R; x++, q2 += 4 * rx + 4, rx += 2) {
        int qv = q2 >> 4; if (qv > 1600) qv = 1600;
        int i = x >> 1, ox, oy, gl, po, rf;
        if (x & 1) {
          ox = (rowOx[i] + rowOx[i + 1]) >> 2; oy = (rowOy[i] + rowOy[i + 1]) >> 2; gl = (rowGl[i] + rowGl[i + 1]) >> 2;
          po = (rowPo[i] + rowPo[i + 1]) >> 2; rf = (rowRf[i] + rowRf[i + 1]) >> 2;
        } else { ox = rowOx[i] >> 1; oy = rowOy[i] >> 1; gl = rowGl[i] >> 1; po = rowPo[i] >> 1; rf = rowRf[i] >> 1; }
        int f = fl[oy * FW + x + ox];
        int hl = (dome.hlx[x] * hy) >> 16;
        int gw = (spec[gl] * (GLB + hl * 3)) >> 8;   // the rings' dome light, a little stronger under the highlight
        if (gw > 255) gw = 255;
        int r = fR[f] + rlR[gw], g = fG[f] + rlG[gw], b = fB[f] + rlB[gw];
        if (po) {   // the lanterns' pool: the floor lit around them
          int k = (po * (POOL_FLOOR + f)) >> 8;
          r += (plR * k) >> 8; g += (plG * k) >> 8; b += (plB * k) >> 8;
        }
        if (rf) { r += rfR[rf]; g += rfG[rf]; b += rfB[rf]; }   // reflections, lit rings
        for (int n = 0; n < nl; n++) {   // a lantern on top
          const Lp& c = lp[list[n]];
          if (x < c.x0 || x > c.x1) continue;
          int cr, cg, cb2, a = lanternAt(c, x, y, cr, cg, cb2);
          if (!a) continue;
          r += ((cr - r) * a) >> 8; g += ((cg - g) * a) >> 8; b += ((cb2 - b) * a) >> 8;
        }
        int sh = dome.vig[qv];
        r = ((r * sh) >> 8) + hl; g = ((g * sh) >> 8) + hl; b = ((b * sh) >> 8) + hl;
        if (r > CL) r = CL; if (g > CL) g = CL; if (b > CL) b = CL;
        int dd = bay[x & 3], d1 = dd >> 1;
        o[x] = pkR[r + d1] | pkG[g + (dd >> 2)] | pkB[b + d1];
      }
    }
  }

 private:
  // ---- tokens ---------------------------------------------------------------------------------------------
  static constexpr int G = 80;                  // water cells per side (2 x 2 px)
  static constexpr int NL = 3;                  // lanterns (the first is the lead)
  static constexpr int FM = 6;                  // floor margin, px (offsets are clamped within it)
  static constexpr int FW = 160 + 2 * FM;
  static constexpr int DAMPSH = 5;              // wave damping: 1/32 per step
  static constexpr float SLIDE = 160.0f;        // px/s^2 per g of tilt away from hanging straight
  static constexpr float FRIC = 0.9f;           // 1/s
  static constexpr float RIDE = 0.010f;         // how much the water's slope pushes a lantern
  static constexpr int GT = 12;                 // ring light: slope threshold, and the slope where it nears full (soft)
  static constexpr float RS = 170.0f;
  static constexpr int GLB = 120;               // the rings' dome light (the lanterns' light carries the rest)
  static constexpr float WAKE = 9.0f;           // dimple per px/s of lantern speed, per frame
  static constexpr float DRIP = -5200.0f;
  static constexpr float VMAX = 38.0f;          // px/s
  static constexpr float PRAD = 72.0f;          // the lanterns stay within this radius, px
  // the lanterns' light
  static constexpr float HALO_SIG = 8.0f, HALO_A = 120.0f;   // the glow just round the lead lantern
  static constexpr float POOL_SIG = 11.0f;      // px, for the lead (the others' pools scale with their size)
  static constexpr int POOL_FLOOR = 50;         // the pool lights the water a little even over the darkest floor
  static constexpr float CATCH_L = 16.0f, CATCH_A = 1.7f;   // how far (px) and how strongly rings catch a lantern's light
  static constexpr float REACH = 46.0f;         // px: beyond this a lantern lights nothing
  static constexpr int NPOOL = 530;             // light tables by d^2 / 4, out to REACH
  static constexpr float STREAK_LEN = 44.0f;    // px of reflection below the lead (scaled by size)
  static constexpr float STREAK_W = 0.62f;      // half-width, in half-sizes
  static constexpr float DASH_PX = 9.0f;        // the bars' spacing, px
  static constexpr float DASH_DRIFT = 10.0f;    // bars drift down the reflection, 1/256 of a bar per s
  static constexpr int CL = 360;
  static constexpr int PK_N = CL + 8;

  struct Lantern { float x, y, vx, vy, ang, spin, hs, per, ph, lead; };
  // per lantern this frame: centre (Q4 screen px), rotation (Q12), 1 / half-size (Q12), box, breath (Q8), light
  // scale for the tables, the reflection's extent (px along the pendant's down) and half-width (Q4)
  struct Lp { int cx, cy, cs, sn, ia, x0, x1, y0, y1, br, ls, a0, a1, ilen, hw, ihw, dk; };
  Lantern lan[NL];
  Lp lp[NL];
  int16_t h0[G * G], h1[G * G];                 // water height: the step before, now
  uint8_t wet[G * G];
  struct Cells { int8_t ox[G], oy[G]; uint8_t gl[G], po[G], rf[G]; };   // one cell row (see draw)
  uint8_t floorI[FW * FW];                      // the pond floor, intensity
  uint8_t spec[256];
  int16_t fR[256], fG[256], fB[256];            // floor intensity -> colour
  int16_t rlR[256], rlG[256], rlB[256];         // the rings' dome light -> colour added
  int16_t rfR[256], rfG[256], rfB[256];         // the lanterns' reflected light -> colour added
  int16_t lbR[257], lbG[257], lbB[257];         // a lantern's body, edge (0) to white-hot core (256)
  int plR = 0, plG = 0, plB = 0;                // the pool's colour
  uint8_t ringC[256];                           // slope (/4) -> ring light
  uint8_t poolT[NPOOL], catchT[NPOOL], haloT[NPOOL];
  uint16_t invD[NPOOL];
  uint8_t streakT[257], dashT[256];
  uint16_t pkR[PK_N], pkG[PK_N], pkB[PK_N];
  gfx::Dome dome;
  float lx = -0.6f, ly = -0.8f, restX = 0, restY = 1;
  int dnx = 0, dny = 1, rtx = 1, rty = 0;
  float tsec = 0, nextDrip = 6.0f, rough = 0, dashPh = 0;
  uint32_t rng = 0x51F15EEDu;
  bool started = false;

  static uint16_t swap16(uint16_t c) { return (uint16_t)((c >> 8) | (c << 8)); }
  float rnd() { rng ^= rng << 13; rng ^= rng >> 17; rng ^= rng << 5; return (rng >> 8) * (1.0f / 16777216.0f); }

  // a soft dimple (negative) or bump in the water at px (x, y) from the centre
  void poke(float x, float y, float a) {
    int ci = (int)((x + 80.0f) * 0.5f), cj = (int)((y + 80.0f) * 0.5f);
    for (int dj = -1; dj <= 1; dj++)
      for (int di = -1; di <= 1; di++) {
        int i = ci + di, j = cj + dj;
        if (i < 1 || j < 1 || i >= G - 1 || j >= G - 1) continue;
        int c = j * G + i;
        if (!wet[c]) continue;
        float w = (di || dj) ? ((di && dj) ? 0.35f : 0.6f) : 1.0f;
        int v = h1[c] + (int)(a * w);
        h1[c] = (int16_t)(v > 30000 ? 30000 : (v < -30000 ? -30000 : v));
      }
  }

  // one wave step: h0 becomes the next state, then the buffers swap
  void waves(int dsh) {
    for (int c = G; c < G * G - G; c++) {
      if (!wet[c]) { h0[c] = 0; continue; }
      int nv = ((h1[c - 1] + h1[c + 1] + h1[c - G] + h1[c + G]) >> 1) - h0[c];
      nv -= nv >> dsh;
      h0[c] = (int16_t)(nv > 30000 ? 30000 : (nv < -30000 ? -30000 : nv));
    }
    for (int c = G; c < G * G - G; c++) { int16_t t = h0[c]; h0[c] = h1[c]; h1[c] = t; }
  }

  // one cell row: the floor offset from the slope; the rings' dome light; the lanterns' pool; and their reflected
  // light (the reflection below each, and the rings catching it). Computed in draw, two rows at a time.
  inline void cellRow(int j, Cells& out) const {
    const int ilx = (int)(lx * 256.0f), ily = (int)(ly * 256.0f);
    const int dp = (int)dashPh;
    for (int i = 0; i < G; i++) {
      int c = j * G + i, sx = 0, sy = 0;
      if (wet[c]) {
        sx = h1[c + 1] - h1[c - 1]; sy = h1[c + G] - h1[c - G];
        int ox = sx >> 8, oy = sy >> 8;   // px
        ox = ox > FM - 1 ? FM - 1 : (ox < 1 - FM ? 1 - FM : ox);
        oy = oy > FM - 1 ? FM - 1 : (oy < 1 - FM ? 1 - FM : oy);
        out.ox[i] = (int8_t)ox; out.oy[i] = (int8_t)oy;
        // the rings: bright where the slope turns toward the dome's light, a faint line on the other side too
        int face = -((sx * ilx + sy * ily) >> 8);
        int mag = (sx < 0 ? -sx : sx) + (sy < 0 ? -sy : sy);
        face = face < 0 ? 0 : (face > 1023 ? 1023 : face);
        mag = mag > 1023 ? 1023 : mag;
        int gl = ringC[face >> 2] + (ringC[mag >> 2] >> 3);
        out.gl[i] = (uint8_t)(gl > 255 ? 255 : gl);
      } else { out.ox[i] = out.oy[i] = 0; out.gl[i] = 0; }
      int po = 0, rf = 0;
      const int px16 = ((2 * i + 1) << 4), py16 = ((2 * j + 1) << 4);
      for (int k = 0; k < NL; k++) {
        const Lp& L = lp[k];
        int dx = px16 - L.cx, dy = py16 - L.cy;   // Q4, from the lantern
        int adx = dx < 0 ? -dx : dx, ady = dy < 0 ? -dy : dy;
        if (adx >= (int)(REACH * 16) || ady >= (int)(REACH * 16)) continue;
        int d2 = (dx * dx + dy * dy) >> 8;                 // px^2
        int ti = ((d2 >> 2) * L.ls) >> 8;                  // the table index, scaled for this lantern's size
        if (ti < NPOOL) {
          po += (poolT[ti] * L.br) >> 8;
          rf += (haloT[ti] * L.br) >> 8;                   // the glow round the lantern itself
          int ri = d2 >> 2;
          if ((sx | sy) && ri < NPOOL) {   // a ring facing the lantern catches its light
            int fc = (int)(((int64_t)(sx * dx + sy * dy) * invD[ri]) >> 16);   // slope toward the lantern
            if (fc > 0) { fc = fc > 1023 ? 1023 : fc; rf += (ringC[fc >> 2] * catchT[ti] * L.br) >> 16; }
          }
        }
        // the reflection: a band down the water (the pendant's down), broken into bars, bent by the ripples
        int al = (dx * dnx + dy * dny) >> 4;               // px down from the lantern
        if (al > L.a0 && al < L.a1) {
          int sA = sx * rtx + sy * rty, sD = sx * dnx + sy * dny;
          int wob = ((int)dashT[(al * 11 + (dp >> 1)) & 255] - 128) * L.hw >> 9;   // each bar a little off line
          int ac = (dx * rtx + dy * rty) + (sA >> 6) + wob;      // Q4 across, shifted by the ripples
          if (ac < 0) ac = -ac;
          if (ac < L.hw) {
            int t = ((al - L.a0) * L.ilen) >> 8;           // 0..256 down the reflection
            t = t > 256 ? 256 : t;
            int edge = ((L.hw - ac) * L.ihw) >> 7;          // soft sides (the outer half)
            edge = edge > 256 ? 256 : edge;
            int ph = al * L.dk + (sD >> 5) + dp;
            int dsh = (dashT[ph & 255] * 3 + dashT[(ph * 5 / 3 + 90) & 255]) >> 2;   // irregular bars
            int bars = (256 * (256 - t) + dsh * t) >> 8;   // solid near the lantern, bars further down
            rf += ((streakT[t] * bars * edge >> 16) * L.br >> 8) * 7 >> 3;
          }
        }
      }
      out.po[i] = (uint8_t)(po > 255 ? 255 : po);
      out.rf[i] = (uint8_t)(rf > 255 ? 255 : rf);
    }
  }

  // the lanterns this frame, for the per-cell and per-pixel passes
  void prepare() {
    for (int k = 0; k < NL; k++) {
      const Lantern& p = lan[k];
      Lp& c = lp[k];
      float px = p.x + 80.0f, py = p.y + 80.0f;
      c.cx = (int)(px * 16.0f); c.cy = (int)(py * 16.0f);
      c.cs = (int)(cosf(p.ang) * 4096.0f); c.sn = (int)(sinf(p.ang) * 4096.0f);
      c.ia = (int)(4096.0f / p.hs);
      int rr = (int)(p.hs * 1.45f) + 2;
      c.x0 = (int)px - rr; c.x1 = (int)px + rr; c.y0 = (int)py - rr; c.y1 = (int)py + rr;
      float br = p.lead * (0.86f + 0.14f * sinf(tsec * (6.2831853f / p.per) + p.ph));   // the slow breath
      c.br = (int)(br * 256.0f);
      float sz = p.hs / 9.0f;   // size against the lead's
      c.ls = (int)(256.0f / (sz * sz));
      c.a0 = (int)(p.hs * 0.8f); c.a1 = c.a0 + (int)(STREAK_LEN * sz);
      c.ilen = (int)(65536.0f / (STREAK_LEN * sz));
      c.hw = (int)(p.hs * STREAK_W * 16.0f); c.ihw = 65536 / c.hw;
      c.dk = (int)(256.0f / DASH_PX + 0.5f);
    }
  }

  // a lantern's body at pixel (x, y): coverage 0..256 (returned) and its colour. A rounded square of paper in the
  // bright, a thin dark frame and cross, and a white-hot core that breathes with it.
  inline int lanternAt(const Lp& c, int x, int y, int& r, int& g, int& b) const {
    int dx = x * 16 + 8 - c.cx, dy = y * 16 + 8 - c.cy;
    int u = (dx * c.cs + dy * c.sn) >> 12, v = (-dx * c.sn + dy * c.cs) >> 12;   // Q4 px along the sides
    int nu = (u * c.ia) >> 8, nv = (v * c.ia) >> 8;                            // Q8 of the half-size
    int u2 = (nu * nu) >> 8, v2 = (nv * nv) >> 8;
    int d4 = (u2 * u2 + v2 * v2) >> 8;                                          // a rounded square, Q8: 256 = edge
    if (d4 >= 300) return 0;
    int a = d4 <= 212 ? 256 : ((300 - d4) * 256) / 88;                          // a soft edge
    int rc = u2 + v2;                                                           // round, for the core
    int k = 256 - ((rc * 7) >> 2); k = k < 0 ? 0 : k;
    k = (k * k) >> 8;
    k = (k * c.br) >> 8;                                                        // the core breathes
    int frame = d4 > 185 ? (d4 > 215 ? 150 : (d4 - 185) * 5) : 0;              // the thin frame round the paper
    int t = k > 256 ? 256 : k;
    r = (lbR[t] * (256 - frame)) >> 8; g = (lbG[t] * (256 - frame)) >> 8; b = (lbB[t] * (256 - frame)) >> 8;
    return a;
  }

  void lanterns(float gx, float gy, float shake, float dt) {
    float tx = gx - restX, ty = gy - restY;   // the tilt away from hanging straight
    float tm = sqrtf(tx * tx + ty * ty);
    if (tm > 0.9f) { tx *= 0.9f / tm; ty *= 0.9f / tm; }
    for (int k = 0; k < NL; k++) {
      Lantern& p = lan[k];
      // the water's slope under the lantern
      int ci = (int)((p.x + 80.0f) * 0.5f), cj = (int)((p.y + 80.0f) * 0.5f);
      float wx = 0, wy = 0;
      if (ci > 0 && cj > 0 && ci < G - 1 && cj < G - 1) { int c = cj * G + ci; wx = (float)(h1[c + 1] - h1[c - 1]); wy = (float)(h1[c + G] - h1[c - G]); }
      float wan = 1.5f;   // a faint wander so the pond never freezes
      float ax = SLIDE * tx - FRIC * p.vx - RIDE * wx + wan * sinf(tsec * 0.21f + k * 1.7f);
      float ay = SLIDE * ty - FRIC * p.vy - RIDE * wy + wan * cosf(tsec * 0.17f + k * 2.3f);
      if (shake > 0.25f) { ax += (rnd() - 0.5f) * 70.0f * shake; ay += (rnd() - 0.5f) * 70.0f * shake; }
      // lanterns keep a little apart
      for (int j = 0; j < NL; j++) {
        if (j == k) continue;
        float dx = p.x - lan[j].x, dy = p.y - lan[j].y, d2 = dx * dx + dy * dy, dm = 1.6f * (p.hs + lan[j].hs) + 4.0f;
        if (d2 < dm * dm && d2 > 0.01f) { float d = sqrtf(d2), f = 40.0f * (dm - d) / dm; ax += f * dx / d; ay += f * dy / d; }
      }
      p.vx += ax * dt; p.vy += ay * dt;
      float sp2 = p.vx * p.vx + p.vy * p.vy;
      if (sp2 > VMAX * VMAX) { float s = VMAX / sqrtf(sp2); p.vx *= s; p.vy *= s; }
      p.x += p.vx * dt; p.y += p.vy * dt;
      float r2 = p.x * p.x + p.y * p.y, lim = PRAD - p.hs * 1.45f;
      if (r2 > lim * lim) {   // a soft bounce off the rim
        float r = sqrtf(r2), nx = p.x / r, ny = p.y / r, vn = p.vx * nx + p.vy * ny;
        p.x = nx * lim; p.y = ny * lim;
        if (vn > 0) { p.vx -= 1.3f * vn * nx; p.vy -= 1.3f * vn * ny; if (vn > 8.0f) poke(p.x, p.y, -vn * 6.0f); }   // rings only on a real bump
      }
      // the lantern turns slowly to square up with its drift, and presses its wake into the water
      float sp = sqrtf(p.vx * p.vx + p.vy * p.vy);
      p.ang += p.spin * dt;
      if (sp > 3.0f) {
        float want = atan2f(p.vy, p.vx), da = want - p.ang;   // a square: any side may lead (quarter turns)
        while (da > 0.78539816f) da -= 1.5707963f;
        while (da < -0.78539816f) da += 1.5707963f;
        p.ang += da * (1.0f - expf(-dt * 0.6f));
      }
      if (sp > 25.0f) rough = 1.0f;   // a rush: the water calms faster afterwards
      if (sp > 4.0f) { float wk = WAKE * (sp < 25.0f ? sp : 25.0f) * dt * 24.0f; poke(p.x, p.y, -wk); }   // capped: a rush doesn't churn
    }
  }

  // the pond floor: sand with soft noise, and stones shaded by the dome's light with dark contact shadows. Integer
  // maths (it runs in setup, and again on an orientation change: floats here would take ~1 s on the C3).
  static uint32_t hashI(int x, int y) { uint32_t h = (uint32_t)(x * 374761393 + y * 668265263); h = (h ^ (h >> 13)) * 1274126177u; return (h ^ (h >> 16)) & 0xFFFF; }
  // value noise, 0..65535, on a lattice of `cell` px
  static int vnoiseI(int x, int y, int cell) {
    int xi = x / cell, yi = y / cell;
    int fx = (x - xi * cell) * 256 / cell, fy = (y - yi * cell) * 256 / cell;
    fx = (fx * fx * (768 - 2 * fx)) >> 16; fy = (fy * fy * (768 - 2 * fy)) >> 16;   // smoothstep, Q8
    int a = (int)hashI(xi, yi), b = (int)hashI(xi + 1, yi), c = (int)hashI(xi, yi + 1), d = (int)hashI(xi + 1, yi + 1);
    int top = a + (((b - a) * fx) >> 8), bot = c + (((d - c) * fx) >> 8);
    return top + (((bot - top) * fy) >> 8);
  }
  void buildFloor() {
    static const int NS = 24;
    // sand: 0.34 + 0.10 (coarse noise - 0.5) + 0.07 (fine noise - 0.5), in 0..255
    for (int y = 0; y < FW; y++)
      for (int x = 0; x < FW; x++) {
        int v = 87 + ((vnoiseI(x + 400, y + 400, 22) - 32768) * 26 >> 16) + ((vnoiseI(x + 900, y + 900, 3) - 32768) * 18 >> 16);
        floorI[y * FW + x] = (uint8_t)(v < 0 ? 0 : (v > 255 ? 255 : v));
      }
    uint32_t keep = rng;
    rng = 0x2F6B1C3Du;   // the same stones on every rebuild
    int cxs[NS], cys[NS], cs[NS], sn[NS], ia[NS], ib[NS], rad[NS], base[NS];
    for (int k = 0; k < NS; k++) {
      float a = rnd() * 6.2831853f, r = 74.0f * sqrtf(rnd());
      float sa = 5.0f + 8.0f * rnd(), sb = sa * (0.55f + 0.35f * rnd()), t = rnd() * 3.14159265f;
      cxs[k] = (int)((r * cosf(a) + 80.0f + FM) * 16.0f); cys[k] = (int)((r * sinf(a) + 80.0f + FM) * 16.0f);   // Q4 px
      cs[k] = (int)(cosf(t) * 4096.0f); sn[k] = (int)(sinf(t) * 4096.0f);
      ia[k] = (int)(4096.0f / sa); ib[k] = (int)(4096.0f / sb);   // Q12 per px
      rad[k] = (int)(sa * 2.6f) + 1;
      base[k] = (int)((0.22f + 0.30f * rnd()) * 255.0f);
    }
    rng = keep;
    // contact shadows: sand darkens by 0.45 exp(-3 (d - 1)) near each stone (d in stone radii; by d^2, Q8)
    uint8_t occT[192];
    for (int i = 0; i < 192; i++) { float d = sqrtf((256 + i * 8 + 4) / 256.0f); occT[i] = (uint8_t)(255.0f * (1.0f - 0.45f * expf(-3.0f * (d - 1.0f))) + 0.5f); }
    const int L3x = (int)(lx * 0.6f * 256.0f), L3y = (int)(ly * 0.6f * 256.0f), L3z = (int)(0.8f * 256.0f);
    for (int pass = 0; pass < 2; pass++)
      for (int k = 0; k < NS; k++) {
        int px0 = (cxs[k] >> 4) - rad[k], py0 = (cys[k] >> 4) - rad[k];
        for (int y = py0 < 0 ? 0 : py0; y <= py0 + 2 * rad[k] && y < FW; y++)
          for (int x = px0 < 0 ? 0 : px0; x <= px0 + 2 * rad[k] && x < FW; x++) {
            int dx = x * 16 + 8 - cxs[k], dy = y * 16 + 8 - cys[k];   // Q4
            int u = (((dx * cs[k] + dy * sn[k]) >> 12) * ia[k]) >> 8, w = (((-dx * sn[k] + dy * cs[k]) >> 12) * ib[k]) >> 8;   // Q8 radii
            int d2 = (u * u + w * w) >> 8;   // Q8, 256 = the stone's edge
            uint8_t& f = floorI[y * FW + x];
            if (pass == 0) { if (d2 >= 256 && d2 < 256 + 192 * 8) f = (uint8_t)((f * occT[(d2 - 256) >> 3]) >> 8); continue; }
            if (d2 >= 256) continue;
            int nz = (int)gfx::isqrt((uint32_t)((256 - d2) << 8));   // a low dome, Q8
            int nx = (u * cs[k] - w * sn[k]) >> 12, ny = (u * sn[k] + w * cs[k]) >> 12;   // back to screen axes
            int nn = (int)gfx::isqrt((uint32_t)(nx * nx + ny * ny + 4 * nz * nz)) + 1;
            int lit = (nx * L3x + ny * L3y + 2 * nz * L3z) / nn;   // Q8
            if (lit < 0) lit = 0;
            int sv = (base[k] * (115 + ((192 * lit) >> 8))) >> 8;
            sv += (int)(hashI(x, y) % 11) - 5;
            f = (uint8_t)(sv < 0 ? 0 : (sv > 255 ? 255 : sv));
          }
      }
  }

  static int to8(float v) { int i = (int)(v * 255.0f + 0.5f); return i < 0 ? 0 : (i > 255 ? 255 : i); }

  void buildColours(int cw) {
    const gfx::Colorway& c = gfx::colorway(cw);
    for (int i = 0; i < 256; i++) {   // the floor: deep, nearly black water with the field's clear tint
      float a = i / 255.0f;
      for (int k = 0; k < 3; k++) {
        float F = c.field[k], D = c.deep[k], x;
        x = F * (0.30f + 0.70f * a) + D * 0.10f * a;
        if (k == 0) fR[i] = (int16_t)to8(x); else if (k == 1) fG[i] = (int16_t)to8(x); else fB[i] = (int16_t)to8(x);
      }
    }
    // a warm white: the candle's heart, in every colourway (a touch of the bright, so it stays in the family)
    float Wm[3] = {1.00f, 0.92f, 0.78f};
    for (int k = 0; k < 3; k++) Wm[k] = Wm[k] * 0.7f + c.bright[k] * 0.3f;
    for (int i = 0; i < 256; i++) {   // the rings' dome light: saturated bright, toward white at the crest
      float t = i / 255.0f, w = t > 0.75f ? (t - 0.75f) / 0.25f : 0.0f, a = t < 0.6f ? t / 0.6f : 1.0f;
      rlR[i] = (int16_t)to8(c.bright[0] * 0.62f * a * (0.35f + 0.65f * t) + 0.10f * w);
      rlG[i] = (int16_t)to8(c.bright[1] * 0.62f * a * (0.35f + 0.65f * t) + 0.10f * w);
      rlB[i] = (int16_t)to8(c.bright[2] * 0.62f * a * (0.35f + 0.65f * t) + 0.10f * w);
    }
    for (int i = 0; i < 256; i++) {   // the lanterns' reflected light: the bright, warming toward white when strong
      float t = i / 255.0f, w = t > 0.55f ? (t - 0.55f) / 0.45f : 0.0f;
      for (int k = 0; k < 3; k++) {
        float v = (c.bright[k] * (1.0f - 0.6f * w) + Wm[k] * 0.6f * w) * 0.95f * t;
        int16_t* T = k == 0 ? rfR : (k == 1 ? rfG : rfB);
        T[i] = (int16_t)to8(v);
      }
    }
    float lum = 0.30f * c.bright[0] + 0.59f * c.bright[1] + 0.11f * c.bright[2], sat[3];
    for (int k = 0; k < 3; k++) { float v = lum + (c.bright[k] - lum) * 1.25f; sat[k] = v < 0 ? 0 : (v > 1 ? 1 : v); }
    plR = to8(sat[0] * 0.62f); plG = to8(sat[1] * 0.62f); plB = to8(sat[2] * 0.62f);
    for (int i = 0; i <= 256; i++) {   // a lantern's body: paper in the bright (a little deeper at the edge), white-hot core
      float t = i / 256.0f, e = 1.0f - t;
      for (int k = 0; k < 3; k++) {
        float paper = sat[k] * (0.82f + 0.18f * t) + c.deep[k] * 0.10f * e;
        float v = paper + (Wm[k] * 1.15f - paper) * powf(t, 1.2f);
        int16_t* T = k == 0 ? lbR : (k == 1 ? lbG : lbB);
        T[i] = (int16_t)(v * 255.0f + 0.5f);
      }
    }
  }
};
