#include "harness/harness.h"

#include <dlfcn.h>
#include <signal.h>
#include <sys/mman.h>
#include <sys/socket.h>
#include <sys/uio.h>
#include <ucontext.h>
#include <sys/un.h>
#include <unistd.h>

#include <algorithm>
#include <atomic>
#include <chrono>
#include <condition_variable>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <fstream>
#include <memory>
#include <mutex>
#include <sstream>
#include <string>
#include <thread>
#include <vector>

#include <fmt/format.h>

#include <rex/chrono/clock.h>
#include <rex/cvar.h>
#include <rex/input/input_driver.h>
#include <rex/input/input_system.h>
#include <rex/kernel/xboxkrnl/video.h>
#include <rex/logging.h>
#include <rex/memory/utils.h>
#include <rex/ppc/context.h>
#include <rex/runtime.h>
#include <rex/system/kernel_state.h>
#include <rex/system/xmemory.h>
#include <rex/ui/presenter.h>

REXCVAR_DEFINE_STRING(harness_script, "", "Harness",
                      "Scripted controller input, as steps of buttons:seconds separated by commas, "
                      "for example 'none:20,a:0.2,up+x:1.5'. A time ending in f counts guest frames "
                      "instead, for example 'a:6f'. Buttons are a b x y lb rb lt rt start "
                      "back dup ddown dleft dright, up down left right for the left stick and "
                      "cup cdown cleft cright for the right stick. "
                      "Replaces keyboard and mouse input while it runs.")
    .lifecycle(rex::cvar::Lifecycle::kInitOnly);
REXCVAR_DEFINE_STRING(harness_shots, "", "Harness",
                      "Frames to capture, as seconds:path.ppm pairs separated by commas. "
                      "f1800:path.ppm captures guest frame 1800.")
    .lifecycle(rex::cvar::Lifecycle::kInitOnly);
REXCVAR_DEFINE_STRING(harness_memdump, "", "Harness",
                      "Writes guest memory to files, as seconds:hex-start:hex-length:path entries "
                      "separated by commas.")
    .lifecycle(rex::cvar::Lifecycle::kInitOnly);
REXCVAR_DEFINE_DOUBLE(harness_exit, 0.0, "Harness",
                      "Quits the game this many seconds after the first frame. 0 keeps it running.")
    .lifecycle(rex::cvar::Lifecycle::kInitOnly);
REXCVAR_DEFINE_DOUBLE(harness_fps, 30.0, "Harness",
                      "Guest frames per harness second. Times count guest frames, so runs repeat "
                      "even when the host is slow.")
    .lifecycle(rex::cvar::Lifecycle::kInitOnly);
REXCVAR_DEFINE_STRING(harness_socket, "", "Harness",
                      "Path of a Unix socket that accepts control commands (pause, step, shot, "
                      "peek, poke, input, set). Empty turns the control socket off.")
    .lifecycle(rex::cvar::Lifecycle::kInitOnly);
REXCVAR_DEFINE_BOOL(harness_pad2, false, "Harness",
                    "Adds a second controller for player 2, driven by the control socket's input2 command.")
    .lifecycle(rex::cvar::Lifecycle::kInitOnly);
REXCVAR_DEFINE_STRING(harness_frametimes, "", "Harness",
                      "Writes the host time of every guest frame (one nanosecond count per line, "
                      "from the first frame) to this file when the harness exits.")
    .lifecycle(rex::cvar::Lifecycle::kInitOnly);
REXCVAR_DEFINE_BOOL(harness_start_paused, false, "Harness",
                    "Pauses the game at its first frame until a control command resumes it.")
    .lifecycle(rex::cvar::Lifecycle::kInitOnly);
REXCVAR_DEFINE_BOOL(harness_lockstep, false, "Harness",
                    "Makes guest time advance by exactly one harness frame (1 / harness_fps) per "
                    "guest frame instead of following the host clock, so a run repeats.")
    .lifecycle(rex::cvar::Lifecycle::kInitOnly);
REXCVAR_DEFINE_DOUBLE(harness_lockstep_stall_ms, 250.0, "Harness",
                      "In lockstep, lets guest time follow the host clock for every thread except "
                      "the game's frame thread while no guest frame arrives for this many "
                      "milliseconds (loading). 0 never does; loads then hang.")
    .lifecycle(rex::cvar::Lifecycle::kInitOnly);

uint64_t LogicInterpTicks();  // src/hooks/logic_interp.cpp
double LogicInterpTime();

namespace giantsrecomp::harness {
namespace {

using rex::X_RESULT;
using rex::X_STATUS;
using rex::input::DeviceId;
using rex::input::DeviceInfo;
using Clock = std::chrono::steady_clock;

constexpr DeviceId kHarnessDevice = static_cast<DeviceId>(0x48524E53);
constexpr DeviceId kHarnessDevice2 = static_cast<DeviceId>(0x48524E54);

// Pad reads off the frame thread see input at a moment that depends on thread timing, so a run
// with any is not repeatable; the status command reports both counts.
thread_local bool on_frame_thread = false;
std::atomic<uint64_t> pad_reads_frame_thread{0};
std::atomic<uint64_t> pad_reads_other_threads{0};

struct Pad {
  uint16_t buttons = 0;
  uint8_t left_trigger = 0;
  uint8_t right_trigger = 0;
  int16_t lx = 0;
  int16_t ly = 0;
  int16_t rx = 0;
  int16_t ry = 0;
};

struct Step {
  Pad pad;
  uint64_t frames = 0;
};

struct Shot {
  uint64_t at = 0;
  std::string path;
};

struct MemDump {
  uint64_t at = 0;
  uint32_t start = 0;
  uint32_t length = 0;
  std::string path;
};

std::vector<std::string> Split(const std::string& text, char sep) {
  std::vector<std::string> parts;
  std::stringstream stream(text);
  std::string part;
  while (std::getline(stream, part, sep)) {
    if (!part.empty()) parts.push_back(part);
  }
  return parts;
}

int16_t Axis(double v) {
  if (v > 1) v = 1;
  if (v < -1) v = -1;
  return int16_t(v * 32767);
}

// Accepts a button name, a stick direction, or an axis value such as lx=0.5 or rt=1.
bool ParseButton(const std::string& name, Pad& pad) {
  struct Named {
    const char* name;
    uint16_t bits;
  };
  static constexpr Named kButtons[] = {
      {"a", rex::input::X_INPUT_GAMEPAD_A},
      {"b", rex::input::X_INPUT_GAMEPAD_B},
      {"x", rex::input::X_INPUT_GAMEPAD_X},
      {"y", rex::input::X_INPUT_GAMEPAD_Y},
      {"lb", rex::input::X_INPUT_GAMEPAD_LEFT_SHOULDER},
      {"rb", rex::input::X_INPUT_GAMEPAD_RIGHT_SHOULDER},
      {"start", rex::input::X_INPUT_GAMEPAD_START},
      {"back", rex::input::X_INPUT_GAMEPAD_BACK},
      {"dup", rex::input::X_INPUT_GAMEPAD_DPAD_UP},
      {"ddown", rex::input::X_INPUT_GAMEPAD_DPAD_DOWN},
      {"dleft", rex::input::X_INPUT_GAMEPAD_DPAD_LEFT},
      {"dright", rex::input::X_INPUT_GAMEPAD_DPAD_RIGHT},
      {"ls", rex::input::X_INPUT_GAMEPAD_LEFT_THUMB},
      {"rs", rex::input::X_INPUT_GAMEPAD_RIGHT_THUMB},
  };
  for (const Named& b : kButtons) {
    if (name == b.name) {
      pad.buttons |= b.bits;
      return true;
    }
  }
  const size_t eq = name.find('=');
  if (eq != std::string::npos) {
    const std::string key = name.substr(0, eq);
    const double v = std::atof(name.c_str() + eq + 1);
    if (key == "lx") pad.lx = Axis(v);
    else if (key == "ly") pad.ly = Axis(v);
    else if (key == "rx") pad.rx = Axis(v);
    else if (key == "ry") pad.ry = Axis(v);
    else if (key == "lt") pad.left_trigger = uint8_t(std::clamp(v, 0.0, 1.0) * 255);
    else if (key == "rt") pad.right_trigger = uint8_t(std::clamp(v, 0.0, 1.0) * 255);
    else return false;
    return true;
  }
  if (name == "lt") pad.left_trigger = 255;
  else if (name == "rt") pad.right_trigger = 255;
  else if (name == "up") pad.ly = 32767;
  else if (name == "down") pad.ly = -32767;
  else if (name == "left") pad.lx = -32767;
  else if (name == "right") pad.lx = 32767;
  else if (name == "cup") pad.ry = 32767;
  else if (name == "cdown") pad.ry = -32767;
  else if (name == "cleft") pad.rx = -32767;
  else if (name == "cright") pad.rx = 32767;
  else if (name != "none") return false;
  return true;
}

bool ParsePad(const std::string& spec, Pad& pad, std::string& bad) {
  for (const std::string& name : Split(spec, '+')) {
    if (!ParseButton(name, pad)) {
      bad = name;
      return false;
    }
  }
  return true;
}

// "12.5" is seconds at fps; "f375" or "375f" is a guest frame count. Rounded to whole frames, so
// script and shot times compare as integers and never drift by float error.
uint64_t ParseFrames(std::string text, double fps) {
  if (!text.empty() && (text.front() == 'f' || text.back() == 'f')) {
    text.erase(text.front() == 'f' ? 0 : text.size() - 1, 1);
    return std::stoull(text);
  }
  return uint64_t(std::llround(std::atof(text.c_str()) * fps));
}

std::vector<Step> ParseScript(const std::string& text, double fps) {
  std::vector<Step> steps;
  for (const std::string& item : Split(text, ',')) {
    const size_t colon = item.rfind(':');
    if (colon == std::string::npos) {
      REXLOG_ERROR("Harness: script step '{}' has no ':seconds'", item);
      continue;
    }
    Step step;
    step.frames = ParseFrames(item.substr(colon + 1), fps);
    std::string bad;
    if (!ParsePad(item.substr(0, colon), step.pad, bad)) {
      REXLOG_ERROR("Harness: unknown button '{}'", bad);
    }
    steps.push_back(step);
  }
  return steps;
}

std::vector<Shot> ParseShots(const std::string& text, double fps) {
  std::vector<Shot> shots;
  for (const std::string& item : Split(text, ',')) {
    const size_t colon = item.find(':');
    if (colon == std::string::npos) continue;
    shots.push_back({ParseFrames(item.substr(0, colon), fps), item.substr(colon + 1)});
  }
  return shots;
}

std::vector<MemDump> ParseMemDumps(const std::string& text, double fps) {
  std::vector<MemDump> dumps;
  for (const std::string& item : Split(text, ',')) {
    const std::vector<std::string> f = Split(item, ':');
    if (f.size() != 4) {
      REXLOG_ERROR("Harness: memdump entry '{}' needs seconds:start:length:path", item);
      continue;
    }
    dumps.push_back({ParseFrames(f[0], fps), uint32_t(std::stoul(f[1], nullptr, 16)),
                     uint32_t(std::stoul(f[2], nullptr, 16)), f[3]});
  }
  return dumps;
}

// A virtual controller fed by the script and by control commands.
class HarnessDriver final : public rex::input::InputDriver {
 public:
  HarnessDriver() : InputDriver(nullptr, 0) {}

  void Set(const Pad& pad, int index = 0) {
    std::lock_guard lock(mutex_);
    if (std::memcmp(&pad, &pads_[index], sizeof(Pad)) != 0) ++packet_;
    pads_[index] = pad;
  }

  X_STATUS Setup() override { return X_STATUS_SUCCESS; }

  void EnumerateDevices(std::vector<DeviceInfo>& out) override {
    DeviceInfo info;
    info.id = kHarnessDevice;
    info.name = "Harness controller";
    // Synthetic devices all feed guest user 0, so two pads must both be physical to get users 0 and 1.
    info.synthetic = !REXCVAR_GET(harness_pad2);
    out.push_back(info);
    if (!REXCVAR_GET(harness_pad2)) return;
    info.id = kHarnessDevice2;
    info.name = "Harness controller 2";
    out.push_back(info);
  }

  X_RESULT GetDeviceState(DeviceId id, rex::input::X_INPUT_STATE* out) override {
    if (!Ours(id)) return X_ERROR_DEVICE_NOT_CONNECTED;
    ++(on_frame_thread ? pad_reads_frame_thread : pad_reads_other_threads);
    std::lock_guard lock(mutex_);
    const Pad& pad_ = pads_[id == kHarnessDevice2];
    std::memset(out, 0, sizeof(*out));
    out->packet_number = packet_;
    out->gamepad.buttons = pad_.buttons;
    out->gamepad.left_trigger = pad_.left_trigger;
    out->gamepad.right_trigger = pad_.right_trigger;
    out->gamepad.thumb_lx = pad_.lx;
    out->gamepad.thumb_ly = pad_.ly;
    out->gamepad.thumb_rx = pad_.rx;
    out->gamepad.thumb_ry = pad_.ry;
    return X_ERROR_SUCCESS;
  }

  X_RESULT GetDeviceCapabilities(DeviceId id, uint32_t, rex::input::X_INPUT_CAPABILITIES* out) override {
    if (!Ours(id)) return X_ERROR_DEVICE_NOT_CONNECTED;
    std::memset(out, 0, sizeof(*out));
    out->type = 0x01;
    out->sub_type = 0x01;
    out->gamepad.buttons = 0xFFFF;
    out->gamepad.left_trigger = 0xFF;
    out->gamepad.right_trigger = 0xFF;
    out->gamepad.thumb_lx = int16_t(0x7FFF);
    out->gamepad.thumb_ly = int16_t(0x7FFF);
    out->gamepad.thumb_rx = int16_t(0x7FFF);
    out->gamepad.thumb_ry = int16_t(0x7FFF);
    return X_ERROR_SUCCESS;
  }

  X_RESULT SetDeviceVibration(DeviceId id, rex::input::X_INPUT_VIBRATION*) override {
    return Ours(id) ? X_ERROR_SUCCESS : X_ERROR_DEVICE_NOT_CONNECTED;
  }

  X_RESULT GetDeviceKeystroke(DeviceId id, uint32_t, rex::input::X_INPUT_KEYSTROKE*) override {
    return Ours(id) ? X_ERROR_EMPTY : X_ERROR_DEVICE_NOT_CONNECTED;
  }

 private:
  static bool Ours(DeviceId id) { return id == kHarnessDevice || (id == kHarnessDevice2 && REXCVAR_GET(harness_pad2)); }

  std::mutex mutex_;
  Pad pads_[2];
  uint32_t packet_ = 1;
};

struct State {
  rex::Runtime* runtime = nullptr;
  HarnessDriver* driver = nullptr;
  double fps = 30;
  uint64_t exit_at = 0;
  bool lockstep = false;
  uint64_t stall_ticks = 0;
  Clock::time_point last_frame_time;

  std::vector<Step> steps;
  size_t next_step = 0;
  uint64_t step_end = 0;
  std::atomic<bool> script_done{true};
  std::vector<Shot> shots;
  std::vector<MemDump> dumps;

  // Guarded by mutex. frames counts VdSwap calls, so it leads the GPU's count by up to one frame.
  std::mutex mutex;
  std::condition_variable cv;
  uint64_t frames = 0;
  bool paused = false;
  bool blocked = false;
  uint64_t run_until = 0;
  uint64_t release_at = 0;
  uint64_t release_reads = 0;  // release once the frame thread's pad reads reach this
};

State* g = nullptr;

uint64_t GpuFrames() { return g->runtime->graphics_system()->guest_frame_count(); }

// Waits until the GPU has presented every frame the guest kicked; the frame being paused in
// VdSwap is not kicked yet, so the target is one below the swap count.
void WaitForGpu(uint64_t swaps) {
  const auto deadline = Clock::now() + std::chrono::seconds(2);
  while (GpuFrames() + 1 < swaps && Clock::now() < deadline) {
    std::this_thread::sleep_for(std::chrono::milliseconds(1));
  }
}

bool WritePpm(const rex::ui::RawImage& image, const std::string& path, uint32_t max_width) {
  uint32_t f = 1;
  while (max_width && image.width / f > max_width) ++f;
  const uint32_t w = image.width / f;
  const uint32_t h = image.height / f;
  std::ofstream out(path, std::ios::binary);
  if (!out) return false;
  out << "P6\n" << w << " " << h << "\n255\n";
  std::vector<char> row(size_t(w) * 3);
  for (uint32_t y = 0; y < h; ++y) {
    for (uint32_t x = 0; x < w; ++x) {
      uint32_t sum[3] = {};
      for (uint32_t dy = 0; dy < f; ++dy) {
        const uint8_t* src = image.data.data() + (y * f + dy) * image.stride + x * f * 4;
        for (uint32_t dx = 0; dx < f; ++dx, src += 4) {
          for (int c = 0; c < 3; ++c) sum[c] += src[c];
        }
      }
      for (int c = 0; c < 3; ++c) row[x * 3 + c] = char(sum[c] / (f * f));
    }
    out.write(row.data(), std::streamsize(row.size()));
  }
  return bool(out);
}

bool Capture(const std::string& path, uint32_t max_width) {
  auto* presenter = g->runtime->graphics_system()->presenter();
  rex::ui::RawImage image;
  return presenter && presenter->CaptureGuestOutput(image) && WritePpm(image, path, max_width);
}

rex::memory::Memory* Mem() { return rex::system::kernel_state()->memory(); }

bool Readable(uint32_t start, uint32_t length, bool write) {
  if (length == 0 || uint64_t(start) + length > 0x100000000ull) return false;
  auto* mem = Mem();
  const uint32_t want = write ? rex::memory::kMemoryProtectWrite : rex::memory::kMemoryProtectRead;
  for (uint64_t a = start & ~0xFFFull; a < uint64_t(start) + length; a += 0x1000) {
    auto* heap = mem->LookupHeap(uint32_t(a));
    uint32_t protect = 0;
    if (!heap || !heap->QueryProtect(uint32_t(a), &protect) || !(protect & want)) return false;
  }
  return true;
}

// Unreadable pages are written as zeros, so file offsets always match guest addresses.
void WriteMemDump(const MemDump& dump) {
  std::ofstream out(dump.path, std::ios::binary);
  static const char kZeros[0x1000] = {};
  const uint64_t end = uint64_t(dump.start) + dump.length;
  for (uint64_t a = dump.start; a < end;) {
    const uint32_t n = uint32_t(std::min<uint64_t>(0x1000 - (a & 0xFFF), end - a));
    out.write(Readable(uint32_t(a), n, false)
                  ? reinterpret_cast<const char*>(Mem()->TranslateVirtual(uint32_t(a)))
                  : kZeros,
              n);
    a += n;
  }
  REXLOG_INFO("Harness: wrote {:#x} bytes from {:#x} to {}", dump.length, dump.start, dump.path);
}

std::vector<uint64_t> g_frame_times;

void WriteFrameTimes() {
  const std::string path = REXCVAR_GET(harness_frametimes);
  if (path.empty()) return;
  std::ofstream out(path);
  for (uint64_t ns : g_frame_times) out << ns << '\n';
}

void Exit(double t) {
  WriteFrameTimes();
  REXLOG_INFO("Harness: exiting at {:.2f}s", t);
  rex::FlushLogging();
  std::_Exit(0);
}

// Write watchpoints: the host page behind a watched guest range is made read-only. A write fault
// records the writer's host instruction, then single-steps the write with the trap flag and
// protects the page again. Faults on other pages go to the runtime's own handler.
namespace watch {

constexpr int kMaxRanges = 16;
constexpr int kMaxHits = 4096;

struct Range {
  uintptr_t host = 0;
  uint32_t guest = 0;
  uint32_t length = 0;
};

struct Hit {
  uintptr_t rip;
  uint32_t guest;
  uint64_t frame;
  uintptr_t rdi;  // Recompiled functions take the guest PPCContext here, at least on entry.
  uintptr_t stack[24];  // Host return addresses on it name the guest callers when RDI is no longer the context.
  uint32_t script, pc;  // the running script (tfbScriptInfo) and its next op's index
};

Range ranges[kMaxRanges];
std::atomic<int> range_count{0};
Hit hits[kMaxHits];
std::atomic<int> hit_count{0};
struct sigaction old_segv, old_trap;
thread_local uintptr_t pending_page = 0;
bool installed = false;

uintptr_t PageOf(uintptr_t a) { return a & ~uintptr_t(0xFFF); }

void ProtectAll(int prot) {
  for (int i = 0; i < range_count; ++i) {
    for (uintptr_t p = PageOf(ranges[i].host); p < ranges[i].host + ranges[i].length; p += 0x1000) {
      mprotect(reinterpret_cast<void*>(p), 0x1000, prot);
    }
  }
}

void Chain(const struct sigaction& old, int sig, siginfo_t* info, void* ctx) {
  if (old.sa_flags & SA_SIGINFO) {
    old.sa_sigaction(sig, info, ctx);
  } else if (old.sa_handler != SIG_DFL && old.sa_handler != SIG_IGN) {
    old.sa_handler(sig);
  } else {
    signal(sig, SIG_DFL);
    raise(sig);
  }
}

void OnSegv(int sig, siginfo_t* info, void* ctx) {
  const uintptr_t addr = reinterpret_cast<uintptr_t>(info->si_addr);
  for (int i = 0; i < range_count; ++i) {
    const Range& r = ranges[i];
    if (PageOf(addr) < PageOf(r.host) || PageOf(addr) > PageOf(r.host + r.length - 1)) continue;
    auto* uc = static_cast<ucontext_t*>(ctx);
    if (addr >= r.host && addr < r.host + r.length) {
      const int n = hit_count.fetch_add(1);
      if (n < kMaxHits) {
        hits[n] = {uintptr_t(uc->uc_mcontext.gregs[REG_RIP]), uint32_t(r.guest + (addr - r.host)),
                   g ? g->frames : 0, uintptr_t(uc->uc_mcontext.gregs[REG_RDI]), {},
                   rex::memory::load_and_swap<uint32_t>(Mem()->TranslateVirtual(0x82671B1C)),
                   rex::memory::load_and_swap<uint32_t>(Mem()->TranslateVirtual(0x82671E24))};
        std::memcpy(hits[n].stack, reinterpret_cast<const void*>(uc->uc_mcontext.gregs[REG_RSP]), sizeof(hits[n].stack));
      }
    }
    mprotect(reinterpret_cast<void*>(PageOf(addr)), 0x1000, PROT_READ | PROT_WRITE);
    pending_page = PageOf(addr);
    uc->uc_mcontext.gregs[REG_EFL] |= 0x100;
    return;
  }
  Chain(old_segv, sig, info, ctx);
}

void OnTrap(int sig, siginfo_t* info, void* ctx) {
  if (!pending_page) {
    Chain(old_trap, sig, info, ctx);
    return;
  }
  mprotect(reinterpret_cast<void*>(pending_page), 0x1000, PROT_READ);
  pending_page = 0;
  static_cast<ucontext_t*>(ctx)->uc_mcontext.gregs[REG_EFL] &= ~0x100;
}

void Install() {
  if (installed) return;
  struct sigaction sa {};
  sa.sa_flags = SA_SIGINFO | SA_NODEFER;
  sigemptyset(&sa.sa_mask);
  sa.sa_sigaction = OnSegv;
  sigaction(SIGSEGV, &sa, &old_segv);
  sa.sa_sigaction = OnTrap;
  sigaction(SIGTRAP, &sa, &old_trap);
  installed = true;
}

}  // namespace watch

// Runs on the guest render thread once per frame.
void OnGuestFrame() {
  on_frame_thread = true;
  uint64_t frame;
  {
    std::lock_guard lock(g->mutex);
    frame = ++g->frames;
    g_frame_times.push_back(uint64_t(
        std::chrono::duration_cast<std::chrono::nanoseconds>(Clock::now().time_since_epoch())
            .count()));
    if ((g->release_at && frame >= g->release_at) ||
        (g->release_reads && pad_reads_frame_thread.load() >= g->release_reads)) {
      g->release_at = g->release_reads = 0;
      g->driver->Set(Pad{}, 0);
      g->driver->Set(Pad{}, 1);
    }
    if (g->lockstep) {
      const uint64_t freq = rex::chrono::Clock::guest_tick_frequency();
      if (frame == 1) {
        // This thread runs the game's update and render; it must never see stall time. Its
        // offset covers the boot stalls, rounded so it is the same in every run.
        const uint64_t step = 10 * freq;
        rex::chrono::Clock::PinThreadGuestClock(
            (rex::chrono::Clock::guest_background_lead() / step + 1) * step);
      }
      // Integer ticks per frame would drift (50 MHz / 30 is not whole), so advance to the exact
      // total for this frame count.
      const auto ticks = [&](uint64_t f) { return uint64_t(double(f) * double(freq) / g->fps); };
      rex::chrono::Clock::AdvanceGuestTicks(ticks(frame) - ticks(frame - 1));
    }
  }
  const double t = double(frame) / g->fps;

  while (!g->script_done && frame >= g->step_end) {
    if (++g->next_step < g->steps.size()) {
      g->step_end += g->steps[g->next_step].frames;
      g->driver->Set(g->steps[g->next_step].pad);
    } else {
      g->driver->Set(Pad{});
      g->script_done = true;
      REXLOG_INFO("Harness: script finished at {:.2f}s", t);
    }
  }

  for (Shot& shot : g->shots) {
    if (shot.path.empty() || frame < shot.at) continue;
    WaitForGpu(frame);
    if (Capture(shot.path, 0)) REXLOG_INFO("Harness: captured {} at frame {} ({:.2f}s)", shot.path, frame, t);
    else REXLOG_ERROR("Harness: capture of {} failed", shot.path);
    shot.path.clear();
  }

  for (MemDump& dump : g->dumps) {
    if (dump.path.empty() || frame < dump.at) continue;
    WriteMemDump(dump);
    dump.path.clear();
  }

  if (g->exit_at > 0 && frame >= g->exit_at) Exit(t);

  std::unique_lock lock(g->mutex);
  while (g->paused && g->frames >= g->run_until) {
    g->blocked = true;
    g->cv.notify_all();
    g->cv.wait(lock);
  }
  g->blocked = false;
  g->last_frame_time = Clock::now();
}

// Lockstep stops guest time between frames, but boot and level loads run for seconds without a
// frame and hang if guest time stands still. Let it flow there for every thread except the frame
// thread; the others then wait for the frame clock to catch up (SDK Clock).
void WatchStalls(double stall_ms) {
  const auto limit = std::chrono::duration<double, std::milli>(stall_ms);
  const uint64_t freq = rex::chrono::Clock::guest_tick_frequency();
  auto last = Clock::now();
  for (;;) {
    std::this_thread::sleep_for(std::chrono::milliseconds(10));
    const auto now = Clock::now();
    std::lock_guard lock(g->mutex);
    if (!g->blocked && now - g->last_frame_time > limit) {
      const uint64_t ticks = uint64_t(std::chrono::duration<double>(now - last).count() * freq);
      rex::chrono::Clock::AdvanceGuestBackgroundTicks(ticks);
      g->stall_ticks += ticks;
    }
    last = now;
  }
}

std::string Status() {
  std::lock_guard lock(g->mutex);
  return fmt::format(
      R"({{"ok":true,"frame":{},"gpu_frame":{},"paused":{},"blocked":{},"guest_ticks":{},"stall_ticks":{},"pad_reads":[{},{}],"logic_ticks":{},"logic_s":{:.4f}}})",
      g->frames, GpuFrames(), g->paused, g->blocked, rex::chrono::Clock::QueryGuestTickCount(),
      g->stall_ticks, pad_reads_frame_thread.load(), pad_reads_other_threads.load(), ::LogicInterpTicks(), ::LogicInterpTime());
}

std::string Error(const std::string& message) {
  std::string escaped;
  for (char c : message) {
    if (c == '"' || c == '\\') escaped += '\\';
    escaped += (c == '\n') ? ' ' : c;
  }
  return fmt::format(R"({{"ok":false,"error":"{}"}})", escaped);
}

// Waits until the guest sits in the frame hook. Fails during loads, which never reach VdSwap.
bool WaitBlocked(std::unique_lock<std::mutex>& lock, double seconds) {
  return g->cv.wait_for(lock, std::chrono::duration<double>(seconds), [] {
    return g->blocked && g->frames >= g->run_until;
  });
}

std::string Handle(const std::string& line) {
  std::vector<std::string> a = Split(line, ' ');
  if (a.empty()) return Error("empty command");
  const std::string& cmd = a[0];

  if (cmd == "status") return Status();

  if (cmd == "pause") {
    std::unique_lock lock(g->mutex);
    g->paused = true;
    g->run_until = 0;
    const double timeout = a.size() > 1 ? std::atof(a[1].c_str()) : 10;
    if (!WaitBlocked(lock, timeout)) return Error("guest did not reach a frame in time");
    lock.unlock();
    return Status();
  }

  if (cmd == "resume") {
    {
      std::lock_guard lock(g->mutex);
      g->paused = false;
    }
    g->cv.notify_all();
    return Status();
  }

  if (cmd == "step") {
    const uint64_t n = a.size() > 1 ? std::stoull(a[1]) : 1;
    std::unique_lock lock(g->mutex);
    g->paused = true;
    g->run_until = g->frames + n;
    g->blocked = false;
    g->cv.notify_all();
    if (!WaitBlocked(lock, 10 + double(n) / 10)) return Error("step timed out");
    lock.unlock();
    return Status();
  }

  if (cmd == "shot") {
    if (a.size() < 2) return Error("usage: shot <path.ppm> [max-width]");
    const uint32_t max_width = a.size() > 2 ? uint32_t(std::stoul(a[2])) : 0;
    uint64_t frame;
    bool blocked;
    {
      std::lock_guard lock(g->mutex);
      frame = g->frames;
      blocked = g->blocked;
    }
    if (blocked) WaitForGpu(frame);
    if (!Capture(a[1], max_width)) return Error("capture failed");
    return fmt::format(R"({{"ok":true,"path":"{}","gpu_frame":{}}})", a[1], GpuFrames());
  }

  if (cmd == "peek") {
    if (a.size() < 3) return Error("usage: peek <hex-address> <length>");
    const uint32_t addr = uint32_t(std::stoul(a[1], nullptr, 16));
    const uint32_t len = uint32_t(std::stoul(a[2], nullptr, 0));
    if (len > (1u << 20)) return Error("length over 1 MiB, use dump");
    if (!Readable(addr, len, false)) return Error("range is not readable");
    const uint8_t* p = Mem()->TranslateVirtual<const uint8_t*>(addr);
    std::string hex;
    hex.reserve(len * 2);
    for (uint32_t i = 0; i < len; ++i) hex += fmt::format("{:02x}", p[i]);
    return fmt::format(R"({{"ok":true,"addr":"{:08x}","hex":"{}"}})", addr, hex);
  }

  if (cmd == "poke") {
    if (a.size() < 3 || a[2].size() % 2) return Error("usage: poke <hex-address> <hex-bytes>");
    const uint32_t addr = uint32_t(std::stoul(a[1], nullptr, 16));
    const uint32_t len = uint32_t(a[2].size() / 2);
    if (!Readable(addr, len, true)) return Error("range is not writable");
    uint8_t* p = Mem()->TranslateVirtual<uint8_t*>(addr);
    for (uint32_t i = 0; i < len; ++i) p[i] = uint8_t(std::stoul(a[2].substr(i * 2, 2), nullptr, 16));
    return R"({"ok":true})";
  }

  if (cmd == "dump") {
    if (a.size() < 4) return Error("usage: dump <hex-address> <hex-length> <path>");
    MemDump d{0, uint32_t(std::stoul(a[1], nullptr, 16)), uint32_t(std::stoul(a[2], nullptr, 16)), a[3]};
    WriteMemDump(d);
    return R"({"ok":true})";
  }

  if (cmd == "input" || cmd == "input2") {
    // input <spec> [frames | reads r]: holds the pad state, then releases it after that many frames or pad reads.
    // input2 does the same on the second pad (--harness_pad2).
    if (a.size() < 2) return Error("usage: input <buttons> [frames]");
    Pad pad;
    std::string bad;
    if (!ParsePad(a[1], pad, bad)) return Error("unknown button '" + bad + "'");
    const int index = cmd == "input2";
    if (index && !REXCVAR_GET(harness_pad2)) return Error("input2 needs --harness_pad2");
    std::lock_guard lock(g->mutex);
    g->script_done = true;
    g->driver->Set(pad, index);
    // A count ending in r counts the game's pad reads: with logic_30hz_interp the game reads the pads only on
    // logic steps, and its menus take a press only when it is down for 3 reads.
    const bool reads = a.size() > 2 && a[2].ends_with('r');
    const uint64_t n = a.size() > 2 ? std::stoull(a[2]) : 0;
    g->release_at = n && !reads ? g->frames + n : 0;
    g->release_reads = n && reads ? pad_reads_frame_thread.load() + n : 0;
    return R"({"ok":true})";
  }

  if (cmd == "watch") {
    // watch <hex-address> [length]: adds a write watch. Only changes while the guest is paused.
    if (a.size() < 2) return Error("usage: watch <hex-address> [length]");
    const uint32_t addr = uint32_t(std::stoul(a[1], nullptr, 16));
    const uint32_t len = a.size() > 2 ? uint32_t(std::stoul(a[2], nullptr, 0)) : 4;
    if (!Readable(addr, len, true)) return Error("range is not writable");
    if (watch::range_count >= watch::kMaxRanges) return Error("too many watches");
    watch::Install();
    watch::ProtectAll(PROT_READ | PROT_WRITE);
    watch::ranges[watch::range_count] = {reinterpret_cast<uintptr_t>(Mem()->TranslateVirtual(addr)), addr, len};
    ++watch::range_count;
    watch::ProtectAll(PROT_READ);
    return R"({"ok":true})";
  }

  if (cmd == "unwatch") {
    watch::ProtectAll(PROT_READ | PROT_WRITE);
    watch::range_count = 0;
    watch::hit_count = 0;
    return R"({"ok":true})";
  }

  if (cmd == "hits") {
    // Instruction addresses are offsets into the executable, for symbol lookup with nm.
    Dl_info info{};
    dladdr(reinterpret_cast<void*>(&OnGuestFrame), &info);
    const uintptr_t base = reinterpret_cast<uintptr_t>(info.dli_fbase);
    const int n = std::min(watch::hit_count.load(), watch::kMaxHits);
    std::string out = R"({"ok":true,"total":)" + std::to_string(watch::hit_count.load()) + R"(,"hits":[)";
    for (int i = 0; i < n; ++i) {
      const watch::Hit& h = watch::hits[i];
      // RDI may not hold the context mid-function: read it without faulting and let the caller judge.
      PPCContext ctx;
      iovec local{&ctx, sizeof(ctx)}, remote{reinterpret_cast<void*>(h.rdi), sizeof(ctx)};
      const bool ok = process_vm_readv(getpid(), &local, 1, &remote, 1, 0) == ssize_t(sizeof(ctx));
      // Stack words within 64 MiB of the writer are taken as code addresses; look them up with nm.
      std::string callers;
      for (uintptr_t v : h.stack) {
        if (v > base && v < h.rip + 0x4000000 && v + 0x4000000 > h.rip) callers += fmt::format("{}{:x}", callers.empty() ? "" : " ", v - base);
      }
      out += fmt::format(R"({}{{"rip":"{:x}","addr":"{:08x}","frame":{},"lr":"{:08x}","sp":"{:08x}","callers":"{}","script":"{:08x}","pc":{}}})",
                         i ? "," : "", h.rip - base, h.guest, h.frame, ok ? uint32_t(ctx.lr) : 0,
                         ok ? ctx.r1.u32 : 0, callers, h.script, h.pc);
    }
    watch::hit_count = 0;
    return out + "]}";
  }

  if (cmd == "set") {
    // set <cvar> <value>: changes a hot-reloadable option while the game runs.
    if (a.size() < 3) return Error("usage: set <cvar> <value>");
    if (!rex::cvar::SetFlagByName(a[1], a[2])) return Error("could not set " + a[1]);
    return R"({"ok":true})";
  }

  if (cmd == "quit") Exit(double(g->frames) / g->fps);

  return Error("unknown command '" + cmd + "'");
}

void Serve(std::string path) {
  const int fd = socket(AF_UNIX, SOCK_STREAM | SOCK_CLOEXEC, 0);
  sockaddr_un addr{};
  addr.sun_family = AF_UNIX;
  if (fd < 0 || path.size() >= sizeof(addr.sun_path)) {
    REXLOG_ERROR("Harness: cannot create socket {}", path);
    return;
  }
  std::memcpy(addr.sun_path, path.c_str(), path.size() + 1);
  unlink(path.c_str());
  if (bind(fd, reinterpret_cast<sockaddr*>(&addr), sizeof(addr)) != 0 || listen(fd, 4) != 0) {
    REXLOG_ERROR("Harness: cannot listen on {}: {}", path, std::strerror(errno));
    close(fd);
    return;
  }
  REXLOG_INFO("Harness: control socket at {}", path);
  for (;;) {
    const int client = accept4(fd, nullptr, nullptr, SOCK_CLOEXEC);
    if (client < 0) continue;
    std::string buffer;
    char chunk[4096];
    for (;;) {
      const ssize_t n = read(client, chunk, sizeof(chunk));
      if (n <= 0) break;
      buffer.append(chunk, size_t(n));
      size_t nl;
      while ((nl = buffer.find('\n')) != std::string::npos) {
        std::string line = buffer.substr(0, nl);
        buffer.erase(0, nl + 1);
        if (!line.empty() && line.back() == '\r') line.pop_back();
        std::string reply;
        try {
          reply = Handle(line);
        } catch (const std::exception& e) {
          reply = Error(e.what());
        }
        reply += '\n';
        if (write(client, reply.data(), reply.size()) < 0) break;
      }
    }
    close(client);
  }
}

}  // namespace

void Install(rex::Runtime* runtime) {
  const std::string script = REXCVAR_GET(harness_script);
  const std::string shots = REXCVAR_GET(harness_shots);
  const std::string dumps = REXCVAR_GET(harness_memdump);
  const std::string socket_path = REXCVAR_GET(harness_socket);
  const double exit_at = REXCVAR_GET(harness_exit);
  if (script.empty() && shots.empty() && dumps.empty() && socket_path.empty() && exit_at <= 0 &&
      !REXCVAR_GET(harness_lockstep) && REXCVAR_GET(harness_frametimes).empty()) {
    return;
  }

  g = new State;
  g->runtime = runtime;
  g->fps = REXCVAR_GET(harness_fps);
  g->exit_at = uint64_t(std::llround(exit_at * g->fps));
  g->steps = ParseScript(script, g->fps);
  g->shots = ParseShots(shots, g->fps);
  g->dumps = ParseMemDumps(dumps, g->fps);
  g->paused = REXCVAR_GET(harness_start_paused);
  g->last_frame_time = Clock::now();
  g->lockstep = REXCVAR_GET(harness_lockstep);
  if (g->lockstep) {
    // Fixed start values: the game may seed from the date or the tick count. The tick count only
    // moves forward, because the vblank thread already counts from the host clock.
    using rex::chrono::Clock;
    Clock::set_guest_system_time_base(129952512000000000ull);  // 2012-10-21 00:00 UTC
    Clock::SetManualGuestClock(std::max<uint64_t>(Clock::QueryGuestTickCount(),
                                                  5 * Clock::guest_tick_frequency()));
    if (REXCVAR_GET(harness_lockstep_stall_ms) > 0) {
      std::thread(WatchStalls, REXCVAR_GET(harness_lockstep_stall_ms)).detach();
    }
  }

  if (!script.empty() || !socket_path.empty()) {
    // Keyboard input would take the first controller slot and mix into the harness input.
    rex::cvar::SetFlagByName("mnk_mode", "false");
    auto owned = std::make_unique<HarnessDriver>();
    g->driver = owned.get();
    static_cast<rex::input::InputSystem*>(runtime->input_system())->AddDriver(std::move(owned));
  }
  if (!g->steps.empty()) {
    g->script_done = false;
    g->step_end = g->steps[0].frames;
    g->driver->Set(g->steps[0].pad);
  }

  rex::kernel::xboxkrnl::SetGuestFrameHook(OnGuestFrame);
  if (!socket_path.empty()) std::thread(Serve, socket_path).detach();
  REXLOG_INFO("Harness: running");
}

}  // namespace giantsrecomp::harness
