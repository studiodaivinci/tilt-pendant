// Mode "jellyfish": a moon jelly lives in the stone (design notes, batch 3, section 25). Side view, slightly
// from below. The bell is a radial profile (a half-ellipse dome over its foreshortened rim ellipse) that contracts
// ~25% narrower and taller on each pulse; the contraction gives thrust along the bell's axis, and the axis rights
// itself toward up (jellies are bottom-heavy), so a lean turns the jelly and its path. The water lags the pendant: a
// high-passed down vector is the current, so a sway drifts the jelly sideways and streams its arms. Four frilled oral
// arms and sixteen rim tentacles are Verlet chains (Q8 px, linearised Jakobsen constraints: no square roots, no
// divides); ~26 specks of marine snow show the water. The pulse slows when the wearer is still (~4.5 s) and quickens
// a little after movement (~2.8 s). A shake: one startled hard pulse, and the snow swirls.
// Everything is rasterised as light into an 8-bit buffer in step(); draw() maps it through an additive colour ramp
// over the water and the dome. A few hundred floats per frame (the bell's pose); the per-pixel and per-node work is
// integer. Memory: ~38 KB, one block.
#pragma once
#include <math.h>
#include <string.h>
#include "../mode.h"
#include "../gfx.h"

class JellyfishMode : public anim::Mode {
 public:
  JellyfishMode() {
    for (int i = 0; i < PK_N; i++) {
      int c5 = i >> 3, c6 = i >> 2;
      if (c5 > 31) c5 = 31;
      if (c6 > 63) c6 = 63;
      pkR[i] = sw((uint16_t)(c5 << 11)); pkG[i] = sw((uint16_t)(c6 << 5)); pkB[i] = sw((uint16_t)c5);
    }
    // the bell, by q = (normalised radius)^2 in Q8 (256 = the silhouette)
    for (int q = 0; q < 512; q++) {
      float f = q / 256.0f;
      float in = 9.0f + 20.0f * f + 125.0f * smooth(0.72f, 0.99f, f);       // dim glass, a fresnel rise at the edge
      domeT[q] = (uint8_t)clampi((int)(in * (1.0f - smooth(1.0f, 1.11f, f))), 0, 255);
      float m = expf(-(f - 0.97f) * (f - 0.97f) / (2 * 0.04f * 0.04f));     // the margin, a thin bright line
      subT[q] = (uint8_t)clampi((int)(13.0f * (1.0f - smooth(0.92f, 1.02f, f)) + 115.0f * m), 0, 255);
      backT[q] = (uint8_t)clampi((int)(34.0f * m), 0, 255);                  // the rim's far half, through the glass
    }
    // a gonad ring by d^2 (Q12 of the bell's half-width^2): a soft ring of radius 0.15
    for (int d = 0; d < 512; d++) {
      float r = sqrtf(d / 4096.0f);
      gonT[d] = (uint8_t)(78.0f * expf(-(r - 0.14f) * (r - 0.14f) / (2 * 0.05f * 0.05f)));
    }
    // an oral arm's disc by d^2 / r^2 (Q8): translucent, brighter at the edge
    for (int q = 0; q < 384; q++) {
      float f = q / 256.0f;
      armT[q] = (uint8_t)clampi((int)((34.0f + 62.0f * f * f) * (1.0f - smooth(0.80f, 1.25f, f))), 0, 255);
    }
    for (int r = 1; r < 80; r++) invR2[r] = (uint16_t)(65536 / (r * r));
    invR2[0] = 65535;
  }
  const char* name() const override { return "jellyfish"; }

  void setup(const anim::Setup& s) override {
    dome.setup(s.upX, s.upY, s.rtX, s.rtY);
    restX = (float)-s.upX; restY = (float)-s.upY;
    buildColours(s.colorway);
    if (!started) {
      float m = sqrtf(s.downX * s.downX + s.downY * s.downY);
      dx = m > 0.3f ? s.downX / m : restX; dy = m > 0.3f ? s.downY / m : restY;
      dsx = dx; dsy = dy; lux = -dx; luy = -dy;
      ang = atan2f(-dy, -dx);
      px = dx * 6.0f; py = dy * 6.0f;
      ph = 4.2f; period = 4.5f;   // the first pulse just after the switch, so it is resting by 3 s
      bellPose(0.0f);
      for (int k = 0; k < NC; k++) {   // hanging straight down from their anchors
        int L = k < NT ? LT : LA;
        for (int i = 0; i < NN; i++) {
          X[k][i] = OX[k][i] = anX[k] + (int32_t)(dx * L * i);
          Y[k][i] = OY[k][i] = anY[k] + (int32_t)(dy * L * i);
        }
      }
      uint32_t r = 0x9E3779B9u;
      for (int i = 0; i < NS; i++) {
        r = xs(r); float a = (r >> 8) * (6.2831853f / 16777216.0f);
        r = xs(r); float rr = 72.0f * sqrtf((r >> 8) / 16777216.0f);
        snX[i] = (int32_t)(cosf(a) * rr * 256); snY[i] = (int32_t)(sinf(a) * rr * 256);
        r = xs(r); snB[i] = (uint8_t)(22 + (r >> 27) * 2);
      }
      started = true;
    }
  }

  void step(const anim::Input& in) override {
    float dt = in.dt > 0.1f ? 0.1f : (in.dt < 0.005f ? 0.005f : in.dt);
    tsec += dt;
    // down, softened toward the rest when the pendant lies flat
    float m = sqrtf(in.gx * in.gx + in.gy * in.gy), wgt = smooth(0.25f, 0.6f, m);
    float ndx = m > 1e-3f ? in.gx / m : restX, ndy = m > 1e-3f ? in.gy / m : restY;
    ndx = restX + (ndx - restX) * wgt; ndy = restY + (ndy - restY) * wgt;
    float nm = sqrtf(ndx * ndx + ndy * ndy); if (nm < 1e-3f) { ndx = restX; ndy = restY; nm = 1; }
    dx = ndx / nm; dy = ndy / nm;
    // the water lags the pendant: it sloshes toward the new down, then comes to rest (~1 s)
    float ks = 1.0f - expf(-dt / 0.8f);
    dsx += (dx - dsx) * ks; dsy += (dy - dsy) * ks;
    float tcx = CUR * (dx - dsx), tcy = CUR * (dy - dsy), tcm = sqrtf(tcx * tcx + tcy * tcy);
    if (tcm > CURMAX) { tcx *= CURMAX / tcm; tcy *= CURMAX / tcm; }   // a quick turn drifts it, never flings it
    float kc = 1.0f - expf(-dt / 0.3f);
    curX += (tcx - curX) * kc; curY += (tcy - curY) * kc;
    float ku = 1.0f - expf(-dt / 0.6f);   // the bell rights toward a calmer up (a shake doesn't spin it)
    lux += (-dx - lux) * ku; luy += (-dy - luy) * ku;
    // movement quickens the pulse; stillness slows it again over ~10 s
    float mv = sqrtf((dx - dsx) * (dx - dsx) + (dy - dsy) * (dy - dsy)) * 8.0f + in.shake;
    if (mv > 1) mv = 1;
    act += (mv > act ? (mv - act) * (1.0f - expf(-dt / 0.6f)) : (mv - act) * (1.0f - expf(-dt / 10.0f)));
    float targetP = 4.5f - 1.7f * act;
    period += (targetP - period) * (1.0f - expf(-dt / 2.0f));
    // the pulse: a 0.9 s contraction, a slow relaxation
    float upA = atan2f(luy, lux);
    float along = -(px * dx + py * dy), across = px * -dy + py * dx;   // toward up; across (up's left on screen)
    ph += dt;
    if (cool > 0) cool -= dt;
    if (in.shake > 0.45f && cool <= 0 && ph > 0.6f) { ph = 0; strong = 2.2f; cool = 3.5f; turb = 1.0f; }
    // how far it could swim before the rim, along its axis: near the rim it rests and sinks a little
    float pax = px * cosf(ang) + py * sinf(ang), disc = pax * pax - (px * px + py * py) + 62.0f * 62.0f;
    float room = -pax + sqrtf(disc > 0 ? disc : 0);
    float rest = (room - 30.0f) / 16.0f; rest = rest < 0.08f ? 0.08f : (rest > 1 ? 1 : rest);
    if (ph >= period) { ph -= period; strong = rest; }
    (void)along;
    float c = ph < 0.9f ? 0.5f - 0.5f * cosf(3.14159265f * ph / 0.9f)
                        : 0.5f + 0.5f * cosf(3.14159265f * fminf(1.0f, (ph - 0.9f) / 1.9f));
    c *= 0.55f + 0.45f * fminf(1.0f, strong);
    float dc = c - cPrev; cPrev = c;
    // the axis rights itself toward up, wandering a little so it swims a slow loop
    float curA = curX * -dy + curY * dx;   // the current across: its arms drift with it, its top leans against it
    // (positive angles turn the top toward up's right, so both terms below steer back: toward the centre, upstream)
    float target = upA + 0.30f * sinf(tsec * 0.13f) + 0.16f * sinf(tsec * 0.071f + 1.3f) + fmaxf(-0.3f, fminf(0.3f, 0.012f * across + 0.026f * curA));
    float e = target - ang;
    while (e > 3.14159265f) e -= 6.2831853f;
    while (e < -3.14159265f) e += 6.2831853f;
    angV += (e * 3.2f - angV * 2.6f) * dt;
    ang += angV * dt;
    float ax = cosf(ang), ay = sinf(ang);
    float th = dc * THRUST * strong * (rest < 1 ? 0.3f + 0.7f * rest : 1.0f);
    if (dc > 0) { vx += ax * th; vy += ay * th; }
    vx += dx * SINK * dt; vy += dy * SINK * dt;
    float kd = 1.0f - expf(-dt / 0.5f);
    vx += (curX - vx) * kd; vy += (curY - vy) * kd;
    float r = sqrtf(px * px + py * py);
    if (r > 36.0f) { vx -= px / r * (r - 36.0f) * 5.0f * dt; vy -= py / r * (r - 36.0f) * 5.0f * dt; }
    px += vx * dt; py += vy * dt;
    bellPose(c);

    // the chains: Verlet toward the water's velocity, a weak pull toward down, the anchors on the rim
    int wqx = (int)(curX * dt * 256.0f), wqy = (int)(curY * dt * 256.0f);
    int kq = (int)(65536.0f * (1.0f - expf(-dt / 0.45f)));
    int gq = (int)(34.0f * dt * dt * 256.0f * 16.0f);   // Q12 of a Q8 px/frame^2
    int gxq = (int)(gq * dx), gyq = (int)(gq * dy);
    int amb = (int)(4.0f * dt * 256.0f);   // a slow lateral undulation in the water, so the threads sway
    int cdx = (int)(-dy * 16384), cdy = (int)(dx * 16384);
    uint16_t wph = (uint16_t)(int)(tsec * 1.1f * 10430.0f);
    for (int k = 0; k < NC; k++) {
      int32_t* x = X[k]; int32_t* y = Y[k]; int32_t* ox = OX[k]; int32_t* oy = OY[k];
      ox[0] = x[0]; oy[0] = y[0]; x[0] = anX[k]; y[0] = anY[k];
      for (int i = 1; i < NN; i++) {
        int vx2 = x[i] - ox[i], vy2 = y[i] - oy[i];
        int wv = (gfx::isin((uint16_t)(wph - i * 6500 + k * 11000)) * amb) >> 14;
        vx2 += (int)(((int64_t)(wqx + ((wv * cdx) >> 14) - vx2) * kq) >> 16);
        vy2 += (int)(((int64_t)(wqy + ((wv * cdy) >> 14) - vy2) * kq) >> 16);
        ox[i] = x[i]; oy[i] = y[i];
        x[i] += vx2 + (gxq >> 12); y[i] += vy2 + (gyq >> 12);
      }
      const int L = k < NT ? LT : LA;
      const int32_t L2 = (L * L) >> 8;
      const int64_t K = ((int64_t)1 << 32) / (4 * L2);
      for (int it = 0; it < 3; it++)
        for (int i = 0; i + 1 < NN; i++) {
          int ddx = clampi(x[i + 1] - x[i], -12000, 12000), ddy = clampi(y[i + 1] - y[i], -12000, 12000);
          int32_t d2 = (int32_t)(((int64_t)ddx * ddx + (int64_t)ddy * ddy) >> 8);
          int f = (int)(((int64_t)(L2 - d2) * K) >> 16);
          f = clampi(f, -16384, 16384);
          int cx = (int)(((int64_t)ddx * f) >> 16), cy = (int)(((int64_t)ddy * f) >> 16);
          if (i == 0) { x[1] += 2 * cx; y[1] += 2 * cy; }
          else { x[i] -= cx; y[i] -= cy; x[i + 1] += cx; y[i + 1] += cy; }
        }
      for (int i = 1; i + 1 < NN; i++) {   // a little stiffness
        x[i] += (((x[i - 1] + x[i + 1]) >> 1) - x[i]) >> 3;
        y[i] += (((y[i - 1] + y[i + 1]) >> 1) - y[i]) >> 3;
      }
    }
    // marine snow drifts with the water and sinks; a shake swirls it
    turb *= expf(-dt / 0.9f);
    int sinkq = (int)(1.6f * dt * 256.0f);
    int tq = (int)(turb * 22.0f * dt * 256.0f);
    uint16_t pa = (uint16_t)(int)(tsec * 1.7f * 10430.0f), pb = (uint16_t)(int)(tsec * 1.3f * 10430.0f + 20000);
    for (int i = 0; i < NS; i++) {
      snX[i] += wqx + (int)(sinkq * dx); snY[i] += wqy + (int)(sinkq * dy);
      if (tq) {
        snX[i] += (gfx::isin((uint16_t)(pa + (snY[i] >> 8) * 700)) * tq) >> 14;
        snY[i] += (gfx::icos((uint16_t)(pb - (snX[i] >> 8) * 600)) * tq) >> 14;
      }
      int sx = snX[i] >> 8, sy = snY[i] >> 8;
      if (sx * sx + sy * sy > 76 * 76) { snX[i] = -snX[i] * 7 / 8; snY[i] = -snY[i] * 7 / 8; }
    }
    rasterise(c);
  }

  void draw(uint16_t* fb) override {
    const gfx::RoundMask& msk = gfx::mask();
    const int vxq = (int)(dx * 16384.0f), vyq = (int)(dy * 16384.0f);
    for (int y = 0; y < gfx::W; y++) {
      uint16_t* o = fb + y * gfx::W;
      int L = msk.L[y], R = msk.R[y];
      if (L > R) { memset(o, 0, gfx::W * 2); continue; }
      for (int x = 0; x < L; x++) o[x] = 0;
      for (int x = R + 1; x < gfx::W; x++) o[x] = 0;
      const uint8_t* lp = lum + y * gfx::W;
      int rx = 2 * L - 159, ry = 2 * y - 159, hy = dome.hly[y] * 26;
      int32_t v = rx * vxq + ry * vyq;
      const uint8_t* bay = gfx::BAYER[y & 3];
      for (int x = L; x <= R; x++, rx += 2, v += 2 * vxq) {
        int q = (rx * rx + ry * ry) >> 4; if (q > 1600) q = 1600;
        int hl = (dome.hlx[x] * hy) >> 16, sh = dome.vig[q];
        int vi = (v >> 15) + 80; vi = vi < 0 ? 0 : (vi > 159 ? 159 : vi);
        int l = lp[x];
        int r = wR[vi] + aR[l], g = wG[vi] + aG[l], b = wB[vi] + aB[l];
        r = ((r * sh) >> 8) + hl; g = ((g * sh) >> 8) + hl; b = ((b * sh) >> 8) + hl;
        int d = bay[x & 3], d1 = d >> 1;
        o[x] = pkR[r + d1] | pkG[g + (d >> 2)] | pkB[b + d1];
      }
    }
  }

 private:
  static const int NT = 16, NA = 4, NC = NT + NA, NN = 11, NS = 26, PK_N = 420;
  static const int LT = 4 * 256 + 96, LA = 3 * 256 + 160;  // segment lengths, Q8 px: tentacles 4.4, arms 3.6
  static constexpr float W0 = 25.0f, H0 = 19.0f;           // the relaxed bell: half-width, height (px)
  static constexpr float CUR = 130.0f, CURMAX = 26.0f;      // px/s of current per unit of high-passed down; its cap
  static constexpr float THRUST = 30.0f, SINK = 3.2f;      // px/s per full contraction; px/s^2 of sinking

  uint8_t lum[gfx::W * gfx::W];
  int32_t X[NC][NN], Y[NC][NN], OX[NC][NN], OY[NC][NN];
  int32_t anX[NC], anY[NC];
  int32_t snX[NS], snY[NS]; uint8_t snB[NS];
  uint8_t domeT[512], subT[512], backT[512], gonT[512], armT[384];
  uint16_t invR2[80];
  uint8_t wR[160], wG[160], wB[160];
  uint16_t aR[256], aG[256], aB[256];
  uint16_t pkR[PK_N], pkG[PK_N], pkB[PK_N];
  gfx::Dome dome;

  float restX = 0, restY = 1, dx = 0, dy = 1, dsx = 0, dsy = 1, curX = 0, curY = 0, act = 0, period = 4.5f;
  float lux = 0, luy = -1, tsec = 0, ph = 0, cPrev = 0, strong = 1, cool = 0, turb = 0;
  float px = 0, py = 0, vx = 0, vy = 0, ang = -1.5707963f, angV = 0;
  // this frame's bell, for the raster: rim centre (Q8 px from the screen centre), axis and size
  float bw = W0, bh = H0, be = 5, bax = 0, bay = -1;
  bool started = false;

  static uint16_t sw(uint16_t c) { return (uint16_t)((c >> 8) | (c << 8)); }
  static int clampi(int v, int a, int b) { return v < a ? a : (v > b ? b : v); }
  static float smooth(float e0, float e1, float x) { float t = (x - e0) / (e1 - e0); t = t < 0 ? 0 : (t > 1 ? 1 : t); return t * t * (3 - 2 * t); }
  static uint32_t xs(uint32_t r) { r ^= r << 13; r ^= r >> 17; r ^= r << 5; return r; }

  // the bell's size and the arms' anchors for contraction c (0 relaxed .. 1 contracted)
  void bellPose(float c) {
    bw = W0 * (1.0f - 0.25f * c); bh = H0 * (1.0f + 0.30f * c); be = 0.26f * bw;
    bax = cosf(ang); bay = sinf(ang);
    float nx = -bay, ny = bax;
    for (int k = 0; k < NC; k++) {
      float u, v;
      if (k < NT) {
        float a = 6.2831853f * (k + 0.5f) / NT;
        u = bw * 0.96f * cosf(a); v = -be * sinf(a);
      } else {
        float a = 0.785398f + 1.5707963f * (k - NT);
        u = bw * 0.16f * cosf(a); v = -0.1f * bh - be * 0.2f * sinf(a);
      }
      anX[k] = (int32_t)((px + u * nx + v * bax) * 256.0f);
      anY[k] = (int32_t)((py + u * ny + v * bay) * 256.0f);
    }
  }

  static inline void addSat(uint8_t& p, int v) { int s = p + v; p = (uint8_t)(s > 255 ? 255 : s); }

  void splat(int32_t cx, int32_t cy, int val) {   // a bilinear point of light, Q8 px from the centre
    cx += (80 << 8) - 128; cy += (80 << 8) - 128;
    int x0 = cx >> 8, y0 = cy >> 8, fx = cx & 255, fy = cy & 255;
    if (x0 < 0 || y0 < 0 || x0 > 158 || y0 > 158) return;
    uint8_t* p = lum + y0 * gfx::W + x0;
    addSat(p[0], ((256 - fx) * (256 - fy) * val) >> 16); addSat(p[1], (fx * (256 - fy) * val) >> 16);
    addSat(p[gfx::W], ((256 - fx) * fy * val) >> 16); addSat(p[gfx::W + 1], (fx * fy * val) >> 16);
  }

  void disc(int32_t cx, int32_t cy, int rq4) {   // an arm's soft disc, max-merged; rq4: radius in 1/16 px
    if (rq4 < 6) rq4 = 6;
    if (rq4 > 79) rq4 = 79;
    int rr = (rq4 >> 4) + 2;
    int ix = (cx >> 8) + 80, iy = (cy >> 8) + 80;
    int inv = invR2[rq4];
    for (int y = iy - rr; y <= iy + rr; y++) {
      if (y < 0 || y > 159) continue;
      int ey = ((y - 80) << 8) + 128 - cy;
      for (int x = ix - rr; x <= ix + rr; x++) {
        if (x < 0 || x > 159) continue;
        int ex = ((x - 80) << 8) + 128 - cx;
        int q = (int)(((uint32_t)(ex * ex + ey * ey) >> 8) * (uint32_t)inv >> 16);   // (d / r)^2, Q8
        if (q >= 384) continue;
        uint8_t v = armT[q];
        if (v > lum[y * gfx::W + x]) lum[y * gfx::W + x] = v;
      }
    }
  }

  void rasterise(float c) {
    memset(lum, 0, sizeof lum);
    // oral arms: frilled ribbons of soft discs, swelling and thinning along their length
    uint16_t fr = (uint16_t)(int)(tsec * 0.9f * 10430.0f);
    for (int k = NT; k < NC; k++) {
      const int32_t* x = X[k]; const int32_t* y = Y[k];
      for (int i = 0; i + 1 < NN; i++)
        for (int s = 0; s < 3; s++) {
          int32_t cx = x[i] + (((x[i + 1] - x[i]) * s) / 3), cy = y[i] + (((y[i + 1] - y[i]) * s) / 3);
          int j = i * 3 + s;
          int base = 46 - j;   // Q4 px: ~2.9 px at the root, thinner toward the tip, frilled
          int fl = gfx::isin((uint16_t)(fr + j * 9800 + k * 13000));
          disc(cx, cy, base + ((base * fl) >> 15) * 2 / 5);
        }
    }
    // rim tentacles: thin dim threads
    for (int k = 0; k < NT; k++) {
      const int32_t* x = X[k]; const int32_t* y = Y[k];
      for (int i = 0; i + 1 < NN; i++) {
        int val = 40 - i * 3;
        for (int s = 0; s < 6; s++)
          splat(x[i] + (((x[i + 1] - x[i]) * s) / 6), y[i] + (((y[i + 1] - y[i]) * s) / 6), val);
      }
    }
    for (int i = 0; i < NS; i++) splat(snX[i], snY[i], snB[i]);
    // the bell: per pixel in its box, in its own frame (u across, v toward its top)
    float nx = -bay, ny = bax;
    int nxq = (int)(nx * 16384), nyq = (int)(ny * 16384), axq = (int)(bax * 16384), ayq = (int)(bay * 16384);
    int iw = (int)(16.0f / bw * 65536.0f), ih = (int)(16.0f / bh * 65536.0f), ie = (int)(16.0f / be * 65536.0f);
    float gs = 0.40f * bw;   // the gonads' disc, foreshortened
    int ig = (int)(16.0f / gs * 65536.0f);
    int v0 = (int)(0.34f * bh * 256.0f);
    float R = (bw > bh ? bw : bh) + 2.0f;
    int x0 = (int)floorf(80 + px - R), x1 = (int)ceilf(80 + px + R), y0 = (int)floorf(80 + py - R), y1 = (int)ceilf(80 + py + R);
    if (x0 < 0) x0 = 0; if (y0 < 0) y0 = 0; if (x1 > 159) x1 = 159; if (y1 > 159) y1 = 159;
    int32_t pcx = (int32_t)(px * 256.0f), pcy = (int32_t)(py * 256.0f);
    int gc = (int)(0.27f * 4096);   // the four rings' centres, Q12 of the disc
    (void)c;
    for (int y = y0; y <= y1; y++) {
      int ey = ((y - 80) << 8) + 128 - pcy;
      uint8_t* row = lum + y * gfx::W;
      for (int x = x0; x <= x1; x++) {
        int ex = ((x - 80) << 8) + 128 - pcx;
        int u8 = (ex * nxq + ey * nyq) >> 14, v8 = (ex * axq + ey * ayq) >> 14;
        int U = (u8 * iw) >> 16;   // Q12 of the half-width
        int val;
        int Ve = (v8 * ie) >> 16, q2 = (U * U + Ve * Ve) >> 16;
        if (v8 >= 0) {
          int V = (v8 * ih) >> 16, q = (U * U + V * V) >> 16;
          if (q >= 512) continue;
          val = domeT[q];
          if (q2 < 512) val += backT[q2];
          if (q < 250) {   // the four gonad rings, a soft clover on the bell's floor
            int gy = ((v8 - v0) * ig) >> 16;
            int ax2 = U < 0 ? -U : U, ay2 = gy < 0 ? -gy : gy;
            int ddx = ax2 - gc, ddy = ay2 - gc;
            int d = (ddx * ddx + ddy * ddy) >> 12;
            if (d < 512) val += (gonT[d] * (256 - q)) >> 8;
          }
        } else {
          if (q2 >= 512) continue;
          val = subT[q2];
        }
        addSat(row[x], val);
      }
    }
  }

  struct C3 { float r, g, b; };
  static C3 mixc(C3 a, C3 b, float t) { return {a.r + (b.r - a.r) * t, a.g + (b.g - a.g) * t, a.b + (b.b - a.b) * t}; }
  static int to8(float v) { int i = (int)(v * 255.0f + 0.5f); return i < 0 ? 0 : (i > 255 ? 255 : i); }

  void buildColours(int cwi) {
    const gfx::Colorway& cw = gfx::colorway(cwi);
    const C3 F = {cw.field[0], cw.field[1], cw.field[2]}, D = {cw.deep[0], cw.deep[1], cw.deep[2]};
    const C3 B = {cw.bright[0], cw.bright[1], cw.bright[2]};
    for (int i = 0; i < 160; i++) {   // the water by position toward down: a little light from up, near black below
      float t = smooth(0.0f, 1.0f, i / 159.0f);
      C3 c = mixc(mixc(F, D, 0.25f), mixc(F, {0, 0, 0}, 0.55f), t);
      wR[i] = (uint8_t)to8(c.r); wG[i] = (uint8_t)to8(c.g); wB[i] = (uint8_t)to8(c.b);
    }
    for (int l = 0; l < 256; l++) {   // light -> added colour: deep glass, then bright, the hottest toward white
      float t = l / 255.0f;
      float sd = fminf(1.0f, t * 3.5f) * (1.0f - 0.55f * t), sb = powf(t, 1.25f) * 1.05f, sw2 = fmaxf(0.0f, t - 0.72f) * 0.55f;
      aR[l] = (uint16_t)to8(D.r * sd + B.r * sb + sw2); aG[l] = (uint16_t)to8(D.g * sd + B.g * sb + sw2);
      aB[l] = (uint16_t)to8(D.b * sd + B.b * sb + sw2);
    }
  }
};
