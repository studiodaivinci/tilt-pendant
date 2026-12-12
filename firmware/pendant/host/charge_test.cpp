// Renders the charging screen on the PC, the same code the pendant runs: host/charge_test.py builds and runs this.
//   charge_test.exe <outdir> <colorway> stills        -> one picture per state
//   charge_test.exe <outdir> <colorway> film          -> every frame of a 34 s story: plugged in, leaned, full, low
#define _USE_MATH_DEFINES
#define _CRT_SECURE_NO_WARNINGS
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <math.h>
#include <chrono>
#include "../src/modes/charge_mode.h"

static uint16_t fb[160 * 160], prev[160 * 160];
static void save(const char* dir, const char* name) {
  char p[512]; snprintf(p, sizeof p, "%s/%s.ppm", dir, name);
  FILE* f = fopen(p, "wb"); if (!f) return;
  fprintf(f, "P6 160 160 255\n");
  for (int i = 0; i < 25600; i++) { int r, g, b; gfx::unpack(fb[i], r, g, b); unsigned char c[3] = {(unsigned char)r, (unsigned char)g, (unsigned char)b}; fwrite(c, 1, 3, f); }
  fclose(f);
}
struct Rig {
  anim::ChargeMode m; anim::InputShaper sh; double t = 0;
  Rig(int cw) { anim::Setup su = {cw, 0, -1, 1, 0, 0, 1, nullptr}; m.setup(su); sh.setRest(0, 1); }
  void frame(double deg, double flat, double shake) {
    double a = deg * M_PI / 180, n = 0.004 * (rand() / (double)RAND_MAX - 0.5);
    anim::Input in = sh.update((float)(sin(a) * (1 - flat) + shake + n), (float)(cos(a) * (1 - flat) + n), (float)flat, 1 / 24.0f);
    m.step(in); m.draw(fb); t += 1 / 24.0;
  }
};
int main(int argc, char** argv) {
  const char* dir = argv[1]; int cw = atoi(argv[2]);
  using anim::ChargeState;
  if (!strcmp(argv[3], "stills")) {
    struct { const char* n; ChargeState::Kind k; int pct, min; double deg, flat, secs; } S[] = {
      {"00_pct04", ChargeState::FILLING, 4, 115, 0, 1, 6}, {"01_pct27", ChargeState::FILLING, 27, 72, 0, 1, 6.6}, {"02_pct52", ChargeState::FILLING, 52, 47, 0, 1, 6},
      {"03_pct52_lean", ChargeState::FILLING, 52, 47, 24, 0, 6.8}, {"04_pct61", ChargeState::FILLING, 61, 38, 0, 1, 7.4}, {"05_pct88", ChargeState::FILLING, 88, 14, 0, 1, 7},
      {"06_pct98", ChargeState::FILLING, 98, 2, 0, 1, 6}, {"07_unknown", ChargeState::FILLING, 40, -1, 0, 1, 6}, {"08_full_glint", ChargeState::FULL, 100, 0, 0, 1, 2.9},
      {"09_full", ChargeState::FULL, 100, 0, 0, 1, 9}, {"10_low", ChargeState::LOW_BATTERY, 0, -1, 0, 0, 5}, {"11_night", ChargeState::FILLING, 70, 30, 0, 1, 75}, {"12_off", ChargeState::SWITCH_OFF, 0, -1, 0, 1, 5}};
    for (auto& s : S) { Rig* r = new Rig(cw); r->m.state.kind = s.k; r->m.state.pct = s.pct; r->m.state.minutes = s.min; while (r->t < s.secs) r->frame(s.deg, s.flat, 0); save(dir, s.n); delete r; }
    return 0;
  }
  Rig* r = new Rig(cw); r->m.state.pct = 46; r->m.state.minutes = 52; double ms = 0, fl = 0; int n = 0, nf = 0;
  for (int f = 0; f < 34 * 24; f++) {
    double t = f / 24.0, deg = 0, flat = 1, sh = 0;
    if (t > 8 && t < 16) { flat = 0; deg = t < 11 ? 30 * sin((t - 8) * M_PI / 3) : t < 14 ? -25 : 0; }
    if (t > 20) { double u = (t - 20) / 5; r->m.state.pct = (int)fmin(99, 46 + 54 * u); r->m.state.minutes = (int)fmax(1, 52 * (1 - u)); }
    if (t > 25) r->m.state.kind = ChargeState::FULL;
    if (t > 31) { r->m.state.kind = ChargeState::LOW_BATTERY; flat = 0; }
    memcpy(prev, fb, sizeof fb);
    auto a = std::chrono::high_resolution_clock::now(); r->frame(deg, flat, sh); ms += std::chrono::duration<double, std::milli>(std::chrono::high_resolution_clock::now() - a).count(); n++;
    if (t > 5 && t < 7) { double s = 0; for (int i = 0; i < 25600; i++) { int p, q, b, p2, q2, b2; gfx::unpack(fb[i], p, q, b); gfx::unpack(prev[i], p2, q2, b2); s += (abs(p - p2) + abs(q - q2) + abs(b - b2)) / 3.0; } fl += s / 25600; nf++; }
    char nm[16]; snprintf(nm, sizeof nm, "f%04d", f); save(dir, nm);
  }
  printf("charge: %.3f ms/frame on the PC, flicker at rest %.2f, %u bytes\n", ms / n, fl / nf, (unsigned)sizeof(anim::ChargeMode));
}
