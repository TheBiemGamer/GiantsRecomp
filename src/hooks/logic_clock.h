// Fixed 30 Hz logic steps from variable frame times, for logic_30hz_interp.
#pragma once
#include <algorithm>

namespace giantsrecomp {

struct LogicClock {
  static constexpr double kTick = 1.0 / 30.0;
  static constexpr double kMaxDebt = 3 * kTick;  // more owed time than this is a stall (level load) and is dropped
  double acc = kTick;  // frame time not yet covered by a logic step; starts with a step owed
  double step = 0;     // the logic step of this frame (s), 0 on a frame without logic
  bool tick = true;    // logic runs this frame
  float t = 1;         // drawn fraction between the last two logic steps
  int slow_run = 0;    // previous frames in a row of about 1/30 s or longer: the rate is 30 FPS or less, not a hitch

  // At most one logic step per frame, of 1/30 s. Owed time is kept, so short frames after a hitch run the
  // owed steps. Only after 4 slow frames in a row does a frame step its own length, as the game does natively.
  // A step a quarter frame early is close enough on uneven frames; it leaves acc below 0, so the next step
  // is not early too.
  void Advance(double d, bool blend) {
    acc = std::min(acc + d, kMaxDebt);
    const bool long_frame = d >= 0.9 * kTick;  // margin: a 30 FPS limit jitters around 1/30 s
    const bool slow = long_frame && slow_run >= 4;
    slow_run = long_frame ? slow_run + 1 : 0;
    tick = acc >= kTick - 0.25 * d;
    step = !tick ? 0 : slow ? std::min(d, acc) : kTick;
    acc -= step;
    // The leftover plus the early margin stays in [0, 1) at a steady rate, so no clamp breaks the even spacing
    // when the frame time does not divide 1/30 (165 FPS). Between steps t never goes back: a slow frame draws
    // the newest step, and the short frames after it hold it until the next step.
    const float f = blend && !slow ? float(std::clamp((acc + 0.25 * d) / kTick, 0.0, 1.0)) : 1.0f;
    t = tick ? f : std::max(f, t);
  }
};

}  // namespace giantsrecomp
