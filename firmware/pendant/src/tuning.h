// Shared tuning between the firmware and the PC harness (the harness can override with -D).
#pragma once
#ifndef PARTICLES
#define PARTICLES 740          // amount of liquid (about 45% of the circle)
#endif
#ifndef FPS
#define FPS 24                 // frame rate the simulation's clock assumes (the C3 manages about 24)
#endif
#ifndef SUBSTEPS
#define SUBSTEPS 2             // simulation steps per frame (one step a frame is unstable)
#endif
#ifndef G_CELLS
#define G_CELLS 400.0          // 1 g in grid cells per second squared: lower is slower and heavier
#endif
static const int LCD_SPI_HZ = 26666666; // 80 MHz / 3: the clock Waveshare's demo runs this panel at
