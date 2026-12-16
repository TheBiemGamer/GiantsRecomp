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
  static constexpr int kWindow = 30;  // about 1 s: a short frame in a long cadence still counts
  double recent[kWindow];
  int next = 0;        // oldest entry of recent, the previous frame times

  LogicClock() { std::fill(recent, recent + kWindow, kTick / 2); }

  // At most one logic step per frame, of 1/30 s. Owed time is kept, so short frames after a hitch run the
  // owed steps. Only when the previous frames average below 30 FPS (with a 1 % margin, so a jittery 30 FPS
  // limit stays at 30 Hz) does a long frame step its own length, as the game does natively. Between 30 and
  // 29.7 FPS up to 1 % of the time goes past the debt cap and is dropped.
  // A step a quarter frame early is close enough on uneven frames; it leaves acc below 0, so the next step
  // is not early too.
  void Advance(double d, bool blend) {
    acc = std::min(acc + d, kMaxDebt);
    double sum = 0;
    for (double r : recent) sum += r;
    const bool slow = d >= kTick && sum >= 1.01 * kTick * kWindow;
    recent[next] = d;
    next = (next + 1) % kWindow;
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
