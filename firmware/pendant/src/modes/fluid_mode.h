// Mode "fluid": the FLIP liquid (fluid.h) drawn as smooth liquid (render.h). Its Sim (~67 KB) and Renderer (~92 KB)
// live on the heap only while this mode is active. The step and draw are exactly the pendant's original loop.
// 2026-12-07 (the maker: "needs better surface tension"): the sim's surface tension (fluid.h, skin()) and the renderer's
// rounder skin; the mode itself is unchanged.
#pragma once
#include <stdio.h>
#include "../mode.h"
#include "../fluid.h"
#include "../render.h"
#include "../tuning.h"

class FluidMode : public anim::Mode {
 public:
  fluid::Sim* sim = nullptr;
  render::Renderer* rend = nullptr;

  // value-initialised (zeroed, then the default member initialisers), as the static globals they replace were
  FluidMode() {
    rend = new (std::nothrow) render::Renderer();
    sim = new (std::nothrow) fluid::Sim();
  }
  ~FluidMode() override { delete sim; delete rend; }
  const char* name() const override { return "fluid"; }
  bool ok() const override { return sim && rend; }

  void setup(const anim::Setup& s) override {
    rend->setup(s.colorway, s.upX, s.upY, s.rtX, s.rtY);
    sim->clk = s.clock; rend->clk = s.clock;
    if (!seeded) { sim->init(PARTICLES, fluid::qf(s.downX), fluid::qf(s.downY)); seeded = true; }
  }

  void step(const anim::Input& in) override {
    fluid::q16 dt = fluid::qf(1.0 / (FPS * SUBSTEPS));
    fluid::q16 sgx = fluid::qf(in.gx * G_CELLS), sgy = fluid::qf(in.gy * G_CELLS);
    for (int s = 0; s < SUBSTEPS; s++) sim->step(dt, sgx, sgy);
    gx = in.gx; gy = in.gy;
  }

  void draw(uint16_t* fb) override { rend->draw(*sim, gx, gy, fb); }

  int profile(char* out, int cap, uint32_t frames) override {
    if (!frames) return 0;
    float f = 1000.0f * frames;
    int n = snprintf(out, cap,
                     "  sim per frame: integrate %.1f push %.1f collide %.1f toGrid %.1f density %.1f solve %.1f toParticles %.1f ms\n"
                     "  draw per frame: splat %.1f depth %.1f pixels %.1f ms\n",
                     sim->prof[0] / f, sim->prof[1] / f, sim->prof[2] / f, sim->prof[3] / f, sim->prof[4] / f,
                     sim->prof[5] / f, sim->prof[6] / f, rend->prof[0] / f, rend->prof[1] / f, rend->prof[2] / f);
    memset(sim->prof, 0, sizeof(sim->prof)); memset(rend->prof, 0, sizeof(rend->prof));
    return n < cap ? n : cap - 1;
  }

 private:
  float gx = 0, gy = 1;
  bool seeded = false;
};
