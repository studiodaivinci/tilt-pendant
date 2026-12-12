// Baked by host/bake_charge.py from recordings of pendant B, 2026-12-10. Don't edit by hand.
#pragma once
namespace power {
static const float HOLD_MV_B = 4178.0f;   // what pendant B reads while its charger holds the final voltage; each pendant has its own (NVS "hold")
static const float HOLD_MIN = 52.6f, FULL_MIN = 84.9f;   // minutes from empty: the hold begins; the charger stops
static const float DONE_DROP = 11.0f;     // it has stopped when the voltage slips this far back
static const float NO_CELL_SPREAD = 12.0f;   // mV: readings this restless mean the battery is switched off
// charging: minutes from empty by voltage, up to the hold
static const int CURVE_N = 25;
static const float CURVE_MV[] = {3474.0f, 3734.0f, 3802.0f, 3830.0f, 3854.0f, 3878.0f, 3896.0f, 3898.0f, 3918.0f, 3924.0f, 3942.0f, 3946.0f, 3964.0f, 3968.0f, 3986.0f, 3996.0f, 4014.0f, 4034.0f, 4041.0f, 4064.0f, 4087.0f, 4106.0f, 4128.0f, 4150.0f, 4174.0f};
static const float CURVE_MIN[] = {0.0f, 2.2f, 4.4f, 6.6f, 8.8f, 10.9f, 13.1f, 15.3f, 17.5f, 19.7f, 21.9f, 24.1f, 26.3f, 28.5f, 30.7f, 32.8f, 35.0f, 37.2f, 39.4f, 41.6f, 43.8f, 46.0f, 48.2f, 50.4f, 52.6f};
// how full by minute
static const int PCT_N = 13;
static const float PCT_MIN[] = {0.0f, 13.1f, 26.3f, 39.4f, 52.6f, 56.6f, 60.6f, 64.7f, 68.7f, 72.8f, 76.8f, 80.9f, 84.9f};
static const float PCT[] = {0.0f, 20.1f, 40.3f, 60.4f, 80.6f, 86.0f, 90.0f, 93.1f, 95.3f, 97.0f, 98.3f, 99.3f, 100.0f};
// on the battery with an animation running: how full by voltage
static const int RUN_N = 17;
static const float RUN_MV[] = {2982.0f, 3072.0f, 3166.0f, 3254.0f, 3332.0f, 3400.0f, 3426.0f, 3506.0f, 3592.0f, 3642.0f, 3686.0f, 3740.0f, 3788.0f, 3872.0f, 3946.0f, 3996.0f, 4060.0f};
static const float RUN_PCT[] = {0.0f, 1.0f, 2.0f, 3.0f, 5.0f, 8.0f, 12.0f, 20.0f, 30.0f, 40.0f, 50.0f, 60.0f, 70.0f, 80.0f, 90.0f, 96.0f, 100.0f};
}  // namespace power
