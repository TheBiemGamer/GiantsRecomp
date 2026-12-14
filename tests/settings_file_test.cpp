#include "game_ui/settings_file.h"

#include <cstdio>
#include <string>

using giantsrecomp::game_ui::WithSetting;

static int g_failures = 0;
#define CHECK_EQ(got, want)                                                                          \
  do {                                                                                               \
    const std::string g_ = (got), w_ = (want);                                                       \
    if (g_ != w_) {                                                                                  \
      std::fprintf(stderr, "FAIL %s:%d:\n--- got\n%s--- want\n%s---\n", __FILE__, __LINE__, g_.c_str(), \
                   w_.c_str());                                                                      \
      ++g_failures;                                                                                  \
    }                                                                                                \
  } while (0)

int main() {
  // A value is replaced in place; the comment after it and the other lines stay.
  CHECK_EQ(WithSetting("# fps\n[Graphics]\nframe_rate_limit = 60  # cap\nvsync = true\n", "Graphics",
                       "frame_rate_limit", "120"),
           "# fps\n[Graphics]\nframe_rate_limit = 120  # cap\nvsync = true\n");
  // A key that only starts like another is left alone.
  CHECK_EQ(WithSetting("[Graphics]\nvsync_mode = 1\n", "Graphics", "vsync", "false"),
           "[Graphics]\nvsync = false\nvsync_mode = 1\n");
  // Windows line ends and no spaces around '='.
  CHECK_EQ(WithSetting("[Game]\r\nskip_intro=false\r\n", "Game", "skip_intro", "true"),
           "[Game]\r\nskip_intro=true\r\n");
  // A missing key goes under its table, quoted or bare.
  CHECK_EQ(WithSetting("[\"Display\"]\nvsync = true\n", "Display", "fullscreen", "true"),
           "[\"Display\"]\nfullscreen = true\nvsync = true\n");
  CHECK_EQ(WithSetting("[Display]", "Display", "fullscreen", "true"), "[Display]\nfullscreen = true\n");
  // A missing table is added at the end; an empty file gets just the table.
  CHECK_EQ(WithSetting("a = 1", "Sound", "rumble_strength", "50"), "a = 1\n\n[\"Sound\"]\nrumble_strength = 50\n");
  CHECK_EQ(WithSetting("", "Sound", "rumble_strength", "50"), "[\"Sound\"]\nrumble_strength = 50\n");
  // A key with no value gets one.
  CHECK_EQ(WithSetting("[Game]\nlanguage =\n", "Game", "language", "\"en\""), "[Game]\nlanguage = \"en\"\n");
  // The cvar loader flattens tables, so the key is replaced in whatever table holds it.
  CHECK_EQ(WithSetting("[Other]\nbloom_strength = 1\n[Graphics]\n", "Graphics", "bloom_strength", "0.5"),
           "[Other]\nbloom_strength = 0.5\n[Graphics]\n");
  // A commented-out key is not a setting.
  CHECK_EQ(WithSetting("[Graphics]\n# vsync = true\n", "Graphics", "vsync", "false"),
           "[Graphics]\nvsync = false\n# vsync = true\n");
  // A quoted value with a space or '#' inside is replaced whole.
  CHECK_EQ(WithSetting("[Graphics]\ncolor_grade = \"my lut\"  # look\n", "Graphics", "color_grade", "\"x\""),
           "[Graphics]\ncolor_grade = \"x\"  # look\n");
  CHECK_EQ(WithSetting("[Graphics]\ncolor_grade = 'a #1'\n", "Graphics", "color_grade", "\"b\""),
           "[Graphics]\ncolor_grade = \"b\"\n");
  CHECK_EQ(WithSetting("[Graphics]\ncolor_grade = \"a \\\" b\"\n", "Graphics", "color_grade", "\"c\""),
           "[Graphics]\ncolor_grade = \"c\"\n");
  if (g_failures) std::fprintf(stderr, "%d failure(s)\n", g_failures);
  return g_failures ? 1 : 0;
}
