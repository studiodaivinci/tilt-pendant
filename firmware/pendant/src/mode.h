// The pendant's animation interface. Each animation ("mode") is a class derived from anim::Mode; only the active
// one exists (made with new (std::nothrow) when chosen, deleted when left). See MODES.md for how to add one.
// Plain C++ (no Arduino): the firmware and the PC harness (host/host.cpp) run the same modes.
//
// Per frame the firmware does:   in = shaper.update(sensor)  ->  mode->step(in)  ->  waitFrame()  ->  mode->draw(fb)
// step() runs while the previous frame is still going out over SPI DMA (~15 ms), so simulate there; draw() writes
// the next frame into fb once the send is done.
#pragma once
#include <stdint.h>
#include <new>
#include "motion.h"

namespace anim {

// What a mode sees each frame. Screen axes: x right, y down (pixels grow that way), z into the screen.
struct Input {
  float gx, gy;          // "which way is down", in g: smoothed and tilt-boosted (GravityFilter), so a +-5-10 degree
                         // body lean visibly moves things. Hanging straight it points at the USB-C end, length ~1.
  float rawX, rawY;      // the sensor's gravity in the screen plane, in g, unsmoothed and unboosted
  float rawZ;            // the sensor's gravity along the screen normal, in g: +1 lying face up, -1 face down, ~0 worn
  float shake;           // jolt energy, about 0..1 (max 2): ~0 still or swaying gently, rises on a shake or a bump
  float dt;              // seconds since the last frame (~0.042-0.045 on the pendant; 1/24 in the harness)
  float t;               // seconds since this mode started
  uint32_t frame;        // frames since this mode started
};

// What a mode is set up with: on creation, and again when the colour or orientation changes (a re-setup: keep the
// animation's state, rebuild colour and orientation tables).
struct Setup {
  int colorway;          // index into gfx::COLORWAYS (gfx::palette(colorway) for 0-255 RGB)
  int upX, upY;          // the pendant's up (the cord end) as a screen unit vector, axis aligned
  int rtX, rtY;          // the pendant's right as the viewer sees it, screen unit vector
  float downX, downY;    // gravity on the screen right now (g, raw): lets a new mode start already settled
  uint32_t (*clock)();   // microsecond clock for optional profiling, or nullptr
};

class Mode {
 public:
  virtual ~Mode() {}
  virtual const char* name() const = 0;   // must match the mode's name in the registry (modes.h)
  // false if the constructor couldn't get its memory: the firmware deletes the mode and falls back to the fluid
  virtual bool ok() const { return true; }
  virtual void setup(const Setup& s) = 0;
  virtual void step(const Input& in) = 0;  // simulate; keep whatever draw() needs
  virtual void draw(uint16_t* fb) = 0;     // write ALL 160x160 pixels (RGB565, gfx::pack); fb holds stale overlays
  // Optional: write a profile of the last `frames` frames as text (may be several lines), reset the counters, and
  // return the length. The firmware prints it every 2 s.
  virtual int profile(char* out, int cap, uint32_t frames) { (void)out; (void)cap; (void)frames; return 0; }
};

// Builds each frame's Input from the sensor's gravity in screen axes. Shared by the firmware and the harness, so
// both feel the same smoothing, tilt boost and shake.
struct InputShaper {
  GravityFilter gf;
  ShakeMeter sm;
  float t = 0;
  uint32_t frame = 0;
  void setRest(float dx, float dy) { gf.setRest(dx, dy); }   // hanging straight, toward USB-C: (-upX, -upY)
  void restart() { t = 0; frame = 0; }                       // a new mode starts its clock at 0
  Input update(float rx, float ry, float rz, float dt) {
    gf.update(rx, ry);
    sm.update(rx, ry, rz, dt);
    Input in;
    in.gx = gf.x; in.gy = gf.y;
    in.rawX = rx; in.rawY = ry; in.rawZ = rz;
    in.shake = sm.level;
    in.dt = dt; in.t = t; in.frame = frame;
    t += dt; frame++;
    return in;
  }
};

}  // namespace anim
