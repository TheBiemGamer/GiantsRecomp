// Adds "PC Settings" to the game's Settings page and builds our own pages from the game's General
// page, so they look, sound and change (left/right) like the game's. Values go to the cvars and
// giantsrecomp.toml.

#include <cmath>
#include <cstdint>
#include <cstdlib>
#include <cstring>
#include <iterator>
#include <map>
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

enum class PageId { kTop, kDisplay, kGraphics, kControls, kButtons, kGame, kSound };

constexpr const char16_t* kPageText[] = {u"PC Settings", u"Display", u"Graphics", u"Controls",
                                         u"Buttons",     u"Game",    u"Sound and portal"};
// Links come after a page's settings, in this order.
constexpr struct {
  PageId page, target;
} kLinks[] = {{PageId::kTop, PageId::kDisplay}, {PageId::kTop, PageId::kGraphics}, {PageId::kTop, PageId::kControls},
              {PageId::kTop, PageId::kGame},    {PageId::kTop, PageId::kSound},    {PageId::kControls, PageId::kButtons}};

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
constexpr Choice kPadButton[] = {{u"A", "a"},         {u"B", "b"},       {u"X", "x"},         {u"Y", "y"},
                                 {u"LB", "lb"},       {u"RB", "rb"},     {u"Back", "back"},   {u"Start", "start"},
                                 {u"LS", "ls"},       {u"RS", "rs"},     {u"Up", "up"},       {u"Down", "down"},
                                 {u"Left", "left"},   {u"Right", "right"}, {u"None", "none"}};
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

// One row on one of our pages. A page shows at most 5 rows (more would run into the title or the prompt
// bar), so a longer page goes on over pages of 4 rows and a "More" link.
struct Setting {
  PageId page;
  const char16_t* label;
  const char* cvar;
  std::span<const Choice> choices;
  bool restart;  // saved now, used after a restart; the cvar keeps its value until then
};
// Full screen is a restart setting: its live change would resize the window from the guest thread.
const Setting kSettings[] = {
    {PageId::kDisplay, u"Render scale (restart)", "resolution_scale", kScale, true},
    {PageId::kDisplay, u"3D res. (restart)", "scene_resolution", kScene, true},
    {PageId::kDisplay, u"FPS limit (restart)", "frame_rate_limit", kFps, true},
    {PageId::kDisplay, u"Fit picture to window", "present_use_actual_aspect", kOnOff, false},
    {PageId::kDisplay, u"Show performance", "perf_overlay", kOnOff, false},
    {PageId::kDisplay, u"Window size (restart)", "resolution", kWindowSize, true},
    {PageId::kDisplay, u"Full screen (restart)", "fullscreen", kOnOff, true},
    {PageId::kDisplay, u"VSync", "vsync", kOnOff, false},
    {PageId::kGraphics, u"Filtering (restart)", "anisotropic_override", kAniso, true},
    {PageId::kGraphics, u"Glow strength", "bloom_strength", kBloom, false},
    {PageId::kGraphics, u"Wide view", "ultrawide_fov", kOnOff, false},
    {PageId::kGraphics, u"Wide HUD", "ultrawide_hud", kOnOff, false},
    {PageId::kGraphics, u"Colour", "color_grade", kColour, false},
    {PageId::kGraphics, u"Ambient occlusion", "ambient_occlusion", kOnOff, false},
    {PageId::kGraphics, u"Soft shadows", "soft_shadows", kOnOff, false},
    {PageId::kControls, u"Keyboard as controller", "mnk_mode", kOnOff, false},
    {PageId::kControls, u"Movie skip button", "movie_skip_button", kSkipButton, false},
    {PageId::kControls, u"A skips story movies", "movie_skip_with_a", kOnOff, false},
    {PageId::kControls, u"Skip any cutscene", "cutscene_skip_always", kOnOff, false},
    {PageId::kControls, u"Button icons", "button_prompts", kButtonIcons, false},
    {PageId::kControls, u"Rumble", "rumble_strength", kPercent, false},
    {PageId::kControls, u"Stick deadzone", "stick_deadzone", kDeadzone, false},
    {PageId::kButtons, u"A button", "pad_bind_a", kPadButton, false},
    {PageId::kButtons, u"B button", "pad_bind_b", kPadButton, false},
    {PageId::kButtons, u"X button", "pad_bind_x", kPadButton, false},
    {PageId::kButtons, u"Y button", "pad_bind_y", kPadButton, false},
    {PageId::kButtons, u"Left bumper", "pad_bind_lb", kPadButton, false},
    {PageId::kButtons, u"Right bumper", "pad_bind_rb", kPadButton, false},
    {PageId::kButtons, u"Back button", "pad_bind_back", kPadButton, false},
    {PageId::kButtons, u"Start button", "pad_bind_start", kPadButton, false},
    {PageId::kButtons, u"Left stick press", "pad_bind_ls", kPadButton, false},
    {PageId::kButtons, u"Right stick press", "pad_bind_rs", kPadButton, false},
    {PageId::kButtons, u"D-pad up", "pad_bind_up", kPadButton, false},
    {PageId::kButtons, u"D-pad down", "pad_bind_down", kPadButton, false},
    {PageId::kButtons, u"D-pad left", "pad_bind_left", kPadButton, false},
    {PageId::kButtons, u"D-pad right", "pad_bind_right", kPadButton, false},
    {PageId::kGame, u"Language (restart)", "language", kLanguage, true},
    {PageId::kGame, u"Skip intro movies", "skip_intro", kOnOff, false},
    {PageId::kGame, u"Skip opening movie", "skip_opening_movie", kOnOff, false},
    {PageId::kGame, u"Faster startup", "fast_boot", kOnOff, false},
    {PageId::kGame, u"Nightmare from start", "nightmare_from_start", kOnOff, false},
    {PageId::kGame, u"Fix speed at high FPS", "game_step_floor_fix", kOnOff, false},
    {PageId::kGame, u"Fix motion at high FPS", "frame_rate_motion_fix", kOnOff, false},
    {PageId::kSound, u"Surround (restart)", "audio_channels", kSurround, true},
    {PageId::kSound, u"Portal (restart)", "portal_mode", kPortalMode, true},
    {PageId::kSound, u"Portal sound (restart)", "portal_audio", kPortalSound, true},
    {PageId::kSound, u"Portal volume (restart)", "portal_speaker_volume", kVolume, true},
};

// A row is a setting, or a link to another page of the layout.
struct Row {
  int setting = -1;
  size_t link = 0;
};
struct Page {
  std::u16string title, link_text;
  std::vector<Row> rows;
};
constexpr size_t kMaxRows = 5;

// Adds `rows` as one page, or as a chain of pages joined by "More" links; returns the first page.
size_t AddPages(std::vector<Page>& out, std::u16string title, std::u16string link_text, std::vector<Row> rows, int part = 1) {
  const size_t index = out.size();
  out.push_back({part == 1 ? title : title + u" " + std::u16string(1, char16_t(u'0' + part)), link_text, {}});
  if (rows.size() > kMaxRows) {
    std::vector<Row> rest(rows.begin() + kMaxRows - 1, rows.end());
    rows.resize(kMaxRows - 1);
    rows.push_back({-1, AddPages(out, title, u"More", std::move(rest), part + 1)});
  }
  out[index].rows = std::move(rows);
  return index;
}

size_t AddGroup(std::vector<Page>& out, PageId id) {
  std::vector<Row> rows;
  for (size_t i = 0; i < std::size(kSettings); ++i) {
    if (kSettings[i].page == id) rows.push_back({int(i)});
  }
  for (const auto& l : kLinks) {
    if (l.page == id) rows.push_back({-1, AddGroup(out, l.target)});
  }
  const std::u16string title = kPageText[size_t(id)];
  return AddPages(out, title, title, std::move(rows));
}

std::vector<Page> g_layout;
size_t g_top = 0;  // the PC Settings page in g_layout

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
std::vector<uint32_t> g_page_titles;  // per layout page, the text of links to it; we keep one reference each
std::vector<uint32_t> g_page_heads;   // per layout page, its page def's title object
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
  for (const Choice& c : s.choices) {
    if (std::char_traits<char16_t>::length(c.text) > 3) return true;
  }
  return false;
}

std::string CurrentValue(const Setting& s) {
  auto it = g_pending.find(s.cvar);
  return it != g_pending.end() ? it->second : rex::cvar::GetFlagByName(s.cvar);
}

// The choice that matches the current value; numbers match by value, so "1.000000" is "1".
size_t CurrentChoice(const Setting& s) {
  const std::string v = CurrentValue(s);
  char* end = nullptr;
  const double num = std::strtod(v.c_str(), &end);
  const bool is_num = end != v.c_str() && *end == '\0';
  size_t best = 0;
  double best_d = 1e300;
  for (size_t i = 0; i < s.choices.size(); ++i) {
    if (v == s.choices[i].value) return i;
    if (is_num) {
      const double d = std::fabs(std::strtod(s.choices[i].value, nullptr) - num);
      if (d < best_d) best_d = d, best = i;
    }
  }
  return best;
}

// "Menu - Open Menu" shows the page def whose title is the object in the item's "open menu" desc.
// Our page defs are clones of the General page def, each with its own title object.
void SetBarSize(uint32_t item, uint32_t size, float width) {
  W32(Member(item, "button size") + 0x18, size);
  SetF32(Member(WithMember(Member(item, "extra def data"), "grid x size"), "grid x size"), width);
}

void PointAt(GuestCalls& g, uint32_t item, size_t target) {
  g.SetRef(Member(item, "title"), g_page_titles[target]);
  const uint32_t open = OwnEntry(g, Member(item, "extra def data"), "open menu");
  g.SetRef(Member(open, "open menu"), g_page_heads[target]);
}

// A plain button that opens one of our pages, made from our PC Settings button (the title
// screen's General page has no plain button to copy).
uint32_t NewLink(GuestCalls& g, uint32_t like, size_t target) {
  const uint32_t item = g.Clone(like);
  if (!item) return 0;
  PointAt(g, item, target);
  const uint32_t extra = Member(item, "extra def data");
  OwnEntry(g, extra, "grid x size");
  SetF32(Member(WithMember(extra, "grid x position"), "grid x position"), 0.0f);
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
  if (!IsOnOff(s)) {
    const uint32_t first = SetAt(options, 0);
    uint32_t built[16] = {};
    for (size_t i = 0; i < s.choices.size() && i < std::size(built); ++i) built[i] = g.Clone(first);
    Clear(g, options);
    for (size_t i = 0; i < s.choices.size() && i < std::size(built); ++i) {
      if (!built[i]) continue;
      uint32_t& text = g_choice_texts[s.choices[i].text];
      if (!text) text = OwnString(g, Target(Member(built[i], "string")), s.choices[i].text);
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

// One of our pages: a clone of the General page with our title, items and grid rows.
void BuildPage(GuestCalls& g, uint32_t defs, uint32_t general, uint32_t pc_item, size_t id) {
  const uint32_t toggle = ByTitle(Member(general, "menu options"), "Options_General_ShowForeign");
  const uint32_t template_rows = Member(WithMember(Member(general, "extra def data"), "rows"), "rows");
  if (!toggle || !SetCount(template_rows)) {
    REXLOG_WARN("game_ui: General page {:08X} lacks the toggle or rows our pages are made from", general);
    return;
  }
  const uint32_t page = g.Clone(general);
  if (!page) return;
  g.SetRef(Member(page, "title"), g_page_heads[id]);
  const uint32_t grid = OwnEntry(g, Member(page, "extra def data"), "rows");
  const uint32_t rows = Member(grid, "rows"), options = Member(page, "menu options");
  W32(Member(grid, "was finalized") + 0x20, 0);
  SetF32(Member(grid, "row base height"), kRowHeight);
  Clear(g, rows);
  Clear(g, options);
  const std::vector<Row>& layout_rows = g_layout[id].rows;
  const size_t count = layout_rows.size();
  const float first = kFirstRow - kRowStep * float(count > 4 ? count - 4 : 0);
  auto add = [&](uint32_t item) {
    if (!item) return;
    const uint32_t row = NewRow(g, SetAt(template_rows, 0), item, first + kRowStep * SetCount(options), kRowHeight);
    if (row) {
      g.Append(rows, row);
      g.Release(row);
      g.Append(options, item);
    }
    g.Release(item);
  };
  for (const Row& r : layout_rows) add(r.setting < 0 ? NewLink(g, pc_item, r.link) : NewChoiceItem(g, toggle, size_t(r.setting)));
  g.SetRef(Member(page, "default menu option"), SetAt(options, 0));
  g.Append(defs, page);
  g.Release(page);
  REXLOG_INFO("game_ui: built page {} ({:08X}, {} items)", id, page, SetCount(options));
}

// The "PC Settings" button on the game's Settings page, a clone of its General picture tile
// without the picture, so it is a plain button like the ones on the General page. The tiles are
// columns (General | Audio over Controls), 251 high around y 0; the button goes below them in a
// column of its own.
uint32_t AddPcItem(GuestCalls& g, uint32_t settings_page) {
  const uint32_t options = Member(settings_page, "menu options");
  const uint32_t tile = ByTitle(options, "Options_Item_General");
  const uint32_t grid = WithMember(Member(settings_page, "extra def data"), "rows");
  const uint32_t rows = Member(grid, "rows");
  if (!tile || SetCount(rows) < 2) return 0;
  const uint32_t item = g.Clone(tile);
  if (!item) return 0;
  PointAt(g, item, g_top);
  const uint32_t extra = Member(item, "extra def data");
  OwnEntry(g, extra, "grid x size");
  const uint32_t look = OwnEntry(g, extra, "image sprite");
  W32(Member(item, "image") + 0x1C, 0);
  W32(Member(look, "image sprite") + 0x1C, 0);
  W32(Member(look, "flags") + 0x20, 0x04001440);  // the General page buttons' flags
  // The grid is scaled to fit and centred on its items; the tiles move up by half the button's
  // share so the whole grid stays centred and clear of the prompt bar.
  constexpr float kBarHeight = 34.0f, kGap = 6.0f, kShift = (kGap + kBarHeight) / 2;
  for (uint32_t i = 0; i < SetCount(options); ++i) {
    const uint32_t pos = Member(WithMember(Member(SetAt(options, i), "extra def data"), "grid x position"), "grid x position");
    float y;
    const uint32_t bits = U32(pos + 0x20);
    std::memcpy(&y, &bits, 4);
    SetF32(pos, y - kShift);
  }
  SetBarSize(item, (359u * 16) << 16 | uint32_t(kBarHeight * 16), 359.0f);
  SetF32(Member(WithMember(extra, "grid x position"), "grid x position"), 125.5f - kShift + kGap + kBarHeight / 2);
  if (const uint32_t row = NewRow(g, SetAt(rows, 1), item, 179.5f, 359.0f)) {
    g.Append(rows, row);
    g.Release(row);
  }
  g.Append(options, item);
  g.Release(item);
  // Every item def of ours holds the label; a count that stays flat over visits means no leak.
  REXLOG_INFO("game_ui: added PC Settings to the Settings page {:08X} (first label held {} times)", settings_page,
              g_labels[0] ? U32(g_labels[0] + 4) & 0x3FFFFF : 0);
  return item;
}

bool IsOurPage(uint32_t def) {
  const uint32_t title = TitleString(def);
  for (uint32_t h : g_page_heads) {
    if (title && h == title) return true;
  }
  return false;
}

void Update(GuestCalls& g, uint32_t root) {
  const uint32_t defs = Member(root, "menu page definitions");
  const uint32_t settings_page = ByTitle(defs, "Options_PlayMenu_Title");
  uint32_t general = 0;
  for (uint32_t i = 0; i < SetCount(defs); ++i) {
    const uint32_t def = SetAt(defs, i);
    if (Name(TitleString(def)) == "Options_Item_General" && !IsOurPage(def)) general = def;
  }
  if (!settings_page || !general) return;
  for (size_t i = 0; i < g_layout.size(); ++i) {
    // Labels are cloned from a key no page has ("Loading_Text"); headings from the General title.
    if (!g_page_titles[i]) {
      g_page_titles[i] = OwnString(g, SetAt(Member(settings_page, "exclude from stacks"), 0), g_layout[i].link_text.c_str());
    }
    if (!g_page_heads[i]) g_page_heads[i] = OwnString(g, TitleString(general), g_layout[i].title.c_str());
    if (!g_page_titles[i] || !g_page_heads[i]) return;
  }
  uint32_t pc_item = ByTitleString(Member(settings_page, "menu options"), g_page_titles[g_top]);
  const bool fresh = !pc_item;
  if (fresh && !(pc_item = AddPcItem(g, settings_page))) return;
  for (size_t i = 0; i < g_layout.size(); ++i) {
    const uint32_t old = ByTitleString(defs, g_page_heads[i]);
    // A new Settings page is a new visit: our pages from the last one show old values.
    if (old && fresh) g.RemoveAt(defs, uint32_t(FindEntry(defs, old)));
    if (!old || fresh) BuildPage(g, defs, general, pc_item, i);
  }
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
  const int shown = ShownChoice(g_item_info);
  if (shown < 0 || size_t(shown) >= s.choices.size() || size_t(shown) == CurrentChoice(s)) return;
  g_item_info = 0;
  const std::string value = s.choices[shown].value;
  // The page def outlives this visit; reopening it shows the new value.
  const uint32_t desc = WithMember(Member(def, "extra def data"), "toggled to option");
  g.SetRef(Member(desc, "toggled to option"), SetAt(Member(desc, "options"), uint32_t(shown)));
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
  g_top = AddGroup(g_layout, PageId::kTop);
  g_page_titles.assign(g_layout.size(), 0);
  g_page_heads.assign(g_layout.size(), 0);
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
