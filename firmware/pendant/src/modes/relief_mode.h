// Mode "relief": a carved nautilus cameo in gilded metal on dark enamel (design notes, batch 2, section 12;
// revised 2026-12-07 after the maker's review: "doesn't do enough with the tilt"). Nothing in the carving moves but the
// light, and the coin's slight turn. The light follows the lean: its azimuth from the pendant's up, amplified and
// eased (a +-8 degree sway swings it about +-60 degrees, was +-30), and its elevation drops from ~35 degrees hanging straight
// to a raking ~11 degrees as you lean, so the ridges' shadows stretch and swing. The ridges cast real shadows, and
// the carving inside the bead ring slides up to 2 px against the rim with the lean (parallax). A coin in the hand
// that you turn to read.
//
// Technique: a height map baked once at setup (float): a sectioned nautilus (a logarithmic spiral, growing 3x per
// whorl, with curved septa over recessed chamber floors, a domed body chamber with fine growth lines, a protoconch),
// a ring of 60 beads, a raised coin rim and a faint guilloche on the enamel; then baked ambient occlusion and the
// normals (int8 pairs), and an 80 x 80 grid of heights for the shadows. Per frame, only when the light has moved
// (step: a still pendant pays nothing): one integer sweep from the light's side over that grid, a running horizon
// S = max(h, S(toward the light) - drop), soft-edged by how far the horizon clears each cell. Per pixel: integer
// diffuse (N.L) remapped about the flat ground, so the flats keep their tone at any elevation and the slopes' contrast
// grows as the light rakes, through a colour ramp; the cast shadow; a Blinn specular from a table; the AO and the
// dome. Rows are drawn in spans (edge shade or not, shadows or not, the parallax disc) so the shadows cost the draw
// next to nothing. Still flicker is zero by construction (2 degrees of play on the lean).
// Memory: ~104 KB: the mode ~29 KB (shadow heights and rows, tables) plus the normal buffer (51 KB) and the
// AO/material buffer (25.6 KB), separately.
#pragma once
#include <math.h>
#include <string.h>
#include "../mode.h"
#include "../gfx.h"
// The carving's heights, made on the PC by host/bake_relief.cpp from height() below (run it again after changing the
// carving). Computing them here took ~5 s at every switch to this mode (25 600 pixels of soft-float atan2/log/exp on
// the C3); the table is read in a few ms. Without the file (or with RELIEF_NO_TABLE) bake() computes them as before.
#if !defined(RELIEF_NO_TABLE) && __has_include("relief_carving.h")
#include "relief_carving.h"
#define RELIEF_TABLE 1
#endif

class ReliefMode : public anim::Mode {
 public:
  ReliefMode() {
    nrm = new (std::nothrow) uint16_t[N];
    aux = new (std::nothrow) uint8_t[N];
    for (int i = 0; i < PK_N; i++) {
      int v = i - PK_OFF, c5 = v >> 3, c6 = v >> 2;
      c5 = c5 < 0 ? 0 : (c5 > 31 ? 31 : c5); c6 = c6 < 0 ? 0 : (c6 > 63 ? 63 : c6);
      pkR[i] = sw16((uint16_t)(c5 << 11)); pkG[i] = sw16((uint16_t)(c6 << 5)); pkB[i] = sw16((uint16_t)c5);
    }
    for (int i = 0; i < 512; i++) { float q = i * 64.0f / (127.0f * 127.0f); nzT[i] = (uint8_t)lroundf(127.0f * sqrtf(q < 1 ? 1 - q : 0)); }
    for (int i = 0; i < 256; i++) { float hd = 1.0f - i * 4.0f / 4096.0f; specT[i] = (uint8_t)lroundf(255.0f * powf(hd, 40.0f)); }
  }
  ~ReliefMode() override { delete[] nrm; delete[] aux; }
  bool ok() const override { return nrm && aux; }
  const char* name() const override { return "relief"; }

  void setup(const anim::Setup& s) override {
    dome.setup(s.upX, s.upY, s.rtX, s.rtY);
    for (int y = 0; y < gfx::W; y++) {   // per row: the parallax disc, the span without edge shade, the highlight
      int a = gfx::W, b = -1, c = gfx::W, d = -1;
      bool h = false;
      for (int x = 0; x < gfx::W; x++) {
        float dx = x + 0.5f - 80.0f, dy = y + 0.5f - 80.0f;
        if (dx * dx + dy * dy < PAR_R * PAR_R) { if (x < a) a = x; b = x; }
        int rx = 2 * x - 159, ry = 2 * y - 159, qv = (rx * rx + ry * ry) >> 4;
        if (dome.vig[qv > 1600 ? 1600 : qv] == 255 && dx * dx + dy * dy < PAR_R * PAR_R) { if (x < c) c = x; d = x; }
        if (((dome.hlx[x] * dome.hly[y] * 26) >> 16) > 0) h = true;
      }
      if (b < 0) { a = 1; b = 0; }
      if (d < 0) { c = 1; d = 0; }
      inL[y] = (uint8_t)a; inR[y] = (uint8_t)b; plL[y] = (uint8_t)c; plR[y] = (uint8_t)d; hlRow[y] = h;
    }
    bool reorient = s.upX != upX || s.upY != upY || s.rtX != rtX || s.rtY != rtY;
    upX = s.upX; upY = s.upY; rtX = s.rtX; rtY = s.rtY;
    if (!baked || reorient) { bake(); baked = true; }
    buildColors(s.colorway);
    if (!started) {
      float lat = s.downX * rtX + s.downY * rtY, along = -(s.downX * upX + s.downY * upY);
      held = lean = (lat * lat + along * along > 0.04f) ? atan2f(lat, along) : 0.0f;
      az = lightAz(lean);
      float e = fabsf(lean) / RAKE_AT; e = e > 1 ? 1 : e;
      el = EL_REST + (EL_RAKE - EL_REST) * e * e * (3 - 2 * e);
      started = true;
    }
    light();
    shadows(); shLx = Lx; shLy = Ly; shLz = Lz;
  }

  void step(const anim::Input& in) override {
    float dt = in.dt > 0.1f ? 0.1f : (in.dt < 0 ? 0 : in.dt);
    float lat = in.gx * rtX + in.gy * rtY, along = -(in.gx * upX + in.gy * upY);
    if (lat * lat + along * along > 0.04f) {
      float lean = atan2f(lat, along);
      const float PLAY = 0.035f;   // 2 degrees of play: tremor doesn't stir the light
      float d = lean - held;
      if (d > PLAY) held += d - PLAY; else if (d < -PLAY) held += d + PLAY;
    }
    lean += (held - lean) * (1.0f - expf(-dt / 0.12f));   // eased over ~0.12 s
    az = lightAz(lean);
    float e = fabsf(lean) / RAKE_AT; e = e > 1 ? 1 : e;
    el = EL_REST + (EL_RAKE - EL_REST) * e * e * (3 - 2 * e);   // the light drops to a raking angle as you lean
    light();
    if (Lx != shLx || Ly != shLy || Lz != shLz) { shadows(); shLx = Lx; shLy = Ly; shLz = Lz; }
    // the coin's slight turn: the carving slides against its rim with the lean, in whole pixels, with some
    // hysteresis so it steps only now and then
    float t = lean / RAKE_AT * PAR_MAX, tx = t * rtX, ty = t * rtY;
    if (fabsf(tx - pox) > 0.75f) pox = (int)lroundf(tx);
    if (fabsf(ty - poy) > 0.75f) poy = (int)lroundf(ty);
    if (pox > PAR_MAX) pox = PAR_MAX; if (pox < -PAR_MAX) pox = -PAR_MAX;
    if (poy > PAR_MAX) poy = PAR_MAX; if (poy < -PAR_MAX) poy = -PAR_MAX;
  }

  MODE_HOT void draw(uint16_t* fb) override {
    const gfx::RoundMask& m = gfx::mask();
    for (int y = 0; y < gfx::W; y++) {
      uint16_t* o = fb + y * gfx::W;
      int L = m.L[y], R = m.R[y];
      if (L > R) { memset(o, 0, gfx::W * 2); continue; }
      for (int x = 0; x < L; x++) o[x] = 0;
      for (int x = R + 1; x < gfx::W; x++) o[x] = 0;
      // the carving inside the bead ring is drawn from (x - pox, y - poy): the coin's slight turn (parallax)
      const int sy = y - poy;
      Row outer = {nrm + y * gfx::W, aux + y * gfx::W, shadowRow(y, rowS)};
      Row inner = {nrm + sy * gfx::W - pox, aux + sy * gfx::W - pox, shadowRow(sy, rowS2) - pox};
      const bool hl = hlRow[y];
      int iL = inL[y], iR = inR[y], vL = plL[y], vR = plR[y];
      if (iL > iR) { span<true, false>(o, y, L, R, outer, hl); continue; }
      span<true, false>(o, y, L, iL - 1, outer, hl);
      if (vL > vR) span<true, true>(o, y, iL, iR, inner, hl);
      else { span<true, true>(o, y, iL, vL - 1, inner, hl); span<false, true>(o, y, vL, vR, inner, hl); span<true, true>(o, y, vR + 1, iR, inner, hl); }
      span<true, false>(o, y, iR + 1, R, outer, hl);
    }
  }

 private:
  struct Row { const uint16_t* nr; const uint8_t* ax; const uint8_t* sr; };

  // one row's pixels x0..x1: VIG: the dome's edge shade applies (outside 72 % of the radius); SH: cast shadows fall
  // here (the field and the carving inside the bead ring; the ring and rim stand proud of them); hl: the dome's
  // highlight reaches this row
  template <bool VIG, bool SH>
  inline void span(uint16_t* o, int y, int x0, int x1, const Row& rw, bool hl) {
    if (x0 > x1) return;
    const uint16_t *pr = pkR + PK_OFF, *pg = pkG + PK_OFF, *pb = pkB + PK_OFF;
    const int lx = Sx, ly = Sy, lz = Sz, lc = Sc, hx = Hx, hy_ = Hy, hz = Hz;
    const uint8_t* bay = gfx::BAYER[y & 3];
    const int hyr = hl ? dome.hly[y] * 26 : 0;
    int rx = 2 * x0 - 159, q2 = rx * rx + (2 * y - 159) * (2 * y - 159);
    for (int x = x0; x <= x1; x++) {
      uint16_t nn = rw.nr[x];
      int nx = (int8_t)(nn & 255), ny = (int8_t)(nn >> 8);
      int nz = nzT[(nx * nx + ny * ny) >> 6];
      int d = ((nx * lx + ny * ly + nz * lz) >> 7) + lc;   // N.L about the flat ground (light()), Q8: -512..511
      int a = rw.ax[x], mat = a >> 7, ao = a & 127;
      int shv = SH ? rw.sr[x] : 0;
      if (SH) d -= ((d + 40) * shv) >> 8;                   // in shadow: no direct light, only the ambient
      const uint8_t* c = ramp[mat][(d + 512) >> 2];
      int k;                                                // AO and the dome's edge shade together (Q8)
      if (VIG) { k = (ao * dome.vig[q2 >> 4]) >> 7; q2 += 4 * rx + 4; rx += 2; }   // (inside the circle: q2 / 16 <= 1600)
      else k = (ao * 255) >> 7;
      int r = (c[0] * k) >> 8, g = (c[1] * k) >> 8, b = (c[2] * k) >> 8;
      int hd = (nx * hx + ny * hy_ + nz * hz) >> 3;        // N.H, Q12
      if (hd > 3072) {                                      // the specular, less in shadow
        int sp = SH ? (specT[(4096 - hd) >> 2] * specK[mat] * k * (256 - shv)) >> 24 : (specT[(4096 - hd) >> 2] * specK[mat] * k) >> 16;
        r += (specC[0] * sp) >> 8; g += (specC[1] * sp) >> 8; b += (specC[2] * sp) >> 8;
      }
      if (hl) { int h = (dome.hlx[x] * hyr) >> 16; r += h; g += h; b += h; }
      int dd = bay[x & 3], d1 = dd >> 1;
      o[x] = pr[r + d1] | pg[g + (dd >> 2)] | pb[b + d1];
    }
  }

  // row y's shadow per pixel: a cell row (odd y) or between two (even y, into buf)
  const uint8_t* shadowRow(int y, uint8_t* buf) {
    int fy = y - 1; if (fy < 0) fy = 0;
    int r0 = fy >> 1;
    if (r0 >= SW - 1) return shx + (SW - 1) * gfx::W;
    if (!(fy & 1)) return shx + r0 * gfx::W;
    const uint32_t* a = (const uint32_t*)(shx + r0 * gfx::W);
    const uint32_t* b = (const uint32_t*)(shx + (r0 + 1) * gfx::W);
    uint32_t* o = (uint32_t*)buf;
    for (int k = 0; k < gfx::W / 4; k++) {   // four bytes at a time: (a + b) / 2 without carries across bytes
      uint32_t u = a[k], v = b[k];
      o[k] = (u & v) + (((u ^ v) & 0xFEFEFEFEu) >> 1);
    }
    return buf;
  }

  static const int N = gfx::W * gfx::W;
  static const int PK_OFF = 256, PK_N = 768;
  static constexpr float GAIN = 5.0f;          // light azimuth per radian of (boosted) lean
  static constexpr float AZ_MAX = 2.8f;        // ... easing toward at most +-160 degrees
  static constexpr float K_RAKE = 1.4f;        // the slopes' contrast when raking (1 at rest)
  static constexpr float EL_REST = 0.61f;      // light elevation hanging straight, ~35 degrees
  static constexpr float EL_RAKE = 0.19f;      // ... and leaning: raking, ~11 degrees
  static constexpr float RAKE_AT = 0.28f;      // the (boosted) lean at which it's fully raking: a +-8 degree sway
  static constexpr int SW = 80;                // shadow grid: 2 x 2 px cells
  static constexpr float PAR_R = 66.0f;        // the carving inside the bead ring turns with the lean...
  static constexpr int PAR_MAX = 2;            // ... by up to this many px against the rim
  static constexpr int SH_SOFT = 24;           // shadow ramp: 255 / this height units (Q3 px) from lit to dark
  static constexpr float SH_SCALE = 0.6f;      // shadow heights: the carving's heights x this (shadow length)

  uint16_t* nrm = nullptr;                 // per pixel: nx (low byte), ny (high byte), int8 Q7
  uint8_t* aux = nullptr;                  // per pixel: bit 7 gold, bits 0-6 ambient occlusion (127 = open)
  uint16_t pkR[PK_N], pkG[PK_N], pkB[PK_N];
  uint8_t nzT[512];                        // nz (Q7) by (nx^2 + ny^2) >> 6
  uint8_t specT[256];                      // (N.H)^40 by (1 - N.H) in steps of 1/1024
  uint8_t ramp[2][256][3];                 // [enamel, gold] colour by the shading's N.L, (d + 512) / 4
  uint8_t specC[3];
  int specK[2] = {70, 255};
  gfx::Dome dome;
  int Lx = 0, Ly = 0, Lz = 256, Hx = 0, Hy = 0, Hz = 256;   // light and half vector, Q8, screen axes
  int Sx = 0, Sy = 0, Sz = 256, Sc = 0;    // the shading's light: K x L, and an offset, so the flat ground keeps one
                                           // tone (0.57) at any elevation and the slopes' contrast grows as it rakes
  float az = 0, el = 0.61f, lean = 0, held = 0;
  uint8_t hS[SW * SW];                     // heights for the shadows, 2 x 2 px cells (Q3 px x SH_SCALE)
  alignas(4) uint8_t shx[SW * gfx::W];     // the cast shadow, 0 (lit) .. 255, per pixel across and cell row down
  alignas(4) uint8_t rowS[gfx::W], rowS2[gfx::W];   // draw: a row's shadow between two cell rows (outer, inner)
  uint8_t inL[gfx::W], inR[gfx::W];        // per row: the carving inside the bead ring (r < 66 px), drawn with parallax
  uint8_t plL[gfx::W], plR[gfx::W];        // per row: inside 72 % of the radius, where the dome's edge shade is none
  bool hlRow[gfx::W];                      // per row: does the dome's highlight reach it
  int pox = 0, poy = 0;                    // the parallax offset now, px
  int shLx = 1 << 20, shLy = 0, shLz = 0;  // the light the shadows were cast for
  float shX = 0, shY = 0;                  // the spiral's origin from the centre (pendant px), set by bake()
  int upX = 0, upY = -1, rtX = 1, rtY = 0;
  bool baked = false, started = false;

  static uint16_t sw16(uint16_t c) { return (uint16_t)((c >> 8) | (c << 8)); }
  static uint8_t to8(float v) { int i = (int)(v * 255.0f + 0.5f); return (uint8_t)(i < 0 ? 0 : (i > 255 ? 255 : i)); }
  static float sstep(float e0, float e1, float x) { float t = (x - e0) / (e1 - e0); t = t < 0 ? 0 : (t > 1 ? 1 : t); return t * t * (3 - 2 * t); }
  static constexpr float B_ = 0.17485f, RMAX_ = 74.0f, TAP_ = -0.45f;   // spiral: 3x per whorl; size; aperture
  static float lightAz(float a) { return AZ_MAX * tanhf(a * GAIN / AZ_MAX); }

  void light() {
    // azimuth 0 = from 11 o'clock in the pendant's frame; positive turns it the way the lean went
    float bx = -0.32f * rtX + 1.0f * upX, by = -0.32f * rtY + 1.0f * upY, bm = sqrtf(bx * bx + by * by);
    bx /= bm; by /= bm;
    float px = -by, py = bx;                    // b turned 90 degrees, toward the pendant's right
    if (px * rtX + py * rtY < 0) { px = -px; py = -py; }
    float c = cosf(az), s = sinf(az);
    float dx = bx * c + px * s, dy = by * c + py * s;
    float lx = cosf(el) * dx, ly = cosf(el) * dy, lz = sinf(el);
    float hx = lx, hy = ly, hz = lz + 1.0f, hm = sqrtf(hx * hx + hy * hy + hz * hz);
    Lx = (int)lroundf(lx * 256.0f); Ly = (int)lroundf(ly * 256.0f); Lz = (int)lroundf(lz * 256.0f);
    float e = (EL_REST - el) / (EL_REST - EL_RAKE), K = 1.0f + (K_RAKE - 1.0f) * (e < 0 ? 0 : (e > 1 ? 1 : e));
    Sx = (int)lroundf(lx * K * 256.0f); Sy = (int)lroundf(ly * K * 256.0f); Sz = (int)lroundf(lz * K * 256.0f);
    Sc = (int)lroundf((0.57f - K * lz) * 256.0f);
    Hx = (int)lroundf(hx / hm * 256.0f); Hy = (int)lroundf(hy / hm * 256.0f); Hz = (int)lroundf(hz / hm * 256.0f);
  }

  // Cast shadows for the current light: one sweep over the 80 x 80 height grid from the light's side. Along the
  // light, a running horizon S(p) = max(h(p), S(p + d) - drop) (d: one cell toward the light, drop: how far a ray
  // at the light's elevation falls over it); a cell is in shadow by how far the horizon above it beats its height,
  // ramped for a soft edge. Integer; only when the light has moved (so a still pendant pays nothing).
  void shadows() {
    int ax = Lx < 0 ? -Lx : Lx, ay = Ly < 0 ? -Ly : Ly;
    if (Lz <= 0 || ax + ay < 2) { memset(shx, 0, sizeof shx); return; }
    const bool xMajor = ax >= ay;
    const int major = xMajor ? ax : ay;
    const int f = ((xMajor ? Ly : Lx) << 8) / major;          // minor offset per step toward the light, Q8 (|f| <= 256)
    const int sgn = (xMajor ? Lx : Ly) > 0 ? 1 : -1;          // the light is toward +major (screen x or y) if > 0
    // one step is 2 px x sqrt(1 + f^2) long; a ray at elevation el drops tan(el) x that, in Q3 px x SH_SCALE units
    const int stepQ8 = (int)(2.0f * sqrtf(1.0f + (f / 256.0f) * (f / 256.0f)) * 256.0f);
    const int drop = (int)((((int64_t)stepQ8 * Lz) / (major > 0 ? (int)sqrtf((float)(Lx * Lx + Ly * Ly)) : 1)) * 8 * SH_SCALE / 256.0f);
    int16_t prevS[SW], curS[SW];
    for (int k = 0; k < SW; k++) {
      int line = sgn > 0 ? SW - 1 - k : k;                     // lines across the major axis, starting at the light
      for (int m = 0; m < SW; m++) {
        int cell = xMajor ? m * SW + line : line * SW + m;     // m runs along the minor axis
        int h = hS[cell];
        int sh = 0, S = h;
        if (k > 0) {
          int pos = (m << 8) + f, i0 = pos >> 8, t = pos & 255;   // the previous line, at the minor offset
          int a = i0 < 0 ? 0 : (i0 > SW - 1 ? SW - 1 : i0), b = i0 + 1 < 0 ? 0 : (i0 + 1 > SW - 1 ? SW - 1 : i0 + 1);
          int up = ((prevS[a] * (256 - t) + prevS[b] * t) >> 8) - drop;
          if (up > h) { S = up; sh = (up - h) * SH_SOFT; if (sh > 255) sh = 255; }
        }
        curS[m] = (int16_t)S;
        shx[(cell / SW) * gfx::W + 2 * (cell % SW) + 1] = (uint8_t)sh;   // at the cell's centre pixel across
      }
      memcpy(prevS, curS, sizeof prevS);
    }
    expand();
  }

  // between the cells' centre pixels across (2k + 1), the mean of the two: shx complete
  void expand() {
    for (int j = 0; j < SW; j++) {
      uint8_t* o = shx + j * gfx::W;
      o[0] = o[1];
      for (int k = 0; k < SW - 1; k++) o[2 * k + 2] = (uint8_t)((o[2 * k + 1] + o[2 * k + 3]) >> 1);
    }
  }

  void buildColors(int cwi) {
    const gfx::Colorway& cw = gfx::colorway(cwi);
    for (int i = 0; i < 256; i++) {
      float t = (i * 4 - 512) / 256.0f;   // the shading's N.L (flat ground 0.57), held to -1..1
      t = t < -1 ? -1 : (t > 1 ? 1 : t);
      for (int ch = 0; ch < 3; ch++) {
        float F = cw.field[ch], D = cw.deep[ch], B = cw.bright[ch];
        // gold: shadow in field, the flat body in deep, lit slopes toward bright
        float g;
        if (t < 0.0f) g = F * (0.55f + 0.45f * (1.0f + t));
        else if (t < 0.57f) g = F + (D - F) * sstep(0.0f, 0.57f, t);
        else g = D + (B - D) * powf((t - 0.57f) / 0.43f, 0.8f);
        // enamel: dark, a little lift where it faces the light
        float e = F * 0.75f + (D - F) * 0.38f * (t > 0 ? t : 0) + 0.006f;
        ramp[1][i][ch] = to8(g);
        ramp[0][i][ch] = to8(e);
      }
    }
    for (int ch = 0; ch < 3; ch++) specC[ch] = to8(cw.bright[ch] + (1.0f - cw.bright[ch]) * 0.65f);
  }

  // ---- the carving (setup only: float) ----------------------------------------------------------------------
  // height in px at pendant coordinates (u right, v up, px from the centre); gold: is this metal
  float height(float u, float v, bool& gold) const {
    float r = sqrtf(u * u + v * v);
    gold = false;
    float h = 0;
    // coin rim and bead ring
    if (r > 72.0f) { gold = true; return 3.2f * sstep(72.5f, 76.5f, r); }
    if (r > 66.0f) {
      float th = atan2f(v, u), step = 6.2832f / 60.0f;
      float k = floorf(th / step + 0.5f), ba = k * step;
      float bx = 69.4f * cosf(ba), by = 69.4f * sinf(ba), dx = u - bx, dy = v - by, d2 = dx * dx + dy * dy;
      const float BR = 2.4f;
      if (d2 < BR * BR) { gold = true; return 0.9f * sqrtf(BR * BR - d2); }
    }
    // the nautilus: a log spiral r = A e^(B phi), growing 3x per whorl, aperture to the lower right
    const float B = B_, RMAX = RMAX_, TAP = TAP_;
    float pu = u - shX, pv = v - shY, pr = sqrtf(pu * pu + pv * pv);
    float th = atan2f(pv, pu);                      // -pi..pi
    float phiMax = TAP + 6.2832f * 4.0f;            // four whorls
    float A = RMAX / expf(B * phiMax);
    float guil = 0.14f * sinf(r * 6.2832f / 3.4f + 1.5f * sinf(7.0f * atan2f(v, u)));   // the enamel's engine turning
    if (pr < 0.5f) return 4.5f;
    float s = (logf(pr / A) / B - th) / 6.2832f;    // whorl coordinate: walls at integers
    float k1 = ceilf(s);
    float phiOut = th + 6.2832f * k1;               // this whorl's outer wall angle at th
    if (phiOut > phiMax + 0.26f) return guil;       // outside the shell (past the aperture or the outer wall)
    float rOut = A * expf(B * phiOut), rIn = rOut * 0.33333f, wW = rOut - rIn;
    float f = (pr - rIn) / wW;                      // 0 inner wall .. 1 outer wall
    bool outer = phiOut + 6.2832f > phiMax;         // the outermost whorl at this angle
    float lip = -0.24f * sinf(3.14159f * (f < 0 ? 0 : (f > 1 ? 1 : f)));  // the aperture's lip bulges forward
    float dOut = outer ? (rOut - pr) : 99.0f, dAp = (phiMax - lip - phiOut) * pr;
    if (dAp < 0 && outer) return guil;
    float edge = dOut < dAp ? dOut : dAp;
    float bevel = sstep(0.0f, 3.2f, edge);
    gold = edge > 0.6f;
    const float H = 5.0f;
    float dWin = pr - rIn, dWout = rOut - pr;
    float walls = 1.5f * (expf(-(dWin / 1.1f) * (dWin / 1.1f)) + (outer ? 0 : expf(-(dWout / 1.1f) * (dWout / 1.1f))));
    float detail = sstep(2.5f, 7.0f, wW);           // fade the fine work where the whorls get tiny
    const float LIVE = 1.45f, DPH = 0.43f;          // body chamber angle; chamber spacing
    float hh;
    if (phiOut > phiMax - LIVE) {                   // the body chamber: domed, with growth lines
      float sn = sinf(3.14159f * f);
      hh = H + 2.2f * sn + 0.09f * sinf((phiOut + lip) * 80.0f) * sn + walls;
    } else {                                        // chambers: curved septa over recessed floors
      float c = (phiMax - LIVE - phiOut + 0.55f * DPH * sinf(3.14159f * f)) / DPH;
      float cf = c - floorf(c), dS = (cf < 0.5f ? cf : 1.0f - cf) * DPH * pr;
      float septum = 1.4f * expf(-(dS / 0.9f) * (dS / 0.9f));
      float dW = dWin < dWout ? dWin : dWout;
      float bowl = (1.0f - expf(-(dS / 2.6f) * (dS / 2.6f))) * (1.0f - expf(-(dW / 2.6f) * (dW / 2.6f)));
      hh = H + detail * (septum - 2.6f * bowl) + walls;
    }
    if (pr < 3.5f) hh = H + 1.5f * (1.0f - pr / 3.5f);   // protoconch
    h = guil * (1.0f - bevel) + hh * bevel;
    return h;
  }

 public:   // for host/bake_relief.cpp
  // the carving in the pendant's own frame, pixel (ui, vi) at u = ui - 79.5, v = vi - 79.5: (Q4 height << 1) | gold
  void carve(int16_t* out) {
    center();
    for (int vi = 0; vi < gfx::W; vi++)
      for (int ui = 0; ui < gfx::W; ui++) {
        bool gold;
        float h = height(ui - 79.5f, vi - 79.5f, gold);
        out[vi * gfx::W + ui] = (int16_t)((int)lroundf(h * 16.0f) * 2 + (gold ? 1 : 0));
      }
  }

 private:
  // centre the shell: the bounding box of its outer wall over the last whorl
  void center() {
    {
      float A = RMAX_ / expf(B_ * (TAP_ + 6.2832f * 4.0f)), x0 = 1e9f, x1 = -1e9f, y0 = 1e9f, y1 = -1e9f;
      for (int i = 0; i <= 256; i++) {
        float ph = TAP_ + 6.2832f * 3.0f + 6.2832f * i / 256.0f, rr = A * expf(B_ * ph);
        float px = rr * cosf(ph), py = rr * sinf(ph);
        x0 = fminf(x0, px); x1 = fmaxf(x1, px); y0 = fminf(y0, py); y1 = fmaxf(y1, py);
      }
      shX = -0.5f * (x0 + x1); shY = -0.5f * (y0 + y1);
    }
  }

  void bake() {
    center();
    // 1. heights (Q4) into the normal buffer, used as scratch; the material bit into aux
    int16_t* hq = (int16_t*)nrm;
    for (int y = 0; y < gfx::W; y++)
      for (int x = 0; x < gfx::W; x++) {
        float dx = x + 0.5f - 80.0f, dy = y + 0.5f - 80.0f;
        float u = dx * rtX + dy * rtY, v = dx * upX + dy * upY;   // half-pixel steps: up and right are axis aligned
#ifdef RELIEF_TABLE
        int c = RELIEF_CARVING[(int)(v + 79.5f) * gfx::W + (int)(u + 79.5f)];
        hq[y * gfx::W + x] = (int16_t)(c >> 1);
        aux[y * gfx::W + x] = (c & 1) ? 128 : 0;
#else
        bool gold;
        float h = height(u, v, gold);
        hq[y * gfx::W + x] = (int16_t)lroundf(h * 16.0f);
        aux[y * gfx::W + x] = gold ? 128 : 0;
#endif
      }
    // the shadows' heights: 2 x 2 px cells, the cell's highest pixel (Q3 px x SH_SCALE)
    for (int j = 0; j < SW; j++)
      for (int i = 0; i < SW; i++) {
        int m = 0;
        for (int b = 0; b < 2; b++)
          for (int a = 0; a < 2; a++) { int v = hq[(2 * j + b) * gfx::W + 2 * i + a]; if (v > m) m = v; }
        int q = (int)lroundf(m / 2.0f * SH_SCALE);   // Q4 -> Q3
        hS[j * SW + i] = (uint8_t)(q > 255 ? 255 : q);
      }
    // 2. ambient occlusion: how far the pixel sits below the rings around it (r = 3 and 7 px)
    const int8_t RX[8] = {3, 2, 0, -2, -3, -2, 0, 2}, RY[8] = {0, 2, 3, 2, 0, -2, -3, -2};
    for (int y = 0; y < gfx::W; y++)
      for (int x = 0; x < gfx::W; x++) {
        int h0 = hq[y * gfx::W + x];
        float occ = 0;
        for (int ring = 0; ring < 2; ring++) {
          int sum = 0;
          for (int k = 0; k < 8; k++) {
            int xx = x + (ring ? RX[k] * 7 / 3 : RX[k]), yy = y + (ring ? RY[k] * 7 / 3 : RY[k]);
            xx = xx < 0 ? 0 : (xx > 159 ? 159 : xx); yy = yy < 0 ? 0 : (yy > 159 ? 159 : yy);
            sum += hq[yy * gfx::W + xx];
          }
          float above = (sum / 8.0f - h0) / 16.0f;   // px
          if (above > 0) occ += (ring ? 0.07f : 0.13f) * above;
        }
        float ao = 1.0f - occ; ao = ao < 0.42f ? 0.42f : ao;
        aux[y * gfx::W + x] = (uint8_t)((aux[y * gfx::W + x] & 128) | (int)lroundf(ao * 127.0f));
      }
    // 3. normals from central differences, in place (rows kept aside as they are overwritten)
    int16_t prev[gfx::W], cur[gfx::W];
    memcpy(cur, hq, sizeof cur);
    memcpy(prev, cur, sizeof prev);
    for (int y = 0; y < gfx::W; y++) {
      int16_t next[gfx::W];
      if (y < gfx::W - 1) memcpy(next, hq + (y + 1) * gfx::W, sizeof next); else memcpy(next, cur, sizeof next);
      for (int x = 0; x < gfx::W; x++) {
        int xl = x > 0 ? x - 1 : x, xr = x < gfx::W - 1 ? x + 1 : x;
        float gx = (cur[xr] - cur[xl]) / (16.0f * (xr - xl)), gy = (next[x] - prev[x]) / (16.0f * (y == 0 || y == gfx::W - 1 ? 1.0f : 2.0f));
        float nx = -gx, ny = -gy, nz = 1.0f, m = sqrtf(nx * nx + ny * ny + nz * nz);
        int ix = (int)lroundf(nx / m * 127.0f), iy = (int)lroundf(ny / m * 127.0f);
        nrm[y * gfx::W + x] = (uint16_t)((uint8_t)(int8_t)ix | ((uint16_t)(uint8_t)(int8_t)iy << 8));
      }
      memcpy(prev, cur, sizeof prev);
      memcpy(cur, next, sizeof cur);
    }
  }
};
