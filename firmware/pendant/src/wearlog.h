// The wear recorder (2026-12-09: test data from a pendant worn for a day). While it's on, the pendant writes how it hangs to the flash
// partition the firmware doesn't otherwise use (the default table's "spiffs", 1.4 MB at 0x290000): ten samples a
// second, each the mean sensor reading over its 100 ms (sensor axes, mg) and the shake level, about 5 hours in all.
// Also every 10 s the battery and the mode, every click the sensor's tap detector sees (single ones too, so the
// double tap's false triggers show), mode and colour switches, and each power-on with its reason and the calibration.
// The animations run as usual. It survives the switch and a battery cut-off (a cut loses at most the last ~6 s), and
// it stays on across power-ons until "rec off".
// Serial: rec | rec on | rec off | rec erase | rec dump. host/wear_pull.py pulls it into a CSV; WEAR_TEST.md says how.
//
// Records are 8 bytes; the first byte is the type (0xFF: erased, the end). Samples carry no time: they are 100 ms
// apart, counted from the last record that does (status, event, boot), which is written whenever the loop was late.
#pragma once
#include <Arduino.h>
#include <string.h>
#include "esp_partition.h"

namespace wearlog {

enum : uint8_t { R_SAMPLE = 0x01, R_STATUS = 0x02, R_EVENT = 0x03, R_BOOT = 0x10, R_CALUP = 0x11, R_CALFACE = 0x12,
                 R_BURST = 0x20, R_BSAMP = 0x21 };   // a tap-capture burst (tapcap.h): a header, then its 400 Hz samples
enum : uint8_t { E_CLICK = 1, E_MODE = 2, E_COLOR = 3, E_REC_ON = 4, E_REC_OFF = 5, E_POWER = 7 };

struct __attribute__((packed)) Rec {
  uint8_t type, a;   // a: sample = shake x 100 (max over the 100 ms); status = mode; event = code; boot = reason
  int16_t x, y, z;   // sample: mean reading, mg; status: x = battery mV, y|z = millis; event: x = arg (E_POWER: 1 on the battery, 2 charger in, 9 to bed), y|z = millis;
};                   // boot: x = boot count, y|z = millis; cal: the calibration reading, mg
static_assert(sizeof(Rec) == 8, "8-byte records");

static const esp_partition_t* part = nullptr;
static uint32_t cap = 0, wr = 0;           // partition size; where the next record goes (bytes)
static Rec buf[64];                        // written to flash every 64 records (6.4 s of samples)
static int bufN = 0;
static bool on = false, full = false;
static bool ready = false;                 // the area was wiped by "rec erase" (NVS "recok"): only then is it ours
static uint32_t winStart = 0, nextStatus = 0;
static float sum[3] = {0, 0, 0};
static int sumN = 0;
static float maxShake = 0;

static inline void putTime(Rec& r, uint32_t ms) { r.y = (int16_t)(ms & 0xFFFF); r.z = (int16_t)(ms >> 16); }
static inline int16_t mg(float g) { float v = g * 1000.0f; return (int16_t)(v > 32000 ? 32000 : (v < -32000 ? -32000 : v)); }

static void flush() {
  if (!part || !bufN) return;
  uint32_t n = (uint32_t)bufN * sizeof(Rec);
  if (wr + n > cap) { full = true; bufN = 0; return; }
  esp_partition_write(part, wr, buf, n);
  wr += n; bufN = 0;
}

static void put(const Rec& r) {
  if (!part || full) return;
  buf[bufN++] = r;
  if (bufN == (int)(sizeof(buf) / sizeof(buf[0]))) flush();
}

static void putTimed(uint8_t type, uint8_t a, int16_t x, uint32_t ms) { Rec r = {type, a, x, 0, 0}; putTime(r, ms); put(r); }

// the end of what's there: the first record whose type byte is still erased (binary search; records are contiguous)
static uint32_t findEnd() {
  uint32_t lo = 0, hi = cap / sizeof(Rec);   // record lo is written, hi is erased (or past the end)
  uint8_t t;
  esp_partition_read(part, 0, &t, 1);
  if (t == 0xFF) return 0;
  while (hi - lo > 1) {
    uint32_t mid = (lo + hi) / 2;
    esp_partition_read(part, mid * sizeof(Rec), &t, 1);
    if (t == 0xFF) hi = mid; else lo = mid;
  }
  return hi * sizeof(Rec);
}

static void writeHeader(uint8_t reason, uint32_t boots, const float up[3], const float face[3]) {
  putTimed(R_BOOT, reason, (int16_t)(boots & 0x7FFF), millis());
  Rec u = {R_CALUP, 0, mg(up[0]), mg(up[1]), mg(up[2])}; put(u);
  Rec f = {R_CALFACE, 0, mg(face[0]), mg(face[1]), mg(face[2])}; put(f);
}

// at power-on: find the partition and the end of the log; if recording is on, start a new session
static void begin(bool erased, bool enabled, uint8_t reason, uint32_t boots, const float up[3], const float face[3]) {
  part = esp_partition_find_first(ESP_PARTITION_TYPE_DATA, ESP_PARTITION_SUBTYPE_DATA_SPIFFS, nullptr);
  if (!part) { Serial.println("rec: no spiffs partition, can't record"); return; }
  cap = part->size;
  ready = erased;
  if (!ready) return;   // it may hold anything (an old MicroPython filesystem): wait for "rec erase"
  wr = findEnd();
  full = wr + sizeof(buf) > cap;
  on = enabled && !full;
  winStart = millis(); nextStatus = winStart;
  if (on) writeHeader(reason, boots, up, face);
}

// every frame with a fresh reading (g, sensor axes) and the shake level; a sample per 100 ms window
static void frame(const float r[3], float shake) {
  if (!on || full) return;
  uint32_t now = millis();
  for (int i = 0; i < 3; i++) sum[i] += r[i];
  sumN++;
  if (shake > maxShake) maxShake = shake;
  if (now - winStart < 100) return;
  if (now - winStart > 250) putTimed(R_STATUS, 0xFF, 0, now);   // the loop was late (a switch): re-sync the clock
  Rec s = {R_SAMPLE, (uint8_t)(maxShake * 100 > 255 ? 255 : maxShake * 100), mg(sum[0] / sumN), mg(sum[1] / sumN), mg(sum[2] / sumN)};
  put(s);
  sum[0] = sum[1] = sum[2] = 0; sumN = 0; maxShake = 0;
  winStart = now;
}

static void status(float batteryV, int mode) {
  if (!on || full) return;
  uint32_t now = millis();
  if ((int32_t)(now - nextStatus) < 0) return;
  nextStatus = now + 10000;
  putTimed(R_STATUS, (uint8_t)mode, (int16_t)(batteryV * 1000.0f), now);
}

// a tap-capture burst (n samples at 400 Hz, mg): kept only while the log has room to spare for the tilt samples
static const uint32_t BURST_RESERVE = 300 * 1024;
static bool burst(const int16_t (*s)[3], int n, uint8_t clicks, int peakMg) {
  if (!on || full || cap - wr < BURST_RESERVE + (uint32_t)(n + 1) * sizeof(Rec)) return false;
  Rec h = {R_BURST, clicks, (int16_t)n, 0, 0}; putTime(h, millis()); put(h);
  for (int i = 0; i < n; i++) { Rec r = {R_BSAMP, (uint8_t)(i == 0 ? (peakMg > 255 * 16 ? 255 : peakMg / 16) : 0), s[i][0], s[i][1], s[i][2]}; put(r); }
  return true;
}

static void event(uint8_t code, int arg) { if (on && !full) putTimed(R_EVENT, code, (int16_t)arg, millis()); }

static void setOn(bool v, uint8_t reason, uint32_t boots, const float up[3], const float face[3]) {
  if (!part) return;
  if (v && !ready) { Serial.println("rec: run \"rec erase\" once first (the area may hold old data)"); return; }
  if (v && !on && !full) { on = true; winStart = millis(); nextStatus = winStart; writeHeader(reason, boots, up, face); event(E_REC_ON, 0); }
  else if (!v && on) { event(E_REC_OFF, 0); flush(); on = false; }
}

static void printStatus() {
  if (!part) { Serial.println("rec: no partition"); return; }
  float hoursUsed = wr / (80.0f * 3600.0f), hoursLeft = (cap - wr) / (80.0f * 3600.0f);   // ~80 bytes a second
  if (!ready) { Serial.println("rec off: not set up yet (\"rec erase\" once, then \"rec on\")"); return; }
  Serial.printf("rec %s%s: %u of %u KB used (~%.1f h recorded, ~%.1f h left)\n", on ? "ON" : "off", full ? " (FULL)" : "",
                (unsigned)((wr + bufN * sizeof(Rec)) / 1024), (unsigned)(cap / 1024), hoursUsed, hoursLeft);
}

// wipes the log (a few seconds; the screen pauses). Recording, if on, starts a new session afterwards
static void erase(uint8_t reason, uint32_t boots, const float up[3], const float face[3]) {
  if (!part) return;
  bool was = on;
  on = false; bufN = 0;
  Serial.println("rec erase: erasing 1.4 MB...");
  uint32_t t0 = millis();
  for (uint32_t o = 0; o < cap; o += 65536) {
    esp_err_t e = esp_partition_erase_range(part, o, 65536);
    if (e != ESP_OK) { Serial.printf("rec erase: FAILED at %u (%s)\n", (unsigned)o, esp_err_to_name(e)); return; }
    delay(1);
  }
  // check it: every 4 KB sector's first and last 64 bytes read back erased
  uint8_t b[64];
  for (uint32_t o = 0; o < cap; o += 4096)
    for (uint32_t q = 0; q < 2; q++) {
      esp_partition_read(part, o + q * (4096 - 64), b, 64);
      for (int i = 0; i < 64; i++) if (b[i] != 0xFF) { Serial.printf("rec erase: NOT ERASED at %u\n", (unsigned)(o + q * 4032 + i)); return; }
    }
  wr = 0; full = false; ready = true;
  Serial.printf("rec erase: done in %.1f s, checked\n", (millis() - t0) / 1000.0f);
  if (was) setOn(true, reason, boots, up, face);
}

// one line of the dump: "ro <offset> <hex of up to 64 bytes> <checksum>". The offset lets the host see a line USB dropped and ask
// for it again with "rec read <offset>" (2026-12-10: a 10 KB pull lost a line; a 1.4 MB one lost 1.9 KB).
// The checksum (FNV-1a over the offset and the bytes) catches the start of one line spliced to the end of another.
static void dumpLine(uint32_t o) {
  static const char* HX = "0123456789abcdef";
  if (!part || !ready || o >= wr) { Serial.println("ro none"); return; }
  uint8_t b[64];
  char line[16 + 128 + 12];
  uint32_t n = wr - o < 64 ? wr - o : 64;
  esp_partition_read(part, o, b, n);
  int k = snprintf(line, 16, "ro %u ", (unsigned)o);
  uint32_t h = (2166136261u ^ o) * 16777619u;
  for (uint32_t i = 0; i < n; i++) { line[k++] = HX[b[i] >> 4]; line[k++] = HX[b[i] & 15]; h = (h ^ b[i]) * 16777619u; }
  k += snprintf(line + k, 12, " %08x\n", (unsigned)h);
  Serial.write((const uint8_t*)line, k);
}

// the whole log as hex, 64 bytes a line, between "rec dump <bytes>" and "rec dump end" (host/wear_pull.py reads it)
static void dump() {
  if (!part || !ready) { Serial.println("rec dump 0\nrec dump end"); return; }
  flush();
  Serial.setTxTimeoutMs(500);   // wait for the computer instead of dropping lines (the animation pauses meanwhile)
  Serial.printf("rec dump %u\n", (unsigned)wr);
  for (uint32_t o = 0; o < wr; o += 64) {
    dumpLine(o);
    if ((o & 4095) == 0) delay(1);
  }
  Serial.println("rec dump end");
  Serial.flush();
  Serial.setTxTimeoutMs(0);
}

}  // namespace wearlog
