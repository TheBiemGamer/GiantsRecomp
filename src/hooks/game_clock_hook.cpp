// Developer tool: measures the game clock's step against real time (game_clock_log).
//
// sub_822F18D8 advances the game clock once per frame (called from the game update, sub_8223C4B8):
// the step is the time since the last frame times the clock's scale (+0x0C), kept between the
// minimum (+0x10) and, when it is above zero, the maximum (+0x14), then added to the clock (+0x18)
// and stored as this frame's step (+0x1C). The midasm hook at 0x822F197C runs at the minimum's
// compare (fcmpu cr6,f0,f13: f0 = the step, f13 = the minimum, r31 = the clock) and changes
// nothing. The idea and the address come from tsapZ's GiantsRecomp fork (MIT, same licence).

#include <algorithm>
#include <chrono>
#include <cstdint>
#include <vector>

#include <rex/cvar.h>
#include <rex/logging.h>
#include <rex/memory/utils.h>
#include <rex/ppc/context.h>
#include <rex/system/kernel_state.h>

REXCVAR_DEFINE_BOOL(game_clock_log, false, "Debug",
                    "Log every 5 s how much game time passed against real time, with the "
                    "game clock's limits (developer tool).");

namespace {

using Clock = std::chrono::steady_clock;

struct Window {
  Clock::time_point since{};
  double game_time = 0;
  double min_step = 1e9;
  double max_step = 0;
  uint32_t frames = 0;
  double raised[4] = {};  // game time if steps below 1/150, 1/120, 1/100, 1/90 s were raised
  std::vector<double> steps;
};

constexpr double kFloors[4] = {1.0 / 150, 1.0 / 120, 1.0 / 100, 1.0 / 90};

float ReadFloat(uint32_t guest_addr) {
  const uint8_t* base = rex::system::kernel_state()->memory()->virtual_membase();
  return rex::memory::load_and_swap<float>(base + guest_addr);
}

}  // namespace

void GameClockStepHook(PPCRegister& f0, PPCRegister& f13, PPCRegister& r31) {
  if (!REXCVAR_GET(game_clock_log)) return;
  static Window w;
  static bool logged_limits = false;
  const auto now = Clock::now();
  if (!logged_limits) {
    logged_limits = true;
    REXLOG_INFO("Game clock {:08X}: scale {:.4f}, minimum step {:.6f} s, maximum step {:.6f} s",
                r31.u32, ReadFloat(r31.u32 + 0x0C), ReadFloat(r31.u32 + 0x10),
                ReadFloat(r31.u32 + 0x14));
  }
  if (w.since == Clock::time_point{}) w.since = now;
  const double step = std::max(f0.f64, f13.f64);
  w.game_time += step;
  w.min_step = std::min(w.min_step, step);
  w.max_step = std::max(w.max_step, step);
  ++w.frames;
  w.steps.push_back(step);
  for (int i = 0; i < 4; ++i) w.raised[i] += std::max(step, kFloors[i]);
  const double real = std::chrono::duration<double>(now - w.since).count();
  if (real >= 5.0) {
    std::sort(w.steps.begin(), w.steps.end());
    auto pct = [&](double p) { return w.steps[size_t(p * (w.steps.size() - 1))] * 1000; };
    REXLOG_INFO("Game clock: {:.3f} s of game time in {:.3f} s ({} frames, {:.1f} FPS), speed "
                "{:.4f}, step {:.2f}..{:.2f} ms, speed if steps were raised to 1/150: {:.4f}, 1/120: "
                "{:.4f}, 1/100: {:.4f}, 1/90: {:.4f}",
                w.game_time, real, w.frames, w.frames / real, w.game_time / real,
                w.min_step * 1000, w.max_step * 1000, w.raised[0] / real, w.raised[1] / real,
                w.raised[2] / real, w.raised[3] / real);
    REXLOG_INFO("Game clock steps: p1 {:.2f} ms, p50 {:.2f} ms, p99 {:.2f} ms", pct(0.01),
                pct(0.5), pct(0.99));
    w = Window{};
    w.since = now;
  }
}
