// Mode "coral": Coral (reaction-diffusion), a living coral pattern grows across the stone and leans into the current
// the wearer makes (design notes, batch 2, section 9).
//
// Technique: Gray-Scott on an 80 x 80 grid (2 x 2 px cells) inside the circle, U and V in Q15, double-buffered,
// Karl Sims' form with half his diffusion (0.5 / 0.25, for a finer labyrinth; a 9-point Laplacian, dt 1), 3
// iterations a frame (8 during the first two seconds, so it opens on a grown labyrinth) in the coral / worm regime
// around F 0.0545, k 0.062. The feed drifts slowly in space and time (two travelling waves, one along rows and one
// along columns), so it never freezes. A tilt away from hanging straight carries the pattern downhill: once a frame
// the whole field shifts by a sub-cell amount (bilinear), up to ~6 px/s at a full lean. A shake seeds a few new
// spots. The rim is zero-flux (the dry cells beside the water copy it).
//
// Look: V is a height, embossed by a light from "up" (it swings with every lean, so a small lean shows at once):
// per cell, V's ramp (the deep water to the bright coral) plus the slope toward the light, upsampled 2x and run
// through the colorway's ramp under the dome.
// Memory: ~66 KB, one block (four 12.8 KB grids, the rim mask, the display grid, tables).
#pragma once
#include <math.h>
#include <string.h>
#include "../mode.h"
#include "../gfx.h"

class CoralMode : public anim::Mode {
 public:
  CoralMode() {
    for (int i = 0; i < PK_N; i++) {
      int c5 = i >> 3, c6 = i >> 2;
      if (c5 > 31) c5 = 31;
      if (c6 > 63) c6 = 63;
      pkR[i] = swap16((uint16_t)(c5 << 11)); pkG[i] = swap16((uint16_t)(c6 << 5)); pkB[i] = swap16((uint16_t)c5);
    }
    for (int j = 0; j < G; j++)
      for (int i = 0; i < G; i++) {
        float x = i + 0.5f - G / 2, y = j + 0.5f - G / 2;
        wet[j * G + i] = (i > 0 && j > 0 && i < G - 1 && j < G - 1 && x * x + y * y < 38.5f * 38.5f) ? 1 : 0;
      }
    for (int j = 1; j < G - 1; j++)   // ghosts: dry cells beside the water copy the water cell toward the centre
      for (int i = 1; i < G - 1; i++) {
        int c = j * G + i;
        if (wet[c] || ng >= GH) continue;
        int best = -1;
        float bd = 1e9f;
        for (int dj = -1; dj <= 1; dj++)
          for (int di = -1; di <= 1; di++) {
            int n = c + dj * G + di;
            if (!wet[n]) continue;
            float x = i + di + 0.5f - G / 2, y = j + dj + 0.5f - G / 2, d = x * x + y * y;
            if (d < bd) { bd = d; best = n; }
          }
        if (best >= 0) { ghost[ng] = (uint16_t)c; gsrc[ng] = (uint16_t)best; ng++; }
      }
  }
  const char* name() const override { return "coral"; }

  void setup(const anim::Setup& s) override {
    dome.setup(s.upX, s.upY, s.rtX, s.rtY);
    restX = (float)-s.upX; restY = (float)-s.upY;
    buildColours(s.colorway);
    if (!started) {
      started = true;
      seed(s.downX, s.downY);
    }
  }

  void step(const anim::Input& in) override {
    float dt = in.dt > 0.1f ? 0.1f : (in.dt < 0 ? 0 : in.dt);
    tsec += dt;
    float m = sqrtf(in.gx * in.gx + in.gy * in.gy);
    if (m > 0.3f) { ux = -in.gx / m; uy = -in.gy / m; }   // the light comes from up
    feed();
    int n = tsec < 2.0f ? 8 : ITERS;
    for (int k = 0; k < n; k++) iterate();
    // the current: the tilt away from hanging straight carries the pattern downhill
    float tx = in.gx - restX, ty = in.gy - restY, tm = sqrtf(tx * tx + ty * ty);
    if (tm > 0.6f) { tx *= 0.6f / tm; ty *= 0.6f / tm; }
    float sx = tx * DRIFT * dt / 2.0f, sy = ty * DRIFT * dt / 2.0f;   // cells this frame
    if (fabsf(sx) + fabsf(sy) > 0.002f) shift(sx, sy);
    if (in.shake > 0.3f && rnd() < in.shake * 0.5f) spot(4.0f + rnd() * (G - 8), 4.0f + rnd() * (G - 8), 2.5f);
    display();
  }

  void draw(uint16_t* fb) override {
    const gfx::RoundMask& m = gfx::mask();
    uint16_t row[G + 1];
    for (int y = 0; y < gfx::W; y++) {
      uint16_t* o = fb + y * gfx::W;
      int L = m.L[y], R = m.R[y];
      if (L > R) { memset(o, 0, gfx::W * 2); continue; }
      for (int x = 0; x < L; x++) o[x] = 0;
      for (int x = R + 1; x < gfx::W; x++) o[x] = 0;
      int j = y >> 1;
      const uint8_t* a = disp + j * G;
      const uint8_t* b = (y & 1) && j < G - 1 ? a + G : a;
      for (int i = L >> 1; i <= (R >> 1); i++) row[i] = (uint16_t)(a[i] + b[i]);
      row[(R >> 1) + 1] = row[R >> 1];
      int rx = 2 * L - 159, ry = 2 * y - 159, q2 = rx * rx + ry * ry, hy = dome.hly[y] * 26;
      const uint8_t* bay = gfx::BAYER[y & 3];
      for (int x = L; x <= R; x++, q2 += 4 * rx + 4, rx += 2) {
        int qv = q2 >> 4; if (qv > 1600) qv = 1600;
        int i = x >> 1, v = (x & 1) ? (row[i] + row[i + 1] + 1) >> 2 : row[i] >> 1;
        int sh = dome.vig[qv], hl = (dome.hlx[x] * hy) >> 16;
        int r = ((tR[v] * sh) >> 8) + hl, g = ((tG[v] * sh) >> 8) + hl, bb = ((tB[v] * sh) >> 8) + hl;
        int d = bay[x & 3], d1 = d >> 1;
        o[x] = pkR[r + d1] | pkG[g + (d >> 2)] | pkB[bb + d1];
      }
    }
  }

 private:
  // ---- tokens ---------------------------------------------------------------------------------------------
  static constexpr int G = 80;                  // cells per side
  static constexpr int ONE = 32768;             // Q15
  static constexpr int ITERS = 3;               // Gray-Scott iterations per frame
  static constexpr float F0 = 0.0545f, K0 = 0.062f, DF = 0.0035f;   // feed, kill, the feed's drift
  static constexpr float DRIFT = 6.0f;          // px/s of current per g of tilt
  static constexpr int EMBOSS = 6;              // slope -> shade: >> this
  static constexpr int GH = 400;
  static constexpr int PK_N = 420;

  uint16_t U[G * G], V[G * G], U2[G * G], V2[G * G];
  uint8_t wet[G * G];
  uint16_t ghost[GH], gsrc[GH];                 // rim cells just outside the water, and the water cell each copies
  int ng = 0;
  uint8_t disp[G * G];                          // display value per cell
  int16_t fRow[G], fCol[G];                     // the feed's drift (Q15), per row and per column
  int16_t tR[256], tG[256], tB[256];
  uint16_t pkR[PK_N], pkG[PK_N], pkB[PK_N];
  gfx::Dome dome;
  float ux = 0, uy = -1, restX = 0, restY = 1, tsec = 0;
  uint32_t rng = 0xC0124A1Bu;
  bool started = false;

  static uint16_t swap16(uint16_t c) { return (uint16_t)((c >> 8) | (c << 8)); }
  float rnd() { rng ^= rng << 13; rng ^= rng >> 17; rng ^= rng << 5; return (rng >> 8) * (1.0f / 16777216.0f); }

  void spot(float cx, float cy, float r) {
    for (int j = (int)(cy - r) - 1; j <= (int)(cy + r) + 1; j++)
      for (int i = (int)(cx - r) - 1; i <= (int)(cx + r) + 1; i++) {
        if (i < 0 || j < 0 || i >= G || j >= G) continue;
        int c = j * G + i;
        if (!wet[c]) continue;
        float dx = i - cx, dy = j - cy;
        if (dx * dx + dy * dy > r * r) continue;
        U[c] = ONE / 2; V[c] = ONE / 4 + (uint16_t)(rnd() * ONE / 8);
      }
  }

  // noise everywhere near the pattern's steady state, plus spots: a labyrinth forms within a couple of seconds
  void seed(float dx, float dy) {
    (void)dx; (void)dy;
    for (int c = 0; c < G * G; c++) { U[c] = ONE; V[c] = 0; }
    for (int k = 0; k < 70; k++) {
      float a = rnd() * 6.2831853f, r = 36.0f * sqrtf(rnd());
      spot(G / 2 + r * cosf(a), G / 2 + r * sinf(a), 1.5f + 1.5f * rnd());
    }
    feed();
    for (int k = 0; k < 40; k++) iterate();
    display();
  }

  // the feed drifts: a travelling wave along the rows and one along the columns, each ~70 s round
  void feed() {
    uint16_t pa = (uint16_t)(tsec * 940.0f), pb = (uint16_t)(tsec * 610.0f + 20000.0f);
    for (int k = 0; k < G; k++) {
      fRow[k] = (int16_t)((DF * 0.5f * ONE * gfx::isin((uint16_t)(k * 520 + pa))) / 16384);
      fCol[k] = (int16_t)((DF * 0.5f * ONE * gfx::isin((uint16_t)(k * 410 - pb))) / 16384);
    }
  }

  // one Gray-Scott iteration, U/V -> U2/V2, then swap back by copy of pointers' contents
  MODE_HOT void iterate() {
    const int F0q = (int)(F0 * ONE), Kq = (int)(K0 * ONE);
    for (int k = 0; k < ng; k++) { U[ghost[k]] = U[gsrc[k]]; V[ghost[k]] = V[gsrc[k]]; }   // zero-flux rim
    for (int j = 1; j < G - 1; j++) {
      const int fr = F0q + fRow[j];
      for (int i = 1; i < G - 1; i++) {
        int c = j * G + i;
        if (!wet[c]) { U2[c] = U[c]; V2[c] = V[c]; continue; }
        int u = U[c], v = V[c];
        int lu = (4 * (U[c - 1] + U[c + 1] + U[c - G] + U[c + G]) + U[c - G - 1] + U[c - G + 1] + U[c + G - 1] + U[c + G + 1] - 20 * u) * 3276 >> 16;
        int lv = (4 * (V[c - 1] + V[c + 1] + V[c - G] + V[c + G]) + V[c - G - 1] + V[c - G + 1] + V[c + G - 1] + V[c + G + 1] - 20 * v) * 3276 >> 16;
        int uvv = (((u * v) >> 15) * v) >> 15;
        int f = fr + fCol[i];
        int nu = u + (lu >> 1) - uvv + ((f * (ONE - u)) >> 15);   // diffusion 0.5 / 0.25: a finer labyrinth
        int nv = v + (lv >> 2) + uvv - (((f + Kq) * v) >> 15);
        U2[c] = (uint16_t)(nu < 0 ? 0 : (nu > ONE ? ONE : nu));
        V2[c] = (uint16_t)(nv < 0 ? 0 : (nv > ONE ? ONE : nv));
      }
    }
    for (int j = 1; j < G - 1; j++) {   // copy back the interior (the border rows/columns stay U = 1, V = 0)
      memcpy(U + j * G + 1, U2 + j * G + 1, (G - 2) * 2);
      memcpy(V + j * G + 1, V2 + j * G + 1, (G - 2) * 2);
    }
  }

  // shift the whole field by (sx, sy) cells (|s| < 1): each cell samples upstream, bilinear
  void shift(float sx, float sy) {
    float ox = -sx, oy = -sy;
    int ix = (int)floorf(ox), iy = (int)floorf(oy);
    int fx = (int)((ox - ix) * 256.0f), fy = (int)((oy - iy) * 256.0f);
    int w00 = (256 - fx) * (256 - fy), w10 = fx * (256 - fy), w01 = (256 - fx) * fy, w11 = fx * fy;
    for (int j = 1; j < G - 1; j++)
      for (int i = 1; i < G - 1; i++) {
        int c = j * G + i;
        if (!wet[c]) { U2[c] = U[c]; V2[c] = V[c]; continue; }
        int si = i + ix, sj = j + iy;
        if (si < 0) si = 0; if (sj < 0) sj = 0; if (si > G - 2) si = G - 2; if (sj > G - 2) sj = G - 2;
        int s = sj * G + si;
        U2[c] = (uint16_t)((U[s] * w00 + U[s + 1] * w10 + U[s + G] * w01 + U[s + G + 1] * w11) >> 16);
        V2[c] = (uint16_t)((V[s] * w00 + V[s + 1] * w10 + V[s + G] * w01 + V[s + G + 1] * w11) >> 16);
      }
    for (int j = 1; j < G - 1; j++) {
      memcpy(U + j * G + 1, U2 + j * G + 1, (G - 2) * 2);
      memcpy(V + j * G + 1, V2 + j * G + 1, (G - 2) * 2);
    }
  }

  // per cell: V's ramp plus the slope toward the light (an emboss)
  void display() {
    const int iux = (int)(ux * 256.0f), iuy = (int)(uy * 256.0f);
    for (int j = 0; j < G; j++)
      for (int i = 0; i < G; i++) {
        int c = j * G + i;
        if (!wet[c] || i == 0 || j == 0 || i == G - 1 || j == G - 1) { disp[c] = 8; continue; }
        int v = V[c];
        int base = (v * 889) >> 16;   // 200 at V ~0.45, the coral's crest
        if (base > 210) base = 210;
        int gx = V[c + 1] - V[c - 1], gy = V[c + G] - V[c - G];
        int shade = -((gx * iux + gy * iuy) >> 8) >> EMBOSS;   // faces the light: brighter
        int val = 8 + base + shade;
        disp[c] = (uint8_t)(val < 0 ? 0 : (val > 255 ? 255 : val));
      }
  }

  static int to8(float v) { int i = (int)(v * 255.0f + 0.5f); return i < 0 ? 0 : (i > 255 ? 255 : i); }

  void buildColours(int cw) {
    const gfx::Colorway& c = gfx::colorway(cw);
    float M[3];
    for (int k = 0; k < 3; k++) M[k] = 0.5f * (c.deep[k] + c.bright[k]);
    float lum = 0.30f * M[0] + 0.59f * M[1] + 0.11f * M[2];
    for (int k = 0; k < 3; k++) { float x = lum + (M[k] - lum) * 1.35f; M[k] = x < 0 ? 0 : (x > 1 ? 1 : x); }
    for (int i = 0; i < 256; i++) {   // the deep water (field) -> deep -> the saturated middle -> bright -> pale crest
      float a = i / 255.0f, col[3];
      for (int k = 0; k < 3; k++) {
        float F = c.field[k] + 0.012f, D = c.deep[k], B = c.bright[k], x;
        if (a < 0.12f) x = F * (0.6f + 0.4f * a / 0.12f);
        else if (a < 0.40f) { float t = (a - 0.12f) / 0.28f; x = F + (D - F) * t; }
        else if (a < 0.65f) { float t = (a - 0.40f) / 0.25f; x = D + (M[k] - D) * t; }
        else if (a < 0.88f) { float t = (a - 0.65f) / 0.23f; x = M[k] + (B - M[k]) * t; }
        else { float t = (a - 0.88f) / 0.12f; x = B + (1.0f - B) * 0.5f * t; }
        col[k] = x;
      }
      tR[i] = (int16_t)to8(col[0]); tG[i] = (int16_t)to8(col[1]); tB[i] = (int16_t)to8(col[2]);
    }
  }
};
