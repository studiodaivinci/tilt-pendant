// Mode "gem": a round brilliant seen from above (design notes, batch 2, section 10). A lean rocks the stone on
// a soft spring (a little overshoot), so its facets swing through two lights, the dome's soft key at 10-11 o'clock
// and a ring light, and one facet at a time flares toward white and fades. The pavilion shows through the table as
// darker mirrored "arrows" that slide against the crown as the stone rocks (parallax). A shake jiggles it.
//
// Technique: a 3-D mesh (crown: table, 8 star, 8 kite, 16 upper-girdle facets; pavilion: 8 mains, 16 lower-girdle
// facets at its apparent depth through the table), rotated in Q14 by a matrix built from the tilt each frame. Facet
// brightness from the reflected view vector against the lights (tables), so it changes smoothly with the angle.
// Flat-shaded polygons with a scanline filler into a facet-id buffer (pavilion first, then the crown over it), thin
// anti-aliased dark lines between facets (they hide the fill's stair steps), and up to three small four-point glints on
// the brightest facets. "Fire": facets use three ramps whose bright tint is shifted a little in hue, as dispersion.
// Memory: ~64 KB, one block (the 25.6 KB id and line buffers, pack tables, ramps).
#pragma once
#include <math.h>
#include <string.h>
#include "../mode.h"
#include "../gfx.h"

class GemMode : public anim::Mode {
 public:
  GemMode() {
    for (int i = 0; i < PK_N; i++) {   // gfx::pack's arithmetic, one channel at a time
      int v = i - PK_OFF, c5 = v >> 3, c6 = v >> 2;
      c5 = c5 < 0 ? 0 : (c5 > 31 ? 31 : c5); c6 = c6 < 0 ? 0 : (c6 > 63 ? 63 : c6);
      pkR[i] = sw16((uint16_t)(c5 << 11)); pkG[i] = sw16((uint16_t)(c6 << 5)); pkB[i] = sw16((uint16_t)c5);
    }
    buildMesh();
  }
  const char* name() const override { return "gem"; }

  void setup(const anim::Setup& s) override {
    dome.setup(s.upX, s.upY, s.rtX, s.rtY);
    upX = s.upX; upY = s.upY; rtX = s.rtX; rtY = s.rtY;
    buildColors(s.colorway);
    // the key light: the dome's highlight side (10-11 o'clock in the pendant's frame), 38 degrees off the view axis
    float lx = -0.38f * rtX + 0.50f * upX, ly = -0.38f * rtY + 0.50f * upY, m = sqrtf(lx * lx + ly * ly);
    lx /= m; ly /= m;
    const float EL = 38.0f * 3.14159265f / 180.0f;
    L1x = (int)(sinf(EL) * lx * 16384.0f); L1y = (int)(sinf(EL) * ly * 16384.0f); L1z = (int)(cosf(EL) * 16384.0f);
    Lux = (int)(lx * 16384.0f); Luy = (int)(ly * 16384.0f);
    if (!started) {
      float a = 0;
      float lat = s.downX * rtX + s.downY * rtY, along = -(s.downX * upX + s.downY * upY);
      if (lat * lat + along * along > 0.04f) a = atan2f(lat, along);
      float t = TMAX * tanhf(a * GAIN / TMAX);
      ftx = tx = t * rtX; fty = ty = t * rtY; vtx = vty = 0;
      started = true;
    }
    frame();
  }

  void step(const anim::Input& in) override {
    float dt = in.dt > 0.1f ? 0.1f : (in.dt < 0 ? 0 : in.dt);
    // the target tilt: the table leans toward where down has swung (lateral), and toward down when the face tips up
    float lat = in.gx * rtX + in.gy * rtY, along = -(in.gx * upX + in.gy * upY);
    float a = (lat * lat + along * along > 0.04f) ? atan2f(lat, along) : 0.0f;
    zlp += (in.rawZ - zlp) * fminf(1.0f, dt / 0.5f);
    float tl = TMAX * tanhf(a * GAIN / TMAX), tu = TMAX * tanhf(zlp * 0.6f / TMAX);
    float gxT = tl * rtX - tu * upX, gyT = tl * rtY - tu * upY;
    float k = 1.0f - expf(-dt / 0.30f);   // tremor filter before the spring
    ftx += (gxT - ftx) * k; fty += (gyT - fty) * k;
    // the spring: ~0.8 Hz, damping ratio 0.38 (one soft overshoot)
    const float W0 = 6.2832f * 0.8f, Z = 0.38f;
    float ax = W0 * W0 * (ftx - tx) - 2.0f * Z * W0 * vtx, ay = W0 * W0 * (fty - ty) - 2.0f * Z * W0 * vty;
    if (in.shake > 0.25f) {   // a shake jiggles the stone; the spring rings it down in ~2 s
      float sk = ((in.shake > 1.2f ? 1.2f : in.shake) - 0.25f) * 10.0f;
      ax += (rnd() - 0.5f) * sk * 2.0f; ay += (rnd() - 0.5f) * sk * 2.0f;
    }
    vtx += ax * dt; vty += ay * dt;
    tx += vtx * dt; ty += vty * dt;
    float tm = sqrtf(tx * tx + ty * ty);
    if (tm > 0.45f) { tx *= 0.45f / tm; ty *= 0.45f / tm; }
    frame();
  }

  MODE_HOT void draw(uint16_t* fb) override {
    const gfx::RoundMask& m = gfx::mask();
    const uint16_t *pr = pkR + PK_OFF, *pg = pkG + PK_OFF, *pb = pkB + PK_OFF;
    for (int y = 0; y < gfx::W; y++) {
      uint16_t* o = fb + y * gfx::W;
      int L = m.L[y], R = m.R[y];
      if (L > R) { memset(o, 0, gfx::W * 2); continue; }
      for (int x = 0; x < L; x++) o[x] = 0;
      for (int x = R + 1; x < gfx::W; x++) o[x] = 0;
      const uint8_t* id = ids + y * gfx::W;
      const uint8_t* dk = dark + y * gfx::W;
      int rx = 2 * L - 159, q2 = rx * rx + (2 * y - 159) * (2 * y - 159), hy = dome.hly[y] * 26;
      const uint8_t* bay = gfx::BAYER[y & 3];
      for (int x = L; x <= R; x++, q2 += 4 * rx + 4, rx += 2) {
        const uint8_t* c = pal[id[x]];
        int k = 256 - dk[x];
        int qv = q2 >> 4, sh = (dome.vig[qv > 1600 ? 1600 : qv] * k) >> 8, hl = (dome.hlx[x] * hy) >> 16;
        int d = bay[x & 3], d1 = d >> 1;
        o[x] = pr[((c[0] * sh) >> 8) + hl + d1] | pg[((c[1] * sh) >> 8) + hl + (d >> 2)] | pb[((c[2] * sh) >> 8) + hl + d1];
      }
    }
    for (int i = 0; i < ngl; i++) glint(fb, gl[i].x, gl[i].y, gl[i].a);
  }

 private:
  static const int N = gfx::W * gfx::W;
  static const int PK_OFF = 256, PK_N = 768;
  static const int NV = 41;     // T 0-7, S 8-15, G 16-31, culet 32, lower-girdle tips 33-40
  static const int NF = 57;     // facet 0 table, 1-32 crown, 33-56 pavilion; a pixel's id is facet + 1 (0: outside)
  static const int NE_C = 64, NE_P = 32;
  static constexpr float TMAX = 0.349f;   // the tilt's soft limit, 20 degrees
  static constexpr float GAIN = 0.80f;    // stone tilt per (boosted) lean angle

  struct Poly { uint8_t n, v[4]; };
  struct Glint { int x, y, a; };

  uint8_t ids[N], dark[N];
  uint16_t pkR[PK_N], pkG[PK_N], pkB[PK_N];
  uint8_t ramp[3][256][3];
  uint8_t pal[NF + 1][3];
  uint8_t peakKey[257], peakRing[257];
  int16_t vx[NV], vy[NV], vz[NV];          // rest positions, Q12 (4096 = the girdle's radius)
  int16_t nsx[NF], nsy[NF], nsz[NF];       // shading normal per facet, Q14 (pavilion: a mirrored pseudo-normal)
  int16_t nix[NF], niy[NF], niz[NF];       // crown: the "internal" pseudo-normal (light back from the pavilion)
  Poly poly[NF];
  uint8_t edge[NE_C + NE_P][2];
  uint8_t fire[NF];
  int32_t sx[NV], sy[NV];                  // screen position this frame, Q8 px
  int bright[NF];
  Glint gl[3];
  int ngl = 0;
  gfx::Dome dome;
  int L1x = 0, L1y = 0, L1z = 16384, Lux = 0, Luy = -16384;
  int M[9];                                // rotation, Q14
  float tx = 0, ty = 0, vtx = 0, vty = 0, ftx = 0, fty = 0, zlp = 0;
  int upX = 0, upY = -1, rtX = 1, rtY = 0;
  uint32_t rng = 0x2545F491u;
  bool started = false;

  static uint16_t sw16(uint16_t c) { return (uint16_t)((c >> 8) | (c << 8)); }
  float rnd() { rng ^= rng << 13; rng ^= rng >> 17; rng ^= rng << 5; return (rng >> 8) * (1.0f / 16777216.0f); }

  // ---- the mesh (constructor: float is fine) ----------------------------------------------------------------
  void buildMesh() {
    const float RT = 0.56f, HC = 0.30f, RS = 0.76f, RL = 0.30f, PD = 0.42f;
    const float D = 0.78539816f, Q = 1.5707963f;
    float X[NV], Y[NV], Z[NV];
    float zS = HC * (1.0f - RS * cosf(D / 2)) / (1.0f - RT);   // star tips on the kites' planes
    float zL = -PD * (1.0f - RL * cosf(D / 2));                // lower-girdle tips on the mains' planes
    for (int i = 0; i < 8; i++) {
      float a = i * D - Q, b = i * D + D / 2 - Q;
      X[i] = RT * cosf(a); Y[i] = RT * sinf(a); Z[i] = HC;
      X[8 + i] = RS * cosf(b); Y[8 + i] = RS * sinf(b); Z[8 + i] = zS;
      X[33 + i] = RL * cosf(b); Y[33 + i] = RL * sinf(b); Z[33 + i] = zL;
    }
    for (int j = 0; j < 16; j++) { float a = j * D / 2 - Q; X[16 + j] = cosf(a); Y[16 + j] = sinf(a); Z[16 + j] = 0; }
    X[32] = 0; Y[32] = 0; Z[32] = -PD;
    for (int i = 0; i < NV; i++) {
      vx[i] = (int16_t)lroundf(X[i] * 4096.0f); vy[i] = (int16_t)lroundf(Y[i] * 4096.0f); vz[i] = (int16_t)lroundf(Z[i] * 4096.0f);
    }
    auto T = [](int i) { return (i & 7); };
    auto S = [](int i) { return 8 + (i & 7); };
    auto G = [](int j) { return 16 + (j & 15); };
    auto Lt = [](int i) { return 33 + (i & 7); };
    poly[0].n = 0;
    for (int i = 0; i < 8; i++) {
      poly[1 + i] = {3, {(uint8_t)T(i), (uint8_t)T(i + 1), (uint8_t)S(i), 0}};                         // star
      poly[9 + i] = {4, {(uint8_t)T(i), (uint8_t)S(i), (uint8_t)G(2 * i), (uint8_t)S(i - 1)}};          // kite
      poly[17 + 2 * i] = {3, {(uint8_t)S(i), (uint8_t)G(2 * i), (uint8_t)G(2 * i + 1), 0}};             // upper girdle
      poly[18 + 2 * i] = {3, {(uint8_t)S(i), (uint8_t)G(2 * i + 1), (uint8_t)G(2 * i + 2), 0}};
      poly[33 + i] = {4, {32, (uint8_t)Lt(i), (uint8_t)G(2 * i), (uint8_t)Lt(i - 1)}};                  // pavilion main
      poly[41 + 2 * i] = {3, {(uint8_t)Lt(i), (uint8_t)G(2 * i), (uint8_t)G(2 * i + 1), 0}};            // lower girdle
      poly[42 + 2 * i] = {3, {(uint8_t)Lt(i), (uint8_t)G(2 * i + 1), (uint8_t)G(2 * i + 2), 0}};
    }
    // normals; the pavilion's become mirrored pseudo-normals facing the viewer (the light it sends back up)
    for (int f = 0; f < NF; f++) {
      float nx, ny, nz;
      if (f == 0) { nx = 0; ny = 0; nz = 1; }
      else {
        const Poly& p = poly[f];
        float ax = X[p.v[1]] - X[p.v[0]], ay = Y[p.v[1]] - Y[p.v[0]], az = Z[p.v[1]] - Z[p.v[0]];
        float bx = X[p.v[2]] - X[p.v[0]], by = Y[p.v[2]] - Y[p.v[0]], bz = Z[p.v[2]] - Z[p.v[0]];
        nx = ay * bz - az * by; ny = az * bx - ax * bz; nz = ax * by - ay * bx;
        float m = sqrtf(nx * nx + ny * ny + nz * nz); nx /= m; ny /= m; nz /= m;
        if (nz < 0) { nx = -nx; ny = -ny; nz = -nz; }   // facing up (the pavilion's are flipped: mirrors)
      }
      float sx_ = nx, sy_ = ny, sz_ = nz, ix = 0, iy = 0, iz = 1;
      if (f >= 41) { sx_ = -1.35f * nx; sy_ = -1.35f * ny; }          // lower girdle: the opposite facet, steepened
      else if (f >= 33) { sx_ = -0.60f * nx; sy_ = -0.60f * ny; }     // mains: the darker arrows
      else { ix = -0.65f * nx; iy = -0.65f * ny; iz = nz; }           // crown: light back through it
      float ms = sqrtf(sx_ * sx_ + sy_ * sy_ + sz_ * sz_), mi = sqrtf(ix * ix + iy * iy + iz * iz);
      nsx[f] = (int16_t)lroundf(sx_ / ms * 16384.0f); nsy[f] = (int16_t)lroundf(sy_ / ms * 16384.0f); nsz[f] = (int16_t)lroundf(sz_ / ms * 16384.0f);
      nix[f] = (int16_t)lroundf(ix / mi * 16384.0f); niy[f] = (int16_t)lroundf(iy / mi * 16384.0f); niz[f] = (int16_t)lroundf(iz / mi * 16384.0f);
      fire[f] = (uint8_t)(f == 0 ? 0 : (f <= 8 ? 1 : (f <= 16 ? 0 : (f <= 32 ? 1 + (f & 1) : (f & 1) * 2))));
    }
    int e = 0;
    for (int i = 0; i < 8; i++) {
      edge[e][0] = (uint8_t)T(i); edge[e++][1] = (uint8_t)T(i + 1);
      edge[e][0] = (uint8_t)T(i); edge[e++][1] = (uint8_t)S(i);
      edge[e][0] = (uint8_t)T(i + 1); edge[e++][1] = (uint8_t)S(i);
      edge[e][0] = (uint8_t)S(i); edge[e++][1] = (uint8_t)G(2 * i);
      edge[e][0] = (uint8_t)S(i); edge[e++][1] = (uint8_t)G(2 * i + 1);
      edge[e][0] = (uint8_t)S(i); edge[e++][1] = (uint8_t)G(2 * i + 2);
    }
    for (int j = 0; j < 16; j++) { edge[e][0] = (uint8_t)G(j); edge[e++][1] = (uint8_t)G(j + 1); }
    for (int i = 0; i < 8; i++) {
      edge[e][0] = 32; edge[e++][1] = (uint8_t)Lt(i);
      edge[e][0] = (uint8_t)Lt(i); edge[e++][1] = (uint8_t)G(2 * i);
      edge[e][0] = (uint8_t)Lt(i); edge[e++][1] = (uint8_t)G(2 * i + 1);
      edge[e][0] = (uint8_t)Lt(i); edge[e++][1] = (uint8_t)G(2 * i + 2);
    }
  }

  // ---- colours (setup: float is fine) -----------------------------------------------------------------------
  static void hueRot(const float* c, float deg, float* o) {   // rotate a colour's hue about the grey axis
    float a = deg * 3.14159265f / 180.0f, cs = cosf(a), sn = sinf(a), k = (1.0f - cs) / 3.0f, s3 = sn * 0.57735f;
    float m0 = cs + k, m1 = k - s3, m2 = k + s3;
    o[0] = c[0] * m0 + c[1] * m1 + c[2] * m2;
    o[1] = c[0] * m2 + c[1] * m0 + c[2] * m1;
    o[2] = c[0] * m1 + c[1] * m2 + c[2] * m0;
    for (int i = 0; i < 3; i++) o[i] = o[i] < 0 ? 0 : (o[i] > 1 ? 1 : o[i]);
  }
  static uint8_t to8(float v) { int i = (int)(v * 255.0f + 0.5f); return (uint8_t)(i < 0 ? 0 : (i > 255 ? 255 : i)); }

  void buildColors(int cwi) {
    const gfx::Colorway& cw = gfx::colorway(cwi);
    const float HUE[3] = {0.0f, 20.0f, -20.0f};
    for (int k = 0; k < 3; k++) {
      float B[3]; hueRot(cw.bright, HUE[k], B);
      for (int i = 0; i < 256; i++) {
        float t = i / 255.0f, c[3];
        for (int ch = 0; ch < 3; ch++) {
          float f = cw.field[ch] * 1.4f + 0.01f, d = cw.deep[ch], b = B[ch];
          if (t < 0.22f) c[ch] = f + (d - f) * (t / 0.22f);
          else if (t < 0.62f) { float u = (t - 0.22f) / 0.40f; u = u * u * (3 - 2 * u); c[ch] = d + (b - d) * u; }
          else c[ch] = b + (1.0f - b) * 0.72f * ((t - 0.62f) / 0.38f);
          ramp[k][i][ch] = to8(c[ch]);
        }
      }
    }
    for (int ch = 0; ch < 3; ch++) pal[0][ch] = to8(cw.field[ch] * 1.15f + 0.008f);
    for (int i = 0; i <= 256; i++) {
      float dot = i / 128.0f - 1.0f;
      peakKey[i] = to8(0.95f * expf(-(1.0f - dot) / 0.045f));
      float e = (dot - 0.60f) / 0.11f;   // the ring light: a band ~53 degrees off the view axis
      peakRing[i] = to8(0.66f * expf(-e * e));
    }
  }

  // ---- per frame --------------------------------------------------------------------------------------------
  int shade(int nx, int ny, int nz) const {   // brightness 0..~300 of a mirror with normal n (Q14), viewed from +z
    int rx = (2 * nz * nx) >> 14, ry = (2 * nz * ny) >> 14, rz = ((2 * nz * nz) >> 14) - 16384;
    int d1 = (rx * L1x + ry * L1y + rz * L1z) >> 14;
    int key = peakKey[(d1 + 16384) >> 7];
    int ring = peakRing[(rz + 16384) >> 7];
    int side = (rx * Lux + ry * Luy) >> 14;                 // the ring is brighter on the key's side
    ring = (ring * (160 + ((side * 96) >> 14))) >> 8;
    int amb = 12 + (rz > 0 ? (rz * 22) >> 14 : 0);
    return key + ring + amb;
  }

  void frame() {
    // rotation: tip +z toward the tilt vector by its length (Rodrigues about k = (-ty, tx, 0)/|t|)
    float th = sqrtf(tx * tx + ty * ty), kx = 1, ky = 0;
    if (th > 1e-6f) { kx = -ty / th; ky = tx / th; }
    float c = cosf(th), s = sinf(th), C = 1 - c;
    float F[9] = {c + C * kx * kx, C * kx * ky, s * ky, C * kx * ky, c + C * ky * ky, -s * kx, -s * ky, s * kx, c};
    for (int i = 0; i < 9; i++) M[i] = (int)lroundf(F[i] * 16384.0f);
    // vertices to the screen (orthographic, the girdle 76 px), Q8
    for (int i = 0; i < NV; i++) {
      int X = (M[0] * vx[i] + M[1] * vy[i] + M[2] * vz[i]) >> 14, Y = (M[3] * vx[i] + M[4] * vy[i] + M[5] * vz[i]) >> 14;
      sx[i] = 80 * 256 + ((X * 19) >> 2); sy[i] = 80 * 256 + ((Y * 19) >> 2);
    }
    // facet brightness and this frame's palette
    for (int f = 1; f < NF; f++) {
      int ax = (M[0] * nsx[f] + M[1] * nsy[f] + M[2] * nsz[f]) >> 14;
      int ay = (M[3] * nsx[f] + M[4] * nsy[f] + M[5] * nsz[f]) >> 14;
      int az = (M[6] * nsx[f] + M[7] * nsy[f] + M[8] * nsz[f]) >> 14;
      int b = shade(ax, ay, az);
      if (f < 33) {
        int bx = (M[0] * nix[f] + M[1] * niy[f] + M[2] * niz[f]) >> 14;
        int by = (M[3] * nix[f] + M[4] * niy[f] + M[5] * niz[f]) >> 14;
        int bz = (M[6] * nix[f] + M[7] * niy[f] + M[8] * niz[f]) >> 14;
        b += shade(bx, by, bz) >> 1;
      } else {
        b = ((b * 205) >> 8) + 16;   // through the table: a little darker, plus the table's own faint sheen
      }
      bright[f] = b;
      int bi = b > 255 ? 255 : b;
      const uint8_t* rc = ramp[fire[f]][bi];
      pal[f + 1][0] = rc[0]; pal[f + 1][1] = rc[1]; pal[f + 1][2] = rc[2];
    }
    // glints: up to three on the brightest crown facets, fading in smoothly above a threshold
    ngl = 0;
    for (int f = 1; f < 33; f++) {
      int a = (bright[f] - 215) * 6;
      if (a <= 0) continue;
      if (a > 255) a = 255;
      const Poly& p = poly[f];
      int cx = 0, cy = 0;   // at the facet's corner nearest the key light, so the arms cross onto darker facets
      for (int k = 0; k < p.n; k++) { cx += sx[p.v[k]]; cy += sy[p.v[k]]; }
      cx /= p.n; cy /= p.n;
      int best = 0, bd = -(1 << 30);
      for (int k = 0; k < p.n; k++) {
        int d = ((sx[p.v[k]] - cx) * Lux + (sy[p.v[k]] - cy) * Luy) >> 8;
        if (d > bd) { bd = d; best = k; }
      }
      Glint g = {sx[p.v[best]], sy[p.v[best]], a};
      if (ngl < 3) gl[ngl++] = g;
      else { int w = 0; for (int k = 1; k < 3; k++) if (gl[k].a < gl[w].a) w = k; if (g.a > gl[w].a) gl[w] = g; }
    }
    // rasterize: the pavilion first (only the table's area survives), then the crown over it
    memset(ids, 0, sizeof ids);
    for (int f = 33; f < NF; f++) fill(poly[f], (uint8_t)(f + 1));
    for (int f = 1; f < 33; f++) fill(poly[f], (uint8_t)(f + 1));
    memset(dark, 0, sizeof dark);
    for (int e = 0; e < NE_C; e++) line(edge[e][0], edge[e][1], e >= 48 ? 210 : 150, false);
    for (int e = NE_C; e < NE_C + NE_P; e++) line(edge[e][0], edge[e][1], 95, true);
  }

  // a convex polygon into ids: pixel centres inside, half-open edges, each edge evaluated top to bottom so shared
  // edges give the same x on both sides
  void fill(const Poly& p, uint8_t id) {
    int n = p.n;
    int32_t ymin = 1 << 30, ymax = -(1 << 30);
    for (int k = 0; k < n; k++) { int32_t y = sy[p.v[k]]; if (y < ymin) ymin = y; if (y > ymax) ymax = y; }
    int y0 = (ymin - 128 + 255) >> 8, y1 = ((ymax - 128 + 255) >> 8) - 1;
    if (y0 < 0) y0 = 0;
    if (y1 > 159) y1 = 159;
    for (int y = y0; y <= y1; y++) {
      int32_t yc = y * 256 + 128, xl = 1 << 30, xr = -(1 << 30);
      for (int k = 0; k < n; k++) {
        int a = p.v[k], b = p.v[(k + 1) % n];
        int32_t ya = sy[a], yb = sy[b], xa = sx[a], xb = sx[b];
        if (ya == yb) continue;
        if (ya > yb) { int32_t t = ya; ya = yb; yb = t; t = xa; xa = xb; xb = t; }
        if (yc < ya || yc >= yb) continue;
        int32_t x = xa + ((yc - ya) * (xb - xa)) / (yb - ya);   // < 2^31: both spans < 160 px in Q8
        if (x < xl) xl = x;
        if (x > xr) xr = x;
      }
      if (xl > xr) continue;
      int x0 = (xl - 128 + 255) >> 8, x1 = ((xr - 128 + 255) >> 8) - 1;
      if (x0 < 0) x0 = 0;
      if (x1 > 159) x1 = 159;
      if (x0 <= x1) memset(ids + y * gfx::W + x0, id, (size_t)(x1 - x0 + 1));
    }
  }

  // an anti-aliased line (two pixels across, by coverage) into the darkness buffer; pav: only over pavilion pixels
  void line(int a, int b, int str, bool pav) {
    int32_t x0 = sx[a], y0 = sy[a], x1 = sx[b], y1 = sy[b];
    int32_t dx = x1 - x0, dy = y1 - y0;
    bool xm = (dx < 0 ? -dx : dx) >= (dy < 0 ? -dy : dy);
    if (!xm) { int32_t t = x0; x0 = y0; y0 = t; t = x1; x1 = y1; y1 = t; t = dx; dx = dy; dy = t; }
    if (dx < 0) { int32_t t = x0; x0 = x1; x1 = t; t = y0; y0 = y1; y1 = t; dx = -dx; dy = -dy; }
    if (dx == 0) return;
    int32_t slope = (dy * 4096) / dx;   // Q12, |slope| <= 1 (32-bit divide: the C3 has no 64-bit one)
    int p0 = (x0 - 128 + 255) >> 8, p1 = (x1 - 128) >> 8;
    for (int p = p0; p <= p1; p++) {
      int32_t yc = y0 + (((p * 256 + 128 - x0) * slope) >> 12) - 128;
      int q = yc >> 8, f = yc & 255;
      plot(xm, p, q, ((255 - f) * str) >> 8, pav);
      plot(xm, p, q + 1, (f * str) >> 8, pav);
    }
  }
  void plot(bool xm, int p, int q, int v, bool pav) {
    int x = xm ? p : q, y = xm ? q : p;
    if ((unsigned)x > 159u || (unsigned)y > 159u) return;
    int i = y * gfx::W + x;
    if (pav && ids[i] < 34) return;
    if (dark[i] < v) dark[i] = (uint8_t)v;
  }

  // a small four-point star, added toward white (over the dome: it is light on the glass)
  void glint(uint16_t* fb, int cx8, int cy8, int a) {
    int cx = cx8 >> 8, cy = cy8 >> 8, len = 3 + ((a * 7) >> 8);
    for (int k = -len; k <= len; k++) {
      int ak = k < 0 ? -k : k, w = len + 1 - ak, v = (a * w * w) / ((len + 1) * (len + 1));
      if (k == 0) v = a;
      addW(fb, cx + k, cy, v);
      if (k) addW(fb, cx, cy + k, v);
    }
    int v2 = a >> 2;
    addW(fb, cx + 1, cy + 1, v2); addW(fb, cx - 1, cy - 1, v2); addW(fb, cx + 1, cy - 1, v2); addW(fb, cx - 1, cy + 1, v2);
  }
  static void addW(uint16_t* fb, int x, int y, int v) {
    if ((unsigned)x > 159u || (unsigned)y > 159u || v <= 0) return;
    const gfx::RoundMask& m = gfx::mask();
    if (x < m.L[y] || x > m.R[y]) return;
    int r, g, b; gfx::unpack(fb[y * gfx::W + x], r, g, b);
    r += ((255 - r) * v) >> 8; g += ((255 - g) * v) >> 8; b += ((255 - b) * v) >> 8;
    fb[y * gfx::W + x] = gfx::pack(r, g, b, x, y);
  }
};
