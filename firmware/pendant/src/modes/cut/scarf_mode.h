// Mode "scarf": a silk scarf pinned by one corner at the cord end (design notes, batch 3, section 26). It
// hangs on the diagonal; a sway swings it and sends folds rolling down; a slow breeze in z lifts one soft wave every
// ~6 s; a shake makes it flutter and settle.
//
// Technique: position-based cloth, 14 x 14 particles in 3-D (Q12 px, z toward the viewer), Verlet integration with
// air drag, distance constraints on edges and diagonals plus soft bend constraints, 4 Gauss-Seidel passes. The
// constraint is Jakobsen's linearised form (delta * (L^2 - d^2) / 4L^2): no square roots, no divides. One corner is
// pinned near the up rim; a soft pull in the screen plane toward the kerchief's hanging shape (on its diagonal,
// gathered a little across so the silk buckles into folds) swings as a damped pendulum toward down, and the swing
// billows the silk in z. Drawn as 338 triangles, back to front (an
// insertion sort on depth that stays nearly sorted), each scan-filled with interpolated normals (renormalised by a
// table) and texture coordinates: a narrow Blinn sheen (light at 10-11 o'clock) that runs along the folds, a darker
// reverse where the cloth turns over, a thin brighter hem, and a printed foulard (a diamond grid with a dot per
// diamond, deep on bright) that bends with the folds. One integer divide per vertex (normals) and per triangle
// (gradients); none per pixel. Memory: ~21 KB, one block.
#pragma once
#include <math.h>
#include <string.h>
#include "../mode.h"
#include "../gfx.h"

class ScarfMode : public anim::Mode {
 public:
  ScarfMode() {
    for (int i = 0; i < PK_N; i++) {
      int c5 = i >> 3, c6 = i >> 2;
      if (c5 > 31) c5 = 31;
      if (c6 > 63) c6 = 63;
      pkR[i] = sw((uint16_t)(c5 << 11)); pkG[i] = sw((uint16_t)(c6 << 5)); pkB[i] = sw((uint16_t)c5);
    }
    // constraints: structural, shear, bend
    nc = 0;
    for (int j = 0; j < N; j++)
      for (int i = 0; i < N; i++) {
        int p = j * N + i;
        if (i + 1 < N) addCon(p, p + 1, 0);
        if (j + 1 < N) addCon(p, p + N, 0);
        if (i + 1 < N && j + 1 < N) { addCon(p, p + N + 1, 1); addCon(p + 1, p + N, 1); }
        if (i + 2 < N) addCon(p, p + 2, 2);
        if (j + 2 < N) addCon(p, p + 2 * N, 2);
      }
    const float len[3] = {SP, SP * 1.41421356f, SP * 2.0f};
    for (int t = 0; t < 3; t++) {
      double L2 = (double)len[t] * len[t] * 16777216.0;   // Q24 px^2
      cL2[t] = (int64_t)L2;
      cInv[t] = (int64_t)(281474976710656.0 / (4.0 * L2));   // 2^48 / 4L^2
    }
    for (int q = 0; q < 1024; q++) rsT[q] = (uint16_t)(256.0f / sqrtf((q < 24 ? 24 : q) / 1024.0f));   // q: |n|^2, Q10
    for (int c = 0; c < 257; c++) {
      float x = c / 256.0f;
      specT[c] = (uint8_t)(255.0f * powf(x, 28.0f));
      softT[c] = (uint8_t)(255.0f * powf(x, 5.0f));
      rimT[c] = (uint8_t)(150.0f * powf(x, 3.0f));
    }
    // the foulard: a line by distance to the grid (Q12 frac / 16), a dot by distance^2 to the diamond's centre
    for (int d = 0; d < 129; d++) lineT[d] = (uint8_t)(255.0f * (1.0f - smooth(0.045f, 0.085f, d / 256.0f)));
    for (int d = 0; d < 256; d++) dotT[d] = (uint8_t)(255.0f * (1.0f - smooth(0.010f, 0.022f, d / 4096.0f)));
  }
  const char* name() const override { return "scarf"; }

  void setup(const anim::Setup& s) override {
    dome.setup(s.upX, s.upY, s.rtX, s.rtY);
    restX = (float)-s.upX; restY = (float)-s.upY;
    upX = s.upX; upY = s.upY;
    // the light at 10-11 o'clock in the pendant's frame, toward the viewer; Blinn half-vector with the view (0,0,1)
    float lx = -0.42f * s.rtX + 0.55f * s.upX, ly = -0.42f * s.rtY + 0.55f * s.upY, lz = 0.72f;
    float lm = sqrtf(lx * lx + ly * ly + lz * lz); lx /= lm; ly /= lm; lz /= lm;
    float hx = lx, hy = ly, hz = lz + 1.0f, hm = sqrtf(hx * hx + hy * hy + hz * hz);
    Lx = (int)(lx * 16384); Ly = (int)(ly * 16384); Lz = (int)(lz * 16384);
    Hx = (int)(hx / hm * 16384); Hy = (int)(hy / hm * 16384); Hz = (int)(hz / hm * 16384);
    buildColours(s.colorway);
    // the kerchief's hanging shape in the pendant's frame: pinned by one corner near the up rim, hanging on its
    // diagonal, gathered a little across so the silk buckles into folds rather than lying flat
    for (int j = 0; j < N; j++)
      for (int i = 0; i < N; i++) {
        int p = j * N + i;
        shA[p] = (int32_t)((i - j) * SP * 0.70711f * ACR * 4096); shB[p] = (int32_t)((i + j) * SP * 0.70711f * 0.97f * 4096);
      }
    rtX = s.rtX; rtY = s.rtY;
    pinX[0] = (int32_t)(PIN * upX * 4096); pinY[0] = (int32_t)(PIN * upY * 4096);
    pinX[1] = pinX[0]; pinY[1] = pinY[0];
    if (!started) {
      float m = sqrtf(s.downX * s.downX + s.downY * s.downY);
      gdx = m > 0.3f ? s.downX / m : restX; gdy = m > 0.3f ? s.downY / m : restY;
      swA = atan2f(restX * gdy - restY * gdx, gdx * restX + gdy * restY); swV = 0;
      float c = cosf(swA), sn = sinf(swA);
      float e1x = c * rtX - sn * rtY, e1y = sn * rtX + c * rtY, e2x = c * restX - sn * restY, e2y = sn * restX + c * restY;
      for (int j = 0; j < N; j++)
        for (int i = 0; i < N; i++) {
          int p = j * N + i;
          float a = shA[p] / 4096.0f, b = shB[p] / 4096.0f;
          float x = pinX[0] / 4096.0f + a * e1x + b * e2x, y = pinY[0] / 4096.0f + a * e1y + b * e2y;
          float z = 5.0f * sinf((i - j) * 0.9f) * fminf(1.0f, (i + j) / 6.0f);
          X[p] = OX[p] = (int32_t)(x * 4096); Y[p] = OY[p] = (int32_t)(y * 4096); Z[p] = OZ[p] = (int32_t)(z * 4096);
        }
      for (int t = 0; t < NT; t++) order[t] = (uint16_t)t;
      for (int k = 0; k < 170; k++) physics(1.0f / 24.0f, gdx, gdy, 0.0f);   // hang it before the first frame
      tsec = 0;
      started = true;
    }
    frame();
  }

  void step(const anim::Input& in) override {
    float dt = in.dt > 0.08f ? 0.08f : (in.dt < 0.01f ? 0.01f : in.dt);
    float m = sqrtf(in.gx * in.gx + in.gy * in.gy), wgt = smooth(0.25f, 0.6f, m);
    float ndx = m > 1e-3f ? in.gx / m : restX, ndy = m > 1e-3f ? in.gy / m : restY;
    ndx = restX + (ndx - restX) * wgt; ndy = restY + (ndy - restY) * wgt;
    float nm = sqrtf(ndx * ndx + ndy * ndy); if (nm < 1e-3f) { ndx = restX; ndy = restY; nm = 1; }
    ndx /= nm; ndy /= nm;
    // a big tilt is eased past 40 degrees, so the silk swings out but stays in view
    float ca = ndx * restX + ndy * restY, sa = restX * ndy - restY * ndx, an = atan2f(sa, ca), aa = fabsf(an);
    if (aa > 0.45f) an = (an > 0 ? 1.0f : -1.0f) * (0.45f + (aa - 0.45f) * 0.3f);
    gdx = restX * cosf(an) - restY * sinf(an); gdy = restX * sinf(an) + restY * cosf(an);
    float sh = in.shake > 0.15f ? in.shake - 0.15f : 0.0f;
    flut = flut * expf(-dt / 0.7f);
    if (sh > flut) flut = sh > 1.2f ? 1.2f : sh;
    physics(dt, gdx, gdy, flut);
    frame();
  }

  void draw(uint16_t* fb) override {
    const gfx::RoundMask& msk = gfx::mask();
    for (int y = 0; y < gfx::W; y++) {   // the field: the deep, darkened, under the dome
      uint16_t* o = fb + y * gfx::W;
      int L = msk.L[y], R = msk.R[y];
      if (L > R) { memset(o, 0, gfx::W * 2); continue; }
      for (int x = 0; x < L; x++) o[x] = 0;
      for (int x = R + 1; x < gfx::W; x++) o[x] = 0;
      int rx = 2 * L - 159, ry = 2 * y - 159, hy = dome.hly[y] * 26;
      const uint8_t* bay = gfx::BAYER[y & 3];
      for (int x = L; x <= R; x++, rx += 2) {
        int q = (rx * rx + ry * ry) >> 4; if (q > 1600) q = 1600;
        int hl = (dome.hlx[x] * hy) >> 16, s = dome.vig[q];
        int r = ((bgR * s) >> 8) + hl, g = ((bgG * s) >> 8) + hl, b = ((bgB * s) >> 8) + hl;
        int d = bay[x & 3], d1 = d >> 1;
        o[x] = pkR[r + d1] | pkG[g + (d >> 2)] | pkB[b + d1];
      }
    }
    for (int k = 0; k < NT; k++) tri(fb, order[k]);
  }

 private:
  static const int N = 14, NP = N * N, NT = 2 * (N - 1) * (N - 1), NCMAX = 1100, PK_N = 480;
  static constexpr float SP = 6.9f;     // px between neighbouring particles (the kerchief is 90 px a side)
  static constexpr float PIN = 62.0f;   // the pin: px from the centre toward up
  static constexpr float ACR = 0.80f;   // the hanging shape is gathered to this across (about 100 px wide)
  static constexpr float G = 240.0f;    // px/s^2: the silk sags within its hanging shape
  static constexpr float BILLOW = 420.0f;   // px/s^2 in z per rad/s of swing
  static constexpr float BREEZE = 70.0f, FLUTTER = 900.0f;   // px/s^2 in z

  int32_t X[NP], Y[NP], Z[NP], OX[NP], OY[NP], OZ[NP];   // Q12 px from the screen centre
  int16_t NXv[NP], NYv[NP], NZv[NP];                     // vertex normals, Q14
  int16_t SX[NP], SY[NP];                                // screen, Q4 px
  uint8_t ca[NCMAX], cb[NCMAX], ct[NCMAX];
  int nc = 0;
  int64_t cL2[3], cInv[3];
  uint16_t order[NT];
  int32_t depth[NT];
  int32_t pinX[2], pinY[2];
  uint16_t rsT[1024];
  uint8_t specT[257], softT[257], rimT[257], lineT[129], dotT[256];
  uint16_t pkR[PK_N], pkG[PK_N], pkB[PK_N];
  // colours: the silk's ground and print, front and back; the sheen; the hem; the field
  int gR, gG, gB, pR, pG, pB, kR, kG, kB, hR, hG, hB, bgR, bgG, bgB;
  int Lx, Ly, Lz, Hx, Hy, Hz;
  gfx::Dome dome;

  float restX = 0, restY = 1, gdx = 0, gdy = 1, tsec = 0, flut = 0;
  int upX = 0, upY = -1, rtX = 1, rtY = 0;
  int32_t shA[NP], shB[NP];   // the hanging shape: across and down from the pin (Q12 px)
  float swA = 0, swV = 0;     // the swing: the shape's angle from the rest's down, and its rate
  bool started = false;

  static uint16_t sw(uint16_t c) { return (uint16_t)((c >> 8) | (c << 8)); }
  static float smooth(float e0, float e1, float x) { float t = (x - e0) / (e1 - e0); t = t < 0 ? 0 : (t > 1 ? 1 : t); return t * t * (3 - 2 * t); }
  void addCon(int a, int b, int t) { if (nc < NCMAX) { ca[nc] = (uint8_t)a; cb[nc] = (uint8_t)b; ct[nc] = (uint8_t)t; nc++; } }
  static const int P2 = 0;   // one pin only: the hanging shape's pull keeps it from spinning
  static inline bool pinned(int p) { return p == 0 || p == P2; }

  void physics(float dt, float dx, float dy, float fl) {
    tsec += dt;
    const float dt2 = dt * dt * 4096.0f;
    const int gx = (int)(G * dx * dt2), gy = (int)(G * dy * dt2);
    // the swing: the hanging shape follows down as a lightly damped pendulum (~2.4 s)
    float th = atan2f(restX * dy - restY * dx, dx * restX + dy * restY);
    const float w = 6.2831853f / 2.0f, zt = 0.42f;
    swV += (w * w * (th - swA) - 2 * zt * w * swV) * dt; swA += swV * dt;
    if (swA > 0.8f) { swA = 0.8f; if (swV > 0) swV = 0; } else if (swA < -0.8f) { swA = -0.8f; if (swV < 0) swV = 0; }
    float c = cosf(swA), sn = sinf(swA);
    const int e1x = (int)((c * rtX - sn * rtY) * 16384), e1y = (int)((sn * rtX + c * rtY) * 16384);
    const int e2x = (int)((c * restX - sn * restY) * 16384), e2y = (int)((sn * restX + c * restY) * 16384);
    const int bil = (int)(BILLOW * swV * dt2);   // the swing billows the silk, one side forward, the other back
    // the breeze: one soft wave in z every ~6 s, travelling from the pin down the silk
    int bz[2 * N];
    for (int k = 0; k < 2 * N; k++)
      bz[k] = (int)(BREEZE * dt2 * (0.6f * sinf(tsec * 1.047f - k * 0.30f) + 0.4f * sinf(tsec * 0.61f - k * 0.21f + 1.0f)));
    const int fq = (int)(FLUTTER * fl * dt2);
    const uint16_t fph = (uint16_t)(int)(tsec * 9.0f * 10430.0f);
    for (int j = 0; j < N; j++)
      for (int i = 0; i < N; i++) {
        int p = j * N + i;
        if (pinned(p)) continue;
        int vx = ((X[p] - OX[p]) * 226) >> 8, vy = ((Y[p] - OY[p]) * 226) >> 8, vz = ((Z[p] - OZ[p]) * 226) >> 8;
        OX[p] = X[p]; OY[p] = Y[p]; OZ[p] = Z[p];
        int az = bz[i + j] * (i + j) / (2 * N - 2) + bil * (i - j) * (i + j) / 338;
        // a soft pull in the screen plane toward the hanging shape, swung to the pendulum's angle
        int tx = pinX[0] + (int)(((int64_t)shA[p] * e1x + (int64_t)shB[p] * e2x) >> 14);
        int ty = pinY[0] + (int)(((int64_t)shA[p] * e1y + (int64_t)shB[p] * e2y) >> 14);
        vx += ((tx - X[p]) * 18) >> 8; vy += ((ty - Y[p]) * 18) >> 8;
        if (fq) {
          int s1 = gfx::isin((uint16_t)(fph + p * 40503)), s2 = gfx::icos((uint16_t)(fph * 2 + p * 21011));
          az += (s1 * fq) >> 14;
          vx += (s2 * (fq >> 3)) >> 14; vy += (s1 * (fq >> 3)) >> 14;
        }
        X[p] += vx + gx; Y[p] += vy + gy; Z[p] += vz + az;
      }
    for (int it = 0; it < 4; it++) {
      for (int k = 0; k < nc; k++) {
        int a = ca[k], b = cb[k], t = ct[k];
        int32_t ddx = X[b] - X[a], ddy = Y[b] - Y[a], ddz = Z[b] - Z[a];
        int64_t d2 = (int64_t)ddx * ddx + (int64_t)ddy * ddy + (int64_t)ddz * ddz;
        int64_t f = ((cL2[t] - d2) * cInv[t]) >> 32;   // Q16
        if (f > 16384) f = 16384; else if (f < -16384) f = -16384;
        if (t == 2) f = (f * 70) >> 8;   // soft bending
        int32_t cx = (int32_t)((ddx * f) >> 16), cy = (int32_t)((ddy * f) >> 16), cz = (int32_t)((ddz * f) >> 16);
        bool pa = pinned(a), pb = pinned(b);
        if (!pa && !pb) { X[a] -= cx; Y[a] -= cy; Z[a] -= cz; X[b] += cx; Y[b] += cy; Z[b] += cz; }
        else if (!pb) { X[b] += 2 * cx; Y[b] += 2 * cy; Z[b] += 2 * cz; }
        else if (!pa) { X[a] -= 2 * cx; Y[a] -= 2 * cy; Z[a] -= 2 * cz; }
      }
      X[0] = pinX[0]; Y[0] = pinY[0]; Z[0] = 0; X[P2] = pinX[1]; Y[P2] = pinY[1]; Z[P2] = 0;
    }
    OX[0] = X[0]; OY[0] = Y[0]; OZ[0] = 0; OX[P2] = X[P2]; OY[P2] = Y[P2]; OZ[P2] = 0;
  }

  // vertex normals, the screen projection and the back-to-front order
  void frame() {
    for (int j = 0; j < N; j++)
      for (int i = 0; i < N; i++) {
        int p = j * N + i;
        int pa = j * N + (i + 1 < N ? i + 1 : i), pb = j * N + (i > 0 ? i - 1 : i);
        int pc = (j + 1 < N ? j + 1 : j) * N + i, pd = (j > 0 ? j - 1 : j) * N + i;
        int ux = (X[pa] - X[pb]) >> 9, uy = (Y[pa] - Y[pb]) >> 9, uz = (Z[pa] - Z[pb]) >> 9;   // Q3 px
        int vx = (X[pc] - X[pd]) >> 9, vy = (Y[pc] - Y[pd]) >> 9, vz = (Z[pc] - Z[pd]) >> 9;
        int nx = uy * vz - uz * vy, ny = uz * vx - ux * vz, nz = ux * vy - uy * vx;
        uint32_t l2 = (uint32_t)(nx * nx) + (uint32_t)(ny * ny) + (uint32_t)(nz * nz);
        int len = (int)gfx::isqrt(l2);
        if (len < 1) { NXv[p] = 0; NYv[p] = 0; NZv[p] = 16384; }
        else { int inv = (1 << 28) / len; NXv[p] = (int16_t)((nx * inv) >> 14); NYv[p] = (int16_t)((ny * inv) >> 14); NZv[p] = (int16_t)((nz * inv) >> 14); }
        SX[p] = (int16_t)((X[p] >> 8) + 80 * 16); SY[p] = (int16_t)((Y[p] >> 8) + 80 * 16);
      }
    for (int t = 0; t < NT; t++) {
      int a, b, c; triV(t, a, b, c);
      depth[t] = (Z[a] >> 4) + (Z[b] >> 4) + (Z[c] >> 4);
    }
    for (int k = 1; k < NT; k++) {   // insertion sort: nearly sorted from the last frame
      uint16_t t = order[k]; int32_t d = depth[t]; int m = k - 1;
      while (m >= 0 && depth[order[m]] > d) { order[m + 1] = order[m]; m--; }
      order[m + 1] = t;
    }
  }

  static inline void triV(int t, int& a, int& b, int& c) {
    int q = t >> 1, i = q % (N - 1), j = q / (N - 1), p = j * N + i;
    if (t & 1) { a = p; b = p + N + 1; c = p + N; } else { a = p; b = p + 1; c = p + N + 1; }
  }

  // one triangle, scan-filled with interpolated normal and texture coordinates, shaded per pixel
  void tri(uint16_t* fb, int t) {
    int v[3]; triV(t, v[0], v[1], v[2]);
    int x0 = SX[v[0]], y0 = SY[v[0]], x1 = SX[v[1]], y1 = SY[v[1]], x2 = SX[v[2]], y2 = SY[v[2]];
    int area = (x1 - x0) * (y2 - y0) - (x2 - x0) * (y1 - y0);
    if (area < 0) { int tv = v[1]; v[1] = v[2]; v[2] = tv; tv = x1; x1 = x2; x2 = tv; tv = y1; y1 = y2; y2 = tv; area = -area; }
    if (area < 6) return;
    int bx0 = (imin(x0, imin(x1, x2))) >> 4, bx1 = (imax(x0, imax(x1, x2))) >> 4;
    int by0 = (imin(y0, imin(y1, y2))) >> 4, by1 = (imax(y0, imax(y1, y2))) >> 4;
    if (by0 < 0) by0 = 0; if (by1 > 159) by1 = 159;
    if (bx0 < 0) bx0 = 0; if (bx1 > 159) bx1 = 159;
    if (bx0 > bx1 || by0 > by1) return;
    const int inv = (1 << 30) / area;
    // attributes: normal x, y, z (Q14), texture u, v (Q12)
    int A0[5], dX[5], dY[5];
    {
      int at[3][5];
      for (int k = 0; k < 3; k++) {
        int p = v[k], i = p % N, j = p / N;
        at[k][0] = NXv[p]; at[k][1] = NYv[p]; at[k][2] = NZv[p]; at[k][3] = i * 4096 / (N - 1); at[k][4] = j * 4096 / (N - 1);
      }
      bool flat = false;
      for (int a = 0; a < 5 && !flat; a++) {
        int d1 = at[1][a] - at[0][a], d2 = at[2][a] - at[0][a];
        int64_t nx = (int64_t)d1 * (y2 - y0) - (int64_t)d2 * (y1 - y0);
        int64_t ny = (int64_t)d2 * (x1 - x0) - (int64_t)d1 * (x2 - x0);
        int64_t gx = (nx * inv) >> 18, gy = (ny * inv) >> 18;   // x256 per pixel
        if (gx > (1 << 23) || gx < -(1 << 23) || gy > (1 << 23) || gy < -(1 << 23)) { flat = true; break; }
        dX[a] = (int)gx; dY[a] = (int)gy;
        int64_t ex = bx0 * 16 + 8 - x0, ey = by0 * 16 + 8 - y0;
        A0[a] = (int)((int64_t)at[0][a] * 256 + ((gx * ex + gy * ey) >> 4));
      }
      if (flat)   // an edge-on sliver: its gradients would overflow, so shade it flat
        for (int a = 0; a < 5; a++) { dX[a] = dY[a] = 0; A0[a] = (at[0][a] + at[1][a] + at[2][a]) * 85; }
    }
    const gfx::RoundMask& msk = gfx::mask();
    int px0 = bx0 * 16 + 8, py0 = by0 * 16 + 8;
    int w0r = (x2 - x1) * (py0 - y1) - (y2 - y1) * (px0 - x1);
    int w1r = (x0 - x2) * (py0 - y2) - (y0 - y2) * (px0 - x2);
    int w2r = (x1 - x0) * (py0 - y0) - (y1 - y0) * (px0 - x0);
    const int w0x = -(y2 - y1) * 16, w1x = -(y0 - y2) * 16, w2x = -(y1 - y0) * 16;
    const int w0y = (x2 - x1) * 16, w1y = (x0 - x2) * 16, w2y = (x1 - x0) * 16;
    for (int y = by0; y <= by1; y++, w0r += w0y, w1r += w1y, w2r += w2y) {
      int L = msk.L[y], R = msk.R[y];
      int w0 = w0r, w1 = w1r, w2 = w2r;
      int k = y - by0;
      int a0 = A0[0] + dY[0] * k, a1 = A0[1] + dY[1] * k, a2 = A0[2] + dY[2] * k, a3 = A0[3] + dY[3] * k, a4 = A0[4] + dY[4] * k;
      uint16_t* o = fb + y * gfx::W;
      const uint8_t* bay = gfx::BAYER[y & 3];
      int ry = 2 * y - 159, hy = dome.hly[y] * 26;
      for (int x = bx0; x <= bx1; x++, w0 += w0x, w1 += w1x, w2 += w2x, a0 += dX[0], a1 += dX[1], a2 += dX[2], a3 += dX[3], a4 += dX[4]) {
        if ((w0 | w1 | w2) < 0 || x < L || x > R) continue;
        shade(o, x, y, a0 >> 8, a1 >> 8, a2 >> 8, a3 >> 8, a4 >> 8, ry, hy, bay);
      }
    }
  }

  inline void shade(uint16_t* o, int x, int y, int nx, int ny, int nz, int u, int v, int ry, int hy, const uint8_t* bay) {
    (void)y;
    // renormalise the interpolated normal; the side we see is the one the normal faces
    int q = (nx * nx + ny * ny + nz * nz) >> 18;   // Q10 of 1.0
    int rs = rsT[q > 1023 ? 1023 : q];             // Q8 of 1/|n|
    bool back = nz < 0;
    int ndl = (nx * Lx + ny * Ly + nz * Lz) >> 14, ndh = (nx * Hx + ny * Hy + nz * Hz) >> 14;
    if (back) { ndl = -ndl; ndh = -ndh; }
    ndl = (ndl * rs) >> 8; ndh = (ndh * rs) >> 8;   // Q14
    int dif = ndl < 0 ? 0 : (ndl >> 6); if (dif > 256) dif = 256;
    int hc = ndh < 0 ? 0 : (ndh >> 6); if (hc > 256) hc = 256;
    int sp = specT[hc], so = softT[hc];
    // silk glows where it turns away from the eye (the folds' edges and creases), never goes dead dark there
    int az = ((nz < 0 ? -nz : nz) * rs) >> 8; az >>= 6; if (az > 256) az = 256;
    int rim = rimT[256 - az];
    // the print: diamonds (lines along u + v and u - v), a dot in each diamond, a thin hem at the edges
    int A = (u + v) * 6, B = (u - v) * 6 + (1 << 20);   // Q12, six diamonds a side
    int fa = A & 4095, fb2 = B & 4095;
    int da = fa < 2048 ? fa : 4096 - fa, db = fb2 < 2048 ? fb2 : 4096 - fb2;
    int ink = lineT[da >> 4 > 128 ? 128 : da >> 4];
    int ib = lineT[db >> 4 > 128 ? 128 : db >> 4]; if (ib > ink) ink = ib;
    int ca2 = da - 2048, cb2 = db - 2048;
    int dd = (ca2 * ca2 + cb2 * cb2) >> 12;
    if (dd < 256 && dotT[dd] > ink) ink = dotT[dd];
    int hem = 0;
    {
      int e = u < 4096 - u ? u : 4096 - u, f = v < 4096 - v ? v : 4096 - v; if (f < e) e = f;
      if (e < 90) hem = 255 - e * 2;
    }
    int r = gR + (((pR - gR) * ink) >> 8), g = gG + (((pG - gG) * ink) >> 8), b = gB + (((pB - gB) * ink) >> 8);
    if (hem > 0) { r += ((hR - r) * hem) >> 8; g += ((hG - g) * hem) >> 8; b += ((hB - b) * hem) >> 8; }
    int lt = 60 + ((dif * 230) >> 8);   // ambient + diffuse, Q8
    int sh = sp + (so >> 2) + rim;
    if (back) {   // the reverse: darker, lit a little through the silk, so a turned fold never reads as a hole
      int tr = ndl < 0 ? -ndl : ndl; tr >>= 6; if (tr > 256) tr = 256;
      lt = 95 + ((lt * 110) >> 8) + ((tr * 90) >> 8); sh >>= 2;
    }
    r = ((r * lt) >> 8) + ((kR * sh) >> 8); g = ((g * lt) >> 8) + ((kG * sh) >> 8); b = ((b * lt) >> 8) + ((kB * sh) >> 8);
    int rx = 2 * x - 159, qq = (rx * rx + ry * ry) >> 4; if (qq > 1600) qq = 1600;
    int hl = (dome.hlx[x] * hy) >> 16, s = dome.vig[qq];
    r = ((r * s) >> 8) + hl; g = ((g * s) >> 8) + hl; b = ((b * s) >> 8) + hl;
    if (r > 460) r = 460; if (g > 460) g = 460; if (b > 460) b = 460;
    int d = bay[x & 3], d1 = d >> 1;
    o[x] = pkR[r + d1] | pkG[g + (d >> 2)] | pkB[b + d1];
  }

  static inline int imin(int a, int b) { return a < b ? a : b; }
  static inline int imax(int a, int b) { return a > b ? a : b; }

  static int to8(float v) { int i = (int)(v * 255.0f + 0.5f); return i < 0 ? 0 : (i > 255 ? 255 : i); }
  void buildColours(int cwi) {
    const gfx::Colorway& cw = gfx::colorway(cwi);
    const float* F = cw.field; const float* D = cw.deep; const float* B = cw.bright;
    float g[3], p[3], k[3], h[3], bg[3];
    for (int c = 0; c < 3; c++) {
      g[c] = D[c] + (B[c] - D[c]) * 0.62f;          // the silk's ground
      p[c] = D[c] * 0.85f + F[c] * 0.15f;            // the print
      k[c] = B[c] * 0.55f + 0.35f;                    // the sheen: bright toward white
      h[c] = B[c] + (1.0f - B[c]) * 0.15f;            // the hem
      bg[c] = (D[c] * 0.30f + F[c] * 0.55f);          // the field: the deep, darkened
    }
    gR = to8(g[0]); gG = to8(g[1]); gB = to8(g[2]); pR = to8(p[0]); pG = to8(p[1]); pB = to8(p[2]);
    kR = to8(k[0]); kG = to8(k[1]); kB = to8(k[2]); hR = to8(h[0]); hG = to8(h[1]); hB = to8(h[2]);
    bgR = to8(bg[0]); bgG = to8(bg[1]); bgB = to8(bg[2]);
  }
};
