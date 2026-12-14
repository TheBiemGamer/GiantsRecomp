// Puts our settings into the game's Settings tiles (General, Audio, Controls) and a Graphics tile of
// our own. Our rows are clones of the game's General page rows, so they look, sound and change
// (left/right) like the game's. Values go to the cvars and giantsrecomp.toml.

#include <cmath>
#include <cstdint>
#include <cstdlib>
#include <cstring>
#include <iterator>
#include <algorithm>
#include <map>
#include <set>
#include <span>
#include <string>
#include <unordered_map>
#include <vector>

#include <rex/cvar.h>
#include <rex/hook.h>
#include <rex/logging.h>
#include <rex/memory/utils.h>
#include <rex/ppc/context.h>

#include "game_ui/game_ui.h"
#include "game_ui/portal_picker.h"
#include "game_ui/script_menu.h"
#include "game_ui/settings_file.h"

namespace giantsrecomp::game_ui {
namespace {

constexpr uint32_t kCurrentMacro = 0x826AE584;  // OpUseMacro stores the macro it enters here

struct Choice {
  const char16_t* text;
  const char* value;
};
constexpr Choice kOnOff[] = {{u"No", "false"}, {u"Yes", "true"}};  // shown with the game's own No/Yes
constexpr Choice kScale[] = {{u"1x", "1"}, {u"2x", "2"}, {u"3x", "3"}, {u"4x", "4"}};
constexpr Choice kFps[] = {{u"30", "0"},    {u"60", "60"},   {u"120", "120"},
                           {u"144", "144"}, {u"165", "165"}, {u"240", "240"}, {u"Off", "1000"}};  // 1000 never caps
constexpr Choice kAniso[] = {{u"Game", "-1"}, {u"Off", "0"}, {u"2x", "2"},
                             {u"4x", "3"},    {u"8x", "4"},  {u"16x", "5"}};
constexpr Choice kBloom[] = {{u"Off", "0"}, {u"0.5", "0.5"}, {u"1.0", "1"}, {u"1.5", "1.5"},
                             {u"2.0", "2"}, {u"2.5", "2.5"}, {u"3.0", "3"}};
constexpr Choice kButtonIcons[] = {{u"Auto", "auto"}, {u"Xbox", "xbox"}, {u"PlayStation", "playstation"},
                                   {u"Nintendo", "nintendo"}};
constexpr Choice kScene[] = {{u"Native", "native"}, {u"Console", "console"}};
constexpr Choice kColour[] = {{u"Off", "off"},   {u"Vivid", "vivid"},  {u"Warm", "warm"},
                              {u"Cool", "cool"}, {u"Custom", "custom"}};
constexpr Choice kSkipButton[] = {{u"Off", "off"}, {u"Start", "start"}, {u"A", "a"}, {u"Both", "start_or_a"}};
constexpr Choice kWindowSize[] = {{u"Auto", ""},
                                  {u"720p", "1280x720"},
                                  {u"1080p", "1920x1080"},
                                  {u"1440p", "2560x1440"},
                                  {u"4K", "3840x2160"}};
constexpr Choice kPercent[] = {{u"Off", "0"}, {u"25%", "25"}, {u"50%", "50"}, {u"75%", "75"}, {u"100%", "100"}};
// Three letters at most, so the value box stays narrow next to the long label.
constexpr Choice kVolume[] = {{u"Off", "0"}, {u"25", "0.25"}, {u"50", "0.5"}, {u"75", "0.75"}, {u"100", "1"}};
constexpr Choice kDeadzone[] = {{u"0%", "0"},     {u"5%", "0.05"},  {u"10%", "0.1"}, {u"15%", "0.15"},
                                {u"20%", "0.2"},  {u"25%", "0.25"}, {u"30%", "0.3"}};
constexpr Choice kSurround[] = {{u"Auto", "auto"}, {u"Off", "stereo"}};
constexpr Choice kPortalMode[] = {{u"Both", "hybrid"}, {u"Virtual", "software"}, {u"Real", "usb"}, {u"Off", "none"}};
constexpr Choice kPortalSound[] = {{u"On", "auto"}, {u"Off", "off"}};
// Each language in its own name; the game's font has these letters for its own languages.
constexpr Choice kLanguage[] = {{u"English", "english"},    {u"Fran\u00e7ais", "french"},
                                {u"Deutsch", "german"},     {u"Italiano", "italian"},
                                {u"Espa\u00f1ol", "spanish"}, {u"Latino", "spanish_latam"},
                                {u"Portugu\u00eas", "portuguese"}, {u"Nederlands", "dutch"},
                                {u"Svenska", "swedish"},    {u"Norsk", "norwegian"},
                                {u"Dansk", "danish"},       {u"Suomi", "finnish"}};

// The four tiles of the game's Settings page. General and Audio pages start with the game's own rows.
enum class Group { kGeneral, kAudio, kControls, kGraphics };
constexpr size_t kGroups = 4;

struct Setting {
  Group group;
  const char16_t* label;
  const char* cvar;  // kButtonLayout stands for the 14 pad_bind_* cvars
  std::span<const Choice> choices;
  bool restart;  // saved now, used after a restart; the cvar keeps its value until then
};
constexpr const char* kButtonLayout = "button_layout";
constexpr Choice kLayout[] = {{u"Standard", "standard"}, {u"Swap A-B", "swap"}, {u"Custom", "custom"}};
// Full screen is a restart setting: its live change would resize the window from the guest thread.
const Setting kSettings[] = {
    {Group::kGeneral, u"Language (restart)", "language", kLanguage, true},
    {Group::kGeneral, u"Skip intro movies", "skip_intro", kOnOff, false},
    {Group::kGeneral, u"Skip opening movie", "skip_opening_movie", kOnOff, false},
    {Group::kGeneral, u"Faster startup", "fast_boot", kOnOff, false},
    {Group::kGeneral, u"Nightmare from start", "nightmare_from_start", kOnOff, false},
    {Group::kGeneral, u"Fix speed at high FPS", "game_step_floor_fix", kOnOff, false},
    {Group::kGeneral, u"Fix motion at high FPS", "frame_rate_motion_fix", kOnOff, false},
    {Group::kAudio, u"Surround (restart)", "audio_channels", kSurround, true},
    {Group::kAudio, u"Portal (restart)", "portal_mode", kPortalMode, true},
    {Group::kAudio, u"Portal sound (restart)", "portal_audio", kPortalSound, true},
    {Group::kAudio, u"Portal volume (restart)", "portal_speaker_volume", kVolume, true},
    {Group::kControls, u"Button layout", kButtonLayout, kLayout, false},
    {Group::kControls, u"Rumble", "rumble_strength", kPercent, false},
    {Group::kControls, u"Stick deadzone", "stick_deadzone", kDeadzone, false},
    {Group::kControls, u"Button icons", "button_prompts", kButtonIcons, false},
    {Group::kControls, u"Movie skip button", "movie_skip_button", kSkipButton, false},
    {Group::kControls, u"A skips story movies", "movie_skip_with_a", kOnOff, false},
    {Group::kControls, u"Skip any cutscene", "cutscene_skip_always", kOnOff, false},
    {Group::kControls, u"Keyboard as controller", "mnk_mode", kOnOff, false},
    {Group::kGraphics, u"Render scale (restart)", "resolution_scale", kScale, true},
    {Group::kGraphics, u"3D res. (restart)", "scene_resolution", kScene, true},
    {Group::kGraphics, u"FPS limit (restart)", "frame_rate_limit", kFps, true},
    {Group::kGraphics, u"Window size (restart)", "resolution", kWindowSize, true},
    {Group::kGraphics, u"Full screen (restart)", "fullscreen", kOnOff, true},
    {Group::kGraphics, u"VSync", "vsync", kOnOff, false},
    {Group::kGraphics, u"Fit picture to window", "present_use_actual_aspect", kOnOff, false},
    {Group::kGraphics, u"Show performance", "perf_overlay", kOnOff, false},
    {Group::kGraphics, u"Filtering (restart)", "anisotropic_override", kAniso, true},
    {Group::kGraphics, u"Glow strength", "bloom_strength", kBloom, false},
    {Group::kGraphics, u"Wide view", "ultrawide_fov", kOnOff, false},
    {Group::kGraphics, u"Wide HUD", "ultrawide_hud", kOnOff, false},
    {Group::kGraphics, u"Colour", "color_grade", kColour, false},
};

// pad_bind_<name> for each controller button, in kPadButton order.
constexpr const char* kPads[] = {"a", "b", "x", "y", "lb", "rb", "back", "start", "ls", "rs", "up", "down", "left", "right"};
std::string PadSwapped(std::string_view pad) { return pad == "a" ? "b" : pad == "b" ? "a" : std::string(pad); }
std::string PadBind(std::string_view pad) { return rex::cvar::GetFlagByName("pad_bind_" + std::string(pad)); }

std::string ButtonLayout() {
  bool standard = true, swap = true;
  for (const char* p : kPads) {
    const std::string v = PadBind(p);
    standard &= v == p;
    swap &= v == PadSwapped(p);
  }
  return standard ? "standard" : swap ? "swap" : "custom";
}

// Custom is offered only when the config file holds another mapping; picking it again restores that mapping.
std::map<std::string, std::string> g_custom_binds;

std::span<const Choice> Choices(const Setting& s) {
  if (s.cvar != std::string_view(kButtonLayout)) return s.choices;
  return g_custom_binds.empty() ? s.choices.first(2) : s.choices;
}

// A row shows a setting, one of the game's own items, or a link to another page.
struct Row {
  int setting = -1;
  uint32_t game_item = 0;
  uint32_t link_label = 0, link_target = 0;  // link text, and the title object of the page it opens
};
// A group longer than a page goes on over pages of the same title with "1/2" added; up or down past
// the end of a page opens the next one in place, so B always goes back to the Settings tiles.
struct Page {
  Group group;
  size_t part, parts;
  std::vector<Row> rows;
  uint32_t def = 0;
};
constexpr size_t kMaxRows = 5, kMaxParts = 4;

// Rows of the General page in the pause menu: 49 high, 8 apart. The title screen's page has one
// taller row, so our pages use these sizes in both menus. Four rows from the game's first row
// position run into the prompt bar, so ours start higher, and a fifth row starts one row higher.
constexpr uint32_t kWideValueArea = 130;
constexpr float kRowHeight = 49.0f, kRowStep = 57.0f, kFirstRow = -8.0f;
// Wider than the General page's 400, so a long label and a long value such as "Nederlands" both fit.
constexpr uint32_t kBarWidth = 460;
constexpr uint32_t kBarSize = (kBarWidth * 16) << 16 | 49u * 16;  // 2D size, 12.4 fixed point per axis

std::filesystem::path g_config_path;
bool g_installed = false;
uint32_t g_heads[kGroups][kMaxParts] = {};  // title objects of our pages; Open Menu finds a page by its title
uint32_t g_graphics_label = 0, g_controller_label = 0;
std::vector<Page> g_pages;  // this visit's pages
uint32_t g_last_menu = 0;   // the menu def shown when the page flags were last set
uint32_t g_labels[std::size(kSettings)] = {};
std::map<const char16_t*, uint32_t> g_choice_texts;
std::map<std::string, std::string> g_pending;  // restart settings changed this session
uint32_t g_item_info = 0;  // our item's Menu Item Info after a left/right, until the value is read

uint32_t TitleString(uint32_t obj) { return Target(Member(obj, "title")); }

enum class Action { kOther, kAccept, kDpad, kBack };

std::string VarName(uint32_t obj) {
  std::string s = Name(obj);
  return s.rfind("create variable", 0) == 0 ? CStr(U32(obj + 0x1C)) : s;
}

std::string LastInStack(uint32_t stack) {
  const uint32_t n = U32(stack + 0xC), arr = U32(stack + 0x14);
  return n && n < 64 ? VarName(U32(arr + 4 * (n - 1))) : std::string();
}

// A use-macro op is classified by the macro set it reads: the item's accept macros, a dpad
// override's macros or the page's back actions (UI1 report, section 3).
Action Classify(uint32_t op) {
  static std::unordered_map<uint32_t, Action> cache;
  auto it = cache.find(op);
  if (it != cache.end()) return it->second;
  Action a = Action::kOther;
  const uint32_t stack = U32(op + 0x1C), n = U32(stack + 0xC), arr = U32(stack + 0x14);
  if (n && n < 64) {
    const uint32_t first = U32(arr);
    const std::string last =
        Name(first).rfind("for each", 0) == 0 ? LastInStack(U32(first + 0x20)) : LastInStack(stack);
    a = last == "button action macros" ? Action::kAccept
        : last == "action macros"      ? Action::kDpad
        : last == "back actions"       ? Action::kBack
                                       : Action::kOther;
  }
  return cache[op] = a;
}

// Index of the first set entry that is a structure with the given member, or -1.
int FindWithMember(uint32_t set, const char* member) {
  for (uint32_t i = 0; i < SetCount(set); ++i) {
    if (Member(SetAt(set, i), member)) return int(i);
  }
  return -1;
}

uint32_t WithMember(uint32_t set, const char* member) {
  const int i = FindWithMember(set, member);
  return i < 0 ? 0 : SetAt(set, i);
}

// Set entry whose title StringInfo has this key, or 0.
uint32_t ByTitle(uint32_t set, std::string_view key) {
  for (uint32_t i = 0; i < SetCount(set); ++i) {
    if (Name(TitleString(SetAt(set, i))) == key) return SetAt(set, i);
  }
  return 0;
}

uint32_t ByTitleString(uint32_t set, uint32_t title) {
  for (uint32_t i = 0; i < SetCount(set); ++i) {
    if (title && TitleString(SetAt(set, i)) == title) return SetAt(set, i);
  }
  return 0;
}

int FindEntry(uint32_t set, uint32_t obj) {
  for (uint32_t i = 0; i < SetCount(set); ++i) {
    if (SetAt(set, i) == obj) return int(i);
  }
  return -1;
}

void SetEntry(uint32_t set, int index, uint32_t obj) { W32(U32(U32(set + 0x18) + 0x14) + 4 * index, obj); }

void SetF32(uint32_t value_info, float f) {
  uint32_t bits;
  std::memcpy(&bits, &f, 4);
  W32(value_info + 0x20, bits);
}

// A clone's sets hold their own reference on each entry (measured: 1 -> 2), so entries are released.
void Clear(GuestCalls& g, uint32_t set) {
  for (uint32_t n = SetCount(set); n > 0; --n) g.RemoveAt(set, n - 1);
}

// Swaps a shared set entry for our own clone of it, so changes stay on our copy.
uint32_t OwnEntry(GuestCalls& g, uint32_t set, const char* member) {
  const int i = FindWithMember(set, member);
  if (i < 0) return 0;
  const uint32_t old = SetAt(set, i), own = g.Clone(old);
  if (!own) return 0;
  SetEntry(set, i, own);  // the set takes over our reference to the clone
  g.Release(old);
  return own;
}

// Our own StringInfo with a fixed text, kept for the whole run.
uint32_t OwnString(GuestCalls& g, uint32_t like, const char16_t* text) {
  const uint32_t s = g.Clone(like);
  if (!s || U32(s) != kVtStringInfo) return 0;
  SetStringText(s, text);
  return s;
}

int SettingIndex(uint32_t item_def) {
  const uint32_t title = TitleString(item_def);
  for (size_t i = 0; i < std::size(kSettings); ++i) {
    if (title && g_labels[i] == title) return int(i);
  }
  return -1;
}

bool IsOnOff(const Setting& s) { return s.choices.data() == kOnOff; }

// The template's value box (its "option display area", 90) holds three letters; the game squeezes longer values.
bool HasLongChoice(const Setting& s) {
  for (const Choice& c : Choices(s)) {
    if (std::char_traits<char16_t>::length(c.text) > 3) return true;
  }
  return false;
}

std::string CurrentValue(const Setting& s) {
  if (s.cvar == std::string_view(kButtonLayout)) return ButtonLayout();
  auto it = g_pending.find(s.cvar);
  return it != g_pending.end() ? it->second : rex::cvar::GetFlagByName(s.cvar);
}

// The choice that matches the current value; numbers match by value, so "1.000000" is "1".
size_t CurrentChoice(const Setting& s) {
  const std::string v = CurrentValue(s);
  const std::span<const Choice> choices = Choices(s);
  char* end = nullptr;
  const double num = std::strtod(v.c_str(), &end);
  const bool is_num = end != v.c_str() && *end == '\0';
  size_t best = 0;
  double best_d = 1e300;
  for (size_t i = 0; i < choices.size(); ++i) {
    if (v == choices[i].value) return i;
    if (is_num) {
      const double d = std::fabs(std::strtod(choices[i].value, nullptr) - num);
      if (d < best_d) best_d = d, best = i;
    }
  }
  return best;
}

void SetBarSize(uint32_t item, uint32_t size, float width) {
  W32(Member(item, "button size") + 0x18, size);
  SetF32(Member(WithMember(Member(item, "extra def data"), "grid x size"), "grid x size"), width);
}

// "Menu - Open Menu" shows the page def whose title is the object in the item's "open menu" desc.
void PointAt(GuestCalls& g, uint32_t item, uint32_t target) {
  const uint32_t open = OwnEntry(g, Member(item, "extra def data"), "open menu");
  g.SetRef(Member(open, "open menu"), target);
}

// A plain button that opens a page, made from a Settings tile without its picture (the title
// screen's General page has no plain button to copy).
uint32_t NewLink(GuestCalls& g, uint32_t tile, uint32_t label, uint32_t target) {
  const uint32_t item = g.Clone(tile);
  if (!item) return 0;
  g.SetRef(Member(item, "title"), label);
  PointAt(g, item, target);
  const uint32_t extra = Member(item, "extra def data");
  OwnEntry(g, extra, "grid x size");
  const uint32_t look = OwnEntry(g, extra, "image sprite");
  W32(Member(item, "image") + 0x1C, 0);
  W32(Member(look, "image sprite") + 0x1C, 0);
  W32(Member(look, "flags") + 0x20, 0x04001440);  // the General page buttons' flags
  SetF32(Member(WithMember(extra, "grid x position"), "grid x position"), 0.0f);
  SetBarSize(item, kBarSize, float(kBarWidth));
  return item;
}

// One of the game's own rows on our page: a copy, so its size can change.
uint32_t OwnGameItem(GuestCalls& g, uint32_t game_item) {
  const uint32_t item = g.Clone(game_item);
  if (!item) return 0;
  OwnEntry(g, Member(item, "extra def data"), "grid x size");
  SetBarSize(item, kBarSize, float(kBarWidth));
  return item;
}

// A left/right item for one setting, made from the General page's Visiting Nicknames toggle.
uint32_t NewChoiceItem(GuestCalls& g, uint32_t like, size_t index) {
  const Setting& s = kSettings[index];
  const uint32_t item = g.Clone(like);
  if (!item) return 0;
  uint32_t& label = g_labels[index];
  if (!label) label = OwnString(g, TitleString(like), s.label);
  g.SetRef(Member(item, "title"), label);
  const uint32_t extra = Member(item, "extra def data");
  OwnEntry(g, extra, "grid x size");
  const uint32_t desc = OwnEntry(g, extra, "toggled to option");
  if (!desc) return item;
  // The template's toggle action changes its own game flag; our value is read back instead.
  Clear(g, Member(desc, "toggle action macros"));
  if (HasLongChoice(s)) W32(Member(desc, "option display area") + 0x20, kWideValueArea);
  const uint32_t options = Member(desc, "options");  // {string, set val to}; No = 0, Yes = 1
  const std::span<const Choice> choices = Choices(s);
  if (!IsOnOff(s)) {
    const uint32_t first = SetAt(options, 0);
    uint32_t built[16] = {};
    for (size_t i = 0; i < choices.size() && i < std::size(built); ++i) built[i] = g.Clone(first);
    Clear(g, options);
    for (size_t i = 0; i < choices.size() && i < std::size(built); ++i) {
      if (!built[i]) continue;
      uint32_t& text = g_choice_texts[choices[i].text];
      if (!text) text = OwnString(g, Target(Member(built[i], "string")), choices[i].text);
      g.SetRef(Member(built[i], "string"), text);
      W32(Member(built[i], "set val to") + 0x20, uint32_t(i));
      g.Append(options, built[i]);
      g.Release(built[i]);
    }
  }
  g.SetRef(Member(desc, "toggled to option"), SetAt(options, uint32_t(CurrentChoice(s))));
  SetBarSize(item, kBarSize, float(kBarWidth));
  return item;
}

// "Menu Layout - Image Grid Layout" places items by the rows of the page's image grid desc; each
// row holds one item at `y`. Rows are clones of `like`.
uint32_t NewRow(GuestCalls& g, uint32_t like, uint32_t item, float y, float height) {
  const uint32_t row = g.Clone(like);
  if (!row) return 0;
  const uint32_t items = Member(row, "items");
  Clear(g, items);
  g.Append(items, item);
  SetF32(Member(row, "row y offset"), y);
  SetF32(Member(row, "row total height"), height);
  return row;
}

// What our pages are made of, all taken from the game's Settings, General and Audio pages.
struct Parts {
  uint32_t defs, general, audio, controls;  // page defs
  uint32_t toggle;                          // the General page's Visiting Nicknames item
  uint32_t template_row;                    // a grid row of the General page
  uint32_t tile;                            // the General tile, for links
  uint32_t open_macro;                      // "Menu - Open Menu"
};

// Up (dir 0) or down (dir 2) on this row opens `target` through the game's Open Menu, as a link's
// A does; the row's own left/right overrides stay.
void AddFlip(GuestCalls& g, const Parts& p, uint32_t item, uint32_t dir, uint32_t target) {
  const uint32_t extra = Member(item, "extra def data");
  if (FindWithMember(extra, "open menu") >= 0) return;  // a link: its open menu is for A
  const uint32_t over = g.Clone(SetAt(Member(p.toggle, "dpad action overrides"), 0));
  const uint32_t open = g.Clone(WithMember(Member(p.tile, "extra def data"), "open menu"));
  if (!over || !open) return;
  W32(Member(over, "dir") + 0x20, dir);
  const uint32_t macros = Member(over, "action macros");
  Clear(g, macros);
  g.Append(macros, p.open_macro);
  g.Append(Member(item, "dpad action overrides"), over);
  g.Release(over);
  g.SetRef(Member(open, "open menu"), target);
  g.Append(extra, open);
  g.Release(open);
}

// One of our pages: a clone of the game's General page (the Audio page for Audio, so B still keeps
// volume changes) with our title, items and grid rows.
void BuildPage(GuestCalls& g, const Parts& p, Page& pg) {
  const uint32_t page = g.Clone(pg.group == Group::kAudio ? p.audio : p.general);
  if (!page) return;
  g.SetRef(Member(page, "title"), g_heads[size_t(pg.group)][pg.part]);
  const uint32_t grid = OwnEntry(g, Member(page, "extra def data"), "rows");
  const uint32_t rows = Member(grid, "rows"), options = Member(page, "menu options");
  W32(Member(grid, "was finalized") + 0x20, 0);
  SetF32(Member(grid, "row base height"), kRowHeight);
  Clear(g, rows);
  Clear(g, options);
  const size_t count = pg.rows.size();
  const float first = kFirstRow - kRowStep * float(count > 4 ? count - 4 : 0);
  for (size_t i = 0; i < count; ++i) {
    const Row& r = pg.rows[i];
    const uint32_t item = r.setting >= 0 ? NewChoiceItem(g, p.toggle, size_t(r.setting))
                          : r.game_item  ? OwnGameItem(g, r.game_item)
                                         : NewLink(g, p.tile, r.link_label, r.link_target);
    if (!item) continue;
    if (i == 0 && pg.part > 0) AddFlip(g, p, item, 0, g_heads[size_t(pg.group)][pg.part - 1]);
    if (i == count - 1 && pg.part + 1 < pg.parts) AddFlip(g, p, item, 2, g_heads[size_t(pg.group)][pg.part + 1]);
    const uint32_t row = NewRow(g, p.template_row, item, first + kRowStep * SetCount(options), kRowHeight);
    if (row) {
      g.Append(rows, row);
      g.Release(row);
      g.Append(options, item);
    }
    g.Release(item);
  }
  g.SetRef(Member(page, "default menu option"), SetAt(options, 0));
  g.Append(p.defs, page);
  g.Release(page);
  pg.def = page;
  REXLOG_INFO("game_ui: built page {}/{} of group {} ({:08X}, {} items)", pg.part + 1, pg.parts, int(pg.group), page,
              SetCount(options));
}

// Splits a group's rows over as few pages as fit, with the same number of rows on each (one more on the first ones).
void AddGroup(Group group, std::vector<Row> rows) {
  const size_t n = rows.size(), parts = std::min(kMaxParts, (n + kMaxRows - 1) / kMaxRows);
  if (!n) return;
  size_t at = 0;
  for (size_t part = 0; part < parts; ++part) {
    const size_t take = n / parts + (part < n % parts ? 1 : 0);
    g_pages.push_back({group, part, parts, std::vector<Row>(rows.begin() + at, rows.begin() + at + take)});
    at += take;
  }
}

const char16_t* Intern(std::u16string text) {
  static std::set<std::u16string> texts;  // SetStringText keeps a buffer per pointer
  return texts.insert(std::move(text)).first->c_str();
}

bool IsOurPage(uint32_t def) {
  const uint32_t title = TitleString(def);
  for (const auto& group : g_heads) {
    for (uint32_t h : group) {
      if (title && h == title) return true;
    }
  }
  return false;
}

uint32_t FindSprite(std::string_view name) {
  static uint32_t cached = 0;
  if (cached && U32(cached) == kVtSprite && Name(cached) == name) return cached;
  return cached = FindNamed(kVtSprite, name);
}

// The Settings page's tiles become a 2x2 grid: General shrinks to the size of Audio, and our
// Graphics tile (a clone of Controls with another picture) goes below it. The grid sorts by
// columns: a "row" is a column, its y offset the column's centre and its height the column's width.
bool LayOutTiles(GuestCalls& g, uint32_t settings_page) {
  const uint32_t options = Member(settings_page, "menu options");
  const uint32_t general = ByTitle(options, "Options_Item_General"), audio = ByTitle(options, "Options_AV_Controls");
  const uint32_t controls = ByTitle(options, "Options_Controller_TitleButton");
  const uint32_t grid = WithMember(Member(settings_page, "extra def data"), "rows");
  const uint32_t columns = Member(grid, "rows");
  if (!general || !audio || !controls || SetCount(columns) < 2) return false;
  auto pos = [](uint32_t item) {
    return Member(WithMember(Member(item, "extra def data"), "grid x position"), "grid x position");
  };
  auto f32 = [](uint32_t value_info) {
    float f;
    const uint32_t bits = U32(value_info + 0x20);
    std::memcpy(&f, &bits, 4);
    return f;
  };
  const uint32_t tile = g.Clone(controls);
  if (!tile) return false;
  g.SetRef(Member(tile, "title"), g_graphics_label);
  const uint32_t extra = Member(tile, "extra def data");
  OwnEntry(g, extra, "grid x position");
  const uint32_t look = OwnEntry(g, extra, "image sprite");
  // The Collection menu's Movies picture: a film reel, the game's closest picture to graphics.
  if (const uint32_t sprite = FindSprite("UI_CollectionMenu_Image_(5)_Movies")) {
    g.SetRef(Member(tile, "image"), sprite);
    g.SetRef(Member(look, "image sprite"), sprite);
  }
  W32(Member(general, "button size") + 0x18, U32(Member(audio, "button size") + 0x18));
  SetF32(pos(general), f32(pos(audio)));
  const uint32_t first = SetAt(columns, 0), second = SetAt(columns, 1);
  const float width = f32(Member(second, "row total height")), gap = f32(Member(grid, "item padding"));
  SetF32(Member(first, "row total height"), width);
  SetF32(Member(first, "row y offset"), f32(Member(second, "row y offset")) - width - (gap > 0 ? gap : 8.0f));
  W32(Member(grid, "was finalized") + 0x20, 0);
  g.Append(Member(first, "items"), tile);
  g.Append(options, tile);
  g.Release(tile);
  return true;
}

void Rebuild(GuestCalls& g, const Parts& p, uint32_t settings_page) {
  const uint32_t tiles = Member(settings_page, "menu options");
  const uint32_t tile_of[kGroups] = {ByTitle(tiles, "Options_Item_General"), ByTitle(tiles, "Options_AV_Controls"),
                                     ByTitle(tiles, "Options_Controller_TitleButton"), 0};
  if (!LayOutTiles(g, settings_page)) return;
  for (uint32_t i = SetCount(p.defs); i > 0; --i) {
    if (IsOurPage(SetAt(p.defs, i - 1))) g.RemoveAt(p.defs, i - 1);
  }
  std::vector<Row> rows[kGroups];
  for (uint32_t i = 0; i < SetCount(Member(p.general, "menu options")); ++i) {
    rows[size_t(Group::kGeneral)].push_back({-1, SetAt(Member(p.general, "menu options"), i)});
  }
  for (uint32_t i = 0; i < SetCount(Member(p.audio, "menu options")); ++i) {
    rows[size_t(Group::kAudio)].push_back({-1, SetAt(Member(p.audio, "menu options"), i)});
  }
  for (size_t i = 0; i < std::size(kSettings); ++i) rows[size_t(kSettings[i].group)].push_back({int(i)});
  // The game's Controls page is a picture of the controller with no rows; it stays one link away.
  rows[size_t(Group::kControls)].push_back({-1, 0, g_controller_label, TitleString(p.controls)});
  g_pages.clear();
  g_last_menu = 0;
  g_custom_binds.clear();
  if (ButtonLayout() == "custom") {
    for (const char* pad : kPads) g_custom_binds[pad] = PadBind(pad);
  }
  for (size_t gi = 0; gi < kGroups; ++gi) AddGroup(Group(gi), std::move(rows[gi]));
  for (Page& pg : g_pages) {
    const size_t gi = size_t(pg.group);
    std::u16string text = gi == size_t(Group::kGraphics) ? u"Graphics" : StringText(TitleString(tile_of[gi]));
    if (pg.parts > 1) text += u" " + std::u16string(1, char16_t(u'1' + pg.part)) + u"/" + char16_t(u'0' + pg.parts);
    SetStringText(g_heads[gi][pg.part], Intern(text));
    BuildPage(g, p, pg);
  }
  for (size_t gi = 0; gi < kGroups; ++gi) {
    if (tile_of[gi]) PointAt(g, tile_of[gi], g_heads[gi][0]);
  }
  PointAt(g, ByTitleString(tiles, g_graphics_label), g_heads[size_t(Group::kGraphics)][0]);
  // Every item def of ours holds its label; a count that stays flat over visits means no leak.
  const uint32_t sprite = U32(Member(ByTitleString(tiles, g_graphics_label), "image") + 0x1C);
  REXLOG_INFO("game_ui: settings tiles on {:08X}, {} pages (first label held {} times, Graphics picture {:08X} {} times)",
              settings_page, g_pages.size(), g_labels[0] ? U32(g_labels[0] + 4) & 0x3FFFFF : 0, sprite,
              sprite ? U32(sprite + 4) & 0x3FFFFF : 0);
}

// A page of a group opens the next one in place: only a page opened from the Settings tiles stacks
// the old menu, so B goes back up one level. Going up shows the last row of the page above.
void SetPageFlags(GuestCalls& g, uint32_t root, uint32_t defs) {
  const uint32_t menu = Target(Member(Target(Member(root, "current menu")), "menu def"));
  if (menu == g_last_menu) return;
  g_last_menu = menu;
  const Page* cur = nullptr;
  for (const Page& pg : g_pages) {
    if (pg.def == menu) cur = &pg;
  }
  for (const Page& pg : g_pages) {
    if (!pg.def || FindEntry(defs, pg.def) < 0) continue;
    W32(Member(pg.def, "stacks old menu") + 0x20, cur ? 0 : 1);
    const uint32_t options = Member(pg.def, "menu options");
    const bool above = cur && cur->group == pg.group && pg.part < cur->part;
    g.SetRef(Member(pg.def, "default menu option"), SetAt(options, above ? SetCount(options) - 1 : 0));
  }
}

void Update(GuestCalls& g, uint32_t root) {
  Parts p = {};
  p.defs = Member(root, "menu page definitions");
  const uint32_t settings_page = ByTitle(p.defs, "Options_PlayMenu_Title");
  for (uint32_t i = 0; i < SetCount(p.defs); ++i) {
    const uint32_t def = SetAt(p.defs, i);
    if (Name(TitleString(def)) == "Options_Item_General" && !IsOurPage(def)) p.general = def;
  }
  p.audio = ByTitle(p.defs, "Options_AV_Controls");
  p.controls = ByTitle(p.defs, "Options_Controller_TitleButton");
  if (!settings_page || !p.general || !p.audio || !p.controls) return;
  if (!g_graphics_label) {
    // Labels are cloned from a key no page has ("Loading_Text"); headings from the General title.
    const uint32_t key = SetAt(Member(settings_page, "exclude from stacks"), 0);
    g_graphics_label = OwnString(g, key, u"Graphics");
    g_controller_label = OwnString(g, key, u"Show controller");
    for (auto& group : g_heads) {
      for (uint32_t& h : group) h = OwnString(g, TitleString(p.general), u"");
    }
    if (!g_graphics_label || !g_controller_label) return;
  }
  // A new Settings page is a new visit: our pages from the last one show old values.
  if (!ByTitleString(Member(settings_page, "menu options"), g_graphics_label)) {
    p.toggle = ByTitle(Member(p.general, "menu options"), "Options_General_ShowForeign");
    p.template_row = SetAt(Member(WithMember(Member(p.general, "extra def data"), "rows"), "rows"), 0);
    p.tile = ByTitle(Member(settings_page, "menu options"), "Options_Item_General");
    p.open_macro = SetAt(Member(p.tile, "button action macros"), 0);
    if (!p.toggle || !p.template_row || !p.tile || Name(p.open_macro) != "Menu - Open Menu") {
      REXLOG_WARN("game_ui: Settings pages {:08X} lack the items our pages are made from", settings_page);
      return;
    }
    Rebuild(g, p, settings_page);
  }
  SetPageFlags(g, root, p.defs);
}

// The shown option, from the item's Menu Item Info: extra data / toggle info / cur option.
int ShownChoice(uint32_t info) {
  const uint32_t option = Path(WithMember(Member(info, "extra data"), "cur option"), {"cur option", "option"});
  const uint32_t val = Member(option, "set val to");
  return val ? int(U32(val + 0x20)) : -1;
}

void ReadChoice(GuestCalls& g) {
  const uint32_t def = Target(Member(g_item_info, "item def"));
  const int index = Target(Member(Path(MenuRoot(false), {"current menu"}), "menu def")) ? SettingIndex(def) : -1;
  if (index < 0) {
    g_item_info = 0;  // page closed; the info is gone
    return;
  }
  const Setting& s = kSettings[index];
  const std::span<const Choice> choices = Choices(s);
  const int shown = ShownChoice(g_item_info);
  if (shown < 0 || size_t(shown) >= choices.size() || size_t(shown) == CurrentChoice(s)) return;
  g_item_info = 0;
  const std::string value = choices[shown].value;
  // The page def outlives this visit; reopening it shows the new value.
  const uint32_t desc = WithMember(Member(def, "extra def data"), "toggled to option");
  g.SetRef(Member(desc, "toggled to option"), SetAt(Member(desc, "options"), uint32_t(shown)));
  if (s.cvar == std::string_view(kButtonLayout)) {
    // SaveSetting puts a new key first in its section, so the last pad written comes out on top.
    for (auto it = std::rbegin(kPads); it != std::rend(kPads); ++it) {
      const char* pad = *it;
      const std::string bind = value == "standard" ? pad : value == "swap" ? PadSwapped(pad) : g_custom_binds[pad];
      const std::string cvar = std::string("pad_bind_") + pad;
      rex::cvar::SetFlagByName(cvar, bind);
      const rex::cvar::FlagEntry* info = rex::cvar::GetFlagInfo(cvar);
      if (info) SaveSetting(g_config_path, info->category, cvar, "\"" + bind + "\"");
    }
    REXLOG_INFO("game_ui: button layout = {} (pad_bind_a = {}, saved to {})", value, PadBind("a"), g_config_path.string());
    return;
  }
  if (s.restart) {
    g_pending[s.cvar] = value;
  } else {
    rex::cvar::SetFlagByName(s.cvar, value);
  }
  const rex::cvar::FlagEntry* info = rex::cvar::GetFlagInfo(s.cvar);
  const bool is_string = info && info->type == rex::cvar::FlagType::String;
  const bool saved = info && SaveSetting(g_config_path, info->category, s.cvar, is_string ? "\"" + value + "\"" : value);
  REXLOG_INFO("game_ui: {} = {}{} ({} {})", s.cvar, value, s.restart ? " after a restart" : "",
              saved ? "saved to" : "could not save", g_config_path.string());
}

}  // namespace

void Install(const std::filesystem::path& config_path) {
  g_config_path = config_path;
  g_installed = true;
}

}  // namespace giantsrecomp::game_ui

using namespace giantsrecomp::game_ui;

REX_EXTERN(__imp__ScriptOpUseMacro);
REX_HOOK_RAW(ScriptOpUseMacro) {
  const uint32_t op = ctx.r3.u32;
  __imp__ScriptOpUseMacro(ctx, base);
  if (!g_installed) return;
  if (g_item_info) {
    GuestCalls g(ctx, base);
    ReadChoice(g);
  }
  static uint32_t last = 0;
  const uint32_t cur = rex::memory::load_and_swap<uint32_t>(base + kCurrentMacro);
  const Action action = Classify(op);
  if (cur == last && action == Action::kOther) return;
  last = cur;
  const std::string name = Name(cur);
  const bool page_macro = name == "Menu - Show Menu Page" || name == "Menu - Control Menus";
  // A failed scan costs ~60 ms, and boot runs many other macros before Menus.ai is loaded.
  const uint32_t root = MenuRoot(page_macro || action != Action::kOther);
  if (!root) return;
  PortalPickerOnMacro(ctx, base, root, cur, action == Action::kAccept);
  if (action == Action::kDpad) {
    const uint32_t info = Path(root, {"input scratch", "selection cur"});
    if (SettingIndex(Target(Member(info, "item def"))) >= 0) g_item_info = info;  // read once the macro has run
  }
  if (page_macro) {
    GuestCalls g(ctx, base);
    Update(g, root);
  }
}
