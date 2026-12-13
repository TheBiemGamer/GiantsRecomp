#!/usr/bin/env python3
"""Adds a temporary trace of pad polls, rumble calls and frame swaps to the SDK sources.

Usage: input_trace_patch.py         (then build, run with INPUT1_TRACE=1, read "INPUT1" lines on stderr)
Undo with: git -C thirdparty/rexglue-sdk checkout -- src/kernel/xam/xam_input.cpp src/kernel/xboxkrnl/xboxkrnl_video.cpp
Never commit the patched SDK files.
"""
import sys, pathlib
root = pathlib.Path(__file__).resolve().parents[2] / "thirdparty/rexglue-sdk/src/kernel"
T = ('{ static const bool on = getenv("INPUT1_TRACE"); if (on) { timespec ts; clock_gettime(CLOCK_MONOTONIC, &ts); '
     'fprintf(stderr, "INPUT1 %s %lld tid=%ld a=%u b=%u\\n", KIND, (long long)ts.tv_sec * 1000000000LL + ts.tv_nsec, (long)gettid(), (unsigned)(A), (unsigned)(B)); } } /*INPUT1*/')
edits = [
 (root/"xam/xam_input.cpp", "  return is->GetState(actual_user_index, input_state);\n",
  "  " + T.replace("KIND", '"poll"').replace("(A)", "(actual_user_index)").replace("(B)", "(input_state ? 1 : 0)") + "\n  return is->GetState(actual_user_index, input_state);\n"),
 (root/"xam/xam_input.cpp", "  return is->SetState(actual_user_index, vibration);\n",
  "  " + T.replace("KIND", '"rumble"').replace("(A)", "(uint16_t(vibration->left_motor_speed))").replace("(B)", "(uint16_t(vibration->right_motor_speed))") + "\n  return is->SetState(actual_user_index, vibration);\n"),
 (root/"xboxkrnl/xboxkrnl_video.cpp", "  if (auto hook = guest_frame_hook.load(std::memory_order_acquire)) hook();\n}\n",
  "  " + T.replace("KIND", '"swap"').replace("(A)", "(0)").replace("(B)", "(0)") + "\n  if (auto hook = guest_frame_hook.load(std::memory_order_acquire)) hook();\n}\n"),
]
for path, old, new in edits:
    s = path.read_text()
    if new not in s:
        assert s.count(old) == 1, (path, old)
        s = s.replace(old, new)
        if "#include <ctime>" not in s:
            s = "#include <ctime>\n#include <cstdio>\n#include <cstdlib>\n#include <unistd.h>\n" + s
    path.write_text(s)
print("ok")
