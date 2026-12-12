// Writes src/modes/relief_carving.h: the relief mode's carving heights, computed by its own height() on the PC so the
// pendant doesn't spend ~5 s of soft float on them at every switch. Run after any change to the carving:
//   clang -O2 -std=c++17 host/bake_relief.cpp -o <scratch>/bake_relief.exe && <scratch>/bake_relief.exe src/modes/relief_carving.h
#define _USE_MATH_DEFINES
#define _CRT_SECURE_NO_WARNINGS
#define RELIEF_NO_TABLE
#include <stdio.h>
#include <new>
#include "../src/modes/relief_mode.h"

int main(int argc, char** argv) {
  const char* path = argc > 1 ? argv[1] : "src/modes/relief_carving.h";
  static int16_t t[gfx::W * gfx::W];
  ReliefMode* m = new ReliefMode();
  m->carve(t);
  delete m;
  FILE* f = fopen(path, "w");
  if (!f) { fprintf(stderr, "can't write %s\n", path); return 1; }
  fprintf(f, "// Made by host/bake_relief.cpp from ReliefMode::height(); don't edit. (Q4 height << 1) | gold, by\n"
             "// (v + 79.5) * 160 + (u + 79.5), u right and v up in the pendant's frame, px from the centre.\n"
             "#pragma once\n#include <stdint.h>\nstatic const int16_t RELIEF_CARVING[%d] = {\n", gfx::W * gfx::W);
  for (int i = 0; i < gfx::W * gfx::W; i++) fprintf(f, "%d%s", t[i], i % 24 == 23 ? ",\n" : ",");
  fprintf(f, "};\n");
  fclose(f);
  printf("wrote %s\n", path);
  return 0;
}
