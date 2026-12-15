// Skips movies: the Activision and Toys for Bob logos at startup, optionally the opening movie of
// a new game, optionally any movie with a button press, and the story movies with A.
//
// Logo and opening skip: BinkOpen (sub_82153BE8) reads the 44-byte Bink 2 header into r1+96 and
// then parses it; the midasm hook at 0x82153DB0 (config/default.toml) runs in between. A movie
// recognised by its unique file-size and frame-count fields gets frame count 1, so Bink plays one
// frame and the game moves on as if it had played out.
//
// Button skip (from tsapZ/GiantsRecomp, MIT, Copyright (c) 2026 GiantsRecomp contributors): the
// game's movie update (sub_82334F00) ends a movie when the HBINK's FrameNum (+12) equals its
// Frames (+8); the hook at that compare (0x823350DC) sets Frames to FrameNum on a new press.
//
// Ultrawide: every movie (logos, story, the Skylander movies in Collections) is 16:9 and fills the
// 16:9 frame, which the presenter stretches across a wider window (present_use_actual_aspect).
// While one plays that setting is off (not saved), so the presenter shows the frame at the video
// mode's 16:9 with bars at the sides and follows window resizes as usual. BinkClose's hook turns it
// back on.

#include <atomic>
#include <cstdint>
#include <string>

#include <rex/cvar.h>
#include <rex/input/input.h>
#include <rex/input/input_system.h>
#include <rex/logging.h>
#include <rex/memory.h>
#include <rex/memory/utils.h>
#include <rex/ppc/context.h>
#include <rex/runtime.h>
#include <rex/system/kernel_state.h>

REXCVAR_DECLARE(bool, ultrawide_fov);

REXCVAR_DEFINE_BOOL(skip_intro, true, "Game",
                    "Skip the Activision and Toys for Bob logo movies at startup.");
REXCVAR_DEFINE_BOOL(skip_opening_movie, false, "Game",
                    "Skip the opening movie when you start a new game.");
REXCVAR_DEFINE_STRING(movie_skip_button, "off", "Game",
                      "Controller button that ends the movie that is playing: off, start, a, or "
                      "start_or_a.");
REXCVAR_DEFINE_BOOL(movie_skip_with_a, true, "Game",
                    "Skip story movies with A as well as Start.");

namespace {

struct Movie {
  uint32_t size_field;  // header +4: file size minus 8
  uint32_t frames;      // header +8
  bool opening;         // skip_opening_movie instead of skip_intro
};

constexpr Movie kMovies[] = {
    {0x005A25B8, 226, false},  // movies/ATVInewlogo_640.mov
    {0x0052AF84, 300, false},  // movies/tfb_logo_640x456.mov
    {0x0DCAA9A0, 7643, true},  // movies/FMV01.mov, the new-game opening movie
};

// The story movies (FMV01-FMV12) run 842 frames or more; the Skylander movies in the menus run 369
// or fewer, and A must keep working as the menu button there.
constexpr uint32_t kStoryMovieFrames = 600;

// True while a movie plays with present_use_actual_aspect turned off for it.
std::atomic<bool> g_movie_bars{false};

uint16_t SkipMask() {
  const std::string value = REXCVAR_GET(movie_skip_button);
  if (value == "start") return rex::input::X_INPUT_GAMEPAD_START;
  if (value == "a") return rex::input::X_INPUT_GAMEPAD_A;
  if (value == "start_or_a") return rex::input::X_INPUT_GAMEPAD_START | rex::input::X_INPUT_GAMEPAD_A;
  return 0;
}

}  // namespace

void BinkHeaderLoaded(PPCRegister& r1) {
  uint8_t* base = rex::system::kernel_state()->memory()->virtual_membase();
  uint8_t* header = base + r1.u32 + 96;
  // The file stores these fields little-endian, but Bink's reader has already swapped the header
  // into native (big-endian) words by the time it reaches this point.
  const uint32_t size_field = rex::memory::load_and_swap<uint32_t>(header + 4);
  const uint32_t frames = rex::memory::load_and_swap<uint32_t>(header + 8);
  REXLOG_INFO("Movie opened: {} frames", frames);
  if (REXCVAR_GET(ultrawide_fov) &&
      rex::cvar::GetFlagByName("present_use_actual_aspect") == "true" && !g_movie_bars.exchange(true)) {
    rex::cvar::SetFlagByName("present_use_actual_aspect", "false");
  }
  const bool skip_logos = REXCVAR_GET(skip_intro);
  const bool skip_opening = REXCVAR_GET(skip_opening_movie);
  if (!skip_logos && !skip_opening) {
    return;
  }
  for (const Movie& movie : kMovies) {
    if (size_field == movie.size_field && frames == movie.frames) {
      if (movie.opening ? skip_opening : skip_logos) {
        rex::memory::store_and_swap<uint32_t>(header + 8, 1);
        REXLOG_INFO("Skipping movie ({} frames)", frames);
      }
      return;
    }
  }
}

void MovieEndCheckHook(PPCRegister& r31) {
  static uint32_t movie = 0, last_frame = 0;
  static uint32_t skipped = 0, skipped_frames = 0;
  static uint16_t held = 0;
  uint16_t mask = SkipMask();
  const bool story_a = REXCVAR_GET(movie_skip_with_a);
  if ((!mask && !story_a) || !r31.u32) return;
  using rex::X_RESULT;  // X_ERROR_SUCCESS expands to an unqualified X_RESULT
  rex::input::X_INPUT_STATE state = {};
  auto* input = static_cast<rex::input::InputSystem*>(rex::Runtime::instance()->input_system());
  const uint16_t buttons = input->GetState(0, &state) == X_ERROR_SUCCESS ? uint16_t(state.gamepad.buttons) : 0;
  uint8_t* hbink = rex::system::kernel_state()->memory()->virtual_membase() + r31.u32;
  const uint32_t frame = rex::memory::load_and_swap<uint32_t>(hbink + 12);
  const uint32_t frames = rex::memory::load_and_swap<uint32_t>(hbink + 8);
  // A press held from before this movie started (or before a looping movie restarted) must not skip it.
  const bool fresh = r31.u32 != movie || frame < last_frame;
  const uint16_t pressed = buttons & ~held;
  if (fresh && skipped == r31.u32 && frame < last_frame) {
    // A looping movie (a menu background) started over: give it its own length back.
    rex::memory::store_and_swap<uint32_t>(hbink + 8, skipped_frames);
  }
  if (fresh) skipped = 0;
  movie = r31.u32;
  last_frame = frame;
  held = buttons;
  if (story_a && frames >= kStoryMovieFrames) mask |= rex::input::X_INPUT_GAMEPAD_A;
  if (fresh || !(pressed & mask) || frame >= frames) return;
  skipped = r31.u32;
  skipped_frames = frames;
  rex::memory::store_and_swap<uint32_t>(hbink + 8, frame);
  REXLOG_INFO("Movie skipped at frame {} of {}", frame, frames);
}

bool MoviePlaying() {
  return g_movie_bars.load(std::memory_order_relaxed);
}

// At the start of BinkClose (sub_82155B08): the movie is over or skipped.
void BinkCloseHook() {
  if (g_movie_bars.exchange(false)) rex::cvar::SetFlagByName("present_use_actual_aspect", "true");
}
