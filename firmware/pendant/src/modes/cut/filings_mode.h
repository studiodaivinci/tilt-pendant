// Mode "filings": a dish of iron filings under the glass and a small dumbbell magnet (N and S steel beads on a rod)
// that rolls in the shallow bowl as you lean (design notes, batch 3, section 32). The filings draw the
// invisible field between the poles and re-form as it moves: each filing swivels toward the local field direction,
// and lags more the farther it lies from the poles, so a wave of re-alignment ripples outward after each move (the
// twist). The field lines show as brighter chains (contours of the field's stream function), dense near the poles.
// A +-8 degree sway rolls the pair ~18 px; it turns slowly to lie across the slope. A shake makes the filings hop
// and then fall back into the lines.
//
// Technique: the magnet is a damped spring toward a rest point that the lean shifts, plus a turning spring (float,
// per frame). ~1500 filings at fixed jittered positions, all integer per frame: the field of two 3-D monopoles
// (1/r^3 from a table by r^2), its direction by an octant atan with a small reciprocal table, eased per filing in
// doubled-angle space (a dash has no head); the stream function cos(thN) - cos(thS) (1/r table) gives the line
// stripes; |B| through a log table gives the strength. Each filing is a 4 px dash splatted bilinearly (4 points)
// into an intensity buffer, which one pass maps to colour over the dish; then the beads and rod, shaded.
// Memory: ~60 KB, one block.
#pragma once
#include <math.h>
#include <string.h>
#include "../mode.h"
#include "../gfx.h"

class FilingsMode : public anim::Mode {
 public:
  FilingsMode() {
    for (int i = 0; i < PK_N; i++) {
      int c5 = i >> 3, c6 = i >> 2;
      if (c5 > 31) c5 = 31;
      if (c6 > 63) c6 = 63;
      pkR[i] = sw16((uint16_t)(c5 << 11)); pkG[i] = sw16((uint16_t)(c6 << 5)); pkB[i] = sw16((uint16_t)c5);
    }
    for (int i = 0; i < NT; i++) {   // by r^2 / 8 (px^2): 1/r^3 (scaled so a pole's term fits int32) and 1/r
      float r2 = i * 8.0f + 4.0f; if (r2 < 18.0f) r2 = 18.0f;
      float r = sqrtf(r2);
      w3T[i] = (uint32_t)(4294967296.0 / (16.0 * r2 * r) * 0.5);
      invRT[i] = (uint16_t)fminf(65535.0f, 65536.0f / r);
    }
    for (int i = 0; i < 128; i++) recipT[i] = (uint16_t)lroundf(8388608.0f / (128 + i) / 2.0f);
    for (int i = 0; i <= 256; i++) atanT[i] = (uint16_t)lroundf(atanf(i / 256.0f) * 65536.0f / 6.2831853f);
    for (int i = 0; i < 400; i++) {   // swivel rate per frame by r^2 / 64 from the nearer pole: lag grows outward
      float r = sqrtf(i * 64.0f + 32.0f), k = 0.42f * expf(-r / 30.0f) + 0.035f;
      rateT[i] = (uint8_t)lroundf(256.0f * fminf(0.6f, k));
    }
    for (int i = 0; i < 256; i++) {
      float ph = i / 256.0f, c = 0.5f + 0.5f * cosf(ph * 6.2831853f);
      stripeT[i] = (uint8_t)lroundf(255.0f * (0.14f + 0.86f * c * c));
      float g = cosf(ph * 6.2831853f); g = g > 0 ? powf(g, 24.0f) : 0;   // a glint for filings along the light
      glintT[i] = (uint8_t)lroundf(150.0f * g);
    }
    for (int i = 0; i < 512; i++) {   // strength by log2|B| in 1/16: dim far field, bright near the poles
      float l = (i - 160.0f) / 16.0f;   // log2 relative to the field ~40 px out
      float t = 1.0f / (1.0f + expf(-1.15f * (l - 0.2f)));
      strT[i] = (uint8_t)lroundf(255.0f * (0.24f + 0.76f * t));
    }
    // filings: a jittered grid over the dish
    uint32_t r = 0x7F4A7C15u;
    nf = 0;
    for (int gy = 0; gy < 46 && nf < NF; gy++)
      for (int gx = 0; gx < 46 && nf < NF; gx++) {
        float x = 4.0f + gx * 3.4f + rndf(r) * 3.0f, y = 4.0f + gy * 3.4f + rndf(r) * 3.0f;
        float dx = x - 80.0f, dy = y - 80.0f;
        if (dx * dx + dy * dy > 77.0f * 77.0f) continue;
        fx[nf] = (int16_t)lroundf(x * 16.0f); fy[nf] = (int16_t)lroundf(y * 16.0f);
        ang[nf] = (uint16_t)(xs(r) >> 16); psi[nf] = 0;
        nf++;
      }
  }
  const char* name() const override { return "filings"; }

  void setup(const anim::Setup& s) override {
    dome.setup(s.upX, s.upY, s.rtX, s.rtY);
    upX = s.upX; upY = s.upY; rtX = s.rtX; rtY = s.rtY;
    buildColours(s.colorway);
    if (!started) {
      target(s.downX, s.downY, mx, my, mth);
      mvx = mvy = mw = 0;
      poles();
      field(true);
      started = true;
    }
  }

  void step(const anim::Input& in) override {
    float dt = in.dt > 0.1f ? 0.1f : (in.dt < 0 ? 0 : in.dt);
    float tx, ty, tth;
    target(in.gx, in.gy, tx, ty, tth);
    const int NS = 2;
    float h = dt / NS;
    for (int k = 0; k < NS; k++) {
      // rolling: a damped spring toward the rest point the lean sets
      mvx += (W2 * (tx - mx) - DAMP * mvx) * h; mvy += (W2 * (ty - my) - DAMP * mvy) * h;
      mx += mvx * h; my += mvy * h;
      // turning: across the slope (either way round), and a little from rolling sideways
      float d = mth - tth;
      mw += (-TW2 * 0.5f * sinf(2.0f * d) - TDAMP * mw) * h;
      mth += mw * h;
    }
    float sk = in.shake > 1.5f ? 1.5f : in.shake;
    hop = hop * expf(-dt / 0.35f);
    float hk = (sk - 0.40f) * 1.6f;
    if (hk > 0) {
      if (hk > hop) hop = hk;
      mvx += (rnd() - 0.5f) * 60.0f * sk * dt; mvy += (rnd() - 0.5f) * 60.0f * sk * dt; mw += (rnd() - 0.5f) * 6.0f * sk * dt;
    }
    if (hop < 0.03f) hop = 0;
    poles();
    field(false);
  }

  MODE_HOT void draw(uint16_t* fb) override {
    splat();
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
        int v = a[x];
        int r = bgR[qv] + rpR[v], g = bgG[qv] + rpG[v], b = bgB[qv] + rpB[v];
        int s = dome.vig[qv], hl = (dome.hlx[x] * hyr) >> 16;
        r = ((r * s) >> 8) + hl; g = ((g * s) >> 8) + hl; b = ((b * s) >> 8) + hl;
        int dd = bay[x & 3], dh = dd >> 1;
        o[x] = pkR[r + dh] | pkG[g + (dd >> 2)] | pkB[b + dh];
      }
    }
    rod(fb);
    bead(fb, nX, nY, true);
    bead(fb, sX, sY, false);
  }

 private:
  static const int NF = 1500, NT = 3201, PK_N = 560;
  static constexpr float W2 = 15.0f, DAMP = 3.4f;      // rolling: ~1.6 s period, settles in ~2 s
  static constexpr float TW2 = 4.5f, TDAMP = 2.2f;     // turning: slower
  static constexpr float GAIN = 80.0f, LIM = 44.0f;    // px of roll per g of (boosted) lean; soft limit
  static constexpr float HALF = 15.0f, BEAD = 6.0f;    // half the pole spacing; bead radius (px)

  uint8_t acc[gfx::W * gfx::W];
  int16_t fx[NF], fy[NF];      // home positions, Q4 screen px
  uint16_t ang[NF];            // doubled angle (65536 = a half turn of the dash)
  int16_t psi[NF];             // eased stream function, Q12
  uint8_t bri[NF];             // this frame's brightness
  int nf = 0;
  uint32_t w3T[NT];
  uint16_t invRT[NT], recipT[128], atanT[257];
  uint8_t rateT[400], stripeT[256], glintT[256], strT[512];
  uint8_t bgR[1601], bgG[1601], bgB[1601];
  uint8_t rpR[256], rpG[256], rpB[256];
  uint16_t pkR[PK_N], pkG[PK_N], pkB[PK_N];
  int stR = 0, stG = 0, stB = 0;   // steel
  gfx::Dome dome;
  float mx = 0, my = 0, mvx = 0, mvy = 0, mth = 0, mw = 0, hop = 0;
  int nX = 0, nY = 0, sX = 0, sY = 0, ux = 16384, uy = 0;   // poles (Q4 screen px), rod direction Q14
  uint16_t lightA = 0;
  uint32_t rng = 0x1B873593u, frameN = 0;
  int upX = 0, upY = -1, rtX = 1, rtY = 0;
  bool started = false;

  static uint16_t sw16(uint16_t c) { return (uint16_t)((c >> 8) | (c << 8)); }
  static int to8(float v) { int i = (int)(v * 255.0f + 0.5f); return i < 0 ? 0 : (i > 255 ? 255 : i); }
  static uint32_t xs(uint32_t& r) { r ^= r << 13; r ^= r >> 17; r ^= r << 5; return r; }
  static float rndf(uint32_t& r) { return (xs(r) >> 8) * (1.0f / 16777216.0f); }
  float rnd() { return rndf(rng); }

  // the magnet's rest point and angle for this gravity (screen px from the centre)
  void target(float gx, float gy, float& tx, float& ty, float& tth) const {
    // the bowl: the pair rolls sideways with the lean (the across-the-pendant part of gravity), soft-limited,
    // and rides a little up the bowl's side as it goes; at rest it sits a little below the centre
    float lat = gx * rtX + gy * rtY, a = LIM * tanhf(GAIN * lat / LIM), b = 10.0f - a * a / 400.0f;
    tx = a * rtX - b * upX; ty = a * rtY - b * upY;
    float gm = sqrtf(gx * gx + gy * gy);
    tth = gm > 0.2f ? atan2f(gy, gx) + 1.5707963f : atan2f((float)-upY, (float)-upX) + 1.5707963f;
    // the nearer of the two ways round (the rod lies either way across)
    float d = tth - mth;
    while (d > 1.5707963f) { d -= 3.1415927f; }
    while (d < -1.5707963f) { d += 3.1415927f; }
    tth = mth + d;
  }

  void poles() {
    float c = cosf(mth), s = sinf(mth);
    nX = (int)lroundf((80.0f + mx + HALF * c) * 16.0f); nY = (int)lroundf((80.0f + my + HALF * s) * 16.0f);
    sX = (int)lroundf((80.0f + mx - HALF * c) * 16.0f); sY = (int)lroundf((80.0f + my - HALF * s) * 16.0f);
    ux = (int)lroundf(c * 16384.0f); uy = (int)lroundf(s * 16384.0f);
    // the light from the upper left in the pendant frame, as a doubled dash angle on screen
    float lx = -0.6f * rtX + 0.8f * upX, ly = -0.6f * rtY + 0.8f * upY;
    lightA = (uint16_t)((int32_t)lroundf(atan2f(ly, lx) * 65536.0f / 6.2831853f) * 2);
  }

  // octant atan2 -> uint16 angle (65536 = a turn), integer, no division
  inline uint16_t iatan2(int32_t y, int32_t x) const {
    uint32_t ax = x < 0 ? -x : x, ay = y < 0 ? -y : y;
    uint32_t mx_ = ax > ay ? ax : ay, mn = ax > ay ? ay : ax;
    if (!mx_) return 0;
    int sh = 31 - __builtin_clz(mx_) - 7;
    uint32_t m8 = sh >= 0 ? mx_ >> sh : mx_ << -sh, n8 = sh >= 0 ? mn >> sh : mn << -sh;
    uint32_t ratio = (n8 * recipT[m8 - 128]) >> 14;   // Q8
    if (ratio > 256) ratio = 256;
    uint32_t a = atanT[ratio];
    if (ay > ax) a = 16384 - a;
    if (x < 0) a = 32768 - a;
    if (y < 0) a = 65536 - a;
    return (uint16_t)a;
  }

  // every filing: field direction, stream function, strength; ease toward them (instant on the first frame)
  MODE_HOT void field(bool instant) {
    frameN++;
    for (int i = 0; i < nf; i++) {
      int dnx = fx[i] - nX, dny = fy[i] - nY, dsx = fx[i] - sX, dsy = fy[i] - sY;
      int rn2 = (dnx * dnx + dny * dny) >> 8, rs2 = (dsx * dsx + dsy * dsy) >> 8;   // px^2
      int in_ = rn2 >> 3, is_ = rs2 >> 3;
      if (in_ >= NT) in_ = NT - 1;
      if (is_ >= NT) is_ = NT - 1;
      int32_t wn = (int32_t)w3T[in_], ws = (int32_t)w3T[is_];
      int32_t bx = dnx * wn - dsx * ws, by = dny * wn - dsy * ws;
      uint16_t t = (uint16_t)(iatan2(by, bx) << 1);   // doubled: a dash has no head
      // stream function: cos(theta_N) - cos(theta_S) about the rod axis, Q12
      int cn = (((dnx * ux + dny * uy) >> 14) * invRT[in_]) >> 8, cs = (((dsx * ux + dsy * uy) >> 14) * invRT[is_]) >> 8;
      int ps = cs - cn;
      // strength: log2 |B| in 1/16
      uint32_t abx = bx < 0 ? -bx : bx, aby = by < 0 ? -by : by;
      uint32_t bm = (abx > aby ? abx + (aby >> 1) : aby + (abx >> 1)) | 1;
      int lb = 31 - __builtin_clz(bm);
      int lg = lb * 16 + (int)((lb >= 4 ? bm >> (lb - 4) : bm << (4 - lb)) & 15) - 16 * 10;
      lg = lg < 0 ? 0 : (lg > 511 ? 511 : lg);
      int rm = rn2 < rs2 ? rn2 : rs2;
      int rate = instant ? 256 : rateT[(rm >> 6) < 399 ? (rm >> 6) : 399];
      ang[i] = (uint16_t)(ang[i] + ((((int16_t)(t - ang[i])) * rate) >> 8));
      psi[i] = (int16_t)(psi[i] + (((ps - psi[i]) * rate) >> 8));
      int ph = (psi[i] * 3) >> 4 & 255;   // ~12 lines across the full range
      int g = glintT[(uint16_t)(ang[i] - lightA) >> 8];
      int v = (strT[lg] * stripeT[ph]) >> 8;
      v += (g * v) >> 7;
      if (rm < (int)((BEAD + 1.5f) * (BEAD + 1.5f))) v = 0;   // under a bead
      bri[i] = (uint8_t)(v > 255 ? 255 : v);
    }
  }

  // each filing: a 4-point dash, bilinear splats into the intensity buffer (saturating)
  MODE_HOT void splat() {
    memset(acc, 0, sizeof acc);
    const int hq = (int)(hop * 40.0f);   // hop amplitude, Q4 px
    uint32_t r = 0x9E3779B9u ^ (frameN * 2654435761u);
    for (int i = 0; i < nf; i++) {
      int v = bri[i];
      if (v < 6) continue;
      uint16_t a = ang[i];
      int px = fx[i], py = fy[i];
      if (hq) {
        r ^= r << 13; r ^= r >> 17; r ^= r << 5;
        px += (((int)(r & 255) - 128) * hq) >> 7; py += (((int)((r >> 8) & 255) - 128) * hq) >> 7;
        a = (uint16_t)(a + (((int)((r >> 16) & 255) - 128) * hq * 4));
      }
      uint16_t th = (uint16_t)(a >> 1);
      int dx = gfx::icos(th) >> 4, dy = gfx::isin(th) >> 4;   // Q10 per px -> Q4 steps below
      int sx = (dx * 16) >> 10, sy = (dy * 16) >> 10;           // one px along the dash, Q4
      int x0 = px - sx - (sx >> 1), y0 = py - sy - (sy >> 1);
      int vv = (v * 3) >> 2;
      for (int k = 0; k < 4; k++, x0 += sx, y0 += sy) {
        int ix = x0 >> 4, iy = y0 >> 4;
        if (ix < 0 || iy < 0 || ix >= gfx::W - 1 || iy >= gfx::W - 1) continue;
        int fxr = x0 & 15, fyr = y0 & 15;
        int kv = (k == 0 || k == 3) ? (vv * 3) >> 2 : vv;   // the ends a little softer
        uint8_t* p = acc + iy * gfx::W + ix;
        int w00 = ((16 - fxr) * (16 - fyr) * kv) >> 8, w10 = (fxr * (16 - fyr) * kv) >> 8;
        int w01 = ((16 - fxr) * fyr * kv) >> 8, w11 = (fxr * fyr * kv) >> 8;
        int t0 = p[0] + w00, t1 = p[1] + w10, t2 = p[gfx::W] + w01, t3 = p[gfx::W + 1] + w11;
        p[0] = (uint8_t)(t0 > 255 ? 255 : t0); p[1] = (uint8_t)(t1 > 255 ? 255 : t1);
        p[gfx::W] = (uint8_t)(t2 > 255 ? 255 : t2); p[gfx::W + 1] = (uint8_t)(t3 > 255 ? 255 : t3);
      }
    }
  }

  // ---- the magnet ---------------------------------------------------------------------------------------------
  inline void blend(uint16_t* fb, int x, int y, int r, int g, int b, int cov) {
    uint16_t& p = fb[y * gfx::W + x];
    if (!p) return;
    int s = dome.shade(x, y), hl = dome.hl(x, y);
    r = ((r * s) >> 8) + hl; g = ((g * s) >> 8) + hl; b = ((b * s) >> 8) + hl;
    int pr, pg, pb; gfx::unpack(p, pr, pg, pb);
    p = gfx::pack(pr + (((r - pr) * cov) >> 8), pg + (((g - pg) * cov) >> 8), pb + (((b - pb) * cov) >> 8), x, y);
  }
  void bead(uint16_t* fb, int cxq, int cyq, bool north) {
    const int R = (int)(BEAD * 16);
    int x0 = (cxq - R) >> 4, x1 = (cxq + R) >> 4, y0 = (cyq - R) >> 4, y1 = (cyq + R) >> 4;
    float lxf = -0.55f * rtX + 0.65f * upX, lyf = -0.55f * rtY + 0.65f * upY;   // light, screen, with z 0.52
    int lx = (int)(lxf * 256), ly = (int)(lyf * 256), lz = (int)(0.52f * 256), invR = 65536 / R;
    for (int y = y0 < 0 ? 0 : y0; y <= y1 && y < gfx::W; y++)
      for (int x = x0 < 0 ? 0 : x0; x <= x1 && x < gfx::W; x++) {
        int dx = (x << 4) + 8 - cxq, dy = (y << 4) + 8 - cyq, d2 = dx * dx + dy * dy;
        if (d2 >= (R + 12) * (R + 12)) continue;
        int nx = (dx * invR) >> 8, ny = (dy * invR) >> 8, n2 = nx * nx + ny * ny;
        int nz = n2 < 65536 ? (int)gfx::isqrt((uint32_t)(65536 - n2)) : 0;
        int dif = (nx * lx + ny * ly + nz * lz) >> 8; if (dif < 0) dif = 0;
        // the reflection of the bright dish around it, and a sharp highlight
        int hx = nx - lx, hy = ny - ly, h2 = (hx * hx + hy * hy) >> 8;
        int spec = h2 < 40 ? (40 - h2) * 6 : 0;
        int base = 60 + (dif * 150 >> 8) + (nz < 90 ? (90 - nz) : 0);
        int r = (stR * base >> 8) + spec, g = (stG * base >> 8) + spec, b = (stB * base >> 8) + spec;
        if (north) { r += r >> 4; g += g >> 4; b += b >> 4; }
        int cov = ((R + 12) * (R + 12) - d2) >> 4; cov = cov > 256 ? 256 : cov;
        blend(fb, x, y, r, g, b, cov);
      }
  }
  void rod(uint16_t* fb) {
    int x0 = ((nX < sX ? nX : sX) >> 4) - 2, x1 = ((nX > sX ? nX : sX) >> 4) + 2;
    int y0 = ((nY < sY ? nY : sY) >> 4) - 2, y1 = ((nY > sY ? nY : sY) >> 4) + 2;
    int len = (int)(HALF * 2 * 16);
    for (int y = y0 < 0 ? 0 : y0; y <= y1 && y < gfx::W; y++)
      for (int x = x0 < 0 ? 0 : x0; x <= x1 && x < gfx::W; x++) {
        int dx = (x << 4) + 8 - sX, dy = (y << 4) + 8 - sY;
        int al = (dx * ux + dy * uy) >> 14, ac = (dx * uy - dy * ux) >> 14;   // Q4
        if (al < 0 || al > len) continue;
        int aa = ac < 0 ? -ac : ac;
        int cov = (int)(1.6f * 16) + 8 - aa; if (cov <= 0) continue;
        cov = cov * 16; if (cov > 256) cov = 256;
        int sh = 150 - (ac * 40 >> 4);   // a rounded rod: lit from the upper side
        blend(fb, x, y, stR * sh >> 8, stG * sh >> 8, stB * sh >> 8, cov);
      }
  }

  // ---- colour (setup) -----------------------------------------------------------------------------------------
  void buildColours(int cwi) {
    const gfx::Colorway& cw = gfx::colorway(cwi);
    for (int q = 0; q <= 1600; q++) {
      float r = sqrtf(q * 4.0f) / 80.0f, bowl = 1.0f - 0.45f * r * r;
      float lip = expf(-((r - 0.965f) / 0.018f) * ((r - 0.965f) / 0.018f));   // the dish's rim
      for (int ch = 0; ch < 3; ch++) {
        float v = (cw.field[ch] * 0.6f + cw.deep[ch] * 0.32f) * bowl + cw.deep[ch] * 0.5f * lip;
        (ch == 0 ? bgR : ch == 1 ? bgG : bgB)[q] = (uint8_t)to8(v);
      }
    }
    for (int i = 0; i < 256; i++) {
      float t = i / 255.0f;
      for (int ch = 0; ch < 3; ch++) {
        float D = cw.deep[ch], B = cw.bright[ch], v;
        float M = D * 0.35f + B * 0.45f, T = B + (1.0f - B) * 0.5f;
        v = t < 0.55f ? M * powf(t / 0.55f, 1.4f) : M + (T - M) * ((t - 0.55f) / 0.45f);
        (ch == 0 ? rpR : ch == 1 ? rpG : rpB)[i] = (uint8_t)to8(v);
      }
    }
    stR = to8(0.55f + 0.45f * cw.bright[0]); stG = to8(0.55f + 0.45f * cw.bright[1]); stB = to8(0.55f + 0.45f * cw.bright[2]);
  }
};
