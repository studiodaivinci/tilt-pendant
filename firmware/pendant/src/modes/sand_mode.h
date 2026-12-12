// Mode "sand": Sand (hourglass), a measure of fine sand in three bands of the colourway that pours whichever way
// the pendant leans (design notes, batch 2 section 5; revised 2026-12-07 after the maker's review: "make the
// pixels move like a fluid. I like the large pixel grains, and I like the variations").
//
// Technique: the whole body flows like a thick liquid. 580 particles run in a liquid of their own (fluid.h's
// solver, a second instance tuned thick: all PIC, heavy damping, lower gravity, no surface tension, the wall sealed
// against the body) through Sim::stepThick, which moves particles with the projected velocity and takes a little
// friction off them every step, so a lean pours the body like wet sand and it comes to rest in ~2 s. Each particle
// carries a strata tint (three bands laid at the start), so the bands bend and marble into swirls as the wearer
// moves: the record of how the wearer moved. The start is seeded at the looser packing a stirred body keeps, so the sand
// doesn't swell on the first tilt. Drawn on an 80 x 80 grid of 2 x 2 px grains: a cell is a grain when a particle
// is within ~1.9 cells (no holes in the body), coloured by the nearest one (its tint; the grain's sparkle and mica
// hashed from that particle and the cell's offset from it, so the texture travels with the sand). Dead still at
// rest: once the sand has been slow for 0.5 s the sim sleeps (no step, no new grid: nothing changes, nothing costs)
// until gravity turns more than ~4 degrees from where it slept or a shake comes, so hand tremor never stirs it. A
// shake makes a few surface grains hop. profile() prints the share of frames awake and the mean speed.
//
// Look (as before): each grain has a fixed sparkle and a small bevel inside its 2 x 2 px; the surface grains catch
// light from "up". On top, an instant answer to the lean, even while the sand sleeps: ~6 % of grains are mica flakes
// with a facet angle that flash, smoothly, when the lean (lightly smoothed) lines the facet up with the light, whose
// angle also shifts across the sand; and a soft sheen band, strongest on the top layers and faint through the body,
// slides across with it.
// Memory: the mode ~45 KB (grain grid, nearest-particle buffers, particle tints, colour tables) and its Sim ~67 KB,
// two blocks (~110 KB).
#pragma once
#include <math.h>
#include <stdio.h>
#include <string.h>
#include "../mode.h"
#include "../gfx.h"
#include "../fluid.h"

class SandMode : public anim::Mode {
 public:
  SandMode() {
    sim = new (std::nothrow) fluid::Sim();
    for (int i = 0; i < PK_N; i++) {   // gfx::pack's arithmetic one channel at a time (already byte-swapped)
      int c5 = i >> 3, c6 = i >> 2;
      if (c5 > 31) c5 = 31;
      if (c6 > 63) c6 = 63;
      pkR[i] = swap16((uint16_t)(c5 << 11)); pkG[i] = swap16((uint16_t)(c6 << 5)); pkB[i] = swap16((uint16_t)c5);
    }
    for (int i = 0; i < GLW; i++) { float t = 1.0f - (float)i * i / (GLW * GLW); glintT[i] = (uint8_t)(230.0f * t * t + 0.5f); }
    for (int i = 0; i < SHW / 4; i++) { float t = (i * 4.0f) / SHW; float w = 1.0f - t * t; sheenT[i] = (uint8_t)(120.0f * w * w + 0.5f); }
    static const int DX[8] = {1, 1, 0, -1, -1, -1, 0, 1}, DY[8] = {0, 1, 1, 1, 0, -1, -1, -1};
    for (int k = 0; k < 8; k++) off[k] = DY[k] * N + DX[k];
  }
  ~SandMode() override { delete sim; }
  bool ok() const override { return sim != nullptr; }
  const char* name() const override { return "sand"; }

  void setup(const anim::Setup& s) override {
    dome.setup(s.upX, s.upY, s.rtX, s.rtY);
    rtx = s.rtX; rty = s.rtY; restX = (float)-s.upX; restY = (float)-s.upY;
    buildColours(s.colorway);
    if (!started) {
      start(s.downX, s.downY);
      started = true;
    }
  }

  void step(const anim::Input& in) override {
    float dt = in.dt > 0.1f ? 0.1f : (in.dt < 0 ? 0 : in.dt);
    // the lean away from hanging straight, lightly smoothed (it drives the sheen and the mica)
    float th = atan2f(in.gx * rtx + in.gy * rty, in.gx * restX + in.gy * restY);
    thS += (th - thS) * (dt / (dt + 0.15f));
    thU = (int)(thS * (57.29578f / FU));
    float gm = sqrtf(in.gx * in.gx + in.gy * in.gy);
    if (gm < 0.05f) return;   // (no gravity in the plane: lying flat; the sand stays as it is)
    if (asleep) {   // wake when gravity has turned past the repose angle from where the sand fell asleep, or a shake
      float c = (in.gx * sgx + in.gy * sgy) / gm, sn = (in.gx * sgy - in.gy * sgx) / gm;
      if (c < 0 || fabsf(sn) > WAKE_SIN || in.shake > SHAKE_WAKE) { asleep = false; calm = 0; }
    }
    if (asleep) return;
    aim(in.gx, in.gy);
    const fluid::q16 qdt = fluid::qf(1.0 / (24.0 * SUB));
    const fluid::q16 qgx = (fluid::q16)(in.gx * GRAV * 65536.0f), qgy = (fluid::q16)(in.gy * GRAV * 65536.0f);
    for (int k = 0; k < SUB; k++) sim->stepThick(qdt, qgx, qgy, STICK);
    if (in.shake > 0.25f) loosen(in.shake, in.gx / gm, in.gy / gm);
    // asleep once the sand has been slow for a while (and nothing is shaking it)
    int64_t sp = 0;
    for (int i = 0; i < sim->np; i++) { int32_t a = sim->vx[i], b = sim->vy[i]; sp += (a < 0 ? -a : a) + (b < 0 ? -b : b); }
    if (sp < (int64_t)VSLEEP * sim->np && in.shake <= SHAKE_WAKE) { if (++calm >= CALM_N) sleep(in.gx / gm, in.gy / gm); }
    else calm = 0;
    pAwake++; pSpeed += sp / sim->np;
    grains();
  }

  int profile(char* out, int cap, uint32_t frames) override {
    if (!frames) return 0;
    int n = snprintf(out, cap, "  sand: awake %d of %u frames, mean speed %.2f cells/s\n", pAwake, (unsigned)frames,
                     pAwake ? pSpeed / 65536.0 / pAwake : 0.0);
    pAwake = 0; pSpeed = 0;
    return n < cap ? n : cap - 1;
  }

  MODE_HOT void draw(uint16_t* fb) override {
    const gfx::RoundMask& m = gfx::mask();
    const int ou = off[(ax + 4) & 7];   // toward "up" (the light)
    uint8_t ci[G], gl[G], sn[G];
    for (int j = 0; j < G; j++) {
      const uint16_t* gr = g + (j + B) * N + B;
      int xu = ((1 - G) * rtx + (2 * j + 1 - G) * rty) * (CX / 2) - thU;   // the lean's sweep, per cell (facet units)
      const int xs = 2 * rtx * (CX / 2);
      for (int i = 0; i < G; i++, xu += xs) {
        uint16_t v = gr[i];
        gl[i] = sn[i] = 0;
        if (!(v & 3)) { ci[i] = 0; continue; }
        int lit = !gr[i + ou] ? 2 : (!gr[i + 2 * ou] ? 1 : (!gr[i + 3 * ou] ? 3 : 0));
        {   // a soft sheen, centred where the lean says: strongest on the surface, faint through the body
          int d = xu < 0 ? -xu : xu;
          if (d < SHW) sn[i] = (uint8_t)((sheenT[d >> 2] * (lit == 2 ? 256 : (lit == 1 ? 160 : (lit == 3 ? 100 : DEEP)))) >> 8);
          if (lit == 3) lit = 0;
        }
        if (v >> 8) {   // mica: it flashes when the lean lines its facet up with the light
          int d = (int)(v >> 8) - 128 + xu;
          if (d < 0) d = -d;
          if (d < GLW) gl[i] = glintT[d];
        }
        ci[i] = (uint8_t)(1 + (((v & 3) - 1) * 16 + ((v >> 2) & 15)) * 3 + lit);
      }
      for (int yy = 0; yy < 2; yy++) {
        int y = 2 * j + yy;
        uint16_t* o = fb + y * gfx::W;
        int L = m.L[y], R = m.R[y];
        if (L > R) { memset(o, 0, gfx::W * 2); continue; }
        for (int x = 0; x < L; x++) o[x] = 0;
        for (int x = R + 1; x < gfx::W; x++) o[x] = 0;
        int rx = 2 * L - 159, ry = 2 * y - 159, q2 = rx * rx + ry * ry, hy = dome.hly[y] * 26;
        const uint8_t* bay = gfx::BAYER[y & 3];
        const int bev0 = yy ? 0 : BEV, bev1 = yy ? -BEV : 0;
        for (int x = L; x <= R; x++, q2 += 4 * rx + 4, rx += 2) {
          int qv = q2 >> 4; if (qv > 1600) qv = 1600;
          int hl = (dome.hlx[x] * hy) >> 16;
          int c = ci[x >> 1], r, gg, b;
          if (!c) { r = bgR[qv] + hl; gg = bgG[qv] + hl; b = bgB[qv] + hl; }
          else {
            int bv = (x & 1) ? bev1 : bev0, sh = dome.vig[qv];
            int rr = colR[c] + bv, g2 = colG[c] + bv, bb = colB[c] + bv;
            int a = sn[x >> 1] + (((x | yy) & 1) ? (gl[x >> 1] * 150) >> 8 : gl[x >> 1]);   // a glint peaks at one pixel
            if (a) { rr += (shR * a) >> 8; g2 += (shG * a) >> 8; bb += (shB * a) >> 8; }
            r = ((rr * sh) >> 8) + hl; gg = ((g2 * sh) >> 8) + hl; b = ((bb * sh) >> 8) + hl;
            if (r > 390) r = 390; if (gg > 390) gg = 390; if (b > 390) b = 390;
          }
          int d = bay[x & 3], d1 = d >> 1;
          o[x] = pkR[r + d1] | pkG[gg + (d >> 2)] | pkB[b + d1];
        }
      }
    }
  }


 private:
  // ---- tokens ---------------------------------------------------------------------------------------------
  static constexpr int G = 80;              // cells per side, 2 x 2 px each
  static constexpr int B = 2;               // wall border (so two-cell look-ups never leave the grid)
  static constexpr int N = G + 2 * B;
  static constexpr float RAD = 39.3f;       // the sand's circle, cells
  static constexpr float PART_R = 37.6f;    // the particles' circle (fluid::R_PART) on the grid, cells
  static constexpr int NPART = 580;         // the sand's particles: ~45 % of the circle
  static constexpr int SUB = 2;             // sim steps per frame
  static constexpr float GRAV = 260.0f;     // 1 g in sim cells/s^2 (the fluid: 400): heavier, slower
  static constexpr float WAKE_SIN = 0.07f;  // gravity turned ~4 degrees from where it slept wakes the sand
  static constexpr float SHAKE_WAKE = 0.25f;   // a shake past this wakes it and makes grains hop; it sleeps below
  static constexpr int VSLEEP = 3 * 65536;  // mean |vx| + |vy| (sim cells/s) under which the sand is calm
  static constexpr int CALM_N = 12;         // calm frames before it sleeps (0.5 s)
  static constexpr fluid::q16 STICK = 19661;   // friction: 0.3 cells/s off each particle's speed per step
  static constexpr int REACH2 = 116;        // a cell is a grain within sqrt(116 / 32) = 1.9 cells of a particle
  static constexpr int BEV = 9;             // the bevel inside a grain's 2 x 2 px
  static constexpr uint16_t WALL = 0x3C;    // tint 0 with sparkle bits set: occupied, not sand
  static constexpr int PK_N = 400;
  static constexpr int MICA_P = 16;         // odds (of 256) that a grain is a mica flake (~6 %)
  static constexpr float FU = 0.05f;        // facet units, degrees: a facet spans +-6.4 degrees
  static constexpr int CX = 8;              // facet units per cell across the sand: the light's angle changes 0.4 deg/cell
  static constexpr int GLW = 70;            // a glint's half-width, facet units (2.5 degrees of lean)
  static constexpr int DEEP = 40;           // the sheen below the top layers, of 256
  static constexpr int SHW = 280;           // the sheen's half-width, facet units (16 degrees, ~40 cells)

  fluid::Sim* sim = nullptr;            // the sand's own liquid (fluid.h), thicker than the fluid mode's
  uint16_t g[N * N];                    // per cell: 0 empty; bits 0-1 tint 1-3, 2-5 sparkle, 8-15 a mica grain's
                                        // facet (0: not mica); WALL outside the circle
  uint8_t best[G * G];                  // building the grains: squared distance (1/32 cell^2) to the nearest particle
  uint16_t own[G * G];                  // ... and that particle
  uint8_t pcx[NPART], pcy[NPART];       // each particle's cell this frame
  uint8_t tint[NPART];                  // each particle's strata tint, 1-3
  int32_t sQ8 = 0;                      // grid cells per sim cell, Q8
  int off[8];                           // the 8 neighbours by angle: 0 = +x, 2 = +y (down the screen), ...
  int ax = 2;                           // the dominant axis of gravity (its "up" side gets the light)
  bool asleep = true, started = false;
  int calm = 0;
  int pAwake = 0;                       // profile(): frames awake, and their summed mean speed (Q16)
  int64_t pSpeed = 0;
  float sgx = 0, sgy = 1;               // gravity's direction when the sand fell asleep
  uint32_t rng = 0x6C8E9CF5u;
  int rtx = 1, rty = 0, thU = 0;
  float restX = 0, restY = 1, thS = 0;
  uint8_t glintT[GLW], sheenT[SHW / 4];
  int shR = 0, shG = 0, shB = 0;   // the glint's and sheen's light: bright toward white
  int16_t colR[1 + 144], colG[1 + 144], colB[1 + 144];   // tint x sparkle x light
  uint8_t bgR[1601], bgG[1601], bgB[1601];
  uint16_t pkR[PK_N], pkG[PK_N], pkB[PK_N];
  gfx::Dome dome;

  static uint16_t swap16(uint16_t c) { return (uint16_t)((c >> 8) | (c << 8)); }
  inline uint32_t rnd() { rng ^= rng << 13; rng ^= rng >> 17; rng ^= rng << 5; return rng; }
  static inline uint32_t hash(uint32_t x) { x ^= x >> 16; x *= 0x7feb352dU; x ^= x >> 15; x *= 0x846ca68bU; x ^= x >> 16; return x; }

  // gravity -> the dominant axis (0 = +x, 2 = +y, ...): the light comes from the opposite side
  void aim(float gx, float gy) {
    const float Q = 0.78539816f;
    float th = atan2f(gy, gx);
    if (th < 0) th += 6.2831853f;
    ax = (((int)((th + Q) / (2 * Q))) & 3) * 2;
  }

  void sleep(float gx, float gy) {
    asleep = true; calm = 0; sgx = gx; sgy = gy;
    for (int i = 0; i < sim->np; i++) sim->vx[i] = sim->vy[i] = 0;   // it wakes from rest
  }

  // a shake: a few particles on the skin hop up against gravity and fall back
  void loosen(float shake, float dx, float dy) {
    int n = (int)(shake * 14.0f);
    const fluid::q16 kick = (fluid::q16)(-(28.0f + 18.0f * shake) * 65536.0f);
    for (int k = 0; k < n; k++) {
      uint32_t r = rnd();
      int i = (int)(r % (uint32_t)sim->np);
      int xi = sim->px[i] >> 16, yi = sim->py[i] >> 16;
      if (xi < 1 || yi < 1 || xi > fluid::G - 2 || yi > fluid::G - 2) continue;
      int c = xi * fluid::G + yi;
      if (sim->type[c - fluid::G] != fluid::AIR && sim->type[c + fluid::G] != fluid::AIR &&
          sim->type[c - 1] != fluid::AIR && sim->type[c + 1] != fluid::AIR) continue;
      float j = ((int)((r >> 20) & 255) - 128) / 400.0f;   // a little sideways
      sim->vx[i] += (fluid::q16)(kick * (dx + j * dy)); sim->vy[i] += (fluid::q16)(kick * (dy - j * dx));
    }
  }

  // the grain grid from the particles: each cell inside the circle takes the nearest particle within reach
  void grains() {
    memset(best, 255, sizeof best);
    const int np = sim->np;
    for (int p = 0; p < np; p++) {
      int X = G * 128 + (int)(((int64_t)(sim->px[p] - fluid::CEN) * sQ8) >> 16);   // Q8 grid units
      int Y = G * 128 + (int)(((int64_t)(sim->py[p] - fluid::CEN) * sQ8) >> 16);
      int cx = X >> 8, cy = Y >> 8;
      if (cx < 0) cx = 0; if (cx > G - 1) cx = G - 1; if (cy < 0) cy = 0; if (cy > G - 1) cy = G - 1;
      pcx[p] = (uint8_t)cx; pcy[p] = (uint8_t)cy;
      int dxs[5];
      for (int a = 0; a < 5; a++) { int d = X - ((cx + a - 2) * 256 + 128); dxs[a] = (d * d) >> 11; }
      for (int b = -2; b <= 2; b++) {
        int y = cy + b;
        if (y < 0 || y >= G) continue;
        int d = Y - (y * 256 + 128), dy2 = (d * d) >> 11;
        if (dy2 >= REACH2) continue;
        uint8_t* br = best + y * G;
        uint16_t* ow = own + y * G;
        for (int a = 0; a < 5; a++) {
          int x = cx + a - 2;
          if (x < 0 || x >= G) continue;
          int d2 = dxs[a] + dy2;
          if (d2 < REACH2 && d2 < br[x]) { br[x] = (uint8_t)d2; ow[x] = (uint16_t)p; }
        }
      }
    }
    for (int y = 0; y < G; y++) {
      uint16_t* gr = g + (y + B) * N + B;
      const uint8_t* br = best + y * G;
      const uint16_t* ow = own + y * G;
      for (int x = 0; x < G; x++) {
        if (gr[x] == WALL) continue;
        if (br[x] == 255) { gr[x] = 0; continue; }
        int p = ow[x];
        uint32_t h = hash((uint32_t)p * 97u + (uint32_t)((x - pcx[p] + 2) * 5 + (y - pcy[p] + 2)) + 0x9E37u);
        int facet = (int)((h >> 8) & 255) < MICA_P ? 1 + (int)((h >> 16) % 255) : 0;
        gr[x] = (uint16_t)(tint[p] | ((h & 15) << 2) | (facet << 8));
      }
    }
  }

  // the sand settled toward down, in strata of the three tints, asleep
  void start(float dx, float dy) {
    float m = sqrtf(dx * dx + dy * dy);
    if (m < 0.2f) { dx = 0; dy = 1; m = 1; }
    dx /= m; dy /= m;
    sQ8 = (int32_t)(PART_R / (fluid::R_PART / 65536.0f) * 256.0f + 0.5f);
    // thick: all PIC (viscous, no FLIP noise), heavy damping, no surface tension, the wall sealed against the body
    // (so it can come to rest), seeded at the packing a stirred body keeps (so it doesn't swell on the first tilt)
    fluid::Tune& t = sim->tune;
    t.flip = 0; t.damp = fluid::qf(0.95); t.cohesion = 0; t.surfDamp = 0;
    t.pressureIters = 20; t.pushIters = 1; t.wallR = 14.4f;
    t.seedSp = 1.12; t.restScale = (1.12 / 1.02) * (1.12 / 1.02);
    sim->init(NPART, fluid::qf(dx), fluid::qf(dy));
    for (int c = 0; c < N * N; c++) g[c] = WALL;
    for (int j = 0; j < G; j++)
      for (int i = 0; i < G; i++) {
        float x = i + 0.5f - G / 2, y = j + 0.5f - G / 2;
        if (x * x + y * y < RAD * RAD) g[(j + B) * N + B + i] = 0;
      }
    // strata by depth below the surface, with a gentle wave (as the first version laid them)
    const float k = PART_R / (fluid::R_PART / 65536.0f);
    float d0 = 1e9f, d1 = -1e9f;
    for (int p = 0; p < sim->np; p++) {
      float x = (sim->px[p] - fluid::CEN) / 65536.0f * k, y = (sim->py[p] - fluid::CEN) / 65536.0f * k;
      float dep = x * dx + y * dy;
      if (dep < d0) d0 = dep; if (dep > d1) d1 = dep;
    }
    const float span = d1 - d0 + 1.5f;
    static const uint8_t TINT[6] = {3, 2, 1, 3, 2, 1};
    static const float TH[6] = {0.13f, 0.17f, 0.15f, 0.12f, 0.21f, 0.22f};
    for (int p = 0; p < sim->np; p++) {
      float x = (sim->px[p] - fluid::CEN) / 65536.0f * k, y = (sim->py[p] - fluid::CEN) / 65536.0f * k;
      float dep = x * dx + y * dy, per = -x * dy + y * dx;
      float u = (dep - d0 + 1.6f * sinf(per * 0.19f + 0.7f) + 0.9f * sinf(per * 0.47f + 2.1f) + 0.8f) / span;
      int b = 0;
      float accu = TH[0];
      while (b < 5 && u > accu) accu += TH[++b];
      tint[p] = TINT[b];
    }
    aim(dx, dy);
    asleep = true; calm = 0; sgx = dx; sgy = dy;
    grains();
  }

  static int to8(float v) { int i = (int)(v * 255.0f + 0.5f); return i < 0 ? 0 : (i > 255 ? 255 : i); }

  void buildColours(int cw) {
    const gfx::Colorway& c = gfx::colorway(cw);
    for (int q = 0; q <= 1600; q++) {   // the empty field under the dome (highlight added in draw), by r^2 / 4
      float r2 = q / 1600.0f, sh = 1.0f - 0.35f * r2, e = sqrtf(r2) - 0.72f;
      if (e < 0) e = 0;
      float v = 1.0f - 0.45f * fminf(e / 0.28f, 1.0f);
      bgR[q] = (uint8_t)to8((c.field[0] * sh + 0.012f) * v);
      bgG[q] = (uint8_t)to8((c.field[1] * sh + 0.012f) * v);
      bgB[q] = (uint8_t)to8((c.field[2] * sh + 0.012f) * v);
    }
    // three tints: a dark band, a saturated middle, a pale bright band
    float T[3][3];
    for (int k = 0; k < 3; k++) {
      float d = c.deep[k], b = c.bright[k];
      T[0][k] = d + (b - d) * 0.28f;
      T[1][k] = d + (b - d) * 0.62f;
      T[2][k] = b + (1.0f - b) * 0.22f;
    }
    float lum = 0.30f * T[1][0] + 0.59f * T[1][1] + 0.11f * T[1][2];   // keep the middle away from grey
    for (int k = 0; k < 3; k++) { float v = lum + (T[1][k] - lum) * 1.3f; T[1][k] = v < 0 ? 0 : (v > 1 ? 1 : v); }
    shR = to8(c.bright[0] * 0.55f + 0.45f); shG = to8(c.bright[1] * 0.55f + 0.45f); shB = to8(c.bright[2] * 0.55f + 0.45f);
    colR[0] = colG[0] = colB[0] = 0;
    for (int t = 0; t < 3; t++)
      for (int s = 0; s < 16; s++)
        for (int l = 0; l < 3; l++) {
          float mlt = s == 15 ? 1.32f : 0.84f + 0.017f * s;
          mlt *= l == 2 ? 1.20f : (l == 1 ? 1.08f : 1.0f);
          int i = 1 + (t * 16 + s) * 3 + l;
          int rr = to8(T[t][0] * mlt), gg = to8(T[t][1] * mlt), bb = to8(T[t][2] * mlt);
          if (s == 15 || l == 2) { rr += 10; gg += 10; bb += 10; }   // glints and the lit crest lean to white
          const int bev = BEV;   // (a local copy: no odr-use of the constant)
          colR[i] = (int16_t)(rr < bev ? bev : rr); colG[i] = (int16_t)(gg < bev ? bev : gg); colB[i] = (int16_t)(bb < bev ? bev : bb);
        }
  }
};
