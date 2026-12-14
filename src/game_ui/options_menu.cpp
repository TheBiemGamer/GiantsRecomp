// Adds our settings to the game's own menu pages as native clones of the page's own toggles, so
// they look, sound and change (left/right) like the game's. The value goes to the cvar and giantsrecomp.toml.

#include <cstdint>
#include <cstring>
#include <iterator>
#include <string>
#include <unordered_map>

#include <rex/cvar.h>
#include <rex/hook.h>
#include <rex/logging.h>
#include <rex/memory/utils.h>
#include <rex/ppc/context.h>

#include "game_ui/game_ui.h"
#include "game_ui/portal_picker.h"
#include "game_ui/script_menu.h"
#include "game_ui/settings_file.h"
#include "game_ui/strings.h"

namespace giantsrecomp::game_ui {
namespace {

constexpr uint32_t kCurrentMacro = 0x826AE584;  // OpUseMacro stores the macro it enters here

// A cvar shown as a No/Yes toggle in the game's menus.
struct ToggleSetting {
  TextId text;
  const char* cvar;
  const char* category;  // its table in giantsrecomp.toml
};
constexpr ToggleSetting kToggles[] = {
    {TextId::kSkipIntro, "skip_intro", "Game"},
    {TextId::kPerfOverlay, "perf_overlay", "Game"},
};

// Pages that get every toggle, by the key of their title; the template is one of the page's own
// toggles that ours are cloned from. The pause menu's Settings and the title screen's Settings both
// build a page titled Options_Item_General ("General").
struct PageItems {
  const char* page_title;
  const char* toggle_template;
};
constexpr PageItems kPages[] = {
    {"Options_Item_General", "Options_General_ShowForeign"},  // "Visiting Nicknames"
};

std::filesystem::path g_config_path;
bool g_installed = false;
uint32_t g_titles[std::size(kToggles)] = {};  // our StringInfos, shared by every clone of an item
uint32_t g_item_info = 0;  // our item's Menu Item Info after a left/right, until the value is read

uint32_t TitleString(uint32_t item_def) { return Target(Member(item_def, "title")); }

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

int FindEntry(uint32_t set, uint32_t obj) {
  for (uint32_t i = 0; i < SetCount(set); ++i) {
    if (SetAt(set, i) == obj) return int(i);
  }
  return -1;
}

void SetEntry(uint32_t set, int index, uint32_t obj) { W32(U32(U32(set + 0x18) + 0x14) + 4 * index, obj); }

float F32(uint32_t value_info) {
  const uint32_t bits = U32(value_info + 0x20);
  float f;
  std::memcpy(&f, &bits, 4);
  return f;
}

void SetF32(uint32_t value_info, float f) {
  uint32_t bits;
  std::memcpy(&bits, &f, 4);
  W32(value_info + 0x20, bits);
}

int ToggleIndex(uint32_t item_def) {
  const uint32_t title = TitleString(item_def);
  for (size_t i = 0; i < std::size(kToggles); ++i) {
    if (title && g_titles[i] == title) return int(i);
  }
  return -1;
}

// "Menu Layout - Image Grid Layout" places items by the rows "Menu - Define Menu Item" builds in the
// page's image grid desc; an item in no row is drawn over the first one. A clone of the template's
// row, holding our item, goes below the last row.
void AddGridRow(GuestCalls& g, uint32_t page, uint32_t template_def, uint32_t item) {
  const uint32_t page_extra = Member(page, "extra def data");
  const int grid_index = FindWithMember(page_extra, "rows");
  const uint32_t rows = grid_index < 0 ? 0 : Member(SetAt(page_extra, grid_index), "rows");
  uint32_t source = 0, last_y = 0, prev_y = 0;
  float max_y = -1e9f;
  for (uint32_t i = 0; i < SetCount(rows); ++i) {
    const uint32_t row = SetAt(rows, i);
    if (FindEntry(Member(row, "items"), template_def) >= 0) source = row;
    const uint32_t y = Member(row, "row y offset");
    if (F32(y) > max_y) {
      prev_y = last_y;
      last_y = y;
      max_y = F32(y);
    }
  }
  const uint32_t row = source ? g.Clone(source) : 0;
  if (!row) {
    REXLOG_WARN("game_ui: no grid row for the template item on page {:08X}", page);
    return;
  }
  const uint32_t items = Member(row, "items");
  SetEntry(items, 0, item);
  W32(U32(items + 0x18) + 8, 1);
  // Same spacing as the last two rows; with one row, one row height further down.
  const float step = prev_y ? F32(last_y) - F32(prev_y) : F32(Member(source, "row total height"));
  SetF32(Member(row, "row y offset"), max_y + step);
  g.Append(rows, row);
}

void AddToggle(GuestCalls& g, uint32_t page, uint32_t template_def, size_t index) {
  const ToggleSetting& setting = kToggles[index];
  const uint32_t item = g.Clone(template_def);  // deep: own members, sets and lists
  const uint32_t extra = Member(item, "extra def data");
  const int desc_index = FindWithMember(extra, "toggled to option");
  const uint32_t desc = desc_index < 0 ? 0 : g.Clone(SetAt(extra, desc_index));
  uint32_t& title = g_titles[index];
  if (!title) {
    title = g.Clone(TitleString(template_def));
    if (title && U32(title) == kVtStringInfo) SetStringText(title, Text(setting.text));
  }
  if (!item || !desc || !title) {
    REXLOG_WARN("game_ui: could not clone the toggle item (item {:08X} desc {:08X} title {:08X})", item, desc, title);
    return;
  }
  g.SetRef(Member(item, "title"), title);
  // shortcut: the replaced desc and our clones keep one extra reference (a few hundred bytes per
  // menu open); release them once the clone's initial refcount is known.
  SetEntry(extra, desc_index, desc);
  // The template's toggle action changes its own game flag; our value is read back instead.
  W32(U32(Member(desc, "toggle action macros") + 0x18) + 8, 0);
  const bool on = rex::cvar::Query<bool>(setting.cvar);
  const uint32_t choices = Member(desc, "options");  // option 0 "No" (set val to 0), option 1 "Yes"
  g.SetRef(Member(desc, "toggled to option"), SetAt(choices, on ? 1 : 0));
  AddGridRow(g, page, template_def, item);
  g.Append(Member(page, "menu options"), item);
  REXLOG_INFO("game_ui: added '{}' to page {:08X} (item {:08X}, {})", setting.cvar, page, item, on ? "on" : "off");
}

void AddItems(GuestCalls& g, uint32_t page) {
  const std::string page_title = Name(TitleString(page));
  for (const PageItems& p : kPages) {
    if (page_title != p.page_title) continue;
    const uint32_t options = Member(page, "menu options");
    uint32_t template_def = 0;
    bool present[std::size(kToggles)] = {};
    for (uint32_t i = 0; i < SetCount(options); ++i) {
      const uint32_t def = SetAt(options, i);
      const int t = ToggleIndex(def);
      if (t >= 0) present[t] = true;
      else if (Name(TitleString(def)) == p.toggle_template) template_def = def;
    }
    if (!template_def) continue;  // the game has not defined its items yet
    for (size_t t = 0; t < std::size(kToggles); ++t) {
      if (!present[t]) AddToggle(g, page, template_def, t);
    }
  }
}

// The toggle's shown option, from its Menu Item Info: extra data / toggle info / cur option.
int ToggleValue(uint32_t info) {
  const uint32_t extra = Member(info, "extra data");
  const int i = FindWithMember(extra, "cur option");
  if (i < 0) return -1;
  const uint32_t option = Path(SetAt(extra, i), {"cur option", "option"});
  const uint32_t val = Member(option, "set val to");
  return val ? int(U32(val + 0x20)) : -1;
}

void ReadToggle() {
  const int t = Target(Member(Path(MenuRoot(), {"current menu"}), "menu def"))
                    ? ToggleIndex(Target(Member(g_item_info, "item def")))
                    : -1;
  if (t < 0) {
    g_item_info = 0;  // page closed; the info is gone
    return;
  }
  const ToggleSetting& setting = kToggles[t];
  const int value = ToggleValue(g_item_info);
  if (value < 0 || bool(value) == rex::cvar::Query<bool>(setting.cvar)) return;
  g_item_info = 0;
  const char* text = value ? "true" : "false";
  rex::cvar::SetFlagByName(setting.cvar, text);
  const bool saved = SaveSetting(g_config_path, setting.category, setting.cvar, text);
  REXLOG_INFO("game_ui: {} = {} ({} {})", setting.cvar, text, saved ? "saved to" : "could not save",
              g_config_path.string());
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
  if (g_item_info) ReadToggle();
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
    if (ToggleIndex(Target(Member(info, "item def"))) >= 0) g_item_info = info;  // read once the macro has run
  }
  if (page_macro) {
    // Page defs are rebuilt on every menu open, so every new page gets the items again.
    GuestCalls g(ctx, base);
    const uint32_t defs = Member(root, "menu page definitions");
    for (uint32_t i = 0; i < SetCount(defs); ++i) AddItems(g, SetAt(defs, i));
  }
}
