// PC test of the pendant's modes (the same headers the firmware uses). Runs a scripted 24 s sequence with simulated
// hand jitter through the mode interface and the shared input code (GravityFilter, shake), writes chosen frames as
// PPM images, and measures:
//   flicker  = mean change per pixel between frames (0-255 scale) while the pendant is held still (target ~0.5)
//   sway     = mean per-pixel difference between the frames at the +8 and -8 degree sway peaks (how visible a
//              body lean is; the fluid is the reference)
//   shake    = the Input.shake value: its peak in the scripted shake, its max while still and while swaying
//   step / draw = host ms per frame; for the fluid also the particles' speed and the liquid's swing angle
//   gesture  = the face-down switch: never during this script; once for a scripted face-down-then-up
// Build: clang -O2 -std=c++17 host/host.cpp -o <out>/host.exe   Run: host.exe <outdir> [colorway] [mode name|index] [anim]
// The optional 4th argument is a subfolder of <outdir> that gets every 2nd frame (f0000.ppm, f0002.ppm, ...: 12 fps,
// the whole 24 s script) for an animated preview: python host/gif.py <outdir>/<anim> <out.gif> [scale].
// An optional 5th argument sets that stride: 1 saves every frame (24 fps, for host/clip.py's review videos).
#define _USE_MATH_DEFINES
#define _CRT_SECURE_NO_WARNINGS
#include <stdio.h>
#include <stdlib.h>
#include <math.h>
#include <chrono>
#include <filesystem>
#include <string>
#include "../src/modes.h"
#include "../src/switchfx.h"

static uint16_t fb[160 * 160], prev[160 * 160], peakFrame[160 * 160];

static void rgb(uint16_t v, int& r, int& g, int& b) { gfx::unpack(v, r, g, b); }

static void save(const char* dir, int n) {
  char path[512]; snprintf(path, sizeof path, "%s/f%04d.ppm", dir, n);
  FILE* f = fopen(path, "wb"); if (!f) return;
  fprintf(f, "P6 160 160 255\n");
  for (int i = 0; i < 160 * 160; i++) { int r, g, b; rgb(fb[i], r, g, b); unsigned char c[3] = {(unsigned char)r, (unsigned char)g, (unsigned char)b}; fwrite(c, 1, 3, f); }
  fclose(f);
}

static double diff(const uint16_t* a, const uint16_t* b) {
  double s = 0;
  for (int i = 0; i < 160 * 160; i++) { int r, g, bl, r2, g2, b2; rgb(a[i], r, g, bl); rgb(b[i], r2, g2, b2); s += (abs(r - r2) + abs(g - g2) + abs(bl - b2)) / 3.0; }
  return s / (160 * 160);
}

static double meanSpeed(const fluid::Sim& sim) {
  double s = 0;
  for (int i = 0; i < sim.np; i++) { double a = sim.vx[i] / 65536.0, b = sim.vy[i] / 65536.0; s += sqrt(a * a + b * b); }
  return s / sim.np;
}

// a little noise for the screen-normal axis, separate from rand() so the in-plane script stays as it always was
static uint32_t zseed = 12345;
static double znoise() { zseed = zseed * 1664525u + 1013904223u; return (zseed >> 8) / 16777216.0 - 0.5; }

// The face-down gesture on its own: hang 1 s, turn over in 0.5 s (face -1: screen to the table, +1: face up),
// lie there `secs` with a bump as it lands, turn back in 0.6 s, hang 2 s. Returns how many times it switched.
static int gestureRun(double secs, int face) {
  FaceDownGesture g;
  const double dt = 1.0 / 24;
  double T = 1 + 0.5 + secs + 0.6 + 2;
  int fires = 0;
  for (double t = 0; t < T; t += dt) {
    double phi;
    if (t < 1) phi = 0;
    else if (t < 1.5) phi = (t - 1) / 0.5;
    else if (t < 1.5 + secs) phi = 1;
    else if (t < 2.1 + secs) phi = 1 - (t - 1.5 - secs) / 0.6;
    else phi = 0;
    phi *= M_PI / 2;
    double bump = (t >= 1.5 && t < 1.5 + dt) ? 0.5 : 0.0;
    double x = 0.01 * znoise(), y = cos(phi) + 0.01 * znoise(), z = face * sin(phi) * (1 + bump) + 0.005 * znoise();
    double m = sqrt(x * x + y * y + z * z);
    fires += g.update((float)(z / m), (float)m, (float)dt, true) ? 1 : 0;
  }
  return fires;
}

int main(int argc, char** argv) {
  const char* dir = argc > 1 ? argv[1] : ".";
  int cw = argc > 2 ? atoi(argv[2]) : 0;
  int mi = argc > 3 ? anim::find(argv[3]) : 0;
  if (mi < 0) { fprintf(stderr, "unknown mode %s; modes:", argv[3]); for (auto& e : anim::REGISTRY) fprintf(stderr, " %s", e.name); fprintf(stderr, "\n"); return 1; }
  std::string animDir;   // every 2nd frame (or every <stride>th) goes here, if given
  int every = argc > 5 ? atoi(argv[5]) : 2;
  if (every < 1) every = 1;
  if (argc > 4) {
    animDir = std::string(dir) + "/" + argv[4];
    std::error_code ec;
    std::filesystem::create_directories(animDir, ec);
    if (ec) { fprintf(stderr, "could not create %s\n", animDir.c_str()); return 1; }
  }
  anim::Mode* mode = anim::create(mi);
  if (!mode) { fprintf(stderr, "could not create mode %s\n", anim::REGISTRY[mi].name); return 1; }
  FluidMode* fluidMode = strcmp(mode->name(), "fluid") == 0 ? static_cast<FluidMode*>(mode) : nullptr;
  const int upX = 0, upY = -1, rtX = 1, rtY = 0;   // cord end at the top of the screen
  anim::Setup su = {cw, upX, upY, rtX, rtY, 0.0f, 1.0f, nullptr};
  mode->setup(su);
  printf("mode %s, colorway %s\n", mode->name(), gfx::colorway(cw).name);
  anim::InputShaper shaper;
  shaper.setRest((float)-upX, (float)-upY);
  SwitchFx fx;
  int pp = anim::playlistPos(mi);   // as if just switched to this mode: dots if it's in the playlist, else a fade
  fx.start(pp < 0 ? 0 : pp, anim::PLAYLIST_N, pp >= 0, cw, upX, upY, rtX, rtY);
  FaceDownGesture gesture;
  int gestureFires = 0;
  srand(7);
  const int S = FPS;   // frames per second of script time
  // still spells to measure: [from, to) in frames
  struct Win { const char* name; int a, b; double fl; int n; double shake; } wins[] = {
    {"settled upright", 3 * S, 4 * S, 0, 0, 0}, {"still after swaying", 14 * S, 16 * S, 0, 0, 0},
    {"2 s after a quick tilt", 19 * S, 21 * S, 0, 0, 0}, {"2 s after a shake", 23 * S, 24 * S, 0, 0, 0}};
  // the sway's peaks: angle = 8 sin(2 pi 0.35 (t - 4)) for t in [4, 12)
  int peaks[6];
  for (int k = 0; k < 3; k++) { peaks[2 * k] = (int)lround((4 + (0.25 + k) / 0.35) * S); peaks[2 * k + 1] = (int)lround((4 + (0.75 + k) / 0.35) * S); }
  int keep[] = {S + 6, S * 3, S * 6, S * 6 + 18, S * 7 + 12, peaks[2], S * 8 + 6, peaks[3], S * 15, S * 17, S * 17 + 8, S * 21 + 12, S * 22, S * 24 - 1};
  const int FRAMES = 24 * S;
  double swayMin = 1e9, swayMax = -1e9, swayResp = 0; int swayN = 0;
  double shakePeak = 0, shakeSway = 0;
  double stepMs = 0, drawMs = 0;
  for (int f = 0; f < FRAMES; f++) {
    double t = f / (double)S, ang = 0, shake = 0;
    if (t < 4) ang = 0;
    else if (t < 12) ang = 8 * sin(2 * M_PI * 0.35 * (t - 4));   // a person swaying +-8 degrees
    else if (t < 16) ang = 0;
    else if (t < 17) ang = 20 * (t - 16);                        // slow tilt
    else if (t < 17.25) ang = 20 - 240 * (t - 17);               // quick tilt to -40
    else if (t < 21) ang = -40;
    else if (t < 22) { ang = 0; shake = 1.0 * sin(2 * M_PI * 3.0 * t); }
    else ang = 0;
    double a = ang * M_PI / 180.0;
    // a hand: slow sway plus tremor
    double jx = 0.03 * sin(2 * M_PI * 1.3 * t) + 0.04 * ((rand() / (double)RAND_MAX) - 0.5);
    double jy = 0.03 * ((rand() / (double)RAND_MAX) - 0.5);
    float rx = (float)(sin(a) + shake + jx), ry = (float)(cos(a) + jy), rz = (float)(0.02 * znoise());
    float mag = sqrtf(rx * rx + ry * ry + rz * rz);
    gestureFires += gesture.update(rz / mag, mag, 1.0f / S, true) ? 1 : 0;
    anim::Input in = shaper.update(rx, ry, rz, 1.0f / S);
    auto t0 = std::chrono::high_resolution_clock::now();
    mode->step(in);
    auto t1 = std::chrono::high_resolution_clock::now();
    memcpy(prev, fb, sizeof fb);
    mode->draw(fb);
    auto t2 = std::chrono::high_resolution_clock::now();
    fx.apply(fb, in.dt);
    stepMs += std::chrono::duration<double, std::milli>(t1 - t0).count();
    drawMs += std::chrono::duration<double, std::milli>(t2 - t1).count();
    if (t >= 21 && t < 22.5 && in.shake > shakePeak) shakePeak = in.shake;
    if (t >= 4 && t < 12 && in.shake > shakeSway) shakeSway = in.shake;
    if (fluidMode && t >= 6 && t < 12) {   // how far the liquid swings while the person sways: angle of its centre of mass
      const fluid::Sim& sim = *fluidMode->sim;
      double cx = 0, cy = 0;
      for (int i = 0; i < sim.np; i++) { cx += sim.px[i] / 65536.0; cy += sim.py[i] / 65536.0; }
      cx = cx / sim.np - fluid::CEN / 65536.0; cy = cy / sim.np - fluid::CEN / 65536.0;
      double ang2 = atan2(cx, cy) * 180 / M_PI;
      if (ang2 < swayMin) swayMin = ang2; if (ang2 > swayMax) swayMax = ang2;
    }
    for (int k = 0; k < 6; k++)
      if (f == peaks[k]) {
        if (k > 0) { swayResp += diff(fb, peakFrame); swayN++; }
        memcpy(peakFrame, fb, sizeof fb);
      }
    for (auto& w : wins)
      if (f >= w.a && f < w.b) {
        w.fl += diff(fb, prev); w.n++;
        if (in.shake > w.shake) w.shake = in.shake;
        if (f == w.b - 1) {
          if (fluidMode) printf("  %-24s flicker %5.2f  speed %5.1f  shake %4.2f\n", w.name, w.fl / w.n, meanSpeed(*fluidMode->sim), w.shake);
          else printf("  %-24s flicker %5.2f  shake %4.2f\n", w.name, w.fl / w.n, w.shake);
        }
      }
    for (int k : keep) if (k == f) save(dir, f);
    if (!animDir.empty() && f % every == 0) save(animDir.c_str(), f);
  }
  if (!animDir.empty()) printf("animation: every %d frame(s) (%d fps) in %s\n", every, FPS / every, animDir.c_str());
  if (fluidMode) printf("  liquid swing while swaying +-8 deg: %.1f deg peak to peak\n", swayMax - swayMin);
  printf("  sway response (+8 vs -8 deg peak frames, mean px diff): %.2f\n", swayResp / swayN);
  printf("  shake input: peak in the shake %.2f, max while swaying %.2f, max while still %.2f (settled) %.2f (after sway)\n",
         shakePeak, shakeSway, wins[0].shake, wins[1].shake);
  printf("  gesture switches: this script %d (want 0); face down 2 s then up %d (want 1); 1 s %d (want 0); 40 s %d (want 0); face up 3 s %d (want 0)\n",
         gestureFires, gestureRun(2.0, -1), gestureRun(1.0, -1), gestureRun(40.0, -1), gestureRun(3.0, 1));
  printf("host: step %.2f ms/frame, draw %.2f ms/frame\n", stepMs / FRAMES, drawMs / FRAMES);
  printf("frames: f%04d switch dots, f%04d sway +8 peak, f%04d sway -8 peak\n", S + 6, peaks[2], peaks[3]);
  delete mode;
  return 0;
}
