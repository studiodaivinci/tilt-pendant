// Battery sense: is the charger in, how full is it, how long to go, and is it time to sleep? The board has no pin that
// sees USB power or the charge light, only the battery's voltage (GPIO1), so everything is read from that one number.
// Plain C++ (no Arduino), so it can be tested on a PC.
//
// Why it works: the cell is small (110 mAh) and springy. Plugging in takes the board's ~90 mA off it and adds ~97 mA, and
// its voltage jumps 110-150 mV; unplugging drops it as much. The reading itself only wanders +-2 mV (recordings of
// 2026-12-10), and nothing the animations do moves it more than ~20.
#pragma once
#include <stdint.h>
#include "charge_curve.h"

namespace power {

static const float STEP_IN = 40.0f, STEP_OUT = 30.0f;   // mV within 2 s: plugged in / pulled out
static const float FULL_LOADED_MV = 4120.0f;            // a full cell sags below this within seconds of carrying the board
static const float LOW_MV = 3300.0f;                    // on the battery, under load: ~3 minutes before it browns out

// Plugged in or not. Feed it every frame.
struct Sense {
  enum State : uint8_t { UNSURE, RUNNING, CHARGING } state = UNSURE;
  float mv = 0;                    // smoothed battery voltage (~0.4 s)
  float slow = 0;                  // smoothed over ~8 s
  float before = 0;                // the slow reading just before the last plug-in (0: it was already in at power-on)
  float spread = 0;                // how far single readings stray, mV: large with the battery switched off (see noBattery)
  uint32_t since = 0;              // when this state began, ms
  bool primed = false;
  static const int N = 48;         // four readings a second: 12 s
  float h[N]; int hn = 0, hi = 0;
  float ref = 0, hiV = 0, loV = 0;
  uint32_t t0 = 0, nextH = 0, nextW = 0, lastHost = 0, last = 0;
  bool hostEver = false;

  float ago(int quarters) const { if (!hn) return mv; if (quarters > hn) quarters = hn; return h[(hi - quarters + N) % N]; }
  void enter(State s, uint32_t now) { state = s; since = now; hiV = loV = mv; hn = 0; nextH = now + 250; }

  // raw: one reading, mV; host: a computer is talking on USB. True when the state changed
  bool update(float raw, bool host, uint32_t now) {
    if (!primed) { primed = true; mv = slow = raw; hiV = loV = raw; t0 = last = since = now; nextH = now + 250; nextW = now + 60000; }
    float dt = (now - last) * 0.001f; last = now; if (dt > 0.5f) dt = 0.5f;
    float e = raw - mv; if (e < 0) e = -e;
    spread += (e - spread) * (dt / (1.0f + dt));
    mv += (raw - mv) * (dt / (0.4f + dt));
    slow += (mv - slow) * (dt / (8.0f + dt));
    if (host) { lastHost = now; hostEver = true; }
    bool talking = hostEver && now - lastHost < 2000;
    State was = state;
    uint32_t in = now - since;
    float step = hn >= 4 ? mv - ago(8) : 0;
    if (talking) { if (state != CHARGING) { before = state == RUNNING ? ago(16) : 0; enter(CHARGING, now); } }
    else if (state == UNSURE) {
      // just switched on: under the charger the voltage climbs from the first seconds, on the battery it sags
      if (now - t0 < 3000) ref = mv;
      else if (mv > ref + 6.0f || (now - t0 > 20000 && mv > FULL_LOADED_MV)) { before = 0; enter(CHARGING, now); }
      else if ((mv < ref - 5.0f && (mv < FULL_LOADED_MV || mv < ref - 25.0f)) || now - t0 > 60000) enter(RUNNING, now);
    } else if (state == RUNNING) {
      if (step > STEP_IN || (in > 5000 && mv > loV + STEP_IN + 10.0f)) { float b = slow < ago(8) ? slow : ago(8); enter(CHARGING, now); before = b; }
    } else {
      if (step < -STEP_OUT || (in > 5000 && mv < hiV - STEP_OUT - 8.0f)) enter(RUNNING, now);
    }
    // the last minute's highest and lowest, for a change too slow to be a step
    if (mv > hiV) hiV = mv; if (mv < loV) loV = mv;
    if ((int32_t)(now - nextW) >= 0) { nextW = now + 60000; hiV = loV = mv; }
    if ((int32_t)(now - nextH) >= 0) { nextH = now + 250; h[hi] = mv; hi = (hi + 1) % N; if (hn < N) hn++; }
    return state != was;
  }
  // Plugged in with the pendant's own switch off: no cell on the pin, only a tiny capacitor the charger keeps topping up,
  // so single readings jump about. (The board still runs, from USB, but nothing charges.)
  bool noBattery() const { return state == CHARGING && spread > NO_CELL_SPREAD && last - since > 4000; }
  bool low(uint32_t now) const { return state == RUNNING && now - since > 8000 && slow < LOW_MV && mv < LOW_MV + 15.0f; }
};

// How full, and how long to go: a place on the charge curve recorded from pendant B (charge_curve.h), in minutes from
// empty. It moves on with the clock while charging, and the voltage keeps correcting it for as long as the voltage says
// anything (until the charger holds 4.2 V; from there only time tells).
struct Gauge {
  float at = 0;                    // minutes along the curve
  bool full = false, known = false;
  float top = 0;                   // the highest voltage since it was plugged in
  float hold = HOLD_MV_B;          // what this pendant's pin reads while its charger holds the final voltage (NVS "hold")
  float flatRef = 0; uint32_t flatAt = 0;   // has the voltage moved these last three minutes?
  uint32_t start = 0, last = 0;
  static float lerpAt(const float* xs, const float* ys, int n, float x) {
    if (x <= xs[0]) return ys[0];
    for (int i = 1; i < n; i++) if (x <= xs[i]) return ys[i - 1] + (ys[i] - ys[i - 1]) * (x - xs[i - 1]) / (xs[i] - xs[i - 1]);
    return ys[n - 1];
  }
  static float minuteOfVolts(float mv) { return lerpAt(CURVE_MV, CURVE_MIN, CURVE_N, mv); }
  static float percentAt(float minute) { return lerpAt(PCT_MIN, PCT, PCT_N, minute); }
  static float runPercent(float mv) { return lerpAt(RUN_MV, RUN_PCT, RUN_N, mv); }       // on the battery, animation running
  void begin(float before, uint32_t now) {
    start = last = now; full = false; top = 0; known = before > 0;
    at = known ? lerpAt(PCT, PCT_MIN, PCT_N, runPercent(before)) : -1;
    flatAt = now; flatRef = 0;
  }
  void update(const Sense& s, uint32_t now) {
    float dt = (now - last) / 60000.0f, on = (now - start) / 60000.0f; last = now;
    at += dt;
    if (s.mv > top) top = s.mv;
    bool holding = s.slow > hold - 8.0f;                   // the charger is holding its final voltage
    if (!known) { at = minuteOfVolts(s.mv); if (on < 0.25f) return; known = true; }
    if (on > 0.5f && flatRef == 0) { flatRef = s.slow; flatAt = now; }
    // switched on while it was already full: the charger has stopped, and the cell rests a little under the hold
    if (!full && s.before <= 0 && flatRef > 0 && now - flatAt > 120000) {
      float d = s.slow - flatRef;
      if (s.slow > hold - 70.0f && !holding && top < hold - 5.0f && d < 2.5f) full = true;
      flatRef = s.slow; flatAt = now;
    }
    if (!holding && on > (s.before > 0 ? 4.0f : 0.5f)) {  // the first minutes after a plug-in read low: the cell is still settling
      float k = dt / 2.0f; at += (minuteOfVolts(s.slow) - at) * (k > 1 ? 1 : k);
    }
    if (holding && at < HOLD_MIN) at = HOLD_MIN;
    if (!holding && on > 4.0f && at > HOLD_MIN && top < hold - 5.0f) at = HOLD_MIN;
    if (at >= FULL_MIN || (top > hold - 5.0f && on > 2.0f && s.slow < top - DONE_DROP && at > HOLD_MIN)) { full = true; at = FULL_MIN; }
  }
  int percent() const { int p = (int)(percentAt(at) + 0.5f); return full ? 100 : p > 99 ? 99 : p < 1 ? 1 : p; }
  int minutes() const { return !known ? -1 : full ? 0 : (int)(FULL_MIN - at + 0.999f); }
};

}  // namespace power
