// Mode "prism": a small glass prism fixed to the glass a little above the centre, apex toward up; a thin pale beam
// falls on it from world up, and the prism fans it into a band of colour within the colourway (design notes,
// batch 3, section 31). A lean changes the angle of incidence (a +-8 degree sway turns the beam ~+-16 degrees,
// boosted), so the fan swings and opens and closes; where it lands on the rim of the glass it glows as an arc. At a
// big lean the light totally reflects inside the prism: the fan dies and a reflected beam leaves another face (the
// twist). The faint reflection off the entry face brightens toward grazing. Dust motes drift, lit only in the beam;
// a shake swirls them.
//
// Technique: per frame (float, ~20 rays): exact Snell's law at every face for 20 wavelengths (index 1.46-1.66,
// exaggerated dispersion), Fresnel transmission, total internal reflection, up to three bounces; the rays leaving
// each face are grouped into a fan (origin, edge directions, a 64-step colour table by angle). Per pixel (integer,
// incremental): the beam's distance (a profile table), each fan's two edge functions -> angle bucket through a
// reciprocal table, a light gain by radius (the rim arc), over a baked level map (the field, the glass, its edges)
// and the dome. Hue: the colourway's bright +-50 degrees (ember: crimson to gold).
// Memory: ~40 KB, one block.
#pragma once
#include <math.h>
#include <string.h>
#include "../mode.h"
#include "../gfx.h"

class PrismMode : public anim::Mode {
 public:
  PrismMode() {
    for (int i = 0; i < PK_N; i++) {
      int c5 = i >> 3, c6 = i >> 2;
      if (c5 > 31) c5 = 31;
      if (c6 > 63) c6 = 63;
      pkR[i] = sw16((uint16_t)(c5 << 11)); pkG[i] = sw16((uint16_t)(c6 << 5)); pkB[i] = sw16((uint16_t)c5);
    }
    for (int i = 0; i < 2048; i++) invT[i] = (uint16_t)(i < 2 ? 0 : 65536 / i);
    for (int i = 0; i < 24; i++) {   // the beam across, quarter px
      float d = i / 4.0f, a = d / 0.75f, b = d / 2.4f;
      beamT[i] = (uint8_t)lroundf(200.0f * expf(-a * a) + 55.0f * expf(-b * b));
    }
    for (int i = 0; i < 64; i++) fadeT[i] = (uint8_t)lroundf(255.0f * (i / 63.0f) * (i / 63.0f) * (3 - 2 * i / 63.0f));
    for (int q = 0; q <= 1600; q++) {   // the fan's light by radius: soft in the air, an arc on the rim
      float r = sqrtf(q * 4.0f), e = (r - 75.5f) / 4.8f;   // a soft glowing arc where it lands
      gainT[q] = (int16_t)lroundf(100.0f + 10.0f * (r / 80.0f) + 250.0f * expf(-e * e));
    }
    for (int i = 0; i < 64; i++) { float d = i / 8.0f; gaussT[i] = (uint8_t)lroundf(255.0f * expf(-d * d)); }
    for (int i = 0; i < 64; i++) g2T[i] = (uint8_t)lroundf(255.0f * expf(-i / 16.0f));
    uint32_t r = 0x2545F491u;
    for (int i = 0; i < ND; i++) {
      r ^= r << 13; r ^= r >> 17; r ^= r << 5; du[i] = -16.0f + 50.0f * ((r >> 8) & 1023) / 1023.0f;
      r ^= r << 13; r ^= r >> 17; r ^= r << 5; dv[i] = 18.0f + 64.0f * ((r >> 8) & 1023) / 1023.0f;
      dvu[i] = dvv[i] = 0;
    }
  }
  const char* name() const override { return "prism"; }

  void setup(const anim::Setup& s) override {
    dome.setup(s.upX, s.upY, s.rtX, s.rtY);
    bool reorient = !baked || s.upX != upX || s.upY != upY || s.rtX != rtX || s.rtY != rtY;
    upX = s.upX; upY = s.upY; rtX = s.rtX; rtY = s.rtY;
    if (reorient) { bake(); baked = true; }
    buildColours(s.colorway);
    if (!started) { held = ang = beamAngle(s.downX, s.downY); started = true; }
    trace();
  }

  void step(const anim::Input& in) override {
    float dt = in.dt > 0.1f ? 0.1f : (in.dt < 0 ? 0 : in.dt);
    float tgt = beamAngle(in.gx, in.gy), d = tgt - held;
    const float PLAY = 0.006f;   // ~0.35 degrees of play: tremor doesn't stir the fan
    if (d > PLAY) held += d - PLAY; else if (d < -PLAY) held += d + PLAY;
    ang += (held - ang) * (1.0f - expf(-dt / 0.20f));
    // dust: a slow random walk, swirled by a shake
    float sk = in.shake > 1.5f ? 1.5f : in.shake;
    swirl = swirl * expf(-dt / 0.8f) + (sk > 0.25f ? sk * dt * 9.0f : 0);
    for (int i = 0; i < ND; i++) {
      dvu[i] += (rnd() - 0.5f) * 6.0f * dt - dvu[i] * 0.8f * dt;
      dvv[i] += (rnd() - 0.5f) * 6.0f * dt - dvv[i] * 0.8f * dt - 0.4f * dt;
      float cu = du[i] - 8.0f, cv = dv[i] - 50.0f;   // the swirl turns about the beam's middle
      du[i] += (dvu[i] - swirl * cv * 0.08f) * dt;
      dv[i] += (dvv[i] + swirl * cu * 0.08f) * dt;
      if (du[i] < -18) du[i] += 52; if (du[i] > 34) du[i] -= 52;
      if (dv[i] < 16) dv[i] += 68; if (dv[i] > 84) dv[i] -= 68;
    }
    trace();
  }

  MODE_HOT void draw(uint16_t* fb) override {
    const gfx::RoundMask& msk = gfx::mask();
    for (int y = 0; y < gfx::W; y++) {
      uint16_t* o = fb + y * gfx::W;
      int L = msk.L[y], R = msk.R[y];
      if (L > R) { memset(o, 0, gfx::W * 2); continue; }
      for (int x = 0; x < L; x++) o[x] = 0;
      for (int x = R + 1; x < gfx::W; x++) o[x] = 0;
      int px = 2 * L - 159, py = 2 * y - 159, q2 = px * px + py * py;
      int fx = (L << 8) + 128, fy = (y << 8) + 128;
      int32_t bA = (fx - bm.ox) * bm.ax + (fy - bm.oy) * bm.ay, bC = (fx - bm.ox) * bm.cx + (fy - bm.oy) * bm.cy;
      int32_t lo[2], hi[2];
      for (int f = 0; f < nf; f++) {
        lo[f] = (fx - fan[f].ox) * fan[f].lx + (fy - fan[f].oy) * fan[f].ly;
        hi[f] = (fx - fan[f].ox) * fan[f].hx + (fy - fan[f].oy) * fan[f].hy;
      }
      const uint8_t* lv = level + y * gfx::W;
      const uint8_t* bay = gfx::BAYER[y & 3];
      int hyr = dome.hly[y] * 26;
      for (int x = L; x <= R; x++, q2 += 4 * px + 4, px += 2) {
        int qv = q2 >> 4; if (qv > 1600) qv = 1600;
        const uint8_t* c = baseC[lv[x] & 127];
        int r = c[0], g = c[1], b = c[2];
        if (bA > 0) {
          int ad = (bC < 0 ? -bC : bC) >> 20;
          if (ad < 24) { int k = (beamT[ad] * bm.k) >> 8; r += (bmR * k) >> 8; g += (bmG * k) >> 8; b += (bmB * k) >> 8; }
        }
        bA += bm.sa; bC += bm.sc;
        for (int f = 0; f < nf; f++) {
          int32_t l = lo[f], h = hi[f];
          lo[f] = l + fan[f].sl; hi[f] = h + fan[f].sh;
          if (l <= 0 || h <= 0 || (lv[x] & 128)) continue;
          int s2 = (l + h) >> 20;
          if (s2 < 2) continue;
          int bk = ((l >> 14) * invT[s2 < 2047 ? s2 : 2047]) >> 16;
          if (bk > NB - 1) bk = NB - 1;
          int k = (gainT[qv] * fadeT[s2 < 15 ? s2 * 4 : 63]) >> 8;
          r += (fan[f].cr[bk] * k) >> 8; g += (fan[f].cg[bk] * k) >> 8; b += (fan[f].cb[bk] * k) >> 8;
        }
        int s = dome.vig[qv], hl = (dome.hlx[x] * hyr) >> 16;
        r = ((r * s) >> 8) + hl; g = ((g * s) >> 8) + hl; b = ((b * s) >> 8) + hl;
        if (r > 400) r = 400; if (g > 400) g = 400; if (b > 400) b = 400;
        int dd = bay[x & 3], dh = dd >> 1;
        o[x] = pkR[r + dh] | pkG[g + (dd >> 2)] | pkB[b + dh];
      }
    }
    // inside the glass: the light's path, the entry glint; the dust in the beam
    for (int i = 0; i < nseg; i++) segment(fb, seg[i][0], seg[i][1], seg[i][2], seg[i][3], segK[i]);
    dot(fb, hitX, hitY, 2.2f, 210);
    for (int i = 0; i < ND; i++) {
      float pu = du[i] - hu, pv = dv[i] - hv;
      float along = -(pu * bdu + pv * bdv), across = pu * bdv - pv * bdu;
      if (along < 2.0f) continue;
      float e = across / 1.6f;
      if (e * e > 6.0f) continue;
      int k = (int)(255.0f * expf(-e * e));
      float sx, sy; toScreen(du[i], dv[i], sx, sy);
      dot(fb, sx, sy, 0.9f, k);
    }
  }

 private:
  static const int PK_N = 420, NW = 20, NB = 64, ND = 36;
  static constexpr float SIDE = 46.0f, CY = 14.0f;   // the prism's side and its centroid above the centre, px
  static constexpr float N0 = 1.45f, N1 = 1.75f;     // index for the reddest and the bluest wavelength

  struct Fan {   // one fan of rays leaving a face, in screen Q8 / Q14 terms
    int32_t ox, oy, lx, ly, hx, hy, sl, sh;
    int16_t cr[NB], cg[NB], cb[NB];
  };
  struct Beam { int32_t ox, oy, ax, ay, cx, cy, sa, sc; int k; };

  uint8_t level[gfx::W * gfx::W];   // baked: 0..~30 field, the glass and its edges above
  uint8_t baseC[128][3];
  uint16_t invT[2048];
  uint8_t beamT[24], fadeT[64], gaussT[64], g2T[64];
  int16_t gainT[1601];
  uint16_t pkR[PK_N], pkG[PK_N], pkB[PK_N];
  uint8_t spec[NW][3];               // each wavelength's colour
  int bmR = 0, bmG = 0, bmB = 0, pathR = 0, pathG = 0, pathB = 0;
  Fan fan[2];
  int nf = 0;
  Beam bm;
  float seg[6][4];                    // light paths inside the glass and the lit stretches of its faces, screen px
  int segK[6];
  float exU = 0, exV = 0;
  int nseg = 0;
  float hitX = 0, hitY = 0, hu = 0, hv = 0, bdu = 0, bdv = -1;
  float du[ND], dv[ND], dvu[ND], dvv[ND];
  float vu[3], vv[3];                 // the prism's corners (apex, left, right), pendant frame
  gfx::Dome dome;
  float ang = 0, held = 0, swirl = 0;
  uint32_t rng = 0x6C8E9CF5u;
  int upX = 0, upY = -1, rtX = 1, rtY = 0;
  bool baked = false, started = false;

  static uint16_t sw16(uint16_t c) { return (uint16_t)((c >> 8) | (c << 8)); }
  static int to8(float v) { int i = (int)(v * 255.0f + 0.5f); return i < 0 ? 0 : (i > 255 ? 255 : i); }
  float rnd() { rng ^= rng << 13; rng ^= rng >> 17; rng ^= rng << 5; return (rng >> 8) * (1.0f / 16777216.0f); }
  void toScreen(float u, float v, float& x, float& y) const { x = 80.0f + u * rtX + v * upX; y = 80.0f + u * rtY + v * upY; }

  // the beam's angle from straight down in the pendant frame (positive: it travels toward the pendant's left)
  float beamAngle(float gx, float gy) const {
    float a = gx * rtX + gy * rtY, b = -(gx * upX + gy * upY);
    if (a * a + b * b < 0.04f) return 0.0f;
    float t = 1.3f * atan2f(-a, b);   // a +-8 degree sway turns the beam ~+-17 degrees
    return t > 1.3f ? 1.3f : (t < -1.3f ? -1.3f : t);
  }

  // Fresnel transmission, unpolarised, cos of incidence ci and of refraction ct, indices n1 -> n2
  static float fresnelT(float ci, float ct, float n1, float n2) {
    float rs = (n1 * ci - n2 * ct) / (n1 * ci + n2 * ct), rp = (n1 * ct - n2 * ci) / (n1 * ct + n2 * ci);
    return 1.0f - 0.5f * (rs * rs + rp * rp);
  }

  // ---- the optics, per frame (pendant frame, float) ----------------------------------------------------------
  void trace() {
    // faces: 0 left (apex-left), 1 base (left-right), 2 right (right-apex); outward normals
    float fnu[3], fnv[3];
    for (int f = 0; f < 3; f++) {
      int a = f == 0 ? 0 : (f == 1 ? 1 : 2), b = f == 0 ? 1 : (f == 1 ? 2 : 0);
      float eu = vu[b] - vu[a], ev = vv[b] - vv[a], m = sqrtf(eu * eu + ev * ev);
      fnu[f] = ev / m; fnv[f] = -eu / m;   // the corners run counter-clockwise, so (ev, -eu) points out
    }
    bdu = -sinf(ang); bdv = -cosf(ang);   // the beam's direction (down, swung by the lean)
    hu = 0.5f * (vu[2] + vu[0]); hv = 0.5f * (vv[2] + vv[0]);   // it meets the right face at its middle
    toScreen(hu, hv, hitX, hitY);
    float ci = -(bdu * fnu[2] + bdv * fnv[2]);
    // the incoming beam, as a half-line ending at the hit point
    float bsx = -bdu * rtX - bdv * upX, bsy = -bdu * rtY - bdv * upY;   // screen direction back up the beam
    bm.ox = (int32_t)lroundf(hitX * 256.0f); bm.oy = (int32_t)lroundf(hitY * 256.0f);
    bm.ax = (int32_t)lroundf(bsx * 16384.0f); bm.ay = (int32_t)lroundf(bsy * 16384.0f);
    bm.cx = -bm.ay; bm.cy = bm.ax; bm.sa = bm.ax * 256; bm.sc = bm.cx * 256; bm.k = 256;
    nseg = 0; nf = 0;
    if (ci > 0.02f) faceHi(2, hu, hv, 200);   // the entry face lit round the beam
    // per wavelength: emissions (face, point, direction, weight)
    float eu_[NW][3], ev_[NW][3], edu[NW][3], edv[NW][3], ew[NW][3];
    for (int i = 0; i < NW; i++) for (int f = 0; f < 3; f++) ew[i][f] = 0;
    float reflW = 0;
    if (ci > 0.02f) {
      for (int i = 0; i < NW; i++) {
        float n = N0 + (N1 - N0) * i / (NW - 1);
        float eta = 1.0f / n, k = 1.0f - eta * eta * (1.0f - ci * ci), ct = sqrtf(k);
        float tu = eta * bdu + (eta * ci - ct) * fnu[2], tv = eta * bdv + (eta * ci - ct) * fnv[2];
        float w = fresnelT(ci, ct, 1.0f, n);
        if (i == NW / 2) reflW = 1.0f - w;
        float pu = hu, pv = hv;
        int from = 2;
        for (int bounce = 0; bounce < 3 && w > 0.01f; bounce++) {
          // the next face along (pu, pv) + s (tu, tv)
          int hitF = -1; float best = 1e9f;
          for (int f = 0; f < 3; f++) {
            if (f == from) continue;
            int a = f == 0 ? 0 : (f == 1 ? 1 : 2), b = f == 0 ? 1 : (f == 1 ? 2 : 0);
            float den = tu * fnu[f] + tv * fnv[f];
            if (den <= 1e-4f) continue;
            float s = ((vu[a] - pu) * fnu[f] + (vv[a] - pv) * fnv[f]) / den;
            if (s > 0.01f && s < best) { best = s; hitF = f; }
            (void)b;
          }
          if (hitF < 0) break;
          float qu = pu + best * tu, qv = pv + best * tv;
          if (i == NW / 2 && nseg < 4) {   // the middle wavelength's path, drawn inside the glass
            float ax, ay, bx, by; toScreen(pu, pv, ax, ay); toScreen(qu, qv, bx, by);
            seg[nseg][0] = ax; seg[nseg][1] = ay; seg[nseg][2] = bx; seg[nseg][3] = by;
            segK[nseg] = (int)(150.0f * fminf(1.0f, w * 1.3f)); nseg++;
          }
          float c2 = tu * fnu[hitF] + tv * fnv[hitF];            // cos inside, against the outward normal
          float k2 = 1.0f - n * n * (1.0f - c2 * c2);
          float ru = tu - 2.0f * c2 * fnu[hitF], rv = tv - 2.0f * c2 * fnv[hitF];
          if (k2 > 0) {                                           // out, and a part reflects on
            float ct2 = sqrtf(k2), T = fresnelT(c2, ct2, n, 1.0f);
            float ou = n * tu + (ct2 - n * c2) * fnu[hitF], ov = n * tv + (ct2 - n * c2) * fnv[hitF];
            float om = sqrtf(ou * ou + ov * ov);
            if (ew[i][hitF] == 0) { eu_[i][hitF] = qu; ev_[i][hitF] = qv; edu[i][hitF] = ou / om; edv[i][hitF] = ov / om; }
            ew[i][hitF] += w * T;
            w *= 1.0f - T;
          }
          pu = qu; pv = qv; tu = ru; tv = rv; from = hitF;
        }
      }
    } else reflW = 1.0f;
    // the faint reflection off the entry face: one more beam, as a narrow "fan" of its own
    // group the emissions into fans: the two faces carrying the most light
    float tot[3] = {0, 0, 0};
    for (int f = 0; f < 3; f++) for (int i = 0; i < NW; i++) tot[f] += ew[i][f];
    int order[3] = {0, 1, 2};
    for (int a = 0; a < 3; a++) for (int b = a + 1; b < 3; b++) if (tot[order[b]] > tot[order[a]]) { int t = order[a]; order[a] = order[b]; order[b] = t; }
    for (int oi = 0; oi < 3 && nf < 2; oi++) {
      int f = order[oi];
      if (tot[f] < 1.5f) break;   // in wavelength-weights (each ray 0..1)
      // the main fan at full strength; a second one (the bluest light totally reflected off the base, or the
      // partial reflection) much fainter, unless it carries the light (the TIR twist at a big lean)
      float k = oi == 0 ? 1.0f : 0.22f;
      buildFan(fan[nf], ew, eu_, ev_, edu, edv, f, tot[f], k);
      faceHi(f, exU, exV, (int)(170.0f * k * fminf(1.0f, tot[f] / 10.0f)));
      nf++;
    }
    if (nf < 2 && reflW > 0.03f) {   // the reflection off the entry face, pale and narrow
      float ru = bdu + 2.0f * ci * fnu[2], rv = bdv + 2.0f * ci * fnv[2];
      buildBeamFan(fan[nf], hu, hv, ru, rv, reflW);
      nf++;
    }
  }

  void faceHi(int f, float pu, float pv, int k) {
    if (nseg >= 6 || k < 8) return;
    int a = f, b = (f + 1) % 3;
    float eu = vu[b] - vu[a], ev = vv[b] - vv[a], m = sqrtf(eu * eu + ev * ev);
    eu /= m; ev /= m;
    float t = (pu - vu[a]) * eu + (pv - vv[a]) * ev;   // project onto the face, keep inside it
    float t0 = fmaxf(0.5f, t - 7.0f), t1 = fminf(m - 0.5f, t + 7.0f);
    toScreen(vu[a] + eu * t0, vv[a] + ev * t0, seg[nseg][0], seg[nseg][1]);
    toScreen(vu[a] + eu * t1, vv[a] + ev * t1, seg[nseg][2], seg[nseg][3]);
    segK[nseg++] = k;
  }

  void setFanGeom(Fan& F, float ou, float ov, float lu, float lv, float hu_, float hv_) {
    float ox, oy; toScreen(ou, ov, ox, oy);
    // edge functions: cross(lowEdge, p - O) >= 0 and cross(p - O, highEdge) >= 0, screen axes
    float lsx = lu * rtX + lv * upX, lsy = lu * rtY + lv * upY, hsx = hu_ * rtX + hv_ * upX, hsy = hu_ * rtY + hv_ * upY;
    float cr = lsx * hsy - lsy * hsx;   // orientation of the wedge on screen
    float sgn = cr >= 0 ? 1.0f : -1.0f;
    F.ox = (int32_t)lroundf(ox * 256.0f); F.oy = (int32_t)lroundf(oy * 256.0f);
    F.lx = (int32_t)lroundf(-lsy * sgn * 16384.0f); F.ly = (int32_t)lroundf(lsx * sgn * 16384.0f);
    F.hx = (int32_t)lroundf(hsy * sgn * 16384.0f); F.hy = (int32_t)lroundf(-hsx * sgn * 16384.0f);
    F.sl = F.lx * 256; F.sh = F.hx * 256;
  }

  void buildFan(Fan& F, float ew[][3], float eu_[][3], float ev_[][3], float edu[][3], float edv[][3], int f, float tot, float kb) {
    // origin: the weighted mean exit point; angles of each ray about the mean direction
    float ou = 0, ov = 0, mu = 0, mv = 0;
    for (int i = 0; i < NW; i++) if (ew[i][f] > 0) { ou += eu_[i][f] * ew[i][f]; ov += ev_[i][f] * ew[i][f]; mu += edu[i][f] * ew[i][f]; mv += edv[i][f] * ew[i][f]; }
    ou /= tot; ov /= tot;
    exU = ou; exV = ov;
    float mm = sqrtf(mu * mu + mv * mv); mu /= mm; mv /= mm;
    float a[NW], amin = 1e9f, amax = -1e9f;
    for (int i = 0; i < NW; i++) {
      if (ew[i][f] <= 0) { a[i] = 0; continue; }
      a[i] = atan2f(mu * edv[i][f] - mv * edu[i][f], mu * edu[i][f] + mv * edv[i][f]);
      amin = fminf(amin, a[i]); amax = fmaxf(amax, a[i]);
    }
    float spread = amax - amin, sig = fmaxf(0.010f, spread / NW * 1.1f), pad = 2.6f * sig;
    float a0 = amin - pad, a1 = amax + pad;
    float back = 2.6f / tanf(0.5f * (a1 - a0)); back = back > 26.0f ? 26.0f : back;   // a beam ~5 px wide at the face
    ou -= mu * back; ov -= mv * back;
    setFanGeom(F, ou, ov, mu * cosf(a0) - mv * sinf(a0), mu * sinf(a0) + mv * cosf(a0),
               mu * cosf(a1) - mv * sinf(a1), mu * sinf(a1) + mv * cosf(a1));
    // per bucket: sum of each ray's colour by its distance in angle (bucket b spans the bucket index of
    // lo / (lo + hi), which runs ~linearly in angle across a narrow wedge); a wider fan is a little dimmer
    float dim = fminf(1.0f, 0.30f / fmaxf(0.12f, spread + 2 * sig)) * 1.15f * kb;
    int acc[NB][3];
    memset(acc, 0, sizeof acc);
    for (int i = 0; i < NW; i++) {
      if (ew[i][f] <= 0.002f) continue;
      float c0 = sinf(a[i] - a0), c1 = sinf(a1 - a[i]), bpos = NB * c0 / (c0 + c1);
      float bs = NB * (sig / (a1 - a0));   // sigma in buckets
      int wq = (int)(ew[i][f] * dim * 256.0f);
      int b0 = (int)(bpos - 3 * bs) - 1, b1 = (int)(bpos + 3 * bs) + 1;
      if (b0 < 0) b0 = 0; if (b1 > NB - 1) b1 = NB - 1;
      int inv = (int)(8.0f / bs * 256.0f);   // gaussT runs in 1/8 sigma
      int bq = (int)(bpos * 256.0f);
      for (int b = b0; b <= b1; b++) {
        int e = (((b << 8) + 128 - bq) * inv) >> 16; if (e < 0) e = -e;
        if (e >= 64) continue;
        int k = (gaussT[e] * wq) >> 8;
        acc[b][0] += spec[i][0] * k; acc[b][1] += spec[i][1] * k; acc[b][2] += spec[i][2] * k;
      }
    }
    for (int b = 0; b < NB; b++) {
      F.cr[b] = (int16_t)(acc[b][0] >> 8 > 600 ? 600 : acc[b][0] >> 8);
      F.cg[b] = (int16_t)(acc[b][1] >> 8 > 600 ? 600 : acc[b][1] >> 8);
      F.cb[b] = (int16_t)(acc[b][2] >> 8 > 600 ? 600 : acc[b][2] >> 8);
    }
  }

  void buildBeamFan(Fan& F, float ou, float ov, float du_, float dv_, float w) {
    const float h = 0.016f;
    setFanGeom(F, ou, ov, du_ * cosf(-h) - dv_ * sinf(-h), du_ * sinf(-h) + dv_ * cosf(-h),
               du_ * cosf(h) - dv_ * sinf(h), du_ * sinf(h) + dv_ * cosf(h));
    int k = (int)(fminf(1.0f, w * 1.6f) * 200.0f);
    for (int b = 0; b < NB; b++) {
      int e = (b - NB / 2) * 2; if (e < 0) e = -e;
      int g = e < 64 ? (gaussT[e] * k) >> 8 : 0;
      F.cr[b] = (int16_t)((bmR * g) >> 8); F.cg[b] = (int16_t)((bmG * g) >> 8); F.cb[b] = (int16_t)((bmB * g) >> 8);
    }
  }

  // ---- drawing over the finished frame ------------------------------------------------------------------------
  inline void add(uint16_t* fb, int x, int y, int r, int g, int b, int k) {
    uint16_t& p = fb[y * gfx::W + x];
    if (!p) return;
    int pr, pg, pb; gfx::unpack(p, pr, pg, pb);
    p = gfx::pack(pr + ((r * k) >> 8), pg + ((g * k) >> 8), pb + ((b * k) >> 8), x, y);
  }
  void dot(uint16_t* fb, float cx, float cy, float rad, int k) {
    int x0 = (int)(cx - 2 * rad - 1), x1 = (int)(cx + 2 * rad + 1), y0 = (int)(cy - 2 * rad - 1), y1 = (int)(cy + 2 * rad + 1);
    int cxq = (int)(cx * 256), cyq = (int)(cy * 256), inv = (int)(256.0f / rad);
    for (int y = y0 < 0 ? 0 : y0; y <= y1 && y < gfx::W; y++)
      for (int x = x0 < 0 ? 0 : x0; x <= x1 && x < gfx::W; x++) {
        int dx = (((x << 8) + 128 - cxq) * inv) >> 8, dy = (((y << 8) + 128 - cyq) * inv) >> 8;
        int i = (dx * dx + dy * dy) >> 12;   // (distance / rad)^2 in 1/16
        if (i < 64) add(fb, x, y, bmR, bmG, bmB, (g2T[i] * k) >> 8);
      }
  }
  void segment(uint16_t* fb, float ax, float ay, float bx, float by, int k) {
    float ex = bx - ax, ey = by - ay, len = sqrtf(ex * ex + ey * ey);
    if (len < 0.7f) return;
    int x0 = (int)fminf(ax, bx) - 2, x1 = (int)fmaxf(ax, bx) + 2, y0 = (int)fminf(ay, by) - 2, y1 = (int)fmaxf(ay, by) + 2;
    int ux = (int)lroundf(ex / len * 16384.0f), uy = (int)lroundf(ey / len * 16384.0f), il = (int)(len * 256.0f);
    int iax = (int)(ax * 256), iay = (int)(ay * 256);
    for (int y = y0 < 0 ? 0 : y0; y <= y1 && y < gfx::W; y++)
      for (int x = x0 < 0 ? 0 : x0; x <= x1 && x < gfx::W; x++) {
        int apx = (x << 8) + 128 - iax, apy = (y << 8) + 128 - iay;
        int al = (apx * ux + apy * uy) >> 14;
        if (al < 0 || al > il) continue;
        int d = (apx * uy - apy * ux) >> 14;   // Q8 px
        int dq = (d < 0 ? -d : d) >> 5;        // 1/8 px
        if (dq < 64) add(fb, x, y, pathR, pathG, pathB, (gaussT[dq] * k) >> 8);
      }
  }

  // ---- setup: colours and the glass ---------------------------------------------------------------------------
  void buildColours(int cwi) {
    const gfx::Colorway& cw = gfx::colorway(cwi);
    for (int i = 0; i < 128; i++)
      for (int ch = 0; ch < 3; ch++) {
        float F = cw.field[ch] * 0.75f, D = cw.deep[ch], B = cw.bright[ch], t = i / 127.0f, v;
        v = t < 0.5f ? F + (D * 0.8f - F) * (t / 0.5f) : D * 0.8f + (B - D * 0.8f) * ((t - 0.5f) / 0.5f);
        baseC[i][ch] = (uint8_t)to8(v);
      }
    // the spectrum: the bright's hue +-50 degrees, a touch more saturated
    float r = cw.bright[0], g = cw.bright[1], b = cw.bright[2];
    float mx = fmaxf(r, fmaxf(g, b)), mn = fminf(r, fminf(g, b)), dl = mx - mn, h = 0;
    if (dl > 1e-4f) {
      if (mx == r) h = fmodf((g - b) / dl, 6.0f); else if (mx == g) h = (b - r) / dl + 2.0f; else h = (r - g) / dl + 4.0f;
      h *= 60.0f;
    }
    float sat = fminf(1.0f, (mx > 0 ? dl / mx : 0) * 1.25f + 0.08f);
    for (int i = 0; i < NW; i++) {
      float hh = h - 35.0f + 75.0f * i / (NW - 1);   // ember: crimson to gold
      hh = fmodf(hh + 720.0f, 360.0f);
      float c = sat, x = c * (1.0f - fabsf(fmodf(hh / 60.0f, 2.0f) - 1.0f)), m = 1.0f - c;
      float rr, gg, bb;
      if (hh < 60) { rr = c; gg = x; bb = 0; } else if (hh < 120) { rr = x; gg = c; bb = 0; } else if (hh < 180) { rr = 0; gg = c; bb = x; }
      else if (hh < 240) { rr = 0; gg = x; bb = c; } else if (hh < 300) { rr = x; gg = 0; bb = c; } else { rr = c; gg = 0; bb = x; }
      spec[i][0] = (uint8_t)to8(rr + m); spec[i][1] = (uint8_t)to8(gg + m); spec[i][2] = (uint8_t)to8(bb + m);
    }
    bmR = to8((cw.bright[0] + (1 - cw.bright[0]) * 0.6f) * 0.85f);
    bmG = to8((cw.bright[1] + (1 - cw.bright[1]) * 0.6f) * 0.85f);
    bmB = to8((cw.bright[2] + (1 - cw.bright[2]) * 0.6f) * 0.85f);
    pathR = to8(cw.bright[0] + (1 - cw.bright[0]) * 0.3f); pathG = to8(cw.bright[1] + (1 - cw.bright[1]) * 0.3f);
    pathB = to8(cw.bright[2] + (1 - cw.bright[2]) * 0.3f);
  }

  void bake() {
    const float hgt = SIDE * 0.8660254f;
    vu[0] = 0; vv[0] = CY + hgt * 2.0f / 3.0f;            // apex
    vu[1] = -SIDE / 2; vv[1] = CY - hgt / 3.0f;            // left
    vu[2] = SIDE / 2; vv[2] = CY - hgt / 3.0f;             // right
    for (int y = 0; y < gfx::W; y++)
      for (int x = 0; x < gfx::W; x++) {
        float dx = x + 0.5f - 80.0f, dy = y + 0.5f - 80.0f;
        float u = dx * rtX + dy * rtY, v = dx * upX + dy * upY;
        // signed distance to each edge (positive inside)
        float dmin = 1e9f;
        for (int f = 0; f < 3; f++) {
          int a = f, b = (f + 1) % 3;
          float eu = vu[b] - vu[a], ev = vv[b] - vv[a], m = sqrtf(eu * eu + ev * ev);
          float d = ((u - vu[a]) * ev - (v - vv[a]) * eu) / m * -1.0f;
          dmin = fminf(dmin, d);
        }
        float lv = 14.0f;                                       // the field
        float edge = expf(-(dmin / 0.7f) * (dmin / 0.7f));      // a fine edge line
        if (dmin > 0) lv += 15.0f + 14.0f * (1.0f - (v - vv[1]) / hgt) + 9.0f * expf(-dmin / 2.5f);   // the glass: a faint fill
        lv += 62.0f * edge;
        level[y * gfx::W + x] = (uint8_t)((int)fminf(127.0f, lv) | (dmin > -0.3f ? 128 : 0));
      }
  }
};
