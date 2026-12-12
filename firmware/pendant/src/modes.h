// The registry of modes: serial "anim N | anim <name> | anim next" step through this table in order (the double
// tap walks PLAYLIST below). Mode 0 is the fallback when memory runs short. To add a mode: write src/modes/<name>_mode.h,
// include it here, and add one line to REGISTRY (see MODES.md). The firmware saves the chosen mode's NAME, so
// reordering or inserting entries is safe.
#pragma once
#include <string.h>
#include <stdlib.h>
#include "mode.h"
#include "modes/fluid_mode.h"
// modes/level_mode.h (a spirit-level bubble) was the switching test; it stays as a small example, out of the cycle.
// The modes cut from the final set are in modes/cut/, out of the build (22 on 2026-12-07; moire and enso on
// 2026-12-09).
#include "modes/horizon_mode.h"
#include "modes/snow_mode.h"
#include "modes/pendulum_mode.h"
// IRAM on the C3 comes out of the same RAM as the heap, so the 2026-12-06 modes run from flash (their MODE_HOT is
// emptied here) unless IRAM_BATCH_MODES is defined; only one mode runs at a time and its draw loop stays in the
// 16 KB flash cache. To put one back in IRAM, #include its header above this block (#pragma once makes the later
// #include a no-op).
#pragma push_macro("MODE_HOT")
#ifndef IRAM_BATCH_MODES
#undef MODE_HOT
#define MODE_HOT
#endif
#include "modes/sand_mode.h"
#include "modes/lava_mode.h"
#include "modes/pond_mode.h"
#include "modes/gem_mode.h"
#include "modes/relief_mode.h"
#include "modes/fireflies_mode.h"
#include "modes/rain_mode.h"
#include "modes/stars_mode.h"
#include "modes/pixels_mode.h"
#pragma pop_macro("MODE_HOT")

namespace anim {

typedef Mode* (*Factory)();
struct Entry { const char* name; Factory make; };
template <class T> Mode* make() { return new (std::nothrow) T(); }

static const Entry REGISTRY[] = {
  {"fluid", make<FluidMode>},
  {"horizon", make<HorizonMode>},
  {"snow", make<SnowMode>},
  {"pendulum", make<PendulumMode>},
  {"sand", make<SandMode>},
  {"lava", make<LavaMode>},
  {"pond", make<PondMode>},
  {"gem", make<GemMode>},
  {"relief", make<ReliefMode>},
  {"fireflies", make<FirefliesMode>},
  {"rain", make<RainMode>},
  {"stars", make<StarsMode>},
  {"pixels", make<PixelsMode>},
};
static const int COUNT = (int)(sizeof(REGISTRY) / sizeof(REGISTRY[0]));

// The double tap's playlist, in order: the final eleven (picked 2026-12-09, after moire and enso were cut), then
// the two added 2026-12-10 (stars, pixels). Serial "anim <name>" and
// "anim next" reach every mode in REGISTRY; the tap and its dots walk only this list (the dots show up to 16). A name that isn't in REGISTRY is skipped.
static const char* const PLAYLIST[] = {"fluid", "rain", "fireflies", "horizon", "snow", "sand", "pond", "pendulum",
                                       "relief", "lava", "gem", "stars", "pixels"};
static const int PLAYLIST_N = (int)(sizeof(PLAYLIST) / sizeof(PLAYLIST[0]));

// a name, or an index as digits; -1 if neither
static inline int find(const char* s) {
  for (int i = 0; i < COUNT; i++) if (strcmp(s, REGISTRY[i].name) == 0) return i;
  if (!*s) return -1;
  for (const char* p = s; *p; p++) if (*p < '0' || *p > '9') return -1;
  int i = atoi(s);
  return i >= 0 && i < COUNT ? i : -1;
}

// where REGISTRY mode i sits in the playlist, or -1
static inline int playlistPos(int i) {
  if (i < 0 || i >= COUNT) return -1;
  for (int k = 0; k < PLAYLIST_N; k++) if (strcmp(PLAYLIST[k], REGISTRY[i].name) == 0) return k;
  return -1;
}

// the gesture's next mode after REGISTRY mode i: the next playlist entry, or the first if i isn't in the playlist
static inline int playlistNext(int i) {
  int p = playlistPos(i);
  for (int s = 1; s <= PLAYLIST_N; s++) {
    int j = find(PLAYLIST[p < 0 ? s - 1 : (p + s) % PLAYLIST_N]);
    if (j >= 0) return j;
  }
  return 0;
}

// a new mode, or nullptr if its memory couldn't be had (nothing is left allocated then)
static inline Mode* create(int i) {
  if (i < 0 || i >= COUNT) return nullptr;
  Mode* m = REGISTRY[i].make();
  if (m && !m->ok()) { delete m; m = nullptr; }
  return m;
}

}  // namespace anim
