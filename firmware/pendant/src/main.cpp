// The pendant: motion-driven animations ("modes") on the Waveshare ESP32-C3-LCD-0.71 (GC9D01, 160x160) with a
// SparkFun Micro LIS3DH on GPIO0 (SDA) / GPIO3 (SCL). Mode 0 is the fluid, a FLIP liquid that follows gravity; the
// registry is in modes.h and MODES.md says how to add one. Only the active mode's memory exists.
//
// Serial commands (115200, newline): info | acc | anim N|<name>|next | color lagoon|ember|violet | cal auto | cal up |
// cal face | top 0-3 | mirror 0|1 | tap on|off|<mg>|log|capture | tap trig <mg> | fifo | rec [on|off|erase|dump] | bat [hold <mv>] |
// charge [<pct> [<min>]|full|low|off] | power test | sleep on|off | reset. Settings live in flash (NVS) and survive power-off.
//   rec      : the wear recorder (wearlog.h, WEAR_TEST.md): how the pendant hangs, 10x a second, into flash
//   anim     : switch mode (anim alone lists them); the choice is saved under its own NVS key, "anim"
//   tap      : the double tap's threshold in mg (tap alone shows it); saved under its own NVS key, "tap"
//   cal up   : record the sensor while the pendant hangs upright (cord end up, USB-C down, screen facing you)
//   cal face : record the sensor while it lies face up on a table
//   top N    : which screen edge is the cord end (0 top, 1 right, 2 bottom, 3 left); mirror flips left/right
//   bat      : what the battery sense makes of it (power.h); "bat hold <mv>" sets what this pendant reads at 4.2 V
//   charge   : show the charging screen with made-up numbers for 30 s, to look at it
//   power test: at the next power-on without a computer, step through six power states, 15 s each, for a USB meter
//   reset    : start the current mode afresh
// Plugged in, the charging screen (modes/charge_mode.h) takes the animation's place; a double tap brings the animation back.
// On the battery the chip sleeps between frames; nearly empty, it says so, goes black and stays asleep until it's charged.
// With no computer:
//   double tap the case             -> next mode in the playlist (modes.h PLAYLIST, saved); dots show the playlist
//   lay it face down and still for 1.5 s, then pick it up -> next colour (saved); three dots show the colours
#include <Arduino.h>
#include <Wire.h>
#include <Preferences.h>
#include "driver/spi_master.h"
#include "driver/gpio.h"
#include "esp_heap_caps.h"
#include "esp_system.h"
#include "esp_sleep.h"
#include "soc/usb_serial_jtag_struct.h"
#include "tuning.h"
#include "motion.h"
#include "gfx.h"
#include "modes.h"
#include "modes/charge_mode.h"
#include "power.h"
#include "switchfx.h"
#include "wearlog.h"
#include "tapcap.h"

static const int PIN_DC = 4, PIN_CS = 5, PIN_SCK = 6, PIN_MOSI = 7, PIN_RST = 8;
static const int PIN_SDA = 0, PIN_SCL = 3, PIN_BAT = 1;
static const uint8_t LIS = 0x19;
static const int FB_BYTES = 160 * 160 * 2;
static const int CHUNK = FB_BYTES / 2;          // the C3's SPI moves at most 32 KB per transaction

static spi_device_handle_t lcd;
static uint16_t* fb;
static Preferences prefs;
static bool sensorOk = false;

static anim::Mode* mode = nullptr;   // the active mode: on the heap, alone
static int modeIdx = 0;
static anim::InputShaper shaper;     // sensor -> each frame's anim::Input (smoothing, tilt boost, shake)
static FaceDownGesture gesture;
static SwitchFx fx;                  // fade-in and mode dots after a switch
static uint32_t lastLoop = 0;        // micros() at the last frame's start (0: next frame's dt is 1/FPS)

static power::Sense sense;           // is the charger in?
static power::Gauge gauge;           // how full, how long to go
static anim::ChargeMode* chargeScr = nullptr;   // the charging screen, while it's the one showing (then mode points at it)
static bool chargeAway = false;      // a double tap sent it away: not again until the next plug-in
static uint32_t demoUntil = 0;       // serial "charge": made-up numbers until then
static bool napOn = true;            // serial "sleep": the chip may sleep between frames on the battery
static uint32_t sleptUs = 0;         // how long it has slept since the last look
static bool usbStale = false;        // it has slept since USB last worked
// serial "sleep test": each mode for 6 s, asleep between frames though a computer is in (USB drops out meanwhile)
static int napTest = -1;             // the mode being tested, or -1
static uint32_t napTestAt = 0, napTestFrames = 0;
static struct { float fps, asleep, mv; } napRes[anim::COUNT];

struct Settings {
  int32_t color;
  float aUp[3];     // sensor reading (g) hanging upright
  float aFace[3];   // sensor reading lying face up
  int32_t top;
  int32_t mirror;
} cfg;

static float BX[3], BY[3];        // the pendant's right and down, in sensor axes
static float FZ[3];               // the face-up reading, normalised: out of the screen, in sensor axes
static int upX, upY, rtX, rtY;    // the pendant's up and right, in screen axes

// ---------------------------------------------------------------- screen
static void lcdCmd(uint8_t c, const uint8_t* d = nullptr, int n = 0) {
  spi_transaction_t t = {};
  gpio_set_level((gpio_num_t)PIN_DC, 0);
  t.length = 8; t.flags = SPI_TRANS_USE_TXDATA; t.tx_data[0] = c;
  spi_device_polling_transmit(lcd, &t);
  if (n > 0) {
    uint8_t buf[40];
    memcpy(buf, d, n);
    gpio_set_level((gpio_num_t)PIN_DC, 1);
    spi_transaction_t u = {};
    u.length = 8 * n; u.tx_buffer = buf;
    spi_device_polling_transmit(lcd, &u);
  }
}

// Waveshare's GC9D01 start-up sequence (ESP32-C3-LCD-0.71 demo, TFT_eSPI GC9D01_Init.h): cmd, count, data...
static const uint8_t INIT[] = {
  0xFE, 0, 0xEF, 0,
  0x80, 1, 0xFF, 0x81, 1, 0xFF, 0x82, 1, 0xFF, 0x83, 1, 0xFF, 0x84, 1, 0xFF, 0x85, 1, 0xFF, 0x86, 1, 0xFF,
  0x87, 1, 0xFF, 0x88, 1, 0xFF, 0x89, 1, 0xFF, 0x8A, 1, 0xFF, 0x8B, 1, 0xFF, 0x8C, 1, 0xFF, 0x8D, 1, 0xFF,
  0x8E, 1, 0xFF, 0x8F, 1, 0xFF,
  0x3A, 1, 0x05,
  0xEC, 1, 0x01,
  0x74, 7, 0x02, 0x0E, 0x00, 0x00, 0x00, 0x00, 0x00,
  0x98, 1, 0x3E, 0x99, 1, 0x3E,
  0xB5, 2, 0x0D, 0x0D,
  0x60, 4, 0x38, 0x0F, 0x79, 0x67,
  0x61, 4, 0x38, 0x11, 0x79, 0x67,
  0x64, 6, 0x38, 0x17, 0x71, 0x5F, 0x79, 0x67,
  0x65, 6, 0x38, 0x13, 0x71, 0x5B, 0x79, 0x67,
  0x6A, 2, 0x00, 0x00,
  0x6C, 7, 0x22, 0x02, 0x22, 0x02, 0x22, 0x22, 0x50,
  0x6E, 32, 0x03, 0x03, 0x01, 0x01, 0x00, 0x00, 0x0F, 0x0F, 0x0D, 0x0D, 0x0B, 0x0B, 0x09, 0x09, 0x00, 0x00,
            0x00, 0x00, 0x0A, 0x0A, 0x0C, 0x0C, 0x0E, 0x0E, 0x10, 0x10, 0x00, 0x00, 0x02, 0x02, 0x04, 0x04,
  0xBF, 1, 0x01,
  0xF9, 1, 0x40,
  0x9B, 1, 0x3B,
  0x93, 3, 0x33, 0x7F, 0x00,
  0x7E, 1, 0x30,
  0x70, 6, 0x0D, 0x02, 0x08, 0x0D, 0x02, 0x08,
  0x71, 3, 0x0D, 0x02, 0x08,
  0x91, 2, 0x0E, 0x09,
  0xC3, 1, 0x19, 0xC4, 1, 0x19, 0xC9, 1, 0x3C,
  0xF0, 6, 0x53, 0x15, 0x0A, 0x04, 0x00, 0x3E,
  0xF2, 6, 0x53, 0x15, 0x0A, 0x04, 0x00, 0x3A,
  0xF1, 6, 0x56, 0xA8, 0x7F, 0x33, 0x34, 0x5F,
  0xF3, 6, 0x52, 0xA4, 0x7F, 0x33, 0x34, 0xDF,
  0x36, 1, 0x00,
};

static void lcdInit() {
  gpio_set_direction((gpio_num_t)PIN_DC, GPIO_MODE_OUTPUT);
  gpio_set_direction((gpio_num_t)PIN_RST, GPIO_MODE_OUTPUT);
  spi_bus_config_t bus = {};
  bus.mosi_io_num = PIN_MOSI; bus.miso_io_num = -1; bus.sclk_io_num = PIN_SCK;
  bus.quadwp_io_num = -1; bus.quadhd_io_num = -1; bus.max_transfer_sz = CHUNK + 16;
  spi_bus_initialize(SPI2_HOST, &bus, SPI_DMA_CH_AUTO);
  spi_device_interface_config_t dev = {};
  dev.clock_speed_hz = LCD_SPI_HZ; dev.mode = 0; dev.spics_io_num = PIN_CS; dev.queue_size = 2;
  spi_bus_add_device(SPI2_HOST, &dev, &lcd);
  gpio_set_level((gpio_num_t)PIN_RST, 1); delay(5);
  gpio_set_level((gpio_num_t)PIN_RST, 0); delay(20);
  gpio_set_level((gpio_num_t)PIN_RST, 1); delay(120);
  for (size_t i = 0; i < sizeof(INIT);) {
    uint8_t c = INIT[i], n = INIT[i + 1];
    lcdCmd(c, &INIT[i + 2], n);
    i += 2 + n;
  }
  lcdCmd(0x11); delay(200);
  lcdCmd(0x29); delay(20);
}

static spi_transaction_t ft[2];
static bool inflight = false;

static void waitFrame() {
  if (!inflight) return;
  spi_transaction_t* r;
  spi_device_get_trans_result(lcd, &r, portMAX_DELAY);
  spi_device_get_trans_result(lcd, &r, portMAX_DELAY);
  inflight = false;
}

static void sendFrame() {
  waitFrame();
  static const uint8_t win[4] = {0, 0, 0, 159};
  lcdCmd(0x2A, win, 4);
  lcdCmd(0x2B, win, 4);
  lcdCmd(0x2C);
  gpio_set_level((gpio_num_t)PIN_DC, 1);
  for (int k = 0; k < 2; k++) {
    memset(&ft[k], 0, sizeof(ft[k]));
    ft[k].length = 8 * CHUNK;
    ft[k].tx_buffer = (const uint8_t*)fb + k * CHUNK;
    spi_device_queue_trans(lcd, &ft[k], portMAX_DELAY);
  }
  inflight = true;
}

// ---------------------------------------------------------------- sensor
static void lisWrite(uint8_t reg, uint8_t v) {
  Wire.beginTransmission(LIS); Wire.write(reg); Wire.write(v); Wire.endTransmission();
}

static bool lisInit() {
  Wire.begin(PIN_SDA, PIN_SCL, 400000);
  Wire.beginTransmission(LIS); Wire.write(0x0F);
  if (Wire.endTransmission(false) != 0) return false;
  if (Wire.requestFrom((int)LIS, 1) != 1) return false;
  uint8_t who = Wire.read();
  if (who != 0x33) return false;
  lisWrite(0x20, 0x77);   // 400 Hz (200 until 2026-12-09: the tap capture wants the finer view), x/y/z on
  lisWrite(0x23, 0x98);   // block update, high resolution, +-4 g (was +-2: a firm tap clipped)
  return true;
}

static bool lisRead8(uint8_t reg, uint8_t& v) {
  Wire.beginTransmission(LIS); Wire.write(reg);
  if (Wire.endTransmission(false) != 0) return false;
  if (Wire.requestFrom((int)LIS, 1) != 1) return false;
  v = Wire.read();
  return true;
}

// ---- double tap: the LIS3DH's own double-click detector (datasheet "click and double-click recognition", ST AN3308)
// runs at the 400 Hz output rate on high-passed data (8 Hz), so gravity, leaning and slow sway never count; the loop
// reads its latched CLICK_SRC once a frame. Times are in samples (2.5 ms at 400 Hz).
#ifndef TAP_MG_DEFAULT
#define TAP_MG_DEFAULT 1200     // a tap must jolt the case past this, in mg after the high-pass; serial "tap <mg>"
#endif
// Tuned 2026-12-10 on the maker's recorded taps (host/tap_tune.py): a real tap is ~5 ms of 1-4 g, the two 180-440 ms apart;
// bumps and walking last 30-90 ms. (500 mg / 70 ms before that would have fired on 1 in 4 of the walking jolts.)
#define TAP_LIMIT 6             // a tap is over within 15 ms
#define TAP_LATENCY 50          // the second tap can't start until 125 ms after the first ...
#define TAP_WINDOW 160          // ... and must start within the 400 ms after that
#define TAP_COOLDOWN_MS 1000    // after any switch, taps are ignored this long
#define TAP_SHAKE_MAX 0.8f      // a double tap during a brisk shake (ShakeMeter level) is ignored
static int32_t tapMg = TAP_MG_DEFAULT;   // 0: off
static uint32_t tapQuietUntil = 0;       // millis() before which a double tap is ignored
static bool tapLog = false;              // serial "tap log": print every click the sensor sees (single ones too)

static void lisTapSetup() {
  if (!sensorOk) return;
  if (tapMg <= 0) { lisWrite(0x38, 0x00); return; }                    // CLICK_CFG: no clicks
  int ths = (int)((tapMg * 128 + 2000) / 4000);                        // 1 LSB = 4 g / 128 = 31 mg at +-4 g
  ths = ths < 1 ? 1 : ths > 127 ? 127 : ths;
  lisWrite(0x21, 0x04);   // CTRL_REG2: high-pass (4 Hz at 200 Hz) on the click detector only; FDS 0 keeps the data raw
  lisWrite(0x22, 0x80);   // CTRL_REG3: click on INT1 (that pin isn't wired; CLICK_SRC is polled)
  lisWrite(0x38, tapLog || wearlog::on || tapcap::live ? 0x3F : 0x2A);   // CLICK_CFG: double click on x, y, z (single too: logs)
  lisWrite(0x3A, ths);          // CLICK_THS, LIR_Click OFF. With it on, reading CLICK_SRC between the two taps makes the
                                // sensor forget the first one, and the loop reads it every frame: no double ever got through
  lisWrite(0x3B, TAP_LIMIT);
  lisWrite(0x3C, TAP_LATENCY);
  lisWrite(0x3D, TAP_WINDOW);
  uint8_t v;
  lisRead8(0x26, v);      // REFERENCE: reading it settles the high-pass at the present reading
  lisRead8(0x39, v);      // CLICK_SRC: drop anything stale
}

// true once per double tap. Not latched, CLICK_SRC shows a click for TAP_LATENCY (125 ms: two or three frames), so each
// is taken on the frame its bit first shows. Test DCLICK and SCLICK, not IA, which a lone single click doesn't set. With "tap log" on, every
// click is printed: single or double, the axes it crossed the threshold on, and its sign
static bool lisDoubleTap() {
  static uint8_t was = 0;
  uint8_t src;
  if (tapMg <= 0 || !lisRead8(0x39, src)) return false;
  uint8_t now = src & 0x30, rose = now & ~was;
  was = now;
  if (!rose) return false;
  wearlog::event(wearlog::E_CLICK, src);
  tapcap::noteClick(src);
  if (tapLog) Serial.printf("tap log: %s click on %s%s%s (%s)\n", (rose & 0x20) ? "DOUBLE" : "single", (src & 1) ? "x" : "",
                            (src & 2) ? "y" : "", (src & 4) ? "z" : "", (src & 8) ? "negative" : "positive");
  return (rose & 0x20) != 0;
}

static const char* resetReason() {
  switch (esp_reset_reason()) {
    case ESP_RST_POWERON: return "power on";
    case ESP_RST_BROWNOUT: return "BROWNOUT (the battery sagged too low)";
    case ESP_RST_PANIC: return "CRASH (panic)";
    case ESP_RST_INT_WDT: case ESP_RST_TASK_WDT: case ESP_RST_WDT: return "WATCHDOG (stuck)";
    case ESP_RST_SW: return "restart";
    case ESP_RST_USB: return "usb";
    case ESP_RST_DEEPSLEEP: return "deep sleep";
    default: return "other";
  }
}

static bool lisRead(float a[3]) {
  Wire.beginTransmission(LIS); Wire.write(0x28 | 0x80);
  if (Wire.endTransmission(false) != 0) return false;
  if (Wire.requestFrom((int)LIS, 6) != 6) return false;
  for (int i = 0; i < 3; i++) {
    int lo = Wire.read(), hi = Wire.read();
    int16_t v = (int16_t)(lo | (hi << 8));
    a[i] = (v >> 4) * 0.002f;   // 12 bits, 2 mg a step at +-4 g
  }
  return true;
}

// the FIFO in stream mode while the tap capture is wanted ("tap capture"; the wear recorder kept it on until double tap was settled, 2026-12-10): the loop then
// reads every sample (~17 a frame, ~3 ms); otherwise bypass, and the loop reads just the newest, as before
static bool fifoOn = false;
static void lisFifo(bool on) {
  if (!sensorOk || on == fifoOn) return;
  fifoOn = on;
  lisWrite(0x2E, 0x00);                 // FIFO_CTRL: bypass (also empties it)
  lisWrite(0x24, on ? 0x40 : 0x00);     // CTRL_REG5: FIFO_EN
  if (on) lisWrite(0x2E, 0x80);         // stream mode
}

// every sample waiting in the FIFO (400 Hz, at most 32): each goes to the tap capture, their mean to m
static bool lisReadFifo(float m[3]) {
  if (!fifoOn) return lisRead(m);
  uint8_t src;
  if (!lisRead8(0x2F, src)) return false;                 // FIFO_SRC: OVRN (full), FSS (unread samples)
  int n = (src & 0x40) ? 32 : (src & 0x1F);
  int32_t sum[3] = {0, 0, 0};
  int got = 0;
  uint32_t now = millis();
  while (n > 0) {
    int k = n > 20 ? 20 : n;                              // 120 bytes: inside Wire's 128-byte buffer
    Wire.beginTransmission(LIS); Wire.write(0x28 | 0x80); // in FIFO mode the address wraps 0x2D -> 0x28: a burst
    if (Wire.endTransmission(false) != 0) break;          // reads k samples
    if (Wire.requestFrom((int)LIS, 6 * k) != 6 * k) break;
    for (int j = 0; j < k; j++) {
      int16_t s[3];
      for (int i = 0; i < 3; i++) { int lo = Wire.read(), hi = Wire.read(); s[i] = (int16_t)(((int16_t)(lo | (hi << 8)) >> 4) * 2); }
      tapcap::feed(s, now);
      for (int i = 0; i < 3; i++) sum[i] += s[i];
      got++;
    }
    n -= k;
  }
  if (!got) return false;
  for (int i = 0; i < 3; i++) m[i] = sum[i] * 0.001f / got;
  return true;
}

// ---------------------------------------------------------------- settings and orientation
static void norm3(float v[3]) { float l = sqrtf(v[0] * v[0] + v[1] * v[1] + v[2] * v[2]); if (l > 1e-6f) { v[0] /= l; v[1] /= l; v[2] /= l; } }

static void computeBasis() {
  float y[3] = {-cfg.aUp[0], -cfg.aUp[1], -cfg.aUp[2]}; norm3(y);          // down, toward USB-C
  float z[3] = {-cfg.aFace[0], -cfg.aFace[1], -cfg.aFace[2]}; norm3(z);    // into the screen
  float d = z[0] * y[0] + z[1] * y[1] + z[2] * y[2];
  for (int i = 0; i < 3; i++) z[i] -= d * y[i];
  norm3(z);
  float x[3] = {y[1] * z[2] - y[2] * z[1], y[2] * z[0] - y[0] * z[2], y[0] * z[1] - y[1] * z[0]};  // right
  memcpy(BX, x, sizeof BX); memcpy(BY, y, sizeof BY);
  memcpy(FZ, cfg.aFace, sizeof FZ); norm3(FZ);
  static const int UX[4] = {0, 1, 0, -1}, UY[4] = {-1, 0, 1, 0};
  int t = cfg.top & 3;
  upX = UX[t]; upY = UY[t];
  rtX = -upY; rtY = upX;
  if (cfg.mirror) { rtX = -rtX; rtY = -rtY; }
}

// gravity on the screen, in g (x right, y down)
static void screenGravity(const float a[3], float& gx, float& gy) {
  float cx = -(a[0] * BX[0] + a[1] * BX[1] + a[2] * BX[2]);
  float cy = -(a[0] * BY[0] + a[1] * BY[1] + a[2] * BY[2]);
  gx = cx * rtX - cy * upX;
  gy = cx * rtY - cy * upY;
}

static void loadSettings() {
  cfg.color = 0; cfg.top = 0; cfg.mirror = 0;
  cfg.aUp[0] = 0; cfg.aUp[1] = 1; cfg.aUp[2] = 0;
  cfg.aFace[0] = 0; cfg.aFace[1] = 0; cfg.aFace[2] = 1;
  prefs.begin("pendant", true);
  if (prefs.getBytesLength("cfg") == sizeof(cfg)) prefs.getBytes("cfg", &cfg, sizeof(cfg));
  prefs.end();
}

static void saveSettings() {
  prefs.begin("pendant", false);
  prefs.putBytes("cfg", &cfg, sizeof(cfg));
  prefs.end();
}

static void averageAccel(float a[3], int n) {
  a[0] = a[1] = a[2] = 0;
  int got = 0;
  for (int i = 0; i < n; i++) {
    float r[3];
    if (lisRead(r)) { a[0] += r[0]; a[1] += r[1]; a[2] += r[2]; got++; }
    delay(10);
  }
  if (got) { a[0] /= got; a[1] /= got; a[2] /= got; }
}

static uint32_t clockUs() { return (uint32_t)micros(); }

static float batteryRaw() { return (float)(analogReadMilliVolts(PIN_BAT) * 2); }   // mV, one reading
static float batteryVolts() { return (sense.primed ? sense.mv : batteryRaw()) / 1000.0f; }

static void printBattery() {
  static const char* const N[] = {"not sure yet", "on the battery", "charger in"};
  Serial.printf("bat %.0f mV (8 s: %.0f, readings stray %.1f)  %s for %lu s  before the plug-in %.0f  hold %.0f", sense.mv, sense.slow, sense.spread,
                N[sense.state], (unsigned long)((millis() - sense.since) / 1000), sense.before, gauge.hold);
  if (sense.noBattery()) Serial.printf("  BATTERY SWITCHED OFF");
  else if (sense.state == power::Sense::CHARGING) Serial.printf("  %d%%, %d min to go%s", gauge.percent(), gauge.minutes(), gauge.full ? ", FULL" : "");
  else Serial.printf("  about %.0f%%", power::Gauge::runPercent(sense.slow));
  Serial.printf("\n");
}

static void printModes() {
  Serial.printf("anim %s  (", mode ? mode->name() : "(none)");
  for (int i = 0; i < anim::COUNT; i++) Serial.printf("%s%d %s", i ? ", " : "", i, anim::REGISTRY[i].name);
  Serial.printf(")\nplaylist (double tap):");
  for (int k = 0; k < anim::PLAYLIST_N; k++) Serial.printf(" %s", anim::PLAYLIST[k]);
  Serial.printf("\n");
}

static void printInfo() {
  Serial.printf("color %s  top %d  mirror %d  sensor %s\n", gfx::colorway(cfg.color).name, (int)cfg.top, (int)cfg.mirror, sensorOk ? "ok" : "MISSING");
  Serial.printf("cal up %+.2f %+.2f %+.2f   cal face %+.2f %+.2f %+.2f\n", cfg.aUp[0], cfg.aUp[1], cfg.aUp[2], cfg.aFace[0], cfg.aFace[1], cfg.aFace[2]);
  if (tapMg > 0) Serial.printf("tap %d mg (double tap: next mode; face down, then up: next colour)\n", (int)tapMg);
  else Serial.printf("tap off (face down, then up: next colour)\n");
  printModes();
  printBattery();
  Serial.printf("battery %.2f V  free heap %u  largest block %u\n", batteryVolts(), (unsigned)ESP.getFreeHeap(),
                (unsigned)heap_caps_get_largest_free_block(MALLOC_CAP_8BIT));
  Serial.printf("last restart: %s, %lu s ago\n", resetReason(), (unsigned long)(millis() / 1000));
}

// ---------------------------------------------------------------- modes
// The chosen mode is saved by name under its own key: adding it to cfg would change sizeof(cfg), and loadSettings
// would then throw away the calibration.
static int loadMode() {
  prefs.begin("pendant", true);
  String n = prefs.isKey("anim") ? prefs.getString("anim", "") : String();
  prefs.end();
  int i = anim::find(n.c_str());
  return i < 0 ? 0 : i;
}

static void saveMode() {
  prefs.begin("pendant", false);
  if (prefs.getString("anim", "") != anim::REGISTRY[modeIdx].name) prefs.putString("anim", anim::REGISTRY[modeIdx].name);
  prefs.end();
}

// the double tap's threshold, under its own key for the same reason as "anim"
static void loadTap() {
  prefs.begin("pendant", true);
  tapMg = prefs.isKey("tap") ? prefs.getInt("tap", TAP_MG_DEFAULT) : TAP_MG_DEFAULT;
  prefs.end();
}

static void saveTap() {
  prefs.begin("pendant", false);
  prefs.putInt("tap", tapMg);
  prefs.end();
}

static anim::Setup modeSetup(bool fresh) {
  anim::Setup s = {cfg.color, upX, upY, rtX, rtY, 0.0f, 1.0f, clockUs};
  if (fresh && sensorOk) { float a[3]; averageAccel(a, 4); screenGravity(a, s.downX, s.downY); }
  return s;
}

// Leave the current mode (its memory is freed first), make mode idx, and fade it in. Falls back to the fluid if
// there isn't the memory. dots: show the mode-indicator dots (a switch); save: remember it in NVS.
static void switchTo(int idx, bool dots, bool save) {
  waitFrame();
  delete mode; mode = nullptr; chargeScr = nullptr;
  mode = anim::create(idx);
  if (!mode) {
    Serial.printf("anim: ERROR not enough memory for %s (free heap %u, largest block %u)%s\n", anim::REGISTRY[idx].name,
                  (unsigned)ESP.getFreeHeap(), (unsigned)heap_caps_get_largest_free_block(MALLOC_CAP_8BIT), idx ? ", back to fluid" : "");
    if (idx != 0) { idx = 0; mode = anim::create(0); }
  }
  modeIdx = idx;
  if (mode) mode->setup(modeSetup(true));
  shaper.restart();
  int pp = anim::playlistPos(idx);              // the dots show the playlist; a mode outside it just fades in
  fx.start(pp < 0 ? 0 : pp, anim::PLAYLIST_N, dots && pp >= 0, cfg.color, upX, upY, rtX, rtY);
  if (save) saveMode();
  wearlog::event(wearlog::E_MODE, idx);
  lastLoop = 0;
  tapQuietUntil = millis() + TAP_COOLDOWN_MS;
  Serial.printf("anim %s  free heap %u\n", mode ? mode->name() : "(none)", (unsigned)ESP.getFreeHeap());
}

// the charging screen in place of the animation; modeIdx keeps the animation to go back to
static const int CHARGE_IDX = 0x7E;             // how the wear recorder logs it
static void showCharge() {
  if (chargeScr) return;
  waitFrame();
  delete mode; mode = nullptr;
  chargeScr = new (std::nothrow) anim::ChargeMode();
  if (!chargeScr) { switchTo(modeIdx, false, false); return; }
  mode = chargeScr;
  mode->setup(modeSetup(false));
  shaper.restart();
  fx.start(0, 1, false, cfg.color, upX, upY, rtX, rtY);
  wearlog::event(wearlog::E_MODE, CHARGE_IDX);
  lastLoop = 0;
  Serial.printf("charging screen  free heap %u\n", (unsigned)ESP.getFreeHeap());
}

// colour or orientation changed: the mode rebuilds its tables and keeps its state
static void resetupMode() {
  shaper.setRest((float)-upX, (float)-upY);    // hanging straight = toward USB-C
  waitFrame();
  if (mode) mode->setup(modeSetup(false));
  if (fx.active()) fx.place(cfg.color, upX, upY, rtX, rtY);
}

// the face-down gesture: the next colourway, saved; the mode keeps running and fades in with one dot per colour
static void nextColor() {
  cfg.color = (cfg.color + 1) % gfx::NCOLORWAYS;
  saveSettings(); resetupMode();
  fx.start(cfg.color, gfx::NCOLORWAYS, true, cfg.color, upX, upY, rtX, rtY);
  wearlog::event(wearlog::E_COLOR, cfg.color);
  lastLoop = 0;
  tapQuietUntil = millis() + TAP_COOLDOWN_MS;
  Serial.printf("color %s\n", gfx::colorway(cfg.color).name);
}

// "cal auto": while the animation runs, watch for the two poses held still for about 2 s each:
// upright (sensor z, which faces out of the screen, near level) and face up (sensor z near vertical).
static uint32_t calUntil = 0;
static bool gotUp = false, gotFace = false;
static float ring[48][3];
static int ringN = 0, ringI = 0;

static void calFeed(const float r[3]) {
  memcpy(ring[ringI], r, sizeof(ring[0])); ringI = (ringI + 1) % 48; if (ringN < 48) ringN++;
  if (!calUntil) return;
  if ((int32_t)(millis() - calUntil) > 0) {
    Serial.printf("cal auto timed out (upright %s, face up %s)\n", gotUp ? "got" : "missing", gotFace ? "got" : "missing");
    calUntil = 0; return;
  }
  if (ringN < 48) return;
  float m[3] = {0, 0, 0}, dev = 0;
  for (int i = 0; i < 48; i++) for (int k = 0; k < 3; k++) m[k] += ring[i][k] / 48.0f;
  for (int i = 0; i < 48; i++) for (int k = 0; k < 3; k++) dev = fmaxf(dev, fabsf(ring[i][k] - m[k]));
  float mag = sqrtf(m[0] * m[0] + m[1] * m[1] + m[2] * m[2]);
  if (dev > 0.05f || mag < 0.85f || mag > 1.15f) return;
  if (fabsf(m[2]) < 0.45f && !gotUp) { memcpy(cfg.aUp, m, sizeof m); gotUp = true; Serial.printf("cal auto: upright %+.3f %+.3f %+.3f\n", m[0], m[1], m[2]); ringN = 0; }
  else if (fabsf(m[2]) > 0.85f && !gotFace) { memcpy(cfg.aFace, m, sizeof m); gotFace = true; Serial.printf("cal auto: face up %+.3f %+.3f %+.3f\n", m[0], m[1], m[2]); ringN = 0; }
  if (gotUp && gotFace) {
    saveSettings(); computeBasis(); resetupMode();
    Serial.println("cal auto: done, saved"); calUntil = 0;
  }
}

// the wear recorder's settings: on/off, whether its flash area was wiped by "rec erase", and a power-on count
static bool recOnSaved = false, recOk = false;
static uint32_t boots = 0;
static void loadRec() {
  prefs.begin("pendant", true);
  recOnSaved = prefs.getBool("rec", false); recOk = prefs.getBool("recok", false); boots = prefs.getUInt("boots", 0);
  prefs.end();
  if (recOnSaved) { boots++; prefs.begin("pendant", false); prefs.putUInt("boots", boots); prefs.end(); }
}
static void saveRec() {
  prefs.begin("pendant", false);
  prefs.putBool("rec", recOnSaved); prefs.putBool("recok", recOk);
  prefs.end();
}

static void handleCommand(String line) {
  line.trim();
  if (line == "info") { printInfo(); return; }
  if (line == "acc") { float a[3]; averageAccel(a, 20); Serial.printf("acc %+.3f %+.3f %+.3f\n", a[0], a[1], a[2]); return; }
  if (line == "cal auto") { gotUp = gotFace = false; ringN = 0; calUntil = millis() + 120000; Serial.println("cal auto: hold it upright and still, then lay it face up and still (2 minutes)"); return; }
  if (line == "reset") { switchTo(modeIdx, false, false); return; }
  if (line == "bat" || line.startsWith("bat ")) {
    if (line.startsWith("bat hold ")) {
      int v = line.substring(9).toInt();
      if (v < 4050 || v > 4300) { Serial.println("bat hold: 4050-4300 mV"); return; }
      gauge.hold = v; prefs.begin("pendant", false); prefs.putInt("hold", v); prefs.end();
    }
    printBattery(); return;
  }
  if (line.startsWith("charge")) {
    String arg = line.substring(6); arg.trim();
    if (arg == "off") { demoUntil = 0; chargeAway = true; if (chargeScr) switchTo(modeIdx, false, false); return; }
    demoUntil = 0; chargeAway = false; showCharge();
    if (!chargeScr) return;
    anim::ChargeState c;
    if (arg == "full") c.kind = anim::ChargeState::FULL;
    else if (arg == "low") c.kind = anim::ChargeState::LOW_BATTERY;
    else if (arg == "switch") c.kind = anim::ChargeState::SWITCH_OFF;
    else if (arg.length()) { int p = 50, m = -1; sscanf(arg.c_str(), "%d %d", &p, &m); c.pct = p; c.minutes = m; }
    if (arg.length()) { chargeScr->state = c; demoUntil = millis() + 30000; }
    return;
  }
  if (line == "power test") {
    prefs.begin("pendant", false); prefs.putBool("ptest", true); prefs.end();
    Serial.println("power test: armed. Switch the battery off, put the USB meter on a wall charger, and plug in: it starts by itself"); return;
  }
  if (line == "sleep test") {
    Serial.printf("sleep test: %d s, USB drops out; then ask \"sleep results\"\n", anim::COUNT * 6); Serial.flush(); delay(50);
    chargeAway = true; napTest = 0; napTestAt = 0; return;
  }
  if (line == "sleep results") {
    for (int i = 0; i < anim::COUNT; i++) Serial.printf("sleep %-10s %.1f fps  asleep %.0f%%  %.0f mV\n", anim::REGISTRY[i].name, napRes[i].fps, napRes[i].asleep, napRes[i].mv);
    return;
  }
  if (line == "sleep on" || line == "sleep off") { napOn = line == "sleep on"; Serial.println(line); return; }
  if (line == "rec" || line.startsWith("rec ")) {
    String arg = line.substring(3); arg.trim();
    uint8_t why = (uint8_t)esp_reset_reason();
    if (arg == "on") { wearlog::setOn(true, why, boots, cfg.aUp, cfg.aFace); recOnSaved = wearlog::on; saveRec(); lisTapSetup(); }
    else if (arg == "off") { wearlog::setOn(false, why, boots, cfg.aUp, cfg.aFace); recOnSaved = false; saveRec(); lisTapSetup(); }
    else if (arg == "erase") { wearlog::erase(why, boots, cfg.aUp, cfg.aFace); recOk = true; saveRec(); lastLoop = 0; }
    else if (arg == "dump") { wearlog::dump(); lastLoop = 0; return; }
    else if (arg.startsWith("read ")) { wearlog::dumpLine((uint32_t)strtoul(arg.c_str() + 5, nullptr, 10)); return; }
    else if (arg.length()) { Serial.println("rec | rec on | rec off | rec erase | rec dump"); return; }
    lisFifo(tapcap::live);
    wearlog::printStatus();
    return;
  }
  if (line == "tap capture") {
    tapcap::live = !tapcap::live; lisTapSetup(); lisFifo(tapcap::live);
    Serial.printf("tap capture %s (trigger %d mg) clock %lu\n", tapcap::live ? "on: each jolt prints a 1 s burst" : "off", (int)(tapcap::trigG * 1000), (unsigned long)millis());
    return;
  }
  if (line.startsWith("tap trig ")) {
    int v = line.substring(9).toInt();
    if (v >= 5 && v <= 3000) tapcap::trigG = v / 1000.0f;
    Serial.printf("tap trig %d mg\n", (int)(tapcap::trigG * 1000)); return;
  }
  if (line == "fifo") {   // a check of the FIFO burst read: count before and after, the mean read
    uint8_t s0 = 0, s1 = 0; float m[3] = {0, 0, 0};
    lisRead8(0x2F, s0); bool ok = lisReadFifo(m); lisRead8(0x2F, s1);
    Serial.printf("fifo: %d waiting (src 0x%02x), read %s, mean %+.3f %+.3f %+.3f g, then %d waiting\n", (s0 & 0x40) ? 32 : (s0 & 0x1F), s0,
                  ok ? "ok" : "FAILED", m[0], m[1], m[2], s1 & 0x1F);
    return;
  }
  // the motion sensor's registers, for debugging the tap detector: "lis" lists 0x1E-0x3F, "lis <reg> <val>" (hex) writes
  // one, "lis pulse <ms> <gap ms> <n> <poll 0|1|2>" switches its self-test force on n times: taps with no hand (about 0.2 g, so lower 3a first)
  if (line == "lis" || line.startsWith("lis ")) {
    String arg = line.substring(3); arg.trim();
    if (arg.startsWith("pulse")) {
      int ms = 15, gap = 200, n = 2, poll = 0; sscanf(arg.c_str() + 5, "%d %d %d %d", &ms, &gap, &n, &poll);
      ms = constrain(ms, 1, 200); gap = constrain(gap, 20, 1000); n = constrain(n, 1, 3);
      uint8_t c4 = 0, v = 0; lisRead8(0x23, c4); lisRead8(0x39, v); delay(700); lisRead8(0x39, v);
      uint32_t t0 = millis();
      for (int i = 0; i < n; i++) { lisWrite(0x23, c4 | 0x02); delay(ms); lisWrite(0x23, c4); 
        for (int w = gap - ms; i < n - 1 && w > 0; w -= 42) { delay(w < 42 ? w : 42); if (poll) lisRead8(0x39, v); } }   // poll: read it once a frame, as the loop does
      if (poll == 2) { lastLoop = 0; return; }                       // leave it for the loop to find: the whole path, tap to switch
      Serial.printf("lis pulse %d x %d ms, %d ms apart%s: CLICK_SRC", n, ms, gap, poll ? ", polled between" : "");
      for (int i = 0; i < 12; i++) { delay(i ? 45 : 5); lisRead8(0x39, v); Serial.printf(" %u:%02x", (unsigned)(millis() - t0), v); }
      Serial.println(); lastLoop = 0; return;
    }
    if (arg.length()) {
      char* e; long r = strtol(arg.c_str(), &e, 16), v = strtol(e, nullptr, 16);
      if (r < 0x1E || r > 0x3F || v < 0 || v > 255) { Serial.println("lis | lis <reg> <val> (hex) | lis pulse <ms>"); return; }
      lisWrite((uint8_t)r, (uint8_t)v);
    }
    for (int r = 0x1E; r <= 0x3F; r++) {
      uint8_t v = 0; bool ok = r == 0x39 ? true : lisRead8(r, v);      // reading CLICK_SRC would clear it
      if (r == 0x39) Serial.print("39=-- "); else if (ok) Serial.printf("%02x=%02x ", r, v); else Serial.printf("%02x=?? ", r);
    }
    Serial.println(); return;
  }
  if (line == "tap log") { tapLog = !tapLog; lisTapSetup(); Serial.printf("tap log %s\n", tapLog ? "on: every click prints" : "off"); return; }
  if (line == "tap" || line.startsWith("tap ")) {
    String arg = line.substring(3); arg.trim();
    if (arg.length()) {
      int v = arg == "off" ? 0 : arg == "on" ? TAP_MG_DEFAULT : arg.toInt();
      if (v != 0 && (v < 100 || v > 3900)) { Serial.println("tap: off, on, or a threshold of 100-3900 mg"); return; }
      tapMg = v; saveTap(); lisTapSetup();
    }
    if (tapMg > 0) Serial.printf("tap %d mg (lower: lighter taps count; higher: fewer false ones)\n", (int)tapMg);
    else Serial.println("tap off");
    return;
  }
  if (line == "anim" || line.startsWith("anim ")) {
    String arg = line.substring(4); arg.trim();
    int idx = arg == "next" ? (modeIdx + 1) % anim::COUNT : (arg.length() ? anim::find(arg.c_str()) : -1);
    if (idx < 0) { if (arg.length()) Serial.printf("no mode %s\n", arg.c_str()); printModes(); return; }
    chargeAway = true; switchTo(idx, true, true); return;
  }
  if (line.startsWith("color ")) {
    String c = line.substring(6);
    for (int i = 0; i < gfx::NCOLORWAYS; i++) if (c == gfx::COLORWAYS[i].name || c == String(i)) cfg.color = i;
    saveSettings(); resetupMode();
    Serial.printf("color %s\n", gfx::colorway(cfg.color).name); return;
  }
  if (line == "cal up" || line == "cal face") {
    float a[3]; averageAccel(a, 40);
    if (line == "cal up") memcpy(cfg.aUp, a, sizeof a); else memcpy(cfg.aFace, a, sizeof a);
    saveSettings(); computeBasis(); resetupMode();
    Serial.printf("%s %+.3f %+.3f %+.3f saved\n", line.c_str(), a[0], a[1], a[2]); return;
  }
  if (line.startsWith("top ")) { cfg.top = line.substring(4).toInt() & 3; }
  else if (line.startsWith("mirror ")) { cfg.mirror = line.substring(7).toInt() ? 1 : 0; }
  else { Serial.println("commands: info | acc | anim N|<name>|next | color lagoon|ember|violet | cal auto | cal up | cal face | top 0-3 | mirror 0|1 | tap on|off|<mg>|log|capture | tap trig <mg> | fifo | rec [on|off|erase|dump] | bat [hold <mv>] | charge [<pct> [<min>]|full|low|switch|off] | power test | sleep on|off|test|results | reset"); return; }
  saveSettings(); computeBasis(); resetupMode();
  printInfo();
}

// ---------------------------------------------------------------- power
// The chip's pins keep driving while it sleeps: let go, the panel could take a wandering clock or a reset
static void keepPins() {
  for (int p : {PIN_DC, PIN_CS, PIN_SCK, PIN_MOSI, PIN_RST, PIN_SDA, PIN_SCL, PIN_BAT}) gpio_sleep_sel_dis((gpio_num_t)p);
}

// Wait until `until` (micros). nap: asleep (the panel shows the last frame by itself), else idling, not spinning.
// Asleep the chip's USB is gone, so never with a computer or charger in
static void restUntil(uint32_t until, bool nap) {
  int32_t left = (int32_t)(until - (uint32_t)micros());
  if (nap && left > 4000) {
    waitFrame();                                  // the panel's DMA can't run asleep
    left = (int32_t)(until - (uint32_t)micros());
    if (left > 1800) { uint32_t t = micros(); esp_sleep_enable_timer_wakeup((uint64_t)(left - 700)); esp_light_sleep_start(); sleptUs += (uint32_t)micros() - t; usbStale = true; }
  }
  while ((left = (int32_t)(until - (uint32_t)micros())) > 1200) delay((uint32_t)(left - 200) / 1000);
  while ((int32_t)(until - (uint32_t)micros()) > 0) {}
}

// Deep sleep with an almost empty battery. Every 5 s it looks whether the charger has come in (the voltage jumps); the
// rest of the board can't be switched off from here, only with the pendant's own switch
RTC_DATA_ATTR static uint32_t bedMagic;
RTC_DATA_ATTR static float bedMv;
static const uint32_t BED = 0xBEDBED01;
static bool diedFlat = false, wokeToCharge = false;   // of this power-on
static void toBed(float mv) {
  bedMagic = BED; bedMv = mv;
  esp_sleep_enable_timer_wakeup(5000000ULL);
  esp_deep_sleep_start();
}
static void panelOff() { waitFrame(); lcdCmd(0x28); delay(20); lcdCmd(0x10); delay(120); }   // off and asleep (its backlight can't be)
static float settledMv() { float s = 0; for (int i = 0; i < 16; i++) { s += batteryRaw(); delay(1); } return s / 16; }
// at power-on, before anything else is started: still in bed, or did the charger come in?
static void maybeBackToBed() {
  esp_reset_reason_t why = esp_reset_reason();
  float mv = settledMv();
  if (why == ESP_RST_DEEPSLEEP && bedMagic == BED) {
    if (mv < bedMv + 45.0f && mv < 3700.0f) toBed(mv < bedMv ? mv : bedMv + (mv - bedMv) * 0.5f);   // it recovers slowly by itself, at first
    wokeToCharge = true;
  } else if (why == ESP_RST_BROWNOUT && mv < 3200.0f) diedFlat = true;   // don't start over and over: blank the panel, then bed
  bedMagic = 0;
}

// the screen says "low", fades, and the pendant goes to bed
static void goodNight() {
  Serial.println("battery low: going to sleep");
  wearlog::event(wearlog::E_POWER, 9);
  showCharge();
  if (chargeScr) chargeScr->state.kind = anim::ChargeState::LOW_BATTERY;
  const int SHOW = 7 * FPS, FADE = 2 * FPS;
  float a[3], rx = 0, ry = 1;
  for (int f = 0; f < SHOW + FADE && chargeScr; f++) {
    uint32_t t = micros();
    if (sensorOk && lisRead(a)) screenGravity(a, rx, ry);
    anim::Input in = shaper.update(rx, ry, 0, 1.0f / FPS);
    in.shake = 0;
    mode->step(in); waitFrame(); mode->draw(fb); fx.apply(fb, in.dt);
    if (f > SHOW) { int k = 256 - 256 * (f - SHOW) / FADE; gfx::scaleFrame(fb, k * k >> 8); }
    sendFrame();
    sense.update(batteryRaw(), Serial.isPlugged(), millis());
    if (sense.state == power::Sense::CHARGING) { gauge.begin(0, millis()); chargeAway = false; return; }   // just in time
    restUntil(t + 1000000 / FPS, false);
  }
  waitFrame(); memset(fb, 0, FB_BYTES); sendFrame();
  wearlog::flush();
  panelOff();
  if (sensorOk) lisWrite(0x20, 0x00);                                // motion sensor off
  toBed(settledMv());
}

// "power test": six states, 15 s each, with the state's number on the screen for its first 3 s. Read a USB meter (battery
// switched off, wall charger), or film it. 1: fluid as it was before 2026-12-10 (spinning); 2: rain, the same; 3: rain, asleep
// between frames; 4: fluid, the same; 5: the picture held and the chip asleep; 6: the panel asleep too, only its light is left
static void powerTest() {
  prefs.begin("pendant", false); bool go = prefs.getBool("ptest", false); prefs.putBool("ptest", false); prefs.end();
  if (!go) return;
  for (int n = 1; n <= 6; n++) {
    switchTo(anim::find(n == 2 || n == 3 || n == 5 ? "rain" : "fluid"), false, false);
    uint32_t start = millis(), due = micros();
    while (millis() - start < (n >= 5 ? 5000u : 17000u)) {
      float a[3], rx = 0, ry = 1;
      if (sensorOk && lisRead(a)) screenGravity(a, rx, ry);
      anim::Input in = shaper.update(rx, ry, 0, 1.0f / FPS);
      mode->step(in);
      if ((int32_t)(due - (uint32_t)micros()) > 0) {                  // the same order as the loop
        if (n == 3 || n == 4) restUntil(due, true); else while ((int32_t)(due - (uint32_t)micros()) > 0) delayMicroseconds(200);
      }
      due = micros() + 1000000 / FPS;
      waitFrame(); mode->draw(fb);
      if (millis() - start < 3000) {                                  // n dots
        uint16_t w = gfx::pack(255, 255, 255, 0, 0);
        for (int i = 0; i < n; i++) for (int y = 72; y < 88; y++) for (int x = 0; x < 10; x++) fb[y * 160 + 80 - n * 9 + i * 18 + 4 + x] = w;
      }
      sendFrame();
    }
    if (n >= 5) {
      waitFrame();
      if (n == 6) panelOff();
      esp_sleep_enable_timer_wakeup(15000000ULL); esp_light_sleep_start();
      if (n == 6) { lcdCmd(0x11); delay(120); lcdCmd(0x29); }
    }
  }
  switchTo(loadMode(), false, false);
}

// After a light sleep the chip's USB can stay deaf though the computer still lists it. So once it has slept and a cable is in,
// it lets go of the bus for a quarter second and comes back, as if replugged. Only when no computer is talking
static uint32_t usbAt = 0;           // when to take the next step
static int usbStep = 0;
static void usbFrame(uint32_t now) {
  if (usbStep == 0) {
    if (!usbStale || napTest >= 0 || sense.state != power::Sense::CHARGING || now - sense.since < 1500) return;
    USB_SERIAL_JTAG.conf0.pad_pull_override = 1; USB_SERIAL_JTAG.conf0.dp_pullup = 0; USB_SERIAL_JTAG.conf0.usb_pad_enable = 0;
    usbStale = false; usbStep = 1; usbAt = now + 250;
  } else if ((int32_t)(now - usbAt) >= 0) {
    USB_SERIAL_JTAG.conf0.usb_pad_enable = 1; USB_SERIAL_JTAG.conf0.dp_pullup = 1; USB_SERIAL_JTAG.conf0.pad_pull_override = 0;
    usbStep = 0;
  }
}

static void napTestFrame() {
  uint32_t now = millis();
  if (napTestAt && now - napTestAt < 6000) { if (now - napTestAt >= 2000) { if (!napTestFrames++) { sleptUs = 0; } } return; }
  if (napTestAt) {
    float secs = (now - napTestAt - 2000) / 1000.0f;
    napRes[napTest] = {napTestFrames / secs, sleptUs / 10000.0f / secs, sense.mv};
    if (++napTest >= anim::COUNT) { napTest = -1; switchTo(loadMode(), false, false); return; }
  }
  switchTo(napTest, false, false);
  napTestAt = millis(); napTestFrames = 0;
}

// once a frame: the charger, the charging screen's numbers, an empty battery
static void powerFrame() {
  uint32_t now = millis();
  bool changed = sense.update(batteryRaw(), Serial.isPlugged(), now);
  bool in = sense.state == power::Sense::CHARGING;
  if (changed) {
    wearlog::event(wearlog::E_POWER, sense.state);
    if (in) { gauge.begin(sense.before, now); chargeAway = false; }
    else if (chargeScr && !demoUntil) switchTo(modeIdx, false, false);
    printBattery();
  }
  if (in) gauge.update(sense, now);
  if (demoUntil) {
    if ((int32_t)(now - demoUntil) < 0) return;
    demoUntil = 0;
    if (!in && chargeScr) { switchTo(modeIdx, false, false); return; }
  }
  if (in && !chargeAway && !calUntil && now - sense.since > 400) {
    if (!chargeScr) showCharge();
    if (chargeScr) {
      anim::ChargeState& c = chargeScr->state;
      c.kind = sense.noBattery() ? anim::ChargeState::SWITCH_OFF : gauge.full ? anim::ChargeState::FULL : anim::ChargeState::FILLING;
      c.pct = gauge.percent(); c.minutes = now - sense.since < 15000 && sense.before <= 0 ? -1 : gauge.minutes();
    }
  }
  if (sense.low(now)) goodNight();
}

// ---------------------------------------------------------------- main
void setup() {
  analogSetAttenuation(ADC_11db);
  maybeBackToBed();
  Serial.begin(115200);
  Serial.setTxTimeoutMs(0);           // never stall the animation when no computer is listening
  loadSettings();
  computeBasis();
  fb = (uint16_t*)heap_caps_malloc(FB_BYTES, MALLOC_CAP_DMA);
  lcdInit();
  memset(fb, 0, FB_BYTES);
  sendFrame();
  if (diedFlat) { panelOff(); toBed(settledMv()); }
  sensorOk = lisInit();
  loadTap();
  loadRec();
  wearlog::begin(recOk, recOnSaved, (uint8_t)esp_reset_reason(), boots, cfg.aUp, cfg.aFace);
  lisTapSetup();
  lisFifo(tapcap::live);
  keepPins();
  prefs.begin("pendant", true); gauge.hold = prefs.getInt("hold", (int)power::HOLD_MV_B); prefs.end();
  shaper.setRest((float)-upX, (float)-upY);    // hanging straight = toward USB-C
  if (wokeToCharge) { sense.update(batteryRaw(), false, millis()); sense.enter(power::Sense::CHARGING, millis()); gauge.begin(0, millis()); }
  powerTest();                                  // only if it was armed
  switchTo(loadMode(), false, false);           // fades in from black
  delay(300);
  printInfo();
}

void loop() {
  static uint32_t frames = 0, simUs = 0, drawUs = 0, lastStat = 0, lastFrame = 0;
  static String line;
  static float a[3] = {0, 0, 0};
  static bool aPrimed = false;
  static float lastShake = 0;                    // the previous frame's shake level, a double tap in a brisk shake is ignored
  uint32_t t0 = micros();
  static uint32_t drawAt = 0, drawGap = 0;       // when the last picture was started, and how long after the one before
  if (!lastLoop) drawAt = drawGap = 0;
  float dt = drawGap ? drawGap * 1e-6f : 1.0f / FPS;
  if (dt > 0.1f) dt = 0.1f;
  lastLoop = t0;
  float rx = 0, ry = 1, rz = 0;                  // gravity in screen axes, g (z into the screen: +1 face up)
  float r[3];
  bool fresh = false;
  if (sensorOk) {
    if ((fresh = lisReadFifo(r))) {
      if (!aPrimed) { memcpy(a, r, sizeof a); aPrimed = true; }
      for (int i = 0; i < 3; i++) a[i] = a[i] * 0.3f + r[i] * 0.7f;
      calFeed(r);
    }
    screenGravity(a, rx, ry);
    rz = a[0] * FZ[0] + a[1] * FZ[1] + a[2] * FZ[2];
    float mag = sqrtf(a[0] * a[0] + a[1] * a[1] + a[2] * a[2]);
    if (gesture.update(mag > 0.01f ? rz / mag : 0.0f, mag, dt, calUntil == 0)) {
      Serial.println("gesture: face down, then picked up: next colour");
      nextColor();
    } else if (lisDoubleTap()) {
      if (calUntil) Serial.println("tap: double tap ignored during cal auto");
      else if ((int32_t)(millis() - tapQuietUntil) < 0) Serial.println("tap: double tap ignored (just switched)");
      else if (lastShake > TAP_SHAKE_MAX) Serial.printf("tap: double tap ignored during a shake (%.2f)\n", lastShake);
      else if (tapcap::live) Serial.println("tap: double tap (tap capture on: no switch, so the bursts stay whole)");
      else if (chargeScr) { Serial.println("tap: double tap: back to the animation"); tapcap::noteSwitch(); chargeAway = true; demoUntil = 0; switchTo(modeIdx, true, false); }
      else { Serial.println("tap: double tap: next mode in the playlist"); tapcap::noteSwitch(); switchTo(anim::playlistNext(modeIdx), true, true); }
    }
  }
  powerFrame();
  if (napTest >= 0) napTestFrame();
  usbFrame(millis());
  anim::Input in = shaper.update(rx, ry, rz, dt);
  lastShake = in.shake;
  if (fresh) wearlog::frame(r, in.shake);
  if (mode) mode->step(in);                      // runs while the last frame is still sending
  uint32_t t1 = micros();
  // hold the frame rate the simulation's clock assumes; on the battery, sleep through what's left of the frame. Here,
  // between step and draw, because the step has already run alongside the last picture's send: both are out of the way
  uint32_t due = lastFrame + 1000000 / FPS;
  if ((int32_t)(due - t1) > 0) restUntil(due, napTest >= 0 || (napOn && sense.state == power::Sense::RUNNING && !tapcap::live));
  uint32_t d0 = micros();
  lastFrame = d0;
  drawGap = lastLoop && drawAt ? d0 - drawAt : 0; drawAt = d0;
  waitFrame();
  if (mode) mode->draw(fb); else memset(fb, 0, FB_BYTES);
  fx.apply(fb, dt);
  uint32_t t2 = micros();
  sendFrame();
  simUs += t1 - t0; drawUs += t2 - d0; frames++;

  while (Serial.available()) {
    char c = (char)Serial.read();
    if (c == '\n' || c == '\r') { if (line.length()) handleCommand(line); line = ""; }
    else if (line.length() < 60) line += c;
  }
  uint32_t now = millis();
  if (now - lastStat >= 2000) {
    // "sim" is everything before the wait for the last frame's send (sensor, input, step); "draw" is the draw + overlay
    if (Serial) Serial.printf("fps %.1f  sim %.1f ms  draw %.1f ms  anim %s  shake %.2f  acc %+.2f %+.2f %+.2f  screen g %+.2f %+.2f  bat %.2f V\n",
                              frames * 1000.0f / (now - lastStat), simUs / 1000.0f / frames, drawUs / 1000.0f / frames,
                              mode ? mode->name() : "(none)", in.shake, a[0], a[1], a[2], in.gx, in.gy, batteryVolts());
    if (wearlog::on) wearlog::status(batteryVolts(), chargeScr ? CHARGE_IDX : modeIdx);   // every 10 s (it keeps its own clock)
    static char prof[320];
    int n = mode ? mode->profile(prof, sizeof prof, frames) : 0;    // also resets the mode's counters
    if (Serial && n > 0) Serial.print(prof);
    frames = simUs = drawUs = 0; lastStat = now;
  }
  // a finished tap-capture burst: out over serial ("tap capture") and into the wear log (if it's recording)
  if (tapcap::done) {
    if (tapcap::live && Serial) tapcap::print(now);   // unplugged (tap_study.py --worn): only into the log
    wearlog::burst(tapcap::burst, tapcap::N, tapcap::clicks, (int)(tapcap::peak * 1000));
    tapcap::release(millis(), tapcap::live ? 1200 : 4000);
    lastLoop = 0;
  }
}
