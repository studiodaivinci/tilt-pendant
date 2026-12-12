// Tap capture (2026-12-09: real double taps recorded, to tune the detector on). Every sensor sample (400 Hz, read from the LIS3DH's
// FIFO each frame) is fed here. A jolt past TRIG (high-passed, |a - its 0.1 s average|) captures a 1.04 s burst:
// 0.32 s before it and 0.72 s after, which holds both taps of a double tap. The burst also notes what the sensor's
// own click detector reported meanwhile (single, double) and whether the double tap switched the mode.
// The FIFO only runs while a capture is wanted (main.cpp lisFifo): reading ~17 samples a frame costs ~3 ms.
// Bursts go out live over serial ("tap capture", for host/tap_study.py's guided tap study) and, if the wear recorder is
// on too, into its log (wearlog.h). The recorder alone no longer captures them (2026-12-10: double tap is settled, and
// the 3 ms a frame cost the fluid 1.3 fps and every mode some sleep).
#pragma once
#include <Arduino.h>
#include <math.h>
#include <string.h>

namespace tapcap {

static const int RATE = 400, PRE = 128, POST = 288, N = PRE + POST;   // samples
enum : uint8_t { C_SINGLE = 1, C_DOUBLE = 2, C_SWITCHED = 4 };

static int16_t ring[PRE][3];         // the last 0.32 s, mg
static int ringI = 0, ringN = 0;
static int16_t burst[N][3];          // the burst being captured / just captured, mg
static int bN = 0;
static bool capturing = false, done = false;
static int32_t avg[3] = {0, 0, 0};   // the 0.16 s average, Q6 mg
static bool primed = false;
static float trigG = 0.30f;          // serial "tap trig <mg>"
static int32_t peak2 = 0;            // the burst's largest jolt, mg^2
static float peak = 0;               // ... in g, once the burst is done
static uint8_t clicks = 0;           // C_ flags seen during the burst
static uint32_t coolUntil = 0, seq = 0;
static bool live = false;            // "tap capture": print each burst


// one sample (mg, sensor axes); call in time order. Integer only: it runs ~17 times a frame
static void feed(const int16_t m[3], uint32_t nowMs) {
  if (!primed) { for (int i = 0; i < 3; i++) avg[i] = m[i] << 6; primed = true; }
  int32_t h[3];
  for (int i = 0; i < 3; i++) { h[i] = m[i] - (avg[i] >> 6); avg[i] += ((m[i] << 6) - avg[i]) >> 6; }   // 1/64 a sample
  int32_t j2 = h[0] * h[0] + h[1] * h[1] + h[2] * h[2];                                          // jolt^2, mg^2
  if (capturing) {
    memcpy(burst[bN++], m, 6);
    if (j2 > peak2) peak2 = j2;
    if (bN == N) { capturing = false; done = true; peak = sqrtf((float)peak2) / 1000.0f; }
    return;
  }
  int32_t tq = (int32_t)(trigG * 1000.0f);
  if (!done && j2 > tq * tq && (int32_t)(nowMs - coolUntil) >= 0 && ringN == PRE) {
    for (int i = 0; i < PRE; i++) memcpy(burst[i], ring[(ringI + i) % PRE], 6);   // oldest first
    bN = PRE;
    memcpy(burst[bN++], m, 6);
    capturing = true; peak2 = j2; clicks = 0;
    return;
  }
  memcpy(ring[ringI], m, 6);
  ringI = (ringI + 1) % PRE;
  if (ringN < PRE) ringN++;
}

static void noteClick(uint8_t src) { if (capturing || done) clicks |= (src & 0x20) ? C_DOUBLE : C_SINGLE; }
static void noteSwitch() { if (capturing || done) clicks |= C_SWITCHED; }

// after a burst is handled: the next one may start this long after
static void release(uint32_t nowMs, uint32_t coolMs) { done = false; coolUntil = nowMs + coolMs; ringN = 0; seq++; }

// a finished burst over serial: "tb <seq> <ms> <n> <clicks> <peak mg>", hex lines "tbd ...", then "tb end"
static void print(uint32_t nowMs) {
  Serial.setTxTimeoutMs(100);
  Serial.printf("tb %u %u %d %u %d\n", (unsigned)seq, (unsigned)nowMs, N, (unsigned)clicks, (int)(peak * 1000));
  static const char* HX = "0123456789abcdef";
  const uint8_t* b = (const uint8_t*)burst;
  char line[4 + 128 + 2];
  for (int o = 0; o < N * 6; o += 64) {
    int n = N * 6 - o < 64 ? N * 6 - o : 64;
    memcpy(line, "tbd ", 4);
    for (int i = 0; i < n; i++) { line[4 + 2 * i] = HX[b[o + i] >> 4]; line[5 + 2 * i] = HX[b[o + i] & 15]; }
    line[4 + 2 * n] = '\n';
    Serial.write((const uint8_t*)line, 5 + 2 * n);
  }
  Serial.println("tb end");
  Serial.setTxTimeoutMs(0);
}

}  // namespace tapcap
