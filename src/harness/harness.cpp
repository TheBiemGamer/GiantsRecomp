#include "harness/harness.h"

#include <atomic>
#include <chrono>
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

#include <rex/cvar.h>
#include <rex/input/input_driver.h>
#include <rex/input/input_system.h>
#include <rex/logging.h>
#include <rex/runtime.h>
#include <rex/system/kernel_state.h>
#include <rex/ui/presenter.h>

REXCVAR_DEFINE_STRING(harness_script, "", "Harness",
                      "Scripted controller input, as steps of buttons:seconds separated by commas, "
                      "for example 'none:20,a:0.2,up+x:1.5'. Buttons are a b x y lb rb lt rt start "
                      "back dup ddown dleft dright, and up down left right for the left stick. "
                      "Replaces keyboard and mouse input while it runs.")
    .lifecycle(rex::cvar::Lifecycle::kInitOnly);
REXCVAR_DEFINE_STRING(harness_shots, "", "Harness",
                      "Frames to capture, as seconds:path.ppm pairs separated by commas.")
    .lifecycle(rex::cvar::Lifecycle::kInitOnly);
REXCVAR_DEFINE_STRING(harness_memdump, "", "Harness",
                      "Writes guest memory to files, as seconds:hex-start:hex-length:path entries "
                      "separated by commas.")
    .lifecycle(rex::cvar::Lifecycle::kInitOnly);
REXCVAR_DEFINE_DOUBLE(harness_exit, 0.0, "Harness",
                      "Quits the game this many seconds after the first frame. 0 keeps it running.")
    .lifecycle(rex::cvar::Lifecycle::kInitOnly);
REXCVAR_DEFINE_DOUBLE(harness_fps, 30.0, "Harness",
                      "Guest frames per harness second. Times count presented guest frames, so "
                      "runs repeat even when the host is slow.")
    .lifecycle(rex::cvar::Lifecycle::kInitOnly);

namespace giantsrecomp::harness {
namespace {

using rex::X_RESULT;
using rex::X_STATUS;
using rex::input::DeviceId;
using rex::input::DeviceInfo;

constexpr DeviceId kHarnessDevice = static_cast<DeviceId>(0x48524E53);

struct Pad {
  uint16_t buttons = 0;
  uint8_t left_trigger = 0;
  uint8_t right_trigger = 0;
  int16_t lx = 0;
  int16_t ly = 0;
};

struct Step {
  Pad pad;
  double seconds = 0;
};

struct Shot {
  double at = 0;
  std::string path;
};

struct MemDump {
  double at = 0;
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
  };
  for (const Named& b : kButtons) {
    if (name == b.name) {
      pad.buttons |= b.bits;
      return true;
    }
  }
  if (name == "lt") pad.left_trigger = 255;
  else if (name == "rt") pad.right_trigger = 255;
  else if (name == "up") pad.ly = 32767;
  else if (name == "down") pad.ly = -32767;
  else if (name == "left") pad.lx = -32767;
  else if (name == "right") pad.lx = 32767;
  else if (name != "none") return false;
  return true;
}

std::vector<Step> ParseScript(const std::string& text) {
  std::vector<Step> steps;
  for (const std::string& item : Split(text, ',')) {
    const size_t colon = item.rfind(':');
    if (colon == std::string::npos) {
      REXLOG_ERROR("Harness: script step '{}' has no ':seconds'", item);
      continue;
    }
    Step step;
    step.seconds = std::atof(item.c_str() + colon + 1);
    for (const std::string& name : Split(item.substr(0, colon), '+')) {
      if (!ParseButton(name, step.pad)) REXLOG_ERROR("Harness: unknown button '{}'", name);
    }
    steps.push_back(step);
  }
  return steps;
}

std::vector<Shot> ParseShots(const std::string& text) {
  std::vector<Shot> shots;
  for (const std::string& item : Split(text, ',')) {
    const size_t colon = item.find(':');
    if (colon == std::string::npos) continue;
    shots.push_back({std::atof(item.c_str()), item.substr(colon + 1)});
  }
  return shots;
}

std::vector<MemDump> ParseMemDumps(const std::string& text) {
  std::vector<MemDump> dumps;
  for (const std::string& item : Split(text, ',')) {
    const std::vector<std::string> f = Split(item, ':');
    if (f.size() != 4) {
      REXLOG_ERROR("Harness: memdump entry '{}' needs seconds:start:length:path", item);
      continue;
    }
    dumps.push_back({std::atof(f[0].c_str()), uint32_t(std::stoul(f[1], nullptr, 16)),
                     uint32_t(std::stoul(f[2], nullptr, 16)), f[3]});
  }
  return dumps;
}

// A virtual controller that plays back the script.
class ScriptDriver final : public rex::input::InputDriver {
 public:
  ScriptDriver() : InputDriver(nullptr, 0) {}

  void Set(const Pad& pad) {
    std::lock_guard lock(mutex_);
    if (std::memcmp(&pad, &pad_, sizeof(Pad)) != 0) ++packet_;
    pad_ = pad;
  }

  X_STATUS Setup() override { return X_STATUS_SUCCESS; }

  void EnumerateDevices(std::vector<DeviceInfo>& out) override {
    DeviceInfo info;
    info.id = kHarnessDevice;
    info.name = "Harness controller";
    info.synthetic = true;
    out.push_back(info);
  }

  X_RESULT GetDeviceState(DeviceId id, rex::input::X_INPUT_STATE* out) override {
    if (id != kHarnessDevice) return X_ERROR_DEVICE_NOT_CONNECTED;
    std::lock_guard lock(mutex_);
    std::memset(out, 0, sizeof(*out));
    out->packet_number = packet_;
    out->gamepad.buttons = pad_.buttons;
    out->gamepad.left_trigger = pad_.left_trigger;
    out->gamepad.right_trigger = pad_.right_trigger;
    out->gamepad.thumb_lx = pad_.lx;
    out->gamepad.thumb_ly = pad_.ly;
    return X_ERROR_SUCCESS;
  }

  X_RESULT GetDeviceCapabilities(DeviceId id, uint32_t, rex::input::X_INPUT_CAPABILITIES* out) override {
    if (id != kHarnessDevice) return X_ERROR_DEVICE_NOT_CONNECTED;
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
    return id == kHarnessDevice ? X_ERROR_SUCCESS : X_ERROR_DEVICE_NOT_CONNECTED;
  }

  X_RESULT GetDeviceKeystroke(DeviceId id, uint32_t, rex::input::X_INPUT_KEYSTROKE*) override {
    return id == kHarnessDevice ? X_ERROR_EMPTY : X_ERROR_DEVICE_NOT_CONNECTED;
  }

 private:
  std::mutex mutex_;
  Pad pad_;
  uint32_t packet_ = 1;
};

bool WritePpm(const rex::ui::RawImage& image, const std::string& path) {
  std::ofstream out(path, std::ios::binary);
  if (!out) return false;
  out << "P6\n" << image.width << " " << image.height << "\n255\n";
  std::vector<char> row(size_t(image.width) * 3);
  for (uint32_t y = 0; y < image.height; ++y) {
    const uint8_t* src = image.data.data() + y * image.stride;
    for (uint32_t x = 0; x < image.width; ++x) {
      std::memcpy(&row[x * 3], src + x * 4, 3);
    }
    out.write(row.data(), std::streamsize(row.size()));
  }
  return bool(out);
}

void WriteMemDump(const MemDump& dump) {
  const uint8_t* base = rex::system::kernel_state()->memory()->virtual_membase();
  std::ofstream out(dump.path, std::ios::binary);
  out.write(reinterpret_cast<const char*>(base + dump.start), dump.length);
  REXLOG_INFO("Harness: wrote {:#x} bytes from {:#x} to {}", dump.length, dump.start, dump.path);
}

void Run(rex::Runtime* runtime, ScriptDriver* driver, std::vector<Step> steps,
         std::vector<Shot> shots, std::vector<MemDump> dumps, double exit_at, double fps) {
  auto* graphics = runtime->graphics_system();
  size_t next_step = 0;
  double step_end = steps.empty() ? 0 : steps[0].seconds;
  if (driver && !steps.empty()) driver->Set(steps[0].pad);
  for (;;) {
    std::this_thread::sleep_for(std::chrono::milliseconds(2));
    const double t = double(graphics->guest_frame_count()) / fps;

    while (driver && next_step < steps.size() && t >= step_end) {
      if (++next_step < steps.size()) {
        step_end += steps[next_step].seconds;
        driver->Set(steps[next_step].pad);
      } else {
        driver->Set(Pad{});
        REXLOG_INFO("Harness: script finished at {:.2f}s", t);
      }
    }

    for (Shot& shot : shots) {
      if (shot.path.empty() || t < shot.at) continue;
      rex::ui::RawImage image;
      if (graphics->presenter() && graphics->presenter()->CaptureGuestOutput(image) &&
          WritePpm(image, shot.path)) {
        REXLOG_INFO("Harness: captured {} at {:.2f}s", shot.path, t);
      } else {
        REXLOG_ERROR("Harness: capture of {} failed", shot.path);
      }
      shot.path.clear();
    }

    for (MemDump& dump : dumps) {
      if (dump.path.empty() || t < dump.at) continue;
      WriteMemDump(dump);
      dump.path.clear();
    }

    if (exit_at > 0 && t >= exit_at) {
      REXLOG_INFO("Harness: exiting at {:.2f}s", t);
      rex::FlushLogging();
      std::_Exit(0);
    }
  }
}

}  // namespace

void Install(rex::Runtime* runtime) {
  const std::string script = REXCVAR_GET(harness_script);
  const std::string shots = REXCVAR_GET(harness_shots);
  const std::string dumps = REXCVAR_GET(harness_memdump);
  const double exit_at = REXCVAR_GET(harness_exit);
  if (script.empty() && shots.empty() && dumps.empty() && exit_at <= 0) return;

  ScriptDriver* driver = nullptr;
  if (!script.empty()) {
    // Keyboard input would take the first controller slot and mix into the script.
    rex::cvar::SetFlagByName("mnk_mode", "false");
    auto owned = std::make_unique<ScriptDriver>();
    driver = owned.get();
    static_cast<rex::input::InputSystem*>(runtime->input_system())->AddDriver(std::move(owned));
  }
  std::thread(Run, runtime, driver, ParseScript(script), ParseShots(shots), ParseMemDumps(dumps),
              exit_at, REXCVAR_GET(harness_fps))
      .detach();
  REXLOG_INFO("Harness: running");
}

}  // namespace giantsrecomp::harness
