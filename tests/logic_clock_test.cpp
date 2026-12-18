#include "hooks/logic_clock.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <vector>

using giantsrecomp::LogicClock;

static int g_failures = 0;
#define CHECK(cond)                                                        \
  do {                                                                     \
    if (!(cond)) {                                                         \
      std::fprintf(stderr, "FAIL %s:%d: %s\n", __FILE__, __LINE__, #cond); \
      ++g_failures;                                                        \
    }                                                                      \
  } while (0)

struct Run { double ticks_per_s, game_s_per_s; bool t_backward; };

// Plays the frame-time pattern for 60 s; the drawn time (last step start + t * step) must never go back.
static Run Play(const std::vector<double>& pattern) {
  LogicClock c;
  double wall = 0, game = 0, prev_step = 0, prev_drawn = -1;
  long ticks = 0;
  bool backward = false;
  for (size_t i = 0; wall < 60; i++) {
    const double d = pattern[i % pattern.size()];
    wall += d;
    c.Advance(d, true);
    if (c.tick) { ticks++; prev_step = game; game += c.step; }
    const double drawn = prev_step + c.t * (game - prev_step);
    if (drawn < prev_drawn - 1e-9) backward = true;
    prev_drawn = drawn;
  }
  return {ticks / wall, game / wall, backward};
}

int main() {
  const double ms = 0.001;
  for (const auto& p : std::vector<std::vector<double>>{
           {34 * ms, 5 * ms, 5 * ms, 5 * ms, 5 * ms},  // uneven frames, 93 FPS average
           {50 * ms, 10 * ms, 10 * ms, 10 * ms},       // a hitch every 4th frame, 50 FPS average
           {50 * ms, 15 * ms, 15 * ms},                // 37.5 FPS average
           {40 * ms, 20 * ms},                         // 33.3 FPS average
           {1 / 60.0}, {1 / 120.0}, {1 / 165.0}, {1 / 240.0},
           {1 / 50.0, 1 / 144.0},                      // variable refresh rate swinging
           {7 * ms, 9 * ms, 6 * ms, 12 * ms, 8 * ms}}) {
    const Run r = Play(p);
    std::printf("pattern[0]=%.4f ticks/s=%.2f game_s/s=%.3f backward=%d\n", p[0], r.ticks_per_s, r.game_s_per_s,
                r.t_backward);
    CHECK(std::fabs(r.ticks_per_s - 30) < 0.3);
    CHECK(std::fabs(r.game_s_per_s - 1) < 0.01);
    CHECK(!r.t_backward);
  }
  // At 20 FPS each frame steps its own length: real time, no spiral.
  const Run slow = Play({0.05});
  CHECK(std::fabs(slow.ticks_per_s - 20) < 0.1 && std::fabs(slow.game_s_per_s - 1) < 0.01 && !slow.t_backward);
  // At a jittery 30 FPS limit and at a steady 32 FPS the steps stay 1/30 s (30 Hz logic, as on the console),
  // and the drawn time follows the frame times within 2 ms.
  for (const auto& p : std::vector<std::vector<double>>{{32.0 * ms, 34.6 * ms}, {31.25 * ms}}) {
    LogicClock j;
    double game = 0, start = 0, last = 0, worst = 0;
    int fixed = 1;
    for (int i = 0; i < 3000; i++) {
      const double d = p[i % p.size()];
      j.Advance(d, true);
      if (j.tick) { fixed &= std::fabs(j.step - LogicClock::kTick) < 1e-12 || i < 10; start = game; game += j.step; }
      const double drawn = start + j.t * (game - start);
      if (i > 10) worst = std::max(worst, std::fabs(drawn - last - d));
      last = drawn;
    }
    CHECK(fixed && worst < 0.002);
  }
  // At 30 FPS or more on average the steps stay 1/30 s, so never more than 30 per second; below 30 FPS the game
  // time keeps up with the wall clock within 1 %.
  struct Case { std::vector<double> p; bool fixed; double ticks; };
  for (const Case& c : std::vector<Case>{
           {{34 * ms, 34 * ms, 34 * ms, 34 * ms, 34 * ms, 30 * ms}, true, 30},  // a 30 FPS limit, 30.0 FPS
           {{34 * ms, 34 * ms, 34 * ms, 34 * ms, 34 * ms, 29 * ms}, true, 30},  // 30.15 FPS
           {{34 * ms, 34 * ms, 34 * ms, 34 * ms, 34 * ms, 34 * ms, 34 * ms, 34 * ms, 34 * ms, 27 * ms}, true, 30},  // 30.03 FPS
           {{1 / 32.0}, true, 30}, {{50 * ms, 15 * ms, 15 * ms}, true, 30}, {{1 / 165.0}, true, 30},
           {{1 / 29.0}, false, 29}, {{1 / 20.0}, false, 20}}) {
    LogicClock k;
    double wall = 0, game = 0;
    long ticks = 0, variable = 0;
    for (size_t i = 0; wall < 60; i++) {
      const double d = c.p[i % c.p.size()];
      wall += d;
      k.Advance(d, true);
      if (k.tick) { ticks++; game += k.step; variable += i > 0 && k.step != LogicClock::kTick; }
    }
    std::printf("case %.4f x%zu: ticks/s %.3f game_s/s %.4f variable %ld\n", c.p[0], c.p.size(), ticks / wall, game / wall, variable);
    if (c.fixed) CHECK(variable == 0 && ticks / wall <= 30.0 + 1.0 / 60);
    else CHECK(std::fabs(game / wall - 1) < 0.01);
    CHECK(std::fabs(ticks / wall - c.ticks) < 0.1);
  }
  // A 1 s stall keeps at most kMaxDebt, paid by one step per frame after it.
  LogicClock c;
  c.Advance(1.0, true);
  CHECK(c.tick && c.acc <= LogicClock::kMaxDebt);
  for (int i = 0; i < 3; i++) { c.Advance(1 / 60.0, true); CHECK(c.tick); }
  CHECK(c.acc < LogicClock::kTick);
  // At 165 FPS the steps are 5 or 6 frames apart and t rises evenly in between.
  LogicClock e;
  int gap = 0, since = 0;
  for (int i = 0; i < 1000; i++) {
    e.Advance(1 / 165.0, true);
    since++;
    if (e.tick) { if (i > 10) CHECK(since == 5 || since == 6); since = 0; gap++; }
  }
  CHECK(gap > 0);
  if (g_failures) return 1;
  std::puts("logic_clock: ok");
  return 0;
}
