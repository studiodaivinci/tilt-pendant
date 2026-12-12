// Mode "armillary": a tiny armillary sphere in the stone, its four nested rings each on its own pivot, lit only by a
// small sun at the centre (design notes, batch 3, section 33). The rings form a gimbal chain (each tilts
// about an axis in its parent's plane, across the parent's own axis); each tilt is a lightly damped oscillator with
// its own period (1.6, 2.1, 2.7, 3.4 s) whose rest angle the lean sets, so a +-8 degree sway sets them rocking out of
// step and they cross and part slowly for many seconds; a -40 degree hold settles them at new angles; a shake spins
// them up a little (big swings meet air drag and settle within ~3 s). One hidden lamp, after Wright of Derby's
// orrery (the twist): the rings are round metal hoops lit only from the sun inside, so the far halves show their
// lit inner faces and the near halves pass in front of the sun as dark bands with a lit inner edge, and each ring
// brightens and darkens as it turns. The outer ring is engraved with bright ticks.
//
// Technique: per frame (float) four oscillators and the chain's rotation matrices (Q14). Per sample (integer,
// ~1050 samples): the ring point and its tangent by the matrix, the tube's normal across its width, diffuse light
// toward the centre at three points across the band, bilinear "over" splats into an intensity buffer: all back
// halves (outer first), then the sun's halo and disc, then all front halves (inner first). One pass maps the
// intensity through a colour ramp under the dome.
// Memory: ~33 KB, one block.
#pragma once
#include <math.h>
#include <string.h>
#include "../mode.h"
#include "../gfx.h"

class ArmillaryMode : public anim::Mode {
 public:
  ArmillaryMode() {
    for (int i = 0; i < PK_N; i++) {
      int c5 = i >> 3, c6 = i >> 2;
      if (c5 > 31) c5 = 31;
      if (c6 > 63) c6 = 63;
      pkR[i] = sw16((uint16_t)(c5 << 11)); pkG[i] = sw16((uint16_t)(c6 << 5)); pkB[i] = sw16((uint16_t)c5);
    }
    for (int i = 0; i <= 256; i++) rsT[i] = (uint16_t)fminf(65535.0f, 16384.0f / sqrtf(fmaxf(i, 6.0f) / 256.0f));
    for (int i = 0; i < 1024; i++) {   // the sun's halo by r^2 (px^2)
      float r = sqrtf((float)i);
      haloT[i] = (uint8_t)lroundf(fminf(255.0f, 120.0f * expf(-r / 9.0f) + 40.0f * expf(-r / 22.0f)));
    }
    for (int k = 0; k < NR; k++) { th[k] = 0; tw[k] = 0; }
  }
  const char* name() const override { return "armillary"; }

  void setup(const anim::Setup& s) override {
    dome.setup(s.upX, s.upY, s.rtX, s.rtY);
    upX = s.upX; upY = s.upY; rtX = s.rtX; rtY = s.rtY;
    buildColours(s.colorway);
    if (!started) {
      float lat = s.downX * rtX + s.downY * rtY;
      for (int k = 0; k < NR; k++) { th[k] = rest(k, lat); tw[k] = 0; }
      latS = lat;
      started = true;
    }
    matrices();
  }

  void step(const anim::Input& in) override {
    float dt = in.dt > 0.1f ? 0.1f : (in.dt < 0 ? 0 : in.dt);
    float lat = in.gx * rtX + in.gy * rtY;
    latS += (lat - latS) * (1.0f - expf(-dt / 0.45f));   // the rest angles follow a smoothed lean: no ringing from jolts
    float sk = in.shake > 1.5f ? 1.5f : in.shake;
    kick -= dt;
    bool kk = sk > 0.45f && kick <= 0;
    if (kk) kick = 0.4f;
    const int NS = 2;
    float h = dt / NS;
    for (int sub = 0; sub < NS; sub++)
      for (int k = 0; k < NR; k++) {
        float w = 6.2831853f / per(k);
        float a = -w * w * (th[k] - rest(k, latS)) - DAMP * tw[k] - DRAG * fabsf(tw[k]) * tw[k];
        tw[k] += a * h; th[k] += tw[k] * h;
      }
    if (kk) for (int k = 0; k < NR; k++) tw[k] += (rnd() - 0.5f) * 1.4f * sk;
    matrices();
  }

  MODE_HOT void draw(uint16_t* fb) override {
    memset(acc, 0, sizeof acc);
    for (int k = 0; k < NR; k++) ring(k, false);
    sun();
    for (int k = NR - 1; k >= 0; k--) ring(k, true);
    const gfx::RoundMask& msk = gfx::mask();
    for (int y = 0; y < gfx::W; y++) {
      uint16_t* o = fb + y * gfx::W;
      int L = msk.L[y], R = msk.R[y];
      if (L > R) { memset(o, 0, gfx::W * 2); continue; }
      for (int x = 0; x < L; x++) o[x] = 0;
      for (int x = R + 1; x < gfx::W; x++) o[x] = 0;
      int px = 2 * L - 159, py = 2 * y - 159, q2 = px * px + py * py;
      const uint8_t* a = acc + y * gfx::W;
      const uint8_t* bay = gfx::BAYER[y & 3];
      int hyr = dome.hly[y] * 26;
      for (int x = L; x <= R; x++, q2 += 4 * px + 4, px += 2) {
        int qv = q2 >> 4; if (qv > 1600) qv = 1600;
        const uint8_t* c = ramp[a[x]];
        int s = dome.vig[qv], hl = (dome.hlx[x] * hyr) >> 16;
        int dd = bay[x & 3], dh = dd >> 1;
        o[x] = pkR[((c[0] * s) >> 8) + hl + dh] | pkG[((c[1] * s) >> 8) + hl + (dd >> 2)] | pkB[((c[2] * s) >> 8) + hl + dh];
      }
    }
  }

 private:
  static const int NR = 4, PK_N = 300;
  static constexpr float DAMP = 0.50f, DRAG = 1.30f;   // light linear damping (a sway rocks ~8 s); air drag on big swings
  // per ring: period (s), radius (px), rest tilt (rad), rest tilt per g of (boosted) lean
  static float per(int k) { static const float V[NR] = {1.6f, 2.1f, 2.7f, 3.4f}; return V[k]; }
  static float rad(int k) { static const float V[NR] = {70.0f, 58.0f, 46.0f, 34.0f}; return V[k]; }
  static float base(int k) { static const float V[NR] = {0.42f, 1.02f, -0.88f, 0.80f}; return V[k]; }
  static float gain(int k) { static const float V[NR] = {0.75f, -1.10f, 0.95f, -0.60f}; return V[k]; }

  uint8_t acc[gfx::W * gfx::W];
  uint8_t ramp[256][3];
  uint16_t rsT[257];
  uint8_t haloT[1024];
  uint16_t pkR[PK_N], pkG[PK_N], pkB[PK_N];
  int32_t M[NR][3][3];     // each ring's frame: columns are its in-plane axes (0, 1) and its normal (2), Q14
  float th[NR], tw[NR];
  gfx::Dome dome;
  float kick = 0, latS = 0;
  uint32_t rng = 0x3C6EF372u;
  int upX = 0, upY = -1, rtX = 1, rtY = 0;
  bool started = false;

  static uint16_t sw16(uint16_t c) { return (uint16_t)((c >> 8) | (c << 8)); }
  static int to8(float v) { int i = (int)(v * 255.0f + 0.5f); return i < 0 ? 0 : (i > 255 ? 255 : i); }
  float rnd() { rng ^= rng << 13; rng ^= rng >> 17; rng ^= rng << 5; return (rng >> 8) * (1.0f / 16777216.0f); }
  static float rest(int k, float lat) { return base(k) + gain(k) * lat; }

  // the gimbal chain: ring 0 tilts about the pendant's right; each next ring about the axis in its parent's plane
  // across the parent's axis (alternating local x and y). Pendant frame: x right, y down, z toward the viewer.
  void matrices() {
    float A[3][3] = {{1, 0, 0}, {0, 1, 0}, {0, 0, 1}};
    for (int k = 0; k < NR; k++) {
      float c = cosf(th[k]), s = sinf(th[k]), B[3][3];
      bool aboutX = (k & 1) == 0;
      for (int r = 0; r < 3; r++) {
        if (aboutX) { B[r][0] = A[r][0]; B[r][1] = A[r][1] * c + A[r][2] * s; B[r][2] = -A[r][1] * s + A[r][2] * c; }
        else { B[r][0] = A[r][0] * c - A[r][2] * s; B[r][1] = A[r][1]; B[r][2] = A[r][0] * s + A[r][2] * c; }
      }
      memcpy(A, B, sizeof A);
      for (int r = 0; r < 3; r++) for (int cc = 0; cc < 3; cc++) M[k][r][cc] = (int32_t)lroundf(A[r][cc] * 16384.0f);
    }
  }

  inline void over(int xq, int yq, int v) {   // a bilinear "over" splat at Q4 screen px
    int ix = xq >> 4, iy = yq >> 4;
    if (ix < 0 || iy < 0 || ix >= gfx::W - 1 || iy >= gfx::W - 1) return;
    int fx = xq & 15, fy = yq & 15;
    uint8_t* p = acc + iy * gfx::W + ix;
    int w[4] = {(16 - fx) * (16 - fy), fx * (16 - fy), (16 - fx) * fy, fx * fy};
    uint8_t* q[4] = {p, p + 1, p + gfx::W, p + gfx::W + 1};
    for (int i = 0; i < 4; i++) { int a = *q[i]; *q[i] = (uint8_t)(a + (((v - a) * w[i]) >> 8)); }
  }

  // one ring's near (front) or far (back) half
  MODE_HOT void ring(int k, bool front) {
    const int32_t (*m)[3] = M[k];
    const int R16 = (int)(rad(k) * 16.0f);
    const int n = (int)(rad(k) * 6.2831853f / 1.2f);
    const int step = 65536 / n;
    const int fall = (int)(256.0f * powf(40.0f / rad(k), 0.55f));   // inner rings a little nearer the lamp
    const int ex = rtX * 16384, ey = rtY * 16384, fx_ = -upX * 16384, fy_ = -upY * 16384;   // pendant x, y -> screen
    for (int i = 0; i < n; i++) {
      uint16_t an = (uint16_t)(i * step);
      int c = gfx::icos(an), s = gfx::isin(an);
      // the point's direction from the centre (unit, Q14), and the tangent
      int ux = (m[0][0] * c + m[0][1] * s) >> 14, uy = (m[1][0] * c + m[1][1] * s) >> 14, uz = (m[2][0] * c + m[2][1] * s) >> 14;
      if ((uz > 0) != front) continue;
      int tx = (-m[0][0] * s + m[0][1] * c) >> 14, ty = (-m[1][0] * s + m[1][1] * c) >> 14;
      // screen position, Q4
      int pxp = (ux * R16) >> 14, pyp = (uy * R16) >> 14;   // pendant frame, Q4 px
      int sx = 80 * 16 + ((pxp * ex + pyp * fx_) >> 14), sy = 80 * 16 + ((pxp * ey + pyp * fy_) >> 14);
      // the across-band direction in the pendant's plane (unit, Q14), and light toward the centre (l = -u)
      int t2 = (tx * tx + ty * ty) >> 20;   // Q8 of |t_xy|^2
      int rs = rsT[t2 > 256 ? 256 : t2];
      int mx = (-ty * rs) >> 14, my = (tx * rs) >> 14;
      int ml = (-(mx * ux + my * uy)) >> 14;   // m . l_xy, Q14
      int lz = -uz;
      int mxs = (mx * ex + my * fx_) >> 14, mys = (mx * ey + my * fy_) >> 14;   // m on screen
      for (int j = -1; j <= 1; j++) {
        // the tube's normal at s = j * 0.75 across: n = s m + 0.66 z
        int d = j == 0 ? lz : ((j * ml * 3) >> 2) + ((lz * 10813) >> 14);
        if (d < 0) d = 0;
        int v = 30 + (((d >> 6) * 230 * fall) >> 16);   // ambient + diffuse (Q14 -> Q8)
        if (k == 0 && j == 0 && (i * 36) % n < 36) v += 60 + (lz > 0 ? 90 : 0);   // engraved ticks, every 10 degrees
        if (v > 255) v = 255;
        int ox = (mxs * j * 18) >> 14, oy = (mys * j * 18) >> 14;   // ~1.1 px across, Q4
        over(sx + ox, sy + oy, v);
      }
    }
  }

  void sun() {
    const int r0 = 30;
    for (int y = 80 - r0; y < 80 + r0; y++)
      for (int x = 80 - r0; x < 80 + r0; x++) {
        int dx = 2 * x - 159, dy = 2 * y - 159, d2 = (dx * dx + dy * dy) >> 2;   // px^2
        if (d2 >= 1024) continue;
        uint8_t* p = acc + y * gfx::W + x;
        int v = *p + haloT[d2];
        if (d2 < 49) {   // the disc, r ~6.5 px with a soft limb
          int cov = (49 - d2) * 40; cov = cov > 256 ? 256 : cov;
          int core = 255 - d2;
          v = v + (((core - v) * cov) >> 8);
        }
        *p = (uint8_t)(v > 255 ? 255 : v);
      }
  }

  void buildColours(int cwi) {
    const gfx::Colorway& cw = gfx::colorway(cwi);
    for (int i = 0; i < 256; i++)
      for (int ch = 0; ch < 3; ch++) {
        float F = cw.field[ch] * 0.55f, D = cw.deep[ch], B = cw.bright[ch], v;
        if (i < 70) v = F + (D * 0.85f - F) * (i / 70.0f);
        else if (i < 200) v = D * 0.85f + (B - D * 0.85f) * powf((i - 70) / 130.0f, 0.9f);
        else v = B + (1.0f - B) * 0.85f * ((i - 200) / 55.0f);
        ramp[i][ch] = (uint8_t)to8(v);
      }
  }
};
