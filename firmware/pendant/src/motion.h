// Turns the sensor's raw gravity into what the modes feel: the liquid's gravity, a shake level, the face-down gesture.
// - Smoothing: hand tremor, breathing and footsteps don't keep feeding the liquid energy.
// - Tilt boost: a wearer only leans a little, so small tilts away from hanging straight are enlarged
//   (angle a becomes a + BOOST*sin(2a)/2: about (1+BOOST)x near rest, exact at 90 and 180 degrees, always monotonic).
#pragma once
#include <math.h>
#ifndef GRAV_SMOOTH
#define GRAV_SMOOTH 0.16f     // fraction of the way to the new reading each frame (24 fps: ~0.25 s time constant)
#endif
#ifndef GRAV_MAX
#define GRAV_MAX 1.15f        // cap on the felt gravity in g, so shakes stay gentle
#endif
#ifndef TILT_BOOST
#define TILT_BOOST 1.0f       // 0 = true tilt; 1 = small leans doubled
#endif

struct GravityFilter {
  float sx = 0, sy = 1;       // smoothed reading
  float x = 0, y = 1;         // what the liquid feels
  float rx = 0, ry = 1;       // "hanging straight" direction on the screen (toward USB-C)
  bool primed = false;
  void setRest(float dx, float dy) { float m = sqrtf(dx * dx + dy * dy); if (m > 1e-6f) { rx = dx / m; ry = dy / m; } }
  void update(float gx, float gy) {
    if (!primed) { sx = gx; sy = gy; primed = true; }
    else { sx += (gx - sx) * GRAV_SMOOTH; sy += (gy - sy) * GRAV_SMOOTH; }
    float m = sqrtf(sx * sx + sy * sy);
    float a = atan2f(rx * sy - ry * sx, rx * sx + ry * sy);       // angle away from hanging straight
    a += TILT_BOOST * 0.5f * sinf(2.0f * a);
    float mm = m > GRAV_MAX ? GRAV_MAX : m;
    float c = cosf(a), s = sinf(a);
    x = mm * (rx * c - ry * s);
    y = mm * (rx * s + ry * c);
  }
};

// Jolt energy for the modes, about 0..1: ~0 while held still or swaying gently, ~1 for a brisk shake.
// The reading minus its own fast-moving average (a high-pass that ignores slow sway and the pull of gravity), its
// length, less a dead zone for tremor and sensor noise, then a fast attack and a slow (~1 s) release.
#ifndef SHAKE_AVG_S
#define SHAKE_AVG_S 0.12f     // time constant of the average the jolt is measured against (s)
#endif
#ifndef SHAKE_DEAD
#define SHAKE_DEAD 0.08f      // g: high-passed motion below this reads as 0 (tremor, gentle sway)
#endif
#ifndef SHAKE_FULL
#define SHAKE_FULL 0.70f      // g above the dead zone that reads as 1
#endif
struct ShakeMeter {
  float ax = 0, ay = 0, az = 0;
  float level = 0;            // the output
  bool primed = false;
  void update(float x, float y, float z, float dt) {
    if (!primed) { ax = x; ay = y; az = z; primed = true; }
    float k = 1.0f - expf(-dt / SHAKE_AVG_S);
    ax += (x - ax) * k; ay += (y - ay) * k; az += (z - az) * k;
    float hx = x - ax, hy = y - ay, hz = z - az;
    float e = (sqrtf(hx * hx + hy * hy + hz * hz) - SHAKE_DEAD) * (1.0f / SHAKE_FULL);
    if (e < 0) e = 0; if (e > 2.0f) e = 2.0f;
    float rate = e > level ? 1.0f - expf(-dt / 0.04f) : 1.0f - expf(-dt / 1.0f);
    level += (e - level) * rate;
  }
};

// "Lay it face down and still for 1.5 s, then pick it up": the colour-switch gesture for a pendant with no button
// (a double tap, read from the sensor's own click detector in main.cpp, switches the mode).
// faceDot: the reading, normalised, dotted with the normalised face-up calibration (+1 face up, -1 face down).
// mag: the reading's length in g. Returns true once, on the frame the pendant is picked up.
#ifndef FACE_DOWN_DOT
#define FACE_DOWN_DOT -0.80f  // face down: within ~37 degrees of screen-to-the-table
#endif
#ifndef FACE_UP_DOT
#define FACE_UP_DOT -0.20f    // picked up again: the screen turned back past this (hanging reads about 0)
#endif
#ifndef FACE_ARM_S
#define FACE_ARM_S 1.5f       // face down and still this long arms it
#endif
#ifndef FACE_MAX_S
#define FACE_MAX_S 30.0f      // left face down longer than this (put away, lying on it): picking it up does nothing
#endif
struct FaceDownGesture {
  enum { IDLE, ARMED, EXPIRED } state = IDLE;
  float t = 0;
  void reset() { state = IDLE; t = 0; }
  bool update(float faceDot, float mag, float dt, bool enabled) {
    if (!enabled) { reset(); return false; }
    bool down = faceDot < FACE_DOWN_DOT && mag > 0.88f && mag < 1.12f;   // |a| near 1 g: lying still
    switch (state) {
      case IDLE:
        if (down) { t += dt; if (t >= FACE_ARM_S) state = ARMED; } else t = 0;
        return false;
      case ARMED:
        if (faceDot > FACE_UP_DOT) { reset(); return true; }
        t += dt;
        if (t > FACE_MAX_S) state = EXPIRED;
        return false;
      default:   // EXPIRED: wait until it's turned over, without switching
        if (faceDot > FACE_UP_DOT) reset();
        return false;
    }
  }
};
